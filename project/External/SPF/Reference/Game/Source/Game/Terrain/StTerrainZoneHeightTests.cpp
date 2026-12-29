// GEN-2e gates: zone-driven height core (mountain bell, water beds, seam
// smoothness) plus GEN-1 hash untouched. Pure core: no UObject, no world.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainZoneHeight.h"
#include "Terrain/StTerrainChunk.h"
#include "Misc/Paths.h"

#include <cmath>

namespace StTerrainZoneHeightTest
{
    static FString StTerrainZoneHeightTestWorldDir()
    {
        return FPaths::ProjectDir() / TEXT("docs/data/world");
    }

    static bool StTerrainZoneHeightTestLoadCtx(FAutomationTestBase& Test,
        TArray<StTerrain::FZoneDef>& ZonesStorage, StTerrain::FZoneHeightCtx& Ctx)
    {
        FString Error;
        if (!StTerrain::LoadZoneHeightCtx(StTerrainZoneHeightTestWorldDir(), ZonesStorage, Ctx, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }

    static const StTerrain::FZoneDef* StTerrainZoneHeightTestZone(
        const StTerrain::FZoneHeightCtx& Ctx, const TCHAR* Id)
    {
        for (const StTerrain::FZoneDef& Zone : *Ctx.Zones)
        {
            if (Zone.Id == Id)
            {
                return &Zone;
            }
        }
        return nullptr;
    }

    static const StTerrain::FHeightRule* StTerrainZoneHeightTestRule(
        const StTerrain::FZoneHeightCtx& Ctx, const TCHAR* Id)
    {
        for (const StTerrain::FHeightRule& Rule : Ctx.Rules)
        {
            if (Rule.ZoneId == Id)
            {
                return &Rule;
            }
        }
        return nullptr;
    }

    static bool StTerrainZoneHeightTestInsideDisc(double X, double Y)
    {
        const double R = StTerrain::StTerrainZonesWorldRadiusM;
        return X * X + Y * Y <= R * R + 1e-9;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZoneHeightDeterminismTest,
    "Game.Terrain.ZoneHeightDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZoneHeightDeterminismTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> ZonesA;
    TArray<StTerrain::FZoneDef> ZonesB;
    StTerrain::FZoneHeightCtx A;
    StTerrain::FZoneHeightCtx B;
    if (!StTerrainZoneHeightTest::StTerrainZoneHeightTestLoadCtx(*this, ZonesA, A)
        || !StTerrainZoneHeightTest::StTerrainZoneHeightTestLoadCtx(*this, ZonesB, B))
    {
        return false;
    }
    const uint64 HashA = StTerrain::ZoneHeightRasterHash(A, 16.0);
    const uint64 HashB = StTerrain::ZoneHeightRasterHash(B, 16.0);
    TestEqual(TEXT("two independent loads -> identical 16 m raster hash"), HashA, HashB);
    const bool bSamePoints = StTerrain::ZoneHeightM(A, 230.0, 200.0) == StTerrain::ZoneHeightM(B, 230.0, 200.0)
        && StTerrain::ZoneHeightM(A, 0.0, -260.0) == StTerrain::ZoneHeightM(B, 0.0, -260.0)
        && StTerrain::ZoneHeightM(A, 90.0, 40.0) == StTerrain::ZoneHeightM(B, 90.0, 40.0);
    TestTrue(TEXT("same points give bit-identical heights"), bSamePoints);
    AddInfo(FString::Printf(TEXT("GEN-2e ZoneHeightRasterHash(16 m, Seed=%d) = %llu"),
        A.Seed, static_cast<unsigned long long>(HashA)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZoneHeightMountainTest,
    "Game.Terrain.ZoneHeightMountain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZoneHeightMountainTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> ZonesStorage;
    StTerrain::FZoneHeightCtx Ctx;
    if (!StTerrainZoneHeightTest::StTerrainZoneHeightTestLoadCtx(*this, ZonesStorage, Ctx))
    {
        return false;
    }
    const StTerrain::FZoneDef* Mountain = StTerrainZoneHeightTest::StTerrainZoneHeightTestZone(Ctx, TEXT("mountain"));
    const StTerrain::FHeightRule* MountainRule = StTerrainZoneHeightTest::StTerrainZoneHeightTestRule(Ctx, TEXT("mountain"));
    TestTrue(TEXT("mountain zone exists"), Mountain != nullptr);
    TestTrue(TEXT("mountain rule exists"), MountainRule != nullptr);
    if (Mountain == nullptr || MountainRule == nullptr || Mountain->Params.Num() < 3)
    {
        return false;
    }
    const double Cx = Mountain->Params[0];
    const double Cy = Mountain->Params[1];
    const double Peak = MountainRule->PeakM;
    double MaxHeight = -1.0e9;
    for (double Dy = -24.0; Dy <= 24.0; Dy += 2.0)
    {
        for (double Dx = -24.0; Dx <= 24.0; Dx += 2.0)
        {
            MaxHeight = FMath::Max(MaxHeight, StTerrain::ZoneHeightM(Ctx, Cx + Dx, Cy + Dy));
        }
    }
    TestTrue(FString::Printf(TEXT("peak near centre %.2f m in [%.1f, %.1f]"),
        MaxHeight, 0.9 * Peak, 1.1 * Peak),
        MaxHeight >= 0.9 * Peak && MaxHeight <= 1.1 * Peak);

    const double R = StTerrain::StTerrainZonesWorldRadiusM;
    const double Step = 4.0;
    const int32 Steps = static_cast<int32>(std::llround(2.0 * R / Step));
    int32 Violations = 0;
    double WorstOverAmp = 0.0;
    for (int32 Iy = 0; Iy <= Steps; ++Iy)
    {
        const double Y = -R + Iy * Step;
        for (int32 Ix = 0; Ix <= Steps; ++Ix)
        {
            const double X = -R + Ix * Step;
            if (!StTerrainZoneHeightTest::StTerrainZoneHeightTestInsideDisc(X, Y))
            {
                continue;
            }
            if (StTerrain::StTerrainZonesContainsPoint(*Mountain, X, Y))
            {
                continue;
            }
            const int32 Dominant = StTerrain::DominantZoneIndex(*Ctx.Zones, X, Y);
            if (Dominant < 0)
            {
                continue;
            }
            const StTerrain::FHeightRule* Rule = StTerrainZoneHeightTest::StTerrainZoneHeightTestRule(
                Ctx, *(*Ctx.Zones)[Dominant].Id);
            if (Rule == nullptr)
            {
                continue;
            }
            const double Height = StTerrain::ZoneHeightM(Ctx, X, Y);
            const double Over = Height - Rule->AmpM;
            if (Over > 1e-3)
            {
                if (Violations < 5)
                {
                    AddError(FString::Printf(TEXT("height %.3f m in zone %s (amp %.1f) at (%.0f,%.0f)"),
                        Height, *Rule->ZoneId, Rule->AmpM, X, Y));
                }
                ++Violations;
                WorstOverAmp = FMath::Max(WorstOverAmp, Over);
            }
        }
    }
    TestEqual(TEXT("outside the mountain no point exceeds its zone amp_m"), Violations, 0);
    AddInfo(FString::Printf(TEXT("GEN-2e mountain peak %.2f m (rule %.1f), worst amp overrun %.3f m"),
        MaxHeight, Peak, WorstOverAmp));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZoneHeightWaterBedsTest,
    "Game.Terrain.ZoneHeightWaterBeds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZoneHeightWaterBedsTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> ZonesStorage;
    StTerrain::FZoneHeightCtx Ctx;
    if (!StTerrainZoneHeightTest::StTerrainZoneHeightTestLoadCtx(*this, ZonesStorage, Ctx))
    {
        return false;
    }
    int32 LakeBed = INDEX_NONE;
    int32 RiverBed = INDEX_NONE;
    for (int32 i = 0; i < Ctx.Beds.Num(); ++i)
    {
        if (Ctx.Beds[i].Kind == TEXT("lake"))
        {
            LakeBed = i;
        }
        else if (Ctx.Beds[i].Kind == TEXT("river"))
        {
            RiverBed = i;
        }
    }
    TestTrue(TEXT("water.csv has a lake bed"), LakeBed != INDEX_NONE);
    TestTrue(TEXT("water.csv has a river bed"), RiverBed != INDEX_NONE);
    if (LakeBed == INDEX_NONE || RiverBed == INDEX_NONE)
    {
        return false;
    }
    const StTerrain::FZoneDef* Lake = StTerrainZoneHeightTest::StTerrainZoneHeightTestZone(
        Ctx, *Ctx.Beds[LakeBed].ZoneId);
    const StTerrain::FZoneDef* River = StTerrainZoneHeightTest::StTerrainZoneHeightTestZone(
        Ctx, *Ctx.Beds[RiverBed].ZoneId);
    TestTrue(TEXT("lake zone exists"), Lake != nullptr);
    TestTrue(TEXT("river zone exists"), River != nullptr);
    if (Lake == nullptr || River == nullptr || Lake->Params.Num() < 3 || River->Params.Num() < 5)
    {
        return false;
    }
    const StTerrain::FWaterBedRule& LakeRule = Ctx.Beds[LakeBed];
    const StTerrain::FWaterBedRule& RiverRule = Ctx.Beds[RiverBed];

    const double LakeCenter = StTerrain::ZoneHeightM(Ctx, Lake->Params[0], Lake->Params[1]);
    TestTrue(FString::Printf(TEXT("lake centre height %.6f == bed_z %.6f"),
        LakeCenter, LakeRule.BedZM), std::fabs(LakeCenter - LakeRule.BedZM) <= 1e-6);

    const int32 RiverPointCount = (River->Params.Num() - 1) / 2;
    const double MouthX = River->Params[2 * (RiverPointCount - 1)];
    const double MouthY = River->Params[2 * (RiverPointCount - 1) + 1];
    const double MouthHeight = StTerrain::ZoneHeightM(Ctx, MouthX, MouthY);
    const double MouthSurface = StTerrain::ZoneSurfaceM(Ctx, RiverBed, MouthX, MouthY);
    TestTrue(FString::Printf(TEXT("river mouth height %.3f == bed_z %.3f"),
        MouthHeight, RiverRule.BedZM), std::fabs(MouthHeight - RiverRule.BedZM) <= 1e-3);
    TestTrue(FString::Printf(TEXT("river mouth channel %.3f below bank %.3f"),
        MouthHeight, MouthSurface), MouthHeight < MouthSurface - 0.5);

    const double R = StTerrain::StTerrainZonesWorldRadiusM;
    const double Step = 4.0;
    const int32 Steps = static_cast<int32>(std::llround(2.0 * R / Step));
    int32 AboveWater = 0;
    for (int32 Iy = 0; Iy <= Steps; ++Iy)
    {
        const double Y = -R + Iy * Step;
        for (int32 Ix = 0; Ix <= Steps; ++Ix)
        {
            const double X = -R + Ix * Step;
            if (!StTerrainZoneHeightTest::StTerrainZoneHeightTestInsideDisc(X, Y))
            {
                continue;
            }
            const double Height = StTerrain::ZoneHeightM(Ctx, X, Y);
            if (StTerrain::StTerrainZonesContainsPoint(*Lake, X, Y)
                && Height > LakeRule.SurfaceZM + 1e-6)
            {
                if (AboveWater < 5)
                {
                    AddError(FString::Printf(TEXT("lake floor %.3f above surface at (%.0f,%.0f)"),
                        Height, X, Y));
                }
                ++AboveWater;
            }
            if (StTerrain::StTerrainZonesContainsPoint(*River, X, Y)
                && Height > StTerrain::ZoneSurfaceM(Ctx, RiverBed, X, Y) + 1e-6)
            {
                if (AboveWater < 5)
                {
                    AddError(FString::Printf(TEXT("river bed %.3f above surface at (%.0f,%.0f)"),
                        Height, X, Y));
                }
                ++AboveWater;
            }
        }
    }
    TestEqual(TEXT("lake and river floors stay below the local water surface"), AboveWater, 0);
    AddInfo(FString::Printf(TEXT("GEN-2e lake depth %.2f m, river mouth depth %.2f m"),
        LakeRule.SurfaceZM - LakeCenter, MouthSurface - MouthHeight));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZoneHeightNoStepsTest,
    "Game.Terrain.ZoneHeightNoSteps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZoneHeightNoStepsTest::RunTest(const FString&)
{
    TArray<StTerrain::FZoneDef> ZonesStorage;
    StTerrain::FZoneHeightCtx Ctx;
    if (!StTerrainZoneHeightTest::StTerrainZoneHeightTestLoadCtx(*this, ZonesStorage, Ctx))
    {
        return false;
    }
    const double R = StTerrain::StTerrainZonesWorldRadiusM;
    const double Step = 4.0;
    const int32 Steps = static_cast<int32>(std::llround(2.0 * R / Step));
    const int32 Side = Steps + 1;
    TArray<double> Heights;
    TArray<uint8> Inside;
    Heights.SetNumZeroed(Side * Side);
    Inside.SetNumZeroed(Side * Side);
    for (int32 Iy = 0; Iy <= Steps; ++Iy)
    {
        for (int32 Ix = 0; Ix <= Steps; ++Ix)
        {
            const double X = -R + Ix * Step;
            const double Y = -R + Iy * Step;
            if (!StTerrainZoneHeightTest::StTerrainZoneHeightTestInsideDisc(X, Y))
            {
                continue;
            }
            Inside[Iy * Side + Ix] = 1;
            Heights[Iy * Side + Ix] = StTerrain::ZoneHeightM(Ctx, X, Y);
        }
    }
    double MaxGradient = 0.0;
    double MaxX = 0.0;
    double MaxY = 0.0;
    for (int32 Iy = 0; Iy <= Steps; ++Iy)
    {
        for (int32 Ix = 0; Ix <= Steps; ++Ix)
        {
            const int32 Here = Iy * Side + Ix;
            if (Inside[Here] == 0)
            {
                continue;
            }
            if (Ix + 1 <= Steps && Inside[Here + 1] != 0)
            {
                const double G = std::fabs(Heights[Here + 1] - Heights[Here]) / Step;
                if (G > MaxGradient)
                {
                    MaxGradient = G;
                    MaxX = -R + Ix * Step;
                    MaxY = -R + Iy * Step;
                }
            }
            if (Iy + 1 <= Steps && Inside[Here + Side] != 0)
            {
                const double G = std::fabs(Heights[Here + Side] - Heights[Here]) / Step;
                if (G > MaxGradient)
                {
                    MaxGradient = G;
                    MaxX = -R + Ix * Step;
                    MaxY = -R + Iy * Step;
                }
            }
        }
    }
    // Threshold comes from the data: the steepest blend ramp any rule can have,
    // (peak_m / blend_m), doubled as the gate allows.
    double Threshold = 0.0;
    for (const TPair<FString, float>& Pair : Ctx.BlendByZone)
    {
        if (Pair.Value <= 0.0f)
        {
            continue;
        }
        const StTerrain::FHeightRule* Rule = StTerrainZoneHeightTest::StTerrainZoneHeightTestRule(
            Ctx, *Pair.Key);
        if (Rule != nullptr)
        {
            Threshold = FMath::Max(Threshold, static_cast<double>(Rule->PeakM) / Pair.Value);
        }
    }
    Threshold *= 2.0;
    TestTrue(TEXT("at least one blended rule provides the threshold"), Threshold > 0.0);
    TestTrue(FString::Printf(TEXT("max gradient %.3f m/m at (%.0f,%.0f) <= data threshold %.3f m/m"),
        MaxGradient, MaxX, MaxY, Threshold), MaxGradient <= Threshold);
    AddInfo(FString::Printf(TEXT("GEN-2e max gradient %.3f m/m at (%.0f,%.0f), threshold %.3f m/m"),
        MaxGradient, MaxX, MaxY, Threshold));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainZoneHeightGen1UntouchedTest,
    "Game.Terrain.ZoneHeightGen1Untouched",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainZoneHeightGen1UntouchedTest::RunTest(const FString&)
{
    StTerrain::FChunkParams Params;
    Params.Seed = 1337;
    Params.Cells = 32;
    Params.CellSizeCm = 100.0f;
    Params.AmplitudeCm = 800.0f;
    Params.Coord = FIntPoint(0, 0);
    const uint64 Hash = StTerrain::HashChunk(StTerrain::BuildChunkMesh(Params));
    TestEqual(FString::Printf(TEXT("GEN-1 HashChunk(1337,(0,0)) = %llu, expected 14728171355113804687"),
        static_cast<unsigned long long>(Hash)), Hash, 14728171355113804687ull);
    return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
