// SHARD-HOOK (SIMLOAD-D-HOOK): the lab cut path classifies every kerf chip through
// SimLoadShard::ClassifyShard (ADDENDUM D). Below-threshold chips never spawn an
// actor: chip mass lands in the dust ledger and the VFX counter grows. Mode 1
// stays the emergency all-dust switch. Ledger invariant: m_pieces + m_chips +
// m_dust == m_src (double, 1e-9 relative).
// Unity discipline: SimLoadShardHookTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Levels/MaterialLabSliceBody.h"
#include "Levels/MaterialLabFixture.h"
#include "World/SimLoadShard.h"
#include "Runes/SliceGeometry.h"
#include "Runes/SliceField.h"
#include "Runes/CompoundGeometry.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"

// Defined in Levels/MaterialLabSliceBody.cpp; the hook accessors are deliberately
// not in the public header (owner-scoped wiring, reported as an out-of-zone edit).
namespace MaterialLabSliceBody
{
	GAME_API bool& UseShardThresholds();
	GAME_API FSimLoadShardThresholds& ShardThresholds();
	GAME_API int32 GetShardHookVfxEmitted();
	GAME_API bool ShardHookChipIsBody(double ChipMassKg, float SizeCm);
}

namespace SimLoadShardHookTest
{
	constexpr double LedgerRelTol = 1e-9;

	// Test-side state restoration: the hook knobs are process globals.
	struct FThresholdGuard
	{
		bool bPrevUse;
		FSimLoadShardThresholds Prev;
		FThresholdGuard()
		{
			bPrevUse = MaterialLabSliceBody::UseShardThresholds();
			Prev = MaterialLabSliceBody::ShardThresholds();
		}
		~FThresholdGuard()
		{
			MaterialLabSliceBody::UseShardThresholds() = bPrevUse;
			MaterialLabSliceBody::ShardThresholds() = Prev;
		}
	};

	struct FModeGuard
	{
		int32 Prev;
		explicit FModeGuard(int32 Mode)
		{
			Prev = MaterialLabSliceBody::ChipPlacementMode();
			MaterialLabSliceBody::ChipPlacementMode() = Mode;
		}
		~FModeGuard() { MaterialLabSliceBody::ChipPlacementMode() = Prev; }
	};

	SliceGeometry::FConvexPoly MakeCube100(const FVector& C)
	{
		const double H = 50.0;
		SliceGeometry::FConvexPoly Cube;
		Cube.V = {
			C + FVector(-H, -H, -H), C + FVector(H, -H, -H), C + FVector(H, H, -H), C + FVector(-H, H, -H),
			C + FVector(-H, -H, H), C + FVector(H, -H, H), C + FVector(H, H, H), C + FVector(-H, H, H) };
		const int32 Tris[36] = {
			0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7,
			0, 1, 5, 0, 5, 4, 2, 3, 7, 2, 7, 6,
			0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5 };
		for (int32 Idx : Tris)
		{
			Cube.I.Add(Idx);
		}
		for (int32 t = 0; t < 12; ++t)
		{
			Cube.TriSlot.Add(0);
		}
		return Cube;
	}

	SliceField::FMaterialField MakeWoodField(FName WoodId)
	{
		SliceField::FMaterialField Field;
		SliceGeometry::FCompositionEntry E;
		E.CatalogId = WoodId;
		E.Fraction = 1.f;
		E.Rho = 850.f;
		E.Cp = 1600.f;
		Field.Entries.Add(E);
		return Field;
	}

