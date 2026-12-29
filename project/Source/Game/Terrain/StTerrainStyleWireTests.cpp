// GEN-2o gates: GEN-2n style meshes wired into the ISM layers as runtime
// UStaticMesh (BuildFromMeshDescriptions, fast build, no collision).
// Counts are measured on the live meshes, never pinned; the budget gate derives
// its cap from the S36 content-mesh measurement (493M grass + 36M tree tris).
// Unity discipline: StTerrainStyleWireTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshResources.h"
#include "Terrain/StTerrainInstances.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainScatter.h"
#include "Terrain/StTerrainStyleMesh.h"
#include "Terrain/StTerrainStyleMeshAsset.h"
#include "Terrain/StTerrainWorld.h"

namespace StTerrainStyleWireTest
{
    constexpr int32 StTerrainStyleWireSeed = 1337;
    constexpr float StTerrainStyleWireRadiusM = 512.0f;

    AStTerrainWorld* StTerrainStyleWireSpawn(UWorld* World)
    {
        if (!World)
        {
            return nullptr;
        }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AStTerrainWorld* Actor = World->SpawnActor<AStTerrainWorld>(
            FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Actor)
        {
            return nullptr;
        }
        Actor->Seed = StTerrainStyleWireSeed;
        Actor->RadiusM = StTerrainStyleWireRadiusM;
        Actor->BuildWorld();
        return Actor;
    }

    int32 StTerrainStyleWireMeshTris(const UStaticMesh* Mesh)
    {
        if (Mesh == nullptr || Mesh->GetRenderData() == nullptr
            || Mesh->GetRenderData()->LODResources.Num() == 0)
        {
            return INDEX_NONE;
        }
        return Mesh->GetRenderData()->LODResources[0].GetNumTriangles();
    }

    bool StTerrainStyleWireIsStyleMesh(const UStaticMesh* Mesh, const TCHAR* PoolPrefix)
    {
        return Mesh != nullptr && Mesh->GetName().Contains(PoolPrefix);
    }

    const TCHAR* StTerrainStyleWireRingName(StTerrain::ELodRing Ring)
    {
        switch (Ring)
        {
        case StTerrain::ELodRing::Near: { return TEXT("Near"); }
        case StTerrain::ELodRing::Mid: { return TEXT("Mid"); }
        case StTerrain::ELodRing::Far: { return TEXT("Far"); }
        default: { return TEXT("Outside"); }
        }
    }
}

// 1. Grass Near layers (LOD0) carry the style mesh: <= 30 tris per instance.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleWireGrassTrisTest,
    "Game.Terrain.StyleWireGrassTris",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleWireGrassTrisTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainStyleWireTest;
    CreatureFightFixture::FWorld World(TEXT("StTerrainStyleWireGrassTris"));
    AStTerrainWorld* Terrain = StTerrainStyleWireSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }

    const int32 CoreLod0Tris = StTerrain::BuildStyleGrassClump(
        StTerrain::StTerrainStyleMeshSeed, 0).Tris.Num() / 3;
    const int32 CoreLod1Tris = StTerrain::BuildStyleGrassClump(
        StTerrain::StTerrainStyleMeshSeed, 1).Tris.Num() / 3;

    int32 NearLayers = 0;
    int32 MidLayers = 0;
    int32 NearInstances = 0;
    int32 BadMesh = 0;
    int32 BadTris = 0;
    int32 MaxTris = 0;
    for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
    {
        FString Pool;
        StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count) || Pool != TEXT("grass"))
        {
            continue;
        }
        UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
        UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
        const int32 Tris = StTerrainStyleWireMeshTris(Mesh);
        if (!StTerrainStyleWireIsStyleMesh(Mesh, TEXT("StStyleGrass")))
        {
            ++BadMesh;
            AddError(FString::Printf(TEXT("grass layer %d (%s) is not a style mesh: %s"),
                Index, StTerrainStyleWireRingName(Ring), Mesh ? *Mesh->GetPathName() : TEXT("<null>")));
            continue;
        }
        const int32 ExpectedTris = (Ring == StTerrain::ELodRing::Near)
            ? CoreLod0Tris : CoreLod1Tris;
        if (Tris != ExpectedTris)
        {
            ++BadTris;
            AddError(FString::Printf(TEXT("grass %s mesh tris %d != core %d"),
                StTerrainStyleWireRingName(Ring), Tris, ExpectedTris));
        }
        if (Ring == StTerrain::ELodRing::Near)
        {
            ++NearLayers;
            NearInstances += Count;
            MaxTris = FMath::Max(MaxTris, Tris);
        }
        else
        {
            ++MidLayers;
        }
    }

    AddInfo(FString::Printf(TEXT("GEN-2o grass: nearLayers=%d nearInstances=%d midLayers=%d trisPerInstanceLOD0=%d LOD1=%d max=%d badMesh=%d badTris=%d"),
        NearLayers, NearInstances, MidLayers, CoreLod0Tris, CoreLod1Tris, MaxTris,
        BadMesh, BadTris));
    TestTrue(TEXT("grass Near layers exist"), NearLayers > 0);
    TestEqual(TEXT("every grass layer uses the style mesh"), BadMesh, 0);
    TestEqual(TEXT("every grass layer matches its LOD core data"), BadTris, 0);
    TestTrue(FString::Printf(TEXT("grass LOD0 tris %d <= 30"), CoreLod0Tris),
        CoreLod0Tris <= 30);
    TestTrue(FString::Printf(TEXT("grass mesh tris per instance %d <= 30"), MaxTris),
        MaxTris <= 30);
    return true;
}

