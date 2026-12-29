// TERRALAB-VISUAL-2 gates: visual-only zone blend, selective outline stencil
// contract, deterministic foliage variants/budget, and PREVIEW_ONLY isolation.
// Unity discipline: TerraVisualTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Misc/Paths.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainMaterial.h"
#include "Terrain/StTerrainStyleMesh.h"
#include "Terrain/StTerrainStyleMeshAsset.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainZones.h"
#include "Terrain/TerraVisualContract.h"

namespace TerraVisualTest
{
    bool LoadZones(TArray<StTerrain::FZoneDef>& OutZones)
    {
        FString Error;
        return StTerrain::LoadZonesFromCsv(
            FPaths::ProjectDir() / TEXT("docs/data/world/zones.csv"), OutZones, Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraVisualZoneBlendTest,
    "Game.Terrain.VisualZoneBlendNonAuthoritative",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraVisualZoneBlendTest::RunTest(const FString& Parameters)
{
    TArray<StTerrain::FZoneDef> Zones;
    if (!TestTrue(TEXT("zones loaded"), TerraVisualTest::LoadZones(Zones))) { return false; }
    StTerrain::FChunkMesh Mesh;
    // Spawn plateau boundary at x = 15 m = 1500 cm from the chunk origin.
    Mesh.Verts = { FVector(1400, 0, 0), FVector(1600, 0, 0), FVector(1500, 0, 0), FVector(500, 0, 0) };
    Mesh.Normals.Init(FVector::UpVector, Mesh.Verts.Num());
    Mesh.Tris = { 0, 1, 2 };
    const uint64 HashBefore = StTerrain::HashChunk(Mesh);
    TArray<FColor> Colors;
    StTerrain::BuildZoneEdgeBlendColors(Mesh, FIntPoint(0, 0), Zones, TerraVisual::ZoneEdgeBlendWidthM, Colors);
    AddInfo(FString::Printf(TEXT("VisualZoneBlend weights: in1m=%d out1m=%d boundary=%d far=%d"),
        Colors.IsValidIndex(0) ? Colors[0].R : -1, Colors.IsValidIndex(1) ? Colors[1].R : -1,
        Colors.IsValidIndex(2) ? Colors[2].R : -1, Colors.IsValidIndex(3) ? Colors[3].R : -1));
    TestEqual(TEXT("colors length == verts"), Colors.Num(), Mesh.Verts.Num());
    if (Colors.Num() == 4)
    {
        TestTrue(TEXT("boundary has full edge mask"), Colors[2].R > 240);
        TestEqual(TEXT("blend symmetric inside/outside"), Colors[0].R, Colors[1].R);
        TestTrue(TEXT("1 m off boundary has partial blend"), Colors[0].R > 40 && Colors[0].R < 220);
        TestEqual(TEXT("far interior has zero blend"), Colors[3].R, 0);
    }
    TestEqual(TEXT("chunk hash unchanged by visual blend"), StTerrain::HashChunk(Mesh), HashBefore);
    TArray<StTerrain::FZoneSectionGroup> Groups;
    StTerrain::BuildZoneSectionGroups(Mesh, FIntPoint(0, 0), Zones, Groups);
    TestTrue(TEXT("sections still produced for geometry"), Groups.Num() > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraVisualStencilContractTest,
    "Game.Terrain.VisualSelectiveOutlineStencil",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraVisualStencilContractTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("outline stencil reserved range starts at 200"),
        TerraVisual::StencilSelectiveOutline == TerraVisual::StencilReservedFirst);
    TestTrue(TEXT("reserved stencil range is 200..207"),
        TerraVisual::StencilReservedFirst == 200 && TerraVisual::StencilReservedLast == 207);
    TestTrue(TEXT("reserved predicate accepts outline"), TerraVisual::TerraVisualIsReservedStencil(200));
    TestFalse(TEXT("reserved predicate rejects 0"), TerraVisual::TerraVisualIsReservedStencil(0));
    TestFalse(TEXT("reserved predicate rejects 201..207 range edge"),
        TerraVisual::TerraVisualIsReservedStencil(199) || TerraVisual::TerraVisualIsReservedStencil(208));

    UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(GetTransientPackage());
    if (!TestNotNull(TEXT("transient component"), Comp)) { return false; }
    Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    const ECollisionEnabled::Type CollisionBefore = Comp->GetCollisionEnabled();
    const bool bSimBefore = Comp->IsSimulatingPhysics();
    TerraVisual::TerraVisualApplyOutlineStencil(Comp, true);
    TestTrue(TEXT("custom depth enabled"), Comp->bRenderCustomDepth);
    TestEqual(TEXT("stencil value reserved"), Comp->CustomDepthStencilValue,
        TerraVisual::StencilSelectiveOutline);
    TestEqual(TEXT("collision unchanged"), Comp->GetCollisionEnabled(), CollisionBefore);
    TestEqual(TEXT("simulation unchanged"), Comp->IsSimulatingPhysics(), bSimBefore);
    TerraVisual::TerraVisualApplyOutlineStencil(Comp, false);
    TestFalse(TEXT("custom depth disabled"), Comp->bRenderCustomDepth);
    TestEqual(TEXT("stencil cleared"), Comp->CustomDepthStencilValue, 0);
    TestEqual(TEXT("collision still unchanged"), Comp->GetCollisionEnabled(), CollisionBefore);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraVisualGrassVariantsTest,
    "Game.Terrain.VisualFoliageVariantsDeterministic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraVisualGrassVariantsTest::RunTest(const FString& Parameters)
{
    const int32 Seeds[3] = { 1337, 2027, 3851 };
    uint64 Hashes[3] = { 0, 0, 0 };
    for (int32 V = 0; V < 3; ++V)
    {
        const StTerrain::FStyleMesh G = StTerrain::BuildStyleGrassClump(Seeds[V], 0);
        TestTrue(FString::Printf(TEXT("variant %d verts <= 30"), V), G.Verts.Num() <= 30);
        TestEqual(FString::Printf(TEXT("variant %d has triangles"), V), G.Tris.Num() % 3, 0);
        Hashes[V] = StTerrain::HashStyleMesh(G);
    }
    TestTrue(TEXT("variant 0 != variant 1"), Hashes[0] != Hashes[1]);
    TestTrue(TEXT("variant 1 != variant 2"), Hashes[1] != Hashes[2]);
    TestTrue(TEXT("variant 0 != variant 2"), Hashes[0] != Hashes[2]);

    UStaticMesh* V0 = StTerrain::StTerrainStyleGetOrBuildGrassVariant(0);
    UStaticMesh* V1 = StTerrain::StTerrainStyleGetOrBuildGrassVariant(1);
    UStaticMesh* V2 = StTerrain::StTerrainStyleGetOrBuildGrassVariant(2);
    if (!TestNotNull(TEXT("variant 0 mesh"), V0)
        || !TestNotNull(TEXT("variant 1 mesh"), V1)
        || !TestNotNull(TEXT("variant 2 mesh"), V2))
    {
        return false;
    }
    TestTrue(TEXT("variant 0 is the canonical grass mesh"),
        V0 == StTerrain::StTerrainStyleGetOrBuildMesh(TEXT("grass"), 0));
    TestTrue(TEXT("variant 0 cached"), V0 == StTerrain::StTerrainStyleGetOrBuildGrassVariant(0));
    TestTrue(TEXT("variant 1 cached"), V1 == StTerrain::StTerrainStyleGetOrBuildGrassVariant(1));
    TestTrue(TEXT("variant 1 differs from variant 0"), V1 != V0);
    TestTrue(TEXT("variant 2 differs from variant 1"), V2 != V1);
    TestTrue(TEXT("variant meshes have height"),
        V1->GetBoundingBox().GetSize().Z > 0. && V2->GetBoundingBox().GetSize().Z > 0.);

    StTerrain::StTerrainStyleSetForceBuildFailure(true);
    TestTrue(TEXT("forced failure falls back to null variant"),
        StTerrain::StTerrainStyleGetOrBuildGrassVariant(1) == nullptr);
    StTerrain::StTerrainStyleSetForceBuildFailure(false);
    TestNotNull(TEXT("fallback recovers after reset"),
        StTerrain::StTerrainStyleGetOrBuildGrassVariant(1));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraVisualFoliageBudgetTest,
    "Game.Terrain.VisualFoliageBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraVisualFoliageBudgetTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("TerraVisualFoliageBudget"));
    AStTerrainLabGameMode* Mode = World.Get()->SpawnActor<AStTerrainLabGameMode>();
    if (!TestNotNull(TEXT("lab game mode"), Mode)) { return false; }
    Mode->StartPlay();
    Mode->Tick(0.26f);
    Mode->Tick(0.26f);
    AStTerrainWorld* Terrain = Mode->GetTerrainWorld();
    if (!TestNotNull(TEXT("terrain world"), Terrain)) { return false; }
    int32 Batches = 0;
    int32 Instances = 0;
    int32 Colliding = 0;
    int32 Grass = 0, Flower = 0, Bush = 0;
    TArray<UInstancedStaticMeshComponent*> IsmComps;
    Terrain->GetComponents(IsmComps);
    for (UInstancedStaticMeshComponent* Ism : IsmComps)
    {
        if (!Ism || !Ism->ComponentTags.Contains(TEXT("TerraGroveCover"))) { continue; }
        UMaterialInterface* Mat = Ism->GetMaterial(0);
        const FString MatName = Mat ? Mat->GetName() : FString();
        if (!MatName.StartsWith(TEXT("MI_ST_Grove"))) { continue; }
        ++Batches;
        const int32 Count = Ism->GetInstanceCount();
        Instances += Count;
        if (Ism->GetCollisionEnabled() != ECollisionEnabled::NoCollision) { ++Colliding; }
        if (MatName == TEXT("MI_ST_GroveGrass")) { Grass += Count; }
        else if (MatName == TEXT("MI_ST_GroveFlower")) { Flower += Count; }
        else if (MatName == TEXT("MI_ST_GroveBush")) { Bush += Count; }
    }
    AddInfo(FString::Printf(TEXT("VisualFoliage: batches=%d instances=%d grass=%d flower=%d bush=%d colliding=%d"),
        Batches, Instances, Grass, Flower, Bush, Colliding));
    TestTrue(TEXT("at least 3 decorative batches"), Batches >= 3 && Batches <= 6);
    TestTrue(TEXT("decorative instances present"), Instances > 0);
    TestTrue(TEXT("decorative instances within visual budget"), Instances <= 600);
    TestEqual(TEXT("decorative ground cover is collisionless"), Colliding, 0);
    TestTrue(TEXT("grass variant instances present"), Grass > 0);
    TestTrue(TEXT("flower variant instances present"), Flower > 0);
    TestTrue(TEXT("bush variant instances present"), Bush > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraVisualPreviewIsolationTest,
    "Game.Materials.PresentationPreviewIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraVisualPreviewIsolationTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("TerraVisualPreviewIsolation"));
    UWorld* W = World.Get();
    UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(
        UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    UMaterialInterface* Granite = Cast<UMaterialInterface>(StaticLoadObject(
        UMaterialInterface::StaticClass(), nullptr,
        TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_Granite.MI_ST_Granite")));
    if (!TestNotNull(TEXT("cube"), Cube) || !TestNotNull(TEXT("granite MI"), Granite)) { return false; }
    AActor* Actor = W->SpawnActor<AActor>(FVector(10, 20, 30), FRotator(0, 15, 0));
    if (!TestNotNull(TEXT("actor"), Actor)) { return false; }
    UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
    Actor->SetRootComponent(Mesh);
    Mesh->SetStaticMesh(Cube);
    Mesh->SetMaterial(0, Granite);
    Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Mesh->RegisterComponent();

    UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
    Material->Profile = MakeStoneProfile();
    Material->Profile.Temperature_K = 333.0f;
    Material->Profile.OxidationLevel = 0.25f;
    Material->MassKg = 42.0f;
    Actor->AddInstanceComponent(Material);
    Material->RegisterComponent();
    UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Actor);
    Actor->AddInstanceComponent(Presentation);
    Presentation->RegisterComponent();

    const FTransform TransformBefore = Actor->GetActorTransform();
    const float MassBefore = Material->MassKg;
    const float TempBefore = Material->Profile.Temperature_K;
    const float OxBefore = Material->Profile.OxidationLevel;
    const ECollisionEnabled::Type CollisionBefore = Mesh->GetCollisionEnabled();
    const bool bSimBefore = Mesh->IsSimulatingPhysics();
    for (EMaterialPresentationPreview Kind : { EMaterialPresentationPreview::CutSurface,
        EMaterialPresentationPreview::Damage, EMaterialPresentationPreview::Oxidation })
    {
        Presentation->SetPresentationPreview(Kind, 0.75f);
        TestTrue(TEXT("preview active"), Presentation->IsPresentationPreviewActive());
        TestTrue(TEXT("preview alpha bounded"), FMath::IsNearlyEqual(Presentation->GetPresentationPreviewAlpha(), 0.75f));
        TestTrue(TEXT("preview material is a MID"), Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)) != nullptr);
        TestTrue(TEXT("preview replaced material"), Mesh->GetMaterial(0) != Granite);
        TestTrue(TEXT("transform unchanged"), Actor->GetActorTransform().Equals(TransformBefore, 1e-6));
        TestEqual(TEXT("mass unchanged"), Material->MassKg, MassBefore);
        TestEqual(TEXT("temperature unchanged"), Material->Profile.Temperature_K, TempBefore);
        TestEqual(TEXT("oxidation unchanged"), Material->Profile.OxidationLevel, OxBefore);
        TestEqual(TEXT("collision unchanged"), Mesh->GetCollisionEnabled(), CollisionBefore);
        TestEqual(TEXT("simulation unchanged"), Mesh->IsSimulatingPhysics(), bSimBefore);
        Presentation->ClearPresentationPreview();
        TestFalse(TEXT("preview cleared"), Presentation->IsPresentationPreviewActive());
        TestTrue(TEXT("original material restored"), Mesh->GetMaterial(0) == Granite);
    }
    Presentation->SetPresentationPreview(EMaterialPresentationPreview::None, 1.0f);
    TestFalse(TEXT("none keeps preview off"), Presentation->IsPresentationPreviewActive());
    for (const TCHAR* Path : {
        TEXT("/Game/SangiusTerra/Materials/Visuals/MI_PREVIEW_Cut_Granite.MI_PREVIEW_Cut_Granite"),
        TEXT("/Game/SangiusTerra/Materials/Visuals/MI_PREVIEW_Damage_Granite.MI_PREVIEW_Damage_Granite"),
        TEXT("/Game/SangiusTerra/Materials/Visuals/MI_PREVIEW_Oxidation_Copper.MI_PREVIEW_Oxidation_Copper") })
    {
        UMaterialInterface* Preview = Cast<UMaterialInterface>(StaticLoadObject(
            UMaterialInterface::StaticClass(), nullptr, Path));
        TestNotNull(*FString::Printf(TEXT("preview asset %s"), Path), Preview);
    }
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
