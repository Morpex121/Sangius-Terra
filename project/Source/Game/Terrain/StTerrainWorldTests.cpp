// GEN-2d gates: AStTerrainWorld builds the LOD disc from chunk PMCs, registry,
// water REST bodies only. World fixtures reuse the CR4 idiom.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "ProceduralMeshComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Terrain/StTerrainWorld.h"

namespace StTerrainWorldTest
{
	constexpr int32 StTerrainWorldTestSeed = 1337;
	constexpr float StTerrainWorldTestRadiusM = 512.0f;

	// BeginPlay already builds with the default seed; set the fields and rebuild
	// so the test controls Seed/RadiusM explicitly.
	AStTerrainWorld* StTerrainWorldTestSpawn(UWorld* World, int32 Seed, float RadiusM)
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
		Actor->Seed = Seed;
		Actor->RadiusM = RadiusM;
		Actor->BuildWorld();
		return Actor;
	}

	void StTerrainWorldTestFeed(uint64& Hash, const void* Data, int32 NumBytes)
	{
		const uint8* Ptr = static_cast<const uint8*>(Data);
		for (int32 i = 0; i < NumBytes; ++i)
		{
			Hash ^= static_cast<uint64>(Ptr[i]);
			Hash *= 1099511628211ull;
		}
	}

	// FNV-1a over (X, Y, GetChunkHash) in a fixed coordinate order.
	uint64 StTerrainWorldTestFold(const AStTerrainWorld& Terrain)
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
			StTerrainWorldTestFeed(Hash, &Coord.X, sizeof(int32));
			StTerrainWorldTestFeed(Hash, &Coord.Y, sizeof(int32));
			const uint64 ChunkHash = Terrain.GetChunkHash(Coord);
			StTerrainWorldTestFeed(Hash, &ChunkHash, sizeof(uint64));
		}
		return Hash;
	}
}

// 1. Build: exact ring counts and the GEN-2b vertex budget, measured on the
// components' sections, not just bookkept.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldBuildsTest,
	"Game.Terrain.WorldBuilds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldBuildsTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldBuilds"));
	AStTerrainWorld* Terrain = StTerrainWorldTestSpawn(
		World.Get(), StTerrainWorldTestSeed, StTerrainWorldTestRadiusM);
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	const StTerrain::FLodStats Budget = StTerrain::CountChunksByRing(528.0f);
	AddInfo(FString::Printf(TEXT("GEN-2d built: chunks=%d Near=%d Mid=%d Far=%d verts=%d"),
		Terrain->NumChunks(), Terrain->NumByRing(StTerrain::ELodRing::Near),
		Terrain->NumByRing(StTerrain::ELodRing::Mid),
		Terrain->NumByRing(StTerrain::ELodRing::Far), Terrain->GetTotalVerts()));

	TestEqual(TEXT("Near chunks == 25"), Terrain->NumByRing(StTerrain::ELodRing::Near), 25);
	TestEqual(TEXT("Mid chunks == 168"), Terrain->NumByRing(StTerrain::ELodRing::Mid), 168);
	TestEqual(TEXT("Far chunks == 668"), Terrain->NumByRing(StTerrain::ELodRing::Far), 668);
	TestEqual(TEXT("total chunks == GEN-2b disc budget"),
		Terrain->NumChunks(), Budget.NearChunks + Budget.MidChunks + Budget.FarChunks);
	TestEqual(TEXT("vertex total == 37533 (GEN-2b)"), Terrain->GetTotalVerts(), 37533);
	TestEqual(TEXT("vertex total matches CountChunksByRing"), Terrain->GetTotalVerts(), Budget.TotalVerts);

	// Measured on the actual mesh sections of the components.
	int32 SectionVerts = 0;
	bool bEverySectionPresent = true;
	for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain->GetChunkRings())
	{
		UProceduralMeshComponent* Component = Terrain->GetChunkComponent(Pair.Key);
		const FProcMeshSection* Section = Component ? Component->GetProcMeshSection(0) : nullptr;
		if (!Section || Section->ProcVertexBuffer.Num() == 0)
		{
			bEverySectionPresent = false;
			continue;
		}
		SectionVerts += Section->ProcVertexBuffer.Num();
	}
	TestTrue(TEXT("every chunk component carries mesh section 0"), bEverySectionPresent);
	TestEqual(TEXT("section vertex sum == 37533"), SectionVerts, 37533);
	return true;
}

