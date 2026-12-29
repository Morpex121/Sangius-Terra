// Rune caster: turns a pending rune chain into a physical effect on a traced
// target, pays for it through the resonance channel, and coordinates the
// two-phase room payment used by ARunePhysicsTestRoom.
//
// Recovered 2026-11-16 after the file was truncated to a single newline. The
// public contract is the header; the room payment protocol is reconstructed
// against UResonanceComponent::FRoomPreparedDebit and the call sites in
// RunePhysicsTestRoom.cpp.

#include "RuneCasterComponent.h"
#include "Magic/CanonicalSpells.h"
#include "World/TerraWorldFrame.h"
#include "Physics/EMNetworkSubsystem.h"
#include "DrawDebugHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"

#include "Magic/CastPresentationComponent.h"
#include "RuneLoadoutComponent.h"
#include "ResonanceComponent.h"
#include "RuneMatrix.h"
#include "RuneEffectSolver.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Terrain/StTerrainWorld.h"
#include "GravityWellActor.h"
#include "RuneTokenTrace.h"
#include "Data/RuneDataRegistry.h"
#include "Data/RuneData.h"
#include "RuneSchoolVfx.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "RunePhysicsComponent.h"
#include "RuneVoxelBlock.h"
#include "HealthComponent.h"
#include "Materials/FractureGC.h"
#include "SliceRouter.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialProfile.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "TimerManager.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"
#include "Engine/Texture2D.h"

DEFINE_LOG_CATEGORY_STATIC(LogRuneCastPresentation, Log, All);

static bool TerraR3InThermalRadius(const FVector& Hit, const FVector& Position, double RadiusSquared)
{
    return FVector::DistSquared(Hit,Position) <= RadiusSquared;
}
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraR3Radius, "Game.Central.R3Radius", EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FTerraR3Radius::RunTest(const FString&)
{
    const FVector Origin(30.,-70.,8.);
    TestTrue(TEXT("inside"),TerraR3InThermalRadius(Origin,Origin+FVector(495.37,0,0),250000.));
    TestTrue(TEXT("inclusive"),TerraR3InThermalRadius(Origin,Origin+FVector(300,400,0),250000.));
    TestFalse(TEXT("outside"),TerraR3InThermalRadius(Origin,Origin+FVector(0,0,505.37),250000.));
    return true;
}
#endif
static TAutoConsoleVariable<int32> CVarRuneCastVFX(
    TEXT("r.Rune.CastVFX"),
    1,
    TEXT("Draw the accepted-cast Niagara effect (1 on, 0 off)."),
    ECVF_Default);

// OWNER FEATURE 14: runtime kill-switch for penetration (single-target recoverable).
static TAutoConsoleVariable<int32> CVarRunePenetratingCast(
    TEXT("r.Rune.PenetratingCast"),
    1,
    TEXT("Propagate accepted casts along the aim path (1 on, 0 single-target)."),
    ECVF_Default);

namespace
{
    // OWNER FEATURE 14 (unity-blob: PenCast* prefix). Step past an impact point so
    // the next trace starts beyond the surface just hit; the hit actor is ignored.
    constexpr float PenCastTraceStepCm = 5.0f;

    // A lake's single material profile represents the whole REST volume.
    // Route direct and penetrating thermal hits to the same local reservoir.
    // A refused local deposit must never fall back to heating the entire lake.
    FRuneCastOutcome PenCastApplyHit(AActor* Target, const TArray<FRune>& Chain, const FRuneCastContext& Context)
    {
        if (Chain.Num() == 1 && (Chain[0].Id == ERuneId::Isa || Chain[0].Id == ERuneId::Fehu))
        {
            if (AStTerrainLakeVolume* Lake = Cast<AStTerrainLakeVolume>(Target))
            {
                FRuneCastOutcome Outcome;
                if (!IsValid(Lake) || Lake->ActorHasTag(TEXT("Indestructible")) ||
                    (Lake->HasNetOwner() && !Lake->HasAuthority())) { return Outcome; }
                if (!URuneEffectSolver::ValidateChain(Chain))
                {
                    Outcome.bRejected = true;
                    return Outcome;
                }
                const auto* State = Lake->FindComponentByClass<UMaterialStateComponent>();
                if (!State) { return Outcome; }
                // A globally frozen lake still needs the ordinary bulk thaw path.
                if (State->GetPhase() != EMaterialPhase::Solid)
                {
                    Outcome.bStateChangeApplied = Lake->ApplyLocalThermalRune(Chain[0].Id,
                        Context.HitPosition, Context.CastDirection, Chain[0].Magnitude);
                    return Outcome;
                }
            }
        }
        return URuneMatrix::CastChainAtActorDetailed(Target, Chain, Context);
    }

    // Resolves the material profile used to price penetration: the live material
    // state first (authoritative density/threshold), then the rune-physics material
    // profile, else a default (stone-like) profile.
    FMaterialProfile PenCastTargetProfile(const AActor* Target)
    {
        if (Target)
        {
            if (const UMaterialStateComponent* Material = Target->FindComponentByClass<UMaterialStateComponent>())
            {
                return Material->Profile;
            }
            if (const URunePhysicsComponent* Physics = Target->FindComponentByClass<URunePhysicsComponent>())
            {
                return Physics->GetMaterialProfile();
            }
        }
        return FMaterialProfile{};
    }

