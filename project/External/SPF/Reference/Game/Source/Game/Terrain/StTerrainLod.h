#pragma once

#include "CoreMinimal.h"
#include "Terrain/StTerrainChunk.h"

// GEN-2b: chunked LOD ring selection + border stitching. Pure core, no UObject.
// Unity discipline: every file/helper in this zone carries the StTerrain prefix.
namespace StTerrain
{
    // World = a disc of 512 m radius plus 16 m slack; chunk = 32 m (3200 cm) in every ring.
    // The ring comes from the chunk anchor point (Coord * 32 m) to the world centre.
    enum class ELodRing : uint8
    {
        Near = 0,
        Mid = 1,
        Far = 2,
        Outside = 3
    };

    struct FLodStats
    {
        int32 NearChunks = 0;
        int32 MidChunks = 0;
        int32 FarChunks = 0;
        int32 CollisionChunks = 0;
        int32 TotalVerts = 0;
    };

    ELodRing ClassifyChunk(FIntPoint Coord);

    // GEN-2k: the disc boundary stays anchored at (0,0); the ring comes from the
    // distance between the chunk anchor (Coord * 32 m) and a moving focus.
    // Focus (0,0) reproduces the GEN-2b classification bit-for-bit.
    ELodRing ClassifyChunk(FIntPoint Coord, FVector2D FocusM);

    // Near: 16 cells x 200 cm; Mid: 8 x 400; Far: 4 x 800 (all 3200 cm wide).
    // HeightCtx (GEN-2g) is threaded into FChunkParams; nullptr = GEN-1 noise.
    FChunkParams MakeLodParams(int32 Seed, FIntPoint Coord, ELodRing Ring,
        const FZoneHeightCtx* HeightCtx = nullptr);

    // Collision exists only in the Near ring; ApplyToProcMesh itself is unchanged.
    bool RingHasCollision(ELodRing Ring);

    // Builds the ring mesh, then pulls border vertices onto the edge of any coarser
    // neighbour (sides W, E, S, N in this order) so the shared edge has no crack.
    // The finer neighbour never moves; only this chunk adapts its own border.
    // Neighbour meshes are built with the same HeightCtx, so both sides sample one
    // height source and the stitched edge stays on it.
    FChunkMesh BuildLodChunkMesh(int32 Seed, FIntPoint Coord,
        const FZoneHeightCtx* HeightCtx = nullptr,
        FVector2D FocusM = FVector2D(0.0, 0.0));

    // Counts in-disc chunks by ring over the whole disc (disc membership stays
    // anchored at the origin; rings come from FocusM), with vertex total and the
    // number of chunks that get collision.
    FLodStats CountChunksByRing(float RadiusM, FVector2D FocusM = FVector2D(0.0, 0.0));
}
