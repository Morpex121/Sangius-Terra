// GEN-2k gates: LOD rings follow a moving focus. The disc is anchored at the
// origin and its budgets do not change; focus (0,0) reproduces GEN-2g bit-for-bit.
// Unity discipline: StTerrainWorldFocusTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/StTerrainChunk.h"
#include "Terrain/StTerrainLod.h"
#include "Terrain/StTerrainWorld.h"

namespace StTerrainWorldFocusTest
{
	constexpr int32 StTerrainWorldFocusTestSeed = 1337;
	constexpr float StTerrainWorldFocusTestRadiusM = 512.0f;
	constexpr uint64 StTerrainWorldFocusTestGen1Hash = 14728171355113804687ull;
	constexpr uint64 StTerrainWorldFocusTestGen2gFold = 11759603763693644600ull;
	constexpr int32 StTerrainWorldFocusTestMaxCollision = 40;
	constexpr int32 StTerrainWorldFocusTestMaxVerts = 45000;

	AStTerrainWorld* StTerrainWorldFocusTestSpawn(UWorld* World)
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
		Actor->Seed = StTerrainWorldFocusTestSeed;
		Actor->RadiusM = StTerrainWorldFocusTestRadiusM;
		Actor->BuildWorld();
		return Actor;
	}

	void StTerrainWorldFocusTestFeed(uint64& Hash, const void* Data, int32 NumBytes)
	{
		const uint8* Ptr = static_cast<const uint8*>(Data);
		for (int32 i = 0; i < NumBytes; ++i)
		{
			Hash ^= static_cast<uint64>(Ptr[i]);
			Hash *= 1099511628211ull;
		}
	}

	// FNV-1a over (X, Y, GetChunkHash) in a fixed coordinate order (GEN-2d idiom).
	uint64 StTerrainWorldFocusTestFold(const AStTerrainWorld& Terrain)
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
			StTerrainWorldFocusTestFeed(Hash, &Coord.X, sizeof(int32));
			StTerrainWorldFocusTestFeed(Hash, &Coord.Y, sizeof(int32));
			const uint64 ChunkHash = Terrain.GetChunkHash(Coord);
			StTerrainWorldFocusTestFeed(Hash, &ChunkHash, sizeof(uint64));
		}
		return Hash;
	}

	// Calls UpdateFocus until the queue is empty; returns the number of rebuilds.
	int32 StTerrainWorldFocusTestDrain(AStTerrainWorld& Terrain, const FVector& FocusCm)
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

	// One section border Z in ascending order (side: 0=W, 1=E, 2=S, 3=N).
	bool StTerrainWorldFocusTestEdgeZ(UProceduralMeshComponent& Component,
		int32 Cells, int32 Side, TArray<float>& OutZ)
	{
		const FProcMeshSection* Section = Component.GetProcMeshSection(0);
		const int32 Width = Cells + 1;
		if (Section == nullptr || Section->ProcVertexBuffer.Num() != Width * Width)
		{
			return false;
		}
		OutZ.Reset(Cells + 1);
		for (int32 Index = 0; Index <= Cells; ++Index)
		{
			int32 VertIndex = 0;
			if (Side == 0) { VertIndex = Index * Width + 0; }
			else if (Side == 1) { VertIndex = Index * Width + Cells; }
			else if (Side == 2) { VertIndex = Index; }
			else { VertIndex = Cells * Width + Index; }
			OutZ.Add(Section->ProcVertexBuffer[VertIndex].Position.Z);
		}
		return true;
	}

	// Gap between the fine border and the coarse edge it interpolates. Corner
	// vertices are skipped: they may be overwritten by the perpendicular side's
	// stitch and are measured by that side's own pair.
	float StTerrainWorldFocusTestGap(const TArray<float>& FineZ,
		const TArray<float>& CoarseZ, int32 FineCells, int32 CoarseCells)
	{
		const int32 Ratio = FMath::Max(FineCells / FMath::Max(CoarseCells, 1), 1);
		float MaxGap = 0.0f;
		for (int32 Index = 1; Index < FineCells; ++Index)
		{
			int32 Seg = Index / Ratio;
			if (Seg >= CoarseCells)
			{
				Seg = CoarseCells - 1;
			}
			const float T = static_cast<float>(Index - Seg * Ratio) / static_cast<float>(Ratio);
			const float ZInterp = FMath::Lerp(CoarseZ[Seg], CoarseZ[Seg + 1], T);
			MaxGap = FMath::Max(MaxGap, FMath::Abs(FineZ[Index] - ZInterp));
		}
		return MaxGap;
	}
}

