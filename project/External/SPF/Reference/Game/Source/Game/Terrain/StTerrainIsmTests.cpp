// PERF-ISM gates: ISM layers are per (pool, ring, chunk) components with chunk
// bounds, focus moves refill only the chunks they touch, and the idle component
// pool is bounded. Counts are always recomputed from the scatter data, never pinned.
// Unity discipline: StTerrainIsmTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Terrain/StTerrainInstances.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainScatter.h"
#include "Terrain/StTerrainWorld.h"

namespace StTerrainIsmTest
{
	constexpr int32 StTerrainIsmTestSeed = 1337;
	constexpr float StTerrainIsmTestRadiusM = 512.0f;

	AStTerrainWorld* StTerrainIsmTestSpawn(UWorld* World)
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
		Actor->Seed = StTerrainIsmTestSeed;
		Actor->RadiusM = StTerrainIsmTestRadiusM;
		Actor->BuildWorld();
		return Actor;
	}

	FString StTerrainIsmTestPairKey(FIntPoint Coord, const FString& Pool)
	{
		return FString::Printf(TEXT("%d|%d|%s"), Coord.X, Coord.Y, *Pool);
	}

	// Instances per pool of one chunk as the ISM layer rule sees them.
	void StTerrainIsmTestChunkPools(const AStTerrainWorld& Terrain, FIntPoint Coord,
		TMap<FString, int32>& Out)
	{
		Out.Reset();
		const TArray<StTerrain::FScatterInstance>* Instances = Terrain.GetScatterByChunk().Find(Coord);
		if (Instances == nullptr)
		{
			return;
		}
		const StTerrain::ELodRing Ring = Terrain.GetChunkRings().FindRef(Coord);
		const TArray<StTerrain::FScatterRule>& Rules = Terrain.GetScatterRules();
		for (const StTerrain::FScatterInstance& Instance : *Instances)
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
			Out.FindOrAdd(Pool) += 1;
		}
	}

	// (chunk, pool) -> instance count over the whole world, plus the total.
	void StTerrainIsmTestExpected(const AStTerrainWorld& Terrain,
		TMap<FString, int32>& Out, int32& OutTotal)
	{
		Out.Reset();
		OutTotal = 0;
		for (const TPair<FIntPoint, TArray<StTerrain::FScatterInstance>>& Pair
			: Terrain.GetScatterByChunk())
		{
			TMap<FString, int32> Pools;
			StTerrainIsmTestChunkPools(Terrain, Pair.Key, Pools);
			for (const TPair<FString, int32>& Entry : Pools)
			{
				Out.Add(StTerrainIsmTestPairKey(Pair.Key, Entry.Key), Entry.Value);
				OutTotal += Entry.Value;
			}
		}
	}

	// Per-pool totals over the whole world (data side or measured side).
	void StTerrainIsmTestPoolTotals(const TMap<FString, int32>& Pairs,
		TMap<FString, int32>& OutTotals)
	{
		OutTotals.Reset();
		for (const TPair<FString, int32>& Pair : Pairs)
		{
			int32 Bar = INDEX_NONE;
			if (Pair.Key.FindLastChar(TEXT('|'), Bar) && Bar > 0)
			{
				OutTotals.FindOrAdd(Pair.Key.RightChop(Bar + 1)) += Pair.Value;
			}
		}
	}

	int32 StTerrainIsmTestDrain(AStTerrainWorld& Terrain, const FVector& FocusCm)
	{
		int32 Rebuilt = 0;
		for (int32 Guard = 0; Guard < 4096; ++Guard)
		{
			const int32 Step = Terrain.UpdateFocus(FocusCm);
			Rebuilt += Step;
			if (Step == 0 && Terrain.NumPendingRebuilds() == 0)
			{
				break;
			}
		}
		return Rebuilt;
	}
}

