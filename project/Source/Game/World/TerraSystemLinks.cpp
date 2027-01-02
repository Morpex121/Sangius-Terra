#include "World/TerraSystemLinks.h"
#include "World/TerraSphObservation.h"
#include "AM/Convergence/SteamDrive.h"
#include "World/TerraSteam.h"
#include "Terrain/StTerrainForestSave.h"
#include "Playable/PlayableYardSave.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "World/TerraSystemsSave.h"
#include "World/ZoneStateSubsystem.h"
#include "World/SimLoadGovernor.h"
#include "WMS/WmsCopperRuntime.h"
#include "Data/MaterialVisualResolver.h"
#include "Materials/MaterialInterface.h"
#include "WMS/WmsDryPlan.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/ZoneBodyRestore.h"
#include "Runes/SliceRouter.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RuneWaterSplashPresenter.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Runes/WaterSphCore.h"
#include "Runes/RunePhysicsStepTime.h"
#include "R3Contracts/Remediation2Contracts.h"
#include "R3Contracts/CrossSystemClock.h"
#include "R3Contracts/CrossSystemLedger.h"
#include "R3Contracts/CrossSystemFields.h"
#include "AM/AMObserveAdapter.h"
#include "AM/AMNumericalCore.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/Matter/MatterActiveCoarseCore.h"
#include "Materials/MaterialContactReactions.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "DynamicRHI.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformMemory.h"

namespace TerraWorkshop
{
    bool Valid(const FTerraWorkshop& S,const TArray<FTerraCutReceipt>& Cuts);
}

namespace TerraLinks
{
    static bool Production(const UTerraSystemsSave& S,FString& Head)
    {
        using namespace WorldSimNative;
        const int32 Count=S.Workshop.Cursor;
        if(S.PackedAt.Num()!=Count || S.PackedSeconds.Num()!=Count || Count>S.Cuts.Num()) return false;
        FWsEventLog Journal;
        double Last=0.;
        for(int32 I=0;I<Count;++I)
        {
            const auto& C=S.Cuts[I];
            const auto* Cell=S.PackedAt.Find(C.Stock);
            const double Published=S.PackedSeconds[I];
            if(!Cell || !FMath::IsFinite(Published)) return false;
            const bool Legacy=Published==-1.;
            if(Legacy && Last>0.) return false;
            if(!Legacy && (Published<Last || Published<C.TimeS || Published>S.ClockSeconds+S.Remainder+1.e-6)) return false;
            Last=Legacy?0.:Published;
            const std::string Key=TCHAR_TO_UTF8(*C.Stock.ToString());
            auto P=FWsJson::MakeObject();
            P.Set("stock",FWsJson::MakeString(Key));
            P.Set("material",FWsJson::MakeString(TCHAR_TO_UTF8(*C.Material.ToString())));
            P.Set("kg",FWsJson::MakeDouble(C.DustKg));
            P.Set("cut_s",FWsJson::MakeDouble(C.TimeS));
            P.Set("seed",FWsJson::MakeInt(S.TerrainSeed));
            P.Set("cell_x",FWsJson::MakeInt(Cell->X));
            P.Set("cell_y",FWsJson::MakeInt(Cell->Y));
            FWsAppendResult Result;
            const auto Event=WsMakeEvent(Legacy?"workshop.import":"workshop.packed",P,Last,Key,"production");
            if(!Journal.Append(Event,Result) || Result.Status!="appended") return false;
        }
        if(Journal.Verify().Error!=EWsEventError::None) return false;
        Head=UTF8_TO_TCHAR(Journal.GetHeadHash().c_str());
        // Mixing can precede later packing. Replay the independent sequence
        // in its own chronological order, preserving pre-blend save hashes.
        if(!S.Blends.IsEmpty())
        {
            FWsEventLog Mixing;
            if(S.Blends.Num()>65536) return false;
            int32 Sequence=0;
            bool HasSorting=false;
            for(const auto& Mix:S.Blends)
            {
                if(Mix.First<0 || Mix.First>=Count ||
                    (Mix.CastBar ? (Mix.Second!=INDEX_NONE || Mix.Separated) : (Mix.Second<=Mix.First || Mix.Second>=Count)) ||
                    !(Mix.MixedS>=0. && Mix.MixedS<=S.ClockSeconds+S.Remainder+1.e-6)) return false;
                const auto& A=S.Cuts[Mix.First];
                const auto& B=Mix.CastBar?A:S.Cuts[Mix.Second];
                const std::string Key=TCHAR_TO_UTF8(*A.Stock.ToString());
                auto Payload=FWsJson::MakeObject();
                Payload.Set("first",FWsJson::MakeString(Key));
                if(Mix.CastBar)
                {
                    if(!(Mix.CycleJ>0. && Mix.FillM3>0. && Mix.FillM3<=.006) ||
                        !FMath::IsFinite(Mix.CycleJ)) return false;
                    Payload.Set("fill_m3",FWsJson::MakeDouble(Mix.FillM3));
                    Payload.Set("furnace_j",FWsJson::MakeDouble(Mix.CycleJ));
                    Payload.Set("cooler_j",FWsJson::MakeDouble(-Mix.CycleJ));
                }
                else Payload.Set("second",FWsJson::MakeString(TCHAR_TO_UTF8(*B.Stock.ToString())));
                Payload.Set("kg",FWsJson::MakeDouble(Mix.CastBar?A.DustKg:A.DustKg+B.DustKg));
                Payload.Set("enthalpy_j",FWsJson::MakeDouble(Mix.CastBar?A.DustJ:A.DustJ+B.DustJ));
                Payload.Set("cell_x",FWsJson::MakeInt(Mix.Site.X));
                Payload.Set("cell_y",FWsJson::MakeInt(Mix.Site.Y));
                FWsAppendResult Result;
                HasSorting|=Mix.Separated || Mix.CastBar;
                if(HasSorting) Payload.Set("sequence",FWsJson::MakeInt(Sequence));
                ++Sequence;
                const auto Event=WsMakeEvent(Mix.CastBar?"workshop.cast":Mix.Separated?"workshop.sort":"workshop.blend",Payload,Mix.MixedS,HasSorting?std::string{}:Key,"mixing");
                if(!Mixing.Append(Event,Result) || Result.Status!="appended") return false;
            }
            if(Mixing.Verify().Error!=EWsEventError::None) return false;
            Head+=TEXT(".");
            Head+=UTF8_TO_TCHAR(Mixing.GetHeadHash().c_str());
        }
        if(S.Workshop.CastIndex!=INDEX_NONE)
        {
            const int32 I=S.Workshop.CastIndex;
            if(I<0 || I>=Count || !S.Cuts.IsValidIndex(I)) return false;
            const auto& C=S.Cuts[I];
            const std::string Key=TCHAR_TO_UTF8(*C.Stock.ToString());
            auto Job=FWsJson::MakeObject();
            Job.Set("stock",FWsJson::MakeString(Key));
            Job.Set("worked_s",FWsJson::MakeDouble(S.Workshop.CastWorkedS));
            Job.Set("duration_s",FWsJson::MakeDouble(S.Workshop.CastDurationS));
            Job.Set("site_x",FWsJson::MakeInt(S.WorkshopCell.X));
            Job.Set("site_y",FWsJson::MakeInt(S.WorkshopCell.Y));
            FWsEventLog Pending;
            FWsAppendResult Result;
            const auto Reserved=WsMakeEvent("workshop.mold",Job,S.ClockSeconds+S.Remainder,Key,"pending");
            if(!Pending.Append(Reserved,Result) || Result.Status!="appended" ||
               Pending.Verify().Error!=EWsEventError::None) return false;
            Head+=TEXT(".pending.");
            Head+=UTF8_TO_TCHAR(Pending.GetHeadHash().c_str());
        }
        return true;
    }

    static bool CutMotion(const FTerraCutReceipt& C)
    {
        if(C.bImpact && (C.CutLimitJ!=0. || C.HasPickup || C.Chips!=0 ||
            C.ChipKg!=0. || C.DustKg!=0. || C.DustJ!=0.)) return false;
        if(C.CutLimitJ==-1.) return C.CutWorkJ==0. && C.UnresolvedMotionJ==0.;
        if(!(C.CutLimitJ>=0. && C.CutWorkJ>=0. && C.CutWorkJ<=C.CutLimitJ &&
             C.UnresolvedMotionJ>=0.) || !FMath::IsFinite(C.CutLimitJ) ||
             (C.CutWorkJ>0. && C.UnresolvedMotionJ>0.)) return false;
        CrossSystemCoupling::FLedgerOpening Opening;
        Opening.EnergyJ=C.KineticBeforeJ;
        CrossSystemCoupling::FEnergyLedger Motion(Opening);
        if(Motion.AddFlow(CrossSystemCoupling::EFlowKind::FieldWork,
            CrossSystemCoupling::EEnergyCategory::Mechanical,C.CutWorkJ,
            "rune.cut","fragments","cut.work")!=CrossSystemCoupling::EStatus::Ok) return false;
        // A reduction in resolved motion is not a measured heat input.
        if(Motion.AddUnresolvedEnergy(-C.UnresolvedMotionJ,"cut.unresolved")!=CrossSystemCoupling::EStatus::Ok) return false;
        return Motion.Closes(C.KineticAfterJ,1.e-9*FMath::Max(1.,C.KineticBeforeJ+C.CutLimitJ));
    }

