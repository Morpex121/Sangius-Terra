#include "World/TerraSystemLinks.h"
#include "World/SimLoadGovernor.h"
#include "Runes/SliceRouter.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

// One admission budget per world, before scheduling async Niagara loads.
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
    if(!Residency.IsInitialized())
    {
        FCaps Caps;
        Caps.CellSizeCm=16000.f;
        Caps.MaxEntities=512;
        Caps.MaxCells=512;
        Caps.NearBudget=64;
        Caps.MidBudget=64;
        Caps.FarBudget=64;
        if(!Residency.Initialize(Caps,Error)) return false;
    }
    SliceRouter::CollectVisualBodies(W,ProjectionCandidates);
    TMap<FString,TWeakObjectPtr<AActor>> Current;
    for(const auto& Weak:ProjectionCandidates)
    {
        auto* Actor=Weak.Get();
        if(!Actor || Actor->IsHidden()) continue;
        auto* Root=Cast<UPrimitiveComponent>(Actor->GetRootComponent());
        if(!Root || Root->Bounds.Origin.ContainsNaN() || Root->Bounds.Origin.GetAbsMax()>1.e10) continue;
        const FName Body=ZoneBodyPersistence::FindBodyId(Actor);
        if(Body.IsNone()) continue;
        const FString Id=Body.ToString();
        if(!Id.StartsWith(TEXT("TT3_Granite")) && !Id.StartsWith(TEXT("TT4_Basalt")) &&
            !Id.StartsWith(TEXT("TT5_Copper")) && !Id.StartsWith(TEXT("WGS_"))) continue;
        if(Current.Contains(Id)) return false;
        Current.Add(Id,Weak);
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
