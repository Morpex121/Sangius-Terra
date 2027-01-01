#include "World/TerraSystemLinks.h"
#include "Materials/MaterialStateComponent.h"
#include "GameFramework/Pawn.h"
#include "Terrain/StTerrainWorld.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeWorldgen.h"

namespace TerraRegions
{
    static FString Id(int32 Seed,FIntPoint P)
    {
        using namespace WorldSimNative;
        auto K=FWsJson::MakeObject();
        K.Set("seed",FWsJson::MakeInt(Seed));
        K.Set("ix",FWsJson::MakeInt(P.X));
        K.Set("iy",FWsJson::MakeInt(P.Y));
        const auto Value=WsStableId("reg","terralab/terrain32/v1",K);
        return UTF8_TO_TCHAR(Value.c_str());
    }
}

void FTerraSystemLinks::TrackRegions(AStTerrainWorld* Terrain,const FVector& PlayerCm,const FVector& DeckCm,double Dt)
{
    if(!Terrain || !FMath::IsFinite(Dt) || Dt<0 || PlayerCm.ContainsNaN() || DeckCm.ContainsNaN() ||
        PlayerCm.GetAbsMax()>1.e10 || DeckCm.GetAbsMax()>1.e10) return;
    if(RegionWorld.Get()!=Terrain || TerrainSeed!=Terrain->Seed) BindDepots(Terrain);
    TerrainSeed=Terrain->Seed;
    ViewerCm=PlayerCm;
    RegionWorld=Terrain;
    const auto Position=Terrain->RegionAt(PlayerCm);
    const auto Site=Terrain->RegionAt(DeckCm);
    const auto& Rings=Terrain->GetChunkRings();
    if(Site!=WorkshopCoord || WorkshopRegion.IsEmpty())
    {
        // Flush work accrued at the old site before moving the workbench.
        if(Workshop.DeferredWorkS>0 && HasWorkshopSite() && !AdvanceWorkshop(0.,false,false))
        {
            bWorkshopFault=true;
            return;
        }
        WorkshopCoord=Site;
        WorkshopRegion=Rings.Contains(Site)?TerraRegions::Id(TerrainSeed,Site):FString();
    }
    DeckPositionCm=DeckCm;
    HasDeckPosition=true;
    int32 Next=INDEX_NONE;
    if(Rings.Contains(Position))
    {
        if(auto* I=Visited.Find(Position)) Next=*I;
        else
        {
            Next=Regions.AddDefaulted();
            Regions[Next].Coord=Position;
            Regions[Next].StableId=TerraRegions::Id(TerrainSeed,Position);
            Visited.Add(Position,Next);
        }
    }
    if(ActiveRegion!=Next)
    {
        if(Regions.IsValidIndex(ActiveRegion)) Regions[ActiveRegion].LastExitS=TimeSeconds();
        ActiveRegion=Next;
        BlendInput=INDEX_NONE;
        SelectedLot=INDEX_NONE;
        if(Regions.IsValidIndex(Next)) ++Regions[Next].Visits;
    }
    if(Regions.IsValidIndex(Next)) Regions[Next].ActiveS+=Dt;
    // Derived regional climate only. The terrain owns height, water and vegetation.
    if(SurveyRegion!=Next)
    {
        SurveyText.Reset();
        SurveyRegion=Next;
        if(Regions.IsValidIndex(Next))
        {
            const double X=(Position.X+.5)*32.,Y=(Position.Y+.5)*32.;
            const double Moisture=WorldSimNative::WsWorldgenMoistureAtM(X,Y,TerrainSeed);
            double HeightM=0.;
            if(Moisture>=0. && Moisture<=1. && Terrain->SampleRegionHeightM(X,Y,HeightM))
                {
                const auto Biome=WorldSimNative::WsWorldgenBiome(HeightM,Moisture);
                const TCHAR* Name=Biome=="water"?TEXT("водоём"):Biome=="tundra"?TEXT("тундра"):
                    Biome=="steppe"?TEXT("степь"):Biome=="grassland"?TEXT("луг"):
                    Biome=="forest"?TEXT("лес"):TEXT("высокогорье");
                SurveyText=FString::Printf(TEXT(" • %s • центр %.1f м • индекс влаги %.2f"),Name,HeightM,Moisture);
                const auto Resource=WorldSimNative::WsResourcesAt(TerrainSeed,Position.X,Position.Y);
                SurveyText+=FString::Printf(TEXT("\nИндексы участка • плодородие %.2f • руда %.2f • древесина %.2f"),
                    Resource.Fertility,Resource.Ore,Resource.Wood);
            }
        }
    }
}

bool FTerraSystemLinks::RecordSoilChange(const FTerraSoilChange& Change)
{
    if(!Change.Valid()) return false;
    if(!SoilChanges.IsEmpty())
    {
        const auto& Last=SoilChanges.Last();
        if(Last.CenterCm==Change.CenterCm && Last.RadiusCm==Change.RadiusCm &&
            Last.From==Change.From && Last.To==Change.To) return true;
    }
    SoilChanges.Add(Change);
    return true;
}