    static bool CheckCuts(const TArray<FTerraCutReceipt>& Cuts,const TArray<FZoneBodyRecord>& Rows,FString& Head)
    {
        if(Cuts.Num()>Rows.Num()) return false;
        using namespace WorldSimNative;
        FWsEventLog Journal;
        double Last=0.;
        TMap<FName,FName> Removed;
        for(const auto& R:Rows)
            if(R.Role==EZoneBodyRole::Tombstone) Removed.Add(R.BodyId,R.MaterialId);
        for(const auto& C:Cuts)
        {
            FName Mat;
            const double Fractions[]={C.RetainedKg,C.ChipKg,C.DustKg};
            const double Accounted=AmNumerical::SumNeumaier(Fractions,3);
            if(!Removed.RemoveAndCopyValue(C.Stock,Mat) || Mat!=C.Material || C.Chips<0 ||
                !(C.KineticBeforeJ>=0. && C.KineticAfterJ>=0.) ||
                !FMath::IsFinite(C.KineticBeforeJ+C.KineticAfterJ) || !CutMotion(C) ||
                !(C.InputKg>0 && C.RetainedKg>0 && C.ChipKg>=0 && C.DustKg>=0) ||
                !FMath::IsFinite(C.InputKg+C.InputJ+C.OutputJ+C.DustJ+C.TemperatureK+C.RetainedKg+C.DustKg+C.ChipKg) ||
                FMath::Abs(C.InputKg-Accounted)>C.InputKg*1.01e-6 ||
                FMath::Abs(C.InputJ-C.OutputJ-C.DustJ)>FMath::Abs(C.InputJ)*1.01e-4) return false;
            if(!FMath::IsFinite(C.TimeS) || C.TimeS+1.e-9<Last || !FMath::IsFinite(C.SolidFraction) ||
                C.SolidFraction>1. || (C.SolidFraction<0 && C.SolidFraction!=-1)) return false;
            Last=C.TimeS;
            auto P=FWsJson::MakeObject();
            const std::string Key=TCHAR_TO_UTF8(*C.Stock.ToString());
            P.Set("stock",FWsJson::MakeString(Key));
            P.Set("material",FWsJson::MakeString(TCHAR_TO_UTF8(*C.Material.ToString())));
            P.Set("chips",FWsJson::MakeInt(C.Chips));
            P.Set("input_kg",FWsJson::MakeDouble(C.InputKg));
            P.Set("parts_kg",FWsJson::MakeDouble(C.RetainedKg));
            P.Set("dust_kg",FWsJson::MakeDouble(C.DustKg));
            if(!FMath::IsFinite(C.DustSolidM3) || C.DustSolidM3<0.) return false;
            if(C.DustSolidM3>0.)
            {
                if(C.DustByMaterialKg.IsEmpty() || !(C.DustKg>0.)) return false;
                P.Set("dust_solid_m3",FWsJson::MakeDouble(C.DustSolidM3));
            }
            if(!C.DustByMaterialKg.IsEmpty())
            {
                auto Materials=FWsJson::MakeObject();
                double TotalKg=0.;
                for(const auto& Part:C.DustByMaterialKg)
                {
                    if(Part.Key.IsNone() || !(Part.Value>0.) || !FMath::IsFinite(Part.Value)) return false;
                    TotalKg+=Part.Value;
                    Materials.Set(TCHAR_TO_UTF8(*Part.Key.ToString()),FWsJson::MakeDouble(Part.Value));
                }
                if(!FMath::IsFinite(TotalKg) || FMath::Abs(TotalKg-C.DustKg)>FMath::Max(1.e-12,C.DustKg*1.e-10))
                    return false;
                P.Set("dust_by_material_kg",Materials);
            }
            P.Set("chips_kg",FWsJson::MakeDouble(C.ChipKg));
            P.Set("K",FWsJson::MakeDouble(C.TemperatureK));
            P.Set("solid",FWsJson::MakeDouble(C.SolidFraction));
            P.Set("input_J",FWsJson::MakeDouble(C.InputJ));
            P.Set("output_J",FWsJson::MakeDouble(C.OutputJ));
            P.Set("dust_J",FWsJson::MakeDouble(C.DustJ));
            if(C.CutLimitJ>=0.)
            {
                P.Set("cut_limit_J",FWsJson::MakeDouble(C.CutLimitJ));
                P.Set("cut_work_J",FWsJson::MakeDouble(C.CutWorkJ));
                P.Set("unresolved_motion_J",FWsJson::MakeDouble(C.UnresolvedMotionJ));
            }
            if(C.KineticBeforeJ!=0. || C.KineticAfterJ!=0.)
            {
                P.Set("kinetic_before_J",FWsJson::MakeDouble(C.KineticBeforeJ));
                P.Set("kinetic_after_J",FWsJson::MakeDouble(C.KineticAfterJ));
            }
            if(C.HasPickup)
            {
                if(C.PickupCm.ContainsNaN() || C.PickupCm.GetAbsMax()>1.e10) return false;
                P.Set("pickup_x_cm",FWsJson::MakeDouble(C.PickupCm.X));
                P.Set("pickup_y_cm",FWsJson::MakeDouble(C.PickupCm.Y));
                P.Set("pickup_z_cm",FWsJson::MakeDouble(C.PickupCm.Z));
            }
            FWsAppendResult Result;
            if(!Journal.Append(WsMakeEvent(C.bImpact?"physics.fracture":"craft.cut",P,C.TimeS,Key),Result) || Result.Status!="appended") return false;
        }
        if(Journal.Verify().Error!=EWsEventError::None) return false;
        Head=UTF8_TO_TCHAR(Journal.GetHeadHash().c_str());
        return true;
    }

    static bool ResourceSet(const TArray<FZoneBodyRecord>& Rows,const TArray<WmsDry::FResource>& Resources,
        const UTerraSystemsSave& S,FString& Digest)
    {
        if(S.WgsResourceVersion==0)
            return S.WmsResourceDigest.IsEmpty() && !Rows.ContainsByPredicate([](const FZoneBodyRecord& R)
                {return R.BodyId.ToString().StartsWith(TEXT("WGS_"));});
        if(S.WgsResourceVersion!=1) return false;
        TMap<FName,FName> Expected;
        for(const auto& Resource:Resources) Expected.Add(FName(*Resource.Id),FName(*Resource.Material));
        FString Why;
        return Expected.Num()==Resources.Num() && UWmsCopperRuntimeSubsystem::ProjectCatalogFrame(
            Rows,Expected,S.Generation,S.Transaction,Digest,Why);
    }

