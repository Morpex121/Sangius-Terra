#include "World/TerraSystemLinks.h"
#include "GameFramework/Actor.h"
#include "WorldSimNative/WorldSimNativeAgents.h"
#include "World/TerraCraftGraph.h"
#include "World/TerraHaulPath.h"
#include "Runes/SliceDust.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"

namespace TerraWorkshop
{
    static bool Unit(double V){return V>=0. && V<=1.;}

    bool Valid(const FTerraWorkshop& S,const TArray<FTerraCutReceipt>& Cuts)
    {
        if(!S.CurrentAction.IsNone())
        {
            if(S.Working!=(S.CurrentAction==TEXT("work"))) return false;
            if(!S.Working && S.CurrentAction!=TEXT("rest") && S.CurrentAction!=TEXT("social") &&
                S.CurrentAction!=TEXT("eat") && S.CurrentAction!=TEXT("idle")) return false;
        }
        if(S.Cursor<0 || S.Cursor>Cuts.Num() || !(S.ShiftS>=0 && S.ShiftS<1.e12) ||
            !(S.FoodKg>=0 && S.FoodKg<=10.) || !(S.LastDecisionS>=0 && S.LastDecisionS<=S.ShiftS) ||
            !(S.NextDecisionS>=S.ShiftS && S.NextDecisionS<=S.ShiftS+1800.001) ||
            !Unit(S.Hunger) || !Unit(S.Fatigue) || !Unit(S.Social) || S.Day<0 ||
            S.Spent<0 || S.Spent>WorldSimNative::WsAgentBudgetApPerDay ||
            !(S.DeferredWorkS>=0 && S.DeferredWorkS<=5.001)) return false;
        if(S.CastIndex==INDEX_NONE)
        {
            if(S.CastDurationS!=0. || S.CastWorkedS!=0.) return false;
        }
        else if(S.CastIndex<0 || S.CastIndex>=S.Cursor || !FMath::IsFinite(S.CastDurationS) ||
            !(S.CastWorkedS>=0. && S.CastWorkedS<S.CastDurationS)) return false;
        if(S.HaulStage<0 || S.HaulStage>4 || (S.HaulStage==4 && S.DeferredWorkS!=0.) || S.WorkerCm.ContainsNaN() || S.WorkerCm.GetAbsMax()>1.e10) return false;
        const auto* Lot=Cuts.IsValidIndex(S.Cursor)?&Cuts[S.Cursor]:nullptr;
        if(S.HaulStage!=0 && (!Lot || !Lot->HasPickup || !(Lot->DustKg>0.))) return false;
        if(Lot && Lot->HasPickup && S.HaulStage!=3 && (S.ScreenedKg>0. || S.PackedKg>0.)) return false;
        const double Kg=Lot?Lot->DustKg:0.;
        return S.ScreenedKg>=0 && S.PackedKg>=0 && S.ScreenedKg+S.PackedKg<=Kg+1.e-9;
    }

    // One worker for the yard. Only credit the part of an action actually elapsed.
    static double Work(FTerraWorkshop& S,double Dt)
    {
        using namespace WorldSimNative;
        const double End=S.ShiftS+Dt;
        double Seconds=0.;
        while(S.ShiftS<End)
        {
            if(S.NextDecisionS<=S.ShiftS)
            {
                FWsAgent A;
                A.Needs={S.Hunger,S.Fatigue,S.Social};
                A.ApyDay=S.Day; A.ApDaySpent=S.Spent;
                A.LastUpdateS=S.LastDecisionS;
                FWsAgentStore Store;
                Store.FoodStoreKg=S.FoodKg;
                S.Working=WsAgentBeginAction(A,Store,S.ShiftS);
                if(A.Actions.size()!=1) return -1.;
                S.CurrentAction=FName(UTF8_TO_TCHAR(A.Actions.begin()->first.c_str()));
                S.NextDecisionS=A.NextDecisionS; S.LastDecisionS=S.ShiftS;
                S.Hunger=A.Needs.Hunger; S.Fatigue=A.Needs.Fatigue; S.Social=A.Needs.Social;
                S.Day=A.ApyDay; S.Spent=A.ApDaySpent; S.FoodKg=Store.FoodStoreKg;
            }
            const double To=FMath::Min(End,S.NextDecisionS);
            if(To<=S.ShiftS) return -1.;
            if(S.Working) Seconds+=To-S.ShiftS;
            S.ShiftS=To;
        }
        return Seconds;
    }

