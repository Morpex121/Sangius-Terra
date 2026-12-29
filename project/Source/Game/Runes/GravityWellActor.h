#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GravityWellActor.generated.h"

class UPrimitiveComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UStaticMeshComponent;
class UMaterialStateComponent;
namespace RuneFieldChaos { class FController; }

// LOG-44 rework: a radial gravity well spawned at a gravity-rune impact point.
// Unlike URunePhysicsComponent::ApplyGravityStatus (uniform self-acceleration of
// the target body), this is an attraction POINT that pulls nearby simulating
// bodies toward its centre within a cutoff radius — the visible "точка притяжения".
UCLASS()
class GAME_API AGravityWellActor : public AActor
{
    GENERATED_BODY()
public:
    AGravityWellActor();
    bool CaptureWell(struct FTerraWellSave& Out) const;
    double LiquidMuM3S2() const { return Mu; }
    double LiquidReachCm() const { return RadiusCm; }
    FVector BodyAccelerationAt(const FVector& PointCm) const;

    // Spawns a well at LocationCm pulling simulating bodies within RadiusCm.
    // Mu is the gravitational parameter (m^3/s^2); acceleration ~ Mu/r^2.
    // EffectPath optionally overrides the VFX (cosmic star/black-hole manifests).
    // LOG-44 cosmic: CosmicKind 0=plain well, 1=star (glowing sphere), 2=black hole
    // (black sphere). Cosmic wells drop a lasting material cube token on expiry.
    static AGravityWellActor* SpawnWell(UWorld* World, const FVector& LocationCm,
        float RadiusCm, float Mu, float LifetimeSeconds, const FString& EffectPath = FString(),
        int32 CosmicKind = 0);

    virtual void Tick(float DeltaSeconds) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    // Production pull fix (owner playtest: "не подтягивает в точку колодца/звезды"):
    // candidates are re-gathered periodically, not only at BeginPlay, so bodies
    // that start simulating later (fracture debris) or roll into reach are pulled.
    void GatherCandidates();
    float RegatherAccumulator = 0.f;

    float SpawnMu = 500.f;
    float LifetimeRemaining = 0.f;
    float RadiusCm = 1500.f;
    float Mu = 500.f;
    int32 CosmicKind = 0; // LOG-44 cosmic: 0=plain, 1=star, 2=black hole

    UPROPERTY(Transient)
    TArray<TWeakObjectPtr<UPrimitiveComponent>> Candidates;

    // Feature 6 (owner-approved): cosmic bodies are "aware" — a star/black hole
    // radiates a REAL temperature field into nearby material-state actors within
    // RadiusCm, STATIC bodies included (a star heats trees/rocks, not only props).
    // Gathered at BeginPlay alongside Candidates; plain wells (kind 0) leave it empty.
    UPROPERTY(Transient)
    TArray<TWeakObjectPtr<AActor>> FieldTargets;

    // Feature 6: centre heat rate, K/s, resonance-scaled in SpawnWell (0 = plain well).
    float FieldHeatPerSecond = 0.f;

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> WellVFX;

    // LOG-44 cosmic: visible star/black-hole sphere, lives and dies with the well.
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> CosmicSphere;

    UPROPERTY(EditAnywhere, Category="Effects")
    TSoftObjectPtr<UNiagaraSystem> WellEffect;
};