// 1. One component per (chunk, pool) that has instances; no empty or duplicate
// components; the instance total equals the scatter data.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainIsmPerChunkTest,
	"Game.Terrain.IsmPerChunk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainIsmPerChunkTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainIsmTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainIsmPerChunk"));
	AStTerrainWorld* Terrain = StTerrainIsmTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}
	TestTrue(TEXT("zone data loaded for scatter"), Terrain->HasZoneData());

	TMap<FString, int32> Expected;
	int32 ExpectedTotal = 0;
	StTerrainIsmTestExpected(*Terrain, Expected, ExpectedTotal);

	TMap<FString, int32> Actual;
	int32 Empty = 0;
	int32 Duplicate = 0;
	int32 NoMesh = 0;
	int32 WrongRing = 0;
	int32 Total = 0;
	for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
	{
		FString Pool;
		StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
		int32 Count = 0;
		if (!Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count))
		{
			AddError(FString::Printf(TEXT("component %d info missing"), Index));
			continue;
		}
		UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
		if (Component == nullptr || Component->GetStaticMesh() == nullptr)
		{
			++NoMesh;
			continue;
		}
		if (Count <= 0)
		{
			++Empty;
		}
		if (Component->GetInstanceCount() != Count)
		{
			AddError(FString::Printf(TEXT("component %d (%s) count %d != reported %d"),
				Index, *Pool, Component->GetInstanceCount(), Count));
		}
		const FIntPoint Coord = Terrain->GetIsmChunkCoord(Index);
		if (Ring != Terrain->GetChunkRings().FindRef(Coord))
		{
			++WrongRing;
		}
		const FString Key = StTerrainIsmTestPairKey(Coord, Pool);
		if (Actual.Contains(Key))
		{
			++Duplicate;
		}
		else
		{
			Actual.Add(Key, Count);
		}
		Total += Count;
	}

	AddInfo(FString::Printf(TEXT("PERF-ISM per chunk: components=%d pairs=%d instances=%d expectedPairs=%d expectedInstances=%d empty=%d dup=%d noMesh=%d wrongRing=%d"),
		Terrain->NumIsmLayers(), Actual.Num(), Total, Expected.Num(), ExpectedTotal,
		Empty, Duplicate, NoMesh, WrongRing));

	TestEqual(TEXT("one component per (chunk, pool) with instances"), Actual.Num(), Expected.Num());
	TestEqual(TEXT("no empty components"), Empty, 0);
	TestEqual(TEXT("no duplicate (chunk, pool) component"), Duplicate, 0);
	TestEqual(TEXT("every component has its mesh"), NoMesh, 0);
	TestEqual(TEXT("every component carries its chunk's ring"), WrongRing, 0);
	TestEqual(TEXT("instance total == scatter data"), Total, ExpectedTotal);
	for (const TPair<FString, int32>& Pair : Expected)
	{
		const int32* Found = Actual.Find(Pair.Key);
		TestTrue(FString::Printf(TEXT("component %s present"), *Pair.Key), Found != nullptr);
		if (Found != nullptr)
		{
			TestEqual(FString::Printf(TEXT("component %s instance count"), *Pair.Key),
				*Found, Pair.Value);
		}
	}
	return true;
}