void FTerraSystemLinks::RestoreSoil(UMaterialStateComponent* Material) const
{
    if(SoilChanges.IsEmpty() || !IsValid(Material) || !IsValid(Material->GetOwner())) return;
    const auto Position=Material->GetOwner()->GetActorLocation();
    for(const auto& P:SoilChanges)
        if(Material->Profile.MaterialName==P.From &&
            FVector::DistSquared(Position,P.CenterCm)<=FMath::Square(double(P.RadiusCm)))
            Material->Profile.MaterialName=P.To;
}

void FTerraSystemLinks::SaveRegions(UTerraSystemsSave& S) const
{
    S.TerrainSeed=TerrainSeed;
    S.SoilChanges=SoilChanges;
    S.Regions=Regions;
    S.Regions.Sort([](const FTerraRegionMemory& A,const FTerraRegionMemory& B)
    {
        return A.Coord.X!=B.Coord.X ? A.Coord.X<B.Coord.X : A.Coord.Y<B.Coord.Y;
    });
    S.ActiveRegion=ActiveRegion;
    if(Regions.IsValidIndex(ActiveRegion))
    {
        const auto Current=Regions[ActiveRegion].Coord;
        S.ActiveRegion=S.Regions.IndexOfByPredicate([Current](const auto& R){return R.Coord==Current;});
    }
    S.WorkshopRegion=WorkshopRegion;
    S.WorkshopCell=WorkshopCoord;
    S.RegionVersion=1;
    S.PackedAt=PackedAt;
    S.Transfers=Transfers;
    S.LastCargoEvent=LastCargoEvent;
    S.Blends=Blends;
    S.WarehousePositions=WarehousePositions;
}

