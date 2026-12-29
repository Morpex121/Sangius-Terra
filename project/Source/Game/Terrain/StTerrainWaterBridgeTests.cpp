// GEN-1b gates: water descriptors -> SPH REST volume bridge. Pure core, no UObject.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Runes/FieldState.h"
#include "Runes/WaterSphCore.h"
#include "Terrain/StTerrainWaterBridge.h"

namespace StTerrainWaterBridgeTest
{
    StTerrain::FChunkParams MakeBridgeParams(int32 Seed)
    {
        StTerrain::FChunkParams P;
        P.Seed = Seed;
        P.Cells = 32;
        P.CellSizeCm = 100.0f;
        P.AmplitudeCm = 800.0f;
        P.Coord = FIntPoint(0, 0);
        return P;
    }

    float BridgeMeshMaxZ(const StTerrain::FChunkMesh& Mesh)
    {
        float MaxZ = -BIG_NUMBER;
        for (const FVector& V : Mesh.Verts)
        {
            MaxZ = FMath::Max(MaxZ, V.Z);
        }
        return MaxZ;
    }

    // Independent depth sum: every mesh cell whose world center lies inside a
    // descriptor contributes area * depth when depth > DepthFloorCm.
    double BridgeExpectedVolumeCm3(
        const StTerrain::FChunkParams& Params,
        const StTerrain::FChunkMesh& Mesh,
        const TArray<StTerrain::FWaterVolumeDescriptor>& Descs,
        float DepthFloorCm)
    {
        const int32 Cells = Params.Cells;
        const int32 Width = Cells + 1;
        const float CellSize = Params.CellSizeCm;
        const float OriginX = static_cast<float>(Params.Coord.X) * Cells * CellSize;
        const float OriginY = static_cast<float>(Params.Coord.Y) * Cells * CellSize;
        const double CellArea = static_cast<double>(CellSize) * static_cast<double>(CellSize);

        double VolumeCm3 = 0.0;
        for (int32 Iy = 0; Iy < Cells; ++Iy)
        {
            for (int32 Ix = 0; Ix < Cells; ++Ix)
            {
                const float CenterX = OriginX + (static_cast<float>(Ix) + 0.5f) * CellSize;
                const float CenterY = OriginY + (static_cast<float>(Iy) + 0.5f) * CellSize;

                bool bInside = false;
                float SurfaceZ = 0.0f;
                for (const StTerrain::FWaterVolumeDescriptor& D : Descs)
                {
                    if (CenterX >= D.BoundsCm.Min.X && CenterX < D.BoundsCm.Max.X &&
                        CenterY >= D.BoundsCm.Min.Y && CenterY < D.BoundsCm.Max.Y)
                    {
                        bInside = true;
                        SurfaceZ = D.SurfaceZCm;
                        break;
                    }
                }
                if (!bInside)
                {
                    continue;
                }

                const int32 A = Iy * Width + Ix;
                const int32 B = A + 1;
                const int32 C = A + Width;
                const int32 D = C + 1;
                const float Height = (Mesh.Verts[A].Z + Mesh.Verts[B].Z +
                                      Mesh.Verts[C].Z + Mesh.Verts[D].Z) * 0.25f;
                const float Depth = SurfaceZ - Height;
                if (Depth > DepthFloorCm)
                {
                    VolumeCm3 += CellArea * static_cast<double>(Depth);
                }
            }
        }
        return VolumeCm3;
    }

    TArray<StTerrain::FWaterBody> BridgeBuildBodies(
        const StTerrain::FChunkParams& Params,
        const StTerrain::FChunkMesh& Mesh,
        float DepthFloorCm,
        TArray<StTerrain::FWaterVolumeDescriptor>& OutDescs)
    {
        const float SeaLevel = BridgeMeshMaxZ(Mesh) + 100.0f; // above every cell
        OutDescs = StTerrain::BuildWaterDescriptors(Params, Mesh, SeaLevel);
        return StTerrain::BuildWaterBodies(OutDescs, Mesh, DepthFloorCm);
    }
}

// 1. Mass: Sum(Volume.MassKg) == rho * sum(cell area * depth), relative 1e-6.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWaterBridgeMassTest,
    "Game.Terrain.WaterBridgeMass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWaterBridgeMassTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainWaterBridgeTest;
    const StTerrain::FChunkParams P = MakeBridgeParams(1337);
    const StTerrain::FChunkMesh Mesh = StTerrain::BuildChunkMesh(P);
    const float DepthFloorCm = 0.0f;

    TArray<StTerrain::FWaterVolumeDescriptor> Descs;
    const TArray<StTerrain::FWaterBody> Bodies = BridgeBuildBodies(P, Mesh, DepthFloorCm, Descs);

    if (!TestTrue(TEXT("at least one descriptor"), Descs.Num() > 0))
    {
        return false;
    }
    if (!TestTrue(TEXT("at least one water body"), Bodies.Num() > 0))
    {
        return false;
    }

    const double Rho = EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3;
    const double ExpectedCm3 = BridgeExpectedVolumeCm3(P, Mesh, Descs, DepthFloorCm);
    const double ExpectedKg = Rho * (ExpectedCm3 * 1.0e-6);

    double SumMassKg = 0.0;
    for (const StTerrain::FWaterBody& Body : Bodies)
    {
        SumMassKg += Body.Volume.MassKg;
    }

    AddInfo(FString::Printf(TEXT("GEN-1b descriptors=%d bodies=%d volume=%.3f cm3 expectedMass=%.6f kg sumMass=%.6f kg"),
        Descs.Num(), Bodies.Num(), ExpectedCm3, ExpectedKg, SumMassKg));

    TestTrue(TEXT("descriptors cover water"), ExpectedCm3 > 0.0);
    TestTrue(TEXT("sum mass matches rho * cell volume (1e-6 rel)"),
        FMath::Abs(SumMassKg - ExpectedKg) <= 1.0e-6 * FMath::Abs(ExpectedKg));
    return true;
}

