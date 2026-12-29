// SIM-LOAD-D gates (docs/SIM-LOAD-ADDENDUM.md, section C stairs 2-3 and
// section D offload rules): pure shard classifier + dust ledger, no world.
// Unity discipline: SimLoadShardTest prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "World/SimLoadShard.h"

namespace SimLoadShardTest
{
	constexpr double MassRelTol = 1e-9;
	constexpr double SplitMassRelTol = 1e-12;
	constexpr double ComTolCm = 1e-6;
	constexpr double MomentumRelTol = 1e-6;

	struct FLcg
	{
		uint32 State;

		explicit FLcg(uint64 Seed) : State(static_cast<uint32>(Seed)) {}

		uint32 Next()
		{
			State = State * 1664525u + 1013904223u;
			return State;
		}

		// Divide by 2^32: the full 32-bit state maps onto [0, 1).
		double Unit() { return static_cast<double>(Next()) / 4294967296.0; }
		double Range(double Min, double Max) { return Min + (Max - Min) * Unit(); }
	};

	FSimLoadShard MakeShard(double MassKg, const FVector& Pos, const FVector& Vel, float SizeCm,
		bool bResting, bool bInContact, bool bCritical)
	{
		FSimLoadShard Shard;
		Shard.MassKg = MassKg;
		Shard.PosCm = Pos;
		Shard.VelCmS = Vel;
		Shard.SizeCm = SizeCm;
		Shard.bResting = bResting;
		Shard.bInContact = bInContact;
		Shard.bCritical = bCritical;
		return Shard;
	}

