#include "Levels/SliceContinuation.h"
#include "Levels/MaterialLabFixture.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Data/MaterialData.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "CollisionShape.h"

namespace SliceContinuation
{
AActor* EjectChip(UWorld* World, FName Id, const SliceField::FMaterialField& Field,
    double EnergyJ, double Cell, const TArray<FVector>& Contour, FVector Normal,
    int32 Index, FRandomStream& Random)
{
    if (!World || Cell <= 0. || Contour.Num() < 3) { return nullptr; }
    const UMaterialData* Data = UMaterialLabFixture::FindDataById(Id);
    if (!Data) { return nullptr; }
    const bool bWood = Data->MaterialType == EMaterialType::Wood;
    const bool bMetal = Data->MaterialType == EMaterialType::Metal;
    // Shape changes only aspect ratio, never the canonical s^3 chip volume.
    // Tapered splinter / compressed flake / angular stone.
    auto Chip = CompoundGeometry::MakeFrustum(FVector::ZeroVector, FVector::UpVector,
        1.f, Random.FRandRange(.24f, .57f), bWood ? 5.f : 1.65f, bWood ? 4 : 5);
    for (FVector& V : Chip.V)
    {
        V.X += V.Z * .17;
        V.Y *= bMetal ? .32 : .73;
    }
    const FVector Origin = SliceGeometry::Centroid(Chip);
    const double Factor = Cell / FMath::Pow(SliceGeometry::Volume(Chip), 1. / 3.);
    FVector Center = FVector::ZeroVector;
    for (const FVector& V : Contour) { Center += V; }
    Center /= Contour.Num();
    double Radius = 0.;
    for (const FVector& V : Contour) { Radius = FMath::Max(Radius, FVector::Distance(V, Center)); }
    FVector T, B;
    Normal.Normalize();
    SliceField::CapBasis(Normal, T, B);
    double Bound = Cell;
    for (FVector& V : Chip.V)
    {
        V = (V - Origin) * Factor;
        Bound = FMath::Max(Bound, V.Size());
    }
    const double Base = Index * 2.39996323 + Random.FRandRange(-.16f, .16f);
    FVector Location, Out;
    bool bClear = false;
    for (int32 Attempt = 0; Attempt < 24; ++Attempt)
    {
        const double Angle = Base + Attempt * 2.39996323;
        Out = T * FMath::Cos(Angle) + B * FMath::Sin(Angle);
        Location = Center + Out * (Radius + Bound * (1.3 + Attempt / 6));
        // Also clear adjacent parts, previously spawned chips and real terrain.
        // No absolute Z clamp: a lake bed or hillside is not the world origin.
        if (!World->OverlapBlockingTestByChannel(Location, FQuat::Identity, ECC_Visibility,
            FCollisionShape::MakeSphere(static_cast<float>(Bound + .15))))
        {
            bClear = true;
            break;
        }
    }
    if (!bClear) { return nullptr; } // caller accounts for unsited mass as dust
    const FVector Along = FVector::CrossProduct(Normal, Out);
    for (FVector& V : Chip.V) { V = Out * V.X + Along * V.Y + Normal * V.Z; }
    AActor* Actor = MaterialLabSliceBody::SpawnPieceEx(World, Chip, Id, Field, EnergyJ, FTransform(Location), 0.f);
    if (Actor)
    {
        Actor->Tags.Add(TEXT("SliceKerfChip"));
        auto* Root = CastChecked<UPrimitiveComponent>(Actor->GetRootComponent());
        Root->SetUseCCD(true);
        Root->SetPhysicsLinearVelocity(Out * Random.FRandRange(120.f, 180.f) + FVector(0.,0.,200.));
        Root->SetPhysicsAngularVelocityInRadians(Along * Random.FRandRange(-9.f,9.f));
    }
    return Actor;
}
}