// 1. Without UpdateFocus the world is exactly GEN-2g: rings, verts, collision,
// fold hash and the untouched GEN-1 core hash.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainFocusDefaultUnchangedTest,
	"Game.Terrain.FocusDefaultUnchanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainFocusDefaultUnchangedTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldFocusTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainFocusDefaultUnchanged"));
	AStTerrainWorld* Terrain = StTerrainWorldFocusTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	TestEqual(TEXT("Near chunks == 25 (GEN-2g)"), Terrain->NumByRing(StTerrain::ELodRing::Near), 25);
	TestEqual(TEXT("Mid chunks == 168 (GEN-2g)"), Terrain->NumByRing(StTerrain::ELodRing::Mid), 168);
	TestEqual(TEXT("Far chunks == 668 (GEN-2g)"), Terrain->NumByRing(StTerrain::ELodRing::Far), 668);
	TestEqual(TEXT("vertex total == 37533 (GEN-2g)"), Terrain->GetTotalVerts(), 37533);
	TestEqual(TEXT("collision chunks == 25 (GEN-2g)"), Terrain->NumCollisionChunks(), 25);
	TestEqual(TEXT("no pending rebuilds before any focus move"), Terrain->NumPendingRebuilds(), 0);
	TestEqual(TEXT("no focus rebuilds before any focus move"), Terrain->GetTotalFocusRebuilds(), 0);
	TestTrue(TEXT("focus starts at the origin"),
		Terrain->GetFocusM().Equals(FVector2D(0.0, 0.0), 1e-9));

	const uint64 Fold = StTerrainWorldFocusTestFold(*Terrain);
	AddInfo(FString::Printf(TEXT("GEN-2k default world fold = %llu (GEN-2g baseline %llu)"),
		static_cast<unsigned long long>(Fold),
		static_cast<unsigned long long>(StTerrainWorldFocusTestGen2gFold)));
	TestEqual(TEXT("default world fold hash == GEN-2g"), Fold, StTerrainWorldFocusTestGen2gFold);
    const auto OriginalCenter=Terrain->CenterChunk;
    Terrain->CenterChunk=FIntPoint(3,-2);
    const FTransform GridTransform=Terrain->GetActorTransform();
    TestTrue(TEXT("negative side of cell boundary"),Terrain->RegionAt(
        GridTransform.TransformPosition(FVector(-.01,3199.99,0.)))==FIntPoint(2,-2));
    TestTrue(TEXT("boundary belongs to next cell"),Terrain->RegionAt(
        GridTransform.TransformPosition(FVector(0.,3200.,0.)))==FIntPoint(3,-1));
    Terrain->CenterChunk=OriginalCenter;

	// GEN-1 untouched: 32x100 grid hash of (1337, (0,0)).
	StTerrain::FChunkParams Gen1Params;
	Gen1Params.Seed = StTerrainWorldFocusTestSeed;
	Gen1Params.Cells = 32;
	Gen1Params.CellSizeCm = 100.0f;
	Gen1Params.Coord = FIntPoint(0, 0);
	const uint64 Gen1Hash = StTerrain::HashChunk(StTerrain::BuildChunkMesh(Gen1Params));
	AddInfo(FString::Printf(TEXT("GEN-1 HashChunk = %llu"), static_cast<unsigned long long>(Gen1Hash)));
	TestEqual(TEXT("GEN-1 hash unchanged"), Gen1Hash, StTerrainWorldFocusTestGen1Hash);

	// Backward compatibility: the old signature equals focus (0,0).
	const FIntPoint Probes[4] = {
		FIntPoint(0, 0), FIntPoint(3, 0), FIntPoint(8, 0), FIntPoint(18, 0)};
	bool bSameClassification = true;
	for (const FIntPoint& Probe : Probes)
	{
		if (StTerrain::ClassifyChunk(Probe)
			!= StTerrain::ClassifyChunk(Probe, FVector2D(0.0, 0.0)))
		{
			bSameClassification = false;
		}
	}
	TestTrue(TEXT("ClassifyChunk(Coord) == ClassifyChunk(Coord, (0,0))"), bSameClassification);
	return true;
}

