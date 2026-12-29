// GEN-2j gates: zone materials on PMC sections, unchanged chunk hashes, and
// scatter data rendered as ISM layers (visual only, per-ring cull). Data-driven:
// zone/material/instance counts are never pinned to the dataset size.
// Unity discipline: StTerrainMatTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/StTerrainInstances.h"
#include "Terrain/StTerrainMaterial.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "Terrain/StTerrainZones.h"

namespace StTerrainMatTest
{
    constexpr int32 StTerrainMatTestSeed = 1337;
    constexpr float StTerrainMatTestRadiusM = 512.0f;
    constexpr uint64 StTerrainMatTestGen2gFold = 11759603763693644600ull;

    AStTerrainWorld* StTerrainMatTestSpawn(UWorld* World)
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
        Actor->Seed = StTerrainMatTestSeed;
        Actor->RadiusM = StTerrainMatTestRadiusM;
        Actor->BuildWorld();
        return Actor;
    }

    FString StTerrainMatTestWorldDir()
    {
        return FPaths::ProjectDir() / TEXT("docs/data/world");
    }

    bool StTerrainMatTestLoadZones(FAutomationTestBase& Test, TArray<StTerrain::FZoneDef>& OutZones)
    {
        FString Error;
        if (!StTerrain::LoadZonesFromCsv(StTerrainMatTestWorldDir() / TEXT("zones.csv"),
            OutZones, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }

    bool StTerrainMatTestLoadCtx(FAutomationTestBase& Test, TArray<StTerrain::FZoneDef>& OutZones,
        StTerrain::FZoneHeightCtx& OutCtx)
    {
        FString Error;
        if (!StTerrain::LoadZoneHeightCtx(StTerrainMatTestWorldDir(), OutZones, OutCtx, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }

    void StTerrainMatTestFeed(uint64& Hash, const void* Data, int32 NumBytes)
    {
        const uint8* Ptr = static_cast<const uint8*>(Data);
        for (int32 i = 0; i < NumBytes; ++i)
        {
            Hash ^= static_cast<uint64>(Ptr[i]);
            Hash *= 1099511628211ull;
        }
    }

    uint64 StTerrainMatTestFold(const AStTerrainWorld& Terrain)
    {
        TArray<FIntPoint> Coords;
        Terrain.GetChunkRings().GetKeys(Coords);
        Coords.Sort([](const FIntPoint& A, const FIntPoint& B)
        {
            return A.X != B.X ? A.X < B.X : A.Y < B.Y;
        });
        uint64 Hash = 1469598103934665603ull;
        for (const FIntPoint& Coord : Coords)
        {
            StTerrainMatTestFeed(Hash, &Coord.X, sizeof(int32));
            StTerrainMatTestFeed(Hash, &Coord.Y, sizeof(int32));
            const uint64 ChunkHash = Terrain.GetChunkHash(Coord);
            StTerrainMatTestFeed(Hash, &ChunkHash, sizeof(uint64));
        }
        return Hash;
    }
}

// 1. Every zones.csv material_name resolves to a non-null material; the count is
// taken from the CSV, never pinned in code.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainMaterialZonesResolveTest,
    "Game.Terrain.MaterialZonesResolve",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainMaterialZonesResolveTest::RunTest(const FString& Parameters)
{
    TArray<StTerrain::FZoneDef> Zones;
    if (!StTerrainMatTest::StTerrainMatTestLoadZones(*this, Zones))
    {
        return false;
    }
    TestTrue(TEXT("zones.csv yielded zones"), Zones.Num() > 0);

    CreatureFightFixture::FWorld World(TEXT("StTerrainMaterialZonesResolve"));
    AStTerrainWorld* Terrain = StTerrainMatTest::StTerrainMatTestSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }
    TestTrue(TEXT("zone data loaded"), Terrain->HasZoneData());

    TSet<FString> Names;
    for (const StTerrain::FZoneDef& Zone : Zones)
    {
        Names.Add(Zone.MaterialName);
    }
    AddInfo(FString::Printf(TEXT("GEN-2j zones=%d distinct materials=%d resolved=%d"),
        Zones.Num(), Names.Num(), Terrain->NumZoneMaterials()));

    for (const StTerrain::FZoneDef& Zone : Zones)
    {
        TestTrue(FString::Printf(TEXT("zone %s material %s exists in the actor map"),
            *Zone.Id, *Zone.MaterialName), Terrain->HasZoneMaterial(Zone.MaterialName));
        TestTrue(FString::Printf(TEXT("zone %s material %s is non-null"),
            *Zone.Id, *Zone.MaterialName),
            Terrain->GetZoneMaterial(Zone.MaterialName) != nullptr);
    }

    const TMap<FString, UMaterialInterface*> Resolved = StTerrain::ResolveZoneMaterials(Zones);
    for (const StTerrain::FZoneDef& Zone : Zones)
    {
        TestTrue(FString::Printf(TEXT("resolver returns %s for zone %s"),
            *Zone.MaterialName, *Zone.Id), Resolved.Contains(Zone.MaterialName));
    }
    TestEqual(TEXT("actor material count == distinct CSV material names"),
        Terrain->NumZoneMaterials(), Names.Num());
    return true;
}

// 2. One PMC section per dominant zone in a chunk; vertex hash and world fold are
// those of GEN-2g (sections split indices only, never vertices).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainMaterialSectionsPerZoneTest,
    "Game.Terrain.MaterialSectionsPerZone",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainMaterialSectionsPerZoneTest::RunTest(const FString& Parameters)
{
    TArray<StTerrain::FZoneDef> Zones;
    StTerrain::FZoneHeightCtx Ctx;
    if (!StTerrainMatTest::StTerrainMatTestLoadCtx(*this, Zones, Ctx))
    {
        return false;
    }

    CreatureFightFixture::FWorld World(TEXT("StTerrainMaterialSectionsPerZone"));
    AStTerrainWorld* Terrain = StTerrainMatTest::StTerrainMatTestSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }

    const uint64 Fold = StTerrainMatTest::StTerrainMatTestFold(*Terrain);
    AddInfo(FString::Printf(TEXT("GEN-2j world fold=%llu (GEN-2g baseline %llu)"),
        static_cast<unsigned long long>(Fold),
        static_cast<unsigned long long>(StTerrainMatTest::StTerrainMatTestGen2gFold)));
    TestEqual(TEXT("world fold hash unchanged by material sections"), Fold,
        StTerrainMatTest::StTerrainMatTestGen2gFold);

    int32 ChunksChecked = 0;
    int32 MultiZoneChunks = 0;
    int32 SectionMismatch = 0;
    int32 HashMismatch = 0;
    int32 MissingMaterial = 0;
    int32 TotalSections = 0;
    int32 MaxSections = 0;

    for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain->GetChunkRings())
    {
        const FIntPoint Coord = Pair.Key;
        const StTerrain::FChunkMesh Mesh = StTerrain::BuildLodChunkMesh(
            StTerrainMatTest::StTerrainMatTestSeed, Coord, &Ctx);
        if (Terrain->GetChunkHash(Coord) != StTerrain::HashChunk(Mesh))
        {
            ++HashMismatch;
        }

        TArray<StTerrain::FZoneSectionGroup> Groups;
        StTerrain::BuildZoneSectionGroups(Mesh, Coord, Zones, Groups);
        const int32 SectionCount = Terrain->GetChunkSectionCount(Coord);
        if (SectionCount != Groups.Num())
        {
            ++SectionMismatch;
        }
        if (Groups.Num() > 1)
        {
            ++MultiZoneChunks;
        }
        MaxSections = FMath::Max(MaxSections, SectionCount);
        TotalSections += SectionCount;

        for (int32 Section = 0; Section < Groups.Num(); ++Section)
        {
            if (Terrain->GetChunkSectionZone(Coord, Section) != Groups[Section].ZoneIndex)
            {
                ++SectionMismatch;
            }
        }

        // Section 0 still carries the full vertex buffer (seams/hashes untouched).
        UProceduralMeshComponent* Component = Terrain->GetChunkComponent(Coord);
        const FProcMeshSection* Section0 = Component ? Component->GetProcMeshSection(0) : nullptr;
        if (Section0 == nullptr || Section0->ProcVertexBuffer.Num() != Mesh.Verts.Num())
        {
            ++HashMismatch;
        }

        // Every in-zone section got its zone material; -1 (outside the disc) stays grey.
        if (Component)
        {
            for (int32 Section = 0; Section < Groups.Num(); ++Section)
            {
                if (Groups[Section].ZoneIndex >= 0
                    && Component->GetMaterial(Section) == nullptr)
                {
                    ++MissingMaterial;
                }
            }
        }
        ++ChunksChecked;
    }

    AddInfo(FString::Printf(TEXT("GEN-2j sections: chunks=%d multiZone=%d totalSections=%d maxPerChunk=%d hashMismatch=%d sectionMismatch=%d missingMaterial=%d"),
        ChunksChecked, MultiZoneChunks, TotalSections, MaxSections,
        HashMismatch, SectionMismatch, MissingMaterial));

    TestEqual(TEXT("every chunk was checked"), ChunksChecked, Terrain->NumChunks());
    TestEqual(TEXT("section count equals distinct zones per chunk"), SectionMismatch, 0);
    TestEqual(TEXT("chunk vertex hash unchanged by the section split"), HashMismatch, 0);
    TestEqual(TEXT("every in-zone section has its zone material"), MissingMaterial, 0);
    TestTrue(TEXT("at least one chunk straddles two zones"), MultiZoneChunks > 0);
    TestTrue(TEXT("at least one section per chunk"), TotalSections >= ChunksChecked);
    return true;
}

