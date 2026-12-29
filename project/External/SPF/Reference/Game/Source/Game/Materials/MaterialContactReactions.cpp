#include "MaterialContactReactions.h"

#include "MaterialStateComponent.h"
#include "ThermalPropagationSubsystem.h"
#include "../Physics/MaterialReactions.h"
#include "../Physics/ChemTuning.h"
#include "../Runes/RunePhysicsComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

namespace
{
    constexpr float MaterialContactReactionsTickSeconds = 0.25f;

    // G pair-clock: a body's TimeRate lives on its owner's opt-in
    // URunePhysicsComponent; bodies without one run at the neutral rate 1.
    // Blob-unique name (unity build does not isolate anonymous namespaces).
    float TimeRateGBodyRate(const UMaterialStateComponent* Body)
    {
        const AActor* Owner = Body ? Body->GetOwner() : nullptr;
        const URunePhysicsComponent* RunePhysics =
            Owner ? Owner->FindComponentByClass<URunePhysicsComponent>() : nullptr;
        return RunePhysics ? RunePhysics->GetStellarField().TimeRate : 1.0f;
    }
}

void UMaterialContactReactions::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    InWorld.GetTimerManager().SetTimer(TickHandle, this,
        &UMaterialContactReactions::ProcessContacts, MaterialContactReactionsTickSeconds, true, MaterialContactReactionsTickSeconds);
}

void UMaterialContactReactions::Deinitialize()
{
    if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(TickHandle);
    RegisteredMaterials.Empty();
    Super::Deinitialize();
}

void UMaterialContactReactions::RegisterMaterial(UMaterialStateComponent* Component)
{
    if (Component)
    {
        RegisteredMaterials.AddUnique(Component);
    }
}

void UMaterialContactReactions::UnregisterMaterial(UMaterialStateComponent* Component)
{
    if (!Component) return;
    RegisteredMaterials.RemoveAllSwap([Component](const TWeakObjectPtr<UMaterialStateComponent>& Weak) {
        return Weak.Get() == Component;
    }, EAllowShrinking::No);
}