// 2. Tree Near layers (LOD0) carry the style mesh: <= 300 tris per instance.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleWireTreeTrisTest,
    "Game.Terrain.StyleWireTreeTris",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleWireTreeTrisTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainStyleWireTest;
    CreatureFightFixture::FWorld World(TEXT("StTerrainStyleWireTreeTris"));
    AStTerrainWorld* Terrain = StTerrainStyleWireSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }

    const int32 CoreLod0Tris = StTerrain::BuildStyleTree(
        StTerrain::StTerrainStyleMeshSeed, 0).Tris.Num() / 3;
    const int32 CoreLod1Tris = StTerrain::BuildStyleTree(
        StTerrain::StTerrainStyleMeshSeed, 1).Tris.Num() / 3;

    int32 NearLayers = 0;
    int32 MidLayers = 0;
    int32 NearInstances = 0;
    int32 BadMesh = 0;
    int32 BadTris = 0;
    int32 MaxTris = 0;
    for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
    {
        FString Pool;
        StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count) || Pool != TEXT("tree"))
        {
            continue;
        }
        UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
        UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
        const int32 Tris = StTerrainStyleWireMeshTris(Mesh);
        if (!StTerrainStyleWireIsStyleMesh(Mesh, TEXT("StStyleTree")))
        {
            ++BadMesh;
            AddError(FString::Printf(TEXT("tree layer %d (%s) is not a style mesh: %s"),
                Index, StTerrainStyleWireRingName(Ring), Mesh ? *Mesh->GetPathName() : TEXT("<null>")));
            continue;
        }
        const int32 ExpectedTris = (Ring == StTerrain::ELodRing::Near)
            ? CoreLod0Tris : CoreLod1Tris;
        if (Tris != ExpectedTris)
        {
            ++BadTris;
            AddError(FString::Printf(TEXT("tree %s mesh tris %d != core %d"),
                StTerrainStyleWireRingName(Ring), Tris, ExpectedTris));
        }
        if (Ring == StTerrain::ELodRing::Near)
        {
            ++NearLayers;
            NearInstances += Count;
            MaxTris = FMath::Max(MaxTris, Tris);
        }
        else
        {
            ++MidLayers;
        }
    }

    AddInfo(FString::Printf(TEXT("GEN-2o tree: nearLayers=%d nearInstances=%d midLayers=%d trisPerInstanceLOD0=%d LOD1=%d max=%d badMesh=%d badTris=%d"),
        NearLayers, NearInstances, MidLayers, CoreLod0Tris, CoreLod1Tris, MaxTris,
        BadMesh, BadTris));
    TestTrue(TEXT("tree Near layers exist"), NearLayers > 0);
    TestEqual(TEXT("every tree layer uses the style mesh"), BadMesh, 0);
    TestEqual(TEXT("every tree layer matches its LOD core data"), BadTris, 0);
    TestTrue(FString::Printf(TEXT("tree LOD0 tris %d <= 300"), CoreLod0Tris),
        CoreLod0Tris <= 300);
    TestTrue(FString::Printf(TEXT("tree mesh tris per instance %d <= 300"), MaxTris),
        MaxTris <= 300);
    return true;
}

