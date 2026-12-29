#pragma once

#include "CoreMinimal.h"

namespace RuneVoxelFracture
{
constexpr int32 MaxAxis = 64;
constexpr int32 MaxCells = 262144;

struct FGrid
{
 FIntVector Size = FIntVector::ZeroValue;
 TArray<uint8> Occupancy;
 TArray<uint8> InteriorFaces;
 bool Initialize(const FIntVector& Dimensions);
 int32 Index(int32 X, int32 Y, int32 Z) const;
 bool IsOccupied(int32 X, int32 Y, int32 Z) const;
 int32 OccupiedCount() const;
 int32 InteriorAxis = INDEX_NONE;
 int32 InteriorBoundary = INDEX_NONE;
};

struct FQuad
{
 FVector Origin = FVector::ZeroVector;
 FVector U = FVector::ZeroVector;
 FVector V = FVector::ZeroVector;
 FVector Normal = FVector::ZeroVector;
 uint8 Material = 0;
};

bool BuildExposedGreedyQuads(const FGrid& Grid, TArray<FQuad>& OutQuads);
bool RemovePlane(FGrid& Grid, const FIntVector& NormalAxis, int32 Plane);
void FindConnectedComponents(const FGrid& Grid, TArray<TArray<int32>>& OutComponents);
bool SplitByPlane(const FGrid& Source, int32 Axis, int32 Plane, FGrid& Negative, FGrid& Positive);
bool BuildComponentGrid(const FGrid& Source, const TArray<int32>& Cells, FGrid& OutGrid, FIntVector& OutMinCell);
FVector ComponentCenterOfMassCm(const FGrid& Source, const TArray<int32>& Cells, const FVector& OriginCm, const FVector& CellSizeCm);
}