// 2. An 8 m focus move refills ISM for the rebuilt chunks only, never the world.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainIsmIncrementalCostTest,
	"Game.Terrain.IsmIncrementalCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainIsmIncrementalCostTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainIsmTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainIsmIncrementalCost"));
	AStTerrainWorld* Terrain = StTerrainIsmTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	int32 WorldInstances = 0;
	{
		TMap<FString, int32> Expected;
		StTerrainIsmTestExpected(*Terrain, Expected, WorldInstances);
	}
	int32 MaxChunkInstances = 0;
	for (const TPair<FIntPoint, TArray<StTerrain::FScatterInstance>>& Pair
		: Terrain->GetScatterByChunk())
	{
		TMap<FString, int32> Pools;
		StTerrainIsmTestChunkPools(*Terrain, Pair.Key, Pools);
		int32 Sum = 0;
		for (const TPair<FString, int32>& Entry : Pools)
		{
			Sum += Entry.Value;
		}
		MaxChunkInstances = FMath::Max(MaxChunkInstances, Sum);
	}

	// 8 m == the hysteresis edge: the move is accepted and crosses ring borders.
	const FVector FocusCm(800.0, 0.0, 0.0);
	const double StartSeconds = FPlatformTime::Seconds();
	const int32 Step = Terrain->UpdateFocus(FocusCm);
	const double StepMs = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;

	const TArray<FIntPoint>& RebuiltCoords = Terrain->GetLastIsmRebuiltChunkCoords();
	int32 ExpectedAdd = 0;
	int32 ExpectedCalls = 0;
	for (const FIntPoint& Coord : RebuiltCoords)
	{
		TMap<FString, int32> Pools;
		StTerrainIsmTestChunkPools(*Terrain, Coord, Pools);
		for (const TPair<FString, int32>& Entry : Pools)
		{
			ExpectedAdd += Entry.Value;
			++ExpectedCalls;
		}
	}
	const int32 Added = Terrain->GetLastIsmAddedInstances();
	const int32 Calls = Terrain->GetLastIsmAddCalls();

	AddInfo(FString::Printf(TEXT("PERF-ISM incremental: focus +8 m step=%d ismChunks=%d addCalls=%d expectedCalls=%d added=%d expectedAdded=%d world=%d maxChunk=%d ms=%.3f"),
		Step, RebuiltCoords.Num(), Calls, ExpectedCalls, Added, ExpectedAdd,
		WorldInstances, MaxChunkInstances, StepMs));

	TestTrue(TEXT("focus move rebuilt chunks"), Step > 0);
	TestTrue(TEXT("ISM rebuilt at most MaxChunkRebuildsPerCall chunks"),
		RebuiltCoords.Num() <= FMath::Max(Terrain->MaxChunkRebuildsPerCall, 1));
	TestEqual(TEXT("added instances == the rebuilt chunks' data"), Added, ExpectedAdd);
	TestEqual(TEXT("AddInstances calls == non-empty (chunk, pool) pairs"), Calls, ExpectedCalls);
	TestTrue(TEXT("added instances fit into six chunks"), Added <= 6 * MaxChunkInstances);
	TestTrue(TEXT("a step never re-adds the whole world"), Added < WorldInstances);
	return true;
}

// 3. Every component's bounds are its chunk's bounds (+1 m), never the world's.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainIsmBoundsPerChunkTest,
	"Game.Terrain.IsmBoundsPerChunk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainIsmBoundsPerChunkTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainIsmTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainIsmBoundsPerChunk"));
	AStTerrainWorld* Terrain = StTerrainIsmTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	const double SlackCm = 100.0;
	int32 Outside = 0;
	int32 OffCenter = 0;
	double MaxExtentXy = 0.0;
	for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
	{
		UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
		if (Component == nullptr)
		{
			AddError(FString::Printf(TEXT("component %d missing"), Index));
			continue;
		}
		const FIntPoint Coord = Terrain->GetIsmChunkCoord(Index);
		const FVector OriginCm(
			static_cast<double>(Coord.X - Terrain->CenterChunk.X) * StTerrain::StTerrainIsmChunkSizeCm,
			static_cast<double>(Coord.Y - Terrain->CenterChunk.Y) * StTerrain::StTerrainIsmChunkSizeCm,
			0.0);

		Component->UpdateBounds();
		const FBox Bounds = Component->Bounds.GetBox();
		MaxExtentXy = FMath::Max(MaxExtentXy,
			static_cast<double>(Bounds.GetExtent().X) * 2.0);
		MaxExtentXy = FMath::Max(MaxExtentXy,
			static_cast<double>(Bounds.GetExtent().Y) * 2.0);

		const bool bInsideX = Bounds.Min.X >= OriginCm.X - SlackCm
			&& Bounds.Max.X <= OriginCm.X + StTerrain::StTerrainIsmChunkSizeCm + SlackCm;
		const bool bInsideY = Bounds.Min.Y >= OriginCm.Y - SlackCm
			&& Bounds.Max.Y <= OriginCm.Y + StTerrain::StTerrainIsmChunkSizeCm + SlackCm;
		if (!bInsideX || !bInsideY)
		{
			++Outside;
			AddError(FString::Printf(TEXT("component %d bounds (%.1f..%.1f, %.1f..%.1f) outside chunk (%d,%d)"),
				Index, Bounds.Min.X, Bounds.Max.X, Bounds.Min.Y, Bounds.Max.Y, Coord.X, Coord.Y));
		}
		const FVector Center = Component->Bounds.Origin;
		const double CenterDx = FMath::Abs(Center.X - (OriginCm.X + StTerrain::StTerrainIsmChunkSizeCm * 0.5));
		const double CenterDy = FMath::Abs(Center.Y - (OriginCm.Y + StTerrain::StTerrainIsmChunkSizeCm * 0.5));
		if (CenterDx > SlackCm || CenterDy > SlackCm)
		{
			++OffCenter;
		}
	}

	AddInfo(FString::Printf(TEXT("PERF-ISM bounds: components=%d outside=%d offCenter=%d maxExtentXY=%.1f cm (chunk %.0f cm)"),
		Terrain->NumIsmLayers(), Outside, OffCenter, MaxExtentXy,
		StTerrain::StTerrainIsmChunkSizeCm));
	TestTrue(TEXT("components exist"), Terrain->NumIsmLayers() > 0);
	TestEqual(TEXT("every component's bounds lie inside its chunk (+1 m)"), Outside, 0);
	TestEqual(TEXT("every component's bounds are centred on its chunk"), OffCenter, 0);
	TestTrue(TEXT("bounds never span the world"), MaxExtentXy <= StTerrain::StTerrainIsmChunkSizeCm + 2.0 * SlackCm);
	return true;
}