void UMaterialContactReactions::ProcessContacts()
{
    UWorld* World = GetWorld();
    if (!World) return;

    // Burning state machine runs for every registered material, contact or not.
    for (int32 i = RegisteredMaterials.Num() - 1; i >= 0; --i)
    {
        UMaterialStateComponent* Component = RegisteredMaterials[i].Get();
        if (!Component)
        {
            RegisteredMaterials.RemoveAtSwap(i, EAllowShrinking::No);
            continue;
        }
        // LOG-44 F1: a body ignites from its OWN temperature regardless of contact
        // edges. A lone flammable prop resting on unregistered geometry (the room
        // floor carries no MaterialState) has no contact pair, so the pair-loop
        // ignition below would never see it. Cast heat reaches the enthalpy model
        // directly; this is the per-body ignition authority.
        if (Component->Profile.bIsFlammable && !Component->bIsBurning
            && Component->RemainingFuelSeconds > 0.f
            && Component->Profile.Temperature_K >= ChemTuning::WoodIgnitionTemperatureK)
        {
            Component->bIsBurning = true;
            UE_LOG(LogTemp, Display, TEXT("IGNITION %s T=%.1fK"),
                Component->GetOwner() ? *Component->GetOwner()->GetName() : TEXT("?"),
                Component->Profile.Temperature_K);
        }
        Component->UpdateBurning(MaterialContactReactionsTickSeconds);
    }

    // LOG-44 polygon: fire spreads by radius to nearby flammable bodies. The grove
    // trees are spaced apart (no contact edge), so contact ignition alone never
    // spreads; a burning body heats neighbours within range toward ignition.
    // Production visibility fix (owner playtest BUG 3: "не очень ясно как
    // распространяется"): the polygon forest grid is 2400x3000 uu, so the old
    // 1500 uu reach never chained tree-to-tree and fire read as a single point.
    // 3000 uu covers the authored tree spacing (grass subset 1400 uu still
    // chains); contact conduction (PropagateHeat) remains the physical path for
    // touching bodies. Verified spread gates (FireSpreads/ThermalSpread) use
    // sub-100 uu geometry and are unaffected by the reach.
    constexpr float FireSpreadRadiusCm = 3000.f;
    constexpr float FireSpreadHeatK = 20.f;
    // Playtest fix: unbounded O(N^2) spread ignited hundreds of trees/sec and
    // collapsed FPS. Cap burning sources processed per tick and heat per pulse so
    // fire chains visibly but at a bounded, performant rate.
    constexpr int32 MaxSpreadSourcesPerTick = 24;
    int32 SpreadSourcesProcessed = 0;
    for (int32 i = 0; i < RegisteredMaterials.Num(); ++i)
    {
        UMaterialStateComponent* Src = RegisteredMaterials[i].Get();
        if (!Src || !Src->bIsBurning) { continue; }
        if (++SpreadSourcesProcessed > MaxSpreadSourcesPerTick) { break; }
        AActor* SrcOwner = Src->GetOwner();
        if (!SrcOwner) { continue; }
        const FVector SrcLoc = SrcOwner->GetActorLocation();
        for (int32 j = 0; j < RegisteredMaterials.Num(); ++j)
        {
            if (i == j) { continue; }
            UMaterialStateComponent* Dst = RegisteredMaterials[j].Get();
            if (!Dst || Dst->bIsBurning || !Dst->Profile.bIsFlammable || Dst->RemainingFuelSeconds <= 0.f) { continue; }
            AActor* DstOwner = Dst->GetOwner();
            if (!DstOwner) { continue; }
            if (FVector::Dist(SrcLoc, DstOwner->GetActorLocation()) > FireSpreadRadiusCm) { continue; }
            Dst->ApplyHeat(FireSpreadHeatK);
            // Production chain diagnostic (owner playtest BUG 3): log the moment
            // spread heat carries a neighbour across ignition — once per body
            // (next tick it is burning and skipped above). Cast heat -> enthalpy
            // -> ignition authority -> this spread -> neighbour VFX is the chain
            // the playtest must see; a missing line localizes the break.
            if (Dst->Profile.Temperature_K >= ChemTuning::WoodIgnitionTemperatureK)
            {
                UE_LOG(LogTemp, Display, TEXT("FIRE-SPREAD src=%s dst=%s T=%.1fK dist=%.0fcm"),
                    *SrcOwner->GetName(), *DstOwner->GetName(),
                    Dst->Profile.Temperature_K, FVector::Dist(SrcLoc, DstOwner->GetActorLocation()));
            }
        }
    }

    // Contact reactions run on the persistent Chaos contact graph maintained
    // by UThermalPropagationSubsystem — no actor scan, no proximity radius.
    UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
    if (!Thermal) return;

    for (const FMaterialContactEdgeView& Edge : Thermal->GetContactEdges())
    {
        UMaterialStateComponent* A = Edge.A;
        UMaterialStateComponent* B = Edge.B;
        if (!A || !B) continue;

        // G pair-clock: ONE multiplier per contact step = min(TimeRate) of the
        // two ends; true zero at either end stops reaction/oxidation advance.
        // F2b per-body progress is untouched: only the process dt is scaled.
        const float PairClock = RunePhysicsTuning::TimeRatePairClock(
            TimeRateGBodyRate(A), TimeRateGBodyRate(B));
        const float ProcessDt = MaterialContactReactionsTickSeconds * PairClock;

        const float Temperature = FMath::Max(A->Profile.Temperature_K, B->Profile.Temperature_K);
        if (Temperature >= ChemTuning::WoodIgnitionTemperatureK)
        {
            if (A->Profile.bIsFlammable && !A->bIsBurning && A->RemainingFuelSeconds > 0.f)
                A->bIsBurning = true;
            if (B->Profile.bIsFlammable && !B->bIsBurning && B->RemainingFuelSeconds > 0.f)
                B->bIsBurning = true;
        }
        // LOG-17/F2b: тепло горения владеет UpdateBurning (ровно один раз на
        // потреблённую массу). Контактная реакция греет только НЕгорящие тела —
        // duplicate fixed heat (+25K поверх горения) удалён. Окисление идёт с dt.
        if (!A->bIsBurning && !B->bIsBurning)
        {
            MaterialReactions::ApplyContactReaction(A->Profile, B->Profile, Temperature, 1.0f,
                A->GetMassKg(), B->GetMassKg(), ProcessDt);
        }
        MaterialReactions::ApplyOxidation(A->Profile, Temperature, 1.0f, ProcessDt);
        MaterialReactions::ApplyOxidation(B->Profile, Temperature, 1.0f, ProcessDt);
        // Phase согласована с InternalEnergy_J реакцией через AddHeatEnergy;
        // перезаписывать её legacy-порогом GetPhase() нельзя.
    }
}