// 3. Whole-world triangle budget: style wiring cuts the S36 content cost
// (797278 x 619 grass + 27739 x 1301 tree) by at least 100x.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleWireBudgetTest,
    "Game.Terrain.StyleWireBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleWireBudgetTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainStyleWireTest;
    CreatureFightFixture::FWorld World(TEXT("StTerrainStyleWireBudget"));
    AStTerrainWorld* Terrain = StTerrainStyleWireSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }

    int64 MeasuredTris = 0;
    int32 MissingMesh = 0;
    TMap<FString, int64> TrisByPool;
    for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
    {
        FString Pool;
        StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count))
        {
            continue;
        }
        UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
        UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
        const int32 Tris = StTerrainStyleWireMeshTris(Mesh);
        if (Tris < 0)
        {
            ++MissingMesh;
            AddError(FString::Printf(TEXT("layer %d (%s/%s) has no render data"),
                Index, *Pool, StTerrainStyleWireRingName(Ring)));
            continue;
        }
        const int64 LayerTris = static_cast<int64>(Tris) * Count;
        MeasuredTris += LayerTris;
        TrisByPool.FindOrAdd(Pool) += LayerTris;
    }

    // S36 measurement on the 3060 Laptop: the content meshes that GEN-2o replaces.
    constexpr int64 OldGrassTris = 797278;
    constexpr int64 OldGrassInstances = 619;
    constexpr int64 OldTreeTris = 27739;
    constexpr int64 OldTreeInstances = 1301;
    const int64 OldTotal = OldGrassTris * OldGrassInstances + OldTreeTris * OldTreeInstances;
    const int64 BudgetCap = OldTotal / 100;

    for (const TPair<FString, int64>& Pair : TrisByPool)
    {
        AddInfo(FString::Printf(TEXT("GEN-2o budget pool %s = %lld tris"),
            *Pair.Key, static_cast<long long>(Pair.Value)));
    }
    AddInfo(FString::Printf(TEXT("GEN-2o budget: measured=%lld old=%lld cap(1/100)=%lld reduction=%.1fx missingMesh=%d"),
        static_cast<long long>(MeasuredTris), static_cast<long long>(OldTotal),
        static_cast<long long>(BudgetCap),
        static_cast<double>(OldTotal) / FMath::Max<double>(1.0, static_cast<double>(MeasuredTris)),
        MissingMesh));

    TestEqual(TEXT("every ISM layer has render data"), MissingMesh, 0);
    TestTrue(TEXT("world ISM layers exist"), Terrain->NumIsmLayers() > 0);
    TestTrue(FString::Printf(TEXT("world tris %lld <= cap %lld"),
        static_cast<long long>(MeasuredTris), static_cast<long long>(BudgetCap)),
        MeasuredTris <= BudgetCap);
    TestTrue(TEXT("reduction vs content meshes is at least 100x"),
        MeasuredTris * 100 <= OldTotal);
    return true;
}