    static bool Ledger(const FTerraWorldFrame& Frame,const TArray<FZoneBodyRecord>& Rows,const UTerraSystemsSave& S,
        FString& Out,TUniqueFunction<bool(FString&)>* Deferred=nullptr)
    {
        const int64 Generation=S.Generation;
        if(S.MaterialLedgerVersion<0 || S.MaterialLedgerVersion>3) return false;
        TMap<FName,FTerraCutReceipt> Lots;
        TMap<FName,double> CastVolumes;
        for(const auto& Op:S.Blends)
        {
            if(!Op.CastBar) continue;
            if(S.MaterialLedgerVersion<1 || !S.Cuts.IsValidIndex(Op.First) ||
                !(Op.FillM3>0. && Op.FillM3<=.006)) return false;
            const auto Id=S.Cuts[Op.First].Stock;
            if(CastVolumes.Contains(Id)) return false;
            CastVolumes.Add(Id,Op.FillM3);
        }
        if(S.MaterialLedgerVersion>=1)
            for(const auto& C:S.Cuts)
            {
                if(Lots.Contains(C.Stock)) return false;
                if(C.DustKg>0.) Lots.Add(C.Stock,C);
            }
        TArray<const FZoneBodyRecord*> Bodies;
        if(S.MaterialLedgerVersion<3 && !S.WoodFines.IsEmpty()) return false;
        Bodies.Reserve(Rows.Num()+S.Samples.Num()+S.LogPieces.Num()+S.WoodFines.Num()+2);
        for(const auto& R:Rows) Bodies.Add(&R);
        if(S.MaterialLedgerVersion>=2)
        {
            for(const auto& R:S.Samples) Bodies.Add(&R);
            for(const auto& R:S.LogPieces) Bodies.Add(&R);
            for(const auto& R:S.WoodFines)
            {
                if(R.Role!=EZoneBodyRole::Dust || (R.ParentId!=TEXT("Log") && R.ParentId!=TEXT("Forest")) ||
                   R.BodyId.ToString()!=R.ParentId.ToString()+TEXT(".fines.")+R.MaterialId.ToString() ||
                   !(R.MassKg>0. && R.HomogeneousVolumeM3>0.) || !ZoneBodyRestore::Validate(R) ||
                   !R.LinearVelocityCmS.IsZero() || !R.AngularMomentumKgM2S.IsZero()) return false;
                Bodies.Add(&R);
            }
            if(!S.GroundPlate.BodyId.IsNone()) Bodies.Add(&S.GroundPlate);
            if(!S.LabPool.BodyId.IsNone()) Bodies.Add(&S.LabPool);
        }
        if(S.MaterialLedgerVersion>=3)
        {
            // Derive the ledger from the exact serialized generation. Never mix live
            // actors or the previous save into a transaction in progress.
            const auto Section=[&Frame](FTerraWorldFrame::EPart Part)
            {
                return Frame.Writing()?Frame.ReadPending(Part):Frame.Read(Part);
            };
            const auto* Forest=Cast<UStTerrainForestSave>(Section(FTerraWorldFrame::Forest));
            const auto* Yard=Cast<UPlayableYardSave>(Section(FTerraWorldFrame::Yard));
            if(!Forest || Forest->Version!=1 || Forest->Bodies.Num()!=Forest->Origins.Num() ||
               !Yard || Yard->Version!=1 || Yard->Parts.Num()!=3) return false;
            for(const auto& Tree:Forest->Bodies)
            {
                if(!ZoneBodyRestore::ValidateForest(Tree)) return false;
                Bodies.Add(&Tree);
            }
            for(int32 I=0;I<Yard->Parts.Num();++I)
            {
                const auto& Timber=Yard->Parts[I];
                if(Timber.BodyId!=FName(*FString::Printf(TEXT("Timber%d"),I)) ||
                   Timber.Role!=EZoneBodyRole::Side || !ZoneBodyRestore::Validate(Timber)) return false;
                Bodies.Add(&Timber);
            }
        }
        // Detach every input after all catalog and UObject checks, including
        // forest and yard reconstructed from this exact pending generation.
        TArray<FZoneBodyRecord> Frozen;
        Frozen.Reserve(Bodies.Num());
        for(const auto* Record:Bodies) Frozen.Add(*Record);
        auto Build=[Frozen=MoveTemp(Frozen),Lots=MoveTemp(Lots),CastVolumes=MoveTemp(CastVolumes),
                    Version=S.MaterialLedgerVersion,Generation](FString& Result) mutable
        {
        CrossSystemRemediation2::FStateStore Store;
        Store.Epoch=Generation;
        for(const auto& R:Frozen)
        {
            if(R.Role==EZoneBodyRole::Tombstone || R.MassKg==0.) continue;
            CrossSystemRemediation2::FObject Item;
            Item.Id=TCHAR_TO_UTF8(*R.BodyId.ToString());
            Item.Owner="zone";
            Item.Version=Generation;
            Item.Mass=R.MassKg;
            Item.EnthalpyJ=R.InternalEnergyJ;
            const FVector P=R.LinearVelocityCmS*(R.MassKg*.01);
            Item.MomentumKgMps={P.X,P.Y,P.Z};
            if(Version>=2)
            {
                if(!FMath::IsFinite(R.State.JouleCarryJ)) return false;
                Item.EnthalpyJ+=R.State.JouleCarryJ;
                const auto& L=R.AngularMomentumKgM2S;
                if(L.ContainsNaN() || P.ContainsNaN() || !(R.HomogeneousVolumeM3>=0.) ||
                    !FMath::IsFinite(R.HomogeneousVolumeM3)) return false;
                Item.AngularMomentumKgM2ps={L.X,L.Y,L.Z};
                if(R.Fields.IsEmpty() && (R.Role!=EZoneBodyRole::Dust || R.ParentId==TEXT("Log") || R.ParentId==TEXT("Forest")))
                    Item.VolumeM3=R.HomogeneousVolumeM3;
            }
            if(Version>=1)
            {
                if(R.Role==EZoneBodyRole::Dust)
                {
                    FTerraCutReceipt Found;
                    if(Lots.RemoveAndCopyValue(R.ParentId,Found))
                    {
                        const auto* Lot=&Found;
                        if(Lot->DustKg!=R.MassKg || Lot->Material!=R.MaterialId ||
                            R.BodyId!=FName(*(R.ParentId.ToString()+TEXT(".c1.dust")))) return false;
                        const double* CastVolume=CastVolumes.Find(R.ParentId);
                        Item.VolumeM3=CastVolume?*CastVolume:Lot->DustSolidM3;
                    }
                }
                else if(!R.Fields.IsEmpty() && !ZoneBodyRestore::MaterialVolumeM3(R,Item.VolumeM3)) return false;
            }
            else if(!R.Fields.IsEmpty() && R.Fields[0].Entries.Num()==1 && R.Fields[0].Entries[0].Rho>0)
                Item.VolumeM3=R.MassKg/R.Fields[0].Entries[0].Rho;
            if(Store.Objects.count(Item.Id)) return false;
            if(!Store.TryAddObject(Item)) return false;
        }
        std::string Data;
        if(!Lots.IsEmpty() || !Store.Serialize(Data)) return false;
        Result=UTF8_TO_TCHAR(Data.c_str());
        return true;
        };
        if(!Deferred) return Build(Out);
        *Deferred=MoveTemp(Build);
        return true;
    }
}

bool FTerraSystemLinks::ValidateCutFamilies(const TArray<FZoneBodyRecord>& Rows,const TArray<FTerraCutReceipt>& Cuts)
{
    // One zone row per product, one event per retired body. The next cut's
    // input reconstructs a retired product's mass without adding it to stock.
    TMap<FName,int32> Events;
    for(int32 I=0;I<Cuts.Num();++I)
    {
        const auto& Cut=Cuts[I];
        if(Cut.Stock.IsNone() || Events.Contains(Cut.Stock) || Cut.Chips<0 || Cut.Chips>Rows.Num() ||
            !(Cut.InputKg>0.) || !FMath::IsFinite(Cut.InputKg)) return false;
        Events.Add(Cut.Stock,I);
    }
    struct FProducts
    {
        int32 Sides=0,Chips=0,Dust=0;
        double SideKg=0.,ChipKg=0.;
        bool Retired=false;
    };
    TArray<FProducts> Totals;
    Totals.SetNum(Cuts.Num());
    TSet<FName> Visited;
    for(const auto& Row:Rows)
    {
        if(Row.BodyId.IsNone() || Visited.Contains(Row.BodyId) ||
           !(Row.MassKg>=0.) || !FMath::IsFinite(Row.MassKg)) return false;
        Visited.Add(Row.BodyId);
        const auto* Next=Events.Find(Row.BodyId);
        const bool Removed=Row.Role==EZoneBodyRole::Tombstone;
        if(Removed!=(Next!=nullptr)) return false;
        if(Removed)
        {
            if(Row.MassKg!=0. || Row.MaterialId!=Cuts[*Next].Material) return false;
            Totals[*Next].Retired=true;
        }
        if(Row.ParentId.IsNone())
        {
            if(!Removed && Row.Role!=EZoneBodyRole::Source) return false;
            continue;
        }
        const auto* At=Events.Find(Row.ParentId);
        if(!At || (Next && *Next<=*At) || Row.CutOrdinal!=1) return false;
        const auto& Parent=Cuts[*At];
        if(Parent.Material!=Row.MaterialId) return false;
        auto& Sum=Totals[*At];
        FString Slot=Row.BodyId.ToString();
        if(!Slot.RemoveFromStart(Row.ParentId.ToString()+TEXT(".c1."))) return false;
        const double Kg=Removed?Cuts[*Next].InputKg:Row.MassKg;
        if(Slot==TEXT("dust"))
        {
            if(Row.Role!=EZoneBodyRole::Dust || Row.MassKg!=Parent.DustKg) return false;
            ++Sum.Dust;
        }
        else if(Slot==TEXT("s0") || Slot==TEXT("s1"))
        {
            if(!(Kg>0.) || (!Removed && Row.Role!=EZoneBodyRole::Side)) return false;
            ++Sum.Sides;
            Sum.SideKg+=Kg;
        }
        else
        {
            int32 Ordinal=0;
            if(!(Kg>0.) || (!Removed && Row.Role!=EZoneBodyRole::Chip) ||
               !Slot.RemoveFromStart(TEXT("k")) || !LexTryParseString(Ordinal,*Slot) ||
               Ordinal<0 || Ordinal>=Parent.Chips || Slot!=FString::FromInt(Ordinal)) return false;
            ++Sum.Chips;
            Sum.ChipKg+=Kg;
        }
    }
    for(int32 I=0;I<Cuts.Num();++I)
    {
        const auto& Cut=Cuts[I];
        const auto& Sum=Totals[I];
        const double Tolerance=Cut.InputKg*1.01e-6;
        if(!Sum.Retired || Sum.Sides!=2 || Sum.Dust!=1 || Sum.Chips!=Cut.Chips ||
           !(FMath::Abs(Sum.SideKg-Cut.RetainedKg)<=Tolerance) ||
           !(FMath::Abs(Sum.ChipKg-Cut.ChipKg)<=Tolerance) ||
           !(FMath::Abs(Sum.SideKg+Sum.ChipKg+Cut.DustKg-Cut.InputKg)<=Tolerance)) return false;
    }
    return true;
}

bool FTerraSystemLinks::Bind(UWorld* W)
{
    auto* Frame=FTerraWorldFrame::Get(W);
    if(!Frame || !Frame->Valid()) return false;
    if(Frame->Links) return true;
    const auto& Plan=WmsDry::PlayPlan();
    auto* Zones=W->GetSubsystem<UZoneStateSubsystem>();
    auto L=MakeShared<FTerraSystemLinks>();
    if(!Zones || !WmsDry::CheckInputs(Plan,&L->Resources,&L->LabRoute)) return false;
    L->Binding=UTF8_TO_TCHAR(WmsDry::Binding(Plan).c_str());
    FString Why;
    if(!L->Shadow.Initialize(ArsContracts::FSarCaps(),L->Binding,Why)) return false;
    Zones->PlannedMinerals.Reset();
    for(const auto& Resource:L->Resources)
        Zones->PlannedMinerals.Add(FName(*Resource.Id),FName(*Resource.Material));
    if(const auto* Grid=W->GetSubsystem<UEMNetworkSubsystem>())
        L->BackgroundHumidity=Grid->GetAmbientHumidity();
    Frame->Links=L;
    return true;
}

