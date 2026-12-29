#include "Levels/ZoneBodyPersistence.h"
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

static bool SnapshotBody(AActor* Actor, FName BodyId, FZoneBodyRecord& Out)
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
    Out.InternalEnergyJ = State->Profile.InternalEnergy_J;
    Out.SolidFraction = State->Profile.SolidFraction;
    Out.State.StoredCharge = Rune ? Rune->GetStoredCharge() : 0.f;
    Out.State.TemperatureK = State->Profile.Temperature_K;
    Out.State.SurfaceTemperatureK = State->SurfaceTemperatureK;
    Out.State.CoreTemperatureK = State->CoreTemperatureK;
    Out.OxidationLevel = State->Profile.OxidationLevel;
    Out.MagnetizationLevel = State->Profile.MagnetizationLevel;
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
    return Rune && !Out.Parts.IsEmpty();
}

static bool ZoneCopperId(FName Id)
{
    return Id == TEXT("TT5_Copper") || Id.ToString().StartsWith(TEXT("TT5_Copper."));
}

bool Collect(UWorld* World, TArray<FZoneBodyRecord>& Out, AActor* Exclude)
{
    auto* Zones = World->GetSubsystem<UZoneStateSubsystem>();
    if (!Zones) { return false; }
    const FName Zone = Zones->ResolveZoneId();
    TMap<FName, FZoneBodyRecord> Previous;
    for (const auto& Old : Zones->GetBodyRecords(Zone))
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
        if (!ZoneCopperId(Id)) { continue; }
        if (Seen.Contains(Id) || Zones->IsBodyDestroyed(Zone, Id)) { return false; }
        Seen.Add(Id);
        FZoneBodyRecord R;
        if (!SnapshotBody(*It, Id, R)) { return false; }
        if (const auto* Old = Previous.Find(Id))
        {
            R.ParentId = Old->ParentId;
            R.Role = Old->Role;
            R.CutOrdinal = Old->CutOrdinal;
            Previous.Remove(Id);
        }
        else if (Id != TEXT("TT5_Copper")) { return false; }
        Out.Add(MoveTemp(R));
    }
    // Hidden or missing siblings cannot be silently replaced by stale snapshots.
    return Previous.IsEmpty();
}

bool CommitCut(AActor* Parent, const TArray<AActor*>& Pieces, const MaterialLabSliceBody::FSliceCutLedger& L)
{
    const FName Id = FindBodyId(Parent);
    if (!ZoneCopperId(Id)) { return true; }
    auto* Zones = Parent->GetWorld()->GetSubsystem<UZoneStateSubsystem>();
    auto* State = Parent->FindComponentByClass<UMaterialStateComponent>();
    if (!Zones || !State || Pieces.Num() != 2 + L.ChipCount || L.MDustKg < 0 ||
        Id.ToString().Len() > NAME_SIZE - 32) { return false; }
    const FName Zone = Zones->ResolveZoneId();
    if (Zones->IsBodyDestroyed(Zone, Id)) { return false; }
    TArray<FZoneBodyRecord> Packet;
    FZoneBodyRecord Tomb;
    Tomb.Role = EZoneBodyRole::Tombstone;
    Tomb.BodyId = Id;
    Tomb.MaterialId = State->Profile.MaterialName;
    for (const auto& Old : Zones->GetBodyRecords(Zone))
        if (Old.BodyId == Id) { Tomb.ParentId = Old.ParentId; Tomb.CutOrdinal = Old.CutOrdinal; }
    Packet.Add(Tomb);
    int32 Sides = 0, Chips = 0;
    double Mass = 0., Energy = 0.;
    const FString Prefix = Id.ToString() + TEXT(".c1.");
    for (AActor* Piece : Pieces)
    {
        if (!IsValid(Piece) || !FindBodyId(Piece).IsNone()) { return false; }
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
    if (const auto* Physics = Parent->FindComponentByClass<URunePhysicsComponent>())
        Dust.State.StoredCharge = Physics->GetStoredCharge() * (L.MDustKg / L.MSrcKg);
    const double M = State->GetMassKg(), E = State->Profile.InternalEnergy_J;
    if (Sides != 2 || Chips != L.ChipCount || FMath::Abs(L.MSrcKg-M) > M*1.e-6 ||
        FMath::Abs(Mass+Dust.MassKg-M) > M*1.e-6 ||
        FMath::Abs(Energy+Dust.InternalEnergyJ-E) > FMath::Abs(E)*1.e-4)
    {
        UE_LOG(LogTemp, Warning, TEXT("AM02 rejected cut m=%g children=%g dust=%g E=%g childrenE=%g dustE=%g"), M,Mass,Dust.MassKg,E,Energy,Dust.InternalEnergyJ);
        return false;
    }
    Packet.Add(Dust);
    if (!Collect(Parent->GetWorld(), Packet, Parent) || !Zones->PublishCut(Zone, Packet)) { return false; }
    for (int32 I=0; I<Pieces.Num(); ++I) { TagBodyId(Pieces[I], Packet[I+1].BodyId); }
    UE_LOG(LogTemp, Display, TEXT("AM02 cut %s m=%.9g E=%.9g children=%d dust=%.9g dustJ=%.9g dirty=%d"),
        *Id.ToString(), M,E,Pieces.Num(),Dust.MassKg,Dust.InternalEnergyJ,Zones->IsDirty(Zone));
    return true;
}
}
