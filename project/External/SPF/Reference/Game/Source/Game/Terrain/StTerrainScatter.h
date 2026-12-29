#pragma once

#include "CoreMinimal.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainZones.h"

// GEN-2f: deterministic prop scatter for one chunk, driven by props.csv and the
// dominant zone raster. Pure core: instances are data only (no actors, no meshes).
// Position = hash-jittered grid cell, never FMath::Rand, so Seed+Coord fully decides.
// Unity discipline: every helper in this zone carries the StTerrain prefix.
namespace StTerrain
{
    constexpr double StTerrainScatterChunkM = 32.0;
    constexpr double StTerrainScatterChunkAreaHa = 0.1024; // 32 m x 32 m

    // Whole-world ceilings per budget category (trees Near vs ISM trees Mid+Far split).
    constexpr int32 StTerrainScatterTreeNearMax = 400;
    constexpr int32 StTerrainScatterTreeMidFarMax = 4000;
    constexpr int32 StTerrainScatterGrassMax = 60000;
    constexpr int32 StTerrainScatterRockMax = 600;

    struct FScatterRule
    {
        FString ZoneId;      // dominant zone the instance must stand in (props.csv zone_id)
        FString Kind;        // tree | grass | reed | rock | boulder (free-form, props.csv)
        FString Pool;        // catalog material name by id (props.csv pool)
        double DensityPerHa = 0.0;
        float ScaleMin = 1.0f;
        float ScaleMax = 1.0f;
    };

    struct FScatterInstance
    {
        FVector2D PosM;
        float YawDeg = 0.0f;
        float Scale = 1.0f;
        int32 RuleIndex = INDEX_NONE;
        int32 ZoneIndex = INDEX_NONE;
    };

    struct FScatterBudgetStats
    {
        int32 TreeNear = 0;
        int32 TreeMid = 0;
        int32 TreeFar = 0;
        int32 GrassNear = 0;
        int32 GrassMid = 0;
        int32 GrassFar = 0;
        int32 RockNear = 0;
        int32 RockMid = 0;
        int32 RockFar = 0;
        int32 Other = 0;          // kinds outside tree/grass/rock (e.g. reeds)
        int32 DroppedByBudget = 0;
        int32 TotalInstances = 0;
    };

    // Parses props.csv (header row required). Unknown kind is accepted (falls into Other).
    bool LoadScatterRulesCsv(const FString& Path, TArray<FScatterRule>& Out, FString& OutError);

    // Per-ring density of a kind: tree 1/1/1/8, grass 1/1/4/0, rocks 1/1/1 (Near/Mid/Far).
    float ScatterRingMultiplier(const FString& Kind, ELodRing Ring);

    // Fills Out with the instances of one chunk. A candidate survives only when the
    // dominant zone at its jittered position is the rule's zone; tree/grass never
    // stand in a Liquid zone. Out is reset first; order is stable (rule, sample).
    void BuildScatterForChunk(int32 Seed, FIntPoint Coord, ELodRing Ring,
        const TArray<FZoneDef>& Zones, const TArray<FScatterRule>& Rules,
        TArray<FScatterInstance>& Out);

    // Whole-world totals by category and ring; DroppedByBudget = summed overage of
    // the four ceilings (Warning, never Error, positions are never clamped).
    FScatterBudgetStats CountScatterBudget(int32 Seed, const TArray<FZoneDef>& Zones,
        const TArray<FScatterRule>& Rules);

    // FNV-1a 64 over count + (RuleIndex, ZoneIndex, YawDeg, Scale, PosM.X, PosM.Y)
    // of every instance in order.
    uint64 HashScatter(const TArray<FScatterInstance>& Instances);
}
