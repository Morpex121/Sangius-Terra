#include "World/TerraSystemLinks.h"
#include "R3Contracts/Remediation2Contracts.h"
#include "Levels/MaterialLabFixture.h"
#include "Data/MaterialData.h"
#include "Materials/MaterialProfile.h"
#include "Materials/Matter/MatterActiveCoarseCore.h"

double FTerraSystemLinks::SolidBlendTemperature(const FTerraCutReceipt& A,const FTerraCutReceipt& B)
{
    using namespace MatterNative;
    FMatterFineVolume Mixture;
    double LimitK=MAX_dbl;
    for(const auto* C:{&A,&B})
    {
        if(!(C->DustKg>0.) || !(C->DustJ>=0.) ||
            (C->SolidFraction>=0. && C->SolidFraction<1.)) return -1.;
        FMatterFineVolume Stream;
        Stream.H_J=C->DustJ;
        double StreamLimitK=MAX_dbl;
        auto AddPart=[&](FName Name,double Kg)
        {
            const auto* Data=UMaterialLabFixture::FindDataById(Name);
            if(!Data || !(Kg>0.)) return false;
            const auto Profile=Data->ToProfile();
            const double Cp=Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid);
            if(!(Cp>0.) || !(Profile.Density_kgm3>0.f) || !(Profile.MeltingPoint_K>0.f)) return false;
            StreamLimitK=FMath::Min(StreamLimitK,double(Profile.MeltingPoint_K));
            Stream.MassKg+=Kg;
            Stream.VolumeM3+=Kg/Profile.Density_kgm3;
            Stream.HeatCapacityJK+=Cp*Kg;
            return true;
        };
        if(C->DustByMaterialKg.IsEmpty())
        {
            if(!AddPart(C->Material,C->DustKg)) return -1.;
        }
        else
        {
            TArray<FName> Names;
            C->DustByMaterialKg.GetKeys(Names);
            Names.Sort(FNameLexicalLess());
            for(const auto Name:Names)
                if(!AddPart(Name,C->DustByMaterialKg.FindChecked(Name))) return -1.;
        }
        if(!FMath::IsFinite(Stream.MassKg+Stream.H_J+Stream.HeatCapacityJK+Stream.VolumeM3) ||
            FMath::Abs(Stream.MassKg-C->DustKg)>FMath::Max(1.e-12,C->DustKg*1.e-10) ||
            !(Stream.TemperatureK()<StreamLimitK)) return -1.;
        LimitK=FMath::Min(LimitK,StreamLimitK);
        MatterNativeAccumulateVolume(Mixture,Stream);
    }
    const double T=Mixture.TemperatureK();
    return T>=0. && T<LimitK ? T : -1.;
}

// Ideal dry sorting only where a single density cut recovers whole receipts.
// Mixing predicts equilibrium but never exchanges heat between the receipts.
int32 FTerraSystemLinks::DensityOrder(const FTerraCutReceipt& A,const FTerraCutReceipt& B)
{
    auto Range=[](const FTerraCutReceipt& C,double& Low,double& High)
    {
        Low=MAX_dbl; High=0.;
        auto Add=[&](FName Id)
        {
            const auto* Data=UMaterialLabFixture::FindDataById(Id);
            if(!Data) return false;
            const double Rho=Data->ToProfile().Density_kgm3;
            if(!(Rho>0.) || !FMath::IsFinite(Rho)) return false;
            Low=FMath::Min(Low,Rho);
            High=FMath::Max(High,Rho);
            return true;
        };
        if(C.DustByMaterialKg.IsEmpty()) return Add(C.Material);
        for(const auto& P:C.DustByMaterialKg)
            if(!(P.Value>0.) || !Add(P.Key)) return false;
        return true;
    };
    double LoA,HiA,LoB,HiB;
    if(!Range(A,LoA,HiA) || !Range(B,LoB,HiB)) return 0;
    return HiA<LoB ? -1 : HiB<LoA ? 1 : 0;
}

