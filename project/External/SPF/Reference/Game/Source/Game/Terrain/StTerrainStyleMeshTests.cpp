// GEN-2n gates: procedural low-poly style meshes (pure core, no UObject).
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainStyleMesh.h"

// 1. Vertex budgets per LOD hold for every seed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleMeshBudgetsTest,
    "Game.Terrain.StyleMeshBudgets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleMeshBudgetsTest::RunTest(const FString& Parameters)
{
    const int32 Seeds[] = { 1337, 4242, 9001, 7 };
    for (const int32 Seed : Seeds)
    {
        const StTerrain::FStyleMesh Tree0 = StTerrain::BuildStyleTree(Seed, 0);
        const StTerrain::FStyleMesh Tree1 = StTerrain::BuildStyleTree(Seed, 1);
        const StTerrain::FStyleMesh Tree2 = StTerrain::BuildStyleTree(Seed, 2);
        const StTerrain::FStyleMesh Grass0 = StTerrain::BuildStyleGrassClump(Seed, 0);
        const StTerrain::FStyleMesh Grass1 = StTerrain::BuildStyleGrassClump(Seed, 1);

        TestTrue(FString::Printf(TEXT("tree LOD0 <= 300 verts (seed %d)"), Seed),
            Tree0.Verts.Num() <= 300);
        TestTrue(FString::Printf(TEXT("tree LOD1 <= 80 verts (seed %d)"), Seed),
            Tree1.Verts.Num() <= 80);
        TestTrue(FString::Printf(TEXT("tree LOD2 == 4 billboard verts (seed %d)"), Seed),
            Tree2.Verts.Num() == 4);
        TestTrue(FString::Printf(TEXT("grass LOD0 <= 30 verts (seed %d)"), Seed),
            Grass0.Verts.Num() <= 30);
        TestTrue(FString::Printf(TEXT("grass LOD1 == 8 crossed-quad verts (seed %d)"), Seed),
            Grass1.Verts.Num() == 8);
    }

    const StTerrain::FStyleMesh Tree0 = StTerrain::BuildStyleTree(1337, 0);
    const StTerrain::FStyleMesh Tree1 = StTerrain::BuildStyleTree(1337, 1);
    const StTerrain::FStyleMesh Tree2 = StTerrain::BuildStyleTree(1337, 2);
    const StTerrain::FStyleMesh Grass0 = StTerrain::BuildStyleGrassClump(1337, 0);
    const StTerrain::FStyleMesh Grass1 = StTerrain::BuildStyleGrassClump(1337, 1);
    AddInfo(FString::Printf(TEXT("Seed=1337 tree verts LOD0/1/2 = %d/%d/%d tris = %d/%d/%d"),
        Tree0.Verts.Num(), Tree1.Verts.Num(), Tree2.Verts.Num(),
        Tree0.Tris.Num(), Tree1.Tris.Num(), Tree2.Tris.Num()));
    AddInfo(FString::Printf(TEXT("Seed=1337 grass verts LOD0/1 = %d/%d tris = %d/%d"),
        Grass0.Verts.Num(), Grass1.Verts.Num(), Grass0.Tris.Num(), Grass1.Tris.Num()));
    return true;
}

