#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;

// GEN-1: deterministic heightfield chunk, pure core (no UObject, no world).
// Unity discipline: every file/helper in this zone carries the StTerrain prefix.
namespace StTerrain
{
    struct FZoneHeightCtx;

    struct FChunkParams
    {
        int32 Seed = 0;
        int32 Cells = 32;            // verts per axis = Cells + 1
        float CellSizeCm = 100.0f;
        float AmplitudeCm = 800.0f;
        FIntPoint Coord = FIntPoint(0, 0);
        // GEN-2g: optional zone-driven height source (metres at a world XY point).
        // nullptr keeps the GEN-1 noise path bit-for-bit; when set, vertex Z and
        // normal differences come from ZoneHeightM (m -> cm) and AmplitudeCm/Seed
        // no longer affect the surface.
        const FZoneHeightCtx* HeightCtx = nullptr;
    };

    struct FChunkMesh
    {
        TArray<FVector> Verts;
        TArray<int32> Tris;
        TArray<FVector> Normals;
    };

    // Water contract: descriptors only. No static proxy, no particle soup baked here.
    struct FWaterVolumeDescriptor
    {
        FBox2D BoundsCm;
        float SurfaceZCm = 0.0f;
    };

    // Normalized height field in [-1,1], a sum of 3 value-noise octaves on an
    // integer hash. Pure: no FMath::Rand, no global state. Continuous across
    // chunk borders because it samples WORLD coordinates only.
    float HeightCm(int32 Seed, float WorldXCm, float WorldYCm);

    // Deterministic vertex/triangle/normal order. Mesh Z is scaled by AmplitudeCm.
    FChunkMesh BuildChunkMesh(const FChunkParams& Params);

    // FNV-1a over the raw bytes of verts, tris and normals in fixed order.
    uint64 HashChunk(const FChunkMesh& Mesh);

    // Cell rows whose height sits below SeaLevelCm form contiguous XY rectangles
    // in world space. SurfaceZCm is SeaLevelCm for every descriptor.
    TArray<FWaterVolumeDescriptor> BuildWaterDescriptors(
        const FChunkParams& Params, const FChunkMesh& Mesh, float SeaLevelCm);

    // Applies the mesh to a procedural mesh component: section, then collision.
    void ApplyToProcMesh(UProceduralMeshComponent& ProcMesh, const FChunkMesh& Mesh);
}