    // The remote agent uses the same two routed legs as the local worker.
    // Speeds are yard tuning in cm/s. Travel spends only available working seconds.
    constexpr double EmptySpeed=140.,LoadedSpeed=100.;
    static bool Collect(FTerraWorkshop& S,const FTerraCutReceipt& C,const FVector& Deck,double& Seconds,const WmsDry::FLabRoute& Layout)
    {
        if(!C.HasPickup || S.HaulStage==3) return true;
        if(S.HaulStage==0)
        {
            S.WorkerCm=Deck;
            S.HaulStage=1;
        }
        int32 Steps=0;
        while(S.HaulStage<3)
        {
            const FVector Goal=S.HaulStage==1?C.PickupCm:Deck;
            const auto Leg=TerraHaul::Plan(Layout,S.WorkerCm,Goal);
            if(++Steps>64 || Leg.Distance==MAX_dbl) return false;
            const FVector Target=Leg.Next;
            const double Duration=FVector::Dist(Target,S.WorkerCm)/(S.HaulStage==1?EmptySpeed:LoadedSpeed);
            if(Duration>Seconds+1.e-10)
            {
                S.WorkerCm+=(Target-S.WorkerCm)*(Seconds/Duration);
                Seconds=0.;
                return false;
            }
            S.WorkerCm=Target;
            Seconds=FMath::Max(0.,Seconds-Duration);
            if(Target.Equals(Goal,.001)) ++S.HaulStage;
        }
        return true;
    }

    static void FinishLot(FTerraWorkshop& S)
    {
        ++S.Cursor;
        S.ScreenedKg=S.PackedKg=0.;
        S.HaulStage=0;
        S.WorkerCm=FVector::ZeroVector;
    }

    static bool Process(FTerraWorkshop& S,const TArray<FTerraCutReceipt>& Cuts,double Seconds,const FVector& Deck,const WmsDry::FLabRoute& Layout,double StationRate=1.)
    {
        using namespace WorldSimNative;
        // Test-yard throughput in kg/s. The screen feeds a slower packing station.
        const auto& Recipe=TerraCraft::Yard();
        const double PackRate=Recipe.OutputKgS;
        if(!(PackRate>0.)) return false;
        while(Seconds>1.e-9 && Cuts.IsValidIndex(S.Cursor))
        {
            const double Kg=Cuts[S.Cursor].DustKg;
            const double Remaining=Kg-S.PackedKg;
            if(Remaining<=1.e-9)
            {
                FinishLot(S);
                continue;
            }
            if(!Collect(S,Cuts[S.Cursor],Deck,Seconds,Layout) || Seconds<=1.e-9) break;
            auto N=Recipe.Network;
            N.InitialStocks.at("dust")=FMath::Max(0.,Remaining-S.ScreenedKg);
            N.InitialStocks.at("screened")=S.ScreenedKg;
            N.InitialStocks.at("packed")=S.PackedKg;
            std::string Error;
            FWsEconSim Sim;
            Sim.Init(N);
            bool Ok=false;
            // Transit above consumes world seconds. Only the remaining interval
            // belongs to the station. A stopped clock earns no production.
            const double Used=TerraCraft::StationInterval(Seconds,StationRate,Remaining/PackRate);
            if(!(Used>0.)) break;
            Sim.AdvanceEvent(Used,Ok,Error);
            if(!Ok) return false;
            const auto Audit=WsEconLedgerResidual(N,Sim.Stocks,Sim.Ledger);
            if(!(Audit.MinStock>=-1.e-9 && Audit.TotalMassResidualRel<=1.e-9 && Audit.WorstRel<=1.e-8)) return false;
            S.ScreenedKg=Sim.Stocks.at("screened");
            S.PackedKg=Sim.Stocks.at("packed");
            // Seconds now holds unspent travel time in the world clock.
            if(Kg-S.PackedKg<=1.e-9)
            {
                FinishLot(S);
            }
            else break;
        }
        return true;
    }
}

double FTerraSystemLinks::WorkshopRate(const AActor* OperatorActor) const
{
    const auto Rate=[](const AActor* Actor)
    {
        const auto* Clock=IsValid(Actor)?Actor->FindComponentByClass<URunePhysicsComponent>():nullptr;
        if(!Clock) return 1.f;
        const float Value=Clock->GetStellarField().TimeRate;
        return FMath::IsFinite(Value)?Value:0.f;
    };
    return RunePhysicsTuning::TimeRatePairClock(Rate(WorkshopActor.Get()),Rate(OperatorActor));
}

void FTerraSystemLinks::ManualWorkshop(double Dt,bool Held,const AActor* OperatorActor)
{
    bManual=Held && !Workshop.Enabled;
    if(Workshop.CastIndex!=INDEX_NONE || !bManual || !(Dt>0. && Dt<=1.) || !HasDeckPosition || !HasWorkshopSite() ||
        !Cuts.IsValidIndex(Workshop.Cursor)) return;
    const auto& Lot=Cuts[Workshop.Cursor];
    if(Lot.HasPickup && Workshop.HaulStage!=3) return;
    const double Rate=TerraCraft::Yard().OutputKgS;
    if(!(Rate>0.) || !(Lot.DustKg>Workshop.PackedKg)) return;
    // The existing saved work queue drains on the next world step. Never
    // credit hand time for a future lot or for the worker's journey.
    const double Room=(Lot.DustKg-Workshop.PackedKg)/Rate-Workshop.DeferredWorkS;
    if(Room>0.) Workshop.DeferredWorkS+=FMath::Min3(Dt*WorkshopRate(OperatorActor),Room,FMath::Max(0.,5.-Workshop.DeferredWorkS));
}

