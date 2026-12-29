// GEN-2b gates: chunked LOD rings, border stitching, determinism. Pure core.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainChunk.h"
#include "Terrain/StTerrainLod.h"

namespace StTerrainLodTest
{
    constexpr int32 StTerrainLodTestSeed = 1337;
    constexpr uint64 StTerrainLodTestGen1Hash = 14728171355113804687ull;

    // Border heights of one mesh side in ascending order (side: 0=W, 1=E, 2=S, 3=N).
    void StTerrainLodTestEdgeZ(const StTerrain::FChunkMesh& Mesh,
        const StTerrain::FChunkParams& Params, int32 Side, TArray<float>& OutZ)
    {
        const int32 Cells = Params.Cells;
        const int32 Width = Cells + 1;
        OutZ.Reset(Cells + 1);
        for (int32 Index = 0; Index <= Cells; ++Index)
        {
            int32 VertIndex = 0;
            if (Side == 0) { VertIndex = Index * Width + 0; }
            else if (Side == 1) { VertIndex = Index * Width + Cells; }
            else if (Side == 2) { VertIndex = 0 * Width + Index; }
            else { VertIndex = Cells * Width + Index; }
            OutZ.Add(Mesh.Verts[VertIndex].Z);
        }
    }

    // Max |Z_fine - Z_coarse_interp| over the shared E|W border, plus the world-Y
    // alignment error (fine vertex must land on the coarse segment it interpolates).
    float StTerrainLodTestSeamGap(FIntPoint FineCoord, FIntPoint CoarseCoord,
        float& OutAlignError)
    {
        const StTerrain::FChunkParams FineParams =
            StTerrain::MakeLodParams(StTerrainLodTestSeed, FineCoord, StTerrain::ClassifyChunk(FineCoord));
        const StTerrain::FChunkParams CoarseParams =
            StTerrain::MakeLodParams(StTerrainLodTestSeed, CoarseCoord, StTerrain::ClassifyChunk(CoarseCoord));
        const StTerrain::FChunkMesh FineMesh = StTerrain::BuildLodChunkMesh(StTerrainLodTestSeed, FineCoord);
        const StTerrain::FChunkMesh CoarseMesh = StTerrain::BuildLodChunkMesh(StTerrainLodTestSeed, CoarseCoord);

        TArray<float> FineZ;
        TArray<float> CoarseZ;
        StTerrainLodTestEdgeZ(FineMesh, FineParams, 1, FineZ);  // fine E border
        StTerrainLodTestEdgeZ(CoarseMesh, CoarseParams, 0, CoarseZ); // coarse W border

        const int32 CellsFine = FineParams.Cells;
        const int32 CellsCoarse = CoarseParams.Cells;
        const int32 Ratio = FMath::Max(CellsFine / CellsCoarse, 1);
        const float OriginYFine = static_cast<float>(FineCoord.Y) * 3200.0f;
        const float OriginYCoarse = static_cast<float>(CoarseCoord.Y) * 3200.0f;

        float MaxGap = 0.0f;
        OutAlignError = 0.0f;
        for (int32 Index = 0; Index <= CellsFine; ++Index)
        {
            int32 Seg = Index / Ratio;
            if (Seg >= CellsCoarse)
            {
                Seg = CellsCoarse - 1;
            }
            const float T = static_cast<float>(Index - Seg * Ratio) / static_cast<float>(Ratio);
            const float ZInterp = FMath::Lerp(CoarseZ[Seg], CoarseZ[Seg + 1], T);
            MaxGap = FMath::Max(MaxGap, FMath::Abs(FineZ[Index] - ZInterp));

            const float FineY = OriginYFine + static_cast<float>(Index) * FineParams.CellSizeCm;
            const float CoarseY = OriginYCoarse + (static_cast<float>(Seg) + T) * CoarseParams.CellSizeCm;
            OutAlignError = FMath::Max(OutAlignError, FMath::Abs(FineY - CoarseY));
        }
        return MaxGap;
    }
}

