#pragma once

#include "CoreMinimal.h"
#include "Terrain/StTerrainChunk.h"
#include "Terrain/StTerrainZones.h"

class UMaterialInterface;
class UProceduralMeshComponent;

// GEN-2j: zone material resolution and per-zone mesh sections. A chunk splits
// into one PMC section per dominant zone of a triangle centroid; the chunk's
// vertices, triangles and normals are untouched (only the index list is split),
// so HashChunk stays bit-for-bit identical. Unity discipline: StTerrainMaterial
// prefix, no file-scope using.
namespace StTerrain
{
    // Every ring is 3200 cm wide (16x200, 8x400, 4x800).
    constexpr float StTerrainMaterialChunkWidthCm = 3200.0f;

    struct FZoneSectionGroup
    {
        int32 ZoneIndex = INDEX_NONE; // index into the zones array, -1 outside the disc
        TArray<int32> Tris;           // indices into FChunkMesh::Tris (3 per triangle)
    };

    // One entry per distinct zones.csv material_name (count never pinned). A name
    // the resolver cannot resolve is a Warning and is left out of the map; its
    // sections keep the engine default grey, never an Error.
    TMap<FString, UMaterialInterface*> ResolveZoneMaterials(const TArray<FZoneDef>& Zones);

    // Splits the triangle indices by DominantZoneIndex at the triangle centroid
    // (local mesh XY + Coord * chunk width). Empty zones = one all-triangle group
    // (ZoneIndex -1), the GEN-1 fallback. Groups ascend by zone index.
    void BuildZoneSectionGroups(const FChunkMesh& Mesh, FIntPoint Coord,
        const TArray<FZoneDef>& Zones, TArray<FZoneSectionGroup>& OutGroups);

    // TERRALAB-VISUAL-2: visual-only edge blend weights in vertex color R
    // (0..255): 0 outside the band, 255 on a canonical zone boundary. Computed
    // from zones.csv geometry and world XY; it never edits triangles, normals,
    // section membership, collision or the chunk hash. OutColors.Num() ==
    // Mesh.Verts.Num(). BlendWidthM is the falloff width on each side.
    void BuildZoneEdgeBlendColors(const FChunkMesh& Mesh, FIntPoint Coord,
        const TArray<FZoneDef>& Zones, float BlendWidthM, TArray<FColor>& OutColors);

    // Clears the component, then recreates one section per group with the same
    // full vertex/normal arrays; bCreateCollision cooks collision from every
    // section (complex-as-simple, order: flag first, then section creation).
    // VertexColors (optional, full vertex array) feeds the visual blend mask.
    void ApplyZoneSections(UProceduralMeshComponent& ProcMesh, const FChunkMesh& Mesh,
        const TArray<FZoneSectionGroup>& Groups, const TArray<FZoneDef>& Zones,
        const TMap<FString, UMaterialInterface*>& Materials, bool bCreateCollision,
        const TArray<FColor>* VertexColors = nullptr);
}