bool FTerraSystemLinks::AdvanceWorkshop(double Dt,bool Assembled,bool Remote,bool BatchLocal)
{
    Assembled=Assembled && HasWorkshopSite();
    bAssembled=Assembled;
    const bool WasRemote=bRemote;
    bRemote=Remote;
    if(!(Dt>=0. && Dt<=60.) || !TerraWorkshop::Valid(Workshop,Cuts)) return false;
    auto Next=Workshop;
    // Empty receipts carry no raw material and must not block a manual queue.
    if(Assembled && HasDeckPosition && Next.DeferredWorkS==0.)
        while(Cuts.IsValidIndex(Next.Cursor) && Cuts[Next.Cursor].DustKg==0.)
            TerraWorkshop::FinishLot(Next);
    // One labor budget. Finish a dispatched trip and drain previously earned
    // packing time before assigning this worker to a reserved mold.
    if(Next.Enabled && Assembled && Next.CastIndex!=INDEX_NONE && Next.DeferredWorkS==0. &&
        (Next.HaulStage==0 || Next.HaulStage==3))
    {
        const double WorkS=TerraWorkshop::Work(Next,Dt);
        if(WorkS<0. || !TerraWorkshop::Valid(Next,Cuts)) return false;
        Workshop=Next;
        if(WorkS>0.) MoldNotice=WorkMold(WorkS,DeckPositionCm,WorkshopActor.Get(),true);
        return true;
    }
    double LocalShiftS=0.;
    const double StationRate=WorkshopRate(nullptr);
    if(Next.Enabled && Assembled && Next.HaulStage!=4 && Cuts.IsValidIndex(Next.Cursor))
    {
        const double WorkS=TerraWorkshop::Work(Next,Dt);
        if(WorkS<0) return false;
        if(StationRate==1.) Next.DeferredWorkS+=WorkS;
        else LocalShiftS=WorkS;
    }
    // Accumulate ordinary labor without constructing an economy graph every
    // render frame. Flush on the observer boundary or before a clock change.
    const bool InTransit=Next.HaulStage==1 || Next.HaulStage==2;
    const bool Dispatch=Next.HaulStage==0 && Cuts.IsValidIndex(Next.Cursor) &&
        Cuts[Next.Cursor].HasPickup && Cuts[Next.Cursor].DustKg>0.;
    const bool CanBatch=!InTransit && !Dispatch && (Remote || (BatchLocal && Next.CastIndex==INDEX_NONE));
    if(!CanBatch || !Assembled || !Next.Enabled || Next.DeferredWorkS>=5. || StationRate!=1.)
    {
        if(Next.DeferredWorkS>0. && !HasDeckPosition) return false;
        if(!TerraWorkshop::Process(Next,Cuts,Next.DeferredWorkS,DeckPositionCm,LabRoute)) return false;
        Next.DeferredWorkS=0.;
        // Deferred time was already earned at its original rate. Never
        // apply a newly installed time field to a previous remote batch.
        if(LocalShiftS>0. && (!HasDeckPosition ||
            !TerraWorkshop::Process(Next,Cuts,LocalShiftS,DeckPositionCm,LabRoute,StationRate))) return false;
    }
    if(!TerraWorkshop::Valid(Next,Cuts)) return false;
    if(Next.Cursor>Workshop.Cursor && !HasWorkshopSite()) return false;
    for(int32 I=Workshop.Cursor;I<Next.Cursor;++I)
        if(PackedAt.Contains(Cuts[I].Stock)) return false;
    double Throughput=Next.PackedKg+Next.ScreenedKg-Workshop.PackedKg-Workshop.ScreenedKg;
    for(int32 I=Workshop.Cursor;I<Next.Cursor;++I)
        {
            Throughput+=Cuts[I].DustKg;
            PackedAt.Add(Cuts[I].Stock,WorkshopCoord);
            WarehousePositions.Add(Cuts[I].Stock,DeckPositionCm);
            // Publication time, including the remote batch delay.
            PackedSeconds.Add(FMath::Max(TimeSeconds(),Cuts[I].TimeS));
        }
    Workshop=Next;
    // The WMS receipt remains the sole owner. Draw only new material crossing
    // the screen, never a remote catch-up queue or a second particle actor.
    if(!Remote && !WasRemote && Assembled && Dt>0. && Throughput>1.e-9 && WorkshopActor.IsValid() &&
        TimeSeconds()>=NextScreenBurstS)
    {
        NextScreenBurstS=TimeSeconds()+.25*(1.+VisualPressure);
        SliceDust::Burst(WorkshopActor->GetWorld(),DeckPositionCm+FVector(0,0,15),
            FVector::UpVector,Throughput);
    }
    return true;
}