	int32 CountTagged(UWorld* World, const TCHAR* Tag)
	{
		int32 N = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(FName(Tag)))
			{
				++N;
			}
		}
		return N;
	}

	// Compound sides carry the slice-piece tag too; chips are the ones without it.
	int32 CountChipActors(UWorld* World)
	{
		int32 N = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece")))
				&& !It->Tags.Contains(FName(TEXT("MaterialLabCompoundPiece"))))
			{
				++N;
			}
		}
		return N;
	}

	// Homogeneous 100 cm wood cube, mid cut: A + slab + B partition the volume
	// exactly, so the ledger can be asserted at 1e-9.
	int32 RunCubeCut(UWorld* World, MaterialLabSliceBody::FSliceCutLedger& Ledger)
	{
		const FVector Center(0.0, 0.0, 200.0);
		const FName WoodId = UMaterialLabFixture::FirstWoodId();
		const SliceField::FMaterialField Field = MakeWoodField(WoodId);
		return MaterialLabSliceBody::CutAndSpawnEx(World, MakeCube100(Center), Center,
			FVector(0.0, 0.0, 1.0), 1.f, WoodId, Field, 1000.0, &Ledger);
	}

	// Mode 1 lives on the compound path; a 600 cm tree cut mid-trunk. Part materials
	// must resolve in the catalog, otherwise SpawnCompoundPiece destroys the actor.
	int32 RunTreeCut(UWorld* World, MaterialLabSliceBody::FSliceCutLedger& Ledger)
	{
		const FVector Base(0.f, 0.f, 0.f);
		const FName WoodId = UMaterialLabFixture::FirstWoodId();
		FName CrownId = WoodId;
		for (const TCHAR* Candidate : { TEXT("Leafcrown"), TEXT("Basaltpine") })
		{
			if (UMaterialLabFixture::FindDataById(FName(Candidate)))
			{
				CrownId = FName(Candidate);
				break;
			}
		}
		CompoundGeometry::FCompound Tree = CompoundGeometry::MakeTreeCompound(Base, 600.f, WoodId, CrownId);
		SliceField::FMaterialField Field;
		SliceGeometry::FCompositionEntry E;
		E.CatalogId = WoodId;
		E.Fraction = 1.f;
		E.Rho = 700.f;
		E.Cp = 1000.f;
		Field.Entries.Add(E);
		for (int32 i = 0; i < Tree.Parts.Num(); ++i)
		{
			Tree.Fields.Add(Field);
		}
		return MaterialLabSliceBody::CutCompoundAndSpawn(World, Tree, Base + FVector(0.f, 0.f, 250.f),
			FVector(0.f, 0.f, 1.f), 10.f, WoodId, 0.0, &Ledger);
	}

	double LedgerResidual(const MaterialLabSliceBody::FSliceCutLedger& L)
	{
		return L.MPiecesKg + L.MChipsKg + L.MDustKg - L.MSrcKg;
	}

	bool LedgerExact(const MaterialLabSliceBody::FSliceCutLedger& L)
	{
		return FMath::Abs(LedgerResidual(L)) <= LedgerRelTol * FMath::Max(1.0, L.MSrcKg);
	}

	uint64 HashMix(uint64 H, const void* Data, int32 Bytes)
	{
		const uint8* P = static_cast<const uint8*>(Data);
		for (int32 i = 0; i < Bytes; ++i)
		{
			H = (H ^ P[i]) * 1099511628211ull;
		}
		return H;
	}

	uint64 HashLedger(const MaterialLabSliceBody::FSliceCutLedger& L, int32 Spawned)
	{
		uint64 H = 14695981039346656037ull;
		H = HashMix(H, &L.MSrcKg, 8);
		H = HashMix(H, &L.MPiecesKg, 8);
		H = HashMix(H, &L.MKerfKg, 8);
		H = HashMix(H, &L.MChipsKg, 8);
		H = HashMix(H, &L.MDustKg, 8);
		H = HashMix(H, &L.MSumKg, 8);
		H = HashMix(H, &L.ESrcJ, 8);
		H = HashMix(H, &L.EPiecesJ, 8);
		H = HashMix(H, &L.EKerfJ, 8);
		H = HashMix(H, &L.KerfCm, 8);
		H = HashMix(H, &L.CellCm, 8);
		H = HashMix(H, &L.ChipCount, 4);
		const int32 Vfx = MaterialLabSliceBody::GetShardHookVfxEmitted();
		H = HashMix(H, &Vfx, 4);
		H = HashMix(H, &Spawned, 4);
		return H;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardHookSmallToVfxTest,
	"Game.SimLoad.ShardHookSmallToVfx",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardHookSmallToVfxTest::RunTest(const FString& Parameters)
{
	// Canon s=1 cm wood chip: rho * s^3 * 1e-6 = 850 * 1e-6 kg, below the stock thresholds.
	TestFalse(TEXT("s=1cm 0.00085kg chip is VFX"),
		MaterialLabSliceBody::ShardHookChipIsBody(850.0 * 1.0e-6, 1.f));

	SimLoadShardHookTest::FThresholdGuard Guard;
	MaterialLabSliceBody::UseShardThresholds() = true;
	MaterialLabSliceBody::ShardThresholds() = FSimLoadShardThresholds();

	CreatureFightFixture::FWorld BodyWorld(TEXT("ShardHookSmallA"));
	MaterialLabSliceBody::FSliceCutLedger BodyLedger;
	const int32 BodySpawned = SimLoadShardHookTest::RunCubeCut(BodyWorld.Get(), BodyLedger);
	const int32 BodyVfx = MaterialLabSliceBody::GetShardHookVfxEmitted();

	// The lab floor of CellSizeCm is 2 cm, so an s=1 chip cannot exist here; raising the
	// thresholds above any producible chip routes the same real chips through the VFX arm.
	MaterialLabSliceBody::ShardThresholds().VfxMaxSizeCm = 1000.f;
	MaterialLabSliceBody::ShardThresholds().VfxMaxMassKg = 1.0e12;

	CreatureFightFixture::FWorld DustWorld(TEXT("ShardHookSmallB"));
	MaterialLabSliceBody::FSliceCutLedger DustLedger;
	const int32 DustSpawned = SimLoadShardHookTest::RunCubeCut(DustWorld.Get(), DustLedger);
	const int32 DustActors = SimLoadShardHookTest::CountTagged(DustWorld.Get(), TEXT("MaterialLabSlicePiece"));
	const int32 DustVfx = MaterialLabSliceBody::GetShardHookVfxEmitted();

	UE_LOG(LogTemp, Display,
		TEXT("SHARDHOOK small stock: spawned=%d chips=%d m_dust=%.6f m_chips=%.6f vfx=%d; dust: spawned=%d actors=%d chips=%d m_dust=%.6f vfx=%d"),
		BodySpawned, BodyLedger.ChipCount, BodyLedger.MDustKg, BodyLedger.MChipsKg, BodyVfx,
		DustSpawned, DustActors, DustLedger.ChipCount, DustLedger.MDustKg, DustVfx);

	TestTrue(TEXT("stock run spawns chip bodies, no VFX"), BodyLedger.ChipCount > 0 && BodyVfx == 0);
	TestEqual(TEXT("raised: only the two side actors"), DustActors, 2);
	TestEqual(TEXT("raised: spawn return = 2 sides"), DustSpawned, 2);
	TestEqual(TEXT("raised: ledger chip bodies = 0"), DustLedger.ChipCount, 0);
	TestEqual(TEXT("raised: every chip emitted as VFX"), DustVfx, BodyLedger.ChipCount);
	TestTrue(TEXT("raised: dust grew by exactly the chip mass"),
		FMath::Abs((DustLedger.MDustKg - BodyLedger.MDustKg) - BodyLedger.MChipsKg)
			<= SimLoadShardHookTest::LedgerRelTol * FMath::Max(1.0, BodyLedger.MSrcKg));
	TestTrue(TEXT("stock ledger exact"), SimLoadShardHookTest::LedgerExact(BodyLedger));
	TestTrue(TEXT("dust ledger exact"), SimLoadShardHookTest::LedgerExact(DustLedger));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardHookLargeStaysBodyTest,
	"Game.SimLoad.ShardHookLargeStaysBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardHookLargeStaysBodyTest::RunTest(const FString& Parameters)
{
	SimLoadShardHookTest::FThresholdGuard Guard;
	MaterialLabSliceBody::UseShardThresholds() = true;
	MaterialLabSliceBody::ShardThresholds() = FSimLoadShardThresholds();

	CreatureFightFixture::FWorld World(TEXT("ShardHookLarge"));
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	const int32 Spawned = SimLoadShardHookTest::RunCubeCut(World.Get(), Ledger);
	const int32 Actors = SimLoadShardHookTest::CountTagged(World.Get(), TEXT("MaterialLabSlicePiece"));
	const int32 Vfx = MaterialLabSliceBody::GetShardHookVfxEmitted();

	UE_LOG(LogTemp, Display, TEXT("SHARDHOOK large spawned=%d actors=%d chips=%d m_chips=%.6f m_src=%.6f vfx=%d"),
		Spawned, Actors, Ledger.ChipCount, Ledger.MChipsKg, Ledger.MSrcKg, Vfx);

	TestTrue(TEXT("chips stay bodies at stock thresholds"), Ledger.ChipCount >= 1);
	TestEqual(TEXT("actors = 2 sides + chip bodies"), Actors, 2 + Ledger.ChipCount);
	TestEqual(TEXT("spawn return = 2 sides + chip bodies"), Spawned, 2 + Ledger.ChipCount);
	TestTrue(TEXT("chip mass spawned, not dusted"), Ledger.MChipsKg > 0.0);
	TestEqual(TEXT("no VFX emissions"), Vfx, 0);
	TestTrue(TEXT("ledger exact"), SimLoadShardHookTest::LedgerExact(Ledger));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardHookLedgerExactTest,
	"Game.SimLoad.ShardHookLedgerExact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardHookLedgerExactTest::RunTest(const FString& Parameters)
{
	SimLoadShardHookTest::FThresholdGuard Guard;
	MaterialLabSliceBody::UseShardThresholds() = true;
	MaterialLabSliceBody::ShardThresholds() = FSimLoadShardThresholds();

	CreatureFightFixture::FWorld World(TEXT("ShardHookExact"));
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	SimLoadShardHookTest::RunCubeCut(World.Get(), Ledger);
	const double Residual = SimLoadShardHookTest::LedgerResidual(Ledger);

	UE_LOG(LogTemp, Display, TEXT("SHARDHOOK ledger m_src=%.9f m_pieces=%.9f m_chips=%.9f m_dust=%.9f m_sum=%.9f residual=%.3e"),
		Ledger.MSrcKg, Ledger.MPiecesKg, Ledger.MChipsKg, Ledger.MDustKg, Ledger.MSumKg, Residual);

	TestTrue(TEXT("both pieces and chips spawned"), Ledger.MPiecesKg > 0.0 && Ledger.MChipsKg > 0.0);
	TestTrue(TEXT("pieces+chips+dust == src (1e-9 rel)"), SimLoadShardHookTest::LedgerExact(Ledger));
	TestTrue(TEXT("ledger sum field matches pieces+chips+dust"),
		FMath::Abs(Ledger.MSumKg - (Ledger.MPiecesKg + Ledger.MChipsKg + Ledger.MDustKg))
			<= SimLoadShardHookTest::LedgerRelTol * FMath::Max(1.0, Ledger.MSrcKg));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardHookMode1StillDustTest,
	"Game.SimLoad.ShardHookMode1StillDust",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardHookMode1StillDustTest::RunTest(const FString& Parameters)
{
	SimLoadShardHookTest::FThresholdGuard Guard;
	MaterialLabSliceBody::UseShardThresholds() = true;
	MaterialLabSliceBody::ShardThresholds() = FSimLoadShardThresholds();

	CreatureFightFixture::FWorld BodyWorld(TEXT("ShardHookMode0"));
	MaterialLabSliceBody::FSliceCutLedger BodyLedger;
	SimLoadShardHookTest::RunTreeCut(BodyWorld.Get(), BodyLedger);
	const int32 BodyVfx = MaterialLabSliceBody::GetShardHookVfxEmitted();

	MaterialLabSliceBody::FSliceCutLedger DustLedger;
	int32 DustChipActors = -1;
	int32 DustVfx = -1;
	{
		SimLoadShardHookTest::FModeGuard ModeGuard(1);
		CreatureFightFixture::FWorld DustWorld(TEXT("ShardHookMode1"));
		SimLoadShardHookTest::RunTreeCut(DustWorld.Get(), DustLedger);
		DustChipActors = SimLoadShardHookTest::CountChipActors(DustWorld.Get());
		DustVfx = MaterialLabSliceBody::GetShardHookVfxEmitted();
	}

	UE_LOG(LogTemp, Display,
		TEXT("SHARDHOOK mode1 stock: chips=%d m_chips=%.6f m_dust=%.6f vfx=%d; mode1: chip_actors=%d chips=%d m_chips=%.6f m_dust=%.6f vfx=%d"),
		BodyLedger.ChipCount, BodyLedger.MChipsKg, BodyLedger.MDustKg, BodyVfx,
		DustChipActors, DustLedger.ChipCount, DustLedger.MChipsKg, DustLedger.MDustKg, DustVfx);

	TestTrue(TEXT("stock tree cut has chip bodies"), BodyLedger.ChipCount > 0 && BodyVfx == 0);
	TestEqual(TEXT("mode 1 spawns no chip actors"), DustChipActors, 0);
	TestEqual(TEXT("mode 1 ledger chip bodies = 0"), DustLedger.ChipCount, 0);
	TestTrue(TEXT("mode 1 chips carry no body mass"), DustLedger.MChipsKg == 0.0);
	TestEqual(TEXT("mode 1 VFX count = stock chip count"), DustVfx, BodyLedger.ChipCount);
	TestTrue(TEXT("mode 1 dust grew by exactly the chip mass"),
		FMath::Abs((DustLedger.MDustKg - BodyLedger.MDustKg) - BodyLedger.MChipsKg)
			<= SimLoadShardHookTest::LedgerRelTol * FMath::Max(1.0, BodyLedger.MSrcKg));
	TestTrue(TEXT("mode 1 ledger exact"), SimLoadShardHookTest::LedgerExact(DustLedger));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardHookDeterminismTest,
	"Game.SimLoad.ShardHookDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardHookDeterminismTest::RunTest(const FString& Parameters)
{
	SimLoadShardHookTest::FThresholdGuard Guard;
	MaterialLabSliceBody::UseShardThresholds() = true;
	MaterialLabSliceBody::ShardThresholds() = FSimLoadShardThresholds();

	MaterialLabSliceBody::FSliceCutLedger LedgerA, LedgerB;
	uint64 HashA = 0, HashB = 0;
	int32 SpawnedA = 0, SpawnedB = 0;
	{
		CreatureFightFixture::FWorld WorldA(TEXT("ShardHookDetA"));
		SpawnedA = SimLoadShardHookTest::RunCubeCut(WorldA.Get(), LedgerA);
		HashA = SimLoadShardHookTest::HashLedger(LedgerA, SpawnedA);
	}
	{
		CreatureFightFixture::FWorld WorldB(TEXT("ShardHookDetB"));
		SpawnedB = SimLoadShardHookTest::RunCubeCut(WorldB.Get(), LedgerB);
		HashB = SimLoadShardHookTest::HashLedger(LedgerB, SpawnedB);
	}

	UE_LOG(LogTemp, Display, TEXT("SHARDHOOK determinism hashA=%llu hashB=%llu spawnedA=%d spawnedB=%d"),
		HashA, HashB, SpawnedA, SpawnedB);

	TestEqual(TEXT("two runs, one hash"), HashA, HashB);
	TestEqual(TEXT("same spawn count"), SpawnedA, SpawnedB);
	return true;
}

#endif
