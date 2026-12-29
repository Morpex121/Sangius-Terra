#pragma once

#include "CoreMinimal.h"

// SLICE-1: pure deterministic plane-cut math. No UObject, no physics, no render.
// Geometry in cm; Volume() in cm^3. Composition arrives from outside as data.
namespace SliceGeometry
{
struct FConvexPoly
{
    TArray<FVector> V;
    TArray<int32> I;
    TArray<uint8> TriSlot; // per triangle: 0 = surface, 1 = cut cap
};

struct FCompositionEntry
{
    FName CatalogId;
    float Fraction = 0.f;
    float Rho = 0.f; // kg/m^3
    float Cp = 0.f;  // J/(kg*K)
    float L = 0.f;   // J/kg latent heat of fusion
};

struct FCapCell
{
    FIntPoint Cell;
    int32 EntryIndex = 0;
};

struct FCapRect
{
    FIntPoint Min;
    FIntPoint Max; // inclusive
    int32 EntryIndex = 0;
};

constexpr double PlaneEpsCm = 1e-3;

GAME_API bool ClipByPlane(const FConvexPoly& Src, FVector P, FVector N, float KerfCm,
    FConvexPoly& OutA, FConvexPoly& OutB, TArray<FVector>& OutCapPolygon);
GAME_API double Volume(const FConvexPoly& Poly);
GAME_API FVector Centroid(const FConvexPoly& Poly);
GAME_API double SurfaceArea(const FConvexPoly& Poly);
GAME_API double ProjectedArea(const FConvexPoly& Poly, FVector N);
GAME_API bool IsWatertight(const FConvexPoly& Poly);

GAME_API int32 MakeSeed(FName MaterialId, FVector P, FVector N, float R, int32 CutIndex);
GAME_API float CellSizeCm(float R);
GAME_API TArray<FCapCell> RasterizeCap(const TArray<FVector>& CapPolygon, FVector P, FVector N,
    float s, int32 Seed, const TArray<FCompositionEntry>& Comp, int32 MaxCells = 512);
GAME_API TArray<FCapRect> GreedyMerge(const TArray<FCapCell>& Cells);
GAME_API int32 KerfChipCount(double CutAreaCm2, float s);
GAME_API void NormalizeComposition(TArray<FCompositionEntry>& Comp); // <=4 entries, sum f = 1
GAME_API double EffRho(const TArray<FCompositionEntry>& Comp);
GAME_API double EffCp(const TArray<FCompositionEntry>& Comp);
}