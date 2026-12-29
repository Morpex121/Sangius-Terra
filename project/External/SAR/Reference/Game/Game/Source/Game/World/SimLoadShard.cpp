// SIM-LOAD-D implementation: pure shard routing (docs/SIM-LOAD-ADDENDUM.md,
// sections C stairs 2-3 and D). Unity discipline: helpers carry the
// SimLoadShard prefix, types are qualified, no file-scope using.
#include "World/SimLoadShard.h"

namespace SimLoadShardDetail
{
	bool SimLoadShardBelowVfxThreshold(const FSimLoadShard& Shard, const FSimLoadShardThresholds& Thresholds)
	{
		return Shard.SizeCm < Thresholds.VfxMaxSizeCm || Shard.MassKg < Thresholds.VfxMaxMassKg;
	}

	void SimLoadShardAccumulate(FSimLoadShardAggregate& Aggregate, const FSimLoadShard& Shard)
	{
		Aggregate.MassKg += Shard.MassKg;
		Aggregate.PosCm += Shard.PosCm * Shard.MassKg;
		Aggregate.MomentumKgCmS += Shard.VelCmS * Shard.MassKg;
		++Aggregate.Count;
	}

	void SimLoadShardFinalize(FSimLoadShardAggregate& Aggregate)
	{
		if (Aggregate.MassKg > 0.0)
		{
			Aggregate.PosCm /= Aggregate.MassKg;
		}
		else
		{
			Aggregate.PosCm = FVector::ZeroVector;
			Aggregate.MomentumKgCmS = FVector::ZeroVector;
		}
	}
}

ESimLoadShardClass SimLoadShard::ClassifyShard(const FSimLoadShard& Shard, const FSimLoadShardThresholds& Thresholds)
{
	if (Shard.bCritical || Shard.bInContact)
	{
		return ESimLoadShardClass::Body;
	}
	if (!SimLoadShardDetail::SimLoadShardBelowVfxThreshold(Shard, Thresholds))
	{
		return ESimLoadShardClass::Body;
	}
	return Shard.bResting ? ESimLoadShardClass::Aggregate : ESimLoadShardClass::Vfx;
}

FSimLoadShardBatchResult SimLoadShard::BuildBatch(const TArray<FSimLoadShard>& Shards,
	const FSimLoadShardBatchCaps& Caps,
	const FSimLoadShardThresholds& Thresholds)
{
	FSimLoadShardBatchResult Result;

	const int32 Num = Shards.Num();
	TArray<ESimLoadShardClass> Classes;
	Classes.SetNum(Num);
	TArray<uint8> Routed;
	Routed.SetNumZeroed(Num); // 0 undecided, 1 body, 2 aggregate, 3 dust

	for (int32 Index = 0; Index < Num; ++Index)
	{
		Classes[Index] = ClassifyShard(Shards[Index], Thresholds);
	}

	// Body admission: critical/contact first, then the rest; input order kept
	// inside each pass so the same input always yields the same batch. The cap
	// bounds ordinary bodies only - canon forbids demoting a carrier, support,
	// cast target or in-contact piece, so priority shards are always bodies.
	int32 BodyCount = 0;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (int32 Index = 0; Index < Num; ++Index)
		{
			if (Routed[Index] != 0 || Classes[Index] != ESimLoadShardClass::Body)
			{
				continue;
			}
			const bool bPriority = Shards[Index].bCritical || Shards[Index].bInContact;
			if ((Pass == 0) != bPriority)
			{
				continue;
			}
			if (!bPriority && BodyCount >= Caps.BodyCap)
			{
				continue;
			}
			Routed[Index] = 1;
			++BodyCount;
			Result.Bodies.Add(Shards[Index]);
			Result.Ledger.BodiesKg += Shards[Index].MassKg;
		}
	}

	FSimLoadShardAggregate OpenAggregate;
	const int32 MaxParts = FMath::Max(1, Caps.AggregateMaxParts);

	for (int32 Index = 0; Index < Num; ++Index)
	{
		if (Routed[Index] == 1)
		{
			continue;
		}

		if (Classes[Index] == ESimLoadShardClass::Body)
		{
			// Body-class shard over the cap: demote to dust, mass stays in the
			// ledger (canon: simplify the representation, never lose mass).
			++Result.Telemetry.BodiesDroppedByCap;
		}
		else if (Classes[Index] == ESimLoadShardClass::Aggregate)
		{
			SimLoadShardDetail::SimLoadShardAccumulate(OpenAggregate, Shards[Index]);
			if (OpenAggregate.Count >= MaxParts)
			{
				SimLoadShardDetail::SimLoadShardFinalize(OpenAggregate);
				Result.Ledger.AggregatesKg += OpenAggregate.MassKg;
				Result.Aggregates.Add(OpenAggregate);
				OpenAggregate = FSimLoadShardAggregate();
			}
			continue;
		}

		++Result.DustCount;
		Result.Ledger.DustKg += Shards[Index].MassKg;
	}

	if (OpenAggregate.Count > 0)
	{
		SimLoadShardDetail::SimLoadShardFinalize(OpenAggregate);
		Result.Ledger.AggregatesKg += OpenAggregate.MassKg;
		Result.Aggregates.Add(OpenAggregate);
	}

	Result.Telemetry.VfxRequested = Result.DustCount;
	Result.Telemetry.VfxEmitted = FMath::Min(Result.DustCount, Caps.VfxCap);
	Result.Telemetry.VfxDroppedByCap = Result.Telemetry.VfxRequested - Result.Telemetry.VfxEmitted;

	if (Result.Telemetry.VfxDroppedByCap > 0 || Result.Telemetry.BodiesDroppedByCap > 0)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("SimLoadShard: %d shard(s) demoted below the body cap %d (dust ledger kept), %d VFX particle(s) over the separate VFX cap %d (dust mass kept)"),
			Result.Telemetry.BodiesDroppedByCap, Caps.BodyCap,
			Result.Telemetry.VfxDroppedByCap, Caps.VfxCap);
	}

	return Result;
}

