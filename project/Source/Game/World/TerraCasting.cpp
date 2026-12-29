#include "World/TerraSystemLinks.h"
#include "R3Contracts/CrossSystemLedger.h"
#include "Runes/RuneRoomAtomicTransaction.h"
#include "Creature/CreatureDropComponent.h"
#include "GameFramework/Actor.h"
#include "Levels/MaterialLabFixture.h"
#include "Data/MaterialData.h"
#include "Materials/MaterialProfile.h"

FString FTerraSystemLinks::ProcessingBlock(const FTerraCutReceipt& C,const AActor* OperatorActor,bool Hot)
{
    TArray<FName> Names;
    C.DustByMaterialKg.GetKeys(Names);
    if(Names.IsEmpty()) Names.Add(C.Material);
    Names.Sort(FNameLexicalLess());
    for(const auto Id:Names)
    {
        const auto* Data=UMaterialLabFixture::FindDataById(Id);
        if(!Data) return FString::Printf(TEXT("Нет профиля %s"),*Id.ToString());
        auto Rule=Data->ProcessingConstraint;
        if(Rule==EProcessingConstraint::None) Rule=UCreatureDropConstraintLibrary::ResolveConstraint(Id);
        if(Rule==EProcessingConstraint::None) continue;
        if(Hot && Rule==EProcessingConstraint::ColdForge)
            return FString::Printf(TEXT("%s • только холодная обработка"),*Id.ToString());
        if(!IsValid(OperatorActor) || !UCreatureDropComponent::IsConstraintSatisfiedInWorld(
            Rule,OperatorActor,OperatorActor->GetWorld()))
        {
            const FString Requirement=Rule==EProcessingConstraint::DaylightOnly ?
                FString(TEXT("дневной свет")):StaticEnum<EProcessingConstraint>()->GetNameStringByValue(int64(Rule));
            return FString::Printf(TEXT("%s • требуется %s"),*Id.ToString(),*Requirement);
        }
    }
    return {};
}
// Closed cycle evaluated from the same material profile as the workshop.

// craftexp/casting.py: whole-lot, closed thermal cycle in a 6 litre mold.
// No liquid-density column: zero shrinkage. Refuse overflow, never discard mass.
// An ideal external furnace and cooler exchange equal energy with the stock.
static bool TerraMoldPlan(const FTerraCutReceipt& C,double& VolumeOut,double& HeatOut,FMaterialProfile& P)
{
    if(!(C.DustKg>0.) || !(C.DustJ>=0.) || C.DustByMaterialKg.Num()>1 ||
        (C.SolidFraction>=0. && C.SolidFraction<1.)) return false;
    FName Id=C.Material;
    for(const auto& Part:C.DustByMaterialKg)
    {
        if(!(FMath::Abs(Part.Value-C.DustKg)<=C.DustKg*1.e-9)) return false;
        Id=Part.Key;
    }
    const auto* Data=UMaterialLabFixture::FindDataById(Id);
    if(!Data || Data->bDecomposesInsteadOfMelting || (Data->PhysicalType!=EMaterialType::Metal && Data->Category!=TEXT("Metal") &&
        Data->Category!=TEXT("Alloy") && Data->Category!=TEXT("MagicAlloy"))) return false;
    P=Data->ToProfile();
    // A missing boiling plateau does not remove the liquid branch of the
    // catalog enthalpy law. A contradictory positive boiling point is invalid.
    if(!(P.Density_kgm3>0.f && P.MeltingPoint_K>0.f &&
         (P.BoilingPoint_K==0.f || P.BoilingPoint_K>P.MeltingPoint_K) &&
         P.LatentHeatFusion_JPerKg>=0.f)) return false;
    const double Volume=C.DustKg/P.Density_kgm3;
    if(!(Volume>0. && Volume<=.006)) return false;
    // With no boiling data, limit the process to one kelvin above fusion.
    // Do not infer a boiling point from iron or extrapolate a vapor state.
    const float Superheat=P.BoilingPoint_K>0.f ? FMath::Min(10.f,.5f*(P.BoilingPoint_K-P.MeltingPoint_K)) : 1.f;
    const float PourK=P.MeltingPoint_K+Superheat;
    const float Hot=P.EnthalpyJPerKgAtTemperature(PourK);
    float ActualK=0.f;
    EMaterialPhase Phase=EMaterialPhase::Solid;
    P.GetStateFromEnthalpy(Hot,ActualK,Phase);
    if(Phase!=EMaterialPhase::Liquid || !(ActualK>P.MeltingPoint_K) ||
        !(C.DustJ<C.DustKg*P.EnthalpyJPerKgAtTemperature(P.MeltingPoint_K))) return false;
    const double Heat=C.DustKg*Hot-C.DustJ;
    if(!(Heat>0.) || !FMath::IsFinite(Heat)) return false;
    VolumeOut=Volume;
    HeatOut=Heat;
    return true;
}