bool FTerraSystemLinks::RestoreRegions(const UTerraSystemsSave& S,const AStTerrainWorld* Terrain)
{
    if(!Terrain || S.LastCargoEvent<0 || S.Regions.Num()>Terrain->GetChunkRings().Num() ||
        (S.ActiveRegion!=INDEX_NONE && !S.Regions.IsValidIndex(S.ActiveRegion))) return false;
    if((!S.Regions.IsEmpty() || !S.WorkshopRegion.IsEmpty() || !S.SoilChanges.IsEmpty()) &&
        S.TerrainSeed!=Terrain->Seed) return false;
    for(const auto& Patch:S.SoilChanges) if(!Patch.Valid()) return false;
    if(S.RegionVersion<0 || S.RegionVersion>1 || S.Workshop.Cursor<0 || S.Workshop.Cursor>S.Cuts.Num()) return false;
    auto Lots=S.PackedAt;
    if(S.RegionVersion==1)
    {
        if(!S.WorkshopRegion.IsEmpty() && (!Terrain->GetChunkRings().Contains(S.WorkshopCell) ||
            S.WorkshopRegion!=TerraRegions::Id(Terrain->Seed,S.WorkshopCell))) return false;
        if(S.Workshop.DeferredWorkS>0 && S.WorkshopRegion.IsEmpty()) return false;
    }
    else if(S.Workshop.Cursor>0)
    {
        // Old snapshots have no location history. Keep completed lots unlocated.
        for(int32 I=0;I<S.Workshop.Cursor;++I)
            Lots.Add(S.Cuts[I].Stock,FIntPoint(MAX_int32,MAX_int32));
    }
    if(Lots.Num()!=S.Workshop.Cursor) return false;
    for(int32 I=0;I<S.Workshop.Cursor;++I)
    {
        const auto* Cell=Lots.Find(S.Cuts[I].Stock);
        if(!Cell || (*Cell!=FIntPoint(MAX_int32,MAX_int32) && !Terrain->GetChunkRings().Contains(*Cell))) return false;
    }
    TMap<FIntPoint,int32> Index;
    const double End=S.ClockSeconds+S.Remainder;
    double Total=0.;
    for(int32 I=0;I<S.Regions.Num();++I)
    {
        const auto& R=S.Regions[I];
        if(!Terrain->GetChunkRings().Contains(R.Coord) || Index.Contains(R.Coord) ||
            R.StableId!=TerraRegions::Id(Terrain->Seed,R.Coord) || R.Visits<=0 || R.Visits==MAX_int64 ||
            !(R.ActiveS>=0 && R.ActiveS<=End+.01) || !(R.LastExitS>=0 && R.LastExitS<=End+.01)) return false;
        Total+=R.ActiveS;
        Index.Add(R.Coord,I);
    }
    if(Total>End+.01 || S.Transfers.Num()>Lots.Num()) return false;
    if(S.Blends.Num()>65536) return false;
    TMap<int32,const FTerraBlend*> Active;
    TMap<int32,int32> Pairs;
    double LastMix=0.;
    TMap<int32,int32> Bars;
    for(int32 OpIndex=0;OpIndex<S.Blends.Num();++OpIndex)
    {
        const auto& Mix=S.Blends[OpIndex];
        const int32 A=Mix.First,B=Mix.Second;
        if(A<0 || A>=S.Workshop.Cursor || Bars.Contains(A) || !Index.Contains(Mix.Site) ||
            !(Mix.MixedS>=LastMix && Mix.MixedS<=End+1.e-6)) return false;
        if(Mix.CastBar)
        {
            double V=0.,Q=0.;
            const auto& C=S.Cuts[A];
            const auto* Move=S.Transfers.Find(C.Stock);
            if(B!=INDEX_NONE || Mix.Separated || Pairs.Contains(A) || C.TimeS>Mix.MixedS ||
               (S.PackedSeconds.IsValidIndex(A) && S.PackedSeconds[A]>Mix.MixedS) ||
               ((!Move || Move->ChangedS<Mix.MixedS) && ((Move?Move->Warehouse:Lots.FindChecked(C.Stock))!=Mix.Site ||
                   (Move && Move->InTransit))) ||
               !MoldCycle(C,V,Q) || Mix.FillM3!=V || Mix.CycleJ!=Q) return false;
            Bars.Add(A,OpIndex);
            LastMix=Mix.MixedS;
            continue;
        }
        if(Mix.FillM3!=0. || Mix.CycleJ!=0. || Bars.Contains(B) || A>=B || B>=S.Workshop.Cursor ||
            !Index.Contains(Mix.Site) || !(Mix.MixedS>=LastMix && Mix.MixedS<=End+1.e-6)) return false;
        if(SolidBlendTemperature(S.Cuts[A],S.Cuts[B])<0.) return false;
        LastMix=Mix.MixedS;
        for(int32 I:{A,B})
            if(S.Cuts[I].TimeS>Mix.MixedS ||
               (S.PackedSeconds.IsValidIndex(I) && S.PackedSeconds[I]>Mix.MixedS)) return false;
        if(Mix.Separated)
        {
            if(Pairs.FindRef(A)!=B || !Active.Contains(A) ||
                !DensityOrder(S.Cuts[A],S.Cuts[B])) return false;
            Pairs.Remove(A); Pairs.Remove(B); Active.Remove(A);
        }
        else
        {
            if(Pairs.Contains(A) || Pairs.Contains(B)) return false;
            Pairs.Add(A,B); Pairs.Add(B,A);
            Active.Add(A,&Mix);
        }
    }
    // Historical pairs can travel independently after sorting.
    for(const auto& Entry:Active)
    {
        const auto& Mix=*Entry.Value;
        const int32 A=Mix.First,B=Mix.Second;
        FIntPoint Common=FIntPoint::ZeroValue;
        bool Held=false;
        for(int32 K:{A,B})
        {
            const auto& C=S.Cuts[K];
            if(!(C.DustKg>0.) || !(C.DustJ>=0.) || C.TimeS>Mix.MixedS ||
                (S.PackedSeconds.IsValidIndex(K) && S.PackedSeconds[K]>Mix.MixedS)) return false;
            const auto* Move=S.Transfers.Find(C.Stock);
            const auto Cell=Move?Move->Warehouse:Lots.FindChecked(C.Stock);
            const bool Carrying=Move && Move->InTransit;
            if((!Move || Move->ChangedS<Mix.MixedS) && (Cell!=Mix.Site || Carrying)) return false;
            if(K==A) { Common=Cell; Held=Carrying; }
            else if(Cell!=Common || Held!=Carrying) return false;
        }
        if(!Held)
        {
            const auto* PA=S.WarehousePositions.Find(S.Cuts[A].Stock);
            const auto* PB=S.WarehousePositions.Find(S.Cuts[B].Stock);
            if(!PA || !PB || *PA!=*PB) return false;
        }
    }
    int32 InHand=INDEX_NONE,Found=0;
    if(S.Workshop.HaulStage==4)
    {
        if(S.RegionVersion!=1 || S.WorkshopRegion.IsEmpty() || !S.Cuts.IsValidIndex(S.Workshop.Cursor) ||
            !S.Cuts[S.Workshop.Cursor].HasPickup || !(S.Cuts[S.Workshop.Cursor].DustKg>0.) ||
            S.Workshop.DeferredWorkS!=0.) return false;
        InHand=S.Workshop.Cursor;
    }
    for(int32 I=0;I<S.Workshop.Cursor;++I)
    {
        const auto& C=S.Cuts[I];
        const auto* Move=S.Transfers.Find(C.Stock);
        if(!Move) continue;
        ++Found;
        const double Packed=S.PackedSeconds.IsValidIndex(I)?S.PackedSeconds[I]:C.TimeS;
        if(!Index.Contains(Move->Warehouse) || !Index.Contains(Lots.FindChecked(C.Stock)) ||
           !(C.DustKg>0.) || !FMath::IsFinite(C.DustKg) || Move->Moves<0 || Move->Moves==MAX_int64 ||
           !(Move->ChangedS>=FMath::Max(Packed,C.TimeS) && Move->ChangedS<=End+1.e-6) ||
           (Move->Moves==0 && Move->Warehouse!=Lots.FindChecked(C.Stock))) return false;
        if(Move->InTransit)
        {
            if(InHand!=INDEX_NONE)
            {
                const auto* Mate=Pairs.Find(InHand);
                if(!Mate || *Mate!=I) return false;
                continue;
            }
            InHand=I;
        }
    }
    if(Found!=S.Transfers.Num()) return false;
    if(S.WarehousePositions.Num()>Lots.Num()) return false;
    for(const auto& P:S.WarehousePositions)
    {
        const auto* Origin=Lots.Find(P.Key);
        const auto* Move=S.Transfers.Find(P.Key);
        if(!Origin || (Move && Move->InTransit) || P.Value.ContainsNaN() ||
            P.Value.GetAbsMax()>1.e10 || Terrain->RegionAt(P.Value)!=(Move?Move->Warehouse:*Origin)) return false;
    }
    if(S.Workshop.CastIndex!=INDEX_NONE)
    {
        const int32 I=S.Workshop.CastIndex;
        if(I<0 || I>=S.Workshop.Cursor || Pairs.Contains(I) || Bars.Contains(I)) return false;
        const auto& C=S.Cuts[I];
        const auto* Move=S.Transfers.Find(C.Stock);
        double V=0.,Q=0.;
        if(!Index.Contains(Move?Move->Warehouse:Lots.FindChecked(C.Stock)) ||
           (Move && Move->InTransit) || !S.WarehousePositions.Contains(C.Stock) ||
           !MoldCycle(C,V,Q) || MoldSeconds(V,Q)!=S.Workshop.CastDurationS ||
           !(S.Workshop.CastWorkedS>=0. && S.Workshop.CastWorkedS<S.Workshop.CastDurationS)) return false;
    }
    BarOperations=MoveTemp(Bars);
    Blends=S.Blends;
    Partners=MoveTemp(Pairs);
    BlendInput=INDEX_NONE;
    WarehousePositions=S.WarehousePositions;
    Transfers=S.Transfers;
    LastCargoEvent=S.LastCargoEvent;
    CarriedIndex=InHand;
    SelectedLot=INDEX_NONE;
    TerrainSeed=Terrain->Seed;
    RegionWorld=Terrain;
    BindDepots(Terrain);
    Regions=S.Regions; Visited=MoveTemp(Index); ActiveRegion=S.ActiveRegion;
    SoilChanges=S.SoilChanges;
    WorkshopRegion=S.WorkshopRegion;
    WorkshopCoord=S.WorkshopCell;
    PackedAt=MoveTemp(Lots);
    SearchRegion=INDEX_NONE;
    ShownLot=INDEX_NONE;
    StockRefreshS=0.;
    SteamSurvey.Reset();
    SurveyRegion=INDEX_NONE;
    SurveyText.Reset();
    return true;
}