// 1. Ring classification and per-ring parameters.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLodClassifyTest,
    "Game.Terrain.LodClassify",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLodClassifyTest::RunTest(const FString& Parameters)
{
    using StTerrain::ClassifyChunk;
    using StTerrain::ELodRing;

    TestTrue(TEXT("anchor (0,0) is Near"), ClassifyChunk(FIntPoint(0, 0)) == ELodRing::Near);
    TestTrue(TEXT("chunk ~200 m is Mid"), ClassifyChunk(FIntPoint(6, 0)) == ELodRing::Mid);
    TestTrue(TEXT("chunk ~400 m is Far"), ClassifyChunk(FIntPoint(12, 0)) == ELodRing::Far);
    TestTrue(TEXT("chunk ~600 m is Outside"), ClassifyChunk(FIntPoint(18, 0)) == ELodRing::Outside);
    TestTrue(TEXT("exactly 96 m switches to Mid"), ClassifyChunk(FIntPoint(3, 0)) == ELodRing::Mid);
    TestTrue(TEXT("exactly 256 m switches to Far"), ClassifyChunk(FIntPoint(8, 0)) == ELodRing::Far);

    const StTerrain::FChunkParams Near = StTerrain::MakeLodParams(1337, FIntPoint(0, 0), ELodRing::Near);
    const StTerrain::FChunkParams Mid = StTerrain::MakeLodParams(1337, FIntPoint(0, 0), ELodRing::Mid);
    const StTerrain::FChunkParams Far = StTerrain::MakeLodParams(1337, FIntPoint(0, 0), ELodRing::Far);
    TestEqual(TEXT("Near cells"), Near.Cells, 16);
    TestEqual(TEXT("Near cell size"), Near.CellSizeCm, 200.0f);
    TestEqual(TEXT("Mid cells"), Mid.Cells, 8);
    TestEqual(TEXT("Mid cell size"), Mid.CellSizeCm, 400.0f);
    TestEqual(TEXT("Far cells"), Far.Cells, 4);
    TestEqual(TEXT("Far cell size"), Far.CellSizeCm, 800.0f);
    TestEqual(TEXT("Near chunk width cm"), static_cast<float>(Near.Cells) * Near.CellSizeCm, 3200.0f);
    TestEqual(TEXT("Mid chunk width cm"), static_cast<float>(Mid.Cells) * Mid.CellSizeCm, 3200.0f);
    TestEqual(TEXT("Far chunk width cm"), static_cast<float>(Far.Cells) * Far.CellSizeCm, 3200.0f);

    TestTrue(TEXT("Near has collision"), StTerrain::RingHasCollision(ELodRing::Near));
    TestFalse(TEXT("Mid has no collision"), StTerrain::RingHasCollision(ELodRing::Mid));
    TestFalse(TEXT("Far has no collision"), StTerrain::RingHasCollision(ELodRing::Far));
    return true;
}

// 2. Whole-disc budget: ring counts, vertex total, collision count.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLodBudgetTest,
    "Game.Terrain.LodBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLodBudgetTest::RunTest(const FString& Parameters)
{
    const StTerrain::FLodStats Stats = StTerrain::CountChunksByRing(528.0f);
    AddInfo(FString::Printf(TEXT("GEN-2b budget: Near=%d Mid=%d Far=%d TotalVerts=%d Collision=%d"),
        Stats.NearChunks, Stats.MidChunks, Stats.FarChunks, Stats.TotalVerts, Stats.CollisionChunks));

    TestTrue(TEXT("Near chunk count in 22..34"),
        Stats.NearChunks >= 22 && Stats.NearChunks <= 34);
    TestTrue(TEXT("Mid chunk count in 130..175"),
        Stats.MidChunks >= 130 && Stats.MidChunks <= 175);
    TestTrue(TEXT("Far chunk count in 520..700"),
        Stats.FarChunks >= 520 && Stats.FarChunks <= 700);
    TestTrue(TEXT("total vertices below 45000"), Stats.TotalVerts > 0 && Stats.TotalVerts < 45000);
    TestEqual(TEXT("collision chunks equal Near chunks"), Stats.CollisionChunks, Stats.NearChunks);
    return true;
}