bool FTerraSystemLinks::Seal(UWorld* W,UTerraSystemsSave& Save,bool Queue)
{
    auto* F=FTerraWorldFrame::Get(W);
    if(!F || !F->Links || !F->Writing()) return false;
    auto* Z=W->GetSubsystem<UZoneStateSubsystem>();
    TArray<FZoneBodyRecord> Rows;
    if(!Z || !Z->TryGetBodyRecords(Z->ResolveZoneId(),Rows)) return false;
    const double StartSeal=FPlatformTime::Seconds();
    Save.WgsResourceVersion=1;
    if(!FMath::IsFinite(F->Links->LabHeatJ) || F->Links->LabHeatJ<0.) return false;
    if(!TerraDrive::Valid(F->Links->LabDrive)) return false;
    if(F->Links->bDriveFault && (!F->Links->LabDrive.Enabled || F->Links->bLabHeating)) return false;
    const float RH=F->Links->BackgroundHumidity;
    if(!(RH>=0.f && RH<=1.f)) return false;
    Save.BackgroundHumidity=RH;
    Save.LabDrive=F->Links->LabDrive;
    Save.bDriveFault=F->Links->bDriveFault;
    Save.bLabHeating=F->Links->bLabHeating;
    Save.LabHeatJ=F->Links->LabHeatJ;
    
    if(!ValidateCutFamilies(Rows,F->Links->Cuts)) return false;
    if(!TerraLinks::CheckCuts(F->Links->Cuts,Rows,Save.CraftHead) || !FMath::IsFinite(F->Links->GripWorkJ)) return false;
    if(!TerraWorkshop::Valid(F->Links->Workshop,F->Links->Cuts)) return false;
    if(F->Links->bVaporFault || !TerraSteam::Valid(F->Links->BasinVapor) ||
       !(F->Links->BasinElapsedS>=0. && F->Links->BasinElapsedS<=60.)) return false;
    Save.BasinVapor=F->Links->BasinVapor;
    if(!TerraSteam::ValidFields(F->Links->VaporFields)) return false;
    Save.WoodFines=F->Links->WoodFines;
    Save.VaporFields=F->Links->VaporFields;
    Save.BasinElapsedS=F->Links->BasinElapsedS;
    Save.Workshop=F->Links->Workshop;
    if(!FMath::IsFinite(F->Links->LaunchWorkJ) || F->Links->LaunchImpulseNs.ContainsNaN()) return false;
    Save.LaunchWorkJ=F->Links->LaunchWorkJ;
    Save.LaunchImpulseNs=F->Links->LaunchImpulseNs;
    if(!FMath::IsFinite(F->Links->GripCarrierWorkJ)) return false;
    Save.GripCarrierWorkJ=F->Links->GripCarrierWorkJ;
    Save.GripWorkJ=F->Links->GripWorkJ;
    Save.Cuts=F->Links->Cuts;
    Save.Binding=F->Links->Binding;
    Save.Generation=F->Revision()+1;
    Save.Transaction=TEXT("tx-")+FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
    if(!TerraLinks::ResourceSet(Rows,F->Links->Resources,Save,Save.WmsResourceDigest)) return false;
    Save.ClockSeconds=F->Links->Seconds;
    Save.Remainder=F->Links->Carry;
    Save.bWorkshopIncludesRemainder=!F->Links->bLegacyWorkshopCarry;
    Save.PackedSeconds=F->Links->PackedSeconds;
    if(!TerraLinks::Production(Save,Save.ProductionHead)) return false;
    FString Error;
    const double Projections=FPlatformTime::Seconds();
    if(!UWmsCopperRuntimeSubsystem::ProjectFrame(Rows,Save.Generation,Save.Transaction,Save.WmsCopper,Error))
    {
        UE_LOG(LogTemp,Warning,TEXT("WORLD_WMS projection rejected %s"),*Error);
        return false;
    }
    if(!UWmsCopperRuntimeSubsystem::ProjectStoneFrame(Rows,Save.Generation,Save.Transaction,Save.WmsStoneDigest,Error))
    {
        UE_LOG(LogTemp,Warning,TEXT("WORLD_WMS mineral projection rejected %s"),*Error);
        return false;
    }
    Save.WmsStoneVersion=1;
    Save.RunePassiveLoss=F->Links->RunePassiveLoss;
    Save.RuneContactLoss=F->Links->RuneContactLoss;
    Save.RuneSnapLoss=F->Links->RuneSnapLoss;
    if(!FMath::IsFinite(Save.RunePassiveLoss+Save.RuneContactLoss+Save.RuneSnapLoss)) return false;
    Save.PhysicsPhase=F->PhysicsPhase;
    Save.PhysicsRemainderS=F->PhysicsRemainderS;
    Save.ContactAgeS=F->ContactAgeS;
    Save.MaterialLedgerVersion=3;
    const double LedgerAt=FPlatformTime::Seconds();
    TUniqueFunction<bool(FString&)> BuildLedger;
    if(!TerraLinks::Ledger(*F,Rows,Save,Save.MaterialLedger,Queue?&BuildLedger:nullptr)) return false;
    const double SerializeAt=FPlatformTime::Seconds();
    const bool Complete=Queue ? F->QueueLedger(Save,MoveTemp(BuildLedger)) : F->Put(FTerraWorldFrame::Systems,&Save);
    UE_LOG(LogTemp,Display,TEXT("CE1_SEAL setup=%.3f WMS=%.3f ledger=%.3f serialize=%.3f"),
        (Projections-StartSeal)*1000.,(LedgerAt-Projections)*1000.,(SerializeAt-LedgerAt)*1000.,
        (FPlatformTime::Seconds()-SerializeAt)*1000.);
    return Complete;
}

bool FTerraSystemLinks::Validate(FTerraWorldFrame& Frame,const TArray<FZoneBodyRecord>& Rows)
{
    auto* S=Cast<UTerraSystemsSave>(Frame.Read(FTerraWorldFrame::Systems));
    if(!Frame.Links || !S || S->Binding!=Frame.Links->Binding || S->Generation!=Frame.Revision() ||
        !FMath::IsFinite(S->ClockSeconds) || S->ClockSeconds<0 || !FMath::IsFinite(S->Remainder) ||
        S->Remainder<0 || S->Remainder>=.5 || !TerraSteam::Valid(S->BasinVapor) || !TerraSteam::ValidFields(S->VaporFields) ||
        !(S->BasinElapsedS>=0. && S->BasinElapsedS<=60.)) return false;
    if(!FMath::IsFinite(S->RunePassiveLoss+S->RuneContactLoss+S->RuneSnapLoss)) return false;
    if(S->PhysicsPhase<0 || S->PhysicsPhase>=30 ||
       !(S->PhysicsRemainderS>=0.f && S->PhysicsRemainderS<=RunePhysicsTuning::MaxBacklogSeconds) ||
       !(S->ContactAgeS>=0.f && S->ContactAgeS<=RunePhysicsTuning::BroadphasePeriodSeconds)) return false;
    FString ResourceDigest;
    if(!TerraLinks::ResourceSet(Rows,Frame.Links->Resources,*S,ResourceDigest) ||
        ResourceDigest!=S->WmsResourceDigest) return false;
    FString Raw,Ledger,Why;
    if(S->WmsStoneVersion==1)
    {
        FString Digest;
        if(!UWmsCopperRuntimeSubsystem::ProjectStoneFrame(Rows,S->Generation,S->Transaction,Digest,Why) ||
            Digest!=S->WmsStoneDigest) return false;
    }
    else if(S->WmsStoneVersion!=0 || !S->WmsStoneDigest.IsEmpty()) return false;
    if(!UWmsCopperRuntimeSubsystem::ProjectFrame(Rows,S->Generation,S->Transaction,Raw,Why) ||
        Raw!=S->WmsCopper || !TerraLinks::Ledger(Frame,Rows,*S,Ledger) || Ledger!=S->MaterialLedger) return false;
    FString Head;
    if(S->MaterialLedgerVersion>=3 && !ValidateCutFamilies(Rows,S->Cuts)) return false;
    if(!TerraLinks::CheckCuts(S->Cuts,Rows,Head) || !FMath::IsFinite(S->GripWorkJ) ||
        ((!S->Cuts.IsEmpty() || !S->CraftHead.IsEmpty()) && Head!=S->CraftHead)) return false;
    if(!(S->BackgroundHumidity>=0.f && S->BackgroundHumidity<=1.f)) return false;
    if(!TerraDrive::Valid(S->LabDrive) ||
       (S->bDriveFault && (!S->LabDrive.Enabled || S->bLabHeating))) return false;
    if(!TerraWorkshop::Valid(S->Workshop,S->Cuts) || !FMath::IsFinite(S->LabHeatJ) || S->LabHeatJ<0.) return false;
    if(!FMath::IsFinite(S->GripCarrierWorkJ) || !FMath::IsFinite(S->LaunchWorkJ) || S->LaunchImpulseNs.ContainsNaN()) return false;
    if((!S->Blends.IsEmpty() || S->Workshop.CastIndex!=INDEX_NONE) && S->ProductionHead.IsEmpty()) return false;
    if(S->ProductionHead.IsEmpty())
    {
        if(!S->PackedSeconds.IsEmpty()) return false;
        Frame.Links->PackedSeconds.Init(-1.,S->Workshop.Cursor);
    }
    else
    {
        FString ProductionHead;
        if(!TerraLinks::Production(*S,ProductionHead) || ProductionHead!=S->ProductionHead) return false;
        Frame.Links->PackedSeconds=S->PackedSeconds;
    }
    Frame.Links->RunePassiveLoss=S->RunePassiveLoss;
    Frame.Links->RuneContactLoss=S->RuneContactLoss;
    Frame.Links->RuneSnapLoss=S->RuneSnapLoss;
    Frame.PhysicsPhase=S->PhysicsPhase;
    Frame.PhysicsRemainderS=S->PhysicsRemainderS;
    Frame.ContactAgeS=S->ContactAgeS;
    Frame.Links->BasinVapor=S->BasinVapor;
    Frame.Links->WoodFines=S->WoodFines;
    Frame.Links->VaporFields=S->VaporFields;
    Frame.Links->IndexVaporFields();
    Frame.Links->BasinElapsedS=S->BasinElapsedS;
    Frame.Links->Workshop=S->Workshop;
    Frame.Links->BackgroundHumidity=S->BackgroundHumidity;
    Frame.Links->LabDrive=S->LabDrive;
    Frame.Links->bDriveFault=S->bDriveFault;
    Frame.Links->bLabHeating=S->bLabHeating;
    Frame.Links->LabHeatJ=S->LabHeatJ;
    Frame.Links->LaunchWorkJ=S->LaunchWorkJ;
    Frame.Links->LaunchImpulseNs=S->LaunchImpulseNs;
    Frame.Links->GripWorkJ=S->GripWorkJ;
    Frame.Links->GripCarrierWorkJ=S->GripCarrierWorkJ;
    Frame.Links->Cuts=S->Cuts;
    Frame.Links->Seconds=S->ClockSeconds;
    Frame.Links->Carry=S->Remainder;
    Frame.Links->bLegacyWorkshopCarry=!S->bWorkshopIncludesRemainder && S->Remainder>0.;
    return true;
}