void FTerraSystemLinks::BindDepots(const AStTerrainWorld* Terrain)
{
    using namespace WorldSimNative;
    Depots.Reset();
    for(const auto& Pair:Terrain->GetChunkRings())
    {
        const auto Cell=Pair.Key;
        if(!WsSettlementCandidate(Terrain->Seed,Cell.X,Cell.Y)) continue;
        FVector Center;
        double Height=0.;
        if(!Terrain->LandCenter(Cell,Center,Height)) continue;
        const double Wet=WsWorldgenMoistureAtM((Cell.X+.5)*32.,(Cell.Y+.5)*32.,Terrain->Seed);
        const auto Field=WsResourcesAt(Terrain->Seed,Cell.X,Cell.Y);
        const auto Site=WsSettlementAt(Terrain->Seed,Cell.X,Cell.Y,Height,WsWorldgenBiome(Height,Wet),Field.Key);
        if(Site.IsNull()) continue;
        const auto* History=Site.Find("history");
        const auto* Culture=Site.Find("culture");
        const auto* Id=Site.Find("id");
        if(!History || History->ArrayValue.empty() || !Culture || !Id) continue;
        const auto* FirstYear=History->ArrayValue.front().Find("year");
        if(!FirstYear) continue;
        auto& Depot=Depots.AddDefaulted_GetRef();
        Depot.Coord=Cell;
        Depot.Id=UTF8_TO_TCHAR(Id->StringValue.c_str());
        Depot.Founded=FirstYear->IntValue;
        const auto& Group=Culture->StringValue;
        const TCHAR* Label=Group=="riverfolk"?TEXT("Речники"):Group=="forest_wardens"?TEXT("Лесные стражи"):
            Group=="steppe_clans"?TEXT("Степные кланы"):TEXT("Горцы");
        Depot.Name=FString::Printf(TEXT("%s [%d,%d]"),Label,Cell.X,Cell.Y);
    }
    Depots.Sort([](const FRegionalDepot& A,const FRegionalDepot& B){return A.Id<B.Id;});
}