FString FTerraSystemLinks::SortSelected(const FVector& PlayerCm,const AActor* OperatorActor)
{
    const int32 A=SelectedLot,B=Partner(A);
    if(!Cuts.IsValidIndex(A) || !Cuts.IsValidIndex(B) || A>=B || Partner(B)!=A ||
        CarriedIndex!=INDEX_NONE) return TEXT("M — выберите смесь на складе");
    if(!bAssembled || !HasDeckPosition || !Regions.IsValidIndex(ActiveRegion) ||
        Regions[ActiveRegion].Coord!=WorkshopCoord || PlayerCm.ContainsNaN() ||
        FVector::DistSquared(PlayerCm,DeckPositionCm)>FMath::Square(250.))
        return TEXT("Подойдите к собранному верстаку");
    for(int32 I:{A,B})
    {
        const auto Key=Cuts[I].Stock;
        const auto* Pos=WarehousePositions.Find(Key);
        const auto* At=WarehouseOf(Key);
        if(!At || *At!=WorkshopCoord || !Pos || FVector::DistSquared(*Pos,DeckPositionCm)>FMath::Square(250.))
            return TEXT("Доставьте смесь к верстаку");
    }
    for(int32 I:{A,B})
    {
        const FString Block=ProcessingBlock(Cuts[I],OperatorActor,false);
        if(!Block.IsEmpty()) return Block;
    }
    const int32 Order=DensityOrder(Cuts[A],Cuts[B]);
    if(!Order) return TEXT("Нет границы разделения по плотности");
    if(Blends.Num()>=65536) return TEXT("Журнал операций заполнен");
    auto& Op=Blends.AddDefaulted_GetRef();
    Op.First=A; Op.Second=B; Op.MixedS=TimeSeconds(); Op.Site=WorkshopCoord; Op.Separated=true;
    Partners.Remove(A); Partners.Remove(B);
    BlendInput=INDEX_NONE;
    SelectedLot=Order<0?A:B;
    const int32 Heavy=Order<0?B:A;
    WarehousePositions.Add(Cuts[A].Stock,DeckPositionCm);
    WarehousePositions.Add(Cuts[B].Stock,DeckPositionCm);
    return FString::Printf(TEXT("Лёгкая %.3f кг • тяжёлая %.3f кг • H взять лёгкую • M сменить"),
        Cuts[SelectedLot].DustKg,Cuts[Heavy].DustKg);
}

// craftexp/mixing.py, full blending of two packed streams. The cut receipts
// remain the only inventory. No second mass, heat deposit or charge injection.
FString FTerraSystemLinks::BlendText(int32 Index) const
{
    const int32 Other=Partner(Index);
    if(!Cuts.IsValidIndex(Index) || !Cuts.IsValidIndex(Other)) return {};
    TMap<FName,double> Components;
    const auto& A=Cuts[FMath::Min(Index,Other)];
    const auto& B=Cuts[FMath::Max(Index,Other)];
    const double Kg=A.DustKg+B.DustKg;
    if(!(Kg>0.)) return {};
    for(const auto* C:{&A,&B})
    {
        if(C->DustByMaterialKg.IsEmpty()) Components.FindOrAdd(C->Material)+=C->DustKg;
        else for(const auto& P:C->DustByMaterialKg) Components.FindOrAdd(P.Key)+=P.Value;
    }
    Components.KeySort([](const FName& X,const FName& Y){return X.LexicalLess(Y);});
    FString Text=FString::Printf(TEXT("Смесь %.3f кг • %.3f кДж/кг"),Kg,(A.DustJ+B.DustJ)/Kg*.001);
    const double EquilibriumK=SolidBlendTemperature(A,B);
    if(EquilibriumK>=0.) Text+=FString::Printf(TEXT(" • равновесие %.1f K"),EquilibriumK);
    for(const auto& P:Components)
        Text+=FString::Printf(TEXT(" • %s %.2f%%"),*P.Key.ToString(),100.*P.Value/Kg);
    if(A.DustSolidM3>0. && B.DustSolidM3>0.)
        Text+=FString::Printf(TEXT(" • %.3f л твёрдой фазы"),1000.*(A.DustSolidM3+B.DustSolidM3));
    return Text;
}

FString FTerraSystemLinks::BlendSelected(const FVector& PlayerCm,const AActor* OperatorActor)
{
    if(BlendInput!=INDEX_NONE && BlendInput==SelectedLot)
    {
        BlendInput=INDEX_NONE;
        return TEXT("Смешивание отменено");
    }
    if(!bAssembled || !HasDeckPosition || !Regions.IsValidIndex(ActiveRegion) ||
        Regions[ActiveRegion].Coord!=WorkshopCoord || PlayerCm.ContainsNaN() ||
        FVector::DistSquared(PlayerCm,DeckPositionCm)>FMath::Square(250.))
        return TEXT("Для смешивания подойдите к собранному верстаку");
    if(CarriedIndex!=INDEX_NONE) return TEXT("Сначала сдайте груз через H");
    auto Available=[this](int32 I)
    {
        if(!Cuts.IsValidIndex(I) || I>=Workshop.Cursor || I==Workshop.CastIndex || BarOperations.Contains(I) || Partners.Contains(I)) return false;
        const auto& C=Cuts[I];
        const auto* At=WarehouseOf(C.Stock);
        const auto* Pos=WarehousePositions.Find(C.Stock);
        const auto* Move=Transfers.Find(C.Stock);
        return C.DustKg>0. && C.DustJ>=0. && At && *At==WorkshopCoord && Pos &&
            FVector::DistSquared(*Pos,DeckPositionCm)<=FMath::Square(250.) &&
            (!Move || Move->ChangedS<=TimeSeconds()) && C.TimeS<=TimeSeconds() &&
            (!PackedSeconds.IsValidIndex(I) || PackedSeconds[I]<=TimeSeconds());
    };
    if(!Available(SelectedLot)) return TEXT("Выберите через M несмешанную партию у верстака");
    if(BlendInput==INDEX_NONE)
    {
        BlendInput=SelectedLot;
        return FString::Printf(TEXT("%s • M выбрать вторую • точка смешать • повтор отменить"),
            *Cuts[BlendInput].Material.ToString());
    }
    if(!Available(BlendInput))
    {
        BlendInput=INDEX_NONE;
        return TEXT("Первая партия недоступна");
    }
    const int32 A=FMath::Min(BlendInput,SelectedLot),B=FMath::Max(BlendInput,SelectedLot);
    if(!FMath::IsFinite(Cuts[A].DustKg+Cuts[B].DustKg+Cuts[A].DustJ+Cuts[B].DustJ))
        return TEXT("Недопустимый баланс смеси");
    for(int32 I:{A,B})
    {
        const FString Block=ProcessingBlock(Cuts[I],OperatorActor,false);
        if(!Block.IsEmpty()) return Block;
    }
    if(SolidBlendTemperature(Cuts[A],Cuts[B])<0.)
        return TEXT("Сухая смесь недоступна — проверьте состав и температуру сырья");
    if(Blends.Num()>=65536) return TEXT("Журнал операций заполнен");
    auto& Batch=Blends.AddDefaulted_GetRef();
    Batch.First=A; Batch.Second=B; Batch.MixedS=TimeSeconds(); Batch.Site=WorkshopCoord;
    Partners.Add(A,B); Partners.Add(B,A);
    for(int32 I:{A,B}) WarehousePositions.Add(Cuts[I].Stock,DeckPositionCm);
    BlendInput=INDEX_NONE;
    SelectedLot=A;
    return BlendText(A)+TEXT(" • H забрать");
}