// 2. Determinism: same seed -> same hash; different seed -> different hash.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleMeshDeterminismTest,
    "Game.Terrain.StyleMeshDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleMeshDeterminismTest::RunTest(const FString& Parameters)
{
    for (int32 Lod = 0; Lod <= 2; ++Lod)
    {
        const StTerrain::FStyleMesh A = StTerrain::BuildStyleTree(1337, Lod);
        const StTerrain::FStyleMesh B = StTerrain::BuildStyleTree(1337, Lod);
        TestEqual(FString::Printf(TEXT("tree LOD%d same seed -> identical hash"), Lod),
            StTerrain::HashStyleMesh(A), StTerrain::HashStyleMesh(B));
    }
    for (int32 Lod = 0; Lod <= 1; ++Lod)
    {
        const StTerrain::FStyleMesh A = StTerrain::BuildStyleGrassClump(1337, Lod);
        const StTerrain::FStyleMesh B = StTerrain::BuildStyleGrassClump(1337, Lod);
        TestEqual(FString::Printf(TEXT("grass LOD%d same seed -> identical hash"), Lod),
            StTerrain::HashStyleMesh(A), StTerrain::HashStyleMesh(B));
    }

    const StTerrain::FStyleMesh TreeA = StTerrain::BuildStyleTree(1337, 0);
    const StTerrain::FStyleMesh TreeC = StTerrain::BuildStyleTree(4242, 0);
    TestNotEqual(TEXT("tree different seed -> different hash"),
        StTerrain::HashStyleMesh(TreeA), StTerrain::HashStyleMesh(TreeC));
    const StTerrain::FStyleMesh GrassA = StTerrain::BuildStyleGrassClump(1337, 0);
    const StTerrain::FStyleMesh GrassC = StTerrain::BuildStyleGrassClump(4242, 0);
    TestNotEqual(TEXT("grass different seed -> different hash"),
        StTerrain::HashStyleMesh(GrassA), StTerrain::HashStyleMesh(GrassC));

    AddInfo(FString::Printf(TEXT("StyleTree Seed=1337 LOD0 hash = %llu"),
        static_cast<unsigned long long>(StTerrain::HashStyleMesh(StTerrain::BuildStyleTree(1337, 0)))));
    AddInfo(FString::Printf(TEXT("StyleTree Seed=1337 LOD1 hash = %llu"),
        static_cast<unsigned long long>(StTerrain::HashStyleMesh(StTerrain::BuildStyleTree(1337, 1)))));
    AddInfo(FString::Printf(TEXT("StyleTree Seed=1337 LOD2 hash = %llu"),
        static_cast<unsigned long long>(StTerrain::HashStyleMesh(StTerrain::BuildStyleTree(1337, 2)))));
    AddInfo(FString::Printf(TEXT("StyleGrass Seed=1337 LOD0 hash = %llu"),
        static_cast<unsigned long long>(StTerrain::HashStyleMesh(StTerrain::BuildStyleGrassClump(1337, 0)))));
    AddInfo(FString::Printf(TEXT("StyleGrass Seed=1337 LOD1 hash = %llu"),
        static_cast<unsigned long long>(StTerrain::HashStyleMesh(StTerrain::BuildStyleGrassClump(1337, 1)))));
    return true;
}

// 3. Validity: index range, finite values, unit normals, non-degenerate triangles.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleMeshValidTest,
    "Game.Terrain.StyleMeshValid",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleMeshValidTest::RunTest(const FString& Parameters)
{
    auto Validate = [this](const TCHAR* Name, const StTerrain::FStyleMesh& M)
    {
        int32 Bad = 0;
        FString FirstError;
        auto Fail = [&](const FString& Msg)
        {
            if (Bad == 0)
            {
                FirstError = Msg;
            }
            ++Bad;
        };

        if (M.Verts.Num() != M.Normals.Num() || M.Verts.Num() != M.UV.Num())
        {
            Fail(TEXT("array size mismatch"));
        }
        if (M.Tris.Num() == 0 || M.Tris.Num() % 3 != 0)
        {
            Fail(TEXT("triangle count not a positive multiple of 3"));
        }
        for (int32 I = 0; I < M.Verts.Num(); ++I)
        {
            const FVector3f& V = M.Verts[I];
            const FVector3f& N = M.Normals[I];
            const FVector2f& U = M.UV[I];
            if (!FMath::IsFinite(V.X) || !FMath::IsFinite(V.Y) || !FMath::IsFinite(V.Z))
            {
                Fail(FString::Printf(TEXT("non-finite vertex %d"), I));
            }
            if (!FMath::IsFinite(N.X) || !FMath::IsFinite(N.Y) || !FMath::IsFinite(N.Z))
            {
                Fail(FString::Printf(TEXT("non-finite normal %d"), I));
            }
            if (!FMath::IsFinite(U.X) || !FMath::IsFinite(U.Y))
            {
                Fail(FString::Printf(TEXT("non-finite uv %d"), I));
            }
            const double Len = FMath::Sqrt(static_cast<double>(N.X) * N.X
                + static_cast<double>(N.Y) * N.Y + static_cast<double>(N.Z) * N.Z);
            if (FMath::Abs(Len - 1.0) > 1e-3)
            {
                Fail(FString::Printf(TEXT("normal %d not unit (len %.6f)"), I, Len));
            }
        }
        for (int32 I = 0; I + 2 < M.Tris.Num(); I += 3)
        {
            const int32 A = M.Tris[I];
            const int32 B = M.Tris[I + 1];
            const int32 C = M.Tris[I + 2];
            if (!M.Verts.IsValidIndex(A) || !M.Verts.IsValidIndex(B) || !M.Verts.IsValidIndex(C))
            {
                Fail(FString::Printf(TEXT("triangle %d index out of range"), I / 3));
                continue;
            }
            const FVector3f AB = M.Verts[B] - M.Verts[A];
            const FVector3f AC = M.Verts[C] - M.Verts[A];
            const FVector3f Cross(
                AB.Y * AC.Z - AB.Z * AC.Y,
                AB.Z * AC.X - AB.X * AC.Z,
                AB.X * AC.Y - AB.Y * AC.X);
            const float Area = 0.5f * Cross.Size();
            if (!(Area > 1e-4f))
            {
                Fail(FString::Printf(TEXT("triangle %d degenerate (area %.8f)"), I / 3, Area));
            }
        }

        TestEqual(FString::Printf(TEXT("%s validity failures"), Name), Bad, 0);
        if (Bad > 0)
        {
            AddError(FString::Printf(TEXT("%s first failure: %s"), Name, *FirstError));
        }
        AddInfo(FString::Printf(TEXT("%s verts=%d tris=%d"), Name, M.Verts.Num(), M.Tris.Num()));
    };

    for (const int32 Seed : { 1337, 4242 })
    {
        Validate(*FString::Printf(TEXT("tree seed %d LOD0"), Seed), StTerrain::BuildStyleTree(Seed, 0));
        Validate(*FString::Printf(TEXT("tree seed %d LOD1"), Seed), StTerrain::BuildStyleTree(Seed, 1));
        Validate(*FString::Printf(TEXT("tree seed %d LOD2"), Seed), StTerrain::BuildStyleTree(Seed, 2));
        Validate(*FString::Printf(TEXT("grass seed %d LOD0"), Seed), StTerrain::BuildStyleGrassClump(Seed, 0));
        Validate(*FString::Printf(TEXT("grass seed %d LOD1"), Seed), StTerrain::BuildStyleGrassClump(Seed, 1));
    }
    return true;
}

