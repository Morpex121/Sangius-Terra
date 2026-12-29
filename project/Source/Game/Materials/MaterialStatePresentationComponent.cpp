#include "MaterialStatePresentationComponent.h"

#include "MaterialStateComponent.h"
#include "../Physics/ChemTuning.h"
#include "../Runes/RuneVoxelBlock.h"
#include "../Runes/RunePhysicsComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RuneWaterSplashPresenter.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "../Data/RuneDataRegistry.h"
#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

// Unity-blob unique name. Direct component creation (not SpawnSystemAttached):
// the spawn helper pre-culls/pools and returns null in headless automation; a
// persistent body-state effect must spawn deterministically wherever the body is.
static UNiagaraComponent* MatPresCreateAttachedNiagara(UObject* Outer, UNiagaraSystem* Sys, USceneComponent* Attach)
{
    if (!Sys || !Attach || !Outer)
    {
        return nullptr;
    }
    UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(Outer);
    if (!Comp)
    {
        return nullptr;
    }
    Comp->SetAsset(Sys);
    Comp->SetupAttachment(Attach);
    Comp->RegisterComponent();
    Comp->Activate(true);
    return Comp;
}

UMaterialStatePresentationComponent::UMaterialStatePresentationComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickInterval = 0.25f;
    BurningEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/FireEffectVFX/VFX/NS_FireEffect.NS_FireEffect")));
    FrozenEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/ArrowTrail/FX/NS_ArrowTrail_Ice.NS_ArrowTrail_Ice")));
    FrozenMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Realistic_Starter_VFX_Pack_Vol2/Materials/M_Snow.M_Snow")));
    // Imported volcanic rock with glowing lava cracks — the molten-metal look.
    // Emissive magma skin (blackbody-orange over dark crust): the imported
    // M_Lava_Rock is a pale non-emissive rock that read as a black pool / yellow
    // bones on the polygon. MI_Lava_Magma carries the M_ST_Master emissive contract.
    MoltenMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/SangiusTerra/Materials/Visuals/MI_Lava_Magma.MI_Lava_Magma")));
    MoltenFlowEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/FireEffectVFX/VFX/NS_FireEffect.NS_FireEffect")));
    // LOG-44 feature 9: cool liquid flow aura for water / low-melt liquids (the hot
    // metal/stone melt keeps the fire-based MoltenFlowEffect above).
    FluidFlowEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Mana.NS_Free_Spells_Aura_Mana")));
    // Feature 17: cast impact on water reads as a radial ripple/splash burst; fire
    // casts add rising vapor (steam). Free_Spells assets only (owned/free packs).
    WaterSplashEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(URuneWaterSplashPresenter::SplashSystemPath()));
    WaterSteamEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Air.NS_Free_Spells_Aura_Air")));
}

// LOG-44 addendum: blackbody incandescence ramp (owner "накал по температуре").
// Cold metal shows no glow; ~800K dim red, ~1200K orange, ~1500K yellow, ~1800K+
// white-hot. Gradual in T, independent of the phase-driven flow. Unity-unique name.
static void MatPresBlackbody(float TemperatureK, FLinearColor& OutColor, float& OutEmissive)
{
    struct FStop { float T; FLinearColor Color; };
    static const FStop Stops[] = {
        { 800.f,  FLinearColor(0.60f, 0.05f, 0.02f) },
        { 1200.f, FLinearColor(1.00f, 0.35f, 0.08f) },
        { 1500.f, FLinearColor(1.00f, 0.75f, 0.25f) },
        { 1800.f, FLinearColor(1.00f, 0.95f, 0.85f) },
    };
    OutEmissive = FMath::Clamp((TemperatureK - 800.f) / 1000.f, 0.f, 1.f) * 6.f;
    if (TemperatureK <= Stops[0].T) { OutColor = Stops[0].Color; return; }
    for (int32 i = 1; i < 4; ++i)
    {
        if (TemperatureK <= Stops[i].T)
        {
            const float A = (TemperatureK - Stops[i - 1].T) / (Stops[i].T - Stops[i - 1].T);
            OutColor = FMath::Lerp(Stops[i - 1].Color, Stops[i].Color, A);
            return;
        }
    }
    OutColor = Stops[3].Color;
}