// 3. ISM instance counts equal the scatter data counts per (pool, ring); every
// layer component has its mesh loaded.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainInstancesIsmCountsTest,
    "Game.Terrain.InstancesIsmCounts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainInstancesIsmCountsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("StTerrainInstancesIsmCounts"));
    AStTerrainWorld* Terrain = StTerrainMatTest::StTerrainMatTestSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }
    TestTrue(TEXT("zone data loaded for scatter"), Terrain->HasZoneData());

    const TArray<StTerrain::FScatterRule>& Rules = Terrain->GetScatterRules();
    TestTrue(TEXT("props.csv rules loaded"), Rules.Num() > 0);

    TMap<FString, int32> Expected;
    for (const TPair<FIntPoint, TArray<StTerrain::FScatterInstance>>& Pair
        : Terrain->GetScatterByChunk())
    {
        const StTerrain::ELodRing Ring = Terrain->GetChunkRings().FindRef(Pair.Key);
        for (const StTerrain::FScatterInstance& Instance : Pair.Value)
        {
            if (!Rules.IsValidIndex(Instance.RuleIndex))
            {
                continue;
            }
            const FString Pool = StTerrain::StTerrainIsmPoolForKind(Rules[Instance.RuleIndex].Kind);
            if (Pool.IsEmpty() || !StTerrain::StTerrainIsmPoolAllowedInRing(Pool, Ring))
            {
                continue;
            }
            const FString Key = FString::Printf(TEXT("%s|%d"), *Pool, static_cast<int32>(Ring));
            Expected.FindOrAdd(Key) += 1;
        }
    }

    TMap<FString, int32> Actual;
    int32 TotalIsm = 0;
    int32 MissingMesh = 0;
    for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
    {
        FString Pool;
        StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count))
        {
            AddError(FString::Printf(TEXT("layer %d info missing"), Index));
            continue;
        }
        const FString Key = FString::Printf(TEXT("%s|%d"), *Pool, static_cast<int32>(Ring));
        // PERF-ISM: components are per chunk, so one (pool, ring) key sums several.
        Actual.FindOrAdd(Key) += Count;
        TotalIsm += Count;

        UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
        if (Component == nullptr || Component->GetStaticMesh() == nullptr)
        {
            ++MissingMesh;
        }
        else if (Component->GetInstanceCount() != Count)
        {
            AddError(FString::Printf(TEXT("layer %s component count %d != reported %d"),
                *Key, Component->GetInstanceCount(), Count));
        }
    }

    AddInfo(FString::Printf(TEXT("GEN-2j ISM: layers=%d instances=%d expectedKeys=%d actualKeys=%d missingMesh=%d"),
        Terrain->NumIsmLayers(), TotalIsm, Expected.Num(), Actual.Num(), MissingMesh));

    TestTrue(TEXT("ISM layers exist"), Terrain->NumIsmLayers() > 0);
    TestEqual(TEXT("ISM layer keys == data keys"), Actual.Num(), Expected.Num());
    for (const TPair<FString, int32>& Pair : Expected)
    {
        const int32* Found = Actual.Find(Pair.Key);
        TestTrue(FString::Printf(TEXT("layer %s present"), *Pair.Key), Found != nullptr);
        if (Found != nullptr)
        {
            TestEqual(FString::Printf(TEXT("layer %s instance count"), *Pair.Key),
                *Found, Pair.Value);
        }
    }
    TestEqual(TEXT("every ISM layer has its mesh"), MissingMesh, 0);
    return true;
}

