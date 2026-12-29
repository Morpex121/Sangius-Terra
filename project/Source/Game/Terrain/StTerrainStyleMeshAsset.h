#pragma once

#include "CoreMinimal.h"
#include "Terrain/StTerrainLod.h"

class UStaticMesh;

// GEN-2o: GEN-2n style meshes -> runtime UStaticMesh for the ISM scenery layers.
// Build path: FMeshDescription + UStaticMesh::BuildFromMeshDescriptions with
// bFastBuild (the engine requires it for non-editor builds; the editor path
// builds render data from the description as well). No source model commit, no
// DDC, no simple collision. One material slot per mesh.
// Unity discipline: every symbol carries the StTerrainStyle prefix.
namespace StTerrain
{
    // Style meshes are cosmetic: a fixed seed keeps them independent of the world
    // seed, so terrain and scatter hashes never move.
    constexpr int32 StTerrainStyleMeshSeed = 1337;

    // Style LOD for a pool+ring: tree/grass Near -> 0, Mid -> 1, Far -> 2.
    // -1 = pool is not style-wired (reed/rock/boulder keep their content meshes).
    int32 StTerrainStyleLodForPoolRing(const FString& Pool, ELodRing Ring);

    // Cached transient UStaticMesh for (pool, Lod); nullptr = build failed and the
    // caller must fall back to the content mesh (Warning, never Error).
    UStaticMesh* StTerrainStyleGetOrBuildMesh(const FString& Pool, int32 Lod);

    // TERRALAB-VISUAL-2: deterministic grass arrangement variants (0..2).
    // Variant 0 equals StTerrainStyleGetOrBuildMesh("grass", 0); 1/2 use fixed
    // seeds 2027/3851 (same <=30 vert / 18 tris budget, same cel material).
    UStaticMesh* StTerrainStyleGetOrBuildGrassVariant(int32 Variant);

    // Test hook (StyleWireFallback): force every subsequent build to fail. Toggling
    // either way clears the cache so the next resolution actually rebuilds.
    void StTerrainStyleSetForceBuildFailure(bool bForce);
}
