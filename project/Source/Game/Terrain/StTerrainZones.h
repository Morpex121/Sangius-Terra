#pragma once

#include "CoreMinimal.h"

// GEN-2c: world zones -> dominant material per point, identical to
// Game/docs/data/world/check_world.py. Shapes and priorities come from zones.csv.
// Unity discipline: every helper in this file carries the StTerrainZones prefix.
namespace StTerrain
{
    // World = disc of 512 m radius centred on (0,0); outside it there is no zone.
    constexpr double StTerrainZonesWorldRadiusM = 512.0;

    struct FZoneDef
    {
        FString Id;
        FString Shape;           // disc | sector | polyline (exactly as in zones.csv)
        TArray<double> Params;   // disc: cx,cy,r | sector: a0,a1,r0,r1 | polyline: x0,y0,...,xn,yn,w
        FString MaterialName;
        FString Phase;
        float TempK = 0.0f;
        int32 Priority = 0;
    };

    // Parses zones.csv (header row required). Unknown shape or missing key is an
    // error, never a silent skip.
    bool LoadZonesFromCsv(const FString& Path, TArray<FZoneDef>& Out, FString& OutError);

    // Index of the highest-priority zone containing the point (first wins on equal
    // priority, as in the Python validator); -1 outside the 512 m disc.
    int32 DominantZoneIndex(const TArray<FZoneDef>& Zones, double XM, double YM);

    // Point-in-shape test with the Python validator's epsilon slack.
    bool StTerrainZonesContainsPoint(const FZoneDef& Zone, double XM, double YM);

    // Signed distance to the zone edge (negative inside); sectors report a large
    // value (only disc/polyline are used by the anchor bank check).
    double StTerrainZonesDistanceToEdge(const FZoneDef& Zone, double XM, double YM);

    // FNV-1a 64 over the 4 m raster (y outer, x inner, same point set as the
    // validator); value = dominant zone index as 4 bytes little-endian, -1 = 0xFFFFFFFF.
    uint64 RasterHashFnv64(const TArray<FZoneDef>& Zones, double StepM);

    // Material exists in the docs/data/materials.csv catalog (UMaterialData::ImportFromRow).
    bool ZoneMaterialExists(const FZoneDef& Zone);
    bool StTerrainZonesMaterialNameExists(const FString& MaterialName);
}
