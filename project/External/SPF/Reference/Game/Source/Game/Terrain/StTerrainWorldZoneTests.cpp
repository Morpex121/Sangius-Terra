// GEN-2g gates: AStTerrainWorld builds the relief from ZoneHeightM, keeps the
// zone-driven scatter instances (data only) and water descriptors from water
// zones. GEN-1 path (no zone data) stays bit-for-bit; its hash gate is unchanged.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Terrain/StTerrainScatter.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "Terrain/StTerrainZones.h"

namespace StTerrainWorldZoneTest
{
	constexpr int32 StTerrainWorldZoneTestSeed = 1337;
	constexpr float StTerrainWorldZoneTestRadiusM = 512.0f;

	AStTerrainWorld* StTerrainWorldZoneTestSpawn(UWorld* World)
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
		Actor->Seed = StTerrainWorldZoneTestSeed;
		Actor->RadiusM = StTerrainWorldZoneTestRadiusM;
		Actor->BuildWorld();
		return Actor;
	}

	FString StTerrainWorldZoneTestWorldDir()
	{
		return FPaths::ProjectDir() / TEXT("docs/data/world");
	}

	// Nearest built vertex (world cm, from the live PMC section) to a target in metres.
	bool StTerrainWorldZoneTestNearestVertex(const AStTerrainWorld& Terrain,
		double TargetXM, double TargetYM, FVector& OutWorldCm, double& OutDistSqM)
	{
		OutDistSqM = TNumericLimits<double>::Max();
		bool bFound = false;
		for (const TPair<FIntPoint, StTerrain::ELodRing>& Pair : Terrain.GetChunkRings())
		{
			UProceduralMeshComponent* Component = Terrain.GetChunkComponent(Pair.Key);
			const FProcMeshSection* Section = Component ? Component->GetProcMeshSection(0) : nullptr;
			if (Section == nullptr)
			{
				continue;
			}
			const FTransform ComponentTransform = Component->GetComponentTransform();
			for (const FProcMeshVertex& Vert : Section->ProcVertexBuffer)
			{
				const FVector WorldPos = ComponentTransform.TransformPosition(Vert.Position);
				const double Dx = WorldPos.X * 0.01 - TargetXM;
				const double Dy = WorldPos.Y * 0.01 - TargetYM;
				const double DistSq = Dx * Dx + Dy * Dy;
				if (DistSq < OutDistSqM)
				{
					OutDistSqM = DistSq;
					OutWorldCm = WorldPos;
					bFound = true;
				}
			}
		}
		return bFound;
	}

	void StTerrainWorldZoneTestFeed(uint64& Hash, const void* Data, int32 NumBytes)
	{
		const uint8* Ptr = static_cast<const uint8*>(Data);
		for (int32 i = 0; i < NumBytes; ++i)
		{
			Hash ^= static_cast<uint64>(Ptr[i]);
			Hash *= 1099511628211ull;
		}
	}

	// FNV-1a over (X, Y, GetChunkHash) in a fixed coordinate order (GEN-2d idiom).
	uint64 StTerrainWorldZoneTestFold(const AStTerrainWorld& Terrain)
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
			StTerrainWorldZoneTestFeed(Hash, &Coord.X, sizeof(int32));
			StTerrainWorldZoneTestFeed(Hash, &Coord.Y, sizeof(int32));
			const uint64 ChunkHash = Terrain.GetChunkHash(Coord);
			StTerrainWorldZoneTestFeed(Hash, &ChunkHash, sizeof(uint64));
		}
		return Hash;
	}
}

// 1. Structure is unchanged by the height source: same rings, vertex budget and
// collision count as GEN-2d; zone data is actually the surface source.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldZoneBuildsTest,
	"Game.Terrain.WorldZoneBuilds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldZoneBuildsTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldZoneTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldZoneBuilds"));
	AStTerrainWorld* Terrain = StTerrainWorldZoneTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	TestTrue(TEXT("zone height data loaded from docs/data/world"), Terrain->HasZoneData());
	AddInfo(FString::Printf(TEXT("GEN-2g built: chunks=%d Near=%d Mid=%d Far=%d verts=%d collision=%d"),
		Terrain->NumChunks(), Terrain->NumByRing(StTerrain::ELodRing::Near),
		Terrain->NumByRing(StTerrain::ELodRing::Mid),
		Terrain->NumByRing(StTerrain::ELodRing::Far), Terrain->GetTotalVerts(),
		Terrain->NumCollisionChunks()));

	TestEqual(TEXT("Near chunks == 25"), Terrain->NumByRing(StTerrain::ELodRing::Near), 25);
	TestEqual(TEXT("Mid chunks == 168"), Terrain->NumByRing(StTerrain::ELodRing::Mid), 168);
	TestEqual(TEXT("Far chunks == 668"), Terrain->NumByRing(StTerrain::ELodRing::Far), 668);
	TestEqual(TEXT("vertex total == 37533"), Terrain->GetTotalVerts(), 37533);
	TestEqual(TEXT("collision chunks == 25"), Terrain->NumCollisionChunks(), 25);
	return true;
}