    // OWNER universal fracture (unity-blob: UnivFract* prefix). The cut rune
    // (RuneCutMapping::IsCutRune, Claw) DIRECTLY shatters the aimed object into
    // source-mesh shards — no thermal shock required. Same production backend
    // as the thermal/impact branches: FractureGCProductionFracture (GC cut of
    // the target's own mesh along the aim + material + live T/Phase/Charge
    // inheritance + burst + crumble), voxel source-mesh debris fallback.
    // Creatures keep the cast damage channel; room items keep the room fracture
    // dispatch; voxel terrain scatters itself; Indestructible shells refuse.
    // Returns true only when shards were actually produced (the source is
    // retired — hidden, simulation stopped — exactly then, never on refusal).
    bool UnivFractCutTarget(AActor* Target, const FVector& HitPoint, const FVector& AimDirection, float Resonance, TArray<AActor*>& NewPieces, float TollUnits)
    {
        if (!Target || Target->IsHidden() || Target->ActorHasTag(FName(TEXT("Indestructible"))))
        {
            return false;
        }
        if (!Target->FindComponentByClass<UMaterialStateComponent>())
        {
            return false;
        }
        if (Target->FindComponentByClass<UHealthComponent>()
            || Cast<ARuneVoxelBlock>(Target) || Cast<ARunePhysicsTestItem>(Target))
        {
            return false;
        }
        // TREE-REBUILD: a compound source is ONE procedural mesh (PMC root); the
        // static-mesh guard below only fits simple carriers. Compounds skip it.
        if (!SliceRouter::IsCompound(Target))
        {
            const UStaticMeshComponent* MeshComp = Target->FindComponentByClass<UStaticMeshComponent>();
            if (!MeshComp || !MeshComp->GetStaticMesh())
            {
                return false;
            }
        }
        FVector Aim = AimDirection.GetSafeNormal();
        if (Aim.IsNearlyZero())
        {
            Aim = FVector::ForwardVector;
        }
        const FVector Point = HitPoint.IsNearlyZero() ? Target->GetActorLocation() : HitPoint;
        // The procedural cut shares the price of this hit. Propagation
        // charges that toll once, never a second debit for the fragments.
        SliceRouter::FCutWork Work;
        Work.LimitJ=double(FMath::Min(TollUnits,RunePhysicsTuning::CastEnergyBudget(Resonance)))*
            RunePhysicsTuning::CastEnergyJoulesPerUnit;
        auto* Request=FTerraWorldFrame::Get(Target->GetWorld())?&Work:nullptr;
        if(Request && (!(Work.LimitJ>=0.) || !FMath::IsFinite(Work.LimitJ))) return false;
        if (SliceRouter::TrySlice(Target, Point, Aim, Resonance, nullptr, &NewPieces,Request)) return true;
        if(Work.bRejected) return false;
        if (SliceRouter::IsProcedural(Target)) return false;
        FractureGC::FRuneGcCutResult Cut;
        const int32 Spawned = FractureGC::FractureGCProductionFracture(Target, Point, Aim, 4, &Cut);
        if (Spawned <= 0 && !ARuneVoxelBlock::SpawnFractureDebris(Target, Target->GetWorld()))
        {
            return false;
        }
        Target->SetActorHiddenInGame(true);
        if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(Target->GetRootComponent()))
        {
            RootPrim->SetSimulatePhysics(false);
        }
        UE_LOG(LogTemp, Display, TEXT("UNIVFRACT-CUT target=%s gc=%d point=%s aim=%s"),
            *Target->GetName(), Spawned, *Point.ToString(), *Aim.ToString());
        return true;
    }
}

URuneCasterComponent::URuneCasterComponent()
{
    // Casting itself is event driven; no per-frame work.
    PrimaryComponentTick.bCanEverTick = false;

    // Default chain so a fresh caster has something meaningful to fire.
    CurrentChain.Runes.Add(FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector });
    CurrentChain.Runes.Add(FRune{ ERuneId::Isa, 1.0f, FVector::ZeroVector });
}

void URuneCasterComponent::BeginPlay()
{
    Super::BeginPlay();

    if (RoomCasterEpoch < MAX_uint64)
    {
        ++RoomCasterEpoch;
    }
    bRoomCasterActive = true;

    Loadout = GetOwner() ? GetOwner()->FindComponentByClass<URuneLoadoutComponent>() : nullptr;
    if (!Loadout)
    {
        UE_LOG(LogRuneCastPresentation, Warning,
            TEXT("RuneCaster: no URuneLoadoutComponent on %s"),
            *GetNameSafe(GetOwner()));
    }

    if (GetNetMode() != NM_DedicatedServer)
    {
        if (!AcceptedCastEffect.IsNull() && FPackageName::DoesPackageExist(AcceptedCastEffect.ToSoftObjectPath().GetLongPackageName()))
        {
            AcceptedCastEffectLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(
                AcceptedCastEffect.ToSoftObjectPath(),
                FStreamableDelegate::CreateWeakLambda(this, [this]()
                {
                    LoadedAcceptedCastEffect = AcceptedCastEffect.Get();
                    if (!LoadedAcceptedCastEffect)
                    {
                        UE_LOG(LogRuneCastPresentation, Warning,
                            TEXT("RuneCaster: cast effect failed to load"));
                    }
                }));
        }

        CacheRunePresentation();
    }

    // CS3: per-speed presentation is a separate responsibility (CANON 7-8).
    // Created for every net mode: the interrupt refund is gameplay accounting,
    // not only cosmetics. The component auto-names itself.
    if (!CastPresentation && GetOwner())
    {
        CastPresentation = NewObject<UCastPresentationComponent>(GetOwner());
        GetOwner()->AddInstanceComponent(CastPresentation);
        CastPresentation->RegisterComponent();
    }
}

void URuneCasterComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    RevokeRoomCasterAuthority();

    if (PresentationLoad.IsValid())
    {
        PresentationLoad->ReleaseHandle();
        PresentationLoad.Reset();
    }
    if (AcceptedCastEffectLoad.IsValid())
    {
        AcceptedCastEffectLoad->ReleaseHandle();
        AcceptedCastEffectLoad.Reset();
    }

    Super::EndPlay(Reason);
}

void URuneCasterComponent::OnUnregister()
{
    RevokeRoomCasterAuthority();
    Super::OnUnregister();
}

bool URuneCasterComponent::ApplyWorldThermalEffects(
    const TArray<FRune>& Chain, const FRuneCastContext& Context, const AActor* DirectHit)
{
    UWorld* World = GetWorld();
    if (!World || !IsValid(DirectHit))
    {
        return false;
    }

    constexpr float WorldThermalRadiusCm = 500.f;
    constexpr int32 MaxWorldThermalTargets = 16;
    const FName ThermalTargetTag(TEXT("RuneWorldThermalTarget"));
    TArray<FRune> ThermalChain;
    ThermalChain.Reserve(Chain.Num());
    for (const FRune& Rune : Chain)
    {
        if (Rune.Id == ERuneId::Fehu || Rune.Id == ERuneId::Isa)
        {
            ThermalChain.Add(Rune);
        }
    }
    if (ThermalChain.Num() == 0)
    {
        return false;
    }

    const float RadiusSquared = FMath::Square(WorldThermalRadiusCm);
    if (CVarRuneCastVFX.GetValueOnGameThread() != 0 && World->GetNetMode()!=NM_DedicatedServer)
    {
        const FColor Hue = ThermalChain[0].Id == ERuneId::Isa ? FColor(65,205,255) : FColor(255,120,32);
        DrawDebugCircle(World, Context.HitPosition+FVector(0,0,3), WorldThermalRadiusCm, 96, Hue, false, .65f, 0, 2.f,
            FVector::ForwardVector, FVector::RightVector, false);
    }
    int32 AffectedTargets = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Target = *It;
        if (!IsValid(Target) || Target == DirectHit || Target->IsHidden()
            || Target->ActorHasTag(FName(TEXT("Indestructible")))
            || !Target->ActorHasTag(ThermalTargetTag))
        {
            continue;
        }
        if (!TerraR3InThermalRadius(Context.HitPosition, Target->GetActorLocation(), RadiusSquared))
        {
            continue;
        }
        URunePhysicsComponent* Physics = Target->FindComponentByClass<URunePhysicsComponent>();
        UMaterialStateComponent* Material = Target->FindComponentByClass<UMaterialStateComponent>();
        if (!Physics || !Material)
        {
            continue;
        }

        FRuneCastContext NearbyContext = Context;
        NearbyContext.HitPosition = Target->GetActorLocation();
        NearbyContext.HitComponent = Cast<UPrimitiveComponent>(Target->GetRootComponent());
        const FMaterialProfile Before = Material->Profile;
        const FRuneCastOutcome Outcome =
            URuneMatrix::CastChainAtActorDetailed(Target, ThermalChain, NearbyContext);
        const FMaterialProfile& After = Material->Profile;
        if (FParse::Param(FCommandLine::Get(),TEXT("TerraTrace")))
        {
            UE_LOG(LogTemp, Display, TEXT("R3_CAUSE kind=Area frame=%llu time=%.6f src=%s dst=%s cm=%.6f J=%.9g"),
                uint64(GFrameCounter),World->GetTimeSeconds(),*DirectHit->GetName(),*Target->GetName(),
                FVector::Dist(Context.HitPosition, Target->GetActorLocation()),After.InternalEnergy_J-Before.InternalEnergy_J);
        }
        const bool bThermalStateChanged = Outcome.AnyEffect()
            && (Before.Temperature_K != After.Temperature_K
                || Before.InternalEnergy_J != After.InternalEnergy_J
                || Before.Phase != After.Phase
                || Before.SolidFraction != After.SolidFraction);
        if (bThermalStateChanged && ++AffectedTargets >= MaxWorldThermalTargets)
        {
            break;
        }
    }
    return AffectedTargets > 0;
}