FString FTerraSystemLinks::DepotText() const
{
    const auto* Terrain=RegionWorld.Get();
    if(!Terrain || !Regions.IsValidIndex(ActiveRegion)) return {};
    const auto Current=Regions[ActiveRegion].Coord;
    const auto Here=Terrain->TerrainMeters(ViewerCm);
    const FRegionalDepot* Nearest=nullptr;
    FVector2D Offset=FVector2D::ZeroVector;
    for(const auto& Depot:Depots)
    {
        const auto Cell=Depot.Coord;
        if(Cell==Current)
            return FString::Printf(TEXT("\nСклад • %s • основан в %lld г. • H — груз"),*Depot.Name,Depot.Founded);
        const auto Delta=FVector2D((Cell.X+.5)*32.,(Cell.Y+.5)*32.)-Here;
        if(!Nearest || Delta.SizeSquared()<Offset.SizeSquared())
        {
            Nearest=&Depot;
            Offset=Delta;
        }
    }
    if(!Nearest) return {};
    return FString::Printf(TEXT("\nБлижайший склад поселения • %s • %.0f м (X%+.0f Y%+.0f)"),
        *Nearest->Name,Offset.Size(),Offset.X,Offset.Y);
}

FString FTerraSystemLinks::RegionText() const
{
    if(!Regions.IsValidIndex(ActiveRegion)) return TEXT("За картой");
    const auto& R=Regions[ActiveRegion];
    return FString::Printf(TEXT("Участок %d,%d • визит %lld • изучено %d"),R.Coord.X,R.Coord.Y,R.Visits,Regions.Num())+CargoText();
}

FString FTerraSystemLinks::LotText(int32 Index) const
{
    if(!Cuts.IsValidIndex(Index)) return {};
    const auto& C=Cuts[Index];
    if(!(C.DustKg>0.)) return {};
    FString Result;
    TArray<FName> Parts;
    C.DustByMaterialKg.GetKeys(Parts);
    Parts.Sort(FNameLexicalLess());
    if(Parts.IsEmpty()) Result+=TEXT(" • ")+C.Material.ToString();
    for(const FName Id:Parts)
        Result+=FString::Printf(TEXT(" • %s %.4g кг"),*Id.ToString(),C.DustByMaterialKg.FindChecked(Id));
    if(C.DustSolidM3>0.) Result+=FString::Printf(TEXT(" • твёрдый объём %.3f л"),1000.*C.DustSolidM3);
    if(Index>=Workshop.Cursor)
    {
        if(Index==Workshop.Cursor && Workshop.HaulStage==4) return Result+TEXT(" • сырьё у игрока");
        if(Index==Workshop.Cursor && Workshop.HaulStage==2) return Result+TEXT(" • везёт рабочий");
        if(Index==Workshop.Cursor && Workshop.HaulStage==3) return Result+TEXT(" • на верстаке");
        return Result+TEXT(" • ожидает обработки");
    }
    const auto* Site=WarehouseOf(C.Stock);
    if(Site && !Transfers.Contains(C.Stock))
        Result+=*Site==FIntPoint(MAX_int32,MAX_int32)?TEXT(" • участок неизвестен"):
            FString::Printf(TEXT(" • склад %d,%d"),Site->X,Site->Y);
    if(const auto* Op=BarOperations.Find(Index))
        Result+=FString::Printf(TEXT(" • слиток %.3f л • нагрев и охлаждение по %.2f кДж"),
            Blends[*Op].FillM3*1000.,Blends[*Op].CycleJ*.001);
    if(Partners.Contains(Index)) Result+=TEXT(" • ")+BlendText(Index);
    if(const auto* Move=Transfers.Find(C.Stock))
    {
        Result+=Move->InTransit?TEXT(" • у игрока"):
            FString::Printf(TEXT(" • доставлено %d,%d"),Move->Warehouse.X,Move->Warehouse.Y);
    }
    if(PackedSeconds.IsValidIndex(Index) && PackedSeconds[Index]>=C.TimeS)
        Result+=FString::Printf(TEXT(" • от реза до склада %.1f с"),PackedSeconds[Index]-C.TimeS);
    return Result;
}

const FIntPoint* FTerraSystemLinks::WarehouseOf(FName Stock) const
{
    if(const auto* Move=Transfers.Find(Stock))
        return Move->InTransit?nullptr:&Move->Warehouse;
    return FindLot(Stock);
}