void FTerraSystemLinks::Release()
{
    SyncCarrier(nullptr);
    if(auto* Mark=LabMark.Get()) Mark->DestroyComponent();
    LabMark.Reset();
    RetireMeshes(true);
    Residency.Shutdown();
    VisualEpoch=0;
    VisualCells.Reset(16000.);
    VisualSlots.Reset();
    SpatialActors.Reset();
    ProjectionCandidates.Reset();
    ResidencyEvents.Reset();
    Wanted.Reset();
}

void FTerraSystemLinks::RetireMeshes(bool All,bool Cull)
{
    for(auto I=Meshes.CreateIterator();I;++I)
    {
        auto* Root=I.Key().Get();
        auto* Owner=Root?Root->GetOwner():nullptr;
        auto* Render=I.Value().Render.Get();
        if(!All && (!Cull || Wanted.Contains(I.Key())) && Render && IsValid(Owner) && !Owner->IsHidden() && Owner->GetRootComponent()==Root &&
            Render->GetAttachParent()==Root && !Root->IsVisible() &&
            SliceRouter::VisualRevision(Owner)==I.Value().SourceRevision)
        {
            auto* Original=Cast<UProceduralMeshComponent>(Root);
            if(!Original || Original->GetNumSections()==Render->GetNumSections()) continue;
        }
        if(Root) Root->SetVisibility(true,false);
        ProjectedBytes-=I.Value().PayloadBytes;
        I.Value().Backend->Shutdown();
        I.RemoveCurrent();
    }
}

void FTerraSystemLinks::Project(UWorld* W,double Elapsed)
{
    auto* Gov=W->GetSubsystem<USimLoadGovernorSubsystem>();
    const int32 Load=Gov?Gov->GetLevel():0;
    const double QueryStart=FPlatformTime::Seconds();
    const bool Filter=SelectVisuals(W,Elapsed,Load);
    ProfileSeconds+=FPlatformTime::Seconds()-QueryStart;
    ++ProfileQueries;
    if(Filter) RetireMeshes(false,true);
    int32 Budget=Load==0 && VisualPressure==0?4:1;
    for(auto& Pair:Meshes)
    {
        auto* Source=Cast<UProceduralMeshComponent>(Pair.Key.Get());
        auto* Render=Pair.Value.Render.Get();
        if(!Source || !Render) continue;
        for(int32 Slot=0;Slot<Render->GetNumSections();++Slot)
        {
            auto* Material=Source->GetMaterial(Slot);
            if(Material!=Render->GetMaterial(Slot)) Render->SetMaterial(Slot,Material);
            const auto* Original=Source->GetProcMeshSection(Slot);
            const bool Visible=Original && Original->bSectionVisible;
            if(Render->IsMeshSectionVisible(Slot)!=Visible) Render->SetMeshSectionVisible(Slot,Visible);
        }
    }
    if(Load>=2 || Meshes.Num()>=64) return;
    if(!Filter) SliceRouter::CollectVisualBodies(W,ProjectionCandidates);
    const auto* VisualZones=W->GetSubsystem<UZoneStateSubsystem>();
    const FName VisualZone=VisualZones?VisualZones->ResolveZoneId():NAME_None;
    const int32 Count=ProjectionCandidates.Num();
    for(int32 VisitedCount=0;VisitedCount<Count && Budget>0 && Meshes.Num()<64;++VisitedCount)
    {
        if(ProjectionCursor>=Count) ProjectionCursor=0;
        auto* Actor=ProjectionCandidates[ProjectionCursor++].Get();
        if(!Actor || Actor->IsHidden()) continue;
        const FString Id=ProjectionIdentity(Actor,VisualZones,VisualZone);
        if(Id.IsEmpty()) continue;
        auto* Root=Cast<UPrimitiveComponent>(Actor->GetRootComponent());
        if(!Root || !Root->IsVisible() || Meshes.Contains(TWeakObjectPtr<UPrimitiveComponent>(Root))) continue;
        --Budget;
        ArsMutable::FGeometryData Data;
        const ArsMutable::FCaps Limits;
        auto* Source=Cast<UProceduralMeshComponent>(Root);
        if(Source)
        {
            if(!Data.CaptureSections(*Source,Limits)) continue;
        }
        else
        {
            CompoundGeometry::FCompound Shape;
            if(Root->GetNumMaterials()>1 || !SliceRouter::GetRegisteredCompound(Actor,Shape) ||
                Shape.Parts.Num()!=1) continue;
            const auto& Poly=Shape.Parts[0].Poly;
            Data.Vertices=Poly.V;
            Data.Triangles=Poly.I;
            for(const auto& V:Poly.V) Data.LocalBounds+=V;
            for(const auto& V:Poly.V) Data.Normals.Add((V-Data.LocalBounds.GetCenter()).GetSafeNormal());
            Data.NumBytes=24*Data.Vertices.Num()+4*Data.Triangles.Num();
        }
        if(ProjectedBytes+Data.NumBytes>Limits.MaxInFlightBytes) continue;
        const FBox& Local=Data.LocalBounds;
        FString Why;
        auto Visual=MakeShared<ArsMutable::FArsMutableVisualBackend>();
        if(!Visual->Initialize(W,ArsMutable::FCaps(),Why)){ Visual->Shutdown(); continue; }
        ArsMutable::FSnapshot Snap;
        Snap.WorldId=FString::Printf(TEXT("world:%s"),*W->GetName());
        Snap.Sequence=Sequence;
        auto& E=Snap.Entities.AddDefaulted_GetRef();
        E.EntityId=Id;
        E.GeometryKey=Binding+TEXT("/")+Id; E.Transform=Actor->GetActorTransform();
        E.SizeCm=Local.GetSize(); E.BoundsExtentCm=Local.GetExtent();
        if(const auto* State=Actor->FindComponentByClass<UMaterialStateComponent>())
            if(auto* Surface=UMaterialVisualResolver::Get().GetVisualMaterial(State->Profile.MaterialName))
                E.MaterialPath=Surface->GetPathName();
        if(!Visual->ApplySnapshot(Snap,Why)){ Visual->Shutdown(); continue; }
        const auto* Entry=Visual->FindEntry(E.EntityId);
        Data.GeometryKey=E.GeometryKey; Data.GeometrySeed=E.GeometrySeed;
        Data.Generation=E.Generation; Data.Revision=E.Revision;
        if(!Entry || !Visual->CompleteBuild(Entry->PendingToken,Data,Why) ||
            !Entry->Component.IsValid() || Entry->Component->GetCollisionEnabled()!=ECollisionEnabled::NoCollision ||
            !Entry->Actor.IsValid() || !Entry->Actor->AttachToComponent(Root,FAttachmentTransformRules::KeepWorldTransform))
        { Visual->Shutdown(); continue; }
        for(int32 Slot=0;Slot<Entry->Component->GetNumSections();++Slot)
            if(auto* Material=Root->GetMaterial(Slot)) Entry->Component->SetMaterial(Slot,Material);
        Entry->Component->SetRenderCustomDepth(Root->bRenderCustomDepth);
        Entry->Component->SetCustomDepthStencilValue(Root->CustomDepthStencilValue);
        Meshes.Add(TWeakObjectPtr<UPrimitiveComponent>(Root),FProjection{Visual,Entry->Component,Data.NumBytes,SliceRouter::VisualRevision(Actor)});
        ProjectedBytes+=Data.NumBytes;
        Root->SetVisibility(false,false);
    }
}

void FTerraSystemLinks::BindBasin(AActor* Owner)
{
    BasinOwner=Owner;
}

float FTerraSystemLinks::LocalAirFraction(const FVector& AtCm) const
{
    // Open atmosphere. Steam displaces ambient air at constant total
    // pressure. This scales oxygen availability, not the humidity ratio.
    if(bVaporFault || AtCm.ContainsNaN()) return 0.f;
    if(VaporIndex.IsEmpty() && BasinVapor.Moles.IsEmpty()) return 1.f;
    const double Pa=VaporPressurePa(AtCm);
    return FMath::IsFinite(Pa) ? float(FMath::Clamp(1.-Pa/101325.,0.,1.)) : 0.f;
}

float FTerraSystemLinks::LocalHumidity(const FVector& AtCm,float AmbientK,float Background) const
{
    if(bVaporFault) return Background;
    const double Pa=VaporPressurePa(AtCm);
    // Constant-latent-heat Clausius-Clapeyron estimate in liquid-water range.
    static const FMaterialProfile Water=MakeWaterProfile();
    if(!(Pa>0. && AmbientK>=Water.MeltingPoint_K && AmbientK<=Water.BoilingPoint_K)) return Background;
    const double L=Water.LatentHeatVaporization_JPerKg*.01801528;
    const double Sat=101325.*FMath::Exp(L/MatterNative::MatterNativeGasConstant*
        (1./Water.BoilingPoint_K-1./AmbientK));
    return Sat>0. ? static_cast<float>(FMath::Clamp(double(Background)+Pa/Sat,0.,1.)) : Background;
}

