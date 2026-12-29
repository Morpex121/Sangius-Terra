#include "Levels/SliceContinuation.h"
#include "Levels/SliceHullCleanup.h"
#include "Levels/ZoneBodyPersistence.h"
#include "World/TerraWorldFrame.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/SliceRouter.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"

namespace SliceContinuation
{
void RegisterSide(AActor* Actor, const CompoundGeometry::FCompound& WorldShape)
{
    CompoundGeometry::FCompound Local = WorldShape;
    const FVector Origin = Actor->GetActorLocation();
    for (auto& Part : Local.Parts)
    {
        for (FVector& V : Part.Poly.V) { V -= Origin; }
    }
    for (auto& Field : Local.Fields) { Field.Origin -= Origin; }
    SliceRouter::RegisterCompound(Actor, Local);
}

void RegisterSolid(AActor* Actor, const SliceGeometry::FConvexPoly& Local, FName Id,
    const SliceField::FMaterialField& Field, FVector FieldOffset)
{
    CompoundGeometry::FCompound C;
    auto& Part = C.Parts.AddDefaulted_GetRef();
    Part.MaterialId = Id;
    Part.Poly = Local;
    C.Fields.Add(Field);
    C.Fields[0].Origin -= FieldOffset;
    SliceRouter::RegisterCompound(Actor, C);
}

void StripEmptyParts(CompoundGeometry::FCompound& Shape)
{
    // Grazing clips carry the intact part on one side and an empty sentinel
    // on the other. Preserve the correspondence between parts and fields.
    for (int32 I = Shape.Parts.Num() - 1; I >= 0; --I)
    {
        if (Shape.Parts[I].Poly.I.IsEmpty())
        {
            Shape.Parts.RemoveAt(I);
            Shape.Fields.RemoveAt(I);
        }
        else
        {
            auto& Poly = Shape.Parts[I].Poly;
            const int32 Before = Poly.V.Num();
            if (CompactClippedHull(Poly))
            {
                UE_LOG(LogTemp, Display, TEXT("SLICE-HULL part=%d vertices=%d -> %d"), I, Before, Poly.V.Num());
            }
        }
    }
}

bool CanCook(const CompoundGeometry::FCompound& Shape)
{
    if (Shape.Fields.Num() != Shape.Parts.Num() || !CompoundGeometry::IsBounded(Shape)) { return false; }
    for (const auto& Part : Shape.Parts)
    {
        if (Part.Poly.V.Num() > CompoundGeometry::MaxVerticesPerPart)
        {
            UE_LOG(LogTemp, Display, TEXT("SLICE-HULL refused vertices=%d"), Part.Poly.V.Num());
            return false;
        }
    }
    return true;
}

void Transfer(AActor* Parent, AActor* Child)
{
    if (Parent->ActorHasTag(TEXT("PlayableSliceLog")) || Parent->ActorHasTag(TEXT("PlayableLogPiece")))
    {
        Child->Tags.AddUnique(TEXT("PlayableLogPiece"));
        Child->Tags.AddUnique(TEXT("SliceConserveVolume"));
    }
    if (Parent->ActorHasTag(TEXT("ForestBody")))
    {
        Child->Tags.AddUnique(TEXT("ForestBody"));
        Child->Tags.AddUnique(TEXT("SliceConserveVolume"));
        for (const FName& Tag : Parent->Tags)
        {
            if (Tag.ToString().StartsWith(TEXT("tree1/"))) Child->Tags.AddUnique(Tag);
        }
    }
    // Preserve the parent's area-heat eligibility across cuts and impacts.
    // Never copy TerraTarget: it identifies the six original fixtures only.
    static const FName ThermalTag(TEXT("RuneWorldThermalTarget"));
    if (Parent->ActorHasTag(ThermalTag)) { Child->Tags.AddUnique(ThermalTag); }
    static const FName CatalogTag(TEXT("RuneCatalogBody"));
    if (Parent->ActorHasTag(CatalogTag)) { Child->Tags.AddUnique(CatalogTag); }
    auto* From = Parent->FindComponentByClass<UMaterialStateComponent>();
    auto* To = Child->FindComponentByClass<UMaterialStateComponent>();
    if (!From || !To || From->GetMassKg() <= 0.f) { return; }
    const float Share = To->GetMassKg() / From->GetMassKg();
    To->JouleCarryJ=From->JouleCarryJ*double(To->GetMassKg())/From->GetMassKg();
    // Keep the part's own catalog profile. Only carry intensive state and
    // its allocated energy; copying the full source joules would multiply it.
    auto* Piece = Child->FindComponentByClass<USlicePieceComponent>();
    if (From->Profile.InternalEnergy_J > 0.f)
    {
        To->Profile.InternalEnergy_J = Piece ? static_cast<float>(Piece->EnergyJ)
            : Share * From->Profile.InternalEnergy_J;
        To->ApplyHeatEnergy(0.f);
    }
    else
    {
        To->ApplyHeat(From->Profile.Temperature_K - To->Profile.Temperature_K);
    }
    // Chemistry belongs to the material, not the actor. A crown fragment
    // must not acquire the trunk's conductivity or oxidation history.
    if (To->Profile.MaterialName == From->Profile.MaterialName)
    {
        To->Profile.OxidationLevel = From->Profile.OxidationLevel;
        // Exposure time and conversion fraction are intensive, unlike heat in J.
        To->Profile.ContactReactionProgress = From->Profile.ContactReactionProgress;
        To->Profile.TransformProgressSeconds = From->Profile.TransformProgressSeconds;
        To->Profile.ElectricalConductivity = From->Profile.ElectricalConductivity;
        To->Profile.MagnetizationLevel = From->Profile.MagnetizationLevel;
        To->Profile.PlasticDeformation=From->Profile.PlasticDeformation;
    }
    To->bThermalNodesInitialized = From->bThermalNodesInitialized;
    To->SurfaceTemperatureK = From->SurfaceTemperatureK;
    To->CoreTemperatureK = From->CoreTemperatureK;
    To->AmbientTemperatureK = From->AmbientTemperatureK;
    if (To->bThermalNodesInitialized) { To->EvaluateThermalShock(); }
    To->bIsBurning = From->bIsBurning;
    To->RemainingFuelSeconds = From->RemainingFuelSeconds;
    To->FuelTotalSeconds = From->FuelTotalSeconds;
    auto* Src = Parent->FindComponentByClass<URunePhysicsComponent>();
    auto* Dst = Child->FindComponentByClass<URunePhysicsComponent>();
    if (Src && Dst)
    {
        Dst->RestoreClockRates(Src->GetStellarField().TimeRate,Parent->CustomTimeDilation);
        if(FTerraWorldFrame::Get(Parent->GetWorld())) Dst->InheritPriority(*Src);
        auto ChildProfile=Dst->GetProfile();
        ChildProfile.Humidity=Src->GetProfile().Humidity;
        Dst->SetProfile(ChildProfile);
        Dst->ApplyContactHeatDelta(To->Profile.Temperature_K - Dst->GetTemperature());
        Dst->RestoreStoredCharge(Share * Src->GetStoredCharge());
    }
    auto* Root = Cast<UPrimitiveComponent>(Parent->GetRootComponent());
    auto* Body = Cast<UPrimitiveComponent>(Child->GetRootComponent());
    if (Root && Body && Root->IsSimulatingPhysics() && Body->IsSimulatingPhysics())
    {
        // Add to the kerf impulse, never overwrite it.
        Body->SetPhysicsLinearVelocity(Root->GetPhysicsLinearVelocityAtPoint(Body->GetCenterOfMass()), true);
        Body->SetPhysicsAngularVelocityInRadians(Root->GetPhysicsAngularVelocityInRadians(), true);
    }
}

bool BreakAtImpact(AActor* Parent, CompoundGeometry::FCompound Shape, FVector Normal)
{
    // Own a copy: spawning children can grow and relocate the registry.
    UWorld* World = Parent->GetWorld();
    auto* State = Parent->FindComponentByClass<UMaterialStateComponent>();
    if (!World || !State || !CanCook(Shape)) { return false; }
    const FTransform Xf = Parent->GetActorTransform();
    if (!Xf.GetScale3D().Equals(FVector::OneVector)) { return false; }
    Normal = Xf.InverseTransformVectorNoScale(Normal).GetSafeNormal();
    if (Normal.IsNearlyZero()) { return false; }

    // Impact is a crack, not a cut: zero kerf and no sawdust. The contact
    // itself is on the outside, so split through the dominant solid part.
    double Largest = 0.;
    FVector Center = FVector::ZeroVector;
    for (const auto& Part : Shape.Parts)
    {
        const double Volume = SliceGeometry::Volume(Part.Poly) * Part.FillFraction;
        if (Volume > Largest) { Largest = Volume; Center = SliceGeometry::Centroid(Part.Poly); }
    }
    CompoundGeometry::FCompound Sides[2];
    TArray<TArray<FVector>> Caps;
    TArray<int32> CapParts;
    if (!CompoundGeometry::ClipCompoundByPlane(Shape, Center, Normal, 0.f,
        Sides[0], Sides[1], Caps, CapParts) || Caps.IsEmpty()) { return false; }

    double Mass[2] = {}, Heat[2] = {};
    for (int32 K = 0; K < 2; ++K)
    {
        auto& Side = Sides[K];
        StripEmptyParts(Side);
        if (!CanCook(Side)) { return false; }
        for (int32 I = 0; I < Side.Parts.Num(); ++I)
        {
            auto& Part = Side.Parts[I];
            auto& Field = Side.Fields[I];
            if (Field.Entries.Num() == 1)
            {
                const double M = SliceGeometry::Volume(Part.Poly) * 1.e-6 *
                    Part.FillFraction * Field.Entries[0].Rho;
                Mass[K] += M;
                Heat[K] += M * Field.Entries[0].Cp;
            }
            else
            {
                SliceField::FMassProps Props;
                if (!SliceField::ComputeMassProps(Part.Poly, Field, Props)) { return false; }
                Mass[K] += Props.MassKg * Part.FillFraction;
                Heat[K] += Props.MassKg * Part.FillFraction * Props.CpEff;
            }
            for (FVector& V : Part.Poly.V) { V = Xf.TransformPosition(V); }
            Field.Origin = Xf.TransformPosition(Field.Origin);
            Field.Axis = Xf.TransformVectorNoScale(Field.Axis);
        }
    }
    const double Original = State->GetMassKg();
    if (Mass[0] <= 0. || Mass[1] <= 0. || Heat[0] + Heat[1] <= 0. ||
        FMath::Abs(Mass[0] + Mass[1] - Original) > Original * 1.e-6) { return false; }

    AActor* Spawned[2] = {};
    for (int32 K = 0; K < 2; ++K)
    {
        const double Energy = State->Profile.InternalEnergy_J * Heat[K] / (Heat[0] + Heat[1]);
        AActor* Child = MaterialLabSliceBody::SpawnCompoundPiece(World, Sides[K], Energy);
        Spawned[K] = Child;
        if (!Child || !CastChecked<UPrimitiveComponent>(Child->GetRootComponent())->IsSimulatingPhysics())
        {
            for (AActor* A : Spawned) { if (A) { A->Destroy(); } }
            return false;
        }
        Child->Tags.Remove(TEXT("MaterialLabSlicePiece"));
        Child->Tags.Add(TEXT("SliceImpactPiece"));
        Transfer(Parent, Child);
    }
    // Chaos has already applied the collision impulse. A crack supplies no extra work.
    const bool Shared=FTerraWorldFrame::Get(World)!=nullptr;
    MaterialLabSliceBody::FSliceCutLedger Impact;
    Impact.MSrcKg=Original;
    Impact.MSumKg=Impact.MPiecesKg=Mass[0]+Mass[1];
    Impact.ESrcJ=Impact.EPiecesJ=State->Profile.InternalEnergy_J;
    Impact.CutLimitJ=Shared?0.:-1.;
    Impact.bImpact=true;
    if(!BalanceMotion(Parent,MakeArrayView(Spawned),0.,&Impact.KineticBeforeJ,
                      &Impact.KineticAfterJ,Impact.CutLimitJ) ||
       (Shared && !ZoneBodyPersistence::CommitCut(Parent,{Spawned[0],Spawned[1]},Impact)))
    {
        for(auto* Child:Spawned) Child->Destroy();
        return false;
    }
    UE_LOG(LogTemp, Display, TEXT("SLICE-IMPACT %s -> %s + %s mass=%.6f -> %.6f + %.6f kerf=0"),
        *Parent->GetName(), *Spawned[0]->GetName(), *Spawned[1]->GetName(), Original, Mass[0], Mass[1]);
    return true;
}
}