// 2. Vertex heights follow ZoneHeightM: mountain bell, lake bed, flat spawn.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldZoneHeightAppliedTest,
	"Game.Terrain.WorldZoneHeightApplied",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldZoneHeightAppliedTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldZoneTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldZoneHeightApplied"));
	AStTerrainWorld* Terrain = StTerrainWorldZoneTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	FVector MountainVertex = FVector::ZeroVector;
	double MountainDistSq = 0.0;
	const bool bMountain = StTerrainWorldZoneTestNearestVertex(*Terrain, 230.0, 200.0,
		MountainVertex, MountainDistSq);
	TestTrue(TEXT("a built vertex exists near the mountain centre (230,200)"), bMountain);
	const double MountainZM = MountainVertex.Z * 0.01;
	AddInfo(FString::Printf(TEXT("GEN-2g height: mountain vertex (%.1f,%.1f) Z=%.3f m, dist=%.3f m"),
		MountainVertex.X * 0.01, MountainVertex.Y * 0.01, MountainZM, FMath::Sqrt(MountainDistSq)));
	TestTrue(TEXT("mountain centre vertex Z in [135,165] m"),
		MountainZM >= 135.0 && MountainZM <= 165.0);

	FVector LakeVertex = FVector::ZeroVector;
	double LakeDistSq = 0.0;
	const bool bLake = StTerrainWorldZoneTestNearestVertex(*Terrain, 0.0, -260.0,
		LakeVertex, LakeDistSq);
	TestTrue(TEXT("a built vertex exists near the lake centre (0,-260)"), bLake);
	const double LakeZM = LakeVertex.Z * 0.01;
	AddInfo(FString::Printf(TEXT("GEN-2g height: lake vertex (%.1f,%.1f) Z=%.3f m, dist=%.3f m"),
		LakeVertex.X * 0.01, LakeVertex.Y * 0.01, LakeZM, FMath::Sqrt(LakeDistSq)));
	TestTrue(TEXT("lake centre vertex Z == -6 m +-0.05"),
		LakeZM >= -6.05 && LakeZM <= -5.95);

	FVector SpawnVertex = FVector::ZeroVector;
	double SpawnDistSq = 0.0;
	const bool bSpawn = StTerrainWorldZoneTestNearestVertex(*Terrain, 0.0, 0.0,
		SpawnVertex, SpawnDistSq);
	TestTrue(TEXT("a built vertex exists at the spawn point (0,0)"), bSpawn);
	TestTrue(TEXT("spawn vertex sits exactly on the grid point"),
		FMath::Sqrt(SpawnDistSq) < 1e-4);
	const double SpawnZM = SpawnVertex.Z * 0.01;
	AddInfo(FString::Printf(TEXT("GEN-2g height: spawn vertex Z=%.3f m, dist=%.6f m"),
		SpawnZM, FMath::Sqrt(SpawnDistSq)));
	TestTrue(TEXT("spawn vertex above -0.1 m"), SpawnZM > -0.1);
	return true;
}

// 3. Determinism: two BuildWorld calls -> equal folded world hash (zone heights).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldZoneDeterminismTest,
	"Game.Terrain.WorldZoneDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldZoneDeterminismTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldZoneTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldZoneDeterminism"));
	AStTerrainWorld* Terrain = StTerrainWorldZoneTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	const int32 ChunksFirst = Terrain->NumChunks();
	const uint64 FoldFirst = StTerrainWorldZoneTestFold(*Terrain);
	Terrain->BuildWorld();
	const uint64 FoldSecond = StTerrainWorldZoneTestFold(*Terrain);

	AddInfo(FString::Printf(TEXT("GEN-2g world fold hash Seed=%d = %llu (GEN-2d baseline was 17609310070863014827, change is expected)"),
		StTerrainWorldZoneTestSeed, static_cast<unsigned long long>(FoldSecond)));
	TestEqual(TEXT("same seed -> identical zone world fold hash"), FoldFirst, FoldSecond);
	TestEqual(TEXT("registry size unchanged across rebuild"), Terrain->NumChunks(), ChunksFirst);
	TestTrue(TEXT("zone data used for the hash"), Terrain->HasZoneData());
	return true;
}