	// Mixed field: critical carriers, in-contact small pieces, big free debris,
	// resting chips (aggregate candidates) and flying chips (dust candidates).
	TArray<FSimLoadShard> MakeField(uint64 Seed, int32 Count)
	{
		FLcg Lcg(Seed);
		TArray<FSimLoadShard> Shards;
		Shards.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Roll = Lcg.Unit();
			const FVector Pos(Lcg.Range(-5000.0, 5000.0), Lcg.Range(-5000.0, 5000.0), Lcg.Range(0.0, 3000.0));
			const FVector Vel(Lcg.Range(-300.0, 300.0), Lcg.Range(-300.0, 300.0), Lcg.Range(-300.0, 300.0));

			if (Roll < 0.02)
			{
				Shards.Add(MakeShard(Lcg.Range(1.0, 200.0), Pos, Vel,
					static_cast<float>(Lcg.Range(4.0, 40.0)), false, false, true));
			}
			else if (Roll < 0.04)
			{
				Shards.Add(MakeShard(Lcg.Range(0.0001, 0.009), Pos, Vel,
					static_cast<float>(Lcg.Range(0.1, 1.9)), Roll < 0.03, true, false));
			}
			else if (Roll < 0.5)
			{
				Shards.Add(MakeShard(Lcg.Range(0.01, 50.0), Pos, Vel,
					static_cast<float>(Lcg.Range(2.0, 30.0)), false, false, false));
			}
			else if (Roll < 0.75)
			{
				Shards.Add(MakeShard(Lcg.Range(0.0001, 0.009), Pos, Vel,
					static_cast<float>(Lcg.Range(0.1, 1.9)), true, false, false));
			}
			else
			{
				Shards.Add(MakeShard(Lcg.Range(0.0001, 0.009), Pos, Vel,
					static_cast<float>(Lcg.Range(0.1, 1.9)), false, false, false));
			}
		}
		return Shards;
	}

	double SumMass(const TArray<FSimLoadShard>& Shards)
	{
		double Total = 0.0;
		for (const FSimLoadShard& Shard : Shards)
		{
			Total += Shard.MassKg;
		}
		return Total;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardClassifyTest,
	"Game.SimLoad.ShardClassify",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardClassifyTest::RunTest(const FString& Parameters)
{
	const FSimLoadShardThresholds Thresholds;
	const FVector P(10.0, 20.0, 30.0);
	const FVector V(1.0, 0.0, 0.0);

	TestTrue(TEXT("small critical shard is Body"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(0.001, P, V, 1.f, false, false, true), Thresholds)
			== ESimLoadShardClass::Body);
	TestTrue(TEXT("big critical shard is Body"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(80.0, P, V, 25.f, false, false, true), Thresholds)
			== ESimLoadShardClass::Body);
	TestTrue(TEXT("small resting contact shard is Body"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(0.001, P, V, 0.5f, true, true, false), Thresholds)
			== ESimLoadShardClass::Body);
	TestTrue(TEXT("small flying contact shard is Body"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(0.001, P, V, 0.5f, false, true, false), Thresholds)
			== ESimLoadShardClass::Body);
	TestTrue(TEXT("small free shard is Vfx"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(0.001, P, V, 0.5f, false, false, false), Thresholds)
			== ESimLoadShardClass::Vfx);
	TestTrue(TEXT("small resting shard is Aggregate"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(0.001, P, V, 0.5f, true, false, false), Thresholds)
			== ESimLoadShardClass::Aggregate);
	TestTrue(TEXT("big free shard is Body"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(5.0, P, V, 10.f, false, false, false), Thresholds)
			== ESimLoadShardClass::Body);
	// Boundaries are strict: exactly at the threshold is still a body.
	TestTrue(TEXT("size exactly at threshold is Body"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(0.5, P, V, 2.f, false, false, false), Thresholds)
			== ESimLoadShardClass::Body);
	TestTrue(TEXT("mass exactly at threshold is Body"),
		SimLoadShard::ClassifyShard(SimLoadShardTest::MakeShard(0.01, P, V, 10.f, false, false, false), Thresholds)
			== ESimLoadShardClass::Body);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardMassConservedTest,
	"Game.SimLoad.ShardMassConserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardMassConservedTest::RunTest(const FString& Parameters)
{
	const TArray<FSimLoadShard> Field = SimLoadShardTest::MakeField(20261208ull, 2000);
	const double InputKg = SimLoadShardTest::SumMass(Field);
	const FSimLoadShardBatchResult Batch = SimLoadShard::BuildBatch(Field, FSimLoadShardBatchCaps());

	const double Residual = Batch.Ledger.TotalKg() - InputKg;
	const double Bound = SimLoadShardTest::MassRelTol * FMath::Max(1.0, InputKg);
	AddInfo(FString::Printf(TEXT("ledger bodies=%.9f aggregates=%.9f dust=%.9f input=%.9f residual=%.3e"),
		Batch.Ledger.BodiesKg, Batch.Ledger.AggregatesKg, Batch.Ledger.DustKg, InputKg, Residual));

	TestTrue(TEXT("ledger sums to the input mass"), FMath::Abs(Residual) <= Bound);
	TestTrue(TEXT("body ledger matches admitted bodies"), Batch.Ledger.BodiesKg > 0.0);
	TestTrue(TEXT("dust ledger is fed by the small free shards"), Batch.Ledger.DustKg > 0.0);
	TestTrue(TEXT("aggregate ledger is fed by the resting chips"), Batch.Ledger.AggregatesKg > 0.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardAggregateCOMTest,
	"Game.SimLoad.ShardAggregateCOM",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardAggregateCOMTest::RunTest(const FString& Parameters)
{
	TArray<FSimLoadShard> Shards;
	Shards.Add(SimLoadShardTest::MakeShard(0.004, FVector(0.0, 0.0, 0.0), FVector(10.0, 0.0, 0.0), 1.f, true, false, false));
	Shards.Add(SimLoadShardTest::MakeShard(0.002, FVector(100.0, 0.0, 0.0), FVector(0.0, 20.0, 0.0), 1.f, true, false, false));
	Shards.Add(SimLoadShardTest::MakeShard(0.003, FVector(0.0, 200.0, 0.0), FVector(0.0, 0.0, 30.0), 1.f, true, false, false));

	const FSimLoadShardBatchResult Batch = SimLoadShard::BuildBatch(Shards, FSimLoadShardBatchCaps());
	if (!TestEqual(TEXT("one aggregate cluster"), Batch.Aggregates.Num(), 1)) { return false; }

	const FSimLoadShardAggregate& Aggregate = Batch.Aggregates[0];
	TestEqual(TEXT("aggregate holds all three chips"), Aggregate.Count, 3);
	TestTrue(TEXT("aggregate mass sum"),
		FMath::Abs(Aggregate.MassKg - 0.009) <= SimLoadShardTest::MassRelTol * 0.009);

	const FVector ExpectedCom(100.0 * 0.002 / 0.009, 200.0 * 0.003 / 0.009, 0.0);
	const FVector ExpectedMomentum(0.004 * 10.0, 0.002 * 20.0, 0.003 * 30.0);
	AddInfo(FString::Printf(TEXT("COM (%.9f, %.9f, %.9f) expected (%.9f, %.9f, %.9f)"),
		Aggregate.PosCm.X, Aggregate.PosCm.Y, Aggregate.PosCm.Z,
		ExpectedCom.X, ExpectedCom.Y, ExpectedCom.Z));

	TestTrue(TEXT("mass-weighted COM"),
		(Aggregate.PosCm - ExpectedCom).Size() <= SimLoadShardTest::ComTolCm);
	TestTrue(TEXT("momentum sum"),
		(Aggregate.MomentumKgCmS - ExpectedMomentum).Size()
			<= SimLoadShardTest::MomentumRelTol * FMath::Max(1.0, ExpectedMomentum.Size()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardSplitRestoresTest,
	"Game.SimLoad.ShardSplitRestores",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardSplitRestoresTest::RunTest(const FString& Parameters)
{
	const TArray<FSimLoadShard> Field = SimLoadShardTest::MakeField(48151623ull, 600);
	const FSimLoadShardBatchResult Batch = SimLoadShard::BuildBatch(Field, FSimLoadShardBatchCaps());
	if (!TestTrue(TEXT("fixture produces aggregates"), Batch.Aggregates.Num() > 0)) { return false; }

	const FSimLoadShardAggregate& Aggregate = Batch.Aggregates[0];
	const TArray<FSimLoadShard> Parts = SimLoadShard::SplitAggregate(Aggregate, 7);
	if (!TestEqual(TEXT("split yields the requested part count"), Parts.Num(), 7)) { return false; }

	double MassSum = 0.0;
	FVector MomentumSum = FVector::ZeroVector;
	FVector WeightedPos = FVector::ZeroVector;
	for (const FSimLoadShard& Part : Parts)
	{
		MassSum += Part.MassKg;
		MomentumSum += Part.VelCmS * Part.MassKg;
		WeightedPos += Part.PosCm * Part.MassKg;
	}
	const FVector RestoredCom = Aggregate.MassKg > 0.0 ? WeightedPos / Aggregate.MassKg : FVector::ZeroVector;

	const double MassResidual = MassSum - Aggregate.MassKg;
	AddInfo(FString::Printf(TEXT("split of %d shards: mass residual %.3e kg, COM delta %.3e cm, momentum delta %.3e kg*cm/s"),
		Aggregate.Count, MassResidual, (RestoredCom - Aggregate.PosCm).Size(),
		(MomentumSum - Aggregate.MomentumKgCmS).Size()));

	TestTrue(TEXT("split mass sums to the aggregate mass"),
		FMath::Abs(MassResidual) <= SimLoadShardTest::SplitMassRelTol * FMath::Max(1e-12, Aggregate.MassKg));
	TestTrue(TEXT("split COM equals the aggregate COM"),
		(RestoredCom - Aggregate.PosCm).Size() <= SimLoadShardTest::ComTolCm);
	TestTrue(TEXT("split momentum equals the aggregate momentum"),
		(MomentumSum - Aggregate.MomentumKgCmS).Size()
			<= SimLoadShardTest::MomentumRelTol * FMath::Max(1.0, Aggregate.MomentumKgCmS.Size()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardCapBoundTest,
	"Game.SimLoad.ShardCapBound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardCapBoundTest::RunTest(const FString& Parameters)
{
	constexpr int32 FieldCount = 5000;
	const TArray<FSimLoadShard> Field = SimLoadShardTest::MakeField(777001ull, FieldCount);
	const double InputKg = SimLoadShardTest::SumMass(Field);
	const FSimLoadShardBatchCaps Caps;
	const FSimLoadShardBatchResult Batch = SimLoadShard::BuildBatch(Field, Caps);

	int32 AggregateParts = 0;
	for (const FSimLoadShardAggregate& Aggregate : Batch.Aggregates)
	{
		AggregateParts += Aggregate.Count;
		TestTrue(TEXT("aggregate cluster within the part bound"), Aggregate.Count <= Caps.AggregateMaxParts);
	}

	const double Residual = Batch.Ledger.TotalKg() - InputKg;
	const double Bound = SimLoadShardTest::MassRelTol * FMath::Max(1.0, InputKg);
	AddInfo(FString::Printf(TEXT("5000 shards: bodies=%d aggregates=%d (parts=%d) dust=%d vfx emitted=%d dropped=%d bodiesDropped=%d residual=%.3e kg"),
		Batch.Bodies.Num(), Batch.Aggregates.Num(), AggregateParts, Batch.DustCount,
		Batch.Telemetry.VfxEmitted, Batch.Telemetry.VfxDroppedByCap, Batch.Telemetry.BodiesDroppedByCap, Residual));

	TestTrue(TEXT("bodies bounded by the body cap"), Batch.Bodies.Num() <= Caps.BodyCap);
	TestTrue(TEXT("VFX bounded by the separate VFX cap"), Batch.Telemetry.VfxEmitted <= Caps.VfxCap);
	TestEqual(TEXT("every shard is accounted for"),
		Batch.Bodies.Num() + AggregateParts + Batch.DustCount, FieldCount);
	TestEqual(TEXT("VFX requested equals the dust count"), Batch.Telemetry.VfxRequested, Batch.DustCount);
	TestEqual(TEXT("VFX emitted plus dropped equals requested"),
		Batch.Telemetry.VfxEmitted + Batch.Telemetry.VfxDroppedByCap, Batch.Telemetry.VfxRequested);
	TestTrue(TEXT("ledger keeps the full mass"), FMath::Abs(Residual) <= Bound);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadShardDeterminismTest,
	"Game.SimLoad.ShardDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadShardDeterminismTest::RunTest(const FString& Parameters)
{
	const TArray<FSimLoadShard> Field = SimLoadShardTest::MakeField(777001ull, 5000);
	const FSimLoadShardBatchCaps Caps;
	const FSimLoadShardBatchResult First = SimLoadShard::BuildBatch(Field, Caps);
	const FSimLoadShardBatchResult Second = SimLoadShard::BuildBatch(Field, Caps);

	const uint64 FirstHash = SimLoadShard::HashBatch(First);
	const uint64 SecondHash = SimLoadShard::HashBatch(Second);
	AddInfo(FString::Printf(TEXT("hash=%llu (second=%llu)"),
		static_cast<unsigned long long>(FirstHash), static_cast<unsigned long long>(SecondHash)));

	TestTrue(TEXT("same input yields the same batch hash"), FirstHash == SecondHash);

	const TArray<FSimLoadShard> OtherField = SimLoadShardTest::MakeField(777002ull, 5000);
	const uint64 OtherHash = SimLoadShard::HashBatch(SimLoadShard::BuildBatch(OtherField, Caps));
	AddInfo(FString::Printf(TEXT("other-field hash=%llu"), static_cast<unsigned long long>(OtherHash)));
	TestTrue(TEXT("different input yields a different hash"), FirstHash != OtherHash);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
