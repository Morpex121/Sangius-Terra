#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "PhysicsEngine/AggregateGeom.h"

namespace RuneHybridVoxelSource
{
constexpr int32 MaxCells = 256;
constexpr int32 MaxPlanes = 32;
enum class EFailure : uint8 { None, InvalidInput, Capacity, Geometry, NoSplit };

struct GAME_API FCell
{
    FIntVector Index = FIntVector::ZeroValue;
    FName Material;
    UE::Geometry::FDynamicMesh3 Solid;
};

struct GAME_API FRegion
{
    TArray<FCell> Cells;
    TArray<FPlane4d> Boundaries;
    FVector3d GridOrigin = FVector3d::ZeroVector;
    double CellSizeCm = 0;
};

struct GAME_API FPartition
{
    FRegion Negative;
    FRegion Positive;
};

GAME_API bool Create(const TArray<FIntVector>& Occupied, const TArray<FName>& Materials,
    double CellSizeCm, const FVector3d& GridOrigin, FRegion& Out, EFailure& Failure);
GAME_API bool Partition(const FRegion& Source, const FVector3d& Origin, const FVector3d& UnitNormal,
    FPartition& Out, EFailure& Failure);
GAME_API bool ExtractComponents(const FRegion& Source, TArray<FRegion>& Out, EFailure& Failure);
GAME_API bool BuildCompound(const FRegion& Source, UE::Geometry::FDynamicMesh3& Surface,
    FKAggregateGeom& Collision, EFailure& Failure);
GAME_API int32 CountComponents(const FRegion& Source);
GAME_API double VolumeCm3(const FRegion& Source, FName Material = NAME_None);
}
