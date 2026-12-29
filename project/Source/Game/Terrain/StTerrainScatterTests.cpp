// GEN-2f gates: deterministic zone-driven scatter (props.csv density, ring
// multipliers, hard world budget, catalog pool resolution). Pure core.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainScatter.h"
#include "Misc/Paths.h"

#include <cmath>

namespace StTerrainScatterTest
{
    static FString StTerrainScatterTestPath(const TCHAR* Relative)
    {
        return FPaths::ProjectDir() / Relative;
    }

    static bool StTerrainScatterTestLoadZones(FAutomationTestBase& Test, TArray<StTerrain::FZoneDef>& OutZones)
    {
        FString Error;
        const FString Path = StTerrainScatterTestPath(TEXT("docs/data/world/zones.csv"));
        if (!StTerrain::LoadZonesFromCsv(Path, OutZones, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }

    static bool StTerrainScatterTestLoadRules(FAutomationTestBase& Test, TArray<StTerrain::FScatterRule>& OutRules)
    {
        FString Error;
        const FString Path = StTerrainScatterTestPath(TEXT("docs/data/world/props.csv"));
        if (!StTerrain::LoadScatterRulesCsv(Path, OutRules, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }

    static int32 StTerrainScatterTestCountChunk(int32 Seed, const FIntPoint& Coord,
        const TArray<StTerrain::FZoneDef>& Zones, const TArray<StTerrain::FScatterRule>& Rules,
        const TCHAR* Kind)
    {
        TArray<StTerrain::FScatterInstance> Instances;
        StTerrain::BuildScatterForChunk(Seed, Coord, StTerrain::ClassifyChunk(Coord), Zones, Rules, Instances);
        int32 Count = 0;
        for (const StTerrain::FScatterInstance& Inst : Instances)
        {
            if (Rules[Inst.RuleIndex].Kind == Kind)
            {
                ++Count;
            }
        }
        return Count;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainScatterDeterminismTest,
    "Game.Terrain.ScatterDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainScatterDeterminismTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    TArray<StTerrain::FScatterRule> Rules;
    if (!StTerrainScatterTest::StTerrainScatterTestLoadZones(*this, Zones)
        || !StTerrainScatterTest::StTerrainScatterTestLoadRules(*this, Rules))
    {
        return false;
    }
    const int32 Seed = 1337;
    struct FRingCoords
    {
        StTerrain::ELodRing Ring;
        FIntPoint Coords[5];
    };
    const FRingCoords Rings[3] = {
        { StTerrain::ELodRing::Near,
          { FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(-1, 1), FIntPoint(2, -1), FIntPoint(0, 2) } },
        { StTerrain::ELodRing::Mid,
          { FIntPoint(3, 0), FIntPoint(4, 1), FIntPoint(-6, 3), FIntPoint(0, 7), FIntPoint(7, 0) } },
        { StTerrain::ELodRing::Far,
          { FIntPoint(8, 0), FIntPoint(10, 5), FIntPoint(-12, -8), FIntPoint(0, 15), FIntPoint(14, 0) } }
    };
    for (const FRingCoords& RingCoords : Rings)
    {
        for (const FIntPoint& Coord : RingCoords.Coords)
        {
            const StTerrain::ELodRing Classified = StTerrain::ClassifyChunk(Coord);
            TestTrue(FString::Printf(TEXT("chunk (%d,%d) classified as expected ring"), Coord.X, Coord.Y),
                Classified == RingCoords.Ring);
            TArray<StTerrain::FScatterInstance> First;
            TArray<StTerrain::FScatterInstance> Second;
            StTerrain::BuildScatterForChunk(Seed, Coord, RingCoords.Ring, Zones, Rules, First);
            StTerrain::BuildScatterForChunk(Seed, Coord, RingCoords.Ring, Zones, Rules, Second);
            TestEqual(FString::Printf(TEXT("chunk (%d,%d) stable instance count"), Coord.X, Coord.Y),
                Second.Num(), First.Num());
            const uint64 FirstHash = StTerrain::HashScatter(First);
            const uint64 SecondHash = StTerrain::HashScatter(Second);
            TestTrue(FString::Printf(TEXT("chunk (%d,%d) stable hash %llu"), Coord.X, Coord.Y, FirstHash),
                FirstHash == SecondHash);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainScatterZonesRespectedTest,
    "Game.Terrain.ScatterZonesRespected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainScatterZonesRespectedTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    TArray<StTerrain::FScatterRule> Rules;
    if (!StTerrainScatterTest::StTerrainScatterTestLoadZones(*this, Zones)
        || !StTerrainScatterTest::StTerrainScatterTestLoadRules(*this, Rules))
    {
        return false;
    }
    const int32 Seed = 1337;
    constexpr int32 Half = 17;
    TArray<StTerrain::FScatterInstance> Instances;
    int32 TotalInstances = 0;
    int32 ForestInstances = 0;
    int32 Violations = 0;
    int32 LiquidTreeGrass = 0;
    for (int32 Cy = -Half; Cy <= Half; ++Cy)
    {
        for (int32 Cx = -Half; Cx <= Half; ++Cx)
        {
            const FIntPoint Coord(Cx, Cy);
            const StTerrain::ELodRing Ring = StTerrain::ClassifyChunk(Coord);
            if (Ring == StTerrain::ELodRing::Outside)
            {
                continue;
            }
            StTerrain::BuildScatterForChunk(Seed, Coord, Ring, Zones, Rules, Instances);
            for (const StTerrain::FScatterInstance& Inst : Instances)
            {
                const StTerrain::FScatterRule& Rule = Rules[Inst.RuleIndex];
                ++TotalInstances;
                if (Rule.ZoneId == TEXT("forest"))
                {
                    ++ForestInstances;
                }
                const int32 Dominant = StTerrain::DominantZoneIndex(Zones, Inst.PosM.X, Inst.PosM.Y);
                bool bOk = Dominant >= 0 && Dominant == Inst.ZoneIndex;
                if (bOk && Zones[Dominant].Id != Rule.ZoneId)
                {
                    bOk = false;
                }
                if (!bOk)
                {
                    if (Violations < 5)
                    {
                        AddError(FString::Printf(
                            TEXT("instance kind=%s at (%.2f,%.2f) not in rule zone %s"),
                            *Rule.Kind, Inst.PosM.X, Inst.PosM.Y, *Rule.ZoneId));
                    }
                    ++Violations;
                    continue;
                }
                if (Rule.Kind == TEXT("tree") || Rule.Kind == TEXT("grass"))
                {
                    const FString& ZoneId = Zones[Dominant].Id;
                    const bool bLiquidZone = Zones[Dominant].Phase == TEXT("Liquid")
                        || ZoneId == TEXT("lake") || ZoneId == TEXT("river")
                        || ZoneId == TEXT("lava") || ZoneId == TEXT("tributary");
                    if (bLiquidZone)
                    {
                        if (LiquidTreeGrass < 5)
                        {
                            AddError(FString::Printf(
                                TEXT("%s stands in liquid zone %s at (%.2f,%.2f)"),
                                *Rule.Kind, *ZoneId, Inst.PosM.X, Inst.PosM.Y));
                        }
                        ++LiquidTreeGrass;
                    }
                }
            }
        }
    }
    TestTrue(TEXT("scatter produced instances"), TotalInstances > 0);
    TestTrue(TEXT("forest trees/grass produced"), ForestInstances > 0);
    TestEqual(TEXT("instances outside their rule zone"), Violations, 0);
    TestEqual(TEXT("tree/grass in liquid zones"), LiquidTreeGrass, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainScatterBudgetTest,
    "Game.Terrain.ScatterBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainScatterBudgetTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    TArray<StTerrain::FScatterRule> Rules;
    if (!StTerrainScatterTest::StTerrainScatterTestLoadZones(*this, Zones)
        || !StTerrainScatterTest::StTerrainScatterTestLoadRules(*this, Rules))
    {
        return false;
    }
    const StTerrain::FScatterBudgetStats Stats = StTerrain::CountScatterBudget(1337, Zones, Rules);
    AddInfo(FString::Printf(TEXT("total=%d trees Near=%d Mid=%d Far=%d grass Near=%d Mid=%d Far=%d rock Near=%d Mid=%d Far=%d other=%d dropped=%d"),
        Stats.TotalInstances, Stats.TreeNear, Stats.TreeMid, Stats.TreeFar,
        Stats.GrassNear, Stats.GrassMid, Stats.GrassFar,
        Stats.RockNear, Stats.RockMid, Stats.RockFar, Stats.Other, Stats.DroppedByBudget));
    TestTrue(FString::Printf(TEXT("trees Near %d <= %d"), Stats.TreeNear, StTerrain::StTerrainScatterTreeNearMax),
        Stats.TreeNear <= StTerrain::StTerrainScatterTreeNearMax);
    const int32 TreeMidFar = Stats.TreeMid + Stats.TreeFar;
    TestTrue(FString::Printf(TEXT("ISM trees Mid+Far %d <= %d"), TreeMidFar, StTerrain::StTerrainScatterTreeMidFarMax),
        TreeMidFar <= StTerrain::StTerrainScatterTreeMidFarMax);
    const int32 GrassTotal = Stats.GrassNear + Stats.GrassMid + Stats.GrassFar;
    TestTrue(FString::Printf(TEXT("grass %d <= %d"), GrassTotal, StTerrain::StTerrainScatterGrassMax),
        GrassTotal <= StTerrain::StTerrainScatterGrassMax);
    const int32 RockTotal = Stats.RockNear + Stats.RockMid + Stats.RockFar;
    TestTrue(FString::Printf(TEXT("rock %d <= %d"), RockTotal, StTerrain::StTerrainScatterRockMax),
        RockTotal <= StTerrain::StTerrainScatterRockMax);
    TestEqual(TEXT("DroppedByBudget"), Stats.DroppedByBudget, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainScatterDensityTest,
    "Game.Terrain.ScatterDensity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainScatterDensityTest::RunTest(const FString&)
{
    TArray<StTerrain::FScatterRule> LoadedRules;
    if (!StTerrainScatterTest::StTerrainScatterTestLoadRules(*this, LoadedRules))
    {
        return false;
    }
    const StTerrain::FScatterRule* TreeRule = nullptr;
    for (const StTerrain::FScatterRule& Rule : LoadedRules)
    {
        if (Rule.ZoneId == TEXT("forest") && Rule.Kind == TEXT("tree"))
        {
            TreeRule = &Rule;
            break;
        }
    }
    TestTrue(TEXT("props.csv has a forest tree rule"), TreeRule != nullptr);
    if (!TreeRule)
    {
        return false;
    }

    // Synthetic zones: one solid forest disc over the whole world, so every picked
    // Near chunk lies fully inside forest and no other zone can steal a point.
    TArray<StTerrain::FZoneDef> SyntheticZones;
    StTerrain::FZoneDef ForestZone;
    ForestZone.Id = TEXT("forest");
    ForestZone.Shape = TEXT("disc");
    ForestZone.Params = { 0.0, 0.0, StTerrain::StTerrainZonesWorldRadiusM };
    ForestZone.MaterialName = TreeRule->Pool;
    ForestZone.Phase = TEXT("Solid");
    ForestZone.TempK = 293.0f;
    ForestZone.Priority = 10;
    SyntheticZones.Add(MoveTemp(ForestZone));
    TArray<StTerrain::FScatterRule> SyntheticRules;
    SyntheticRules.Add(*TreeRule);

    const int32 Seed = 1337;
    const double ExpectedPerChunk = TreeRule->DensityPerHa * StTerrain::StTerrainScatterChunkAreaHa;
    int32 ChunksMeasured = 0;
    int32 TreesTotal = 0;
    for (int32 Cy = -2; Cy <= 2 && ChunksMeasured < 20; ++Cy)
    {
        for (int32 Cx = -2; Cx <= 2 && ChunksMeasured < 20; ++Cx)
        {
            const FIntPoint Coord(Cx, Cy);
            if (StTerrain::ClassifyChunk(Coord) != StTerrain::ELodRing::Near)
            {
                AddError(FString::Printf(TEXT("density sample chunk (%d,%d) is not Near"), Cx, Cy));
                return false;
            }
            TreesTotal += StTerrainScatterTest::StTerrainScatterTestCountChunk(
                Seed, Coord, SyntheticZones, SyntheticRules, TEXT("tree"));
            ++ChunksMeasured;
        }
    }
    TestEqual(TEXT("chunks measured"), ChunksMeasured, 20);
    const double Average = static_cast<double>(TreesTotal) / 20.0;
    const double LowBound = ExpectedPerChunk * 0.8;
    const double HighBound = ExpectedPerChunk * 1.2;
    AddInfo(FString::Printf(TEXT("average trees per Near forest chunk = %.3f (expected %.3f, bounds %.3f..%.3f)"),
        Average, ExpectedPerChunk, LowBound, HighBound));
    TestTrue(FString::Printf(TEXT("average %.3f within +-20%% of %.3f"), Average, ExpectedPerChunk),
        Average >= LowBound && Average <= HighBound);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainScatterPoolsResolveTest,
    "Game.Terrain.ScatterPoolsResolve",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainScatterPoolsResolveTest::RunTest(const FString&)
{
    TArray<StTerrain::FScatterRule> Rules;
    if (!StTerrainScatterTest::StTerrainScatterTestLoadRules(*this, Rules))
    {
        return false;
    }
    TestTrue(TEXT("props.csv yielded rules"), Rules.Num() > 0);
    for (const StTerrain::FScatterRule& Rule : Rules)
    {
        TestTrue(FString::Printf(TEXT("pool %s (%s/%s) resolves in the material catalog"),
            *Rule.Pool, *Rule.ZoneId, *Rule.Kind),
            StTerrain::StTerrainZonesMaterialNameExists(Rule.Pool));
    }
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