// 2. Focus on the lake: the chunk under the lake becomes Near with collision,
// the origin chunk loses its Near ring (no collision); after the queue drains.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainFocusMovesNearTest,
	"Game.Terrain.FocusMovesNear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainFocusMovesNearTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldFocusTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainFocusMovesNear"));
	AStTerrainWorld* Terrain = StTerrainWorldFocusTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	const FVector LakeFocusCm(0.0, -26000.0, 0.0);
	const int32 Rebuilt = StTerrainWorldFocusTestDrain(*Terrain, LakeFocusCm);
	TestTrue(TEXT("focus move rebuilt chunks"), Rebuilt > 0);
	TestEqual(TEXT("queue drained"), Terrain->NumPendingRebuilds(), 0);
	AddInfo(FString::Printf(TEXT("GEN-2k focus (0,-260) m: rebuilt=%d near=%d collision=%d verts=%d"),
		Rebuilt, Terrain->NumByRing(StTerrain::ELodRing::Near),
		Terrain->NumCollisionChunks(), Terrain->GetTotalVerts()));

	const FIntPoint LakeCoord(0, -8); // anchor (0,-256) m, 4 m from the focus
	const StTerrain::ELodRing LakeRing = Terrain->GetChunkRings().FindRef(LakeCoord);
	TestTrue(TEXT("chunk under the lake is Near"),
		LakeRing == StTerrain::ELodRing::Near);
	UProceduralMeshComponent* LakeComponent = Terrain->GetChunkComponent(LakeCoord);
	TestTrue(TEXT("chunk under the lake carries collision"),
		LakeComponent != nullptr
		&& LakeComponent->GetCollisionEnabled() != ECollisionEnabled::NoCollision);

	// The origin anchor sits 260 m from the lake focus: beyond the 256 m Mid edge,
	// so it moves Near -> Far (never Near); either way collision must be off.
	const FIntPoint OriginCoord(0, 0);
	const StTerrain::ELodRing OriginRing = Terrain->GetChunkRings().FindRef(OriginCoord);
	const float OriginDistanceM = 260.0f;
	int32 OriginRingIndex = static_cast<int32>(OriginRing);
	AddInfo(FString::Printf(TEXT("GEN-2k origin chunk ring=%d at %.1f m from the focus (256 m is the Mid/Far edge)"),
		OriginRingIndex, OriginDistanceM));
	TestTrue(TEXT("origin chunk left the Near ring"),
		OriginRing != StTerrain::ELodRing::Near);
	UProceduralMeshComponent* OriginComponent = Terrain->GetChunkComponent(OriginCoord);
	TestTrue(TEXT("origin chunk lost collision"),
		OriginComponent != nullptr
		&& OriginComponent->GetCollisionEnabled() == ECollisionEnabled::NoCollision);

	TestEqual(TEXT("collision chunks == Near chunks"), Terrain->NumCollisionChunks(),
		Terrain->NumByRing(StTerrain::ELodRing::Near));
	TestTrue(TEXT("Near chunks within budget 40"),
		Terrain->NumByRing(StTerrain::ELodRing::Near) <= StTerrainWorldFocusTestMaxCollision);
	TestTrue(TEXT("vertex total within budget 45000"),
		Terrain->GetTotalVerts() <= StTerrainWorldFocusTestMaxVerts);
	return true;
}