// 4. ISM components are visual only: CollisionEnabled == NoCollision.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainInstancesNoCollisionTest,
    "Game.Terrain.InstancesNoCollision",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainInstancesNoCollisionTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("StTerrainInstancesNoCollision"));
    AStTerrainWorld* Terrain = StTerrainMatTest::StTerrainMatTestSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }

    int32 Colliding = 0;
    int32 LayerCount = 0;
    for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
    {
        UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
        if (Component == nullptr)
        {
            AddError(FString::Printf(TEXT("ISM layer %d has no component"), Index));
            continue;
        }
        ++LayerCount;
        if (Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
        {
            ++Colliding;
            AddError(FString::Printf(TEXT("ISM layer %d collision=%d"),
                Index, static_cast<int32>(Component->GetCollisionEnabled())));
        }
    }
    AddInfo(FString::Printf(TEXT("GEN-2j ISM collision: layers=%d colliding=%d"),
        LayerCount, Colliding));
    TestTrue(TEXT("ISM layers exist"), LayerCount > 0);
    TestEqual(TEXT("every ISM layer is NoCollision"), Colliding, 0);
    return true;
}

// 5. ISM budgets: trees (Near+Mid) <= 4000, grass (Near+Mid) <= 60000.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainInstancesBudgetTest,
    "Game.Terrain.InstancesBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainInstancesBudgetTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("StTerrainInstancesBudget"));
    AStTerrainWorld* Terrain = StTerrainMatTest::StTerrainMatTestSpawn(World.Get());
    if (!TestNotNull(TEXT("terrain world actor"), Terrain))
    {
        return false;
    }

    int32 TreeIsm = 0;
    int32 GrassIsm = 0;
    int32 ReedIsm = 0;
    int32 RockIsm = 0;
    for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
    {
        FString Pool;
        StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count))
        {
            continue;
        }
        if (Pool == TEXT("tree")) { TreeIsm += Count; }
        else if (Pool == TEXT("grass")) { GrassIsm += Count; }
        else if (Pool == TEXT("reed")) { ReedIsm += Count; }
        else if (Pool == TEXT("rock") || Pool == TEXT("boulder")) { RockIsm += Count; }
    }

    AddInfo(FString::Printf(TEXT("GEN-2j ISM budgets: trees=%d (<= %d) grass=%d (<= %d) reed=%d rock=%d"),
        TreeIsm, StTerrain::StTerrainScatterTreeMidFarMax,
        GrassIsm, StTerrain::StTerrainScatterGrassMax, ReedIsm, RockIsm));

    TestTrue(TEXT("tree ISM instances within 4000"),
        TreeIsm <= StTerrain::StTerrainScatterTreeMidFarMax);
    TestTrue(TEXT("grass ISM instances within 60000"),
        GrassIsm <= StTerrain::StTerrainScatterGrassMax);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainRiverBankMaterialTest,
    "Game.Terrain.RiverBankMaterial",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainRiverBankMaterialTest::RunTest(const FString& Parameters)
{
    // Edge at x=36 m, chunk origin x=32 m. Both faces have a wet
    // centroid, but only the first has a steep mixed bank.
    TArray<StTerrain::FZoneDef> Zones;
    Zones.SetNum(2);
    Zones[0].Shape = TEXT("disc");
    Zones[0].Params = {0., 0., 128.};
    Zones[0].Phase = TEXT("Solid");
    Zones[0].MaterialName = TEXT("Loam");
    Zones[1].Shape = TEXT("polyline");
    Zones[1].Params = {42., -20., 42., 20., 12.};
    Zones[1].Phase = TEXT("Liquid");
    Zones[1].MaterialName = TEXT("Water");
    Zones[1].Priority = 80;
    StTerrain::FChunkMesh Mesh;
    Mesh.Verts = {FVector(300,0,0), FVector(500,200,900), FVector(500,0,900),
                  FVector(700,200,0)};
    Mesh.Tris = {0,1,2,2,1,3};
    Mesh.Normals.Init(FVector::UpVector, Mesh.Verts.Num());
    const FIntPoint Coord(1,0);
    TArray<StTerrain::FZoneSectionGroup> Groups;
    const uint64 Before = StTerrain::HashChunk(Mesh);
    StTerrain::BuildZoneSectionGroups(Mesh, Coord, Zones, Groups);
    TestEqual(TEXT("source chunk unchanged"), StTerrain::HashChunk(Mesh), Before);
    if (!TestEqual(TEXT("bank and channel separated"), Groups.Num(), 2)) { return false; }
    TestEqual(TEXT("bank material"), Groups[0].ZoneIndex, 0);
    TestEqual(TEXT("bed material"), Groups[1].ZoneIndex, 1);
    TestTrue(TEXT("bank preserves winding"), Groups[0].Tris == TArray<int32>{0,1,2});
    TestTrue(TEXT("steep water-only face retained"), Groups[1].Tris == TArray<int32>{2,1,3});

    Mesh.Verts[0].Z = 875.;
    StTerrain::BuildZoneSectionGroups(Mesh, Coord, Zones, Groups);
    TestTrue(TEXT("gentle bank retains centroid rule"),
        Groups.Num() == 1 && Groups[0].ZoneIndex == 1 && Groups[0].Tris == Mesh.Tris);
    Mesh.Verts[0].Z = 0.;
    Zones[1].Shape = TEXT("disc");
    Zones[1].Params = {42., 0., 6.};
    StTerrain::BuildZoneSectionGroups(Mesh, Coord, Zones, Groups);
    TestTrue(TEXT("lake unchanged"),
        Groups.Num() == 1 && Groups[0].ZoneIndex == 1 && Groups[0].Tris == Mesh.Tris);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