namespace TerraSteam
{
    static FIntVector Bucket(const FVector& Point)
    {
        return FIntVector(FMath::FloorToInt(Point.X*.001),FMath::FloorToInt(Point.Y*.001),
            FMath::FloorToInt(Point.Z*.001));
    }
}

void FTerraSystemLinks::IndexVaporFields()
{
    VaporIndex.Reset();
    if(VaporFields.IsEmpty()) return;
    // Each 10 m control volume covers at most eight 10 m buckets.
    // Register by stable identity so a reload preserves summation order.
    VaporFields.KeySort([](FName A,FName B){return A.LexicalLess(B);});
    for(const auto& Field:VaporFields)
    {
        const auto Register=[&](const FVector& Center)
        {
            const auto Low=TerraSteam::Bucket(Center-FVector(500.));
            const auto High=TerraSteam::Bucket(Center+FVector(500.));
            for(int32 X=Low.X;X<=High.X;++X)
                for(int32 Y=Low.Y;Y<=High.Y;++Y)
                    for(int32 Z=Low.Z;Z<=High.Z;++Z)
                    {
                        auto& Sources=VaporIndex.FindOrAdd(FIntVector(X,Y,Z));
                        // Adjacent tiles share buckets. PressurePa already selects one cell.
                        if(Sources.IsEmpty() || Sources.Last()!=Field.Key) Sources.Add(Field.Key);
                    }
        };
        Register(Field.Value.CenterCm);
        for(const auto& Tile:Field.Value.VaporTiles)
            Register(Field.Value.CenterCm+FVector(Tile)*1000.);
    }
}

double FTerraSystemLinks::VaporPressurePa(const FVector& Point) const
{
    double Pressure=BasinOwner.IsValid()?TerraSteam::PressurePa(BasinVapor,Point):0.;
    if(VaporIndex.IsEmpty() || Point.ContainsNaN() || Point.GetAbsMax()>1.e10+1000.) return Pressure;
    if(const auto* Nearby=VaporIndex.Find(TerraSteam::Bucket(Point)))
        for(const auto Id:*Nearby) Pressure+=TerraSteam::PressurePa(VaporFields.FindChecked(Id),Point);
    return Pressure;
}

void FTerraSystemLinks::AccumulateVaporTime(UWorld* W,double Dt)
{
    if(VaporFields.IsEmpty()) return;
    if(VaporOwners.IsEmpty())
    {
        // Rebind after restoring the common frame. No actor pointer is serialized.
        if(const auto* Registry=W->GetSubsystem<UMaterialContactReactions>())
            for(const auto& Weak:Registry->Materials())
            {
                const auto* State=Weak.Get();
                if(!State || State->Profile.MaterialName!=TEXT("Water")) continue;
                auto* Owner=State->GetOwner();
                if(!IsValid(Owner) || Owner==BasinOwner.Get()) continue;
                const FName Id=ZoneBodyPersistence::ExchangeId(Owner);
                if(VaporFields.Contains(Id)) VaporOwners.Add(Id,Owner);
            }
    }
    for(auto& Pair:VaporFields)
    {
        auto* Owner=VaporOwners.FindRef(Pair.Key).Get();
        if(!Owner || Owner->IsHidden()) continue;
        const auto* Clock=Owner->FindComponentByClass<URunePhysicsComponent>();
        Pair.Value.PendingLocalS+=Dt*(Clock?RunePhysicsTuning::TimeRateClamp(Clock->GetStellarField().TimeRate):1.);
    }
}

bool FTerraSystemLinks::AdvanceVaporFields(UWorld* W,double WorldDt)
{
    const auto* Registry=W->GetSubsystem<UMaterialContactReactions>();
    if(!Registry) return false;
    auto Advance=[](FTerraBasinVapor& Field,const UMaterialStateComponent* State,double Dt)
    {
        if(!State || !IsValid(State->GetOwner()) || State->Profile.MaterialName!=TEXT("Water")) return false;
        const double Mass=State->GetMassKg();
        if(!(Mass>0.)) return false;
        const double Fraction=State->Profile.VaporMassFraction(State->Profile.InternalEnergy_J/Mass);
        if(!(Fraction>=0. && Fraction<=1.)) return false;
        return TerraSteam::Advance(Field,State->GetOwner()->GetActorLocation(),
            Mass*Fraction,State->Profile.Temperature_K,Dt);
    };
    // Only publish complete updates. The previous distribution supplies the
    // retained fraction, never an additional source of water or energy.
    auto* Basin=BasinOwner.Get();
    FTerraBasinVapor Primary;
    if(Basin && !Basin->IsHidden())
    {
        Primary=BasinVapor;
        if(!Advance(Primary,Basin->FindComponentByClass<UMaterialStateComponent>(),BasinElapsedS)) return false;
    }
    TMap<FName,FTerraBasinVapor> Next;
    TMap<FName,TWeakObjectPtr<AActor>> Owners;
    for(const auto& Weak:Registry->Materials())
    {
        const auto* State=Weak.Get();
        if(!State || State->Profile.MaterialName!=TEXT("Water") || !State->IsRegistered()) continue;
        auto* Owner=State->GetOwner();
        if(!IsValid(Owner) || Owner==Basin || Owner->IsHidden() || !Owner->ActorHasTag(TEXT("RuneCatalogBody")) ||
            Owner->FindComponentByClass<UMaterialStateComponent>()!=State) continue;
        const FName Id=ZoneBodyPersistence::ExchangeId(Owner);
        if(Id.IsNone()) continue;
        if(Next.Contains(Id)) return false;
        const auto* Clock=Owner->FindComponentByClass<URunePhysicsComponent>();
        const double Rate=Clock?RunePhysicsTuning::TimeRateClamp(Clock->GetStellarField().TimeRate):1.;
        FTerraBasinVapor Field;
        double Elapsed=WorldDt*Rate;
        if(const auto* Previous=VaporFields.Find(Id))
        {
            Field=*Previous;
            Elapsed=Field.PendingLocalS;
        }
        if(!Advance(Field,State,Elapsed)) return false;
        if(Field.Moles.IsEmpty()) continue;
        if(Next.Num()>=2048) return false;
        Owners.Add(Id,Owner);
        Next.Add(Id,MoveTemp(Field));
    }
    VaporOwners=MoveTemp(Owners);
    VaporFields=MoveTemp(Next);
    IndexVaporFields();
    BasinVapor=MoveTemp(Primary);
    return true;
}

void FTerraSystemLinks::StepMaterialFields(UWorld* W,double Dt,bool Publish)
{
    if(!W || !(Dt>0.) || !FMath::IsFinite(Dt)) return;
    const auto* Basin=BasinOwner.Get();
    const auto* ClockOwner=Basin?Basin->FindComponentByClass<URunePhysicsComponent>():nullptr;
    const double Rate=ClockOwner?RunePhysicsTuning::TimeRateClamp(ClockOwner->GetStellarField().TimeRate):1.;
    BasinElapsedS+=Dt*Rate;
    AccumulateVaporTime(W,Dt);
    if(!Publish) return;
    bVaporFault=!AdvanceVaporFields(W,.5);
    if(!bVaporFault) BasinElapsedS=0.;
}

void FTerraSystemLinks::Tick(UWorld* W,double Dt,bool Assembled,bool Remote)
{
    if(!W || Dt<=0 || !FMath::IsFinite(Dt)) return;
    RetireMeshes(false);
    if(W->GetNetMode()!=NM_Client && (LabDrive.Enabled || bLabHeating)) AdvanceLabHeat(W,Dt);
    const double Total=Carry+Dt;
    // Material clocks are accumulated by the world physics step.
    // A field or worker may change between observer samples. Credit only
    // this frame, plus any unprocessed tail from an older save, once.
    const double WorkDt=bLegacyWorkshopCarry ? Total : Dt;
    auto AdvanceLabor=[&]()
    {
        bWorkshopFault=!AdvanceWorkshop(WorkDt,Assembled,Remote,Total<.5);
        // A rejected workshop operation must not stall the world's other clocks.
        bLegacyWorkshopCarry=false;
    };
    if(Total<.5)
    {
        Carry=Total;
        AdvanceLabor();
        return;
    }
    // Only the observer coalesces ticks. The physical clock is never retimed.
    const double Due=FMath::FloorToDouble(Total*2.)*.5;
    RunePhysicsStepTime::FLedger Split;
    RunePhysicsStepTime::EFailure Why;
    RunePhysicsStepTime::FDuration Segment,Tail;
    const double Whole=FMath::Max(0.,Due-.5);
    if(!Split.Begin(Total-Whole,Why) || !Split.StageBoundary(.5,Segment,Why) || !Split.Remaining(Tail,Why)) return;
    CrossSystemCoupling::FClockScheduler Clock;
    CrossSystemCoupling::FEnergyLedger Accounts;
    Clock.AddDomain("world",1.);
    Clock.LocalTimeS["world"]=Seconds;
    if(Clock.Step(Whole+Segment.RoundedSeconds+Segment.ResidualSeconds,Accounts)!=CrossSystemCoupling::EStatus::Ok) return;
    const double NewTime=Clock.LocalTimeS.at("world");
    const double PreviousSeconds=Seconds;
    Seconds=NewTime;
    Carry=Tail.RoundedSeconds+Tail.ResidualSeconds;
    AdvanceLabor();
    ++Sequence;
    SyncLabGuide();
    Project(W,NewTime-PreviousSeconds);
    Sample(W);
}