bool FTerraSystemLinks::MovePacked(int32 I,FIntPoint Site,const FVector& PlayerCm,bool Pickup)
{
    if(I==Workshop.CastIndex) return false;
    const int32 J=Partner(I);
    if(J!=INDEX_NONE && (J<=I || Partner(J)!=I)) return false;
    for(int32 K:{I,J})
    {
        if(K==INDEX_NONE) continue;
        if(!Cuts.IsValidIndex(K) || K>=Workshop.Cursor) return false;
        const auto& C=Cuts[K];
        const auto* Move=Transfers.Find(C.Stock);
        if(Move && (Move->ChangedS>TimeSeconds() || Move->Moves>=MAX_int64-1)) return false;
        if(Pickup)
        {
            const auto* At=WarehouseOf(C.Stock);
            if(!At || *At!=Site || C.TimeS>TimeSeconds() || !(C.DustKg>0.) ||
               (PackedSeconds.IsValidIndex(K) && PackedSeconds[K]>TimeSeconds())) return false;
        }
        else if(!Move || !Move->InTransit) return false;
    }
    // Resolve the complete packed lot as one ownership claim before any write.
    // The persistent owners are Transfers and CarriedIndex. The local scheduler
    // stages the admission only, and never holds a second copy after return.
    if(LastCargoEvent==MAX_int64 || LastCargoEvent<0 || !Cuts.IsValidIndex(I)) return false;
    namespace MoveContract=CrossSystemRemediation2;
    MoveContract::FStateStore Queue;
    Queue.Epoch=uint64(LastCargoEvent);
    const int64 Event=LastCargoEvent+1;
    const std::string Depot="region/"+std::to_string(Site.X)+"/"+std::to_string(Site.Y);
    const std::string Destination=Pickup?"carrier":Depot;
    MoveContract::FObject Lot;
    Lot.Id="lot/"+std::to_string(I)+"/"+std::to_string(J);
    Lot.Owner=Pickup?Depot:"carrier";
    for(int32 K:{I,J})
    {
        if(K==INDEX_NONE) continue;
        Lot.Mass+=Cuts[K].DustKg;
        Lot.EnthalpyJ+=Cuts[K].DustJ;
    }
    const std::string Token="cargo/"+std::to_string(Event);
    if(!(Lot.Mass>0.) || !Queue.TryAddObject(Lot) ||
       Queue.SubmitRegionMove(Token,Lot.Id,Destination,Queue.Epoch,Event,uint64(Event))!=MoveContract::EStatus::Ok) return false;
    const auto Result=Queue.ResolveRegionMoves(Event);
    if(Result.size()!=1 || Result[0].Code!=MoveContract::EStatus::Ok || Result[0].bReplayed ||
       Result[0].Key!=Token || Result[0].ToOwner!=Destination) return false;
    for(int32 K:{I,J})
    {
        if(K==INDEX_NONE) continue;
        const auto Key=Cuts[K].Stock;
        auto& Move=Transfers.FindOrAdd(Key);
        if(!Pickup && Site!=Move.Warehouse) ++Move.Moves;
        Move.Warehouse=Site;
        Move.ChangedS=TimeSeconds();
        Move.InTransit=Pickup;
        if(Pickup) WarehousePositions.Remove(Key);
        else WarehousePositions.Add(Key,PlayerCm);
    }
    BlendInput=INDEX_NONE;
    return true;
}
