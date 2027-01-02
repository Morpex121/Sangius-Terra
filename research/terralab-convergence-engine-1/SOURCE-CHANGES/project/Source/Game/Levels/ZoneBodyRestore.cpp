#include "Levels/ZoneBodyRestore.h"
#include "Levels/MaterialLabFixture.h"
#include "Data/MaterialData.h"
#include "Physics/EMNetworkSubsystem.h"
#include "World/TerraWorldFrame.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Runes/SliceRouter.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Levels/SliceContinuation.h"
#include "World/ZoneStateSubsystem.h"
#include "World/ZoneSaveGame.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

namespace ZoneBodyRestore
{
static bool ZoneRestoreBuildCompound(const FZoneBodyRecord& R, CompoundGeometry::FCompound& Out)
{
    if (R.Parts.IsEmpty() || R.Parts.Num() != R.Fields.Num()) { return false; }
    for (int32 I = 0; I < R.Parts.Num(); ++I)
    {
        const FZonePolyPart& ZP = R.Parts[I];
        CompoundGeometry::FCompoundPart P;
        P.MaterialId = ZP.MaterialId;
        P.FillFraction = ZP.FillFraction;
        P.Poly.V = ZP.V;
        P.Poly.I = ZP.I;
        P.Poly.TriSlot = ZP.TriSlot;
        Out.Parts.Add(MoveTemp(P));
        const FZoneFieldPart& ZF = R.Fields[I];
        SliceField::FMaterialField F;
        F.Family = ZF.Family;
        F.Axis = ZF.Axis;
        F.Origin = ZF.Origin;
        F.ScaleCm = ZF.ScaleCm;
        F.SkinCm = ZF.SkinCm;
        F.Seed = ZF.Seed;
        for (const FZoneCompositionEntry& ZE : ZF.Entries)
        {
            SliceGeometry::FCompositionEntry E;
            E.CatalogId = ZE.CatalogId;
            E.Fraction = ZE.Fraction;
            E.Rho = ZE.Rho;
            E.Cp = ZE.Cp;
            E.L = ZE.L;
            F.Entries.Add(MoveTemp(E));
        }
        Out.Fields.Add(MoveTemp(F));
    }
    return SliceContinuation::CanCook(Out);
}

bool MaterialVolumeM3(const FZoneBodyRecord& R,double& VolumeM3)
{
    VolumeM3=0.;
    if(!(R.MassKg>0.) || R.Fields.IsEmpty() || R.Fields.Num()!=R.Parts.Num()) return false;
    if(R.Fields.Num()==1 && R.Fields[0].Entries.Num()==1)
    {
        const double Rho=R.Fields[0].Entries[0].Rho;
        if(!(Rho>0.)) return false;
        VolumeM3=R.MassKg/Rho;
        return FMath::IsFinite(VolumeM3) && VolumeM3>0.;
    }
    CompoundGeometry::FCompound Shape;
    if(!ZoneRestoreBuildCompound(R,Shape)) return false;
    double Kg=0.,M3=0.;
    for(int32 I=0;I<Shape.Parts.Num();++I)
    {
        const auto& Part=Shape.Parts[I];
        SliceField::FMassProps Props;
        if(!(Part.FillFraction>0. && Part.FillFraction<=1.)) return false;
        // Same uniform branch and units as ComputeMassProps. A volume query
        // never consumes inertia, so avoid sampling its lattice for each part.
        const auto& Field=Shape.Fields[I];
        if(Field.Entries.Num()==1)
        {
            Props.VolumeCm3=SliceGeometry::Volume(Part.Poly);
            if(!(Props.VolumeCm3>0.)) return false;
            Props.MassKg=Field.Entries[0].Rho*Props.VolumeCm3*1.e-6;
        }
        else if(!SliceField::ComputeMassProps(Part.Poly,Field,Props)) return false;
        Kg+=Part.FillFraction*Props.MassKg;
        M3+=Part.FillFraction*Props.VolumeCm3*1.e-6;
    }
    if(!(Kg>0. && M3>0.) || !FMath::IsFinite(Kg+M3)) return false;
    // Geometry determines specific volume. Persisted mass remains authoritative.
    VolumeM3=R.MassKg*(M3/Kg);
    return FMath::IsFinite(VolumeM3) && VolumeM3>0.;
}

static bool ZoneValidateRecord(const FZoneBodyRecord& R, bool bForest)
{
    if(!(R.State.Humidity>=0.f && R.State.Humidity<=1.f) ||
        !URunePhysicsComponent::ValidClockRates(R.State.ProcessRate,R.State.ActorRate) ||
        !URunePhysicsComponent::ValidTierClock(R.State) ||
        !(R.PlasticDeformation>=0.f) || !FMath::IsFinite(R.PlasticDeformation) ||
        !(R.ContactReactionProgress>=0 && R.ContactReactionProgress<=1) ||
        !(R.OxidationLevel>=0.f && R.OxidationLevel<=1.f) ||
        !(R.ElectricalConductivity>=0.f && FMath::IsFinite(R.ElectricalConductivity)) ||
        !FMath::IsFinite(R.TransformProgressSeconds) || R.TransformProgressSeconds<0) return false;
    if (R.BodyId.IsNone() || R.MaterialId.IsNone() || !FMath::IsFinite(R.MassKg) || R.MassKg < 0 ||
        !FMath::IsFinite(R.State.JouleCarryJ) || R.AngularMomentumKgM2S.ContainsNaN() ||
        !FMath::IsFinite(R.InternalEnergyJ) || R.InternalEnergyJ < 0 || !FMath::IsFinite(R.State.StoredCharge) || !FMath::IsFinite(R.State.NetworkChargeC) ||
        !UEMNetworkSubsystem::ValidInjection(R.State.InjectionA,R.State.InjectionRemainingS,R.State.ContactWaitS) ||
        !R.WorldXf.IsValid() || R.LinearVelocityCmS.ContainsNaN() || R.AngularVelocityRadS.ContainsNaN())
        return false;
    if (R.Role == EZoneBodyRole::Tombstone || R.Role == EZoneBodyRole::Dust)
        return R.Parts.IsEmpty() && R.Fields.IsEmpty() && R.State.InjectionRemainingS==0.f;
    if (R.MassKg <= 0 || R.Parts.Num() != R.Fields.Num() || R.Parts.Num() > CompoundGeometry::MaxParts ||
        !FMath::IsFinite(R.State.TemperatureK) || !FMath::IsFinite(R.State.SurfaceTemperatureK) ||
        !FMath::IsFinite(R.State.CoreTemperatureK) || !FMath::IsFinite(R.SolidFraction)) return false;
    if (R.Role == EZoneBodyRole::Source && R.Parts.IsEmpty()) return true;
    if (R.Role != EZoneBodyRole::Source && R.Role != EZoneBodyRole::Side && R.Role != EZoneBodyRole::Chip)
        return false;
    for (int32 I=0; I<R.Parts.Num(); ++I)
    {
        const auto& P = R.Parts[I];
        const auto& F = R.Fields[I];
        if (P.V.Num()<4 || P.V.Num()>CompoundGeometry::MaxVerticesPerPart || P.I.Num()<12 ||
            P.I.Num()%3 || (!P.TriSlot.IsEmpty() && P.TriSlot.Num()!=P.I.Num()/3) ||
            (!bForest && P.MaterialId != R.MaterialId) || !(P.FillFraction>0 && P.FillFraction<=1) ||
            F.Entries.IsEmpty() || F.Entries.Num()>4 || F.Axis.ContainsNaN() || F.Origin.ContainsNaN()) return false;
        for (const FVector& V : P.V) if (V.ContainsNaN()) return false;
        for (int32 Index : P.I) if (!P.V.IsValidIndex(Index)) return false;
        for (const auto& Entry : F.Entries)
            if (Entry.CatalogId.IsNone() || !FMath::IsFinite(Entry.Rho) || Entry.Rho <= 0 ||
                !FMath::IsFinite(Entry.Cp) || !FMath::IsFinite(Entry.Fraction)) return false;
    }
    CompoundGeometry::FCompound Shape;
    if (!ZoneRestoreBuildCompound(R, Shape)) return false;
    for (const auto& Part : Shape.Parts)
        if (!SliceGeometry::IsWatertight(Part.Poly) || !(SliceGeometry::Volume(Part.Poly)>0)) return false;
    return true;
}

static bool ZoneRestoreApplyState(AActor* Body, const FZoneBodyRecord& R, bool bForest = false, bool bStation = false)
{
    auto* State = Body->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Body->FindComponentByClass<URunePhysicsComponent>();
    auto* Root = Cast<UPrimitiveComponent>(Body->GetRootComponent());
    if (!State || !Rune || !Root || (!bStation && !Root->IsSimulatingPhysics()) || State->Profile.MaterialName != R.MaterialId)
        return false;
    if(!Rune->RestoreClockRates(R.State.ProcessRate,R.State.ActorRate)) return false;
    if(FTerraWorldFrame::Get(Body->GetWorld()))
    {
        if(!Rune->RestoreTierClock(R.State)) return false;
        State->ExchangeBodyId=R.BodyId;
    }
    Root->SetWorldLocationAndRotation(R.WorldXf.GetLocation(), R.WorldXf.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
    State->Profile.Temperature_K = R.State.TemperatureK;
    // 3. mass (overwrite the bounds-derived AttachBody value)
    State->MassKg = static_cast<float>(R.MassKg);
    Root->SetMassOverrideInKg(NAME_None, static_cast<float>(R.MassKg), true);
    // 4. energy is the source of truth; re-derive T/Phase/SolidFraction (A7)
    if(!FMath::IsFinite(R.State.JouleCarryJ)) return false;
    State->JouleCarryJ=R.State.JouleCarryJ;
    State->Profile.InternalEnergy_J = static_cast<float>(R.InternalEnergyJ);
    if (!bForest || R.InternalEnergyJ > 0.) State->ApplyHeatEnergy(0.f);
    // 5. thermal nodes
    State->SurfaceTemperatureK = R.State.SurfaceTemperatureK;
    State->CoreTemperatureK = R.State.CoreTemperatureK;
    State->AmbientTemperatureK = R.AmbientK;
    State->bThermalNodesInitialized = R.bNodesInitialized;
    if (R.bNodesInitialized) { State->EvaluateThermalShock(); }
    State->Profile.OxidationLevel = R.OxidationLevel;
    State->Profile.ContactReactionProgress = R.ContactReactionProgress;
    State->Profile.TransformProgressSeconds = R.TransformProgressSeconds;
    State->Profile.MagnetizationLevel = R.MagnetizationLevel;
    State->Profile.PlasticDeformation=R.PlasticDeformation;
    State->Profile.ElectricalConductivity = R.ElectricalConductivity;
    State->bIsBurning = R.bIsBurning;
    State->RemainingFuelSeconds = R.RemainingFuelSeconds;
    State->FuelTotalSeconds = R.FuelTotalSeconds;
    auto RestoredProfile=Rune->GetProfile();
    RestoredProfile.Humidity=R.State.Humidity;
    Rune->SetProfile(RestoredProfile);
    if (!Rune->RestoreStoredCharge(R.State.StoredCharge)) return false;
    if(FTerraWorldFrame::Get(Body->GetWorld()))
        if(auto* Network=Body->GetWorld()->GetSubsystem<UEMNetworkSubsystem>())
        {
            if(!Network->RestoreInjection(Body,R.State.InjectionA,R.State.InjectionRemainingS,R.State.ContactWaitS)) return false;
            Network->RestoreNodeCharge(Body,R.State.NetworkChargeC);
        }
    Rune->SetMagicInjectionJBySource(R.State.InjectionJBySource);
    Rune->ApplyContactHeatDelta(State->Profile.Temperature_K - Rune->GetTemperature());
    if (R.Role == EZoneBodyRole::Chip) { Body->Tags.AddUnique(TEXT("SliceKerfChip")); Root->SetUseCCD(true); }
    if (!bStation) Body->Tags.AddUnique(TEXT("SliceConserveVolume"));
    // The local hull is unscaled. Recompute the presentation scale from
    // enthalpy exactly once instead of multiplying the saved slump twice.
    if (auto* Presentation = Body->FindComponentByClass<UMaterialStatePresentationComponent>())
        Presentation->RefreshState();
    if(bStation && !Root->IsSimulatingPhysics()) return true;
    Root->SetPhysicsLinearVelocity(R.LinearVelocityCmS, false);
    Root->SetPhysicsAngularVelocityInRadians(R.AngularVelocityRadS, false);
    if (R.bThermalTarget) { Body->Tags.AddUnique(TEXT("RuneWorldThermalTarget")); }
    if (R.bCatalogBody) { Body->Tags.AddUnique(TEXT("RuneCatalogBody")); }
    return bStation || SliceRouter::IsProcedural(Body);
}

bool ApplyStation(AActor* A,const FZoneBodyRecord& R)
{
    return A && R.Role==EZoneBodyRole::Source && ZoneValidateRecord(R,false) && ZoneRestoreApplyState(A,R,true,true);
}

bool Validate(const FZoneBodyRecord& R)
{
    return ZoneValidateRecord(R, false);
}

bool ValidateForest(const FZoneBodyRecord& R)
{
    if (R.Parts.IsEmpty() || R.Parts[0].MaterialId != R.MaterialId ||
        (R.Role != EZoneBodyRole::Side && R.Role != EZoneBodyRole::Source && R.Role != EZoneBodyRole::Chip))
        return false;
    if(!ZoneValidateRecord(R,true)) return false;
    // Use the same catalog as creation. Do not recalculate saved density or fill
    // from a crown's visual label, which would change the mass on reload.
    const auto IsWood=[](FName Id)
    {
        const auto* Data=UMaterialLabFixture::FindDataById(Id);
        return Data && Data->PhysicalType==EMaterialType::Wood;
    };
    for(int32 I=0;I<R.Parts.Num();++I)
    {
        const auto Id=R.Parts[I].MaterialId;
        if(!IsWood(Id)) return false;
        for(const auto& Entry:R.Fields[I].Entries)
            if(Entry.CatalogId!=Id && !IsWood(Entry.CatalogId)) return false;
    }
    return true;
}

static AActor* SpawnLocalCompound(UWorld* World, const FZoneBodyRecord& R)
{
    CompoundGeometry::FCompound Shape;
    if (!World || !ZoneRestoreBuildCompound(R, Shape)) return nullptr;
    AActor* A = MaterialLabSliceBody::SpawnCompoundPiece(World, Shape, R.InternalEnergyJ);
    if (!A) return nullptr;
    if (!ZoneRestoreApplyState(A, R, true))
    {
        A->Destroy();
        return nullptr;
    }
    A->Tags.Remove(TEXT("SliceConserveVolume"));
    if (R.Role == EZoneBodyRole::Source)
    {
        A->Tags.Remove(TEXT("MaterialLabSlicePiece"));
        A->Tags.Remove(TEXT("MaterialLabCompoundPiece"));
        A->Tags.AddUnique(TEXT("MaterialLabTree"));
    }
    if (R.Role == EZoneBodyRole::Chip) A->Tags.Remove(TEXT("MaterialLabCompoundPiece"));
    return A;
}

AActor* SpawnForest(UWorld* World, const FZoneBodyRecord& R)
{
    return ValidateForest(R) ? SpawnLocalCompound(World, R) : nullptr;
}

AActor* SpawnLogPiece(UWorld* World, const FZoneBodyRecord& R)
{
    if ((R.Role!=EZoneBodyRole::Side && R.Role!=EZoneBodyRole::Chip) ||
        R.Parts.IsEmpty() || !Validate(R)) return nullptr;
    AActor* A=SpawnLocalCompound(World,R);
    if(A) A->Tags.AddUnique(TEXT("SliceConserveVolume"));
    return A;
}

AActor* SpawnYard(UWorld* World, const FZoneBodyRecord& R)
{
    if (R.Role != EZoneBodyRole::Side || R.Parts.Num() != 1 || !Validate(R)) return nullptr;
    return SpawnLocalCompound(World, R);
}

bool ApplySavedBodies(UWorld* World, FName ZoneId)
{
    auto* Zones = World ? World->GetSubsystem<UZoneStateSubsystem>() : nullptr;
    if (!Zones || ZoneId.IsNone()) return false;
    if (Zones->IsSnapshotApplied(ZoneId)) return true;
    TMap<FName,AActor*> Present;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        const FName Id = ZoneBodyPersistence::FindBodyId(*It);
        if (It->IsHidden() || Id.IsNone()) continue;
        if (Present.Contains(Id) || Zones->IsBodyDestroyed(ZoneId,Id)) return false;
        Present.Add(Id,*It);
    }
    TArray<AActor*> Spawned;
    const auto Abort = [&Spawned]()
    {
        for (AActor* A : Spawned) { A->Destroy(); }
        return false;
    };
    TArray<FZoneBodyRecord> Records;
    if(!Zones->TryGetBodyRecords(ZoneId,Records)) return Abort();
    for (const auto& R : Records)
    {
        if (R.Role == EZoneBodyRole::Dust || R.Role == EZoneBodyRole::Tombstone ||
            Zones->IsBodyDestroyed(ZoneId,R.BodyId)) continue;
        if (R.Role == EZoneBodyRole::Source) continue;
        CompoundGeometry::FCompound Shape;
        if (Present.Contains(R.BodyId) || !ZoneRestoreBuildCompound(R, Shape)) return Abort();
        AActor* A = MaterialLabSliceBody::SpawnCompoundPiece(World, Shape, R.InternalEnergyJ);
        if (!A) return Abort();
        Spawned.Add(A);
        if (!ZoneRestoreApplyState(A,R)) return Abort();
        ZoneBodyPersistence::TagBodyId(A,R.BodyId);
        UE_LOG(LogTemp, Display, TEXT("AM02 restored %s mass=%.9g E=%.9g solid=%.6f"), *R.BodyId.ToString(),R.MassKg,R.InternalEnergyJ,R.SolidFraction);
    }
    for (const auto& R : Records)
        if (R.Role == EZoneBodyRole::Source && !Zones->IsBodyDestroyed(ZoneId,R.BodyId) &&
            (!Present.Contains(R.BodyId) || !ZoneRestoreApplyState(Present.FindChecked(R.BodyId),R))) return Abort();
    if (auto* F=FTerraWorldFrame::Get(World))
    {
        for(const auto& R:Records)
        {
            if(R.BodyId!=TEXT("TT4_Basalt") || R.Role!=EZoneBodyRole::Source) continue;
            AActor* A=Present.FindRef(R.BodyId);
            auto* M=A?A->FindComponentByClass<UMaterialStateComponent>():nullptr;
            F->bBasaltExact=M && M->Profile.MaterialName==R.MaterialId && M->GetMassKg()==R.MassKg &&
                M->Profile.InternalEnergy_J==R.InternalEnergyJ;
            if(!F->bBasaltExact) return Abort();
        }
    }
    Zones->MarkSnapshotApplied(ZoneId);
    return true;
}
}