// Inspect only on demand. A planned location alone does not establish that
// a deposit still exists after a cut, movement or world restoration.
FString FTerraSystemLinks::NearbyResource(const AActor* Viewer) const
{
    if(!IsValid(Viewer)) return {};
    UWorld* W=Viewer->GetWorld();
    const auto* Registry=W?W->GetSubsystem<UMaterialContactReactions>():nullptr;
    const auto* Zones=W?W->GetSubsystem<UZoneStateSubsystem>():nullptr;
    if(!Registry || !Zones) return {};
    const FName SurveyZone=Zones->ResolveZoneId();
    const FVector Origin=Viewer->GetActorLocation();
    const UMaterialStateComponent* Closest=nullptr;
    FVector Delta=FVector::ZeroVector;
    FName Key;
    double Best=FMath::Square(3200.);
    for(const auto& Weak:Registry->Materials())
    {
        const auto* State=Weak.Get();
        const auto* Body=State?State->GetOwner():nullptr;
        if(!IsValid(Body) || Body->IsHidden() || !Body->ActorHasTag(TEXT("RuneCatalogBody")) ||
            !(State->GetMassKg()>0.) || !Body->GetActorEnableCollision()) continue;
        const FVector Offset=Body->GetActorLocation()-Origin;
        const double D2=Offset.SizeSquared();
        if(!(D2<=Best)) continue;
        const FName Id=ZoneBodyPersistence::FindBodyId(Body);
        if(Body->ActorHasTag(TEXT("SliceKerfChip")) || !ZoneBodyPersistence::ZoneMineralId(Id,Zones,SurveyZone)) continue;
        if(D2==Best && Closest && !Id.LexicalLess(Key)) continue;
        Closest=State;
        Key=Id;
        Best=D2;
        Delta=Offset*.01;
    }
    if(!Closest) return {};
    return FString::Printf(TEXT("\nРесурс • %s %.2f кг • %.0f K • %.1f м (X%+.1f Y%+.1f)"),
        *Closest->Profile.MaterialName.ToString(),Closest->GetMassKg(),Closest->Profile.Temperature_K,
        Delta.Size(),Delta.X,Delta.Y);
}