bool URuneCasterComponent::CastAtCursor()
{
    if(const auto* Scene=FTerraWorldFrame::Get(GetWorld()); Scene && !Scene->CanSimulate())
    {
        OnCastFeedback.Broadcast(false,ERuneId::Fehu,0,nullptr,TEXT("World state unavailable"),FVector::ZeroVector);
        return false;
    }
    OnCastRequested.Broadcast();
    const auto NotifyCast = [this](bool bAccepted, ERuneId InLead, int32 InLength,
        AActor* InHitActor, const FString& InReason, const FVector& InHitPos)
    {
        OnCastFeedback.Broadcast(bAccepted, InLead, InLength, InHitActor, InReason, InHitPos);
    };
    if (bRoomDispatch || RoomReservationId)
    {
        UE_LOG(LogTemp, Display, TEXT("RUNECAST-ABORT roomdispatch=%d reservation=%llu"), bRoomDispatch, RoomReservationId);
        NotifyCast(false, ERuneId::Fehu, 0, nullptr, TEXT("Cast busy (room reservation active)"), FVector::ZeroVector);
        return false;
    }
    if (!Loadout)
    {
        // The owner may register its loadout after this component begins play
        // (runtime-added components, deferred spawn). Re-resolve instead of
        // hard-failing on a stale cache.
        Loadout = GetOwner() ? GetOwner()->FindComponentByClass<URuneLoadoutComponent>() : nullptr;
    }
    if (!Loadout)
    {
        UE_LOG(LogRuneCastPresentation, Warning, TEXT("RuneCaster: no URuneLoadoutComponent on owner"));
        NotifyCast(false, ERuneId::Fehu, 0, nullptr, TEXT("No rune loadout on caster"), FVector::ZeroVector);
        return false;
    }

    TArray<FRune> Chain = Loadout->GetPendingChain();
    // LOG-44 playtest fix (bug 4): the HUD sockets are the quick-cast loadout. When
    // no explicit ritual chain is built (Tab grid), cast the socket runes up to the
    // resonance cast limit so Q fires instead of stalling on an empty chain ("руны
    // висят в трее"). An explicit chain always takes precedence.
    if (Chain.Num() == 0)
    {
        const int32 MaxLen = FMath::Clamp(Loadout->GetMaxChainLength(), 1, 5);
        for (int32 SlotIndex = 0; SlotIndex < MaxLen; ++SlotIndex)
        {
            FRune SocketRune;
            SocketRune.Id = Loadout->GetSlotRune(SlotIndex);
            SocketRune.Magnitude = 1.0f;
            Chain.Add(SocketRune);
        }
    }
    if (Chain.Num() == 0)
    {
        UE_LOG(LogTemp, Display, TEXT("RUNECAST-ABORT emptychain"));
        NotifyCast(false, ERuneId::Fehu, 0, nullptr, TEXT("Empty chain"), FVector::ZeroVector);
        return false;
    }

    const ERuneId LeadRune = Chain[0].Id;

    UResonanceComponent* Resonance =
        GetOwner() ? GetOwner()->FindComponentByClass<UResonanceComponent>() : nullptr;
    if (Resonance)
    {
        // Magnitudes are validated side-effect free BEFORE the matrix runs, so a
        // rejected chain never produces a free effect.
        EResonanceRejection Reason = EResonanceRejection::EmptyChain;
        if (!Resonance->ValidateChain(Chain, Reason))
        {
            Resonance->ReportInvalidChain(Reason);
            const TCHAR* ReasonText = Reason == EResonanceRejection::ChainLength ? TEXT("Chain length out of range")
                : Reason == EResonanceRejection::RuneMagnitude ? TEXT("Rune magnitude out of range")
                : TEXT("Empty chain");
            NotifyCast(false, LeadRune, Chain.Num(), nullptr, ReasonText, FVector::ZeroVector);
            return false;
        }

        // Cast speed gate (CANON 7): chain length must fit the current throughput.
        const FRuneCastLimits Limits = Resonance->GetCastLimits();
        const ECastSpeed Resolved = RuneCastSpeed::ResolveSpeed(Chain.Num(), Limits);
        if (Resolved == ECastSpeed::None)
        {
            UE_LOG(LogRuneCastPresentation, Warning,
                TEXT("RuneCaster: chain %d exceeds limits (impulse %d cast %d ritual %d)"),
                Chain.Num(), Limits.ImpulseMaxChain, Limits.CastMaxChain, Limits.RitualMaxChain);
            NotifyCast(false, LeadRune, Chain.Num(), nullptr,
                FString::Printf(TEXT("Chain %d exceeds resonance limits (max impulse %d)"),
                    Chain.Num(), Limits.ImpulseMaxChain), FVector::ZeroVector);
            return false;
        }
        PendingCastSpeed = Resolved;
    }
    else
    {
        PendingCastSpeed = ECastSpeed::Impulse;
    }

    // CS3 presentation hook: read-only capture of the channel before payment so
    // an interrupted ritual can refund 50% (CANON 7). Does not affect admission.
    PresentationChannelBefore = Resonance ? Resonance->GetCurrentChannel() : 0.f;

    APawn* OwnerPawn = Cast<APawn>(GetOwner());
    if (!OwnerPawn)
    {
        NotifyCast(false, LeadRune, Chain.Num(), nullptr, TEXT("No possessed pawn"), FVector::ZeroVector);
        return false;
    }

    APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController());
    if (!PC)
    {
        NotifyCast(false, LeadRune, Chain.Num(), nullptr, TEXT("No player controller"), FVector::ZeroVector);
        return false;
    }

    FVector CamLoc;
    FRotator CamRot;
    PC->GetPlayerViewPoint(CamLoc, CamRot);

    const FVector TraceEnd = CamLoc + CamRot.Vector() * TraceDistance;

    FCollisionQueryParams Params;
    Params.AddIgnoredActor(OwnerPawn);

    FHitResult Hit;
    // Playtest reachability: a thin line trace missed tree trunks/rocks unless the
    // crosshair was pixel-perfect (casts logged hitting the floor). A modest sphere
    // sweep makes aiming forgiving so chops/impacts land on props near the crosshair.
    bool bHit = GetWorld()->SweepSingleByChannel(Hit, CamLoc, TraceEnd, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(60.f), Params);

    // Room seam: a certified item inside a physics room can win over the raw hit.
    for (TActorIterator<ARunePhysicsTestRoom> It(GetWorld()); It; ++It)
    {
        if (It->PublicationExcluded())
        {
            NotifyCast(false, LeadRune, Chain.Num(), nullptr, TEXT("Physics room excluded"), FVector::ZeroVector);
            return false;
        }
        ARunePhysicsTestItem* Item = nullptr;
        double Distance = 0;
        FVector Normal = FVector::ZeroVector;
        uint32 Key = 0;
        if (It->TraceRoomVisibility(CamLoc, TraceEnd, Params, Item, Distance, Normal, Key) && Item &&
            (!bHit || Distance <= Hit.Distance))
        {
            Hit = FHitResult(Item, nullptr, CamLoc + CamRot.Vector() * Distance, Normal);
            Hit.Distance = Distance;
            bHit = true;
        }
    }

    if (LeadRune == ERuneId::Claw || LeadRune == ERuneId::Fehu || LeadRune == ERuneId::Isa)
    {
        const FVector TreeEnd = bHit ? CamLoc + CamRot.Vector() * Hit.Distance : TraceEnd;
        for (TActorIterator<AStTerrainWorld> Terrain(GetWorld()); Terrain; ++Terrain)
        {
            if (Terrain->ActivateTreeOnRay(CamLoc, TreeEnd, Hit))
            {
                bHit = true;
                break;
            }
        }
    }

    if (!bHit || !Hit.GetActor())
    {
        UE_LOG(LogTemp, Display, TEXT("RUNECAST-ABORT nohit bHit=%d chain=%d cam=%s end=%s"),
            bHit, Chain.Num(), *CamLoc.ToString(), *TraceEnd.ToString());
        NotifyCast(false, LeadRune, Chain.Num(), nullptr, TEXT("No target in crosshair"), TraceEnd);
        return false;
    }

    FRuneCastContext Context;
    Context.CastDirection = CamRot.Vector();
    Context.HitPosition = Hit.ImpactPoint;
    Context.HitComponent = Hit.GetComponent();
    Context.HitBone = Hit.BoneName;
    Context.CasterActor = GetOwner();
    Context.CastSpeed = static_cast<uint8>(PendingCastSpeed);

    // An external provider may substitute the chain (environment adjustment).
    if (CastChainProvider.IsBound())
    {
        const TArray<FRune> Provided = CastChainProvider.Execute(Hit.ImpactPoint);
        if (Provided.Num() > 0)
        {
            Chain = Provided;
        }
    }

    // LOG-44 rework: world-space manifestations at the impact point, independent of
    // whether the hit actor carries rune physics. Casting Gebo/TheOne/Cosmos at the
    // floor still spawns a gravity well / star / black hole at the cast point.
    bool bWorldEffect = false;
    // LOG-44 addendum: cosmic sphere radius/lifetime scale with resonance (sqrt).
    const float CosmicResonance = Resonance ? Resonance->GetAvailableChannel() : 10.f;
    const float CosmicRadius = RunePhysicsTuning::CosmicRadiusUU(CosmicResonance);
    const float CosmicLife = RunePhysicsTuning::CosmicLifetimeS(CosmicResonance);
    // Thermal impacts also give feedback on inert targets. Share that cue
    // with accepted casts, once per school at this hit, independently of
    // the physical result and the LOG-43 payment gate.
    bool bFireShown = false;
    bool bIceShown = false;
    const auto ShowDirectImpact = [&](ERuneId Id)
    {
        if (Id == ERuneId::Fehu)
        {
            if (bFireShown) { return; }
            bFireShown = true;
        }
        else if (Id == ERuneId::Isa)
        {
            if (bIceShown) { return; }
            bIceShown = true;
        }
        PlayAcceptedCastEffect(Hit.ImpactPoint, Hit.ImpactNormal, Id);
    };
    if (UWorld* EffectWorld = GetWorld())
    {
        for (const FRune& EffectRune : Chain)
        {
            if (EffectRune.Id == ERuneId::Gebo)
            {
                bWorldEffect |= AGravityWellActor::SpawnWell(EffectWorld, Hit.ImpactPoint, 4000.f, 800.f, 10.f,
                    TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Mana.NS_Free_Spells_Aura_Mana"), 0) != nullptr; // LOG-44 cosmic: plain well
            }
            else if (EffectRune.Id == ERuneId::TheOne)
            {
                bWorldEffect |= AGravityWellActor::SpawnWell(EffectWorld, Hit.ImpactPoint, CosmicRadius, 2500.f, CosmicLife,
                    TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Buff_Fire.NS_Free_Spells_Buff_Fire"), 1) != nullptr; // LOG-44 cosmic: star sphere
            }
            else if (EffectRune.Id == ERuneId::Cosmos)
            {
                bWorldEffect |= AGravityWellActor::SpawnWell(EffectWorld, Hit.ImpactPoint, CosmicRadius, 6000.f, CosmicLife,
                    TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Soul.NS_Free_Spells_Aura_Soul"), 2) != nullptr; // LOG-44 cosmic: black-hole sphere
            }
            else if (EffectRune.Id == ERuneId::Fehu || EffectRune.Id == ERuneId::Isa)
            {
                ShowDirectImpact(EffectRune.Id);
            }
        }
    }

    if (ARunePhysicsTestItem* RoomItem = Cast<ARunePhysicsTestItem>(Hit.GetActor()))
    {
        const bool bAccepted = DispatchRoomCast(*RoomItem, Chain, Context);
        if (bAccepted)
        {
            ShowDirectImpact(Chain[0].Id);
        }
        NotifyCast(bAccepted, Chain[0].Id, Chain.Num(), Hit.GetActor(),
            bAccepted ? TEXT("cast accepted") : TEXT("Room rejected cast"), Hit.ImpactPoint);
        return bAccepted;
    }

    const auto* TraceMaterial = (LeadRune == ERuneId::Fehu || LeadRune == ERuneId::Isa)
        && FParse::Param(FCommandLine::Get(), TEXT("TerraTrace"))
        ? Hit.GetActor()->FindComponentByClass<UMaterialStateComponent>() : nullptr;
    const double BeforeK = TraceMaterial ? TraceMaterial->Profile.Temperature_K : 0.;
    const double BeforeJ = TraceMaterial ? TraceMaterial->Profile.InternalEnergy_J : 0.;
    // A single stellar field already heats the local ice cells in its radius.
    // Avoid a second, lake-wide matrix deposit on the same impact.
    const bool bFordField = bWorldEffect && Chain.Num() == 1 &&
        (LeadRune == ERuneId::TheOne || LeadRune == ERuneId::Cosmos) &&
        Hit.GetActor()->IsA<AStTerrainLakeVolume>() &&
        FParse::Param(FCommandLine::Get(), TEXT("TerraFord"));
    // The registered two-rune Lightning recipe is a current source. Avoid
    // simultaneous Fehu heating, secondary thermal hits and a second payment.
    const auto* Bolt=Chain.Num()==2 && Resonance && FTerraWorldFrame::Get(GetWorld())
        ? FCanonicalSpells::FindSpell(TEXT("Lightning")) : nullptr;
    auto* Circuit=Bolt ? GetWorld()->GetSubsystem<UEMNetworkSubsystem>() : nullptr;
    const bool bBolt=Circuit && Bolt->Chain.Num()==2 && Bolt->Magnitude>0.f &&
        Bolt->Chain[0]==Chain[0].Id && Bolt->Chain[1]==Chain[1].Id &&
        URuneEffectSolver::ValidateChain(Chain) && FMath::Min(Chain[0].Magnitude,Chain[1].Magnitude)>0.f &&
        Circuit->AcceptsCurrent(Hit.GetActor()) && Hit.GetActor()->HasAuthority() &&
        !Hit.GetActor()->ActorHasTag(TEXT("Indestructible"));
    const FRuneCastOutcome Outcome = (bFordField || bBolt) ? FRuneCastOutcome{} :
        PenCastApplyHit(Hit.GetActor(), Chain, Context);
    if (IsValid(TraceMaterial))
    {
        UE_LOG(LogTemp, Display, TEXT("TERRA_DIRECT target=%s lead=%d kg=%.4f beforeK=%.6f afterK=%.6f deltaJ=%.9g"),
            *GetNameSafe(Hit.GetActor()), int32(LeadRune), TraceMaterial->MassKg, BeforeK,
            TraceMaterial->Profile.Temperature_K, TraceMaterial->Profile.InternalEnergy_J - BeforeJ);
    }
    if(!bBolt) bWorldEffect |= ApplyWorldThermalEffects(Chain, Context, Hit.GetActor());
    // OWNER universal fracture: a lead CUT rune (Claw, RuneCutMapping) shatters
    // the aimed object directly into source-mesh shards — the most reachable
    // fracture path (no thermal shock / pre-heated fixture required). Runs AFTER
    // the school outcome so a thermal fracture from the same chain wins first
    // (the helper refuses an already-hidden source). A produced cut IS a physical
    // outcome, so it admits the cast through the LOG-43 no-effect gate.
    // A penetrating cast pays per original object. Its freshly cut pieces
    // are eligible targets only for subsequent casts, even in this frame.
    TArray<AActor*> InitialCutPieces;
    bool bCutFractured=false;
    if(RuneCutMapping::IsCutRune(Chain[0].Id))
    {
        const auto* CutData=URuneDataRegistry::GetRuneData(Chain[0].Id);
        const float Toll=RunePhysicsTuning::RuneCastEnergyCost(
            CutData?CutData->Element:EElement::None,PenCastTargetProfile(Hit.GetActor()));
        bCutFractured=UnivFractCutTarget(Hit.GetActor(),Hit.ImpactPoint,Context.CastDirection,
            CosmicResonance,InitialCutPieces,Toll);
    }
    const bool bCast = bBolt || Outcome.AnyEffect() || bWorldEffect || bCutFractured;
    // LOG-44 rework diagnostic: trace production casts in the PIE log.
    UE_LOG(LogTemp, Display, TEXT("RUNECAST hit=%s lead=%d n=%d effect=%d state=%d gravity=%d death=%d space=%d impact=%s"),
        Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("none"),
        Chain.Num() > 0 ? static_cast<int32>(Chain[0].Id) : -1, Chain.Num(), bCast,
        Outcome.bStateChangeApplied, Outcome.bGravityApplied, Outcome.bDeathApplied, Outcome.bSpaceApplied,
        *Hit.ImpactPoint.ToString());

    if (bCast)
    {
        if (Resonance)
        {
            if (!Resonance->TrySpend(Chain))
            {
                NotifyCast(false, Chain[0].Id, Chain.Num(), Hit.GetActor(),
                    TEXT("Resonance spend rejected"), Hit.ImpactPoint);
                return false;
            }

            // Per-speed void price (CANON 7). TrySpend charges the baseline;
            // this adds the difference the resolved speed implies.
            const FCastCost Cost = RuneCastSpeed::MakeCost(PendingCastSpeed);
            const float ExtraVoid =
                (Cost.VoidPerRune - RuneCastSpeed::ImpulseVoidPerRune) * Chain.Num();
            Resonance->AddVoidEnergy(FMath::Max(0.f, ExtraVoid));

            if (Cost.bZeroesResonance)
            {
                Resonance->ZeroChannel();
            }
        }

        if(bBolt && !FCanonicalSpells::InjectLightning(Hit.GetActor(),
            FMath::Min(Chain[0].Magnitude,Chain[1].Magnitude)/Bolt->Magnitude))
        {
            NotifyCast(false,LeadRune,Chain.Num(),Hit.GetActor(),TEXT("Circuit disconnected"),Hit.ImpactPoint);
            return false;
        }
        LastCastSpeed = PendingCastSpeed;
        Loadout->ClearChain();
        ShowDirectImpact(Chain[0].Id);
        StartCastPresentation(Chain);

        // LOG-44 addendum: every school leaves a token-trace; Knowledge rewards the
        // reveal with a resonance bonus; Illusion spawns a resonance-lived duplicate.
        const URuneData* LeadData = URuneDataRegistry::GetRuneData(Chain[0].Id);
        const EElement LeadSchool = LeadData ? LeadData->Element : EElement::None;
        RuneTokenTrace::SpawnSchoolToken(GetWorld(), Hit.ImpactPoint, LeadSchool);
        if (LeadSchool == EElement::Knowledge && Resonance)
        {
            Resonance->RefundChannel(5.0f);
        }
        if (LeadSchool == EElement::Illusion)
        {
            RuneTokenTrace::SpawnIllusionDuplicate(GetWorld(), Hit.GetActor(), CosmicLife);
        }

        // OWNER FEATURE 14: propagate the accepted cast along the aim path to further
        // targets using a separate energy budget derived from resonance. Runs once,
        // AFTER the single-target admission/payment above; it never re-pays or
        // re-applies to the first hit and never depletes resonance (LOG-43).
        if(!bBolt) PropagateCastAlongPath(Chain, CamLoc, CamRot.Vector(), Hit.GetActor(), Hit.ImpactPoint, Resonance, &InitialCutPieces);
    }

    NotifyCast(bCast, Chain[0].Id, Chain.Num(), Hit.GetActor(),
        bCast ? TEXT("cast accepted") : TEXT("No effect on this target"), Hit.ImpactPoint);
    return bCast;
}

// ---------------------------------------------------------------------------
// OWNER FEATURE 14: penetrating energy cast. A propagator OVER the existing
// rune/physics system: each additional target receives the SAME chain through
// URuneMatrix::CastChainAtActorDetailed (reusing the verified school outcomes),
// priced by its material against a resonance-derived energy budget. Resonance
// is never spent here (LOG-43); the budget is a separate penetration currency.
// ---------------------------------------------------------------------------
int32 URuneCasterComponent::PropagateCastAlongPath(
    const TArray<FRune>& Chain, const FVector& Origin, const FVector& Direction,
    AActor* InitialHit, const FVector& InitialHitPoint, UResonanceComponent* Resonance,
    const TArray<AActor*>* InitialCutPieces)
{
    LastPenetrationHits = 0;
    if (!bPenetratingCast || CVarRunePenetratingCast.GetValueOnGameThread() == 0)
    {
        return 0;
    }
    UWorld* World = GetWorld();
    if (Chain.Num() == 0 || !World || !InitialHit)
    {
        return 0;
    }
    const FVector Dir = Direction.GetSafeNormal();
    if (Dir.IsNearlyZero())
    {
        return 0;
    }

    const float ResonanceValue = Resonance ? Resonance->GetAvailableChannel() : 10.f;
    float Energy = RunePhysicsTuning::CastEnergyBudget(ResonanceValue);
    const URuneData* LeadData = URuneDataRegistry::GetRuneData(Chain[0].Id);
    const EElement LeadSchool = LeadData ? LeadData->Element : EElement::None;
    // The first object already received the school effect from the normal cast
    // path; account for the energy spent penetrating it, then continue past it.
    // FEATURE 14 refinement: the toll is the lead school's REAL physics energy
    // (Joules -> budget units), priced at standard ambient state. Resonance is
    // never depleted here (LOG-43); this budget only prices penetration.
    const float InitialCost = RunePhysicsTuning::RuneCastEnergyCost(LeadSchool, PenCastTargetProfile(InitialHit));
    Energy -= InitialCost;
    UE_LOG(LogTemp, Display, TEXT("RUNECAST-ENERGY hit=%s cost=%.1f (%.0f J) remaining=%.1f"),
        *GetNameSafe(InitialHit), InitialCost, InitialCost * RunePhysicsTuning::CastEnergyJoulesPerUnit, Energy);

    FCollisionQueryParams Params;
    if (GetOwner())
    {
        Params.AddIgnoredActor(GetOwner());
    }
    Params.AddIgnoredActor(InitialHit);
    if (InitialCutPieces) { Params.AddIgnoredActors(*InitialCutPieces); }
    TArray<AActor*> AdditionalCutPieces;

    const FVector TraceEnd = Origin + Dir * TraceDistance;
    FVector TraceStart = InitialHitPoint + Dir * PenCastTraceStepCm;
    int32 Additional = 0;
    // OWNER FEATURE 14 improvement: energy-driven propagation — continue while
    // Energy > 0, each penetrated object pays its material cost. The safety
    // ceiling only guards against runaway traces; it is not a gameplay hit cap.
    for (int32 HitIndex = 0; Energy > 0.f && HitIndex < RunePhysicsTuning::CastEnergySafetyMaxHits; ++HitIndex)
    {
        FHitResult Hit;
        if (!World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Params) || !Hit.GetActor())
        {
            break;
        }
        AActor* Target = Hit.GetActor();
        const float Cost = RunePhysicsTuning::RuneCastEnergyCost(LeadSchool, PenCastTargetProfile(Target));
        if (Energy < Cost)
        {
            // Not enough energy left to penetrate this object: the cast stops here.
            break;
        }
        Energy -= Cost;
        UE_LOG(LogTemp, Display, TEXT("RUNECAST-ENERGY hit=%s cost=%.1f (%.0f J) remaining=%.1f"),
            *GetNameSafe(Target), Cost, Cost * RunePhysicsTuning::CastEnergyJoulesPerUnit, Energy);

        FRuneCastContext Context;
        Context.CastDirection = Dir;
        Context.HitPosition = Hit.ImpactPoint;
        Context.HitComponent = Hit.GetComponent();
        Context.HitBone = Hit.BoneName;
        Context.CasterActor = GetOwner();
        Context.CastSpeed = static_cast<uint8>(LastCastSpeed);
        const FRuneCastOutcome Outcome = PenCastApplyHit(Target, Chain, Context);
        // OWNER universal fracture: the cut rune penetrates too — each additional
        // target on the aim path is shattered into source-mesh shards, priced by
        // the SAME energy budget as the school effect (already deducted above).
        const bool bPenCut = RuneCutMapping::IsCutRune(Chain[0].Id)
            && UnivFractCutTarget(Target, Hit.ImpactPoint, Dir, ResonanceValue, AdditionalCutPieces,Cost);
        if (!AdditionalCutPieces.IsEmpty())
        {
            Params.AddIgnoredActors(AdditionalCutPieces);
            AdditionalCutPieces.Reset();
        }
        if (Outcome.AnyEffect() || bPenCut)
        {
            ++Additional;
            PlayAcceptedCastEffect(Hit.ImpactPoint, Hit.ImpactNormal, Chain[0].Id);
            RuneTokenTrace::SpawnSchoolToken(World, Hit.ImpactPoint, LeadSchool);
        }

        Params.AddIgnoredActor(Target);
        TraceStart = Hit.ImpactPoint + Dir * PenCastTraceStepCm;
    }

    LastPenetrationHits = Additional;
    UE_LOG(LogTemp, Display, TEXT("RUNECAST-PENETRATE lead=%d resonance=%.1f energy0=%.1f additional=%d"),
        static_cast<int32>(Chain[0].Id), ResonanceValue,
        RunePhysicsTuning::CastEnergyBudget(ResonanceValue), Additional);
    return Additional;
}

// ---------------------------------------------------------------------------
// Room payment: two-phase. Reserve a debit, prepare it (snapshot the channel),
// then commit or cancel. The room owns the cast identity; the caster owns the
// reservation id and the prepared snapshot.
// ---------------------------------------------------------------------------

bool URuneCasterComponent::RoomReservationMatches(
    const ARunePhysicsTestRoom& Room, const ARunePhysicsTestItem& Item) const
{
    return RoomReservationId != 0 &&
        ReservedRoom.Get() == &Room &&
        ReservedItem.Get() == &Item &&
        ReservedCasterEpoch == RoomCasterEpoch &&
        ReservedGeneration == Item.RoomSourceGeneration;
}

bool URuneCasterComponent::IsRoomCasterAuthorityActive() const
{
    return bRoomCasterActive && RoomCasterEpoch != 0;
}

bool URuneCasterComponent::BeginRoomReservation(
    ARunePhysicsTestRoom& Room, ARunePhysicsTestItem& Item, const TArray<FRune>& Chain)
{
    if(const auto* Scene=FTerraWorldFrame::Get(GetWorld()); Scene && !Scene->CanSimulate()) return false;
    if (RoomReservationId || !IsRoomCasterAuthorityActive() || !Loadout)
    {
        return false;
    }
    uint64 Enrollment = 0;
    if (!Room.GetCastOwnerGeneration(Item, Enrollment))
    {
        return false;
    }
    UResonanceComponent* Payer = GetOwner() ? GetOwner()->FindComponentByClass<UResonanceComponent>() : nullptr;
    if (!Payer)
    {
        return false;
    }
    // Seed the caster reservation BEFORE reserving the payer debit: ReserveRoomSpend
    // snapshots D.CastId = RoomReservationId, and PrepareRoomDebit later requires
    // D.CastId == RoomReservationId. Reserving first would capture id 0 and mismatch.
    ReservedRoom = &Room; ReservedItem = &Item; ReservedEnrollment = Enrollment;
    ReservedGeneration = Item.RoomSourceGeneration; ReservedCasterEpoch = RoomCasterEpoch;
    ReservedLoadout = Loadout; ReservedLoadoutEpoch = Loadout->RoomLoadoutEpoch;
    ReservedChainRevision = Loadout->RoomChainRevision;
    ReservedChain = Chain; RoomReservationId = ++NextRoomReservationId;
    ReservedPayer = Payer;
    const uint64 DebitId = Payer->ReserveRoomSpend(*this, Chain);
    if (!DebitId)
    {
        CancelRoomReservation(RoomReservationId);
        return false;
    }
    PayerDebitId = DebitId;
    return true;
}

bool URuneCasterComponent::DispatchRoomCast(
    ARunePhysicsTestItem& Item, const TArray<FRune>& Chain, const FRuneCastContext& Context)
{
    ARunePhysicsTestRoom* Room = Cast<ARunePhysicsTestRoom>(Item.GetOwner());
    if (!Room || !Loadout || !IsRoomCasterAuthorityActive())
    {
        return false;
    }

    // Production cursor reservation: the authenticated room entry requires a live
    // reservation (RoomReservationMatches). Seed it before dispatch; commit/release
    // happens in the room payment callbacks. Epoch/revision authentication preserved.
    if (!RoomReservationId && !BeginRoomReservation(*Room, Item, Chain))
    {
        return false;
    }

    // The room validates and publishes the authenticated cast; it calls back
    // into PrepareRoomPayment / PayRoomReservation for the money side.
    const bool bAccepted = Room->DispatchAuthenticatedCast(*this, Item, Chain, Context, bRoomDispatch, bRoomPaid);
    if (!bAccepted)
    {
        CancelRoomReservation(RoomReservationId);
        return false;
    }
    // Immediate casts commit the debit inside the room's callback-free boundary
    // (CommitImmediateCastSource) and create no funding slot, so the fixed-step path
    // never completes them. Finish synchronously here, after the dispatch returns
    // (notify/emit/chain-clear/release). Fracture casts (bRoomDispatch false) still
    // complete via Funding.Commit on the room step. Idempotent: notification consumed
    // once, reservation released.
    if (bRoomDispatch)
    {
        FinishRoomPayment(RoomReservationId);
    }
    return true;
}

bool URuneCasterComponent::PrepareRoomPayment(uint64 Id)
{
    if (!Id || Id != RoomReservationId || bRoomPaying || !ReservedPayer.IsValid())
    {
        return false;
    }
    if (!ReservedRoom.IsValid() || !ReservedItem.IsValid() || !Loadout)
    {
        return false;
    }
    if (!ReservedPayer->PrepareRoomDebit(PayerDebitId, PreparedRoomDebit))
    {
        return false;
    }
    bRoomDebitPrepared = true;
    return true;
}

bool URuneCasterComponent::PayRoomReservation(uint64 Id)
{
    if (!Id || Id != RoomReservationId || bRoomPaying || !ReservedPayer.IsValid())
    {
        return false;
    }
    if (!bRoomDebitPrepared || !ReservedRoom.IsValid() || !ReservedItem.IsValid())
    {
        return false;
    }

    check(bRoomDebitPrepared && ReservedPayer.IsValid());

    bRoomPaying = true;
    CommitRoomPaymentNoNotify();
    bRoomPaying = false;
    return FinishRoomPayment(Id);
}

bool URuneCasterComponent::FinishRoomPayment(uint64 Id)
{
    // Post-commit completion: consume+emit the room notification, clear the chain and
    // release the reservation. The debit is already committed (CommitRoomPaymentNoNotify
    // on the funding path, or CommitImmediateCastSource for immediate casts). Idempotent:
    // TakeRoomNotification consumes once; release sets RoomReservationId=0 so a replay
    // fails Id != RoomReservationId (no double debit / practice / OnOverload).
    if (!Id || Id != RoomReservationId || !ReservedPayer.IsValid())
    {
        return false;
    }
    UResonanceComponent::FRoomNotification Notification;
    const bool bConsumed = NotifyPayer_Internal(Id, Notification);
    if (!bConsumed)
    {
        // The payer lost the debit (epoch advanced); roll the reservation back.
        bRoomPaid = false;
        return false;
    }
    bRoomPaid = true;
    LastCastSpeed = PendingCastSpeed;
    Loadout->ClearChain();
    // CS3: room casts present too; ReservedChain is the authenticated chain
    // (empty reservations are skipped by the presentation hook).
    StartCastPresentation(ReservedChain);
    // Emit after ClearChain so a reentrant recast sees an empty chain and does not repay.
    ReservedPayer->EmitRoomNotification(Notification);
    RoomReservationId = 0;
    ReservedRoom.Reset();
    ReservedItem.Reset();
    ReservedPayer.Reset();
    ReservedLoadout.Reset();
    ReservedChain.Reset();
    bRoomDebitPrepared = false;
    bRoomDispatch = false;
    return true;
}

bool URuneCasterComponent::NotifyPayer_Internal(uint64 Id, UResonanceComponent::FRoomNotification& Out) const
{
    return ReservedPayer.IsValid() && const_cast<URuneCasterComponent*>(this)->ReservedPayer->TakeRoomNotification(PayerDebitId, Out);
}

void URuneCasterComponent::CommitRoomPaymentNoNotify()
{
    if (!bRoomDebitPrepared || !ReservedPayer.IsValid())
    {
        return;
    }
    ReservedPayer->CommitRoomDebitNoNotify(PreparedRoomDebit);
    bRoomDebitPrepared = false;
    bRoomPaid = true;
}

void URuneCasterComponent::CancelRoomReservation(uint64 Id)
{
    if (Id && ReservedPayer.IsValid())
    {
        ReservedPayer->CancelRoomSpend(Id);
    }
    if (ReservedRoom.IsValid() && Id)
    {
        ReservedRoom->RevokeCastAuthority(*this, Id);
    }

    RoomReservationId = 0;
    ReservedRoom.Reset();
    ReservedItem.Reset();
    ReservedPayer.Reset();
    ReservedLoadout.Reset();
    ReservedChain.Reset();
    ReservedCost = 0.f;
    bRoomDebitPrepared = false;
    bRoomPaid = false;
    bRoomPaying = false;
    bRoomDispatch = false;
}

void URuneCasterComponent::RevokeRoomCasterAuthority()
{
    if (RoomReservationId)
    {
        CancelRoomReservation(RoomReservationId);
    }
    bRoomCasterActive = false;
    if (RoomCasterEpoch < MAX_uint64)
    {
        ++RoomCasterEpoch;
    }
}

void URuneCasterComponent::RevokeRoomLoadoutReservation(const URuneLoadoutComponent& Source)
{
    if (ReservedLoadout.Get() == &Source)
    {
        CancelRoomReservation(RoomReservationId);
    }
}

// ---------------------------------------------------------------------------
// Presentation: icons and gestures come from a data table; the accepted-cast
// Niagara effect is a soft reference cached on BeginPlay.
// ---------------------------------------------------------------------------

void URuneCasterComponent::CacheRunePresentation()
{
    RuneIcons.Reset();
    RuneGestures.Reset();
    RuneCastEffects.Reset();

    if (RunePresentationTable.IsNull())
    {
        return;
    }

    if (!FPackageName::DoesPackageExist(RunePresentationTable.ToSoftObjectPath().GetLongPackageName()))
    {
        UE_LOG(LogRuneCastPresentation, Warning, TEXT("R3 presentation table absent, using native cues"));
        return;
    }
    LoadedPresentationTable = RunePresentationTable.LoadSynchronous();
    if (!LoadedPresentationTable)
    {
        UE_LOG(LogRuneCastPresentation, Warning,
            TEXT("RuneCaster: presentation table failed to load"));
        return;
    }

    static const FString Context(TEXT("RunePresentation"));
    TArray<FRunePresentationRow*> Rows;
    LoadedPresentationTable->GetAllRows<FRunePresentationRow>(Context, Rows);
    for (const FRunePresentationRow* Row : Rows)
    {
        if (!Row)
        {
            continue;
        }
        if (!Row->Icon.IsNull())
        {
            RuneIcons.Add(Row->Rune, Row->Icon.LoadSynchronous());
        }
        if (!Row->Gesture.IsNull())
        {
            RuneGestures.Add(Row->Rune, Row->Gesture.LoadSynchronous());
        }
        if (!Row->CastEffect.IsNull())
        {
            RuneCastEffects.Add(Row->Rune, Row->CastEffect.LoadSynchronous());
        }
    }

    OnPresentationReady.Broadcast();
}

UTexture2D* URuneCasterComponent::GetRuneIcon(ERuneId Rune) const
{
    if (const TObjectPtr<UTexture2D>* Found = RuneIcons.Find(Rune))
    {
        return Found->Get();
    }
    return nullptr;
}

void URuneCasterComponent::PlayAcceptedGesture(ERuneId LeadRune)
{
    if (!bEnableCastGesture || !GestureMesh)
    {
        return;
    }
    if (const TObjectPtr<UAnimSequence>* Found = RuneGestures.Find(LeadRune))
    {
        if (UAnimSequence* Gesture = Found->Get())
        {
            GestureMesh->PlayAnimation(Gesture, false);
        }
    }
}

void URuneCasterComponent::PlayAcceptedCastEffect(const FVector& Location, const FVector& Normal, ERuneId LeadRune)
{
    if (CVarRuneCastVFX.GetValueOnGameThread() == 0)
    {
        return;
    }

    UNiagaraSystem* Effect = LoadedAcceptedCastEffect.Get();
    if (const TObjectPtr<UNiagaraSystem>* Found = RuneCastEffects.Find(LeadRune))
    {
        if (Found->Get())
        {
            Effect = Found->Get();
        }
    }
    if (const TSoftObjectPtr<UNiagaraSystem>* Cfg = RuneCastEffectMap.Find(LeadRune))
    {
        if (!Cfg->IsNull() && FPackageName::DoesPackageExist(Cfg->ToSoftObjectPath().GetLongPackageName()))
        {
            if (UNiagaraSystem* Sys = Cfg->LoadSynchronous())
            {
                Effect = Sys;
            }
        }
    }
    if (!Effect)
    {
        const URuneData* LeadData = URuneDataRegistry::GetRuneData(LeadRune);
        if (LeadData) Effect = RuneSchoolVfx::LoadSchoolSystem(LeadData->Element);
    }
    if (!Effect)
    {
        if (UWorld* Scene = GetWorld())
        {
            const FColor Hue = LeadRune==ERuneId::Isa ? FColor(85,220,255) :
                LeadRune==ERuneId::Fehu ? FColor(255,123,33) : FColor(175,145,255);
            DrawDebugSphere(Scene, Location, 20.f, 12, Hue, false, .35f, 0, 1.5f);
            UE_LOG(LogRuneCastPresentation, Display, TEXT("R3 native impact cue lead=%d"),int32(LeadRune));
        }
        return;
    }
    // LOG-44 addendum: impact VFX size scales with resonance (same sqrt curve as the
    // cosmic sphere) so progression is visible in the effect, not just the sphere.
    UResonanceComponent* CastResonance = GetOwner() ? GetOwner()->FindComponentByClass<UResonanceComponent>() : nullptr;
    const float VfxScale = RuneSchoolVfx::ResonanceScale(CastResonance ? CastResonance->GetAvailableChannel() : 10.f);
    const FRotator Rotation = Normal.IsNearlyZero() ? FRotator::ZeroRotator : Normal.Rotation();
    UWorld* World = GetWorld();
    if (!World) { return; }
    UNiagaraComponent* Burst = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World, Effect, Location, Rotation, FVector(VfxScale), true, true);
    // Trail and fire assets can loop forever despite bAutoDestroy. A cast
    // flash is temporary; the water/ice surface has its own persistent state.
    if (Burst && (LeadRune == ERuneId::Fehu || LeadRune == ERuneId::Isa))
    {
        const TWeakObjectPtr<UNiagaraComponent> WeakBurst(Burst);
        FTimerHandle Expiry;
        World->GetTimerManager().SetTimer(Expiry, FTimerDelegate::CreateLambda([WeakBurst]()
        {
            if (UNiagaraComponent* Live = WeakBurst.Get()) { Live->DestroyComponent(); }
        }), 2.f, false);
    }
}

// ---------------------------------------------------------------------------
// CS3 presentation hooks. These never run inside cast admission or payment:
// the caster only reports accepted casts and serves presentation-side refunds.
// ---------------------------------------------------------------------------

void URuneCasterComponent::StartCastPresentation(const TArray<FRune>& Chain)
{
    if (!CastPresentation || Chain.Num() == 0)
    {
        return;
    }
    // CANON 8: impulse has no animation; gestures belong to Cast and Ritual.
    // Null gestures are safe: PlayAcceptedGesture skips missing cache entries.
    if (LastCastSpeed != ECastSpeed::Impulse)
    {
        PlayAcceptedGesture(Chain[0].Id);
    }
    CastPresentation->BeginCastPresentation(LastCastSpeed, Chain, PresentationChannelBefore);
}

void URuneCasterComponent::RefundPresentationResonance(float Amount)
{
    // Non-depleting resonance (owner decision 2026-11-23): a cast never spends
    // the counter, so an interrupted ritual has nothing to refund. No-op.
    (void)Amount;
}

void URuneCasterComponent::StopPresentationGesture()
{
    if (GestureMesh)
    {
        GestureMesh->Stop();
    }
}