bool FTerraSystemLinks::MoldCycle(const FTerraCutReceipt& C,double& FillM3,double& CycleJ)
{
    FMaterialProfile Profile;
    double Volume=0.,Heat=0.;
    if(!TerraMoldPlan(C,Volume,Heat,Profile)) return false;
    using namespace CrossSystemCoupling;
    CrossSystemCoupling::FEnergyLedger Exchange;
    if(Exchange.AddFlow(EFlowKind::Source,EEnergyCategory::Thermal,Heat,
        "workshop.furnace","metal","heat")!=CrossSystemCoupling::EStatus::Ok ||
       Exchange.AddFlow(EFlowKind::Sink,EEnergyCategory::Thermal,-Heat,
        "metal","workshop.cooler","cool")!=CrossSystemCoupling::EStatus::Ok ||
       Exchange.ExternalWorkJ!=Exchange.PhysicalLossJ) return false;
    FillM3=Volume;
    CycleJ=Heat;
    return true;
}

// Yard tuning: half a litre per second, 100 kW heating and cooling each.
// Work is reserved until the complete cycle commits. No partial phase mutation.
double FTerraSystemLinks::MoldSeconds(double M3,double HeatJ)
{
    return M3/.0005+2.*HeatJ/100000.;
}

// Use the room's value transaction for the two external heat flows. Only the
// validated work clock is published, so replay cannot heat the lot twice.
static bool TerraMoldTransfer(const FTerraCutReceipt& C,const FMaterialProfile& Profile,
    double Volume,double Q,double T,double& ExcessJ,float& TemperatureK,EMaterialPhase& Phase)
{
    const double HeatS=Q/100000.;
    const double CoolStart=HeatS+Volume/.0005;
    const double Duration=FTerraSystemLinks::MoldSeconds(Volume,Q);
    if(!(T>=0. && T<=Duration) || !FMath::IsFinite(T)) return false;
    RuneRoomAtomicTransaction::FState Stock;
    RuneRoomAtomicTransaction::FTransaction Transfer;
    EMaterialPhase Candidate=EMaterialPhase::Solid;
    if(!Transfer.Begin(Stock) || !Transfer.Stage([&](auto& S)
    {
        auto& Ledger=S.Ledger;
        Ledger.InitialJ=C.DustJ;
        Ledger.ExternalJ=FMath::Min(Q,T*100000.);
        Ledger.LossJ=FMath::Clamp((T-CoolStart)*100000.,0.,Q);
        S.Thermal.PendingHeatJ=FMath::Clamp(FMath::Min(T,Duration-T)*100000.,0.,Q);
        Ledger.ThermalJ=C.DustJ+S.Thermal.PendingHeatJ;
        float K=0.f;
        Profile.GetStateFromEnthalpy(float(Ledger.ThermalJ/C.DustKg),K,Candidate);
        S.Thermal.TemperatureK=K;
        Ledger.Reconcile();
    }) || !Transfer.Commit([&](const auto& S)
    {
        return S.Ledger.bValid && RuneRoomSI::IncrementalEnergyValid(S.Ledger.ResidualJ,Q) &&
            FMath::IsFinite(S.Thermal.TemperatureK) && S.Thermal.TemperatureK>=0. &&
            Candidate!=EMaterialPhase::Gas && Candidate!=EMaterialPhase::Plasma;
    })) return false;
    ExcessJ=Stock.Thermal.PendingHeatJ;
    TemperatureK=float(Stock.Thermal.TemperatureK);
    Phase=Candidate;
    return true;
}