// 4. Bounds at Seed 1337, scale 1.0: tree height / canopy width / grass height.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleMeshBoundsTest,
    "Game.Terrain.StyleMeshBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleMeshBoundsTest::RunTest(const FString& Parameters)
{
    const StTerrain::FStyleMesh Tree = StTerrain::BuildStyleTree(1337, 0);
    float MinZ = TNumericLimits<float>::Max();
    float MaxZ = TNumericLimits<float>::Lowest();
    for (const FVector3f& V : Tree.Verts)
    {
        MinZ = FMath::Min(MinZ, V.Z);
        MaxZ = FMath::Max(MaxZ, V.Z);
    }
    const float TreeHeight = MaxZ - MinZ;
    float MaxRad2 = 0.0f;
    for (const FVector3f& V : Tree.Verts)
    {
        if (V.Z > MinZ + 0.4f * TreeHeight)
        {
            MaxRad2 = FMath::Max(MaxRad2, V.X * V.X + V.Y * V.Y);
        }
    }
    const float CanopyWidth = 2.0f * FMath::Sqrt(MaxRad2);

    TestTrue(FString::Printf(TEXT("tree height %.2f cm in [600, 1100]"), TreeHeight),
        TreeHeight >= 600.0f && TreeHeight <= 1100.0f);
    TestTrue(FString::Printf(TEXT("canopy width %.2f cm in [250, 600]"), CanopyWidth),
        CanopyWidth >= 250.0f && CanopyWidth <= 600.0f);

    const StTerrain::FStyleMesh Grass = StTerrain::BuildStyleGrassClump(1337, 0);
    float GrassMin = TNumericLimits<float>::Max();
    float GrassMax = TNumericLimits<float>::Lowest();
    for (const FVector3f& V : Grass.Verts)
    {
        GrassMin = FMath::Min(GrassMin, V.Z);
        GrassMax = FMath::Max(GrassMax, V.Z);
    }
    const float GrassHeight = GrassMax - GrassMin;
    TestTrue(FString::Printf(TEXT("grass height %.2f cm in [20, 60]"), GrassHeight),
        GrassHeight >= 20.0f && GrassHeight <= 60.0f);

    AddInfo(FString::Printf(TEXT("Seed=1337 tree height=%.2f cm canopy width=%.2f cm; grass height=%.2f cm"),
        TreeHeight, CanopyWidth, GrassHeight));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