void FTerraSystemLinks::Sample(UWorld* W)
{
    const double Start=FPlatformTime::Seconds();
    auto* Gov=W->GetSubsystem<USimLoadGovernorSubsystem>();
    const int32 Load=Gov?Gov->GetLevel():0;
    auto* Water=URuneShallowWaterSubsystem::Get(W);
    const int32 N=Water?Water->SphCore().ParticleCount():0;
    const auto Work=AmObserve::EstimateWork(N,0,0.);
    const auto Mem=AmObserve::EstimateMemory(N,Work.PotentialPairs,sizeof(WaterSph::FParticle),sizeof(int32)*2,0);
    // Sparse 3D census, one owner per cell. Do not feed these averages to a solver.
    struct FCell
    {
        MatterNative::FMatterFineVolume Matter;
        AmNumerical::FAdaptiveScalar Charge;
    };
    // Only the sampled field has a rounding budget. Save records and the EM
    // network always retain their own values. Each tile lives one sample.
    AmNumerical::FAdaptivePolicy ChargePolicy;
    ChargePolicy.Budget=1.e-9; // Coulombs per tile
    uint64 NextTile=0;
    auto AddCharge=[&](FCell& Cell,double Coulombs)
    {
        using namespace AmNumerical;
        auto& Value=Cell.Charge;
        if(!Value.Owner && AdaptiveScalarInit(Value,0.,++NextTile,Sequence)!=EStatus::Ok) return false;
        return AdaptiveScalarAdd(Value,Coulombs,ChargePolicy,Value.Owner,Sequence)==EStatus::Ok &&
            Value.ErrBound<=ChargePolicy.Budget;
    };
    const double Width=Load>=3?8.:Load>=2?4.:2.;
    TMap<FIntVector,FCell> Tiles;
    const auto* Network=W->GetSubsystem<UEMNetworkSubsystem>();
    double Mass=0.,Energy=0.;
    double SteamKg=0.,SteamM3=0.;
    double RuneNet=0.,RuneAbs=0.;
    auto ObserveRune=[&](float Value)
    {
        if(!FMath::IsFinite(Value)) return false;
        RuneNet+=Value;
        RuneAbs+=FMath::Abs(Value);
        return true;
    };
    TerraSteam::FLocalCloud Cloud;
    static const FName WaterName(TEXT("Water"));
    int32 Seen=0;
    bool Complete=true;
    const auto* Registry=W->GetSubsystem<UMaterialContactReactions>();
    if(!Registry) Complete=false;
    else for(const auto& Weak:Registry->Materials())
    {
        auto* State=Weak.Get();
        auto* It=State ? State->GetOwner() : nullptr;
        if(!IsValid(It) || It->IsHidden() || !It->ActorHasTag(TEXT("RuneCatalogBody")) ||
            It->FindComponentByClass<UMaterialStateComponent>()!=State) continue;
        const FVector X=It->GetActorLocation()/(Width*100.);
        if(X.ContainsNaN() || X.GetAbsMax()>1.e8 || ++Seen>2048){Complete=false;break;}
        const FIntVector Key(FMath::FloorToInt(X.X),FMath::FloorToInt(X.Y),FMath::FloorToInt(X.Z));
        auto& Tile=Tiles.FindOrAdd(Key);
        MatterNative::FMatterFineVolume Body;
        Body.MassKg=State->GetMassKg();
        Body.H_J=double(State->Profile.InternalEnergy_J)+State->JouleCarryJ;
        const double Rho=State->Profile.Density_kgm3;
        const double Cp=State->Profile.GetSpecificHeatForPhase(State->GetPhase());
        if(!(Body.MassKg>=0. && Rho>0. && Cp>0.) || !FMath::IsFinite(Body.MassKg+Body.H_J+Rho+Cp))
        {
            Complete=false;
            continue;
        }
        Body.VolumeM3=Body.MassKg/Rho;
        if(Body.MassKg>0. && State->Profile.MaterialName==WaterName)
        {
            // Phase subset of this same body. Do not book the mass a second time.
            const double Kg=Body.MassKg*State->Profile.VaporMassFraction(Body.H_J/Body.MassKg);
            SteamKg+=Kg;
            if(It!=BasinOwner.Get() && ZoneBodyPersistence::ExchangeId(It).IsNone()) Cloud.Add(It->GetActorLocation()-ViewerCm,Kg,State->Profile.Temperature_K);
            SteamM3+=MatterNative::GasVolumeM3(Kg/.01801528,State->Profile.Temperature_K,101325.);
        }
        Body.HeatCapacityJK=Body.MassKg*Cp;
        MatterNative::MatterNativeAccumulateVolume(Tile.Matter,Body);
        if(Network && !AddCharge(Tile,Network->GetNodeCharge(It))) Complete=false;
        if(const auto* Rune=It->FindComponentByClass<URunePhysicsComponent>())
            if(!ObserveRune(Rune->GetStoredCharge())) Complete=false;
    }
    // Dust has no independent actor. Query the authoritative record by id and
    // project exactly once, independent of how much has been screened or packed.
    auto* Zones=W->GetSubsystem<UZoneStateSubsystem>();
    const FName ZoneId=Zones?Zones->ResolveZoneId():NAME_None;
    const auto* Controller=W->GetFirstPlayerController();
    const APawn* Viewer=Controller?Controller->GetPawn():nullptr;
    for(int32 I=0;I<Cuts.Num();++I)
    {
        const auto& C=Cuts[I];
        if(!(C.DustKg>0.)) continue;
        if(!Zones || ++Seen>2048) { Complete=false; break; }
        FVector Pos;
        if(!LocateDust(I,Viewer,Pos) || Pos.ContainsNaN() || Pos.GetAbsMax()>1.e10)
        {
            Complete=false;
            continue;
        }
        auto& DustId=DustIds.FindOrAdd(C.Stock);
        if(DustId.IsNone()) DustId=FName(*(C.Stock.ToString()+TEXT(".c1.dust")));
        const auto* R=Zones->FindBodyRecord(ZoneId,DustId);
        if(!R || R->Role!=EZoneBodyRole::Dust || R->ParentId!=C.Stock ||
            R->MassKg!=C.DustKg || !FMath::IsFinite(R->InternalEnergyJ) ||
            !FMath::IsFinite(R->State.NetworkChargeC))
        {
            Complete=false;
            continue;
        }
        const FVector X=Pos/(Width*100.);
        auto& Tile=Tiles.FindOrAdd(FIntVector(FMath::FloorToInt(X.X),
            FMath::FloorToInt(X.Y),FMath::FloorToInt(X.Z)));
        Tile.Matter.MassKg+=R->MassKg;
        const auto* Bar=BarOperations.Find(I);
        Tile.Matter.VolumeM3+=Bar?Blends[*Bar].FillM3:C.DustSolidM3;
        Tile.Matter.H_J+=R->InternalEnergyJ+R->State.JouleCarryJ;
        if(I==Workshop.CastIndex)
        {
            double Heat=0.;
            float K=0.f;
            const TCHAR* Stage=nullptr;
            if(MoldState(Heat,K,Stage)) Tile.Matter.H_J+=Heat;
            else Complete=false;
        }
        if(!AddCharge(Tile,R->State.NetworkChargeC)) Complete=false;
        if(!ObserveRune(R->State.StoredCharge)) Complete=false;
    }
    if(!Cloud.Forecast(SteamSurvey)) Complete=false;
    if(bVaporFault) { Complete=false; SteamSurvey+=TEXT(" • ошибка обмена паром"); }
    else if(!BasinVapor.Moles.IsEmpty() || !VaporFields.IsEmpty())
        SteamSurvey+=FString::Printf(TEXT(" • источников пара %d • здесь %.4g Па • воздух %.1f%%"),
            VaporFields.Num()+int32(!BasinVapor.Moles.IsEmpty()),VaporPressurePa(ViewerCm),100.*LocalAirFraction(ViewerCm));
    CrossSystemCoupling::FFieldRegistry Fields(Sequence);
    double Charge=0.;
    for(const auto& P:Tiles)
    {
        Mass+=P.Value.Matter.MassKg;
        const auto& K=P.Key;
        const std::string Id=std::to_string(K.X)+"_"+std::to_string(K.Y)+"_"+std::to_string(K.Z);
        CrossSystemCoupling::FFieldSampleDesc D;
        D.ValidMin={Width*K.X,Width*K.Y,Width*K.Z};
        D.ValidMax={Width*(K.X+1.),Width*(K.Y+1.),Width*(K.Z+1.)};
        D.Generation=Sequence; D.TStartS=D.TEndS=Seconds;
        D.bLinearSuperpositionAllowed=false;
        for(int32 Kind=0;Kind<2;++Kind)
        {
            D.FieldId=(Kind?"charge_":"thermal_")+Id;
            D.Kind=Kind?CrossSystemCoupling::EFieldKind::EM:CrossSystemCoupling::EFieldKind::Thermal;
            D.Units=Kind?"C":"J";
            D.Value=Kind?P.Value.Charge.Value():P.Value.Matter.H_J;
            if(Fields.Register(D)!=CrossSystemCoupling::EStatus::Ok){Complete=false;continue;}
            const auto Result=Fields.Sample(D.FieldId,{Width*(K.X+.5),Width*(K.Y+.5),Width*(K.Z+.5)},Seconds,Sequence);
            if(!Result.bValid){Complete=false;continue;}
            if(Kind) Charge+=Result.Value;
            else Energy+=Result.Value;
        }
    }
    const bool Live=Water && Water->IsWorldSimulationActive();
    FString Sph=TEXT("off");
    if(Live)
    {
        using namespace CrossSystemCoupling;
        const auto& Core=Water->SphCore();
        // Recreate a cumulative projection from the sole persisted owner. No flows
        // are reapplied to particles on sampling or on restoration.
        CrossSystemCoupling::FEnergyLedger Exchange;
        const auto* Reservoir=Water->ReservoirClock.Get();
        const auto* LakeBody=Reservoir?Cast<AStTerrainLakeVolume>(Reservoir->GetOwner()):nullptr;
        const double ContactHeat=LakeBody?FMath::Min(Core.EntryDissipationJ(),LakeBody->GetContactHeatCreditJ()):0.;
        const double ReturnedBedJ=LakeBody?FMath::Min(Core.BedDissipationJ(),LakeBody->GetBedHeatCreditJ()):0.;
        const bool ValidFlows=Exchange.AddFlow(EFlowKind::FieldWork,EEnergyCategory::Mechanical,
            Core.FieldWorkJ(),"gravity","water","water.field")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddFlow(EFlowKind::FieldWork,EEnergyCategory::Mechanical,Core.BodyWorkJ(),
                "body","water","water.contact")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddConversion(EEnergyCategory::Mechanical,EEnergyCategory::Thermal,ContactHeat,
                "water","water.heat","water.contact.heat")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddFlow(EFlowKind::Sink,EEnergyCategory::Mechanical,ContactHeat-Core.EntryDissipationJ(),
                "water","contact","water.contact.loss")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddConversion(EEnergyCategory::Mechanical,EEnergyCategory::Thermal,ReturnedBedJ,
                "water","water.heat","water.shear.heat")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddFlow(EFlowKind::Sink,EEnergyCategory::Mechanical,ReturnedBedJ-Core.BedDissipationJ(),
                "water","bed","water.shear")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddFlow(EFlowKind::Sink,EEnergyCategory::Mechanical,-Core.ImpactDissipationJ(),
                "water","basin","water.impact")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddNumericalResidual(Core.ConstraintCorrectionJ(),"water.projection")==CrossSystemCoupling::EStatus::Ok &&
            Exchange.AddNumericalResidual(-Core.SleepResidualJ(),"water.sleep")==CrossSystemCoupling::EStatus::Ok;
        Complete=Complete && ValidFlows;
        Sph=ValidFlows?FString::Printf(TEXT("live %.3fs • field %.3gJ • entry %.3gJ • shear %.3gJ • wall %.3gJ • residual %.3gJ"),
            Core.LiquidBacklogS(),Core.FieldWorkJ(),Core.BodyWorkJ()-Core.EntryDissipationJ(),Core.BedDissipationJ(),Core.ImpactDissipationJ(),
            Exchange.NumericalResidualJ):TEXT("energy unavailable");
        Sph+=FString::Printf(TEXT(" • CSR %lld/%lld"),Core.RowReuseCount(),Core.RowFallbackCount());
        if(Core.UsingSafeRows()) Sph+=TEXT(" • резервный скалярный расчёт");
        else if(Core.CheckedLiveRows()) Sph+=TEXT(" • плотность сверена");
        if(Core.LiquidRejectedS()>0.)
        {
            Sph+=FString::Printf(TEXT(" • пропущено %.4g с"),Core.LiquidRejectedS());
            Complete=false;
        }
    }
    ArsContracts::FSarSample S;
    S.SampleId=FString::Printf(TEXT("world-%lld"),Sequence);
    S.Epoch=Binding; S.TimestampS=Seconds;
    S.CpuMs=(FPlatformTime::Seconds()-Start)*1000.;
    S.GpuMs=FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
    S.MemoryMb=double(FPlatformMemory::GetStats().UsedPhysical)/1048576.;
    S.bValid=Complete; S.bCpuAvailable=true; S.bMemoryAvailable=S.MemoryMb>0.; S.bGpuAvailable=S.GpuMs>0.;
    FString Reason;
    const auto Intake=Shadow.SubmitSample(S,Seconds,Reason);
    ObserveVisualLoad(S,Intake==ArsContracts::ESarSampleResult::Accepted);
    if(Water && Intake==ArsContracts::ESarSampleResult::Accepted && S.bGpuAvailable)
        Water->SetSplashPressure(VisualPressure);
    // SIM-LOAD alone sets physical caps. Replay the change as a shadow proposal.
    if(Gov && Load!=LastShadowLoad && Intake==ArsContracts::ESarSampleResult::Accepted)
    {
        ArsContracts::FSarDecision Decision;
        if(Shadow.Propose(TEXT("sim-")+S.SampleId,S.SampleId,TEXT("SIM_LOAD_LEVEL"),
            double(Load),Seconds,Decision,Reason)==ArsContracts::ESarProposalResult::AcceptedShadowOnly)
            LastShadowLoad=Load;
    }
#if WITH_DEV_AUTOMATION_TESTS
    // Take the SAR sample before running optional diagnostic work.
    if(Water && FParse::Param(FCommandLine::Get(),TEXT("TerraObserveSPH")))
    {
        const auto Result=TerraSphObservation::Compare(Water->SphCore(),Load,
            FParse::Param(FCommandLine::Get(),TEXT("TerraObserveSPHFault")));
        if(Result==TerraSphObservation::EResult::Match) Sph+=TEXT(" | SPHOBS match");
        else if(Result==TerraSphObservation::EResult::Mismatch) Sph+=TEXT(" | SPHOBS mismatch");
        else Sph+=TEXT(" | SPHOBS skipped");
    }
#endif
    Status=FString::Printf(TEXT("WGS %s  |  ARS %d  |  SIM %d  |  SAR %lld (L%d V%d)  |  tiles %d%s @%.0fm  |  SPH %d %s  |  grip %.2g J • recoil %.2g J • launch %.2g J"),
        UTF8_TO_TCHAR(WmsDry::PlayPlan().Recipe),Meshes.Num(),Load,Shadow.GetStats().SamplesAccepted,LastShadowLoad,VisualPressure,Tiles.Num(),
        Complete?TEXT(""):TEXT("+"),Width,N,*Sph,GripWorkJ,GripCarrierWorkJ,LaunchWorkJ);
    if(const auto* Spray=Water?Water->GetSplashPresenter():nullptr)
        Status+=FString::Printf(TEXT(" | Niagara %d active / %d spawned / %d units"),
            Spray->GetActiveEmitterCount(),Spray->GetPhysicalSpawnCount(),Spray->GetSpawnCount());
    if(FxWindow.DustStarts || FxWindow.SplashStarts || FxWindow.Rejected)
        Status+=FString::Printf(TEXT(" | FX dust %lld / spray %lld / denied %lld"),
            FxWindow.DustStarts,FxWindow.SplashStarts,FxWindow.Rejected);
    if(RuneAbs>0. || Charge!=0.)
        Status+=FString::Printf(TEXT(" | grid %.5g C | rune %.5g (abs %.5g)"),Charge,RuneNet,RuneAbs);
    if(SteamKg>0.) Status+=FString::Printf(TEXT(" | steam %.3g kg (%.3g m3 @1atm)"),SteamKg,SteamM3);
    if(Sequence==1 || Sequence%20==0)
        UE_LOG(LogTemp,Display,TEXT("WORLD_LINK %s observedKg=%.9g observedJ=%.9g charge=%.9g pairEstimateMiB=%.4f observerMs=%.4f p95=%.3f SAR=%s"),
            *Status,Mass,Energy,Charge,Mem.TotalMB,S.CpuMs,Gov?Gov->GetP95Ms():0.f,*Reason);
}