void UMaterialStatePresentationComponent::BeginPlay()
{
    Super::BeginPlay();
    AActor* Owner = GetOwner();
    Material = Owner ? Owner->FindComponentByClass<UMaterialStateComponent>() : nullptr;
    Mesh = Owner ? Owner->FindComponentByClass<UMeshComponent>() : nullptr;
    Refresh();
}

void UMaterialStatePresentationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    ClearPresentationPreview();
    SetBurning(false);
    SetFrozen(false);
    SetMolten(0.f);
    SetIncandescent(0.f, 0.f);
    SetFluid(0.f, FMaterialProfile{});
    // Feature 17: drop the cast observation binding and any transient water VFX.
    if (bWaterCastBound && WaterCastSource.IsValid())
    {
        WaterCastSource->OnRuneCastObserved.Remove(WaterCastHandle);
    }
    bWaterCastBound = false;
    WaterCastSource = nullptr;
    CleanupWaterTransients();
    WaterEffectsLoad.Reset();
    Super::EndPlay(Reason);
}

void UMaterialStatePresentationComponent::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaSeconds, TickType, ThisTickFunction);
    Refresh();
    TickWaterTransients(DeltaSeconds);
}

void UMaterialStatePresentationComponent::RefreshState()
{
    Refresh();
}

void UMaterialStatePresentationComponent::SetPresentationPreview(EMaterialPresentationPreview Kind, float Alpha)
{
    // PREVIEW_ONLY: explicit visual fixture/art preview. Reads no physics solver
    // and writes no physical state; only a MID over the current material.
    Alpha = FMath::Clamp(Alpha, 0.f, 1.f);
    AActor* Owner = GetOwner();
    if (!IsValid(Mesh) && Owner)
    {
        Mesh = Owner->FindComponentByClass<UMeshComponent>();
    }
    if (Kind == EMaterialPresentationPreview::None || Alpha <= 0.001f)
    {
        ClearPresentationPreview();
        return;
    }
    if (!IsValid(Mesh))
    {
        return;
    }
    if (!bPreviewApplied)
    {
        PreviewOriginalMaterial = Mesh->GetMaterial(0);
        if (!PreviewOriginalMaterial)
        {
            return;
        }
        PreviewMID = UMaterialInstanceDynamic::Create(PreviewOriginalMaterial, this);
        if (!PreviewMID)
        {
            PreviewOriginalMaterial = nullptr;
            return;
        }
        bPreviewApplied = true;
        Mesh->SetMaterial(0, PreviewMID);
    }
    PreviewAlpha = Alpha;
    PreviewMID->SetScalarParameterValue(FName(TEXT("CutSurface")),
        Kind == EMaterialPresentationPreview::CutSurface ? Alpha : 0.f);
    PreviewMID->SetScalarParameterValue(FName(TEXT("Damage")),
        Kind == EMaterialPresentationPreview::Damage ? Alpha : 0.f);
    PreviewMID->SetScalarParameterValue(FName(TEXT("Oxidation")),
        Kind == EMaterialPresentationPreview::Oxidation ? Alpha : 0.f);
}

void UMaterialStatePresentationComponent::ClearPresentationPreview()
{
    if (bPreviewApplied && IsValid(Mesh) && PreviewOriginalMaterial)
    {
        Mesh->SetMaterial(0, PreviewOriginalMaterial);
    }
    bPreviewApplied = false;
    PreviewAlpha = 0.f;
    PreviewMID = nullptr;
    PreviewOriginalMaterial = nullptr;
}

