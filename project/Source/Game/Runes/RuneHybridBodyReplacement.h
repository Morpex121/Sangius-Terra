#pragma once

#include "CoreMinimal.h"
#include "RuneHybridPlaneCut.h"
#include "PhysicsEngine/AggregateGeom.h"

class UDynamicMeshComponent;

namespace RuneHybridBodyReplacement
{
enum class EFailure : uint8 { None, InvalidParent, InvalidPartition, CollisionNotReady };

struct FPart
{
    UE::Geometry::FDynamicMesh3 Surface;
    FKAggregateGeom Collision;
    double MassFraction = 0;
};
GAME_API bool ReplaceCompound(UDynamicMeshComponent& Parent, TArray<FPart>&& Parts,
    TArray<UDynamicMeshComponent*>& OutChildren, EFailure& Failure);

GAME_API bool ReplaceConvex(UDynamicMeshComponent& Parent, RuneHybridPlaneCut::FResult&& Parts,
    double NegativeMassFraction, TArray<UDynamicMeshComponent*>& OutChildren, EFailure& Failure);
}