TArray<FSimLoadShard> SimLoadShard::SplitAggregate(const FSimLoadShardAggregate& Aggregate, int32 Parts)
{
	TArray<FSimLoadShard> Out;
	if (Aggregate.Count <= 0)
	{
		return Out;
	}

	const int32 K = FMath::Clamp(Parts, 1, 64); // canon: at most 64 parts
	Out.Reserve(K);

	const double Share = Aggregate.MassKg / static_cast<double>(K);
	const FVector Velocity = Aggregate.MassKg > 0.0
		? Aggregate.MomentumKgCmS / Aggregate.MassKg
		: FVector::ZeroVector;

	double Assigned = 0.0;
	for (int32 Index = 0; Index < K; ++Index)
	{
		FSimLoadShard Shard;
		Shard.MassKg = (Index == K - 1) ? (Aggregate.MassKg - Assigned) : Share;
		Assigned += Shard.MassKg;
		Shard.PosCm = Aggregate.PosCm; // offsets were lost at merge: restored at the COM
		Shard.VelCmS = Velocity;       // P = M * V keeps the aggregate momentum
		Shard.bResting = true;
		Out.Add(Shard);
	}
	return Out;
}

uint64 SimLoadShard::HashBatch(const FSimLoadShardBatchResult& Batch)
{
	uint64 Hash = 1469598103934665603ull; // FNV-1a offset basis
	auto MixBits = [&Hash](uint64 Value)
	{
		Hash ^= Value;
		Hash *= 1099511628211ull;
	};
	auto MixDouble = [&MixBits](double Value)
	{
		uint64 Bits = 0;
		FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
		MixBits(Bits);
	};
	auto MixVector = [&MixDouble](const FVector& Value)
	{
		MixDouble(Value.X);
		MixDouble(Value.Y);
		MixDouble(Value.Z);
	};

	MixBits(static_cast<uint64>(Batch.Bodies.Num()));
	for (const FSimLoadShard& Shard : Batch.Bodies)
	{
		MixDouble(Shard.MassKg);
		MixVector(Shard.PosCm);
		MixDouble(static_cast<double>(Shard.SizeCm));
		MixBits((static_cast<uint64>(Shard.bResting) << 2)
			| (static_cast<uint64>(Shard.bInContact) << 1)
			| static_cast<uint64>(Shard.bCritical));
	}

	MixBits(static_cast<uint64>(Batch.Aggregates.Num()));
	for (const FSimLoadShardAggregate& Aggregate : Batch.Aggregates)
	{
		MixDouble(Aggregate.MassKg);
		MixVector(Aggregate.PosCm);
		MixVector(Aggregate.MomentumKgCmS);
		MixBits(static_cast<uint64>(Aggregate.Count));
	}

	MixBits(static_cast<uint64>(Batch.DustCount));
	MixDouble(Batch.Ledger.BodiesKg);
	MixDouble(Batch.Ledger.AggregatesKg);
	MixDouble(Batch.Ledger.DustKg);
	MixBits(static_cast<uint64>(Batch.Telemetry.VfxRequested));
	MixBits(static_cast<uint64>(Batch.Telemetry.VfxEmitted));
	MixBits(static_cast<uint64>(Batch.Telemetry.VfxDroppedByCap));
	MixBits(static_cast<uint64>(Batch.Telemetry.BodiesDroppedByCap));
	return Hash;
}
