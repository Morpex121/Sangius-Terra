#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WorldRulesData.generated.h"

// Single home of the world rules (CANON §7 cast table, §11 clock, body/fragment
// budgets). The canon table is a description of these values, not a second
// source. Consumers reference WorldRules::* so a number is defined once.
// Physical constants live in PhysicalUnits.h and are not tunable here.
//
// UWorldRulesData is the authoring surface named in PLANET-PLAN §6; its defaults
// mirror WorldRules. Runtime propagation of an edited asset to consumers is a
// separate seam (snapshot subsystem) tracked as follow-up work.
namespace WorldRules
{
	// Cast unlock thresholds, resonance throughput (CANON §7).
	constexpr float CastUnlockResonance = 100.f;
	constexpr float RitualUnlockResonance = 200.f;
	constexpr float LongChainResonance = 400.f;

	// Void cost per rune by cast speed (CANON §7 price table).
	constexpr float ImpulseVoidPerRune = 0.01f;
	constexpr float CastVoidPerRune = 0.02f;
	constexpr float RitualVoidPerRune = 0.05f;

	// Damage-interrupted ritual refunds this fraction of the pre-cast channel.
	constexpr float RitualRefundFraction = 0.5f;

	// Game clock: 24 game hours per day, 86400 real seconds per day (1:1, LOG-45).
	constexpr float DayLengthSeconds = 86400.f;
	constexpr int32 HoursPerDay = 24;

	// Sim-LOD distance tiers from the player pawn (uu), tunable after playtest.
	// NEAR full sim; MEDIUM coarse thermal; FAR statistical once per game hour.
	constexpr float SimLodNearUU = 5000.f;
	constexpr float SimLodMediumUU = 15000.f;
	constexpr float SimLodMediumTickSeconds = 0.5f;
	constexpr int32 SimLodFarTickGameHours = 1;

	// Simultaneous simulating bodies and per-object fracture fragment cap.
	// LOG-47: budget raised 200 -> 350 (30 fps target); NEAR+MEDIUM count, FAR not.
	constexpr int32 ActiveBodyBudget = 350;
	constexpr int32 FragmentCap = 32;

	// LOG-47 importance-aware sim-LOD: a recent cast target / interacted body is
	// FULL (NEAR) regardless of distance for this window, then decays back.
	// Over-budget demotion never drops an importance-woken body below MEDIUM.
	constexpr float SimLodImportanceWindowSeconds = 10.f;

	// LOG-47 SPH tiering: local Niagara Fluids splash pool for the active area.
	// GPU particles are NOT Chaos bodies and never count against ActiveBodyBudget.
	constexpr int32 SimLodFluidParticleBudget = 3000;

	// LOG-47 wind layer (thin reuse of UE wind, not a new sim). All tunable.
	// Below WindMinEffectSpeedUU the wind composition is inert: windless worlds
	// keep the exact legacy exchange/forces (regression discipline).
	constexpr float WindMinEffectSpeedUU = 150.f;
	constexpr float WindForceDragCoefficient = 0.02f;
	constexpr float WindThermalBreezeUUPerK = 0.25f;
	constexpr float WindThermalBreezeRadiusUU = 3000.f;
	constexpr float WindThermalAdvectionCoefficient = 0.05f;
	constexpr float WindFireSpreadBias = 1.f;
	constexpr float WindFireSpreadAssistHeatK = 30.f;
	constexpr float WindFireSpreadAssistRadiusUU = 3000.f;
	constexpr float WindFarDriftImpulseScale = 0.1f;

	// Per-zone wind coefficients (data, post-playtest tunable). BaseWindUU is the
	// authored zone breeze added to the scene (UV/WindDirectionalSource) wind;
	// PressureGradientUU is the data-driven pressure term; TerrainChannelDir is
	// the terrain channeling axis (zero = off), boosted along the axis.
	struct FWindZoneCoefficients
	{
		FVector BaseWindUU = FVector::ZeroVector;
		float SceneWindScale = 1.f;
		FVector PressureGradientUU = FVector::ZeroVector;
		float ThermalBreezeScale = 1.f;
		FVector TerrainChannelDir = FVector::ZeroVector;
		float TerrainChannelBoost = 0.5f;
	};

	inline const FWindZoneCoefficients& WindZoneDefault()
	{
		static const FWindZoneCoefficients Default;
		return Default;
	}

	// Authored zone table; unknown/unassigned positions use WindZoneDefault().
	inline const TMap<FName, FWindZoneCoefficients>& WindZoneTable()
	{
		static const TMap<FName, FWindZoneCoefficients> Table = []()
		{
			TMap<FName, FWindZoneCoefficients> Zones;
			FWindZoneCoefficients Forest;
			Forest.BaseWindUU = FVector(120.f, 0.f, 0.f);
			Forest.TerrainChannelDir = FVector(1.f, 0.f, 0.f);
			Zones.Add(FName(TEXT("Forest")), Forest);
			FWindZoneCoefficients Coast;
			Coast.BaseWindUU = FVector(300.f, 80.f, 0.f);
			Coast.ThermalBreezeScale = 1.5f;
			Zones.Add(FName(TEXT("Coast")), Coast);
			FWindZoneCoefficients Highlands;
			Highlands.PressureGradientUU = FVector(0.f, -180.f, 0.f);
			Highlands.TerrainChannelDir = FVector(0.f, 1.f, 0.f);
			Highlands.TerrainChannelBoost = 0.75f;
			Zones.Add(FName(TEXT("Highlands")), Highlands);
			return Zones;
		}();
		return Table;
	}
}

UCLASS(BlueprintType)
class GAME_API UWorldRulesData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UWorldRulesData();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Cast")
	float CastUnlockResonance = WorldRules::CastUnlockResonance;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Cast")
	float RitualUnlockResonance = WorldRules::RitualUnlockResonance;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Cast")
	float LongChainResonance = WorldRules::LongChainResonance;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Cast")
	float ImpulseVoidPerRune = WorldRules::ImpulseVoidPerRune;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Cast")
	float CastVoidPerRune = WorldRules::CastVoidPerRune;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Cast")
	float RitualVoidPerRune = WorldRules::RitualVoidPerRune;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Cast", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RitualRefundFraction = WorldRules::RitualRefundFraction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Time", meta = (ClampMin = "1.0"))
	float DayLengthSeconds = WorldRules::DayLengthSeconds;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Time", meta = (ClampMin = "1"))
	int32 HoursPerDay = WorldRules::HoursPerDay;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Budget", meta = (ClampMin = "1"))
	int32 ActiveBodyBudget = WorldRules::ActiveBodyBudget;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Budget", meta = (ClampMin = "1"))
	int32 FragmentCap = WorldRules::FragmentCap;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|SimLod", meta = (ClampMin = "0.0"))
	float SimLodImportanceWindowSeconds = WorldRules::SimLodImportanceWindowSeconds;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|SimLod", meta = (ClampMin = "0"))
	int32 SimLodFluidParticleBudget = WorldRules::SimLodFluidParticleBudget;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Wind", meta = (ClampMin = "0.0"))
	float WindMinEffectSpeedUU = WorldRules::WindMinEffectSpeedUU;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World|Wind", meta = (ClampMin = "0.0"))
	float WindFireSpreadBias = WorldRules::WindFireSpreadBias;
};