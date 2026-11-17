#pragma once

#include "CoreMinimal.h"
#include "../Physics/EMTuning.h"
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
	Air
};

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
		// Mechanic 2 (void price): user-approved scale 0..10. Value mirrors
		// RuneTuning::Resonance_VoidMax (RuneEffects.h) - see that constant
		// comment; RuneVoidPriceTest asserts both stay equal.
		Void = FMath::Clamp(Void, 0.0f, 10.0f);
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

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EM")
	FVector MagneticField = FVector::ZeroVector;  // Tesla

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EM")
	float ElectricPotential = 0.f;  // Volts

	/** Gravitational acceleration in simulation units, not Unreal centimetres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Field")
	FVector Gravity = FVector(0.0, 0.0, -9.81f);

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

	/** Accumulated void energy, 0..10 (Mechanic 2: the void price).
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
		switch (Material)
		{
		case EMaterialType::Stone: return 1.0f;
		case EMaterialType::Wood: return 1.5f;
		case EMaterialType::Metal: return 0.5f;
		case EMaterialType::Water: return 4.0f;
		case EMaterialType::Flesh: return 3.5f;
		case EMaterialType::Crystal: return 0.8f;
		case EMaterialType::Air: return 0.25f;
		default: return 1.0f;
		}
	}

	float GetConductivity() const
	{
		switch (Material)
		{
		case EMaterialType::Stone: return 0.1f;
		case EMaterialType::Wood: return 0.05f;
		case EMaterialType::Metal: return 2.0f;
		case EMaterialType::Water: return 1.5f;
		case EMaterialType::Flesh: return 0.75f;
		case EMaterialType::Crystal: return 0.5f;
		case EMaterialType::Air: return 0.01f;
		default: return 1.0f;
		}
	}

	/** Dominant material; heat capacity and conductivity are dimensionless gameplay coefficients. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment")
	EMaterialType Material = EMaterialType::Stone;

	/** Normalized humidity increases effective heat capacity and conductivity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Environment",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Humidity = 0.0f;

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