void UMaterialStatePresentationComponent::Refresh()
{
    AActor* Owner = GetOwner();
    if (!IsValid(Material) && Owner)
    {
        Material = Owner->FindComponentByClass<UMaterialStateComponent>();
    }
    if (!Mesh && Owner)
    {
        Mesh = Owner->FindComponentByClass<UMeshComponent>();
    }
    // Feature 17: water bodies opt into the cast->water reaction (PolygonGameMode
    // sets the flag on river/lake surfaces). Bind lazily once the owner exists.
    if (bWaterCastReaction && !bWaterCastBound && Owner)
    {
        EnableWaterCastReaction();
    }
    // Feature 14 VFX cleanup: persistent fire/ice/flow Niagara must not outlive the
    // body. A hidden or destroyed owner, or a destroyed/lost material state, drops
    // every effect right now (the setters DestroyComponent) instead of leaving the
    // effect hanging in the world. EndPlay covers normal teardown; this covers
    // hide / burn-out / state loss while the component still exists.
    if (!Owner || !IsValid(Owner) || Owner->IsHidden() || !IsValid(Material))
    {
        SetBurning(false);
        SetFrozen(0.f);
        SetMolten(0.f);
        SetIncandescent(0.f, 0.f);
        SetFluid(0.f, FMaterialProfile{});
        CleanupWaterTransients();
        return;
    }
    const bool bWasBurning = bBurningApplied;
    SetBurning(Material->bIsBurning);
    // LOG-44 manifest: a body that burnt its fuel out collapses into voxel debris
    // (the physics outcome made visible), instead of lingering as a charred husk.
    if (bWasBurning && !Material->bIsBurning && Material->RemainingFuelSeconds <= 0.f)
    {
        // Feature 14: burn-out destroys the flame component outright (idempotent —
        // SetBurning(false) above already ran); no fire may survive the collapse.
        SetBurning(false);
        if (Owner && !Owner->IsHidden())
        {
            ARuneVoxelBlock::SpawnFractureDebris(Owner, GetWorld());
            Owner->SetActorHiddenInGame(true);
        }
    }
    // LOG-44: gradual freezing driven by the enthalpy solid fraction. Above the
    // freeze point the body is liquid (fraction 0); through the fusion plateau the
    // solid fraction grows 0->1 (slush / partial ice), not a binary switch.
    float FreezeFraction = 0.f;
    if (Material->Profile.bIsFreezable
        && Material->Profile.Temperature_K <= ChemTuning::WaterFreezeTemperatureK + 0.01f)
    {
        FreezeFraction = Material->Profile.SolidFraction;
    }
    SetFrozen(FreezeFraction);
    // LOG-44 addendum: metal thermal manifestation driven by the REAL enthalpy state.
    // Incandescence = f(T): hot solid glows but holds shape. Flow = f(Phase): past the
    // fusion plateau the melt spreads and flows. Water (freezable, low melt) excluded.
    if (!Material->Profile.bIsFreezable && Material->Profile.MeltingPoint_K > 600.f)
    {
        const float T = Material->Profile.Temperature_K;
        float MeltFraction = 0.f;
        if (T >= Material->Profile.MeltingPoint_K - 1.f)
        {
            MeltFraction = FMath::Clamp(1.f - Material->Profile.SolidFraction, 0.f, 1.f);
        }
        SetMolten(MeltFraction);
        SetIncandescent(T, MeltFraction);
    }
    else
    {
        SetMolten(0.f);
    }
    // LOG-44 feature 9: any Liquid phase flows. Hot metal/stone melt is handled above
    // (SetMolten); here water and other low-melt/freezable liquids get fluid behavior.
    const bool bHotMeltPath = (!Material->Profile.bIsFreezable && Material->Profile.MeltingPoint_K > 600.f);
    float FluidFraction = 0.f;
    if (!bHotMeltPath && Material->Profile.Phase == EMaterialPhase::Liquid)
    {
        FluidFraction = FMath::Clamp(1.f - Material->Profile.SolidFraction, 0.f, 1.f);
        if (FluidFraction <= 0.f) { FluidFraction = 1.f; } // fully liquid water (SolidFraction 0) flows fully
    }
    SetFluid(FluidFraction, Material->Profile);
}

