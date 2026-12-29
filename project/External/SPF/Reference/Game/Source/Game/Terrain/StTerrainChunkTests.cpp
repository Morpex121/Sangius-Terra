// GEN-1 gates: deterministic terrain chunk core. Pure heightfield, no UObject.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainChunk.h"

namespace StTerrainTest
{
    StTerrain::FChunkParams MakeParams(int32 Seed, int32 CoordX, int32 CoordY)
    {
        StTerrain::FChunkParams P;
        P.Seed = Seed;
        P.Cells = 32;
        P.CellSizeCm = 100.0f;
        P.AmplitudeCm = 800.0f;
        P.Coord = FIntPoint(CoordX, CoordY);
        return P;
    }
}

// 1. Determinism: same seed -> equal hash; different seed -> different hash.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainChunkDeterminismTest,
    "Game.Terrain.ChunkDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainChunkDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainTest;
    const StTerrain::FChunkMesh A = StTerrain::BuildChunkMesh(MakeParams(1337, 0, 0));
    const StTerrain::FChunkMesh B = StTerrain::BuildChunkMesh(MakeParams(1337, 0, 0));
    const StTerrain::FChunkMesh C = StTerrain::BuildChunkMesh(MakeParams(4242, 0, 0));

    TestEqual(TEXT("same seed -> identical hash"), StTerrain::HashChunk(A), StTerrain::HashChunk(B));
    TestNotEqual(TEXT("different seed -> different hash"), StTerrain::HashChunk(A), StTerrain::HashChunk(C));
    AddInfo(FString::Printf(TEXT("GEN-1 HashChunk Seed=1337 Coord=(0,0) = %llu"),
        static_cast<unsigned long long>(StTerrain::HashChunk(A))));
    return true;
}

// 2. Seam: shared edge heights of Coord and Coord+1 match to 1e-3 cm.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainChunkSeamTest,
    "Game.Terrain.ChunkSeam",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainChunkSeamTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainTest;
    const StTerrain::FChunkParams LeftParams = MakeParams(1337, 0, 0);
    const StTerrain::FChunkParams RightParams = MakeParams(1337, 1, 0);
    const StTerrain::FChunkMesh Left = StTerrain::BuildChunkMesh(LeftParams);
    const StTerrain::FChunkMesh Right = StTerrain::BuildChunkMesh(RightParams);

    const int32 Width = LeftParams.Cells + 1;
    TestEqual(TEXT("left vert count"), Left.Verts.Num(), Width * Width);
    TestEqual(TEXT("right vert count"), Right.Verts.Num(), Width * Width);

    bool bAllMatch = true;
    for (int32 Iy = 0; Iy < Width; ++Iy)
    {
        // Left chunk right column (Ix == Cells) vs right chunk left column (Ix == 0).
        const float LeftZ = Left.Verts[Iy * Width + LeftParams.Cells].Z;
        const float RightZ = Right.Verts[Iy * Width + 0].Z;
        if (FMath::Abs(LeftZ - RightZ) > 1.0e-3f)
        {
            bAllMatch = false;
        }
    }
    TestTrue(TEXT("shared edge heights match within 1e-3 cm"), bAllMatch);
    return true;
}

// 3. Water descriptors: inside chunk bounds, SurfaceZ == SeaLevel, area > 0.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainChunkWaterDescriptorsTest,
    "Game.Terrain.ChunkWaterDescriptors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainChunkWaterDescriptorsTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainTest;
    const StTerrain::FChunkParams P = MakeParams(1337, 0, 0);
    const StTerrain::FChunkMesh Mesh = StTerrain::BuildChunkMesh(P);

    float MaxZ = -BIG_NUMBER;
    for (const FVector& V : Mesh.Verts)
    {
        MaxZ = FMath::Max(MaxZ, V.Z);
    }
    const float SeaLevel = MaxZ + 100.0f; // above every cell -> full coverage
    const TArray<StTerrain::FWaterVolumeDescriptor> Descs =
        StTerrain::BuildWaterDescriptors(P, Mesh, SeaLevel);

    const float ChunkExtent = static_cast<float>(P.Cells) * P.CellSizeCm;
    bool bInBounds = true;
    bool bSurfaceOk = true;
    bool bAreaOk = true;
    float TotalArea = 0.0f;
    for (const StTerrain::FWaterVolumeDescriptor& D : Descs)
    {
        const FBox2D& B = D.BoundsCm;
        if (B.Min.X < -KINDA_SMALL_NUMBER || B.Min.Y < -KINDA_SMALL_NUMBER ||
            B.Max.X > ChunkExtent + KINDA_SMALL_NUMBER ||
            B.Max.Y > ChunkExtent + KINDA_SMALL_NUMBER)
        {
            bInBounds = false;
        }
        if (!FMath::IsNearlyEqual(D.SurfaceZCm, SeaLevel, 1.0e-3f))
        {
            bSurfaceOk = false;
        }
        const float Area = (B.Max.X - B.Min.X) * (B.Max.Y - B.Min.Y);
        TotalArea += Area;
        if (Area <= 0.0f)
        {
            bAreaOk = false;
        }
    }

    TestTrue(TEXT("at least one descriptor"), Descs.Num() > 0);
    TestTrue(TEXT("descriptor bounds inside chunk"), bInBounds);
    TestTrue(TEXT("SurfaceZ equals SeaLevel"), bSurfaceOk);
    TestTrue(TEXT("every descriptor area > 0"), bAreaOk);
    TestTrue(TEXT("sea above min yields positive total area"), TotalArea > 0.0f);
    return true;
}

// 4. Mesh validity: counts, no NaN, indices in range.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainChunkMeshValidTest,
    "Game.Terrain.ChunkMeshValid",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainChunkMeshValidTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainTest;
    const StTerrain::FChunkParams P = MakeParams(1337, 0, 0);
    const StTerrain::FChunkMesh Mesh = StTerrain::BuildChunkMesh(P);

    const int32 Width = P.Cells + 1;
    TestEqual(TEXT("vert count == (Cells+1)^2"), Mesh.Verts.Num(), Width * Width);
    TestEqual(TEXT("triangle count == 2*Cells^2"), Mesh.Tris.Num(), 2 * P.Cells * P.Cells * 3);
    TestEqual(TEXT("normal count == vert count"), Mesh.Normals.Num(), Width * Width);

    bool bNoNan = true;
    for (const FVector& V : Mesh.Verts)
    {
        if (V.ContainsNaN())
        {
            bNoNan = false;
        }
    }
    for (const FVector& N : Mesh.Normals)
    {
        if (N.ContainsNaN())
        {
            bNoNan = false;
        }
    }
    TestTrue(TEXT("no NaN in verts/normals"), bNoNan);

    const int32 VertCount = Mesh.Verts.Num();
    bool bIndexOk = true;
    for (const int32 Index : Mesh.Tris)
    {
        if (Index < 0 || Index >= VertCount)
        {
            bIndexOk = false;
        }
    }
    TestTrue(TEXT("all triangle indices in range"), bIndexOk);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
