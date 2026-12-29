#include "Levels/ZoneBodyPersistence.h"
#include "AM/Convergence/ConservativeTransfer.h"
#include "PhysicsEngine/BodyInstance.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Materials/Matter/MatterThermalCore.h"
#include "Physics/EMNetworkSubsystem.h"
#include "WMS/WmsCopperBridge.h"
#include "WMS/WmsCopperRuntime.h"
#include "World/ZoneStateSubsystem.h"
#include "World/ZoneSaveGame.h"
#include "Runes/SliceRouter.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

namespace ZoneBodyPersistence
{
static const TCHAR* ZoneBodyIdPrefix = TEXT("ZBID:");

// Use the same spatial mass integrator as the cut. Unresolved slivers and
// legacy bodies keep their original material label instead of invented ratios.
static bool AccumulateCutBody(AActor* Actor,double SignedMass,TMap<FName,double>& Balance,TMap<FName,double>& Densities)
{
    CompoundGeometry::FCompound Shape;
    if(!SliceRouter::GetRegisteredCompound(Actor,Shape) || Shape.Parts.IsEmpty() ||
       Shape.Parts.Num()!=Shape.Fields.Num() || !FMath::IsFinite(SignedMass)) return false;
    TMap<FName,double> Local;
    double Total=0.;
    for(int32 I=0;I<Shape.Parts.Num();++I)
    {
        const auto& Part=Shape.Parts[I];
        const auto& Field=Shape.Fields[I];
        SliceField::FMassProps Props;
        if(!SliceField::ComputeMassProps(Part.Poly,Field,Props) ||
           Props.MassFractions.Num()!=Field.Entries.Num()) return false;
        for(int32 K=0;K<Field.Entries.Num();++K)
        {
            const FName Id=Field.Entries[K].CatalogId;
            const double Kg=Props.MassKg*Part.FillFraction*Props.MassFractions[K];
            if(Id.IsNone() || !(Kg>=0.) || !FMath::IsFinite(Kg)) return false;
            const double Density=Field.Entries[K].Rho;
            if(!(Density>0.) || !FMath::IsFinite(Density)) return false;
            if(const auto* Existing=Densities.Find(Id))
            {
                if(*Existing!=Density) return false;
            }
            else Densities.Add(Id,Density);
            Local.FindOrAdd(Id)+=Kg;
            Total+=Kg;
        }
    }
    if(!(Total>0.) || !FMath::IsFinite(Total)) return false;
    for(const auto& P:Local) Balance.FindOrAdd(P.Key)+=SignedMass*(P.Value/Total);
    return true;
}

static void ResolveDust(AActor* Parent,const TArray<AActor*>& Pieces,
    const TArray<FZoneBodyRecord>& Rows,FTerraCutReceipt& C,TMap<FName,double>* PartVolume)
{
    if(!(C.DustKg>0. && C.InputKg>0.) || Rows.Num()!=Pieces.Num()+1) return;
    TMap<FName,double> Balance,Densities;
    if(!AccumulateCutBody(Parent,C.InputKg,Balance,Densities)) return;
    for(int32 I=0;I<Pieces.Num();++I)
        if(!AccumulateCutBody(Pieces[I],-Rows[I+1].MassKg,Balance,Densities)) return;
    const double Tol=C.InputKg*1.01e-6;
    double Sum=0.;
    for(const auto& P:Balance)
    {
        if(P.Value < -Tol || !FMath::IsFinite(P.Value)) return;
        Sum+=FMath::Max(0.,P.Value);
    }
    if(!(Sum>0.) || FMath::Abs(Sum-C.DustKg)>Tol) return;
    for(const auto& P:Balance)
        {
        if(P.Value<=0.) continue;
        const double Kg=C.DustKg*(P.Value/Sum);
        C.DustByMaterialKg.Add(P.Key,Kg);
        const double Volume=Kg/Densities.FindChecked(P.Key);
        C.DustSolidM3+=Volume;
        if(PartVolume) PartVolume->Add(P.Key,Volume);
    }
}

FName ExchangeId(const AActor* Actor)
{
    if(!IsValid(Actor)) return NAME_None;
    const auto* State=Actor->FindComponentByClass<UMaterialStateComponent>();
    return State && !State->ExchangeBodyId.IsNone()?State->ExchangeBodyId:FindBodyId(Actor);
}

FName FindBodyId(const AActor* Actor)
{
    if (!Actor) { return NAME_None; }
    const FString Prefix(ZoneBodyIdPrefix);
    for (const FName& Tag : Actor->Tags)
    {
        const FString S = Tag.ToString();
        if (S.StartsWith(Prefix)) { return FName(*S.RightChop(Prefix.Len())); }
    }
    return NAME_None;
}

void TagBodyId(AActor* Actor, FName BodyId)
{
    if (Actor && !BodyId.IsNone())
    {
        Actor->Tags.AddUnique(TEXT("SliceConserveVolume"));
        Actor->Tags.AddUnique(FName(*FString::Printf(TEXT("%s%s"), ZoneBodyIdPrefix, *BodyId.ToString())));
    }
}

bool SnapshotBody(AActor* Actor, FName BodyId, FZoneBodyRecord& Out, bool bStation)
{
    if (!Actor || BodyId.IsNone()) { return false; }
    auto* State = Actor->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Actor->FindComponentByClass<URunePhysicsComponent>();
    auto* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
    if (!State || !Root) { return false; }

    Out.BodyId = BodyId;
    Out.MaterialId = State->Profile.MaterialName;
    Out.WorldXf = Actor->GetActorTransform();
    Out.MassKg = State->GetMassKg();
    Out.HomogeneousVolumeM3=State->Profile.Density_kgm3>0.f?Out.MassKg/State->Profile.Density_kgm3:0.;
    Out.AngularMomentumKgM2S=FVector::ZeroVector;
    Out.LinearVelocityCmS=Out.AngularVelocityRadS=FVector::ZeroVector;
    Out.InternalEnergyJ = State->Profile.InternalEnergy_J;
    Out.SolidFraction = State->Profile.SolidFraction;
    Out.State.JouleCarryJ=State->JouleCarryJ;
    if(!FMath::IsFinite(Out.State.JouleCarryJ)) return false;
    Out.State.StoredCharge = Rune ? Rune->GetStoredCharge() : 0.f;
    Out.State.ProcessRate=Rune?Rune->GetStellarField().TimeRate:1.f;
    Out.State.ActorRate=Actor->CustomTimeDilation;
    if(Rune && FTerraWorldFrame::Get(Actor->GetWorld()))
    {
        Rune->CaptureTierClock(Out.State);
        if(!URunePhysicsComponent::ValidTierClock(Out.State)) return false;
    }
    if(!URunePhysicsComponent::ValidClockRates(Out.State.ProcessRate,Out.State.ActorRate)) return false;
    if(FTerraWorldFrame::Get(Actor->GetWorld()))
        if(auto* Network=Actor->GetWorld()->GetSubsystem<UEMNetworkSubsystem>())
        {
            Out.State.NetworkChargeC=Network->GetNodeCharge(Actor);
            Network->ReadInjection(Actor,Out.State.InjectionA,Out.State.InjectionRemainingS,&Out.State.ContactWaitS);
        }
    if (Rune) Out.State.Humidity=Rune->GetProfile().Humidity;
    if (Rune) Out.State.InjectionJBySource=Rune->GetMagicInjectionJBySource();
    Out.State.TemperatureK = State->Profile.Temperature_K;
    Out.State.SurfaceTemperatureK = State->SurfaceTemperatureK;
    Out.State.CoreTemperatureK = State->CoreTemperatureK;
    Out.OxidationLevel = State->Profile.OxidationLevel;
    Out.ContactReactionProgress = State->Profile.ContactReactionProgress;
    Out.TransformProgressSeconds = State->Profile.TransformProgressSeconds;
    if(!(Out.ContactReactionProgress>=0 && Out.ContactReactionProgress<=1) ||
        !FMath::IsFinite(Out.TransformProgressSeconds) || Out.TransformProgressSeconds<0) return false;
    Out.MagnetizationLevel = State->Profile.MagnetizationLevel;
    Out.PlasticDeformation=State->Profile.PlasticDeformation;
    if(!(Out.PlasticDeformation>=0.f) || !FMath::IsFinite(Out.PlasticDeformation)) return false;
    Out.ElectricalConductivity = State->Profile.ElectricalConductivity;
    Out.bIsBurning = State->bIsBurning;
    Out.RemainingFuelSeconds = State->RemainingFuelSeconds;
    Out.FuelTotalSeconds = State->FuelTotalSeconds;
    Out.bThermalTarget = Actor->ActorHasTag(TEXT("RuneWorldThermalTarget"));
    Out.bCatalogBody = Actor->ActorHasTag(TEXT("RuneCatalogBody"));
    if (Root->IsSimulatingPhysics())
    {
        Out.LinearVelocityCmS = Root->GetPhysicsLinearVelocity();
        Out.AngularVelocityRadS = Root->GetPhysicsAngularVelocityInRadians();
        const auto* Instance=Root->GetBodyInstance();
        if(!Instance || !Instance->IsValidBodyInstance()) return false;
        const auto MassFrame=Instance->GetMassSpaceToWorldSpace();
        const FVector Inertia=Instance->GetBodyInertiaTensor();
        const auto Axes=MassFrame.GetRotation();
        const FVector Spin=Axes.RotateVector(Inertia*Axes.UnrotateVector(Out.AngularVelocityRadS));
        const FVector Orbital=FVector::CrossProduct(MassFrame.GetLocation(),Out.LinearVelocityCmS*Out.MassKg);
        Out.AngularMomentumKgM2S=(Orbital+Spin)*1.e-4;
        if(!MassFrame.IsValid() || Inertia.ContainsNaN() || Inertia.GetMin()<0. ||
           Out.AngularMomentumKgM2S.ContainsNaN()) return false;
    }
    Out.bNodesInitialized = State->bThermalNodesInitialized;
    Out.AmbientK = State->AmbientTemperatureK;
    CompoundGeometry::FCompound C;
    if (SliceRouter::GetRegisteredCompound(Actor, C))
    {
        for (const CompoundGeometry::FCompoundPart& P : C.Parts)
        {
            FZonePolyPart ZP;
            ZP.MaterialId = P.MaterialId;
            ZP.FillFraction = P.FillFraction;
            ZP.V = P.Poly.V;
            ZP.I = P.Poly.I;
            ZP.TriSlot = P.Poly.TriSlot;
            Out.Parts.Add(MoveTemp(ZP));
        }
        for (const SliceField::FMaterialField& F : C.Fields)
        {
            FZoneFieldPart ZF;
            ZF.Family = F.Family;
            ZF.Axis = F.Axis;
            ZF.Origin = F.Origin;
            ZF.ScaleCm = F.ScaleCm;
            ZF.SkinCm = F.SkinCm;
            ZF.Seed = F.Seed;
            for (const SliceGeometry::FCompositionEntry& E : F.Entries)
            {
                FZoneCompositionEntry ZE;
                ZE.CatalogId = E.CatalogId;
                ZE.Fraction = E.Fraction;
                ZE.Rho = E.Rho;
                ZE.Cp = E.Cp;
                ZE.L = E.L;
                ZF.Entries.Add(MoveTemp(ZE));
            }
            Out.Fields.Add(MoveTemp(ZF));
        }
    }
    return Rune && (bStation || !Out.Parts.IsEmpty());
}

bool ZoneMineralId(FName Id,const UZoneStateSubsystem* Zones,FName Zone)
{
    if (Id.IsNone() || !Zones) return false;
    const FString Name = Id.ToString();
    if (Id == TEXT("TT5_Copper") || Name.StartsWith(TEXT("TT5_Copper."))) return true;
    if(Name.StartsWith(TEXT("WGS_")) && Zones->HasStoneTargets(Zone))
    {
        int32 Dot=0;
        const FName Key=Name.FindChar('.',Dot)?FName(*Name.Left(Dot)):Id;
        return Zones->PlannedMinerals.Contains(Key);
    }
    return Zones->HasStoneTargets(Zone) && (Id == TEXT("TT3_Granite") || Id == TEXT("TT4_Basalt") ||
        Name.StartsWith(TEXT("TT3_Granite.")) || Name.StartsWith(TEXT("TT4_Basalt.")));
}

bool Collect(UWorld* World, TArray<FZoneBodyRecord>& Out, AActor* Exclude)
{
    auto* Zones = World->GetSubsystem<UZoneStateSubsystem>();
    if (!Zones) { return false; }
    const FName Zone = Zones->ResolveZoneId();
    TMap<FName, FZoneBodyRecord> Previous;
    for (const auto& Old : Zones->GetBodyLineage(Zone))
    {
        if (Old.Role == EZoneBodyRole::Side || Old.Role == EZoneBodyRole::Chip || Old.Role == EZoneBodyRole::Source)
            Previous.Add(Old.BodyId, Old);
    }
    if (Exclude) { Previous.Remove(FindBodyId(Exclude)); }
    TSet<FName> Seen;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (*It == Exclude || It->IsHidden()) { continue; }
        const FName Id = FindBodyId(*It);
        if (!ZoneMineralId(Id,Zones,Zone)) { continue; }
        if (Seen.Contains(Id) || Zones->IsBodyDestroyed(Zone, Id)) { return false; }
        Seen.Add(Id);
        FZoneBodyRecord R;
        if (!SnapshotBody(*It, Id, R)) { return false; }
        if (const auto* Old = Previous.Find(Id))
        {
            if (R.MaterialId != Old->MaterialId) return false;
            R.ParentId = Old->ParentId;
            R.Role = Old->Role;
            R.CutOrdinal = Old->CutOrdinal;
            Previous.Remove(Id);
        }
        else if (!Zones->AcceptsMineralRoot(Zone,Id,R.MaterialId)) { return false; }
        Out.Add(MoveTemp(R));
    }
    // Hidden or missing siblings cannot be silently replaced by stale snapshots.
    return Previous.IsEmpty();
}