bool FTerraSystemLinks::LocateDust(int32 Index,const APawn* Player,FVector& OutCm) const
{
    if(!Cuts.IsValidIndex(Index)) return false;
    const auto& C=Cuts[Index];
    if(Index==CarriedIndex || Index==Partner(CarriedIndex))
    {
        if(!IsValid(Player)) return false;
        OutCm=Player->GetActorLocation();
        return true;
    }
    if(Index==Workshop.CastIndex && HasDeckPosition && WarehouseOf(C.Stock) &&
        *WarehouseOf(C.Stock)==WorkshopCoord && WarehousePositions.Contains(C.Stock) &&
        FVector::DistSquared(WarehousePositions.FindChecked(C.Stock),DeckPositionCm)<=62500.)
    {
        OutCm=DeckPositionCm;
        return true;
    }
    if(Index<Workshop.Cursor)
    {
        const auto* Pos=WarehousePositions.Find(C.Stock);
        if(!Pos) return false; // Pre-location saves know only the region.
        OutCm=*Pos;
        return true;
    }
    if(Index==Workshop.Cursor && Workshop.HaulStage==2) OutCm=Workshop.WorkerCm;
    else if(Index==Workshop.Cursor && (Workshop.HaulStage==3 || !C.HasPickup))
    {
        if(!HasDeckPosition) return false;
        OutCm=DeckPositionCm;
    }
    else if(C.HasPickup) OutCm=C.PickupCm;
    else return false;
    return true;
}

double FTerraSystemLinks::CargoKg() const
{
    if(!Cuts.IsValidIndex(CarriedIndex)) return 0.;
    const int32 J=Partner(CarriedIndex);
    return Cuts[CarriedIndex].DustKg+(Cuts.IsValidIndex(J)?Cuts[J].DustKg:0.);
}

FString FTerraSystemLinks::CargoText() const
{
    const bool ToDeck=Workshop.HaulStage==4 && HasDeckPosition && Cuts.IsValidIndex(Workshop.Cursor);
    const bool Pickup=CarriedIndex==INDEX_NONE && !Workshop.Enabled && Workshop.HaulStage==0 &&
        Cuts.IsValidIndex(Workshop.Cursor) && Cuts[Workshop.Cursor].HasPickup &&
        Cuts[Workshop.Cursor].DustKg>0. && HasWorkshopSite() && SelectedLot==INDEX_NONE;
    if(ToDeck || Pickup)
    {
        const auto& Raw=Cuts[Workshop.Cursor];
        const FVector Delta=(ToDeck?DeckPositionCm:Raw.PickupCm)-ViewerCm;
        const double D=Delta.Size()*.01;
        const TCHAR* Action=ToDeck?TEXT("верстак"):TEXT("сырьё");
        if(D<=2.5) return FString::Printf(TEXT(" • H %s %.2f кг"),ToDeck?TEXT("сдать"):TEXT("собрать"),Raw.DustKg);
        return FString::Printf(TEXT(" • %s %.2f кг • %.1f м (X%+.1f Y%+.1f)"),Action,Raw.DustKg,D,Delta.X*.01,Delta.Y*.01);
    }
    if(!Cuts.IsValidIndex(CarriedIndex)) return {};
    if(BarOperations.Contains(CarriedIndex)) return FString::Printf(TEXT(" • слиток %.3f кг"),CargoKg());
    if(Partners.Contains(CarriedIndex)) return FString::Printf(TEXT(" • смесь %.3f кг"),CargoKg());
    return FString::Printf(TEXT(" • груз %s %.3f кг"),*Cuts[CarriedIndex].Material.ToString(),CargoKg());
}

