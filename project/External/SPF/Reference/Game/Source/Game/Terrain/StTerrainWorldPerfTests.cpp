// PERF-HITCH gates: measure the per-chunk rebuild cost (mesh build vs collision
// cook) before touching the rebuild pipeline, then keep the frame budget honest.
// Unity discipline: StTerrainWorldPerfTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/StTerrainChunk.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "Terrain/StTerrainZones.h"

namespace StTerrainWorldPerfTest
{
	constexpr int32 StTerrainWorldPerfTestSeed = 1337;
	constexpr float StTerrainWorldPerfTestRadiusM = 512.0f;
	constexpr int32 StTerrainWorldPerfTestChunkSamples = 20;
	// Frame budget for terrain rebuilds (ms): the value the actor will expose as
	// RebuildBudgetMs. A per-chunk average above twice this is a Warning, not a
	// failure: the numbers are the evidence, the threshold is never nudged.
	constexpr double StTerrainWorldPerfTestBudgetMs = 4.0;

	struct FTimingStat
	{
		double SumMs = 0.0;
		double MaxMs = 0.0;
		int32 Count = 0;

		void Add(double Ms)
		{
			SumMs += Ms;
			MaxMs = FMath::Max(MaxMs, Ms);
			++Count;
		}
		double AvgMs() const { return Count > 0 ? SumMs / static_cast<double>(Count) : 0.0; }
	};

	AStTerrainWorld* StTerrainWorldPerfTestSpawn(UWorld* World)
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
		Actor->Seed = StTerrainWorldPerfTestSeed;
		Actor->RadiusM = StTerrainWorldPerfTestRadiusM;
		Actor->BuildWorld();
		return Actor;
	}

	UProceduralMeshComponent* StTerrainWorldPerfTestNewComponent(AStTerrainWorld& Terrain)
	{
		UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(&Terrain);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Terrain.GetRootComponent());
		Component->RegisterComponent();
		return Component;
	}

	void StTerrainWorldPerfTestDestroy(UProceduralMeshComponent* Component)
	{
		if (IsValid(Component))
		{
			Component->ClearAllMeshSections();
			Component->DestroyComponent();
		}
	}
}