void UMaterialStatePresentationComponent::SetBurning(bool bEnabled)
{
    if (bEnabled)
    {
        if (FireComp)
        {
            return;
        }
        USceneComponent* Attach = Mesh ? static_cast<USceneComponent*>(Mesh) : (GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
        FireComp = MatPresCreateAttachedNiagara(GetOwner(), BurningEffect.LoadSynchronous(), Attach);
        bBurningApplied = FireComp != nullptr;
        // LOG-44 manifest: scale the flame to the body so fire engulfs the whole
        // object (a tall tree burns along its height), not a single point at the root.
        if (FireComp && Mesh)
        {
            const FVector Extent = Mesh->Bounds.BoxExtent;
            const float Size = FMath::Max3(Extent.X, Extent.Y, Extent.Z);
            FireComp->SetRelativeScale3D(FVector(FMath::Clamp(Size / 40.f, 1.5f, 8.f)));
        }
        // LOG-44 polygon: char the body so burning is visible beyond the flame VFX.
        // Darken any common tint parameter the authored material exposes.
        if (Mesh)
        {
            const FVector Char(0.08f, 0.06f, 0.05f);
            Mesh->SetVectorParameterValueOnMaterials(FName(TEXT("BaseColor")), Char);
            Mesh->SetVectorParameterValueOnMaterials(FName(TEXT("Color")), Char);
            Mesh->SetVectorParameterValueOnMaterials(FName(TEXT("Tint")), Char);
        }
    }
    else
    {
        if (FireComp)
        {
            FireComp->DestroyComponent();
            FireComp = nullptr;
        }
        bBurningApplied = false;
    }
}

void UMaterialStatePresentationComponent::SetFrozen(float Fraction)
{
    Fraction = FMath::Clamp(Fraction, 0.f, 1.f);
    if (Fraction > 0.01f)
    {
        // Ice material blends in past half coverage; frost VFX grows with fraction.
        if (!bFrozenApplied)
        {
            if (Mesh)
            {
                OriginalMaterial = Mesh->GetMaterial(0);
            }
            bFrozenApplied = true;
        }
        if (Mesh && Fraction > 0.5f)
        {
            if (UMaterialInterface* IceMat = FrozenMaterial.LoadSynchronous())
            {
                Mesh->SetMaterial(0, IceMat);
            }
        }
        else if (Mesh && bFrozenApplied && OriginalMaterial)
        {
            Mesh->SetMaterial(0, OriginalMaterial);
        }
        if (!IceComp)
        {
            USceneComponent* Attach = Mesh ? static_cast<USceneComponent*>(Mesh) : (GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
            IceComp = MatPresCreateAttachedNiagara(GetOwner(), FrozenEffect.LoadSynchronous(), Attach);
        }
        if (IceComp)
        {
            IceComp->SetRelativeScale3D(FVector(0.5f + Fraction * 1.5f));
        }
    }
    else
    {
        if (bFrozenApplied && Mesh)
        {
            Mesh->SetMaterial(0, OriginalMaterial);
        }
        // LOG-44 addendum: while molten or incandescent is active it owns
        // OriginalMaterial (a body is either freezable or high-melt, never both) —
        // don't drop the captured base material out from under the thermal restore.
        if (!bMoltenApplied && !bHotApplied)
        {
            OriginalMaterial = nullptr;
        }
        bFrozenApplied = false;
        if (IceComp)
        {
            IceComp->DestroyComponent();
            IceComp = nullptr;
        }
    }
}

void UMaterialStatePresentationComponent::SetMolten(float Fraction)
{
    Fraction = FMath::Clamp(Fraction, 0.f, 1.f);
    if (Fraction > 0.01f)
    {
        if (!bMoltenApplied)
        {
            // If the hot-solid glow already captured the base, reuse it (the mesh
            // currently shows the glow MID, not the true base material).
            if (Mesh && !bHotApplied)
            {
                OriginalMaterial = Mesh->GetMaterial(0);
                OriginalMoltenScale = Mesh->GetRelativeScale3D();
            }
            bMoltenApplied = true;
        }
        // Flow/slump: past the fusion plateau the melt spreads into a puddle and sags,
        // proportional to the liquid fraction — a gradual collapse, not a binary switch.
        if (Mesh)
        {
            const double Height = 1.0 - 0.55 * Fraction;
            // AM-02: the slice registry transforms hulls by this same root.
            // A presentation slump must have unit determinant at fixed density.
            const bool bCarrier = GetOwner() && GetOwner()->GetRootComponent() == Mesh.Get()
                && GetOwner()->ActorHasTag(TEXT("SliceConserveVolume"));
            const double Width = bCarrier ? 1.0 / FMath::Sqrt(Height) : 1.0 + 0.4 * Fraction;
            Mesh->SetRelativeScale3D(OriginalMoltenScale * FVector(Width, Width, Height));
        }
        // Lava skin blends in past half melt; below that the base material shows
        // through the sag (mirrors the frozen ice override).
        if (Mesh && Fraction > 0.5f)
        {
            if (UMaterialInterface* MoltenMat = MoltenMaterial.LoadSynchronous())
            {
                Mesh->SetMaterial(0, MoltenMat);
            }
        }
        else if (Mesh && OriginalMaterial)
        {
            Mesh->SetMaterial(0, OriginalMaterial);
        }
        // Animated molten flow: lava particles grow with the liquid fraction so the
        // phase change reads as FLOWING, not a static glowing solid.
        if (!MoltenFlowComp)
        {
            USceneComponent* Attach = Mesh ? static_cast<USceneComponent*>(Mesh) : (GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
            MoltenFlowComp = MatPresCreateAttachedNiagara(GetOwner(), MoltenFlowEffect.LoadSynchronous(), Attach);
        }
        if (MoltenFlowComp)
        {
            MoltenFlowComp->SetRelativeScale3D(FVector(0.5f + Fraction * 1.5f));
        }
    }
    else
    {
        if (bMoltenApplied && Mesh)
        {
            Mesh->SetMaterial(0, OriginalMaterial);
            Mesh->SetRelativeScale3D(OriginalMoltenScale);
        }
        bMoltenApplied = false;
        if (MoltenFlowComp)
        {
            MoltenFlowComp->DestroyComponent();
            MoltenFlowComp = nullptr;
        }
    }
}

void UMaterialStatePresentationComponent::SetIncandescent(float TemperatureK, float MeltFraction)
{
    if (!Mesh)
    {
        return;
    }
    // The melt owns the material while liquid (lava flow); incandescence yields to it.
    if (MeltFraction > 0.01f)
    {
        bHotApplied = false;
        return;
    }
    if (TemperatureK >= 800.f)
    {
        // Hot solid: capture the base once (shared with the molten path), glow by T,
        // but hold the shape — incandescence is independent of the phase-driven flow.
        if (!bHotApplied && !bMoltenApplied)
        {
            OriginalMaterial = Mesh->GetMaterial(0);
            OriginalMoltenScale = Mesh->GetRelativeScale3D();
        }
        FLinearColor Color; float Emissive;
        MatPresBlackbody(TemperatureK, Color, Emissive);
        if (!HotMID)
        {
            if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Engine/SangiusTerra/Materials/Visuals/M_ST_Master.M_ST_Master")))
            {
                HotMID = UMaterialInstanceDynamic::Create(Base, this);
            }
        }
        if (HotMID)
        {
            HotMID->SetVectorParameterValue(FName(TEXT("Tint")), FLinearColor(0.08f, 0.06f, 0.05f));
            HotMID->SetScalarParameterValue(FName(TEXT("Roughness")), 0.6f);
            HotMID->SetScalarParameterValue(FName(TEXT("Metallic")), 0.f);
            HotMID->SetVectorParameterValue(FName(TEXT("EmissiveColor")), Color);
            HotMID->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), Emissive * 0.3f);
            Mesh->SetMaterial(0, HotMID);
        }
        Mesh->SetRelativeScale3D(OriginalMoltenScale);
        bHotApplied = true;
    }
    else if (bHotApplied)
    {
        Mesh->SetMaterial(0, OriginalMaterial);
        Mesh->SetRelativeScale3D(OriginalMoltenScale);
        bHotApplied = false;
    }
}

// LOG-44 feature 9: universal fluid behavior for any Liquid phase not on the hot-melt
// path (water, cool/low-melt liquids). Deforms the body (spread + sag) by a viscosity
// derived from the profile and attaches a flow Niagara. It does NOT override the
// material — water keeps its lake material, hot melt keeps lava via SetMolten — and
// never touches OriginalMaterial (owned by the frozen/molten paths).
void UMaterialStatePresentationComponent::SetFluid(float Fraction, const FMaterialProfile& Profile)
{
    Fraction = FMath::Clamp(Fraction, 0.f, 1.f);
    if (Fraction > 0.01f)
    {
        if (!bFluidApplied)
        {
            if (Mesh)
            {
                OriginalFluidScale = Mesh->GetRelativeScale3D();
            }
            bFluidApplied = true;
        }
        // Viscosity from density: runny liquids (low density, e.g. water) spread wide
        // and sag; dense/viscous liquids hold closer to their authored shape.
        const float Density = FMath::Max(Profile.Density_kgm3, 1.f);
        const float Viscosity = FMath::Clamp(Density / 2000.f, 0.2f, 1.f); // water~0.5, dense~1
        const float Spread = (1.f - Viscosity) * 0.3f * Fraction; // runny spreads more
        const float Sag = 0.25f * Fraction * (1.f - Viscosity * 0.5f);
        if (Mesh)
        {
            Mesh->SetRelativeScale3D(OriginalFluidScale * FVector(1.f + Spread, 1.f + Spread, FMath::Max(1.f - Sag, 0.4f)));
        }
        // Flow Niagara (liquid surface motion) grows with the liquid fraction.
        if (!FluidFlowComp)
        {
            USceneComponent* Attach = Mesh ? static_cast<USceneComponent*>(Mesh) : (GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
            FluidFlowComp = MatPresCreateAttachedNiagara(GetOwner(), FluidFlowEffect.LoadSynchronous(), Attach);
        }
        if (FluidFlowComp)
        {
            FluidFlowComp->SetRelativeScale3D(FVector(0.5f + Fraction));
        }
    }
    else
    {
        if (bFluidApplied && Mesh)
        {
            Mesh->SetRelativeScale3D(OriginalFluidScale);
        }
        bFluidApplied = false;
        if (FluidFlowComp)
        {
            FluidFlowComp->DestroyComponent();
            FluidFlowComp = nullptr;
        }
    }
}

// === Feature 17: cast->water reaction (additive layer) =====================
// The phase system already owns the physics: URunePhysicsComponent::ApplyCast
// feeds cast heat into UMaterialStateComponent (LOG-44 F1), so fire warms/boils
// and ice freezes water through the enthalpy model, and Refresh() above already
// manifests the freeze (SetFrozen -> M_Snow) and liquid flow (SetFluid). This
// layer adds the liquid IMPACT read: splash/ripple on any cast, steam on fire.
// It never re-injects observation heat (that would double-count the ledger).

void UMaterialStatePresentationComponent::EnableWaterCastReaction()
{
    bWaterCastReaction = true;
    if (bWaterCastBound)
    {
        return;
    }
    AActor* Owner = GetOwner();
    URunePhysicsComponent* Physics = Owner ? Owner->FindComponentByClass<URunePhysicsComponent>() : nullptr;
    if (!Physics)
    {
        return;
    }
    TArray<FSoftObjectPath> Effects;
    if(!WaterSplashEffect.IsNull()) Effects.Add(WaterSplashEffect.ToSoftObjectPath());
    if(!WaterSteamEffect.IsNull()) Effects.AddUnique(WaterSteamEffect.ToSoftObjectPath());
    if(!Effects.IsEmpty() && !Owner->IsNetMode(NM_DedicatedServer))
        WaterEffectsLoad=UAssetManager::GetStreamableManager().RequestAsyncLoad(Effects);
    WaterCastHandle = Physics->OnRuneCastObserved.AddUObject(
        this, &UMaterialStatePresentationComponent::HandleWaterCastObserved);
    WaterCastSource = Physics;
    bWaterCastBound = true;
}

void UMaterialStatePresentationComponent::HandleWaterCastObserved(const FRuneCastObservation& Observed)
{
    AActor* Owner = GetOwner();
    if (!Owner || !IsValid(Owner) || Owner->IsHidden())
    {
        return;
    }
    // Lead rune (chain[0], same convention as the caster) -> authored school.
    EElement School = EElement::None;
    if (Observed.Chain.Num() > 0)
    {
        if (const URuneData* LeadData = URuneDataRegistry::GetRuneData(Observed.Chain[0].Id))
        {
            School = LeadData->Element;
        }
    }
    // Impact at the water surface top (the observation carries no hit point).
    FVector ImpactLocation = Owner->GetActorLocation();
    if (Mesh)
    {
        ImpactLocation.Z = Mesh->Bounds.Origin.Z + Mesh->Bounds.BoxExtent.Z;
    }
    // 0 extra joules: ApplyCast already routed the enthalpy heat/cold.
    ReactToWaterImpact(School, 0.f, ImpactLocation);
}

void UMaterialStatePresentationComponent::ReactToWaterImpact(EElement School, float ExtraEnergyJoules, const FVector& ImpactLocation)
{
    AActor* Owner = GetOwner();
    if (!Owner || !IsValid(Owner))
    {
        return;
    }
    ++WaterImpactCount;
    // Splash/ripple on every cast impact — the liquid reads as disturbed.
    if(auto* Water=URuneShallowWaterSubsystem::Get(GetWorld()))
    {
        const int32 Grant=Water->IsSplashPresenterEnabled()?Water->ReserveSplashBurst(ImpactLocation,10):0;
        if(Grant>0) SpawnWaterTransient(WaterSplashEffect,ImpactLocation,2.f,.75f,false,Grant);
    }
    if (School == EElement::Fire)
    {
        // Steam manifests the evaporation tendency the enthalpy model computes.
        SpawnWaterTransient(WaterSteamEffect, ImpactLocation + FVector(0.f, 0.f, 30.f), 2.5f, 2.5f, /*bSteam*/ true);
    }
    // Explicit extra energy (direct callers/tests): route through the phase system.
    if (ExtraEnergyJoules != 0.f)
    {
        if (!IsValid(Material))
        {
            Material = Owner->FindComponentByClass<UMaterialStateComponent>();
        }
        if (IsValid(Material))
        {
            Material->ApplyHeatEnergy(ExtraEnergyJoules);
        }
    }
    // Manifest the achieved state now (freeze overlay / fluid flow), not next tick.
    Refresh();
}

void UMaterialStatePresentationComponent::SpawnWaterTransient(const TSoftObjectPtr<UNiagaraSystem>& Effect,
    const FVector& WorldLocation, float Scale, float LifetimeSeconds, bool bSteam, int32 Units)
{
    USceneComponent* Attach = GetOwner() ? GetOwner()->GetRootComponent() : nullptr;
    auto& RecentEffects=bSteam?WaterSteamComps:WaterSplashComps;
    auto& RecentTimes=bSteam?WaterSteamTimes:WaterSplashTimes;
    if(!RecentEffects.IsEmpty())
    {
        auto* Existing=RecentEffects.Last().Get();
        if(IsValid(Existing) && Existing->GetAsset()==Effect.Get() &&
           FVector::DistSquared(Existing->GetComponentLocation(),WorldLocation)<=1600.)
        {
            if(!bSteam) URuneWaterSplashPresenter::ConfigureRate(*Existing,Units,LifetimeSeconds);
            RecentTimes.Last()=LifetimeSeconds;
            if(!Existing->IsActive()) Existing->Activate(true);
            return;
        }
    }
    UNiagaraSystem* System = Effect.Get();
    auto& Pending=bSteam?PendingSteam:PendingSpray;
    Pending.RemainingS=0.f;
    if(!System && Attach && WaterEffectsLoad && !WaterEffectsLoad->HasLoadCompleted())
    {
        Pending={WorldLocation,LifetimeSeconds,Scale,Units};
        return;
    }
    if (!System || !Attach)
    {
        return;
    }
    // Direct component creation (same headless-safe idiom as the persistent
    // effects above): SpawnSystemAtLocation pre-culls/pools in automation.
    UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(GetOwner());
    if (!Comp)
    {
        return;
    }
    Comp->SetAutoActivate(false);
    Comp->SetAsset(System);
    if(!bSteam) URuneWaterSplashPresenter::ConfigureRate(*Comp,Units,FMath::Max(.25f,LifetimeSeconds));
    Comp->SetupAttachment(Attach);
    Comp->RegisterComponent();
    Comp->SetWorldLocation(WorldLocation);
    Comp->SetRelativeScale3D(FVector(Scale));
    Comp->Activate(true);

    TArray<TObjectPtr<UNiagaraComponent>>& Comps = bSteam ? WaterSteamComps : WaterSplashComps;
    TArray<float>& Times = bSteam ? WaterSteamTimes : WaterSplashTimes;
    // Bounded burst count: drop the oldest if a rapid chain floods the surface.
    if (Comps.Num() >= 8)
    {
        if (Comps[0])
        {
            Comps[0]->DestroyComponent();
        }
        Comps.RemoveAt(0);
        Times.RemoveAt(0);
    }
    Comps.Add(Comp);
    Times.Add(LifetimeSeconds);
}

void UMaterialStatePresentationComponent::TickWaterTransients(float DeltaSeconds)
{
    auto Age = [DeltaSeconds](TArray<TObjectPtr<UNiagaraComponent>>& Comps, TArray<float>& Times)
    {
        for (int32 i = Comps.Num() - 1; i >= 0; --i)
        {
            Times[i] -= DeltaSeconds;
            if (Times[i] <= 0.f || !Comps[i])
            {
                if (Comps[i])
                {
                    Comps[i]->DestroyComponent();
                }
                Comps.RemoveAt(i);
                Times.RemoveAt(i);
            }
        }
    };
    Age(WaterSplashComps, WaterSplashTimes);
    Age(WaterSteamComps, WaterSteamTimes);
    auto Flush=[this,DeltaSeconds](FPendingWaterEffect& Pending,bool Steam)
    {
        if(Pending.RemainingS<=0.f) return;
        Pending.RemainingS-=DeltaSeconds;
        if(Pending.RemainingS<=0.f || !WaterEffectsLoad || !WaterEffectsLoad->HasLoadCompleted()) return;
        const auto Ready=Pending;
        Pending.RemainingS=0.f;
        SpawnWaterTransient(Steam?WaterSteamEffect:WaterSplashEffect,Ready.Position,Ready.Scale,
            Ready.RemainingS,Steam,Ready.Units);
    };
    Flush(PendingSpray,false);
    Flush(PendingSteam,true);
}

void UMaterialStatePresentationComponent::CleanupWaterTransients()
{
    for (TObjectPtr<UNiagaraComponent>& Comp : WaterSplashComps)
    {
        if (Comp)
        {
            Comp->DestroyComponent();
        }
    }
    for (TObjectPtr<UNiagaraComponent>& Comp : WaterSteamComps)
    {
        if (Comp)
        {
            Comp->DestroyComponent();
        }
    }
    PendingSpray={};
    PendingSteam={};
    WaterSplashComps.Reset();
    WaterSplashTimes.Reset();
    WaterSteamComps.Reset();
    WaterSteamTimes.Reset();
}

bool UMaterialStatePresentationComponent::IsWaterSplashActive() const
{
    for (const TObjectPtr<UNiagaraComponent>& Comp : WaterSplashComps)
    {
        if (Comp)
        {
            return true;
        }
    }
    return false;
}

bool UMaterialStatePresentationComponent::IsWaterSteamActive() const
{
    for (const TObjectPtr<UNiagaraComponent>& Comp : WaterSteamComps)
    {
        if (Comp)
        {
            return true;
        }
    }
    return false;
}