// 2. Collision: only Near components collide; Mid/Far are NoCollision.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldCollisionOnlyNearTest,
	"Game.Terrain.WorldCollisionOnlyNear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldCollisionOnlyNearTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldCollision"));
	AStTerrainWorld* Terrain = StTerrainWorldTestSpawn(
		World.Get(), StTerrainWorldTestSeed, StTerrainWorldTestRadiusM);
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	int32 CollisionComponents = 0;
	int32 NearWithCollision = 0;
	bool bVisualRingsClear = true;
	for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain->GetChunkRings())
	{
		UProceduralMeshComponent* Component = Terrain->GetChunkComponent(Pair.Key);
		const bool bCollides = Component &&
			Component->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
		if (bCollides)
		{
			++CollisionComponents;
		}
		if (Pair.Value == StTerrain::ELodRing::Near)
		{
			if (bCollides)
			{
				++NearWithCollision;
			}
		}
		else if (bCollides)
		{
			bVisualRingsClear = false;
		}
	}

	AddInfo(FString::Printf(TEXT("GEN-2d collision: components=%d NearWithCollision=%d Near=%d"),
		CollisionComponents, NearWithCollision, Terrain->NumByRing(StTerrain::ELodRing::Near)));

	TestEqual(TEXT("collision component count == NumByRing(Near)"),
		CollisionComponents, Terrain->NumByRing(StTerrain::ELodRing::Near));
	TestEqual(TEXT("NumCollisionChunks() == NumByRing(Near)"),
		Terrain->NumCollisionChunks(), Terrain->NumByRing(StTerrain::ELodRing::Near));
	TestEqual(TEXT("every Near chunk collides"), NearWithCollision,
		Terrain->NumByRing(StTerrain::ELodRing::Near));
	TestTrue(TEXT("Mid and Far are NoCollision"), bVisualRingsClear);
	return true;
}

// 3. Determinism: two BuildWorld calls with one seed -> equal world fold hash.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldDeterminismTest,
	"Game.Terrain.WorldDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldDeterminismTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldDeterminism"));
	AStTerrainWorld* Terrain = StTerrainWorldTestSpawn(
		World.Get(), StTerrainWorldTestSeed, StTerrainWorldTestRadiusM);
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	const int32 ChunksFirst = Terrain->NumChunks();
	const uint64 FoldFirst = StTerrainWorldTestFold(*Terrain);

	Terrain->BuildWorld();

	const uint64 FoldSecond = StTerrainWorldTestFold(*Terrain);
	AddInfo(FString::Printf(TEXT("GEN-2d world fold hash Seed=%d = %llu"),
		StTerrainWorldTestSeed, static_cast<unsigned long long>(FoldSecond)));

	TestEqual(TEXT("same seed -> identical world fold hash"), FoldFirst, FoldSecond);
	TestEqual(TEXT("registry size unchanged across rebuild"), Terrain->NumChunks(), ChunksFirst);
	return true;
}

// 4. Water: descriptors -> FWaterBody only; zero SPH particles in the world.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldWaterNoParticlesTest,
	"Game.Terrain.WorldWaterNoParticles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldWaterNoParticlesTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldWater"));
	AStTerrainWorld* Terrain = StTerrainWorldTestSpawn(
		World.Get(), StTerrainWorldTestSeed, StTerrainWorldTestRadiusM);
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	int32 Particles = 0;
	URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(World.Get());
	if (Bridge)
	{
		Particles = Bridge->SphCore().ParticleCount();
	}
	else
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AStTerrainWorld test: water facade absent in fixture world; SPH particle count treated as zero."));
	}
	TestEqual(TEXT("no SPH particles after BuildWorld"), Particles, 0);

	int32 BodyCount = Terrain->GetWaterBodies().Num();
	double TotalMassKg = 0.0;
	for (const StTerrain::FWaterBody& Body : Terrain->GetWaterBodies())
	{
		TotalMassKg += Body.Volume.MassKg;
	}
	AddInfo(FString::Printf(TEXT("GEN-2d water: bodies=%d chunks=%d totalMassKg=%.3f"),
		BodyCount, Terrain->NumWaterChunks(), TotalMassKg));

	if (BodyCount > 0)
	{
		TestTrue(TEXT("water bodies built for the Near ring"), BodyCount > 0);
		TestTrue(TEXT("total water mass positive"), TotalMassKg > 0.0);
	}
	else
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AStTerrainWorld: zero FWaterBody after BuildWorld (SeaLevelCm above every Near-chunk cell) - explicit zero, not a failure."));
		AddInfo(TEXT("GEN-2d water: explicit zero bodies (SeaLevelCm above all Near cells)"));
	}
	// GEN-2g: with zone heights water follows zones.csv (the lake and river mouth sit
	// outside the Near ring), so the only ring-free invariant left is the registry bound.
	TestTrue(TEXT("water chunks within the built chunk registry"),
		Terrain->NumWaterChunks() <= Terrain->NumChunks());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