// 3. Seam: fine border pulled onto the coarse edge, matched in world coordinates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLodSeamNoCracksTest,
    "Game.Terrain.LodSeamNoCracks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLodSeamNoCracksTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLodTest;

    const FIntPoint NearCoord(2, 0);   // 64 m  -> Near
    const FIntPoint MidCoord(3, 0);    // 96 m  -> Mid
    const FIntPoint MidFineCoord(7, 0); // 224 m -> Mid
    const FIntPoint FarCoord(8, 0);    // 256 m -> Far

    TestTrue(TEXT("pair Near|Mid is Near|Mid"),
        StTerrain::ClassifyChunk(NearCoord) == StTerrain::ELodRing::Near &&
        StTerrain::ClassifyChunk(MidCoord) == StTerrain::ELodRing::Mid);
    TestTrue(TEXT("pair Mid|Far is Mid|Far"),
        StTerrain::ClassifyChunk(MidFineCoord) == StTerrain::ELodRing::Mid &&
        StTerrain::ClassifyChunk(FarCoord) == StTerrain::ELodRing::Far);

    float AlignNearMid = 0.0f;
    const float GapNearMid = StTerrainLodTestSeamGap(NearCoord, MidCoord, AlignNearMid);
    float AlignMidFar = 0.0f;
    const float GapMidFar = StTerrainLodTestSeamGap(MidFineCoord, FarCoord, AlignMidFar);

    AddInfo(FString::Printf(TEXT("GEN-2b seam Near|Mid maxGap=%.6f cm align=%.6f"),
        GapNearMid, AlignNearMid));
    AddInfo(FString::Printf(TEXT("GEN-2b seam Mid|Far maxGap=%.6f cm align=%.6f"),
        GapMidFar, AlignMidFar));

    TestTrue(TEXT("Near|Mid fine vertices land on coarse segments (world coords)"),
        AlignNearMid < 1.0e-3f);
    TestTrue(TEXT("Near|Mid border gap below 1e-3 cm"), GapNearMid < 1.0e-3f);
    TestTrue(TEXT("Mid|Far fine vertices land on coarse segments (world coords)"),
        AlignMidFar < 1.0e-3f);
    TestTrue(TEXT("Mid|Far border gap below 1e-3 cm"), GapMidFar < 1.0e-3f);
    return true;
}

// 4. Determinism per ring on 5 chunks; Near Seed=1337 Coord(0,0) differs from GEN-1.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLodDeterminismTest,
    "Game.Terrain.LodDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLodDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLodTest;

    const FIntPoint NearCoords[5] = {
        FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1)};
    const FIntPoint MidCoords[5] = {
        FIntPoint(4, 0), FIntPoint(5, 0), FIntPoint(-4, 0), FIntPoint(0, 4), FIntPoint(0, -4)};
    const FIntPoint FarCoords[5] = {
        FIntPoint(9, 0), FIntPoint(10, 0), FIntPoint(-9, 0), FIntPoint(0, 9), FIntPoint(0, -9)};

    bool bAllEqual = true;
    auto CheckRing = [&bAllEqual](const FIntPoint* Coords)
    {
        for (int32 Index = 0; Index < 5; ++Index)
        {
            const uint64 HashA = StTerrain::HashChunk(StTerrain::BuildLodChunkMesh(StTerrainLodTestSeed, Coords[Index]));
            const uint64 HashB = StTerrain::HashChunk(StTerrain::BuildLodChunkMesh(StTerrainLodTestSeed, Coords[Index]));
            if (HashA != HashB)
            {
                bAllEqual = false;
            }
        }
    };
    CheckRing(NearCoords);
    CheckRing(MidCoords);
    CheckRing(FarCoords);

    const uint64 NearOriginHash = StTerrain::HashChunk(
        StTerrain::BuildLodChunkMesh(StTerrainLodTestSeed, FIntPoint(0, 0)));
    AddInfo(FString::Printf(TEXT("GEN-2b LodNearHash Seed=1337 Coord=(0,0) = %llu"),
        static_cast<unsigned long long>(NearOriginHash)));
    AddInfo(FString::Printf(TEXT("GEN-1 HashChunk Seed=1337 Coord=(0,0) = %llu (32x100 grid, expected different)"),
        static_cast<unsigned long long>(StTerrainLodTestGen1Hash)));

    TestTrue(TEXT("two runs give identical hashes in all 3 rings"), bAllEqual);
    TestNotEqual(TEXT("LOD Near hash differs from GEN-1 grid hash"), NearOriginHash, StTerrainLodTestGen1Hash);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