double FTerraSystemLinks::HaulRemainingS() const
{
    if(!HasDeckPosition || !Cuts.IsValidIndex(Workshop.Cursor)) return 0.;
    const auto& C=Cuts[Workshop.Cursor];
    if(!C.HasPickup || C.DustKg<=0. || Workshop.HaulStage>=3) return 0.;
    if(Workshop.HaulStage==2) return TerraHaul::Plan(LabRoute,Workshop.WorkerCm,DeckPositionCm).Distance/TerraWorkshop::LoadedSpeed;
    const FVector Start=Workshop.HaulStage==0?DeckPositionCm:Workshop.WorkerCm;
    return TerraHaul::Plan(LabRoute,Start,C.PickupCm).Distance/TerraWorkshop::EmptySpeed+
        TerraHaul::Plan(LabRoute,C.PickupCm,DeckPositionCm).Distance/TerraWorkshop::LoadedSpeed;
}

FString FTerraSystemLinks::WorkshopText() const
{
    const auto& S=Workshop;
    const auto* Lot=Cuts.IsValidIndex(S.Cursor)?&Cuts[S.Cursor]:nullptr;
    if(S.HaulStage==4) return TEXT("Сырьё у игрока • H у верстака — сдать");
    if(S.Enabled && bAssembled && !bWorkshopFault && !S.Working && S.NextDecisionS>S.ShiftS &&
       (Lot || S.CastIndex!=INDEX_NONE))
    {
        const TCHAR* Reason=S.CurrentAction==TEXT("eat")?TEXT("обед"):
            S.CurrentAction==TEXT("rest")?TEXT("отдых"):S.CurrentAction==TEXT("social")?TEXT("общение"):
            S.CurrentAction==TEXT("idle")?TEXT("ожидание"):TEXT("перерыв");
        return FString::Printf(TEXT("K • рабочий • %s • решение через %.0f с • еда %.1f кг • очки дня %lld/%lld"),
            Reason,S.NextDecisionS-S.ShiftS,S.FoodKg,S.Spent,int64(WorldSimNative::WsAgentBudgetApPerDay));
    }
    const TCHAR* Mode=bWorkshopFault?TEXT("ошибка"):bManual?(HaulRemainingS()>0.?TEXT("K для доставки"):TEXT("вручную")):!S.Enabled?TEXT("выкл."):!Lot?TEXT("ожидание сырья"):
        !bAssembled?TEXT("закрепите обе опоры T"):!S.Working?TEXT("перерыв"):bRemote?TEXT("удалённо"):TEXT("в работе");
    if(S.CastIndex!=INDEX_NONE && S.Enabled && (S.HaulStage==0 || S.HaulStage==3))
    {
        const TCHAR* State=!bAssembled?TEXT("закрепите опоры"):!S.Working?TEXT("перерыв"):TEXT("рабочий");
        return FString::Printf(TEXT("Литьё • %s • %s • %.1f / %.1f с • %s"),State,*MoldStatus(),S.CastWorkedS,S.CastDurationS,*MoldNotice);
    }
    if(S.CastIndex!=INDEX_NONE && !S.Enabled)
        return FString::Printf(TEXT("Литьё • %s • %.1f / %.1f с • удерживайте запятую • ] отменить"),*MoldStatus(),
            S.CastWorkedS,S.CastDurationS);
    const double Travel=HaulRemainingS();
    if(Travel<=0. && Lot && bAssembled && (S.Enabled || bManual) && !bWorkshopFault &&
        WorkshopRate(nullptr)==0.) return TEXT("Мастерская • время на верстаке остановлено");
    if(Lot && Travel>0. && S.Enabled && bAssembled && !bWorkshopFault)
        return FString::Printf(TEXT("K • %s • %s • %s %.3f кг • осталось %.1f с пути"),
            Mode,S.HaulStage==2?TEXT("везёт сырьё"):TEXT("едет за сырьём"),*Lot->Material.ToString(),Lot->DustKg,Travel);
    return FString::Printf(TEXT("K • мастерская %s • партий %d/%d • %s • просеяно %.3f кг • фасовка %.3f/%.3f кг"),
        Mode,S.Cursor,Cuts.Num(),Lot?*Lot->Material.ToString():TEXT("—"),S.ScreenedKg,S.PackedKg,Lot?Lot->DustKg:0.);
}