FString FTerraSystemLinks::BrowseWarehouse(const AActor* OperatorActor)
{
    const FString Summary=StockText()+NearbyResource(OperatorActor);
    if(Workshop.HaulStage==4) return Summary+TEXT(" • H у верстака — сдать сырьё");
    if(CarriedIndex!=INDEX_NONE) return Summary+TEXT(" • H — сдать груз");
    if(!Regions.IsValidIndex(ActiveRegion)) return Summary;
    const auto Site=Regions[ActiveRegion].Coord;
    int32 First=INDEX_NONE,Next=INDEX_NONE,Count=0,Ordinal=1;
    for(int32 I=0;I<Workshop.Cursor && Cuts.IsValidIndex(I);++I)
    {
        const auto& C=Cuts[I];
        const auto* Where=WarehouseOf(C.Stock);
        if(!Where || *Where!=Site || !(C.DustKg>0.)) continue;
        if(Partner(I)!=INDEX_NONE && Partner(I)<I) continue;
        ++Count;
        if(First==INDEX_NONE) First=I;
        if(Next==INDEX_NONE && I>SelectedLot) { Next=I; Ordinal=Count; }
    }
    if(SelectedLot!=INDEX_NONE && Next==INDEX_NONE && !Workshop.Enabled && Workshop.HaulStage==0 &&
        Cuts.IsValidIndex(Workshop.Cursor) && Cuts[Workshop.Cursor].HasPickup && Cuts[Workshop.Cursor].DustKg>0.)
    {
        SelectedLot=INDEX_NONE;
        return Summary+CargoText();
    }
    SelectedLot=Next==INDEX_NONE?First:Next;
    if(SelectedLot==INDEX_NONE) return Summary;
    const auto& C=Cuts[SelectedLot];
    FString Row=FString::Printf(TEXT("\nПартия %d/%d • %s • %s %.3f кг"),Ordinal,Count,
        *C.Stock.ToString(),*C.Material.ToString(),C.DustKg);
    if(Partners.Contains(SelectedLot))
        Row=FString::Printf(TEXT("\nПартия %d/%d • "),Ordinal,Count)+BlendText(SelectedLot)+TEXT(" • / — разделить у верстака");
    else if(const auto* Op=BarOperations.Find(SelectedLot))
        Row+=FString::Printf(TEXT(" • слиток %.3f л • цикл ±%.2f кДж"),Blends[*Op].FillM3*1000.,Blends[*Op].CycleJ*.001);
    else if(C.DustSolidM3>0.) Row+=FString::Printf(TEXT(" • %.3f л твёрдого вещества"),1000.*C.DustSolidM3);
    if(Count>1)
    {
        Row+=TEXT(" • M — следующая");
        if(Workshop.CastIndex!=SelectedLot && !Partners.Contains(SelectedLot) && !BarOperations.Contains(SelectedLot))
            Row+=BlendInput==INDEX_NONE?TEXT(" • точка — выбрать для смеси"):
                BlendInput==SelectedLot?TEXT(" • точка — отменить"):TEXT(" • точка — смешать");
    }
    if(Workshop.CastIndex!=INDEX_NONE)
        Row+=FString::Printf(TEXT(" • форма %.1f/%.1f с • ] отменить"),Workshop.CastWorkedS,Workshop.CastDurationS);
    else if(!Partners.Contains(SelectedLot) && !BarOperations.Contains(SelectedLot))
        {
        double V=0.,Q=0.;
        if(MoldCycle(C,V,Q))
        {
            const FString Reason=PrepareCast(OperatorActor?OperatorActor->GetActorLocation():ViewerCm,OperatorActor,V,Q);
            if(Reason.IsEmpty())
                {
                const double Rate=WorkshopRate(Workshop.Enabled?nullptr:OperatorActor);
                Row+=FString::Printf(TEXT(" • ] литьё %.1f с работы • темп ×%.2f • %.2f л • %.1f кДж"),
                    MoldSeconds(V,Q),Rate,V*1000.,Q*.001);
            }
            else Row+=TEXT(" • ")+Reason;
        }
    }
    FVector StockCm;
    if(LocateDust(SelectedLot,nullptr,StockCm))
    {
        const FVector Delta=(StockCm-ViewerCm)*.01;
        Row+=FString::Printf(TEXT(" • склад %.1f м (X%+.1f Y%+.1f)"),Delta.Size(),Delta.X,Delta.Y);
    }
    return Summary+Row+(SelectedLot==Workshop.CastIndex?TEXT(" • металл в форме"):TEXT(" • H — забрать"));
}

FString FTerraSystemLinks::TransferLot(const FVector& PlayerCm)
{
    return TransferLotOnce(PlayerCm,LastCargoEvent==MAX_int64?0:LastCargoEvent+1);
}

// The player is the sole producer of manual transfer commands. A rejected
// transfer consumes neither the lot nor its sequence number.
FString FTerraSystemLinks::TransferLotOnce(const FVector& PlayerCm,int64 Event)
{
    if(LastCargoEvent==MAX_int64 || Event!=LastCargoEvent+1)
        return TEXT("Склад • повтор или нарушение порядка операции");
    const int32 Before=CarriedIndex;
    FString Reply=ApplyTransferLot(PlayerCm);
    if(CarriedIndex!=Before) LastCargoEvent=Event;
    return Reply;
}