// 2. Density: Volume.DensityKgM3 comes from the catalog single source.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWaterBridgeDensityTest,
    "Game.Terrain.WaterBridgeDensitySource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWaterBridgeDensityTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainWaterBridgeTest;
    const StTerrain::FChunkParams P = MakeBridgeParams(1337);
    const StTerrain::FChunkMesh Mesh = StTerrain::BuildChunkMesh(P);

    TArray<StTerrain::FWaterVolumeDescriptor> Descs;
    const TArray<StTerrain::FWaterBody> Bodies = BridgeBuildBodies(P, Mesh, 0.0f, Descs);
    if (!TestTrue(TEXT("at least one water body"), Bodies.Num() > 0))
    {
        return false;
    }

    const float CatalogRho = EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3;
    bool bAllFromCatalog = true;
    bool bAllPositive = true;
    for (const StTerrain::FWaterBody& Body : Bodies)
    {
        bAllFromCatalog = bAllFromCatalog && (Body.Volume.DensityKgM3 == CatalogRho);
        bAllPositive = bAllPositive && (Body.Volume.DensityKgM3 > 0.0f);
    }
    TestTrue(TEXT("every body density == ReferenceFor(Water)"), bAllFromCatalog);
    TestTrue(TEXT("every body density > 0"), bAllPositive);
    AddInfo(FString::Printf(TEXT("GEN-1b catalog rho=%.3f kg/m3"), CatalogRho));
    return true;
}

// 3. No grains: apply sets the REST volume and boundary, spawns no particles.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWaterBridgeNoGrainsTest,
    "Game.Terrain.WaterBridgeNoGrains",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWaterBridgeNoGrainsTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainWaterBridgeTest;
    const StTerrain::FChunkParams P = MakeBridgeParams(1337);
    const StTerrain::FChunkMesh Mesh = StTerrain::BuildChunkMesh(P);

    TArray<StTerrain::FWaterVolumeDescriptor> Descs;
    const TArray<StTerrain::FWaterBody> Bodies = BridgeBuildBodies(P, Mesh, 0.0f, Descs);
    if (!TestTrue(TEXT("at least one water body"), Bodies.Num() > 0))
    {
        return false;
    }

    WaterSph::FCore Core;
    int32 Skipped = -1;
    const int32 Applied = StTerrain::ApplyWaterBodiesToCore(Core, Bodies, Skipped);

    TestTrue(TEXT("applied a body"), Applied != INDEX_NONE);
    TestEqual(TEXT("no grains in the core"), Core.ParticleCount(), 0);
    TestTrue(TEXT("REST volume mass > 0"), Core.GetVolume().MassKg > 0.0);
    TestTrue(TEXT("boundary is set"), Core.HasBoundary());
    TestEqual(TEXT("skipped == bodies - 1"), Skipped, (Bodies.Num() > 1) ? Bodies.Num() - 1 : 0);
    TestEqual(TEXT("applied body is the heaviest"),
        Core.GetVolume().MassKg, Bodies[Applied].Volume.MassKg, 1.0e-9);
    return true;
}

// 4. Determinism: same seed twice -> identical mass and bounds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWaterBridgeDeterminismTest,
    "Game.Terrain.WaterBridgeDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWaterBridgeDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainWaterBridgeTest;
    const StTerrain::FChunkParams P = MakeBridgeParams(1337);

    const StTerrain::FChunkMesh MeshA = StTerrain::BuildChunkMesh(P);
    const StTerrain::FChunkMesh MeshB = StTerrain::BuildChunkMesh(P);
    TArray<StTerrain::FWaterVolumeDescriptor> DescsA;
    TArray<StTerrain::FWaterVolumeDescriptor> DescsB;
    const TArray<StTerrain::FWaterBody> BodiesA = BridgeBuildBodies(P, MeshA, 0.0f, DescsA);
    const TArray<StTerrain::FWaterBody> BodiesB = BridgeBuildBodies(P, MeshB, 0.0f, DescsB);

    if (!TestTrue(TEXT("at least one water body"), BodiesA.Num() > 0))
    {
        return false;
    }
    if (!TestEqual(TEXT("same body count"), BodiesA.Num(), BodiesB.Num()))
    {
        return false;
    }

    bool bSameMass = true;
    bool bSameBounds = true;
    for (int32 Index = 0; Index < BodiesA.Num(); ++Index)
    {
        bSameMass = bSameMass && (BodiesA[Index].Volume.MassKg == BodiesB[Index].Volume.MassKg);
        bSameBounds = bSameBounds && (BodiesA[Index].Volume.Bounds == BodiesB[Index].Volume.Bounds);
    }
    TestTrue(TEXT("same seed -> identical mass"), bSameMass);
    TestTrue(TEXT("same seed -> identical bounds"), bSameBounds);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
