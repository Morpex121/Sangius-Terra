#pragma once

#include "DynamicMesh/DynamicMesh3.h"

namespace RuneHybridPlaneCut
{
constexpr int32 MaxInputTriangles = 16384;
constexpr int32 MaxOutputTriangles = 32768;
enum class EFailure : uint8 { None, InvalidInput, Capacity, OpenInput, NoSplit, CutFailed, OpenOutput };

struct GAME_API FResult
{
    UE::Geometry::FDynamicMesh3 Negative;
    UE::Geometry::FDynamicMesh3 Positive;
};

GAME_API bool Stage(const UE::Geometry::FDynamicMesh3& Source, const FVector3d& Origin,
    const FVector3d& UnitNormal, double PlaneToleranceCm, FResult& Out, EFailure& Failure);
}