// 3. After a focus move the welded seams between different rings stay closed:
// the fine border equals the interpolation of the coarse edge on 10 pairs.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainFocusSeamsHoldTest,
	"Game.Terrain.FocusSeamsHold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainFocusSeamsHoldTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldFocusTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainFocusSeamsHold"));
	AStTerrainWorld* Terrain = StTerrainWorldFocusTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	StTerrainWorldFocusTestDrain(*Terrain, FVector(0.0, -26000.0, 0.0));

	TArray<FIntPoint> Coords;
	Terrain->GetChunkRings().GetKeys(Coords);
	Coords.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	});

	int32 CheckedPairs = 0;
	float MaxGap = 0.0f;
	for (const FIntPoint& West : Coords)
	{
		if (CheckedPairs >= 10)
		{
			break;
		}
		const FIntPoint East(West.X + 1, West.Y);
		const StTerrain::ELodRing WestRing = Terrain->GetChunkRings().FindRef(West);
		const StTerrain::ELodRing* EastRingPtr = Terrain->GetChunkRings().Find(East);
		if (EastRingPtr == nullptr || *EastRingPtr == WestRing)
		{
			continue;
		}
		const bool bWestFine = static_cast<int32>(WestRing) < static_cast<int32>(*EastRingPtr);
		const FIntPoint FineCoord = bWestFine ? West : East;
		const FIntPoint CoarseCoord = bWestFine ? East : West;
		const int32 FineCells = StTerrain::MakeLodParams(Terrain->Seed, FineCoord,
			Terrain->GetChunkRings().FindRef(FineCoord)).Cells;
		const int32 CoarseCells = StTerrain::MakeLodParams(Terrain->Seed, CoarseCoord,
			Terrain->GetChunkRings().FindRef(CoarseCoord)).Cells;
		UProceduralMeshComponent* FineComponent = Terrain->GetChunkComponent(FineCoord);
		UProceduralMeshComponent* CoarseComponent = Terrain->GetChunkComponent(CoarseCoord);
		if (FineComponent == nullptr || CoarseComponent == nullptr)
		{
			continue;
		}
		TArray<float> FineZ;
		TArray<float> CoarseZ;
		const bool bFineOk = StTerrainWorldFocusTestEdgeZ(*FineComponent, FineCells, 1, FineZ);
		const bool bCoarseOk = StTerrainWorldFocusTestEdgeZ(*CoarseComponent, CoarseCells, 0, CoarseZ);
		if (!bFineOk || !bCoarseOk)
		{
			continue;
		}
		const float Gap = StTerrainWorldFocusTestGap(FineZ, CoarseZ, FineCells, CoarseCells);
		MaxGap = FMath::Max(MaxGap, Gap);
		TestTrue(TEXT("W|E ring-border gap below 1e-3 cm"), Gap < 1.0e-3f);
		++CheckedPairs;
	}

	for (const FIntPoint& South : Coords)
	{
		if (CheckedPairs >= 10)
		{
			break;
		}
		const FIntPoint North(South.X, South.Y + 1);
		const StTerrain::ELodRing SouthRing = Terrain->GetChunkRings().FindRef(South);
		const StTerrain::ELodRing* NorthRingPtr = Terrain->GetChunkRings().Find(North);
		if (NorthRingPtr == nullptr || *NorthRingPtr == SouthRing)
		{
			continue;
		}
		const bool bSouthFine = static_cast<int32>(SouthRing) < static_cast<int32>(*NorthRingPtr);
		const FIntPoint FineCoord = bSouthFine ? South : North;
		const FIntPoint CoarseCoord = bSouthFine ? North : South;
		const int32 FineCells = StTerrain::MakeLodParams(Terrain->Seed, FineCoord,
			Terrain->GetChunkRings().FindRef(FineCoord)).Cells;
		const int32 CoarseCells = StTerrain::MakeLodParams(Terrain->Seed, CoarseCoord,
			Terrain->GetChunkRings().FindRef(CoarseCoord)).Cells;
		UProceduralMeshComponent* FineComponent = Terrain->GetChunkComponent(FineCoord);
		UProceduralMeshComponent* CoarseComponent = Terrain->GetChunkComponent(CoarseCoord);
		if (FineComponent == nullptr || CoarseComponent == nullptr)
		{
			continue;
		}
		TArray<float> FineZ;
		TArray<float> CoarseZ;
		const int32 FineSide = bSouthFine ? 3 : 2;   // fine N vs fine S
		const int32 CoarseSide = bSouthFine ? 2 : 3; // coarse S vs coarse N
		const bool bFineOk = StTerrainWorldFocusTestEdgeZ(*FineComponent, FineCells, FineSide, FineZ);
		const bool bCoarseOk = StTerrainWorldFocusTestEdgeZ(*CoarseComponent, CoarseCells, CoarseSide, CoarseZ);
		if (!bFineOk || !bCoarseOk)
		{
			continue;
		}
		const float Gap = StTerrainWorldFocusTestGap(FineZ, CoarseZ, FineCells, CoarseCells);
		MaxGap = FMath::Max(MaxGap, Gap);
		TestTrue(TEXT("S|N ring-border gap below 1e-3 cm"), Gap < 1.0e-3f);
		++CheckedPairs;
	}

	AddInfo(FString::Printf(TEXT("GEN-2k seams after focus (0,-260) m: pairs=%d maxGap=%.6f cm"),
		CheckedPairs, MaxGap));
	TestEqual(TEXT("measured 10 ring-border pairs"), CheckedPairs, 10);
	return true;
}