// The saved work clock is the only progress variable. Heating and cooling
// are signed exchanges with an ideal external furnace and cooler.
bool FTerraSystemLinks::MoldState(double& ExcessJ,float& TemperatureK,const TCHAR*& Stage) const
{
    const int32 I=Workshop.CastIndex;
    if(!Cuts.IsValidIndex(I)) return false;
    const auto& C=Cuts[I];
    double M3=0.,Q=0.;
    const double T=Workshop.CastWorkedS;
    FMaterialProfile Profile;
    if(!TerraMoldPlan(C,M3,Q,Profile) || !(T>=0. && T<Workshop.CastDurationS) ||
        Workshop.CastDurationS!=MoldSeconds(M3,Q)) return false;
    const double HeatS=Q/100000.;
    const double CoolStart=HeatS+M3/.0005;
    EMaterialPhase Phase=EMaterialPhase::Solid;
    if(!TerraMoldTransfer(C,Profile,M3,Q,T,ExcessJ,TemperatureK,Phase)) return false;
    Stage=T<HeatS ? TEXT("нагрев") : T<CoolStart ? TEXT("заливка") : TEXT("охлаждение");
    if(TemperatureK==Profile.MeltingPoint_K && Phase==EMaterialPhase::Solid)
        Stage=T<HeatS ? TEXT("плавление") : TEXT("кристаллизация");
    return FMath::IsFinite(TemperatureK) && Phase!=EMaterialPhase::Gas && Phase!=EMaterialPhase::Plasma;
}

FString FTerraSystemLinks::MoldStatus() const
{
    double Heat=0.;
    float K=0.f;
    const TCHAR* Stage=nullptr;
    if(!MoldState(Heat,K,Stage)) return TEXT("форма недоступна");
    return FString::Printf(TEXT("%s • %.1f K • +%.2f кДж"),Stage,K,Heat*.001);
}

FString FTerraSystemLinks::PrepareCast(const FVector& PlayerCm,const AActor* OperatorActor,double& V,double& Q) const
{
    const int32 I=SelectedLot;
    if(!Cuts.IsValidIndex(I) || I>=Workshop.Cursor || CarriedIndex!=INDEX_NONE ||
       Partners.Contains(I) || BarOperations.Contains(I)) return TEXT("M — выберите отдельную партию металла");
    const auto& C=Cuts[I];
    const auto* Where=WarehouseOf(C.Stock);
    const auto* Pos=WarehousePositions.Find(C.Stock);
    if(!bAssembled || !HasDeckPosition || !Regions.IsValidIndex(ActiveRegion) ||
       Regions[ActiveRegion].Coord!=WorkshopCoord || !Where || *Where!=WorkshopCoord ||
       PlayerCm.ContainsNaN() || !Pos || FVector::DistSquared(*Pos,DeckPositionCm)>62500. ||
       FVector::DistSquared(PlayerCm,DeckPositionCm)>62500.) return TEXT("Доставьте металл к собранному верстаку");
    const FString Block=ProcessingBlock(C,OperatorActor,true);
    if(!Block.IsEmpty()) return Block;
    V=Q=0.;
    if(!MoldCycle(C,V,Q)) return TEXT("Нужен один твёрдый металл с данными плавления • форма до 6 л");
    if(Blends.Num()>=65536) return TEXT("Журнал операций заполнен");
    return {};
}

FString FTerraSystemLinks::CastSelected(const FVector& PlayerCm,const AActor* OperatorActor)
{
    if(Workshop.CastIndex!=INDEX_NONE)
    {
        Workshop.CastIndex=INDEX_NONE;
        Workshop.CastWorkedS=Workshop.CastDurationS=0.;
        return TEXT("Литьё отменено • металл остался на складе");
    }
    double V=0.,Q=0.;
    const FString Reason=PrepareCast(PlayerCm,OperatorActor,V,Q);
    if(!Reason.IsEmpty()) return Reason;
    const int32 I=SelectedLot;
    MoldNotice.Reset();
    Workshop.CastIndex=I;
    Workshop.CastDurationS=MoldSeconds(V,Q);
    Workshop.CastWorkedS=0.;
    BlendInput=INDEX_NONE;
    return FString::Printf(TEXT("Литьё %.1f с • K рабочий или удерживайте запятую вручную • ] отменить"),
        Workshop.CastDurationS);
}

