// SIM-LOAD-D: shard classifier and dust ledger (docs/SIM-LOAD-ADDENDUM.md,
// section C stairs 2-3 and section D offload rules). Pure logic: no actors,
// no components, no subsystem. Adoption by FractureGC / SliceRouter needs an
// owner decision (forbidden zone) and is deliberately NOT wired here.
// Mass is a double and every path keeps it in the ledger:
//   m_sum = m_bodies + m_aggregates + m_dust.
// A VFX dust particle carries NO mass into physics - its mass lands in DustKg.
// Thresholds are hypotheses until calibration on the RTX 3060 Laptop.
// Unity discipline: SimLoadShard prefix, qualified types, no file-scope using.
#pragma once

#include "CoreMinimal.h"
#include "World/WorldRulesData.h"

struct FSimLoadShard
{
	double MassKg = 0.0;
	FVector PosCm = FVector::ZeroVector;
	FVector VelCmS = FVector::ZeroVector;
	float SizeCm = 0.f;
	bool bResting = false;
	bool bInContact = false;
	bool bCritical = false; // carrier, support, cast target, big boulder
};

enum class ESimLoadShardClass : uint8
{
	Body,
	Aggregate,
	Vfx
};

struct FSimLoadShardThresholds
{
	// ADDENDUM D candidates: projection < 4 px / size < 2 cm / mass < 0.01 kg.
	// Size and mass are implemented; screen projection needs a camera, so it is
	// an owner-side calibration input, not logic here.
	float VfxMaxSizeCm = 2.f;
	double VfxMaxMassKg = 0.01;
};

struct FSimLoadShardBatchCaps
{
	int32 BodyCap = WorldRules::ActiveBodyBudget;
	// Separate from the sim cap (canon: VFX cap != sim cap); hypothesis 3000
	// until the 3060 calibration of the dust pool.
	int32 VfxCap = 3000;
	// Aggregate cluster size bound; split works on at most this many parts.
	int32 AggregateMaxParts = 64;
};

struct FSimLoadShardAggregate
{
	double MassKg = 0.0;
	FVector PosCm = FVector::ZeroVector;         // mass-weighted COM
	FVector MomentumKgCmS = FVector::ZeroVector; // sum of m_i * v_i
	int32 Count = 0;
};

struct FSimLoadShardLedger
{
	double BodiesKg = 0.0;
	double AggregatesKg = 0.0;
	double DustKg = 0.0;

	double TotalKg() const { return BodiesKg + AggregatesKg + DustKg; }
};

struct FSimLoadShardTelemetry
{
	int32 VfxRequested = 0;
	int32 VfxEmitted = 0;        // clamped to the separate VFX cap
	int32 VfxDroppedByCap = 0;   // requested - emitted; dust mass still in DustKg
	int32 BodiesDroppedByCap = 0; // overflow demoted to dust, never lost
};

struct FSimLoadShardBatchResult
{
	TArray<FSimLoadShard> Bodies;
	TArray<FSimLoadShardAggregate> Aggregates;
	int32 DustCount = 0;
	FSimLoadShardLedger Ledger;
	FSimLoadShardTelemetry Telemetry;
};

namespace SimLoadShard
{
	// Critical or in-contact shards are NEVER demoted to VFX (canon: carrier,
	// support, cast target, big boulder, piece in contact). Below-threshold
	// resting shards become aggregates (debris bed); below-threshold moving
	// shards become dust VFX with their mass recorded in the ledger.
	GAME_API ESimLoadShardClass ClassifyShard(const FSimLoadShard& Shard, const FSimLoadShardThresholds& Thresholds);

	// Bodies up to BodyCap (critical/contact admitted first, input order kept
	// inside each priority class), resting small shards into aggregate clusters
	// (mass sum, mass-weighted COM, momentum sum), everything else into dust.
	// The ledger always sums to the input mass.
	GAME_API FSimLoadShardBatchResult BuildBatch(const TArray<FSimLoadShard>& Shards,
		const FSimLoadShardBatchCaps& Caps,
		const FSimLoadShardThresholds& Thresholds = FSimLoadShardThresholds());

	// Merge lost the per-shard offsets, so restored shards sit at the aggregate
	// COM with one shared velocity; parts sum to the aggregate mass exactly and
	// COM / momentum are preserved.
	GAME_API TArray<FSimLoadShard> SplitAggregate(const FSimLoadShardAggregate& Aggregate, int32 Parts);

	// FNV-1a over the batch fields in a fixed order (double bit patterns).
	GAME_API uint64 HashBatch(const FSimLoadShardBatchResult& Batch);
}