// 4. Ring budget for five foci (centre, lake, mountain, lava, disc edge):
// collision chunks <= 40, verts <= 45000, counts equal the pure classifier.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainFocusBudgetTest,
	"Game.Terrain.FocusBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainFocusBudgetTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldFocusTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainFocusBudget"));
	AStTerrainWorld* Terrain = StTerrainWorldFocusTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world actor"), Terrain))
	{
		return false;
	}

	const FVector FociCm[5] = {
		FVector(0.0, 0.0, 0.0),           // centre
		FVector(0.0, -26000.0, 0.0),      // lake (0,-260) m
		FVector(23000.0, 20000.0, 0.0),   // mountain (230,200) m
		FVector(-17000.0, -23000.0, 0.0), // lava (-170,-230) m
		FVector(50000.0, 0.0, 0.0)        // disc edge (500,0) m
	};
	const TCHAR* Labels[5] = {
		TEXT("centre"), TEXT("lake"), TEXT("mountain"), TEXT("lava"), TEXT("edge")};

	int32 MaxCollision = 0;
	int32 MaxVertsSeen = 0;
	bool bAllWithinBudget = true;
	bool bAnyMomentBudget = true;
	bool bAllMatchClassifier = true;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		// Drain step by step so the budget is checked at every moment, not only
		// once the queue is empty.
		int32 Rebuilt = 0;
		for (int32 Guard = 0; Guard < 4096; ++Guard)
		{
			const int32 Step = Terrain->UpdateFocus(FociCm[Index]);
			Rebuilt += Step;
			const int32 StepCollision = Terrain->NumCollisionChunks();
			MaxCollision = FMath::Max(MaxCollision, StepCollision);
			MaxVertsSeen = FMath::Max(MaxVertsSeen, Terrain->GetTotalVerts());
			if (StepCollision > StTerrainWorldFocusTestMaxCollision
				|| Terrain->GetTotalVerts() > StTerrainWorldFocusTestMaxVerts)
			{
				bAnyMomentBudget = false;
			}
			if (Step == 0 && Terrain->NumPendingRebuilds() == 0)
			{
				break;
			}
		}
		const FVector2D FocusM(FociCm[Index].X * 0.01, FociCm[Index].Y * 0.01);
		const StTerrain::FLodStats Stats = StTerrain::CountChunksByRing(528.0f, FocusM);
		const int32 Collision = Terrain->NumCollisionChunks();

		AddInfo(FString::Printf(TEXT("GEN-2k budget %s: rebuilt=%d Near=%d Mid=%d Far=%d collision=%d verts=%d"),
			Labels[Index], Rebuilt, Terrain->NumByRing(StTerrain::ELodRing::Near),
			Terrain->NumByRing(StTerrain::ELodRing::Mid),
			Terrain->NumByRing(StTerrain::ELodRing::Far), Collision, Terrain->GetTotalVerts()));

		if (Collision > StTerrainWorldFocusTestMaxCollision
			|| Terrain->GetTotalVerts() > StTerrainWorldFocusTestMaxVerts
			|| Collision != Terrain->NumByRing(StTerrain::ELodRing::Near))
		{
			bAllWithinBudget = false;
		}
		if (Terrain->NumByRing(StTerrain::ELodRing::Near) != Stats.NearChunks
			|| Terrain->NumByRing(StTerrain::ELodRing::Mid) != Stats.MidChunks
			|| Terrain->NumByRing(StTerrain::ELodRing::Far) != Stats.FarChunks
			|| Terrain->GetTotalVerts() != Stats.TotalVerts)
		{
			bAllMatchClassifier = false;
		}
	}

	AddInfo(FString::Printf(TEXT("GEN-2k budget: maxCollisionSeen=%d maxVertsSeen=%d (limits %d/%d), maxChunkRebuildMs=%.3f"),
		MaxCollision, MaxVertsSeen, StTerrainWorldFocusTestMaxCollision,
		StTerrainWorldFocusTestMaxVerts, Terrain->GetMaxFocusRebuildMs()));
	TestTrue(TEXT("collision <= 40 and verts <= 45000 after every drain step"), bAnyMomentBudget);
	TestTrue(TEXT("collision <= 40 and verts <= 45000 for every focus"), bAllWithinBudget);
	TestTrue(TEXT("world rings and verts match CountChunksByRing for every focus"),
		bAllMatchClassifier);
	return true;
}

