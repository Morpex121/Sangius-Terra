#pragma once
#include "CoreMinimal.h"

class AStTerrainWorld;
class UInstancedStaticMeshComponent;

namespace StTerrainTreeAim
{
    inline FString Key(int32 Seed, FIntPoint Coord, const FVector& P)
    {
        // ISM stores float translations. Match the same representation before upload.
        return FString::Printf(TEXT("tree1/%d/%d/%d/%.6f/%.6f"),
            Seed, Coord.X, Coord.Y, double(float(P.X)), double(float(P.Y)));
    }

    struct FTarget
    {
        FString Id;
        FTransform Transform = FTransform::Identity;
        FVector Point = FVector::ZeroVector;
        // Only valid for the current ISM revision. Resolve again after streaming.
        TWeakObjectPtr<UInstancedStaticMeshComponent> Component;
        int32 Index = INDEX_NONE;
    };

    // End must already be clipped against solid obstacles.
    bool Trace(const AStTerrainWorld& Terrain, const FVector& Start, const FVector& End, FTarget& Out);
}
