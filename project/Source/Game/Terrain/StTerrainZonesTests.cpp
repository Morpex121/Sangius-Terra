// GEN-2c gates: zone loading, raster dominance parity with check_world.py,
// material resolution against the catalog, anchors on land. Pure core.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainZones.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include <cmath>

namespace StTerrainZonesTest
{
    static FString StTerrainZonesTestPath(const TCHAR* Relative)
    {
        return FPaths::ProjectDir() / Relative;
    }

    static TArray<FString> StTerrainZonesTestParseCsvLine(const FString& Line)
    {
        TArray<FString> Out;
        FString Cur;
        bool bInQuotes = false;
        for (int32 i = 0; i < Line.Len(); ++i)
        {
            const TCHAR C = Line[i];
            if (bInQuotes)
            {
                if (C == TEXT('"'))
                {
                    if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"')) { Cur += TEXT('"'); ++i; }
                    else { bInQuotes = false; }
                }
                else { Cur += C; }
            }
            else if (C == TEXT('"')) { bInQuotes = true; }
            else if (C == TEXT(',')) { Out.Add(Cur); Cur.Empty(); }
            else { Cur += C; }
        }
        Out.Add(Cur);
        return Out;
    }

    static bool StTerrainZonesTestReadCsv(const TCHAR* Relative, TArray<FString>& OutHeader,
        TArray<TArray<FString>>& OutRows)
    {
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *StTerrainZonesTestPath(Relative)))
        {
            return false;
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2)
        {
            return false;
        }
        OutHeader = StTerrainZonesTestParseCsvLine(Lines[0]);
        OutRows.Reset();
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            TArray<FString> Cells = StTerrainZonesTestParseCsvLine(Lines[i]);
            if (Cells.Num() == OutHeader.Num())
            {
                OutRows.Add(MoveTemp(Cells));
            }
        }
        return true;
    }

    static bool StTerrainZonesTestLoadZones(FAutomationTestBase& Test, TArray<StTerrain::FZoneDef>& OutZones)
    {
        FString Error;
        const FString Path = StTerrainZonesTestPath(TEXT("docs/data/world/zones.csv"));
        if (!StTerrain::LoadZonesFromCsv(Path, OutZones, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZonesLoadTest, "Game.Terrain.ZonesLoad",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZonesLoadTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    FString Error;
    const FString Path = StTerrainZonesTest::StTerrainZonesTestPath(TEXT("docs/data/world/zones.csv"));
    const bool bLoaded = StTerrain::LoadZonesFromCsv(Path, Zones, Error);
    TestTrue(TEXT("zones.csv loads without error"), bLoaded);
    if (!bLoaded)
    {
        AddError(Error);
        return false;
    }
    // Catalog-expandable: zone count is data, never pinned here.
    TestTrue(TEXT("zones.csv yields at least one zone"), Zones.Num() >= 1);
    TSet<FString> SeenZoneIds;
    for (const StTerrain::FZoneDef& Zone : Zones)
    {
        TestFalse(FString::Printf(TEXT("zone id '%s' is unique"), *Zone.Id),
            SeenZoneIds.Contains(Zone.Id));
        SeenZoneIds.Add(Zone.Id);
    }
    for (const StTerrain::FZoneDef& Zone : Zones)
    {
        TestFalse(FString::Printf(TEXT("zone id non-empty at '%s'"), *Zone.Id), Zone.Id.IsEmpty());
        TestTrue(FString::Printf(TEXT("zone %s shape known"), *Zone.Id),
            Zone.Shape == TEXT("disc") || Zone.Shape == TEXT("sector") || Zone.Shape == TEXT("polyline"));
        TestFalse(FString::Printf(TEXT("zone %s material non-empty"), *Zone.Id), Zone.MaterialName.IsEmpty());
        TestTrue(FString::Printf(TEXT("zone %s has params"), *Zone.Id), Zone.Params.Num() > 0);
        TestTrue(FString::Printf(TEXT("zone %s priority present"), *Zone.Id), Zone.Priority >= 0);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZonesNoTiesTest, "Game.Terrain.ZonesNoTies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZonesNoTiesTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    if (!StTerrainZonesTest::StTerrainZonesTestLoadZones(*this, Zones))
    {
        return false;
    }
    const double R = StTerrain::StTerrainZonesWorldRadiusM;
    const double Step = 4.0;
    const int32 Steps = static_cast<int32>(std::llround(2.0 * R / Step));
    int32 Holes = 0;
    int32 Ties = 0;
    for (int32 Iy = 0; Iy <= Steps; ++Iy)
    {
        const double Y = -R + Iy * Step;
        for (int32 Ix = 0; Ix <= Steps; ++Ix)
        {
            const double X = -R + Ix * Step;
            if (X * X + Y * Y > R * R + 1e-9)
            {
                continue;
            }
            bool bHave = false;
            int32 BestPriority = 0;
            TSet<FString> Materials;
            for (const StTerrain::FZoneDef& Zone : Zones)
            {
                if (!StTerrain::StTerrainZonesContainsPoint(Zone, X, Y))
                {
                    continue;
                }
                if (!bHave || Zone.Priority > BestPriority)
                {
                    bHave = true;
                    BestPriority = Zone.Priority;
                    Materials.Reset();
                    Materials.Add(Zone.MaterialName);
                }
                else if (Zone.Priority == BestPriority)
                {
                    Materials.Add(Zone.MaterialName);
                }
            }
            if (!bHave)
            {
                if (Holes < 5)
                {
                    AddError(FString::Printf(TEXT("raster hole at (%.1f,%.1f)"), X, Y));
                }
                ++Holes;
            }
            else if (Materials.Num() > 1)
            {
                if (Ties < 5)
                {
                    AddError(FString::Printf(TEXT("raster priority tie at (%.1f,%.1f)"), X, Y));
                }
                ++Ties;
            }
        }
    }
    TestEqual(TEXT("raster holes inside disc"), Holes, 0);
    TestEqual(TEXT("raster equal-priority material ties"), Ties, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZonesRasterParityTest, "Game.Terrain.ZonesRasterParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZonesRasterParityTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    if (!StTerrainZonesTest::StTerrainZonesTestLoadZones(*this, Zones))
    {
        return false;
    }
    const FString HashPath = StTerrainZonesTest::StTerrainZonesTestPath(TEXT("docs/data/world/zone_raster_hash.txt"));
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *HashPath))
    {
        AddError(FString::Printf(TEXT("cannot read %s"), *HashPath));
        return false;
    }
    Text.TrimStartAndEndInline();
    const uint64 Expected = FCString::Strtoui64(*Text, nullptr, 10);
    const uint64 Actual = StTerrain::RasterHashFnv64(Zones, 4.0);
    TestTrue(FString::Printf(TEXT("raster hash C++=%llu Python=%llu"), Actual, Expected), Actual == Expected);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZonesMaterialsResolveTest, "Game.Terrain.ZonesMaterialsResolve",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZonesMaterialsResolveTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    if (!StTerrainZonesTest::StTerrainZonesTestLoadZones(*this, Zones))
    {
        return false;
    }
    for (const StTerrain::FZoneDef& Zone : Zones)
    {
        TestTrue(FString::Printf(TEXT("zone %s material %s resolves"), *Zone.Id, *Zone.MaterialName),
            StTerrain::ZoneMaterialExists(Zone));
    }

    TArray<FString> Header;
    TArray<TArray<FString>> Rows;
    if (!StTerrainZonesTest::StTerrainZonesTestReadCsv(TEXT("docs/data/world/props.csv"), Header, Rows))
    {
        AddError(TEXT("cannot read props.csv"));
        return false;
    }
    const int32 PoolCol = Header.IndexOfByKey(TEXT("pool"));
    TestTrue(TEXT("props.csv has a pool column"), PoolCol != INDEX_NONE);
    if (PoolCol == INDEX_NONE)
    {
        return false;
    }
    for (const TArray<FString>& Row : Rows)
    {
        const FString& Pool = Row[PoolCol];
        TestTrue(FString::Printf(TEXT("prop pool %s resolves"), *Pool),
            StTerrain::StTerrainZonesMaterialNameExists(Pool));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZonesAnchorsOnLandTest, "Game.Terrain.ZonesAnchorsOnLand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZonesAnchorsOnLandTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> Zones;
    if (!StTerrainZonesTest::StTerrainZonesTestLoadZones(*this, Zones))
    {
        return false;
    }
    TArray<FString> Header;
    TArray<TArray<FString>> Rows;
    if (!StTerrainZonesTest::StTerrainZonesTestReadCsv(TEXT("docs/data/world/anchors.csv"), Header, Rows))
    {
        AddError(TEXT("cannot read anchors.csv"));
        return false;
    }
    const int32 IdCol = Header.IndexOfByKey(TEXT("anchor_id"));
    const int32 XCol = Header.IndexOfByKey(TEXT("x_m"));
    const int32 YCol = Header.IndexOfByKey(TEXT("y_m"));
    TestTrue(TEXT("anchors.csv has id/x/y columns"), IdCol != INDEX_NONE && XCol != INDEX_NONE && YCol != INDEX_NONE);
    if (IdCol == INDEX_NONE || XCol == INDEX_NONE || YCol == INDEX_NONE)
    {
        return false;
    }
    TestEqual(TEXT("anchor rows"), Rows.Num(), 10);

    const double R = StTerrain::StTerrainZonesWorldRadiusM;
    for (const TArray<FString>& Row : Rows)
    {
        const FString& Id = Row[IdCol];
        const double X = FCString::Atod(*Row[XCol]);
        const double Y = FCString::Atod(*Row[YCol]);
        TestTrue(FString::Printf(TEXT("anchor %s inside disc"), *Id),
            std::hypot(X, Y) <= R + 1e-9);

        bool bInLava = false;
        bool bInWater = false;
        double WaterEdge = 1.0e12;
        for (const StTerrain::FZoneDef& Zone : Zones)
        {
            if (Zone.Phase == TEXT("Liquid") && Zone.MaterialName == TEXT("Basalt")
                && StTerrain::StTerrainZonesContainsPoint(Zone, X, Y))
            {
                bInLava = true;
            }
            if (Zone.MaterialName == TEXT("Water"))
            {
                if (StTerrain::StTerrainZonesContainsPoint(Zone, X, Y))
                {
                    bInWater = true;
                }
                WaterEdge = FMath::Min(WaterEdge, StTerrain::StTerrainZonesDistanceToEdge(Zone, X, Y));
            }
        }
        TestFalse(FString::Printf(TEXT("anchor %s not in lava"), *Id), bInLava);
        if (bInWater)
        {
            const bool bBankOk = Id == TEXT("river_lava") && WaterEdge <= 8.0;
            TestTrue(FString::Printf(TEXT("anchor %s not in water"), *Id), bBankOk);
        }
    }
    return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