// 4. Water: FWaterBody only, every body inside a Liquid+Water zone, zero SPH.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldZoneWaterTest,
	"Game.Terrain.WorldZoneWater",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldZoneWaterTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldZoneTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldZoneWater"));
	AStTerrainWorld* Terrain = StTerrainWorldZoneTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	int32 Raw = 0;
	int32 Filtered = 0;
	Terrain->GetWaterDescriptorCounts(Raw, Filtered);
	const TArray<StTerrain::FWaterBody>& Bodies = Terrain->GetWaterBodies();
	AddInfo(FString::Printf(TEXT("GEN-2g water: bodies=%d descriptors raw=%d filtered=%d outsideWaterZones=%d"),
		Bodies.Num(), Raw, Filtered, Raw - Filtered));
	TestTrue(TEXT("at least one FWaterBody from water zones"), Bodies.Num() > 0);

	TArray<StTerrain::FZoneDef> Zones;
	StTerrain::FZoneHeightCtx Ctx;
	FString Error;
	const bool bLoaded = StTerrain::LoadZoneHeightCtx(StTerrainWorldZoneTestWorldDir(),
		Zones, Ctx, Error);
	TestTrue(TEXT("zone context loads in the test"), bLoaded);
	if (!bLoaded)
	{
		AddError(Error);
		return false;
	}

	int32 Outside = 0;
	for (const StTerrain::FWaterBody& Body : Bodies)
	{
		const FVector Centre = Body.Volume.Bounds.GetCenter();
		const int32 ZoneIndex = StTerrain::DominantZoneIndex(Zones,
			Centre.X * 0.01, Centre.Y * 0.01);
		const bool bInWater = ZoneIndex != INDEX_NONE
			&& Zones[ZoneIndex].Phase == TEXT("Liquid")
			&& Zones[ZoneIndex].MaterialName == TEXT("Water");
		if (!bInWater)
		{
			++Outside;
		}
	}
	TestEqual(TEXT("every FWaterBody centre lies in a Liquid+Water zone"), Outside, 0);

	int32 Particles = 0;
	URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(World.Get());
	if (Bridge)
	{
		Particles = Bridge->SphCore().ParticleCount();
	}
	TestEqual(TEXT("no SPH particles after BuildWorld"), Particles, 0);
	return true;
}

