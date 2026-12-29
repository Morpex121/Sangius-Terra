#pragma once

#include "CoreMinimal.h"

// GEN-2n: procedural low-poly style meshes for the ISM scenery layers.
// Pure core: no UObject, no world, no assets; fully deterministic in Seed.
// Unity discipline: every helper/type carries the StTerrainStyle / StTerrain prefix.
namespace StTerrain
{
    struct FStyleMesh
    {
        TArray<FVector3f> Verts;
        TArray<int32> Tris;
        TArray<FVector3f> Normals;
        TArray<FVector2f> UV;
    };

    // LOD0: trunk prism + convex canopy clusters (soft per-cluster normals).
    // LOD1: coarse trunk + fewer clusters. LOD2: 4-vert billboard quad.
    // Verts: LOD0 <= 300, LOD1 <= 80, LOD2 == 4.
    FStyleMesh BuildStyleTree(int32 Seed, int32 Lod);

    // LOD0: bent blade ribbons (5-6 blades, <= 30 verts), up-facing normals.
    // LOD1: two crossed quads (8 verts). Lod is clamped to [0, 1].
    FStyleMesh BuildStyleGrassClump(int32 Seed, int32 Lod);

    // FNV-1a over counts + raw vert/tri/normal/uv bytes in fixed order.
    uint64 HashStyleMesh(const FStyleMesh& Mesh);
}