// 4. ISM stays visual only: NoCollision everywhere, no shadows on grass/reed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainIsmNoCollisionNoShadowGrassTest,
	"Game.Terrain.IsmNoCollisionNoShadowGrass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainIsmNoCollisionNoShadowGrassTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainIsmTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainIsmNoCollisionNoShadowGrass"));
	AStTerrainWorld* Terrain = StTerrainIsmTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	int32 Colliding = 0;
	int32 GrassComponents = 0;
	int32 ShadowedGrass = 0;
	int32 ShadowedSolid = 0;
	for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
	{
		FString Pool;
		StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
		int32 Count = 0;
		Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count);
		UInstancedStaticMeshComponent* Component = Terrain->GetIsmComponent(Index);
		if (Component == nullptr)
		{
			continue;
		}
		if (Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
		{
			++Colliding;
		}
		const bool bGroundCover = (Pool == TEXT("grass") || Pool == TEXT("reed"));
		if (bGroundCover)
		{
			++GrassComponents;
			if (Component->CastShadow != 0)
			{
				++ShadowedGrass;
			}
		}
		else if (Component->CastShadow != 0)
		{
			++ShadowedSolid;
		}
	}

	AddInfo(FString::Printf(TEXT("PERF-ISM visual: components=%d colliding=%d grassComponents=%d shadowedGrass=%d shadowedSolid=%d"),
		Terrain->NumIsmLayers(), Colliding, GrassComponents, ShadowedGrass, ShadowedSolid));
	TestTrue(TEXT("components exist"), Terrain->NumIsmLayers() > 0);
	TestEqual(TEXT("every component is NoCollision"), Colliding, 0);
	TestTrue(TEXT("grass/reed components exist"), GrassComponents > 0);
	TestEqual(TEXT("grass and reed cast no shadow"), ShadowedGrass, 0);
	TestTrue(TEXT("trees and rocks keep their shadow"), ShadowedSolid > 0);
	return true;
}