bool CommitCut(AActor* Parent, const TArray<AActor*>& Pieces, const MaterialLabSliceBody::FSliceCutLedger& L)
{
    const auto* WorldFrame=FTerraWorldFrame::Get(Parent->GetWorld());
    const bool LogBody=WorldFrame && (Parent->ActorHasTag(TEXT("PlayableSliceLog")) ||
        Parent->ActorHasTag(TEXT("PlayableLogPiece")));
    const bool ForestBody=WorldFrame && Parent->ActorHasTag(TEXT("ForestBody"));
    const bool WoodBody=LogBody || ForestBody;
    if(WoodBody && !WorldFrame->CanSimulate()) return false;
    const FName Id = ForestBody?FName(TEXT("Forest")):LogBody?FName(TEXT("Log")):FindBodyId(Parent);
    if (Id.IsNone()) return true;
    auto* OwnerZones = Parent->GetWorld()->GetSubsystem<UZoneStateSubsystem>();
    if (!OwnerZones) return false;
    if (!WoodBody && !ZoneMineralId(Id,OwnerZones,OwnerZones->ResolveZoneId())) return true;
    auto* Zones = OwnerZones;
    auto* State = Parent->FindComponentByClass<UMaterialStateComponent>();
    if (!Zones || !State || Pieces.Num() != 2 + L.ChipCount || L.MDustKg < 0 ||
        Id.ToString().Len() > NAME_SIZE - 32) { return false; }
    const FName Zone = Zones->ResolveZoneId();
    if (!WoodBody && Zones->IsBodyDestroyed(Zone, Id)) { return false; }
    const FVector PickupCm=Parent->GetActorLocation();
    if(PickupCm.ContainsNaN() || PickupCm.GetAbsMax()>1.e10) return false;
    TArray<FZoneBodyRecord> Packet;
    FZoneBodyRecord Tomb;
    Tomb.Role = EZoneBodyRole::Tombstone;
    Tomb.BodyId = Id;
    Tomb.MaterialId = State->Profile.MaterialName;
    for (const auto& Old : Zones->GetBodyLineage(Zone))
        if (Old.BodyId == Id) { Tomb.ParentId = Old.ParentId; Tomb.CutOrdinal = Old.CutOrdinal; }
    Packet.Add(Tomb);
    int32 Sides = 0, Chips = 0;
    double Mass = 0., Energy = 0.;
    const FString Prefix = Id.ToString() + TEXT(".c1.");
    for (AActor* Piece : Pieces)
    {
        if (!IsValid(Piece) || !FindBodyId(Piece).IsNone()) { return false; }
        if(WoodBody)
        {
            auto* ChildState=Piece->FindComponentByClass<UMaterialStateComponent>();
            if(!ChildState) return false;
            const FString PrefixId=ForestBody?TEXT("forest_"):TEXT("log_");
            ChildState->ExchangeBodyId=FName(*(PrefixId+FGuid::NewGuid().ToString(EGuidFormats::Digits)));
        }
        const bool Chip = Piece->ActorHasTag(TEXT("SliceKerfChip"));
        const FString Suffix = Chip ? FString::Printf(TEXT("k%d"), Chips++) : FString::Printf(TEXT("s%d"), Sides++);
        FZoneBodyRecord R;
        if (!SnapshotBody(Piece, FName(*(Prefix + Suffix)), R)) { return false; }
        R.ParentId = Id;
        R.CutOrdinal = 1;
        R.Role = Chip ? EZoneBodyRole::Chip : EZoneBodyRole::Side;
        Mass += R.MassKg;
        Energy += R.InternalEnergyJ;
        Packet.Add(MoveTemp(R));
    }
    FZoneBodyRecord Dust;
    Dust.Role = EZoneBodyRole::Dust;
    Dust.BodyId = FName(*(Prefix + TEXT("dust")));
    Dust.ParentId = Id;
    Dust.CutOrdinal = 1;
    Dust.MaterialId = Tomb.MaterialId;
    Dust.MassKg = L.MDustKg;
    Dust.InternalEnergyJ = L.MKerfKg > 0. ? L.EKerfJ * L.MDustKg / L.MKerfKg : 0.;

    const double M = State->GetMassKg(), E = State->Profile.InternalEnergy_J;
    if (Sides != 2 || Chips != L.ChipCount || FMath::Abs(L.MSrcKg-M) > M*1.e-6 ||
        FMath::Abs(Mass+Dust.MassKg-M) > M*1.e-6 ||
        FMath::Abs(Energy+Dust.InternalEnergyJ-E) > FMath::Abs(E)*1.e-4)
    {
        UE_LOG(LogTemp, Warning, TEXT("AM02 rejected cut m=%g children=%g dust=%g E=%g childrenE=%g dustE=%g"), M,Mass,Dust.MassKg,E,Energy,Dust.InternalEnergyJ);
        return false;
    }
    // TT5 source attribution is history, not another heat deposit. Dust and
    // tombstones have no live ledger. Put float rounding on the largest share.
    const auto* SourceRune=Parent->FindComponentByClass<URunePhysicsComponent>();
    if (!SourceRune || !FMath::IsFinite(Mass) || Mass<=0.) return false;
    const auto& History=SourceRune->GetMagicInjectionJBySource();
    if (!History.IsEmpty())
    {
        if (Tomb.MaterialId.IsNone()) return false;
        int32 Largest=1;
        for (int32 I=1; I<Packet.Num(); ++I)
        {
            const auto& Item=Packet[I];
            if ((!ForestBody && Item.MaterialId!=Tomb.MaterialId) || Item.MassKg<=0. || !Item.State.InjectionJBySource.IsEmpty())
                return false;
            if (Item.MassKg>Packet[Largest].MassKg) Largest=I;
        }
        for (const auto& Entry:History)
        {
            if (!FMath::IsFinite(Entry.Value)) return false;
            double Remaining=Entry.Value;
            for (int32 I=1; I<Packet.Num(); ++I)
            {
                if (I==Largest) continue;
                const float Portion=static_cast<float>(double(Entry.Value)*Packet[I].MassKg/Mass);
                Packet[I].State.InjectionJBySource.Add(Entry.Key,Portion);
                Remaining-=Portion;
            }
            Packet[Largest].State.InjectionJBySource.Add(Entry.Key,static_cast<float>(Remaining));
        }
        for (int32 I=0; I<Pieces.Num(); ++I)
            Pieces[I]->FindComponentByClass<URunePhysicsComponent>()->SetMagicInjectionJBySource(Packet[I+1].State.InjectionJBySource);
    }
    FTerraCutReceipt Receipt;
    Receipt.Stock=Id;
    Receipt.PickupCm=PickupCm;
    Receipt.bImpact=L.bImpact;
    Receipt.HasPickup=!L.bImpact;
    Receipt.Material=Tomb.MaterialId;
    Receipt.InputKg=M;
    Receipt.InputJ=E;
    Receipt.OutputJ=Energy;
    Receipt.KineticBeforeJ=L.KineticBeforeJ;
    Receipt.KineticAfterJ=L.KineticAfterJ;
    Receipt.CutLimitJ=L.CutLimitJ;
    if(L.CutLimitJ>=0.)
    {
        const double Delta=L.KineticAfterJ-L.KineticBeforeJ;
        Receipt.CutWorkJ=FMath::Clamp(Delta,0.,L.CutLimitJ);
        Receipt.UnresolvedMotionJ=FMath::Max(0.,-Delta);
    }
    Receipt.TemperatureK=State->Profile.Temperature_K;
    Receipt.DustJ=Dust.InternalEnergyJ;
    Receipt.DustKg=Dust.MassKg;
    Receipt.Chips=Chips;
    TMap<FName,double> DustVolumes;
    if(WorldFrame) ResolveDust(Parent,Pieces,Packet,Receipt,WoodBody?&DustVolumes:nullptr);
    for(const auto& Row:Packet)
    {
        if(Row.Role==EZoneBodyRole::Chip) Receipt.ChipKg+=Row.MassKg;
        if(Row.Role==EZoneBodyRole::Side) Receipt.RetainedKg+=Row.MassKg;
    }
    auto* Network=FTerraWorldFrame::Get(Parent->GetWorld())?
        Parent->GetWorld()->GetSubsystem<UEMNetworkSubsystem>():nullptr;
    // Independent reservoirs, identical mass partition. Index zero is the tombstone.
    const double TotalKg=Mass+Dust.MassKg;
    if(!FMath::IsFinite(TotalKg) || TotalKg<=0.) return false;
    int32 Biggest=1;
    for(int32 I=1;I<Packet.Num();++I)
        if(Packet[I].MassKg>Packet[Biggest].MassKg) Biggest=I;
    auto Partition=[&](double Charge,float FBodyStateContainer::*Field)
    {
        if(!FMath::IsFinite(Charge)) return false;
        Dust.State.*Field=static_cast<float>(Charge*Dust.MassKg/TotalKg);
        double Remaining=Charge-(Dust.State.*Field);
        for(int32 I=1;I<Packet.Num();++I)
        {
            if(I==Biggest) continue;
            Packet[I].State.*Field=static_cast<float>(Charge*Packet[I].MassKg/TotalKg);
            Remaining-=(Packet[I].State.*Field);
        }
        Packet[Biggest].State.*Field=static_cast<float>(Remaining);
        double Distributed=Dust.State.*Field;
        for(int32 I=1;I<Packet.Num();++I) Distributed+=Packet[I].State.*Field;
        return TerraTransfer::AuditCharge(M,State->Profile.Temperature_K,Charge,Distributed);
    };
    double JouleTail=State->JouleCarryJ;
    for(int32 I=1;I<Packet.Num();++I) JouleTail-=Packet[I].State.JouleCarryJ;
    if(!FMath::IsFinite(JouleTail)) return false;
    if(Dust.MassKg>0.) Dust.State.JouleCarryJ=JouleTail;
    else
    {
        auto* LargestState=Pieces[Biggest-1]->FindComponentByClass<UMaterialStateComponent>();
        if(!LargestState) return false;
        LargestState->JouleCarryJ+=JouleTail;
        Packet[Biggest].State.JouleCarryJ=LargestState->JouleCarryJ;
    }
    if(!Partition(SourceRune->GetStoredCharge(),&FBodyStateContainer::StoredCharge)) return false;
    if(Network && !Partition(Network->GetNodeCharge(Parent),&FBodyStateContainer::NetworkChargeC)) return false;
    for(int32 I=0;I<Pieces.Num();++I)
    {
        auto* ChildRune=Pieces[I]->FindComponentByClass<URunePhysicsComponent>();
        if(!ChildRune || !ChildRune->RestoreStoredCharge(Packet[I+1].State.StoredCharge)) return false;
    }
    Packet.Add(Dust);
    if(WoodBody)
    {
        // Stage every material before publishing. The log reset must leave forest
        // stock intact, including trees made from the same species.
        if(Dust.MassKg>0. && Receipt.DustByMaterialKg.IsEmpty())
        {
            const double Rho=State->Profile.Density_kgm3;
            if(!(Rho>0.) || !FMath::IsFinite(Rho)) return false;
            Receipt.DustByMaterialKg.Add(Dust.MaterialId,Dust.MassKg);
            DustVolumes.Add(Dust.MaterialId,Dust.MassKg/Rho);
        }
        auto Fines=WorldFrame->Links->WoodFines;
        Receipt.DustByMaterialKg.KeySort([](FName A,FName B){return A.LexicalLess(B);});
        const auto& Total=Packet.Last();
        double Stored=Total.State.StoredCharge,NetworkC=Total.State.NetworkChargeC;
        int32 Left=Receipt.DustByMaterialKg.Num();
        for(const auto& Part:Receipt.DustByMaterialKg)
        {
            const double Share=Part.Value/Total.MassKg;
            if(!(Share>0. && Share<=1.) || Part.Key.IsNone()) return false;
            Dust=Total;
            Dust.MaterialId=Part.Key;
            Dust.MassKg=Part.Value;
            Dust.HomogeneousVolumeM3=DustVolumes.FindChecked(Part.Key);
            Dust.InternalEnergyJ*=Share;
            Dust.State.JouleCarryJ*=Share;
            --Left;
            Dust.State.StoredCharge=static_cast<float>(Left?Total.State.StoredCharge*Share:Stored);
            Dust.State.NetworkChargeC=static_cast<float>(Left?Total.State.NetworkChargeC*Share:NetworkC);
            Stored-=Dust.State.StoredCharge;
            NetworkC-=Dust.State.NetworkChargeC;
            const FString Key=Id.ToString()+TEXT(".fines.")+Part.Key.ToString();
            if(Key.Len()>=NAME_SIZE) return false;
            Dust.BodyId=FName(*Key);
            const int32 Index=Fines.IndexOfByPredicate([&](const FZoneBodyRecord& Row)
                { return Row.BodyId==Dust.BodyId; });
            if(Index!=INDEX_NONE)
            {
                const auto& Prior=Fines[Index];
                Dust.MassKg+=Prior.MassKg;
                Dust.InternalEnergyJ+=Prior.InternalEnergyJ;
                Dust.HomogeneousVolumeM3+=Prior.HomogeneousVolumeM3;
                Dust.State.StoredCharge+=Prior.State.StoredCharge;
                Dust.State.NetworkChargeC+=Prior.State.NetworkChargeC;
                Dust.State.JouleCarryJ+=Prior.State.JouleCarryJ;
            }
            if(!FMath::IsFinite(Dust.MassKg+Dust.InternalEnergyJ+Dust.HomogeneousVolumeM3+
                Dust.State.JouleCarryJ+Dust.State.StoredCharge+Dust.State.NetworkChargeC)) return false;
            if(Index==INDEX_NONE) Fines.Add(MoveTemp(Dust));
            else Fines[Index]=MoveTemp(Dust);
        }
        WorldFrame->Links->WoodFines=MoveTemp(Fines);
    }
    else
    {
        const bool bWmsZone = UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(Parent->GetWorld(), Zone);
        if (bWmsZone)
        {
            // Collect pre-existing tagged siblings first, then tag new children so WMS
            // capture triggered by PublishCut/WriteZone sees complete stable child IDs.
            if (!Collect(Parent->GetWorld(), Packet, Parent)) { return false; }
            for (int32 I=0; I<Pieces.Num(); ++I) { TagBodyId(Pieces[I], Packet[I+1].BodyId); }
            WmsCopperNotifyCutCompleted(Parent->GetWorld());
            if (!Zones->PublishCut(Zone, Packet)) { return false; }
        }
        else
        {
            if (!Collect(Parent->GetWorld(), Packet, Parent) || !Zones->PublishCut(Zone, Packet)) { return false; }
            for (int32 I=0; I<Pieces.Num(); ++I) { TagBodyId(Pieces[I], Packet[I+1].BodyId); }
        }
    }
    if(Network)
    {
        Network->RetireFracturedNode(Parent);
        for(int32 I=0;I<Pieces.Num();++I)
            Network->RestoreNodeCharge(Pieces[I],Packet[I+1].State.NetworkChargeC);
    }
    if(WoodBody) return true;
    if(auto* Frame=FTerraWorldFrame::Get(Parent->GetWorld()); Frame && Frame->Links)
    {
        const auto& P=State->Profile;
        MatterNative::FMatterEnthalpyMaterial Mat;
        Mat.CpSolid=P.SpecificHeatSolid_JkgK>0?P.SpecificHeatSolid_JkgK:P.HeatCapacity_JkgK;
        Mat.CpLiquid=P.SpecificHeatLiquid_JkgK>0?P.SpecificHeatLiquid_JkgK:P.HeatCapacity_JkgK;
        Mat.CpGas=P.SpecificHeatGas_JPerKgK>0?P.SpecificHeatGas_JPerKgK:P.HeatCapacity_JkgK;
        Mat.Tm=P.MeltingPoint_K; Mat.Tb=P.BoilingPoint_K;
        Mat.Lf=P.LatentHeatFusion_JPerKg; Mat.Lv=P.LatentHeatVaporization_JPerKg;
        MatterNative::FMatterPhaseState Phase;
        if(M>0 && MatterNative::MatterNativeStateFromEnthalpy(Mat,E/M,Phase).IsOk() &&
            FMath::Abs(Phase.TemperatureK-Receipt.TemperatureK)<.5)
            Receipt.SolidFraction=Phase.SolidFraction;
        Receipt.TimeS=Frame->Links->TimeSeconds();
        Frame->Links->Cuts.Add(Receipt);
    }
    UE_LOG(LogTemp, Display, TEXT("AM02 cut %s m=%.9g E=%.9g children=%d dust=%.9g dustJ=%.9g dirty=%d"),
        *Id.ToString(), M,E,Pieces.Num(),Dust.MassKg,Dust.InternalEnergyJ,Zones->IsDirty(Zone));
    return true;
}
}