FString FTerraSystemLinks::ApplyTransferLot(const FVector& PlayerCm)
{
    if(!Regions.IsValidIndex(ActiveRegion) || PlayerCm.ContainsNaN() || PlayerCm.GetAbsMax()>1.e10 ||
        !RegionWorld.IsValid() || RegionWorld->RegionAt(PlayerCm)!=Regions[ActiveRegion].Coord)
        return TEXT("Склад недоступен на границе участка");
    if(CarriedIndex==INDEX_NONE && SelectedLot!=INDEX_NONE && SelectedLot==Workshop.CastIndex)
        return TEXT("Металл в форме • ] отменить литьё");
    const int32 Preferred=SelectedLot;
    if(CarriedIndex==INDEX_NONE && Preferred==INDEX_NONE && !Workshop.Enabled &&
        Workshop.HaulStage==0 && Workshop.DeferredWorkS==0. && HasWorkshopSite() &&
        Cuts.IsValidIndex(Workshop.Cursor))
    {
        const auto& Raw=Cuts[Workshop.Cursor];
        if(Raw.HasPickup && Raw.DustKg>0. && FVector::DistSquared(PlayerCm,Raw.PickupCm)<=FMath::Square(250.))
        {
            Workshop.HaulStage=4;
            CarriedIndex=Workshop.Cursor;
            return FString(TEXT("Сырьё собрано"))+CargoText()+TEXT(" • H у верстака");
        }
    }
    const auto Site=Regions[ActiveRegion].Coord;
    if(CarriedIndex!=INDEX_NONE)
    {
        if(!Cuts.IsValidIndex(CarriedIndex)) return TEXT("Груз недоступен");
        if(Workshop.HaulStage==4)
        {
            if(CarriedIndex!=Workshop.Cursor || !HasDeckPosition ||
                FVector::DistSquared(PlayerCm,DeckPositionCm)>FMath::Square(250.))
                return TEXT("Донесите сырьё до верстака и нажмите H");
            Workshop.HaulStage=3;
            Workshop.WorkerCm=DeckPositionCm;
            CarriedIndex=INDEX_NONE;
            return TEXT("Сырьё доставлено • удерживайте запятую для обработки или включите рабочего K");
        }
        const double Kg=CargoKg();
        const FString Label=BarOperations.Contains(CarriedIndex)?FString(TEXT("слиток")):Partners.Contains(CarriedIndex)?FString(TEXT("смесь")):Cuts[CarriedIndex].Material.ToString();
        if(!MovePacked(CarriedIndex,Site,PlayerCm,false)) return TEXT("Невозможно сдать партию");
        CarriedIndex=INDEX_NONE;
        for(const auto& Depot:Depots)
            if(Depot.Coord==Site)
                return FString::Printf(TEXT("Склад • %s • принято %s %.3f кг"),*Depot.Name,*Label,Kg);
        return FString::Printf(TEXT("Склад %d,%d принял %s %.3f кг"),Site.X,Site.Y,*Label,Kg);
    }
    int32 Candidate=INDEX_NONE;
    double BestSq=MAX_dbl;
    for(int32 I=0;I<Workshop.Cursor && Cuts.IsValidIndex(I);++I)
    {
        const auto& C=Cuts[I];
        if(Preferred!=INDEX_NONE && Preferred!=I) continue;
        if(I==Workshop.CastIndex || (Partner(I)!=INDEX_NONE && Partner(I)<I)) continue;
        const auto* Where=WarehouseOf(C.Stock);
        if(!Where || *Where!=Site || !(C.DustKg>0.) || !FMath::IsFinite(C.DustKg)) continue;
        if(C.TimeS>TimeSeconds() || (PackedSeconds.IsValidIndex(I) && PackedSeconds[I]>TimeSeconds())) continue;
        const auto* At=WarehousePositions.Find(C.Stock);
        const double D2=At?FVector::DistSquared(*At,PlayerCm):MAX_dbl;
        if(Candidate==INDEX_NONE || D2<BestSq)
        {
            Candidate=I;
            BestSq=D2;
        }
    }
    if(Candidate!=INDEX_NONE && MovePacked(Candidate,Site,PlayerCm,true))
    {
        CarriedIndex=Candidate;
        SelectedLot=INDEX_NONE;
        return FString(TEXT("Партия получена"))+CargoText()+TEXT(" • H — сдать на текущем участке");
    }
    return TEXT("На этом участке нет готовых партий");
}

FString FTerraSystemLinks::StockText() const
{
    if(!Regions.IsValidIndex(ActiveRegion)) return RegionText();
    TMap<FName,double> ByMaterial;
    for(int32 I=0;I<Workshop.Cursor && Cuts.IsValidIndex(I);++I)
    {
        const auto& C=Cuts[I];
        const auto* Site=WarehouseOf(C.Stock);
        if(Site && *Site==Regions[ActiveRegion].Coord && C.DustKg>0.)
            {
            if(C.DustByMaterialKg.IsEmpty()) ByMaterial.FindOrAdd(C.Material)+=C.DustKg;
            else for(const auto& P:C.DustByMaterialKg) ByMaterial.FindOrAdd(P.Key)+=P.Value;
        }
    }
    FString Text=RegionText()+SurveyText+DepotText()+LabGuide()+SteamSurvey;
    if(ByMaterial.IsEmpty()) return Text+TEXT(" • готовых партий нет");
    for(const auto& P:ByMaterial)
        Text+=FString::Printf(TEXT(" • %s %.3f кг"),*P.Key.ToString(),P.Value);
    return Text;
}