// 5. Per-pool ISM totals still equal the scatter data (GEN-2j numbers, printed).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainIsmCountsUnchangedTest,
	"Game.Terrain.IsmCountsUnchanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainIsmCountsUnchangedTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainIsmTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainIsmCountsUnchanged"));
	AStTerrainWorld* Terrain = StTerrainIsmTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	TMap<FString, int32> DataPairs;
	int32 DataTotal = 0;
	StTerrainIsmTestExpected(*Terrain, DataPairs, DataTotal);

	TMap<FString, int32> MeasuredPairs;
	for (int32 Index = 0; Index < Terrain->NumIsmLayers(); ++Index)
	{
		FString Pool;
		StTerrain::ELodRing Ring = StTerrain::ELodRing::Outside;
		int32 Count = 0;
		Terrain->GetIsmLayerInfo(Index, Pool, Ring, Count);
		MeasuredPairs.Add(StTerrainIsmTestPairKey(Terrain->GetIsmChunkCoord(Index), Pool), Count);
	}

	TMap<FString, int32> DataByPool;
	TMap<FString, int32> MeasuredByPool;
	StTerrainIsmTestPoolTotals(DataPairs, DataByPool);
	StTerrainIsmTestPoolTotals(MeasuredPairs, MeasuredByPool);

	int32 MeasuredTotal = 0;
	for (const TPair<FString, int32>& Pair : MeasuredByPool)
	{
		MeasuredTotal += Pair.Value;
	}
	AddInfo(FString::Printf(TEXT("PERF-ISM counts: tree=%d grass=%d reed=%d rock+boulder=%d total=%d"),
		MeasuredByPool.FindRef(TEXT("tree")), MeasuredByPool.FindRef(TEXT("grass")),
		MeasuredByPool.FindRef(TEXT("reed")),
		MeasuredByPool.FindRef(TEXT("rock")) + MeasuredByPool.FindRef(TEXT("boulder")),
		MeasuredTotal));
	AddInfo(FString::Printf(TEXT("PERF-ISM data:   tree=%d grass=%d reed=%d rock+boulder=%d total=%d"),
		DataByPool.FindRef(TEXT("tree")), DataByPool.FindRef(TEXT("grass")),
		DataByPool.FindRef(TEXT("reed")),
		DataByPool.FindRef(TEXT("rock")) + DataByPool.FindRef(TEXT("boulder")),
		DataTotal));

	TestTrue(TEXT("scatter data produced instances"), DataTotal > 0);
	TestEqual(TEXT("measured total == data total"), MeasuredTotal, DataTotal);
	for (const TPair<FString, int32>& Pair : DataByPool)
	{
		TestEqual(FString::Printf(TEXT("pool %s matches the data"), *Pair.Key),
			MeasuredByPool.FindRef(Pair.Key), Pair.Value);
	}
	return true;
}

// 6. Component count tracks the live (chunk, pool) set; the idle pool stays <= 64.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainIsmPoolBoundedTest,
	"Game.Terrain.IsmPoolBounded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainIsmPoolBoundedTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainIsmTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainIsmPoolBounded"));
	AStTerrainWorld* Terrain = StTerrainIsmTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	auto CheckState = [this, Terrain](const TCHAR* Label)
	{
		TMap<FString, int32> Expected;
		int32 ExpectedTotal = 0;
		StTerrainIsmTestExpected(*Terrain, Expected, ExpectedTotal);
		AddInfo(FString::Printf(TEXT("PERF-ISM pool %s: active=%d expected=%d free=%d"),
			Label, Terrain->NumIsmLayers(), Expected.Num(), Terrain->NumIsmFreeComponents()));
		TestTrue(FString::Printf(TEXT("%s: components exist"), Label), Terrain->NumIsmLayers() > 0);
		TestEqual(FString::Printf(TEXT("%s: active components == (chunk, pool) pairs"), Label),
			Terrain->NumIsmLayers(), Expected.Num());
		TestTrue(FString::Printf(TEXT("%s: idle pool within %d"), Label, StTerrain::StTerrainIsmFreePoolMax),
			Terrain->NumIsmFreeComponents() <= StTerrain::StTerrainIsmFreePoolMax);
	};

	CheckState(TEXT("default"));
	StTerrainIsmTestDrain(*Terrain, FVector(0.0, -26000.0, 0.0));
	CheckState(TEXT("lake"));
	StTerrainIsmTestDrain(*Terrain, FVector(23000.0, 20000.0, 0.0));
	CheckState(TEXT("mountain"));
	StTerrainIsmTestDrain(*Terrain, FVector(0.0, 0.0, 0.0));
	CheckState(TEXT("back to centre"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
