#include "World/TerraSystemLinks.h"
#include "World/SimLoadGovernor.h"
#include "Runes/SliceRouter.h"
#include "Levels/ZoneBodyPersistence.h"
#include "World/ZoneStateSubsystem.h"
#include "Components/PrimitiveComponent.h"
#include "ProceduralMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace TerraVisualCollection
{
    static TAutoConsoleVariable<int32> Mode(TEXT("Terra.ARS.CellCollect"),-1,
        TEXT("-1: startup flags, 0: full registry, 1: incremental cells, 2: rebuild cells each query"));

    static int32 ResolveMode()
    {
        static const int32 Startup=FParse::Param(FCommandLine::Get(),TEXT("TerraArsBatch"))?2:
            FParse::Param(FCommandLine::Get(),TEXT("TerraArsCellCollect"))?1:0;
        const int32 Value=Mode.GetValueOnGameThread();
        return Value<0 ? Startup : Value==1 || Value==2 ? Value : 0;
    }

    // Only the broad phase varies. All choices share the residency policy,
    // dwell clocks, visibility restoration and authoritative actor state.
    static bool Collect(UWorld* W,const FVector& Eye,int32 Strategy,uint64& VisualEpoch,
        TerraActivity::FCellIndex& VisualCells,TArray<TWeakObjectPtr<AActor>>& VisualSlots,
        TSet<TWeakObjectPtr<AActor>>& Picked)
    {
        Picked.Reset();
        if(!Strategy || !W || W->bIsTearingDown)
        {
            if(VisualEpoch || VisualSlots.Num())
            {
                VisualCells.Reset(16000.);
                VisualSlots.Reset();
                VisualEpoch=0;
            }
            return false;
        }
        const auto Epoch=SliceRouter::VisualMembershipEpoch();
        if(Strategy==2 || VisualEpoch!=Epoch)
        {
            SliceRouter::CollectVisualBodies(W,VisualSlots);
            VisualEpoch=Epoch;
            VisualCells.Reset(16000.);
        }
        double MaxRadius=0.;
        for(int32 I=0;I<VisualSlots.Num();++I)
        {
            auto* A=VisualSlots[I].Get();
            auto* Root=A && A->GetWorld()==W ? Cast<UPrimitiveComponent>(A->GetRootComponent()):nullptr;
            if(!Root || A->IsHidden()) { VisualCells.Remove(I);continue; }
            const auto& P=Root->Bounds.Origin;
            const double R=Root->Bounds.SphereRadius;
            if(!(R>=0. && FMath::IsFinite(R)) || !VisualCells.Upsert(I,P.X,P.Y,P.Z))
                return false;
            MaxRadius=FMath::Max(MaxRadius,R);
        }
        const ArsSpatial::FCaps Limits;
        const double Reach=double(Limits.FarCm)*Limits.HysteresisRatio+MaxRadius;
        return VisualCells.Query(Eye.X,Eye.Y,Eye.Z,Reach,[&](int32 I)
        {
            Picked.Add(VisualSlots[I]);
        });
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/CompoundGeometry.h"
#include "Components/SphereComponent.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraVisualSwitchTest,"Game.ARS.Spatial.LiveCollectionSwitch",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraVisualSwitchTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("VisualSwitch"));
    UWorld* W=Fixture.Get();
    if(!W) return false;
    auto Spawn=[&](double X)->AActor*
    {
        auto* Actor=W->SpawnActor<AActor>();
        if(!Actor) return nullptr;
        auto* Root=NewObject<USphereComponent>(Actor);
        Root->InitSphereRadius(10.f);
        Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(FVector(X,0.,0.));
        CompoundGeometry::FCompound Shape;
        Shape.Parts.AddDefaulted();
        SliceRouter::RegisterCompound(Actor,Shape);
        return Actor;
    };
    AActor* Moving=Spawn(100.);
    if(!Moving) return false;
    for(int32 I=1;I<=12;++I) if(!Spawn(100000.*I)) return false;
    uint64 Epoch=0;
    TerraActivity::FCellIndex Cells;
    TArray<TWeakObjectPtr<AActor>> Slots;
    TSet<TWeakObjectPtr<AActor>> Picked;
    auto Collect=[&](int32 Strategy)
    {
        return TerraVisualCollection::Collect(W,FVector::ZeroVector,Strategy,Epoch,Cells,Slots,Picked);
    };
    TArray<TWeakObjectPtr<AActor>> Dense;
    SliceRouter::CollectVisualBodies(W,Dense);
    if(!TestTrue(TEXT("start dense, enter cells"),!Collect(0) && Dense.Num()==13 &&
        Collect(1) && Picked.Num()==1 && Picked.Contains(Moving))) return false;
    Moving->SetActorLocation(FVector(-120000.,0.,0.));
    if(!TestTrue(TEXT("evict old slot after crossing cells"),Collect(1) && Picked.IsEmpty())) return false;
    Moving->SetActorLocation(FVector(100.,0.,0.));
    Moving->SetActorHiddenInGame(true);
    if(!TestTrue(TEXT("hidden actor excluded"),Collect(1) && Picked.IsEmpty())) return false;
    Moving->SetActorHiddenInGame(false);
    if(!TestTrue(TEXT("return after unhide"),Collect(1) && Picked.Contains(Moving))) return false;
    const auto OldEpoch=Epoch;
    Moving->Destroy();
    if(!TestTrue(TEXT("dead actor removed before new registration"),Collect(1) && Picked.IsEmpty())) return false;
    auto* NewBody=Spawn(80.);
    if(!TestTrue(TEXT("generation rebuild and batch agree"),NewBody && Collect(1) && Epoch!=OldEpoch &&
        Picked.Num()==1 && Picked.Contains(NewBody) && Collect(2) && Picked.Num()==1 && Picked.Contains(NewBody))) return false;
    SliceRouter::CollectVisualBodies(W,Dense);
    return TestTrue(TEXT("back to dense without stale slots"),!Collect(0) && !Epoch && Slots.IsEmpty() &&
        Picked.IsEmpty() && Dense.Num()==13 && Dense.Contains(NewBody) && NewBody->GetActorLocation()==FVector(80.,0.,0.));
}
#endif

// A shared rolling 125 ms window at actual dispatch time. Adjacent water
// hits merged into an existing emitter do not spend a second slot. Keep
// one slot for a cut under pressure so a continuous splash cannot starve it.
bool FTerraSystemLinks::FFxWindow::Admit(double Now,int32 Pressure,bool Dust)
{
    if(!FMath::IsFinite(Now) || Now<0.) return false;
    if(Count && Now<Times[(Head+Count-1)%Capacity])
    {
        Head=Count=0;
        LastDust=-1.;
    }
    while(Count && Now-Times[Head]>=.125)
    {
        Head=(Head+1)%Capacity;
        --Count;
    }
    const int32 Limit=Capacity>>FMath::Clamp(Pressure,0,2);
    const bool KeepDustSlot=Pressure>0 && !Dust && Now-LastDust>=.125;
    if(Count>=Limit-(KeepDustSlot?1:0))
    {
        ++Rejected;
        return false;
    }
    if(Dust) LastDust=Now;
    Times[(Head+Count)%Capacity]=Now;
    ++Count;
    return true;
}

bool FTerraSystemLinks::AdmitNiagara(const UWorld* W,EFxKind Kind)
{
    return W && !W->bIsTearingDown && FxWindow.Admit(W->GetTimeSeconds(),VisualPressure,Kind==EFxKind::Dust);
}

void FTerraSystemLinks::RecordNiagaraStart(EFxKind Kind)
{
    if(Kind==EFxKind::Dust) ++FxWindow.DustStarts;
    else ++FxWindow.SplashStarts;
}

// Bound dust even before scheduling async Niagara loads.
// A dropped effect never changes a receipt, shard count or simulation rate.
bool FTerraSystemLinks::ReserveDustBurst(UWorld* World)
{
    if(!World) return false;
    const auto* Gov=World->GetSubsystem<USimLoadGovernorSubsystem>();
    const int32 Pressure=FMath::Max(VisualPressure,Gov?int32(Gov->GetLevel()):0);
    const double Now=World->GetTimeSeconds();
    const double Capacity=Pressure>=2?1.:Pressure==1?2.:4.;
    const double Rate=Pressure>=3?2.:Pressure>=2?4.:Pressure==1?8.:16.;
    if(DustClockS<0. || Now<DustClockS) DustCredit=Capacity;
    else DustCredit=FMath::Min(Capacity,DustCredit+(Now-DustClockS)*Rate);
    DustClockS=Now;
    if(DustCredit<1.) return false;
    DustCredit-=1.;
    return true;
}

// Live policy owns only discretionary visual work. The research proposal
// adapter remains shadow-only and cannot set the simulation level.
void FTerraSystemLinks::ObserveVisualLoad(const ArsContracts::FSarSample& S,bool Accepted)
{
    using Gov=USimLoadGovernorSubsystem;
    if(!Accepted || S.Epoch!=Binding || S.TimestampS<=LastMetricS)
    {
        SlowFrames=0;
        CalmSince=-1.;
        if(Seconds-LastMetricS>2.) VisualPressure=0;
        return;
    }
    if(LastMetricS<0. || S.TimestampS-LastMetricS>2.)
    {
        SlowFrames=0;
        CalmSince=-1.;
        VisualPressure=0;
    }
    LastMetricS=S.TimestampS;
    if(S.GpuMs>Gov::FrameBudgetMs)
    {
        CalmSince=-1.;
        if(++SlowFrames>=Gov::WindowsToRise)
        {
            VisualPressure=FMath::Min(2,VisualPressure+1);
            SlowFrames=0;
        }
        return;
    }
    SlowFrames=0;
    if(S.GpuMs>=Gov::CalmP95Ms || !VisualPressure) CalmSince=-1.;
    else if(CalmSince<0.) CalmSince=LastMetricS;
    else if(LastMetricS-CalmSince>=Gov::CalmHoldSeconds)
    {
        --VisualPressure;
        CalmSince=-1.;
    }
}

FString FTerraSystemLinks::ProjectionIdentity(AActor* Actor,const UZoneStateSubsystem* Zones,FName Zone)
{
    if(!IsValid(Actor) || Actor->IsHidden()) return {};
    const auto Id=ZoneBodyPersistence::ExchangeId(Actor);
    if(Actor->GetRootComponent() && Actor->GetRootComponent()->IsA<UProceduralMeshComponent>())
    {
        if(!Id.IsNone()) return Id.ToString();
        // SliceRouter already requires a registered compound. Transient
        // fragments have a visual lifetime only, never a new material ID.
        return FString::Printf(TEXT("Transient_%u"),uint32(Actor->GetUniqueID()));
    }
    return !Id.IsNone() && ZoneBodyPersistence::ZoneMineralId(Id,Zones,Zone)?Id.ToString():FString{};
}

bool FTerraSystemLinks::SelectVisuals(UWorld* W,double Elapsed,int32 Load)
{
    using namespace ArsSpatial;
    auto* PC=W->GetFirstPlayerController();
    if(!PC || !PC->IsLocalController() || W->IsNetMode(NM_DedicatedServer))
    {
        ProjectionCandidates.Reset();
        Wanted.Reset();
        return true;
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("TerraNoSpatialARS"))) return false;
    FVector Eye;
    FRotator Rotation;
    PC->GetPlayerViewPoint(Eye,Rotation);
    if(Eye.ContainsNaN() || Eye.GetAbsMax()>1.e10) return false;
    FString Error;
    constexpr int32 MaxTracked=ArsMutable::HardMaxEntities;
    if(!Residency.IsInitialized())
    {
        FCaps Caps;
        Caps.CellSizeCm=16000.f;
        Caps.MaxEntities=MaxTracked;
        Caps.MaxCells=MaxTracked;
        Caps.NearBudget=64;
        Caps.MidBudget=64;
        Caps.FarBudget=64;
        if(!Residency.Initialize(Caps,Error)) return false;
    }
    // W1: opt-in. Revalidate moving bounds at the usual projection cadence,
    // never on the physics tick. Membership changes invalidate slot identities.
    TSet<TWeakObjectPtr<AActor>> Picked;
    const bool Local=TerraVisualCollection::Collect(W,Eye,TerraVisualCollection::ResolveMode(),
        VisualEpoch,VisualCells,VisualSlots,Picked);
    // Preserve dwell and hysteresis on egress, including teleports.
    if(Local)
    {
        for(const auto& Pair:SpatialActors)
        {
            auto* A=Pair.Value.Get();
            const auto* E=Residency.FindEntity(Pair.Key);
            if(A && A->GetWorld()==W && E && (E->CurrentTier!=ETier::None || E->PendingTier!=ETier::None) &&
                SliceRouter::VisualRevision(A)) Picked.Add(Pair.Value);
        }
        ProjectionCandidates=Picked.Array();
    }
    else SliceRouter::CollectVisualBodies(W,ProjectionCandidates);
    ProfileCollected=ProjectionCandidates.Num();
    const auto* VisualZones=W->GetSubsystem<UZoneStateSubsystem>();
    const FName VisualZone=VisualZones?VisualZones->ResolveZoneId():NAME_None;
    struct FNearby
    {
        double Range;
        FString Key;
        TWeakObjectPtr<AActor> Actor;
    };
    // A max-heap keeps the farthest admitted candidate at the root.
    auto Farther=[](const FNearby& A,const FNearby& B)
    {
        return A.Range==B.Range ? B.Key<A.Key : A.Range>B.Range;
    };
    TArray<FNearby> Nearby;
    Nearby.Reserve(FMath::Min(MaxTracked,ProjectionCandidates.Num()));
    TMap<FString,TWeakObjectPtr<AActor>> Current;
    for(const auto& Weak:ProjectionCandidates)
    {
        auto* Actor=Weak.Get();
        if(!Actor || Actor->IsHidden()) continue;
        auto* Root=Cast<UPrimitiveComponent>(Actor->GetRootComponent());
        if(!Root || Root->Bounds.Origin.ContainsNaN() || Root->Bounds.Origin.GetAbsMax()>1.e10) continue;
        if(!FMath::IsFinite(Root->Bounds.SphereRadius)) continue;
        const double Distance=FMath::Max(0.,FVector::Dist(Eye,Root->Bounds.Origin)-double(Root->Bounds.SphereRadius));
        if(Nearby.Num()==MaxTracked && Distance>Nearby[0].Range) continue;
        FNearby Candidate{Distance,ProjectionIdentity(Actor,VisualZones,VisualZone),Weak};
        if(Candidate.Key.IsEmpty()) continue;
        if(Nearby.Num()==MaxTracked)
        {
            if(!Farther(Nearby[0],Candidate)) continue;
            Nearby.HeapPopDiscard(Farther,EAllowShrinking::No);
        }
        Nearby.HeapPush(MoveTemp(Candidate),Farther);
    }
    for(const auto& Entry:Nearby)
    {
        if(Current.Contains(Entry.Key)) return false;
        Current.Add(Entry.Key,Entry.Actor);
    }
    for(auto It=SpatialActors.CreateIterator();It;++It)
    {
        const auto* Found=Current.Find(It.Key());
        if(Found && *Found==It.Value()) continue;
        Residency.RemoveEntity(It.Key(),Error);
        It.RemoveCurrent();
    }
    for(const auto& Pair:Current)
    {
        auto* Root=CastChecked<UPrimitiveComponent>(Pair.Value->GetRootComponent());
        FEntity Entry;
        Entry.EntityId=Pair.Key;
        Entry.Location=Root->Bounds.Origin;
        Entry.RadiusCm=Root->Bounds.SphereRadius;
        const auto* Previous=Residency.FindEntity(Pair.Key);
        if(Previous && Previous->Location==Entry.Location && Previous->RadiusCm==Entry.RadiusCm) continue;
        if(!Residency.UpsertEntity(Entry,Error)) return false;
        SpatialActors.Add(Pair.Key,Pair.Value);
    }
    ResidencyEvents.Reset();
    if(!Residency.Tick(Eye,float(Elapsed),ResidencyEvents,&Error)) return false;

    // Prefer near bodies, then retain existing meshes at the same tier.
    // Far bodies keep the native visual. The physical root never changes.
    struct FChoice
    {
        const FString* Id;
        TWeakObjectPtr<AActor> Actor;
        TWeakObjectPtr<UPrimitiveComponent> Root;
        int32 Rank;
    };
    TArray<FChoice,TInlineAllocator<128>> Ranked;
    for(const auto& Pair:SpatialActors)
    {
        const auto* E=Residency.FindEntity(Pair.Key);
        if(!E || (E->CurrentTier!=ETier::Near && E->CurrentTier!=ETier::Mid)) continue;
        TWeakObjectPtr<UPrimitiveComponent> Root(Cast<UPrimitiveComponent>(Pair.Value->GetRootComponent()));
        const bool Have=Meshes.Contains(Root);
        if(!Root.IsValid() || (Load>=2 && !Have)) continue;
        if(VisualPressure>=2 && E->CurrentTier==ETier::Mid && !Have) continue;
        Ranked.Add(FChoice{&Pair.Key,Pair.Value,Root,(E->CurrentTier==ETier::Near?0:2)+(Have?0:1)});
    }
    Ranked.Sort([](const FChoice& A,const FChoice& B)
    {
        return A.Rank==B.Rank ? *A.Id<*B.Id : A.Rank<B.Rank;
    });
    ProjectionCandidates.Reset();
    Wanted.Reset();
    for(const auto& Choice:Ranked)
    {
        Wanted.Add(Choice.Root);
        ProjectionCandidates.Add(Choice.Actor);
        if(Wanted.Num()>=64) break;
    }
    return true;
}
