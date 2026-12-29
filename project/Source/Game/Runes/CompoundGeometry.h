#pragma once

#include "CoreMinimal.h"
#include "Runes/SliceGeometry.h"
#include "Runes/SliceField.h"

// COMPOUND-1: a body is a compound of <=16 convex parts, one material per part.
// A plane cuts only the parts it crosses; the others go whole to their side.
// One cut yields <=2 actors (one per non-empty side), never one per part.
// Pure math + geometry: no UObject, no physics, no render.
namespace CompoundGeometry
{
constexpr int32 MaxParts = 16;
constexpr int32 CrownClusters = 6;
constexpr int32 MaxVerticesPerPart = 64;

struct FCompoundPart
{
    SliceGeometry::FConvexPoly Poly; // in the frame of the owning body
    FName MaterialId;
    FTransform LocalXf; // identity unless the caller rebases the part
    double FillFraction = 1.0; // 1 = solid; sparse media (crown) < 1: m_part = rho * V * fill
};

constexpr double CrownFillFraction = 0.03;

struct FCompound
{
    TArray<FCompoundPart> Parts;
    // Mass integrator per part. Empty = no mass (MassKg returns 0).
    TArray<SliceField::FMaterialField> Fields;
};

GAME_API SliceGeometry::FConvexPoly MakeFrustum(FVector Base, FVector Axis, float RadiusBaseCm,
    float RadiusTopCm, float HeightCm, int32 Sides = 16);
GAME_API SliceGeometry::FConvexPoly MakeEllipsoid(FVector Center, FVector RadiiCm,
    int32 Longitudes = 10, int32 Latitudes = 2);

// Trunk cylinder (bark) + CrownClusters crown ellipsoids (foliage) + 6 branch frustums.
// Part order: trunk, crown clusters, branches.
// Base = bottom centre of the trunk. Fields are left empty (caller fills).
GAME_API FCompound MakeTreeCompound(FVector Base, float HeightCm, FName WoodId, FName CrownId);

// Sides follow SliceGeometry::ClipByPlane: OutA = {d <= -kerf/2}, OutB = {d >= +kerf/2}.
// A part that does not cross the kerf goes whole to its side. A crossing part is
// clipped; its cap polygon is appended to OutCaps with its source index in OutCapPartIndex.
// Returns false when neither side has a part.
GAME_API bool ClipCompoundByPlane(const FCompound& Src, FVector P, FVector N, float KerfCm,
    FCompound& OutA, FCompound& OutB, TArray<TArray<FVector>>& OutCaps,
    TArray<int32>& OutCapPartIndex);

GAME_API double MassKg(const FCompound& C);
GAME_API FVector MassCentroid(const FCompound& C); // mass-weighted, kg*cm / kg
GAME_API double HeatCapacity(const FCompound& C);  // sum m_i * cp_i, J/K
GAME_API bool IsBounded(const FCompound& C);       // 1..MaxParts parts, each watertight
}
