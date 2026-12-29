#pragma once

#include "CoreMinimal.h"

#include "Runes/WaterSphCore.h"
#include "Terrain/StTerrainChunk.h"

// GEN-1b: bridge from terrain water descriptors to the lazy-SPH REST volume.
// Canon: water is lazy SPH; a chunk's water enters the core as one REST volume
// (no grains). Mass is a double accumulator; density is the material-catalog
// single source (EnvNorm::ReferenceFor(Water)); T = WaterRefTemperatureK.
// No static proxy is baked here and no counted value is clamped.
// Unity discipline: every file/helper in this zone carries the StTerrain prefix.
namespace StTerrain
{
    struct FWaterBody
    {
        WaterSph::FVolume Volume;
        FBox Boundary = FBox(ForceInit);
    };

    // Descriptor -> REST volume.
    //   cell depth  = SurfaceZCm - cell height (average of the four corner Zs);
    //   cell volume = cell area * depth (cm^3); only cells with depth greater
    //                 than DepthFloorCm contribute. DepthFloorCm is a cutoff for
    //                 shoreline slivers, not a clamp: a counted depth is used as is.
    //   Volume.Bounds = descriptor XY, Z from the minimum floor height in the
    //                   descriptor to SurfaceZ; Boundary mirrors Bounds.
    //   Volume.MassKg = rho * V_m3 (double), rho = EnvNorm::ReferenceFor(Water).
    // A descriptor whose body has no counted volume yields no body. A mesh that
    // is not a square grid yields an empty array (no floor can be derived).
    TArray<FWaterBody> BuildWaterBodies(
        const TArray<FWaterVolumeDescriptor>& Descs,
        const FChunkMesh& Mesh,
        float DepthFloorCm);

    // The core holds exactly one REST body today (one SetVolume/SetBoundary pair).
    // The heaviest body by mass is applied; the remaining bodies are counted in
    // OutSkipped (logged at Warning). Returns the applied index, INDEX_NONE when
    // Bodies is empty.
    int32 ApplyWaterBodiesToCore(
        WaterSph::FCore& Core,
        const TArray<FWaterBody>& Bodies,
        int32& OutSkipped);
}
