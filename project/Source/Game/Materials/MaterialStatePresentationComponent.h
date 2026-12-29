#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MaterialStatePresentationComponent.generated.h"

class UMaterialStateComponent;
class UMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UNiagaraSystem;
class UNiagaraComponent;
class URunePhysicsComponent;
struct FMaterialProfile;
struct FRuneCastObservation;
enum class EElement : uint8;

// TERRALAB-VISUAL-2: explicit PREVIEW_ONLY material controls. These never read or
// mutate the physical state; they exist for visual fixtures and future SPF-facing
// presentation parameters (CutSurface/Damage have no authoritative physics field
// yet; Oxidation maps to FMaterialProfile::OxidationLevel only when a caller
// passes the value explicitly, never invented here).
UENUM(BlueprintType)
enum class EMaterialPresentationPreview : uint8
{
    None = 0,
    CutSurface = 1,
    Damage = 2,
    Oxidation = 3
};

// LOG-44 F1: persistent school feedback driven by the material state machine.
// Burning -> attached fire Niagara; frozen (freezable + Solid below the freeze
// point) -> ice material override + frost Niagara. Impact VFX stays on the caster
// (RuneCastEffectMap); this component only manifests the lingering body state.
UCLASS(ClassGroup=(Materials), meta=(BlueprintSpawnableComponent))
class GAME_API UMaterialStatePresentationComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UMaterialStatePresentationComponent();

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> BurningEffect;

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> FrozenEffect;

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UMaterialInterface> FrozenMaterial;

    // LOG-44 addendum: lava skin for high-melt bodies (metal) melting past their
    // fusion plateau; blends in past half melt, mirrors the frozen ice override.
    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UMaterialInterface> MoltenMaterial;

    // LOG-44 addendum: animated molten flow (lava particles) while the body is liquid.
    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> MoltenFlowEffect;

    // LOG-44 feature 9: universal fluid flow for any Liquid phase (water/cool liquids;
    // hot metal/stone melt uses the molten path). Viscosity derived from the profile.
    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> FluidFlowEffect;

    // Feature 17 (fluid gameplay): cast impact on a water body manifests a
    // splash/ripple burst; the Fire school adds steam (evaporation), the Ice
    // school freezes through the existing enthalpy -> SetFrozen path.
    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> WaterSplashEffect;

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> WaterSteamEffect;

    // Opt-in: bind to the owner's rune-physics cast observation and react to
    // casts hitting this water body. Set by PolygonGameMode on water surfaces.
    UPROPERTY(EditAnywhere, Category="Water")
    bool bWaterCastReaction = false;

    // Poll the material state now (tests drive this without waiting for the tick).
    UFUNCTION(BlueprintCallable, Category="Effects")
    void RefreshState();

    // TERRALAB-VISUAL-2: explicit PREVIEW_ONLY presentation override. Applies a
    // MID over the current material with bounded scalar parameters (CutSurface /
    // Damage / Oxidation, 0..1). It never touches MaterialStateComponent,
    // transform, mass, collision or physics, and is cleared on EndPlay.
    UFUNCTION(BlueprintCallable, Category="Preview")
    void SetPresentationPreview(EMaterialPresentationPreview Kind, float Alpha);

    UFUNCTION(BlueprintCallable, Category="Preview")
    void ClearPresentationPreview();

    UFUNCTION(BlueprintPure, Category="Preview")
    bool IsPresentationPreviewActive() const { return bPreviewApplied; }

    UFUNCTION(BlueprintPure, Category="Preview")
    float GetPresentationPreviewAlpha() const { return PreviewAlpha; }

    // Feature 17: bind the cast->water reaction now (idempotent).
    UFUNCTION(BlueprintCallable, Category="Water")
    void EnableWaterCastReaction();

    // Feature 17: manifest a cast impact on water. Splash/ripple always; Fire ->
    // steam + optional extra heat (AddHeatEnergy); Ice -> optional extra cold
    // (negative joules) feeding the existing freeze path. The observation handler
    // passes 0 extra joules: ApplyCast already routes enthalpy heat (LOG-44 F1),
    // re-injecting would double-count the energy ledger.
    void ReactToWaterImpact(EElement School, float ExtraEnergyJoules, const FVector& ImpactLocation);

    UFUNCTION(BlueprintPure, Category="Water")
    bool IsWaterSplashActive() const;

    UFUNCTION(BlueprintPure, Category="Water")
    bool IsWaterSteamActive() const;

    UFUNCTION(BlueprintPure, Category="Water")
    int32 GetWaterImpactCount() const { return WaterImpactCount; }

    UFUNCTION(BlueprintPure, Category="Effects")
    bool IsBurningEffectActive() const { return FireComp != nullptr; }

    UFUNCTION(BlueprintPure, Category="Effects")
    bool IsFrozenEffectActive() const { return IceComp != nullptr; }

    UFUNCTION(BlueprintPure, Category="Effects")
    bool IsMoltenEffectActive() const { return bMoltenApplied; }

    // LOG-44 addendum: blackbody incandescence (hot solid glows, shape holds) — f(T),
    // independent of the phase-driven flow.
    UFUNCTION(BlueprintPure, Category="Effects")
    bool IsIncandescentActive() const { return bHotApplied; }

    // LOG-44 feature 9: true while a non-metal body is in its Liquid phase and flows.
    UFUNCTION(BlueprintPure, Category="Effects")
    bool IsFluidActive() const { return bFluidApplied; }

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    void Refresh();
    void SetBurning(bool bEnabled);
    // LOG-44: gradual freezing — Fraction is the enthalpy solid fraction (0..1);
    // frost scales with it and the ice material blends in past half coverage.
    void SetFrozen(float Fraction);
    // LOG-44 addendum: gradual melting — Fraction is 1 - enthalpy solid fraction
    // (0..1); the body slumps with it and the lava material blends in past half melt.
    void SetMolten(float Fraction);
    // LOG-44 addendum: temperature-driven blackbody glow for hot solid metal; the
    // melt (MeltFraction>0) owns the material instead, so glow yields to lava flow.
    void SetIncandescent(float TemperatureK, float MeltFraction);
    // LOG-44 feature 9: universal liquid behavior (spread + flow + waves) driven by
    // Phase==Liquid; viscosity from the profile. Fraction = liquid fraction 0..1.
    void SetFluid(float Fraction, const FMaterialProfile& Profile);

    // Feature 17: cast->water reaction (additive; never touches the persistent
    // fire/ice/molten/fluid setters above).
    void HandleWaterCastObserved(const FRuneCastObservation& Observed);
    void SpawnWaterTransient(const TSoftObjectPtr<UNiagaraSystem>& Effect, const FVector& WorldLocation,
                             float Scale, float LifetimeSeconds, bool bSteam, int32 Units=0);
    void TickWaterTransients(float DeltaSeconds);
    void CleanupWaterTransients();

    UPROPERTY(Transient)
    TArray<TObjectPtr<UNiagaraComponent>> WaterSplashComps;
    TArray<float> WaterSplashTimes;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UNiagaraComponent>> WaterSteamComps;
    TArray<float> WaterSteamTimes;

    TWeakObjectPtr<URunePhysicsComponent> WaterCastSource;
    FDelegateHandle WaterCastHandle;
    bool bWaterCastBound = false;
    int32 WaterImpactCount = 0;
    TSharedPtr<struct FStreamableHandle> WaterEffectsLoad;
    struct FPendingWaterEffect
    {
        FVector Position=FVector::ZeroVector;
        float RemainingS=0.f;
        float Scale=1.f;
        int32 Units=0;
    };
    FPendingWaterEffect PendingSpray;
    FPendingWaterEffect PendingSteam;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialStateComponent> Material;

    UPROPERTY(Transient)
    TObjectPtr<UMeshComponent> Mesh;

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> FireComp;

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> IceComp;

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> MoltenFlowComp;

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> FluidFlowComp;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> OriginalMaterial;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> HotMID;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> PreviewMID;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> PreviewOriginalMaterial;

    bool bPreviewApplied = false;
    float PreviewAlpha = 0.f;

    bool bBurningApplied = false;
    bool bFrozenApplied = false;
    bool bMoltenApplied = false;
    bool bHotApplied = false;
    bool bFluidApplied = false;
    FVector OriginalMoltenScale = FVector::OneVector;
    FVector OriginalFluidScale = FVector::OneVector;
};