// 5. Scatter: data-only instances, per-ring tree budget, Z == ZoneHeightM.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldZoneScatterTest,
	"Game.Terrain.WorldZoneScatter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldZoneScatterTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldZoneTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldZoneScatter"));
	AStTerrainWorld* Terrain = StTerrainWorldZoneTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}
	TestTrue(TEXT("zone data loaded for scatter"), Terrain->HasZoneData());
	const TArray<StTerrain::FScatterRule>& Rules = Terrain->GetScatterRules();
	TestTrue(TEXT("props.csv rules loaded"), Rules.Num() > 0);

	TArray<StTerrain::FZoneDef> Zones;
	StTerrain::FZoneHeightCtx Ctx;
	FString Error;
	const bool bLoaded = StTerrain::LoadZoneHeightCtx(StTerrainWorldZoneTestWorldDir(),
		Zones, Ctx, Error);
	TestTrue(TEXT("zone context loads in the test"), bLoaded);
	if (!bLoaded)
	{
		AddError(Error);
		return false;
	}

	int32 TreeNear = 0;
	int32 TreeMidFar = 0;
	int32 Grass = 0;
	int32 Rock = 0;
	int32 Reed = 0;
	int32 Boulder = 0;
	int32 Other = 0;
	int32 Checked = 0;
	int32 MissingZ = 0;
	int32 InvalidRule = 0;
	double MaxDeltaM = 0.0;

	for (const TPair<FIntPoint, TArray<StTerrain::FScatterInstance>>& Pair
		: Terrain->GetScatterByChunk())
	{
		const StTerrain::ELodRing Ring = StTerrain::ClassifyChunk(Pair.Key);
		for (int32 Index = 0; Index < Pair.Value.Num(); ++Index)
		{
			const StTerrain::FScatterInstance& Instance = Pair.Value[Index];
			FString Kind;
			if (Rules.IsValidIndex(Instance.RuleIndex))
			{
				Kind = Rules[Instance.RuleIndex].Kind;
			}
			else
			{
				++InvalidRule;
			}

			if (Kind == TEXT("tree"))
			{
				if (Ring == StTerrain::ELodRing::Near)
				{
					++TreeNear;
				}
				else
				{
					++TreeMidFar;
				}
			}
			else if (Kind == TEXT("grass")) { ++Grass; }
			else if (Kind == TEXT("rock")) { ++Rock; }
			else if (Kind == TEXT("reed")) { ++Reed; }
			else if (Kind == TEXT("boulder")) { ++Boulder; }
			else { ++Other; }

			const double ExpectedM = StTerrain::ZoneHeightM(Ctx, Instance.PosM.X, Instance.PosM.Y);
			double StoredM = 0.0;
			if (Terrain->GetInstanceZM(Pair.Key, Index, StoredM))
			{
				MaxDeltaM = FMath::Max(MaxDeltaM, FMath::Abs(StoredM - ExpectedM));
			}
			else
			{
				++MissingZ;
			}
			++Checked;
		}
	}

	AddInfo(FString::Printf(TEXT("GEN-2g scatter: total=%d treeNear=%d treeMidFar=%d grass=%d rock=%d reed=%d boulder=%d other=%d"),
		Checked, TreeNear, TreeMidFar, Grass, Rock, Reed, Boulder, Other));
	AddInfo(FString::Printf(TEXT("GEN-2g scatter: numInstances(tree)=%d numAll=%d hash=%llu maxZDeltaM=%.6f"),
		Terrain->NumInstances(TEXT("tree")), Terrain->NumScatterInstances(),
		static_cast<unsigned long long>(Terrain->GetInstanceHash()), MaxDeltaM));

	TestTrue(TEXT("scatter is not empty"), Checked > 0);
	TestEqual(TEXT("every instance has a stored Z"), MissingZ, 0);
	TestEqual(TEXT("every instance rule index resolves"), InvalidRule, 0);
	TestTrue(TEXT("trees Near <= 400"), TreeNear <= 400);
	TestTrue(TEXT("trees Mid+Far <= 4000"), TreeMidFar <= 4000);
	TestTrue(TEXT("instance Z == ZoneHeightM within 1e-3 m"), MaxDeltaM <= 1e-3);
	TestEqual(TEXT("NumInstances(tree) matches the stored ring totals"),
		Terrain->NumInstances(TEXT("tree")), TreeNear + TreeMidFar);
	TestEqual(TEXT("NumScatterInstances() matches the stored count"),
		Terrain->NumScatterInstances(), Checked);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainWorldRockSeatTest,
	"Game.Terrain.WorldRockSeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainWorldRockSeatTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("StTerrainWorldRockSeat"));
	AStTerrainWorld* Terrain = StTerrainWorldZoneTest::StTerrainWorldZoneTestSpawn(World.Get());
	if (!TestNotNull(TEXT("world"), Terrain)) { return false; }
	int32 Total = 0, Seated = 0, Sloped = 0;
	for (int32 L = 0; L < Terrain->NumIsmLayers(); ++L)
	{
		FString Pool;
		StTerrain::ELodRing Ring;
		int32 Count = 0;
		if (!Terrain->GetIsmLayerInfo(L, Pool, Ring, Count)
			|| (Pool != TEXT("rock") && Pool != TEXT("boulder"))) { continue; }
		auto* Layer = Terrain->GetIsmComponent(L);
		auto* Ground = Terrain->GetChunkComponent(Terrain->GetIsmChunkCoord(L));
		if (!Ground || !Layer || !Layer->GetStaticMesh()) { AddError(TEXT("Missing rock mesh or ground")); return false; }
		const FBox Box = Layer->GetStaticMesh()->GetBoundingBox();
		const FVector Anchor = Box.GetCenter() - FVector::UpVector * (.5 * Box.GetExtent().Z);
		for (int32 I = 0; I < Count; ++I)
		{
			++Total;
			FTransform Xf;
			if (!Layer->GetInstanceTransform(I, Xf, true)) { continue; }
			const FVector P = Ground->GetComponentTransform().InverseTransformPosition(Xf.TransformPosition(Anchor));
			const FVector Up = Xf.GetUnitAxis(EAxis::Z);
			bool bFound = false;
			for (int32 S = 0; S < Ground->GetNumSections() && !bFound; ++S)
			{
				const FProcMeshSection* Section = Ground->GetProcMeshSection(S);
				if (!Section) { continue; }
				const auto& V = Section->ProcVertexBuffer;
				const auto& T = Section->ProcIndexBuffer;
				for (int32 J = 0; J + 2 < T.Num(); J += 3)
				{
					const FVector A = V[T[J]].Position, B = V[T[J + 1]].Position, C = V[T[J + 2]].Position;
					if (!FMath::ClosestPointOnTriangleToPoint(P, A, B, C).Equals(P, .1)) { continue; }
					const FVector N = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
					if ((N | Up) < .9999) { continue; }
					bFound = true;
					++Seated;
					if (N.Z < .99) { ++Sloped; }
					break;
				}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("Rock seats %d/%d, sloped %d"), Seated, Total, Sloped));
	TestTrue(TEXT("tested steep terrain"), Sloped > 0);
	TestEqual(TEXT("all stone anchors rest on their rendered triangles"), Seated, Total);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