// 5. Determinism: one focus, two worlds -> identical folded hash (printed).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainFocusDeterminismTest,
	"Game.Terrain.FocusDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainFocusDeterminismTest::RunTest(const FString& Parameters)
{
	using namespace StTerrainWorldFocusTest;
	CreatureFightFixture::FWorld World(TEXT("StTerrainFocusDeterminism"));
	AStTerrainWorld* TerrainA = StTerrainWorldFocusTestSpawn(World.Get());
	AStTerrainWorld* TerrainB = StTerrainWorldFocusTestSpawn(World.Get());
	if (!TestNotNull(TEXT("terrain world A"), TerrainA)
		|| !TestNotNull(TEXT("terrain world B"), TerrainB))
	{
		return false;
	}

	const FVector FocusCm(0.0, -26000.0, 0.0);
	StTerrainWorldFocusTestDrain(*TerrainA, FocusCm);
	StTerrainWorldFocusTestDrain(*TerrainB, FocusCm);
	const uint64 FoldA = StTerrainWorldFocusTestFold(*TerrainA);
	const uint64 FoldB = StTerrainWorldFocusTestFold(*TerrainB);

	AddInfo(FString::Printf(TEXT("GEN-2k determinism focus (0,-260) m: foldA=%llu foldB=%llu"),
		static_cast<unsigned long long>(FoldA),
		static_cast<unsigned long long>(FoldB)));
	TestEqual(TEXT("two worlds, one focus -> identical fold hash"), FoldA, FoldB);
	TestTrue(TEXT("fold hash is not the GEN-2g default"), FoldA != StTerrainWorldFocusTestGen2gFold);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