FString FTerraSystemLinks::WorkMold(double Dt,const FVector& PlayerCm,const AActor* OperatorActor,bool ByWorker)
{
    const int32 I=Workshop.CastIndex;
    if(!Cuts.IsValidIndex(I) || Workshop.Enabled!=ByWorker || !bAssembled || !HasDeckPosition ||
       !(Dt>0. && Dt<=(ByWorker?60.:1.)) || PlayerCm.ContainsNaN() || (!ByWorker && CarriedIndex!=INDEX_NONE) ||
       FVector::DistSquared(PlayerCm,DeckPositionCm)>62500.) return {};
    const auto& C=Cuts[I];
    const auto* Where=WarehouseOf(C.Stock);
    const auto* Pos=WarehousePositions.Find(C.Stock);
    if(!Where || *Where!=WorkshopCoord || !Pos || FVector::DistSquared(*Pos,DeckPositionCm)>62500. ||
       Partners.Contains(I) || BarOperations.Contains(I)) return TEXT("Форма недоступна • ] отменить");
    const double Rate=WorkshopRate(ByWorker?nullptr:OperatorActor);
    if(!(Rate>0.)) return TEXT("Литьё приостановлено • время остановлено");
    const double Next=Workshop.CastWorkedS+Dt*Rate;
    FMaterialProfile Profile;
    double Volume=0.,RequiredJ=0.,ExcessJ=0.;
    float K=0.f;
    EMaterialPhase Phase=EMaterialPhase::Solid;
    if(!FMath::IsFinite(Next) || !TerraMoldPlan(C,Volume,RequiredJ,Profile) ||
        Workshop.CastDurationS!=MoldSeconds(Volume,RequiredJ) ||
        !TerraMoldTransfer(C,Profile,Volume,RequiredJ,FMath::Min(Next,Workshop.CastDurationS),ExcessJ,K,Phase))
        return TEXT("Литьё остановлено • проверьте тепловой баланс");
    // Re-evaluate world constraints at one-second boundaries and at commit.
    if(Next<Workshop.CastDurationS && FMath::FloorToDouble(Next)!=FMath::FloorToDouble(Workshop.CastWorkedS))
    {
        const FString Wait=ProcessingBlock(C,OperatorActor,true);
        if(!Wait.IsEmpty()) return Wait;
    }
    if(Next<Workshop.CastDurationS)
    {
        Workshop.CastWorkedS=Next;
        return {};
    }
    const FString Block=ProcessingBlock(C,OperatorActor,true);
    if(!Block.IsEmpty()) return Block;
    double V=0.,Q=0.;
    if(Blends.Num()>=65536 || !MoldCycle(C,V,Q) || MoldSeconds(V,Q)!=Workshop.CastDurationS)
        return TEXT("Параметры формы изменились • ] отменить");
    Workshop.CastIndex=INDEX_NONE;
    Workshop.CastWorkedS=Workshop.CastDurationS=0.;
    if(!ByWorker) SelectedLot=I;
    const int32 OpIndex=Blends.AddDefaulted();
    auto& Op=Blends[OpIndex];
    Op.First=I; Op.CastBar=true; Op.Site=WorkshopCoord; Op.MixedS=TimeSeconds();
    Op.FillM3=V; Op.CycleJ=Q;
    BarOperations.Add(I,OpIndex);
    BlendInput=INDEX_NONE;
    WarehousePositions.Add(C.Stock,DeckPositionCm);
    return FString::Printf(TEXT("Слиток %.3f кг • форма %.2f%% • нагрев и охлаждение по %.2f кДж • H забрать"),
        C.DustKg,V/.006*100.,Q*.001);
}