// 1. Per-chunk rebuild cost on 20 Near chunks: mesh build, section upload without
// collision, and the full ApplyToProcMesh (section + synchronous collision cook).
// The collision share is the difference; the numbers go to the log for evidence.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainPerfRebuildCostTest,
	"Game.Terrain.PerfRebuildCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainPerfRebuildCostTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldPerfTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainPerfRebuildCost"));
	AStTerrainWorld* Terrain = StTerrainWorldPerfTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	// Same zone height source the production actor loads (docs/data/world).
	TArray<StTerrain::FZoneDef> ZoneStorage;
	StTerrain::FZoneHeightCtx HeightCtx;
	FString ZoneError;
	const bool bZonesLoaded = StTerrain::LoadZoneHeightCtx(
		FPaths::ProjectDir() / TEXT("docs/data/world"), ZoneStorage, HeightCtx, ZoneError);
	AddInfo(FString::Printf(TEXT("PERF-HITCH zone height source: %s (%s)"),
		bZonesLoaded ? TEXT("zones") : TEXT("noise-fallback"), *ZoneError));
	TestTrue(TEXT("zone height data loads for the measurement"), bZonesLoaded);

	const StTerrain::FZoneHeightCtx* HeightPtr = bZonesLoaded ? &HeightCtx : nullptr;
	const FVector2D DefaultFocus(0.0, 0.0);

	TArray<FIntPoint> NearCoords;
	for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain->GetChunkRings())
	{
		if (Pair.Value == StTerrain::ELodRing::Near)
		{
			NearCoords.Add(Pair.Key);
		}
	}
	NearCoords.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	});
	if (!TestTrue(TEXT("at least 20 Near chunks to sample"), NearCoords.Num() >= StTerrainWorldPerfTestChunkSamples))
	{
		return false;
	}

	// Warm-up chunk: first section/cook pays one-time engine costs.
	{
		const StTerrain::FChunkMesh WarmMesh = StTerrain::BuildLodChunkMesh(
			Terrain->Seed, NearCoords[0], HeightPtr, DefaultFocus);
		UProceduralMeshComponent* Warm = StTerrainWorldPerfTestNewComponent(*Terrain);
		StTerrain::ApplyToProcMesh(*Warm, WarmMesh);
		StTerrainWorldPerfTestDestroy(Warm);
	}

	FTimingStat MeshStat;
	FTimingStat SectionNoCollStat;
	FTimingStat ApplyStat;
	int32 Sampled = 0;
	for (const FIntPoint& Coord : NearCoords)
	{
		if (Sampled >= StTerrainWorldPerfTestChunkSamples)
		{
			break;
		}
		++Sampled;

		double Start = FPlatformTime::Seconds();
		const StTerrain::FChunkMesh Mesh = StTerrain::BuildLodChunkMesh(
			Terrain->Seed, Coord, HeightPtr, DefaultFocus);
		MeshStat.Add((FPlatformTime::Seconds() - Start) * 1000.0);

		// Section upload without collision: the render-side floor of an apply.
		UProceduralMeshComponent* NoCollComponent = StTerrainWorldPerfTestNewComponent(*Terrain);
		Start = FPlatformTime::Seconds();
		NoCollComponent->CreateMeshSection(0, Mesh.Verts, Mesh.Tris, Mesh.Normals,
			TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(),
			/*bCreateCollision*/ false);
		SectionNoCollStat.Add((FPlatformTime::Seconds() - Start) * 1000.0);
		StTerrainWorldPerfTestDestroy(NoCollComponent);

		// Full production apply: section + bCreateCollision (collision cook).
		UProceduralMeshComponent* ApplyComponent = StTerrainWorldPerfTestNewComponent(*Terrain);
		Start = FPlatformTime::Seconds();
		StTerrain::ApplyToProcMesh(*ApplyComponent, Mesh);
		ApplyStat.Add((FPlatformTime::Seconds() - Start) * 1000.0);
		StTerrainWorldPerfTestDestroy(ApplyComponent);
	}

	const double CollisionAvg = ApplyStat.AvgMs() - SectionNoCollStat.AvgMs();
	const double CollisionMax = FMath::Max(ApplyStat.MaxMs - SectionNoCollStat.MaxMs, 0.0);
	AddInfo(FString::Printf(TEXT("PERF-HITCH per-chunk ms over %d Near chunks: mesh avg=%.3f max=%.3f | section(no collision) avg=%.3f max=%.3f | apply(section+collision) avg=%.3f max=%.3f | collision(delta) avg=%.3f max=%.3f"),
		Sampled,
		MeshStat.AvgMs(), MeshStat.MaxMs,
		SectionNoCollStat.AvgMs(), SectionNoCollStat.MaxMs,
		ApplyStat.AvgMs(), ApplyStat.MaxMs,
		CollisionAvg, CollisionMax));

	TestEqual(TEXT("sampled 20 Near chunks"), Sampled, StTerrainWorldPerfTestChunkSamples);

	if (ApplyStat.AvgMs() >= StTerrainWorldPerfTestBudgetMs * 2.0)
	{
		AddWarning(FString::Printf(
			TEXT("PERF-HITCH apply average %.3f ms/chunk >= 2x RebuildBudgetMs (%.1f ms): rebuild pipeline needs the budget queue, threshold not nudged"),
			ApplyStat.AvgMs(), StTerrainWorldPerfTestBudgetMs));
	}
	if (CollisionAvg >= 2.0)
	{
		AddInfo(TEXT("PERF-HITCH collision cook dominates (>= 2 ms/chunk): async cooking is warranted"));
	}
	else
	{
		AddInfo(TEXT("PERF-HITCH collision cook is below 2 ms/chunk: the hitch is NOT collision cooking"));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
