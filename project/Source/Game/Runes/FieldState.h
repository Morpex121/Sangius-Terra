#pragma once

#include "CoreMinimal.h"
#include "../Physics/EMTuning.h"
#include "../Materials/TerraWaterCatalog.h"
#include "../Physics/PhysicalUnits.h"
#include "FieldState.generated.h"

UENUM(BlueprintType)
enum class EMaterialType : uint8
{
	Stone,
	Wood,
	Metal,
	Water,
	Flesh,
	Crystal,
	Air,
	// Canon §5 lists ten physical classes; Soil/Fiber/Food were missing here,
	// which made ImportFromRow reject every Soil/Fiber/Food dataset row.
	Soil,
	Fiber,
	Food
};

// F2a (LOG-17, canon §5: формула — функция, коэффициенты — данные).
// Dimensionless gameplay coefficients are DERIVED from SI reference profiles
// (representative materials.csv rows, phase-appropriate cp at 293 K) normalized
// against the Stone anchor (Granite, materials.csv:1052). Stone keeps its legacy
// calibration exactly: HeatCapacity 1.0, Conductivity 0.1. All other types are a
// documented rebalance delta — provisional pending owner approval, see
// docs/data/SI-delta-table.md. No hardcoded per-type gameplay table remains.
namespace EnvNorm
{
	struct FSiReference
	{
		float DensityKgPerM3;
		float SpecificHeatJPerKgK;
		float ConductivityWPerMK;
	};

	// Stone anchor: Granite (materials.csv:1052), solid cp 769 J/(kg K), kth 2.5 W/(m K).
	inline constexpr FSiReference StoneAnchor{ 2700.0f, 769.0f, 2.5f };
	inline constexpr float StoneGameplayHeatCapacity = 1.0f;
	inline constexpr float StoneGameplayConductivity = 0.1f;

	// Volumetric heat capacity relative to Stone: (rho*cp) / (rho*cp)_Stone.
	inline float HeatCapacityFromSi(const FSiReference& Si)
	{
		return StoneGameplayHeatCapacity * (Si.DensityKgPerM3 * Si.SpecificHeatJPerKgK)
			/ (StoneAnchor.DensityKgPerM3 * StoneAnchor.SpecificHeatJPerKgK);
	}

	// Conductivity relative to Stone, scaled to the legacy Stone coefficient 0.1.
	inline float ConductivityFromSi(const FSiReference& Si)
	{
		return StoneGameplayConductivity * Si.ConductivityWPerMK / StoneAnchor.ConductivityWPerMK;
	}

	// Representative SI rows (materials.csv): Oak:1550, Iron:407, Water:3031
	// (liquid cp 4217 — water is liquid at 293 K), Bioluminescent:4203 (Flesh),
	// Quartz:3245, Loam:1324 (Soil), Cotton:2563 (Fiber), Bread:2968 (Food).
	// Air has no CSV row (LOG-18): MakeAirProfile() constants, gas cp 1005.
	// B2 (SingleSource): MakeWaterProfile()/MakeAirProfile() in
	// Materials/MaterialProfile.h delegate their SI triplets to ReferenceFor().
	inline const FSiReference& ReferenceFor(EMaterialType Type)
	{
		static constexpr FSiReference Wood{ 873.0f, 1502.0f, 0.175f };
		static constexpr FSiReference Metal{ 7874.0f, 518.0f, 80.0f };
		static constexpr FSiReference Water{ TerraWaterCatalog::density, TerraWaterCatalog::specific_heat_liquid, TerraWaterCatalog::kth };
		static constexpr FSiReference Flesh{ 1000.0f, 3349.0f, 0.4f };
		static constexpr FSiReference Crystal{ 2650.0f, 479.0f, 6.5f };
		static constexpr FSiReference Air{ 1.2f, 1005.0f, 0.026f };
		static constexpr FSiReference Soil{ 1350.0f, 1177.0f, 0.5f };
		static constexpr FSiReference Fiber{ 1550.0f, 1386.0f, 0.04f };
		static constexpr FSiReference Food{ 250.0f, 2140.0f, 0.06f };
		switch (Type)
		{
		case EMaterialType::Wood:    return Wood;
		case EMaterialType::Metal:   return Metal;
		case EMaterialType::Water:   return Water;
		case EMaterialType::Flesh:   return Flesh;
		case EMaterialType::Crystal: return Crystal;
		case EMaterialType::Air:     return Air;
		case EMaterialType::Soil:    return Soil;
		case EMaterialType::Fiber:   return Fiber;
		case EMaterialType::Food:    return Food;
		default:                     return StoneAnchor;
		}
	}

	inline float HeatCapacityFor(EMaterialType Type) { return HeatCapacityFromSi(ReferenceFor(Type)); }
	inline float ConductivityFor(EMaterialType Type) { return ConductivityFromSi(ReferenceFor(Type)); }
}

USTRUCT(BlueprintType)
struct GAME_API FFieldState
{
	GENERATED_BODY()

	void Clamp()
	{
		Entropy = FMath::Clamp(Entropy, 0.0f, 1.0f);
		LifeForce = FMath::Clamp(LifeForce, 0.0f, 1.0f);
		DeathForce = FMath::Clamp(DeathForce, 0.0f, 1.0f);
		Resistance = FMath::Clamp(Resistance, 0.0f, 1.0f);
		Memory = FMath::Clamp(Memory, 0.0f, 1.0f);
		SpaceDistortion = FMath::Clamp(SpaceDistortion, 0.0f, 1.0f);
		Temperature = FMath::Max(Temperature, 0.0f);
		ElectricPotential = FMath::Clamp(ElectricPotential, -EMTuning::ElectricPotentialLimit, EMTuning::ElectricPotentialLimit);
		// Mechanic 2 (void price): user-approved scale 0..1000 (LOG-42). Value
		// mirrors RuneTuning::Resonance_VoidMax (RuneEffects.h) - see that
		// constant comment; RuneVoidPriceTest asserts both stay equal.
		Void = FMath::Clamp(Void, 0.0f, 1000.0f);
	}

