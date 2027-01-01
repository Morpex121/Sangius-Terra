#include "MaterialContactReactions.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Runes/RuneWindSubsystem.h"
#include "WMS/WmsCopperBridge.h"

#include "MaterialStateComponent.h"
#include "ThermalPropagationSubsystem.h"
#include "../Physics/MaterialReactions.h"
#include "../Physics/ChemTuning.h"
#include "../Runes/RunePhysicsComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "DrawDebugHelpers.h"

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
        const float Rate=RunePhysics ? RunePhysics->GetStellarField().TimeRate : 1.0f;
        return FMath::IsFinite(Rate)?RunePhysicsTuning::TimeRateClamp(Rate):0.f;
    }
}

void UMaterialContactReactions::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    // Shared worlds dispatch this subsystem from the fixed physics clock.
    if(FTerraWorldFrame::Get(&InWorld)) return;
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
        if(const auto* Frame=FTerraWorldFrame::Get(GetWorld()))
            if(Frame->CanSimulate()) Frame->Links->RestoreSoil(Component);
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

    const auto* FrameGate=FTerraWorldFrame::Get(World);
    if(FrameGate && !FrameGate->CanSimulate()) return;
    const auto AirAt=[FrameGate](const UMaterialStateComponent* Material)
    {
        const auto* Owner=Material->GetOwner();
        return FrameGate && Owner ? FrameGate->Links->LocalAirFraction(Owner->GetActorLocation()) : 1.f;
    };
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
        if (!Component->bIsBurning && (!Component->Profile.bIsFlammable ||
            Component->Profile.Temperature_K<ChemTuning::WoodIgnitionTemperatureK)) continue;
        const float LocalRate=TimeRateGBodyRate(Component);
        if (LocalRate<=0.f) continue;
        const float Air=AirAt(Component);
        if(Air<=0.f)
        {
            if(Component->bIsBurning)
            {
                FWmsWriteScope Writer(Component->GetOwner());
                if(Writer.Allowed())
                {
                    Component->bIsBurning=false;
                    WmsCopperNotifyActor(Component->GetOwner());
                }
            }
            continue;
        }
        if (Component->Profile.bIsFlammable && !Component->bIsBurning
            && Component->RemainingFuelSeconds > 0.f
            && Component->Profile.Temperature_K >= ChemTuning::WoodIgnitionTemperatureK)
        {
            FWmsWriteScope IgnitionWriter(Component->GetOwner());
            if (!IgnitionWriter.Allowed()) continue;
            Component->bIsBurning = true;
            WmsCopperNotifyActor(Component->GetOwner());
            UE_LOG(LogTemp, Display, TEXT("IGNITION %s T=%.1fK"),
                Component->GetOwner() ? *Component->GetOwner()->GetName() : TEXT("?"),
                Component->Profile.Temperature_K);
        }
        Component->UpdateBurning(MaterialContactReactionsTickSeconds*LocalRate*Air);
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
    // Archive contributions before mutating any target (MatterOrder E6).
    // Only the first valid source pays for the spatial index this pulse.
    struct FSpreadPulse
    {
        TWeakObjectPtr<UMaterialStateComponent> Target;
        TWeakObjectPtr<AActor> Nearest;
        FVector Origin=FVector::ZeroVector;
        double DistanceSq=MAX_dbl;
        double DeltaK=0.;
    };
    TMap<int32,FSpreadPulse> Pulses;
    TMap<FIntVector,TArray<int32>> FireCells;
    TArray<int32> Nearby;
    const auto CellOf=[](const FVector& P)
    {
        const FVector X=P/FireSpreadRadiusCm;
        return FIntVector(FMath::FloorToInt(X.X),FMath::FloorToInt(X.Y),FMath::FloorToInt(X.Z));
    };
    int32 TerraEmberBudget = 8;
    const bool bTerraSpreadTrace = FParse::Param(FCommandLine::Get(),TEXT("TerraTrace"));
    auto* Wind=FrameGate?World->GetSubsystem<URuneWindSubsystem>():nullptr;
    const int32 SourceCount=RegisteredMaterials.Num();
    const int32 FirstSource=NextSpreadSource<SourceCount?NextSpreadSource:0;
    NextSpreadSource=0;
    for (int32 Offset=0; Offset<SourceCount; ++Offset)
    {
        const int32 i=(FirstSource+Offset)%SourceCount;
        UMaterialStateComponent* Src = RegisteredMaterials[i].Get();
        if (!Src || !Src->bIsBurning) { continue; }
        const float SourceRate=TimeRateGBodyRate(Src);
        const float Air=AirAt(Src);
        if (SourceRate<=0.f || Air<=0.f) continue;
        if (SpreadSourcesProcessed==MaxSpreadSourcesPerTick)
        {
            NextSpreadSource=i;
            break;
        }
        ++SpreadSourcesProcessed;
        AActor* SrcOwner = Src->GetOwner();
        if (!SrcOwner) { continue; }
        const FVector SrcLoc = SrcOwner->GetActorLocation();
        if (SrcLoc.ContainsNaN() || SrcOwner->IsHidden()) continue;
        FVector WindAxis=FVector::ZeroVector;
        if(Wind && SrcOwner->FindComponentByClass<URunePhysicsComponent>())
        {
            const FVector Velocity=Wind->GetWindAtPosition(SrcLoc);
            if(Velocity.SizeSquared()>=FMath::Square(double(WorldRules::WindMinEffectSpeedUU)))
                WindAxis=Velocity.GetSafeNormal();
        }
        if (FireCells.IsEmpty())
        {
            for (int32 Index=0; Index<RegisteredMaterials.Num(); ++Index)
            {
                auto* Material=RegisteredMaterials[Index].Get();
                auto* Owner=Material ? Material->GetOwner() : nullptr;
                if (!IsValid(Owner)) continue;
                const FVector Location=Owner->GetActorLocation();
                if (!Location.ContainsNaN()) FireCells.FindOrAdd(CellOf(Location)).Add(Index);
            }
        }
        Nearby.Reset();
        const FIntVector Key=CellOf(SrcLoc);
        for (int32 X=-1; X<=1; ++X)
            for (int32 Y=-1; Y<=1; ++Y)
                for (int32 Z=-1; Z<=1; ++Z)
                    if (const auto* Bucket=FireCells.Find(Key+FIntVector(X,Y,Z))) Nearby.Append(*Bucket);
        Nearby.Sort();
        for (const int32 j : Nearby)
        {
            if (i == j || !RegisteredMaterials.IsValidIndex(j)) { continue; }
            UMaterialStateComponent* Dst = RegisteredMaterials[j].Get();
            if (!Dst || Dst->bIsBurning || !Dst->Profile.bIsFlammable || Dst->RemainingFuelSeconds <= 0.f) { continue; }
            AActor* DstOwner = Dst->GetOwner();
            if (!DstOwner) { continue; }
            const FVector Separation=DstOwner->GetActorLocation()-SrcLoc;
            if(DstOwner->IsHidden() || Separation.SizeSquared()>FMath::Square(double(FireSpreadRadiusCm))) continue;
            const float SpreadClock=RunePhysicsTuning::TimeRatePairClock(SourceRate,TimeRateGBodyRate(Dst));
            if (SpreadClock<=0.f) continue;
            auto& Pulse=Pulses.FindOrAdd(j);
            Pulse.Target=Dst;
            float Directed=0.f;
            if(Wind && !WindAxis.IsZero() && DstOwner->FindComponentByClass<URunePhysicsComponent>())
                Directed=Wind->DownwindHeatK(WindAxis,Separation);
            Pulse.DeltaK+=(double(FireSpreadHeatK)+Directed)*SpreadClock*Air;
            const double D2=FVector::DistSquared(SrcLoc,DstOwner->GetActorLocation());
            if(D2<Pulse.DistanceSq)
            {
                Pulse.Nearest=SrcOwner;
                Pulse.Origin=SrcLoc;
                Pulse.DistanceSq=D2;
            }
        }
    }

    // One enthalpy conversion and WMS write per receiving body. The nearest
    // contributor supplies the direction for sparks and diagnostic output.
    for(const auto& Entry:Pulses)
    {
        const auto& Pulse=Entry.Value;
        auto* Dst=Pulse.Target.Get();
        auto* SrcOwner=Pulse.Nearest.Get();
        auto* DstOwner=Dst?Dst->GetOwner():nullptr;
        if(!IsValid(DstOwner) || !SrcOwner || !(Pulse.DeltaK>0. && Pulse.DeltaK<=MAX_flt)) continue;
        const FVector SrcLoc=Pulse.Origin;
        const float BeforeSpread = Dst->Profile.InternalEnergy_J;
        const float TerraBeforeK = Dst->Profile.Temperature_K;
        Dst->ApplyHeat(float(Pulse.DeltaK));
        // Show an actual secondary transfer on the receiving lab body, never on a miss.
        if (TerraEmberBudget > 0 && Dst->Profile.Temperature_K > TerraBeforeK &&
            DstOwner->ActorHasTag(TEXT("RuneWorldThermalTarget")) && World->GetNetMode()!=NM_DedicatedServer)
        {
            --TerraEmberBudget;
            FVector Center, Extent;
            DstOwner->GetActorBounds(false, Center, Extent);
            const FVector Tip = Center + FVector(0,0,Extent.Z+6.);
            const FVector TowardSource = (SrcLoc - Tip).GetSafeNormal2D();
            for (int32 Spark=0; Spark<3; ++Spark)
            {
                const FVector P = Tip + TowardSource*(6.+Spark*8.) + FVector(0,0,4.*Spark);
                DrawDebugLine(World,P,P+FVector(2.,0,6.+Spark),FColor(255,120+Spark*38,36),false,.19f,0,2.f);
            }
        }
        if (bTerraSpreadTrace)
        {
            UE_LOG(LogTemp, Display, TEXT("R3_CAUSE kind=Spread frame=%llu time=%.6f src=%s dst=%s cm=%.6f rawBefore=%.9g rawAfter=%.9g"),
                uint64(GFrameCounter),DstOwner->GetWorld()->GetTimeSeconds(),*SrcOwner->GetName(),*DstOwner->GetName(),
                FVector::Dist(SrcLoc,DstOwner->GetActorLocation()),BeforeSpread,Dst->Profile.InternalEnergy_J);
        }
        // Production chain diagnostic (owner playtest BUG 3): log the moment
        // spread heat carries a neighbour across ignition — once per body
        // (next tick it is burning and skipped above). Cast heat -> enthalpy
        // -> ignition authority -> this spread -> neighbour VFX is the chain
        // the playtest must see; a missing line localizes the break.
        if (TerraBeforeK<ChemTuning::WoodIgnitionTemperatureK && Dst->Profile.Temperature_K >= ChemTuning::WoodIgnitionTemperatureK)
        {
            UE_LOG(LogTemp, Display, TEXT("FIRE-SPREAD src=%s dst=%s T=%.1fK dist=%.0fcm"),
                *SrcOwner->GetName(), *DstOwner->GetName(),
                Dst->Profile.Temperature_K, FVector::Dist(SrcLoc, DstOwner->GetActorLocation()));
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

        FWmsWriteScope AdmitA(A->GetOwner()), AdmitB(B->GetOwner());
        if (!AdmitA.Allowed() || !AdmitB.Allowed()) continue;
        const float OldEA=A->Profile.InternalEnergy_J, OldEB=B->Profile.InternalEnergy_J;
        const float OldOA=A->Profile.OxidationLevel, OldOB=B->Profile.OxidationLevel;
        const bool OldFireA=A->bIsBurning, OldFireB=B->bIsBurning;
        // G pair-clock: ONE multiplier per contact step = min(TimeRate) of the
        // two ends; true zero at either end stops reaction/oxidation advance.
        // F2b per-body progress is untouched: only the process dt is scaled.
        const float PairClock = RunePhysicsTuning::TimeRatePairClock(
            TimeRateGBodyRate(A), TimeRateGBodyRate(B));
        if (PairClock<=0.f) continue;
        const float OldProgressA=A->Profile.ContactReactionProgress;
        const float OldProgressB=B->Profile.ContactReactionProgress;
        const float ProcessDt = MaterialContactReactionsTickSeconds * PairClock;

        const float Temperature = FMath::Max(A->Profile.Temperature_K, B->Profile.Temperature_K);
        const bool Hot=Temperature>=ChemTuning::WoodIgnitionTemperatureK;
        const float AirA=Hot ? AirAt(A) : 1.f;
        const float AirB=Hot ? AirAt(B) : 1.f;
        if (Hot)
        {
            if (AirA>0.f && A->Profile.bIsFlammable && !A->bIsBurning && A->RemainingFuelSeconds > 0.f)
                A->bIsBurning = true;
            if (AirB>0.f && B->Profile.bIsFlammable && !B->bIsBurning && B->RemainingFuelSeconds > 0.f)
                B->bIsBurning = true;
        }
        // LOG-17/F2b: тепло горения владеет UpdateBurning (ровно один раз на
        // потреблённую массу). Контактная реакция греет только НЕгорящие тела —
        // duplicate fixed heat (+25K поверх горения) удалён. Окисление идёт с dt.
        if (!A->bIsBurning && !B->bIsBurning)
        {
            MaterialReactions::ApplyContactReaction(A->Profile, B->Profile, Temperature, 1.0f,
                A->GetMassKg(), B->GetMassKg(), ProcessDt,AirA,AirB);
        }
        MaterialReactions::ApplyOxidation(A->Profile, Temperature, 1.0f, ProcessDt*AirA);
        MaterialReactions::ApplyOxidation(B->Profile, Temperature, 1.0f, ProcessDt*AirB);
        if (OldEA!=A->Profile.InternalEnergy_J || OldOA!=A->Profile.OxidationLevel || OldFireA!=A->bIsBurning ||
            OldProgressA!=A->Profile.ContactReactionProgress)
            WmsCopperNotifyActor(A->GetOwner());
        if (OldEB!=B->Profile.InternalEnergy_J || OldOB!=B->Profile.OxidationLevel || OldFireB!=B->bIsBurning ||
            OldProgressB!=B->Profile.ContactReactionProgress)
            WmsCopperNotifyActor(B->GetOwner());
        // Phase согласована с InternalEnergy_J реакцией через AddHeatEnergy;
        // перезаписывать её legacy-порогом GetPhase() нельзя.
    }
}