// 4. Style meshes are visual only: every layer NoCollision and every mesh has
// no simple collision.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleWireNoCollisionTest,
    "Game.Terrain.StyleWireNoCollision",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleWireNoCollisionTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainStyleWireTest;
    CreatureFightFixture::FWorld World(TEXT("StTerrainStyleWireNoCollision"));
    AStTerrainWorld* Terrain = StTerrainStyleWireSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }

    int32 Layers = 0;
    int32 Colliding = 0;
    int32 MeshWithCollision = 0;
    TSet<const UStaticMesh*> Checked;
    for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
    {
        UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
        if (Component == nullptr)
        {
            continue;
        }
        ++Layers;
        if (Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
        {
            ++Colliding;
        }
        UStaticMesh* Mesh = Component->GetStaticMesh();
        if (Mesh == nullptr || Checked.Contains(Mesh)
            || !Mesh->GetName().Contains(TEXT("StStyle")))
        {
            continue;
        }
        Checked.Add(Mesh);
        const auto& Slots=Mesh->GetStaticMaterials();
        TestTrue(TEXT("style UV0 has finite positive streaming density"),
            Slots.Num()==1 && Slots[0].UVChannelData.bInitialized &&
            FMath::IsFinite(Slots[0].UVChannelData.LocalUVDensities[0]) &&
            Slots[0].UVChannelData.LocalUVDensities[0]>0.f);
        const UBodySetup* BodySetup = Mesh->GetBodySetup();
        if (BodySetup != nullptr && BodySetup->AggGeom.GetElementCount() > 0)
        {
            ++MeshWithCollision;
            AddError(FString::Printf(TEXT("mesh %s carries simple collision (%d elems)"),
                *Mesh->GetName(), BodySetup->AggGeom.GetElementCount()));
        }
    }

    AddInfo(FString::Printf(TEXT("GEN-2o collision: layers=%d colliding=%d styleMeshes=%d meshesWithCollision=%d"),
        Layers, Colliding, Checked.Num(), MeshWithCollision));
    TestTrue(TEXT("ISM layers exist"), Layers > 0);
    TestEqual(TEXT("every ISM layer is NoCollision"), Colliding, 0);
    TestTrue(TEXT("style meshes were checked"), Checked.Num() > 0);
    TestEqual(TEXT("no style mesh carries simple collision"), MeshWithCollision, 0);
    return true;
}

// 5. Fallback: a failed style build must not drop the layer - it re-points to the
// content mesh with a Warning (counted here) instead of an Error.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStyleWireFallbackTest,
    "Game.Terrain.StyleWireFallback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStyleWireFallbackTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainStyleWireTest;
    CreatureFightFixture::FWorld World(TEXT("StTerrainStyleWireFallback"));
    if (!World.Get())
    {
        return false;
    }

    AActor* Owner = World.Get()->SpawnActor<AActor>(FVector::ZeroVector,
        FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("owner actor"), Owner))
    {
        return false;
    }
    USceneComponent* Root = NewObject<USceneComponent>(Owner, TEXT("Root"));
    Owner->SetRootComponent(Root);
    Root->RegisterComponent();

    StTerrain::FIsmLayerData Layer;
    Layer.Pool = TEXT("tree");
    Layer.Ring = StTerrain::ELodRing::Near;
    Layer.OriginCm = FVector::ZeroVector;
    Layer.LocalBox = FBox(FVector(0.0, 0.0, -200.0),
        FVector(StTerrain::StTerrainIsmChunkSizeCm, StTerrain::StTerrainIsmChunkSizeCm, 2500.0));
    Layer.Transforms.Add(FTransform::Identity);

    StTerrain::StTerrainStyleSetForceBuildFailure(true);
    StTerrain::StTerrainIsmResetStyleFallbackCount();
    UInstancedStaticMeshComponent* Component =
        StTerrain::StTerrainIsmCreateComponent(*Owner, *Root, Layer);
    const int32 Fallbacks = StTerrain::StTerrainIsmStyleFallbackCount();
    StTerrain::StTerrainStyleSetForceBuildFailure(false);

    const UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
    const bool bContentMesh = Mesh != nullptr
        && Mesh->GetPathName().Contains(TEXT("SM_HP_Tree"));
    UStaticMesh* Recovered = StTerrain::StTerrainStyleGetOrBuildMesh(TEXT("tree"), 0);

    AddInfo(FString::Printf(TEXT("GEN-2o fallback: component=%d mesh=%s fallbacks=%d recovered=%d"),
        Component ? 1 : 0,
        Mesh ? *Mesh->GetPathName() : TEXT("<null>"), Fallbacks, Recovered ? 1 : 0));

    TestNotNull(TEXT("fallback component is created"), Component);
    TestTrue(TEXT("fallback component carries the content tree mesh"), bContentMesh);
    TestTrue(TEXT("fallback was counted"), Fallbacks >= 1);
    TestNotNull(TEXT("style build recovers after the failure is cleared"), Recovered);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
