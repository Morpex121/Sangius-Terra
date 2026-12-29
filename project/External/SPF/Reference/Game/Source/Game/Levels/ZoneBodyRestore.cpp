#include "Levels/ZoneBodyRestore.h"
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

bool Validate(const FZoneBodyRecord& R)
{
    if (R.BodyId.IsNone() || R.MaterialId.IsNone() || !FMath::IsFinite(R.MassKg) || R.MassKg < 0 ||
        !FMath::IsFinite(R.InternalEnergyJ) || R.InternalEnergyJ < 0 || !FMath::IsFinite(R.State.StoredCharge) ||
        !R.WorldXf.IsValid() || R.LinearVelocityCmS.ContainsNaN() || R.AngularVelocityRadS.ContainsNaN())
        return false;
    if (R.Role == EZoneBodyRole::Tombstone || R.Role == EZoneBodyRole::Dust)
        return R.Parts.IsEmpty() && R.Fields.IsEmpty();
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
            P.MaterialId != R.MaterialId || !(P.FillFraction>0 && P.FillFraction<=1) ||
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

static bool ZoneRestoreApplyState(AActor* Body, const FZoneBodyRecord& R)
{
    auto* State = Body->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Body->FindComponentByClass<URunePhysicsComponent>();
    auto* Root = Cast<UPrimitiveComponent>(Body->GetRootComponent());
    if (!State || !Rune || !Root || !Root->IsSimulatingPhysics() || State->Profile.MaterialName != R.MaterialId)
        return false;
    Root->SetWorldLocationAndRotation(R.WorldXf.GetLocation(), R.WorldXf.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
    State->Profile.Temperature_K = R.State.TemperatureK;
    // 3. mass (overwrite the bounds-derived AttachBody value)
    State->MassKg = static_cast<float>(R.MassKg);
    Root->SetMassOverrideInKg(NAME_None, static_cast<float>(R.MassKg), true);
    // 4. energy is the source of truth; re-derive T/Phase/SolidFraction (A7)
    State->Profile.InternalEnergy_J = static_cast<float>(R.InternalEnergyJ);
    State->ApplyHeatEnergy(0.f);
    // 5. thermal nodes
    State->SurfaceTemperatureK = R.State.SurfaceTemperatureK;
    State->CoreTemperatureK = R.State.CoreTemperatureK;
    State->AmbientTemperatureK = R.AmbientK;
    State->bThermalNodesInitialized = R.bNodesInitialized;
    if (R.bNodesInitialized) { State->EvaluateThermalShock(); }
    State->Profile.OxidationLevel = R.OxidationLevel;
    State->Profile.MagnetizationLevel = R.MagnetizationLevel;
    State->Profile.ElectricalConductivity = R.ElectricalConductivity;
    State->bIsBurning = R.bIsBurning;
    State->RemainingFuelSeconds = R.RemainingFuelSeconds;
    State->FuelTotalSeconds = R.FuelTotalSeconds;
    Rune->ApplyContactChargeDelta(R.State.StoredCharge - Rune->GetStoredCharge());
    Rune->ApplyContactHeatDelta(State->Profile.Temperature_K - Rune->GetTemperature());
    if (R.Role == EZoneBodyRole::Chip) { Body->Tags.AddUnique(TEXT("SliceKerfChip")); Root->SetUseCCD(true); }
    Body->Tags.AddUnique(TEXT("SliceConserveVolume"));
    // The local hull is unscaled. Recompute the presentation scale from
    // enthalpy exactly once instead of multiplying the saved slump twice.
    if (auto* Presentation = Body->FindComponentByClass<UMaterialStatePresentationComponent>())
        Presentation->RefreshState();
    Root->SetPhysicsLinearVelocity(R.LinearVelocityCmS, false);
    Root->SetPhysicsAngularVelocityInRadians(R.AngularVelocityRadS, false);
    if (R.bThermalTarget) { Body->Tags.AddUnique(TEXT("RuneWorldThermalTarget")); }
    if (R.bCatalogBody) { Body->Tags.AddUnique(TEXT("RuneCatalogBody")); }
    return SliceRouter::IsProcedural(Body);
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
    const auto Records = Zones->GetBodyRecords(ZoneId);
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
        A->Tags.AddUnique(FName(*(FString(TEXT("ZBID:"))+R.BodyId.ToString())));
        UE_LOG(LogTemp, Display, TEXT("AM02 restored %s mass=%.9g E=%.9g solid=%.6f"), *R.BodyId.ToString(),R.MassKg,R.InternalEnergyJ,R.SolidFraction);
    }
    for (const auto& R : Records)
        if (R.Role == EZoneBodyRole::Source && !Zones->IsBodyDestroyed(ZoneId,R.BodyId) &&
            (!Present.Contains(R.BodyId) || !ZoneRestoreApplyState(Present.FindChecked(R.BodyId),R))) return Abort();
    Zones->MarkSnapshotApplied(ZoneId);
    return true;
}
}
