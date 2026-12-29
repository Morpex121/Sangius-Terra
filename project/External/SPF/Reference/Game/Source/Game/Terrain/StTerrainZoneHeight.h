#pragma once

#include "CoreMinimal.h"
#include "Terrain/StTerrainZones.h"

// GEN-2e: zone-driven height. Pure core (no UObject, no world). Shape of the
// relief comes from Game/docs/data/world/{zones,height_rules,water}.csv; no zone
// number is pinned in C++. The GEN-1 noise layer (StTerrain::HeightCm) stays
// untouched and is only modulated by the rules.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
namespace StTerrain
{
    struct FHeightRule
    {
        FString ZoneId;
        float BaseM = 0.0f;
        float AmpM = 0.0f;
        float PeakM = 0.0f;
    };

    // One row of water.csv. Geometry lives in zones.csv (same zone id); this row
    // only carries the vertical envelope: bed below surface, and the head height
    // of a falling river/stream.
    struct FWaterBedRule
    {
        FString ZoneId;
        FString Kind;            // lake | river | stream
        double SurfaceZM = 0.0;
        double BedZM = 0.0;
        double HeadZM = 0.0;     // river fall start; equals SurfaceZM when absent
    };

    struct FZoneHeightCtx
    {
        const TArray<FZoneDef>* Zones = nullptr;
        TArray<FHeightRule> Rules;
        TArray<FWaterBedRule> Beds;
        TMap<FString, float> BlendByZone;
        int32 Seed = 1337;
    };

    // Strict loaders: a header row with an unknown column is an error, never a
    // silent skip; values must be numeric.
    bool LoadHeightRulesCsv(const FString& Path, TArray<FHeightRule>& Out, FString& OutError);
    bool LoadWaterCsv(const FString& Path, TArray<FWaterBedRule>& Out, FString& OutError);
    bool LoadZoneBlendsCsv(const FString& Path, TMap<FString, float>& Out, FString& OutError);

    // Loads all four CSVs of WorldDir; ZonesStorage owns the zone array the ctx
    // points at. Every zone must have a height rule, every rule/bed a zone.
    bool LoadZoneHeightCtx(const FString& WorldDir, TArray<FZoneDef>& ZonesStorage,
        FZoneHeightCtx& Out, FString& OutError);

    // Terrain height in metres at a world point (X east, Y north). Dominance and
    // blend weights come from DominantZoneIndex/StTerrainZonesDistanceToEdge;
    // contributions of the max-priority zones are summed with smoothstep weights.
    double ZoneHeightM(const FZoneHeightCtx& Ctx, double XM, double YM);

    // Local water surface of bed BedIndex at (XM,YM): flat for a lake, linear
    // head->surface fall along the polyline for a river/stream.
    double ZoneSurfaceM(const FZoneHeightCtx& Ctx, int32 BedIndex, double XM, double YM);

    // FNV-1a 64 over the disc raster (y outer, x inner, height quantised to
    // millimetres as 4 bytes LE); same point set and step rule as RasterHashFnv64.
    uint64 ZoneHeightRasterHash(const FZoneHeightCtx& Ctx, double StepM);
}