	/** Absolute temperature in kelvin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field", meta = (ClampMin = "0.0"))
	float Temperature = 293.15f;

	/** Peak-to-trough temperature swing across the chain, scaled by material brittleness. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	float ThermalShock = 0.0f;

	/** Set by pair interactions that request chain-wide thermal shock evaluation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	bool bThermalShockRequested = false;

	/** Multiplier applied to the thermal shock when a triple interaction amplifies it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	float ThermalShockMultiplier = 1.0f;

	/** Accumulated electrical charge in gameplay units. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	float Charge = 0.0f;

	/** Field velocity in simulation units. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	FVector Velocity = FVector::ZeroVector;

	/** LOG-47 wind layer: local wind velocity (uu/s), written each fixed step by
	 * URuneWindSubsystem for NEAR bodies (scene wind + zone data + breeze). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	FVector Wind = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EM")
	FVector MagneticField = FVector::ZeroVector;  // Tesla

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EM")
	float ElectricPotential = 0.f;  // Volts

	/** Gravitational acceleration in simulation units, not Unreal centimetres.
	 *  B2 (SingleSource): magnitude from PhysicalUnits::StandardGravity (B1);
	 *  the definition lives there, not here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	FVector Gravity = FVector(0.0, 0.0, -PhysicalUnits::StandardGravity);

	/** Emitted light in gameplay units. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	float LightFlux = 0.0f;

	/** Normalized field entropy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Entropy = 0.5f;

	/** Normalized life energy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LifeForce = 0.5f;

	/** Normalized death energy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DeathForce = 0.5f;

	/** Accumulated void energy, 0..1000 (Mechanic 2: the void price, LOG-42).
	 *  Clamped to the RuneTuning::Resonance_VoidMax scale by Clamp(). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	float Void = 0.0f;

	/** Local time multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	float TimeRate = 1.0f;

	/** Normalized resistance to magic. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Resistance = 0.0f;

	/** Normalized persistence of previous field effects. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Memory = 0.0f;

	/** Normalized spatial distortion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SpaceDistortion = 0.0f;
};

USTRUCT(BlueprintType)
struct GAME_API FEnvironmentState
{
	GENERATED_BODY()

	float GetHeatCapacity() const
	{
		// F2a: an explicit override (profile round trip) wins; otherwise the
		// coefficient is SI-normalized against the Stone anchor (EnvNorm).
		// Humidity is NOT folded in here — applied once by URuneEffectSolver.
		if (HeatCapacityOverride >= 0.0f) { return HeatCapacityOverride; }
		return EnvNorm::HeatCapacityFor(Material);
	}

	float GetConductivity() const
	{
		if (ConductivityOverride >= 0.0f) { return ConductivityOverride; }
		return EnvNorm::ConductivityFor(Material);
	}

	/** Dominant material; heat capacity and conductivity are dimensionless gameplay
	 *  coefficients derived from SI (EnvNorm, LOG-17), Stone-calibrated 1.0 / 0.1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment")
	EMaterialType Material = EMaterialType::Stone;

	/** Normalized humidity increases effective heat capacity and conductivity.
	 *  Applied EXACTLY ONCE, in URuneEffectSolver::ApplyChain (F2a dedup). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Humidity = 0.0f;

	/** F2a round trip: explicit gameplay coefficients copied from FRunePhysicsProfile
	 *  by ToEnvironmentState(). Negative sentinel = derive from the SI-normalized
	 *  material defaults. Raw (dry) values — humidity is never folded in here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment")
	float HeatCapacityOverride = -1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment")
	float ConductivityOverride = -1.0f;

	/** SI calibration of the dominant material, carried through profile round trips
	 *  (F2a) so ToEnvironmentState() loses no SI information. Defaults = Stone anchor
	 *  (Granite). The gameplay getters above derive from EnvNorm::ReferenceFor(Material);
	 *  these fields preserve authored/profile SI values across the seam. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment|Calibration", meta = (ClampMin = "0.0"))
	float DensityKgPerM3 = 2700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment|Calibration", meta = (ClampMin = "0.0"))
	float SpecificHeatJPerKgK = 769.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment|Calibration", meta = (ClampMin = "0.0"))
	float ConductivityWPerMK = 2.5f;

	/** Brittleness of the dominant material; scales the chain-wide thermal shock (stone = 0.8). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment",
		meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float MaterialBrittleness = 0.8f;

	/** Thermal shock at which the material fractures. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment",
		meta = (ClampMin = "0.0"))
	float FractureThreshold = 50.0f;

	/** Canonical per-material defaults for brittleness and fracture threshold; the fields stay editor-overridable. */
	void ApplyMaterialDefaults()
	{
		switch (Material)
		{
		case EMaterialType::Wood:  FractureThreshold = 30.0f;  MaterialBrittleness = 0.3f; break;
		case EMaterialType::Stone: FractureThreshold = 50.0f;  MaterialBrittleness = 0.8f; break;
		case EMaterialType::Metal: FractureThreshold = 120.0f; MaterialBrittleness = 0.6f; break;
		case EMaterialType::Water: FractureThreshold = 999.0f; MaterialBrittleness = 0.0f; break;
		default: break;
		}
	}

	/** Normalized background magic boosts environmental temperature deviation and charge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MagicBackground = 0.0f;
};
