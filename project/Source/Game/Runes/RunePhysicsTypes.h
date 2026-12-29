#pragma once

#include "CoreMinimal.h"
#include "Physics/PhysicalUnits.h"
#include "Physics/ChemTuning.h"
#include "FieldState.h"
#include "Materials/MaterialProfile.h"
#include "Data/RuneData.h"
#include "RunePhysicsTypes.generated.h"

class UPrimitiveComponent;
class AActor;

/** Calibration-only body geometry contract. Volume is SI m^3; mass is kg. */
USTRUCT(BlueprintType)
struct GAME_API FRuneBodyGeometry
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Calibration") float VolumeM3Override = 0.0f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Calibration") FVector CollisionExtentCm = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Calibration") float VolumeM3 = 0.0f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Calibration") float MassKg = 0.0f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Calibration") bool bUsedVolumeOverride = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Calibration") bool bUsedSafeFallback = false;
	bool IsFiniteNonNegative() const;
	static FRuneBodyGeometry Resolve(const FVector& CollisionExtentCm, float DensityKgPerM3, float VolumeM3Override = 0.0f);
};
/** Named, unit-documented tunables for the Step 3B rune physics runtime.
 * Distances/velocities/accelerations inside this runtime are metric; multiply by
 * UECmPerMeter once at the UE boundary. */
namespace RunePhysicsTuning
{
	/** Calibration assumptions: SI is authoritative internally; UE uses cm at the boundary. */
	constexpr float UECmPerMeter = static_cast<float>(PhysicalUnits::CmPerM);
	constexpr float UEMetersPerCentimeter = static_cast<float>(PhysicalUnits::MPerCm);
	constexpr float JoulesPerKilojoule = 1000.0f;

	/** Boundary-only unit helpers; existing gameplay formulas are unchanged in F1. */
	constexpr float MetersToUECm(float Meters) { return Meters * UECmPerMeter; }
	constexpr float UECmToMeters(float Centimeters) { return Centimeters * UEMetersPerCentimeter; }
	constexpr float MetersPerSecondToUECmPerSecond(float Value) { return MetersToUECm(Value); }
	constexpr float MetersPerSecondSquaredToUECmPerSecondSquared(float Value) { return MetersToUECm(Value); }
	constexpr float UEImpulseToSI(float KgCentimetersPerSecond) { return KgCentimetersPerSecond * UEMetersPerCentimeter; }
	inline FVector MetersToUECmVector(const FVector& Value) { return Value * UECmPerMeter; }
	inline FVector UECmToMetersVector(const FVector& Value) { return Value * UEMetersPerCentimeter; }
	inline bool IsFiniteNonNegative(float Value) { return FMath::IsFinite(Value) && Value >= 0.0f; }

	/** Fixed logic step for status/DoT/exchange updates, seconds. */
	constexpr float FixedStepSeconds = 1.0f / 60.0f;

	/** G (TimeRate pair-clock): local time multiplier bounds. True zero (TimeRate=0)
	 * is reachable and means NO process advance. The division guard below applies
	 * ONLY to divisions by TimeRate, never to clamps or multiplications. */
	constexpr float TimeRateMin = 0.0f;
	constexpr float TimeRateMax = 2.0f;
	constexpr float TimeRateDivisionGuard = 1e-4f;
	inline float TimeRateClamp(float Rate) { return FMath::Clamp(Rate, TimeRateMin, TimeRateMax); }
	/** ONE multiplier per process step: min(TimeRate) of the two process ends.
	 * Either end at true zero freezes the shared process (returns 0). This is a
	 * multiplication path, so no division guard is applied here. */
	inline float TimeRatePairClock(float RateA, float RateB)
	{
		return FMath::Min(TimeRateClamp(RateA), TimeRateClamp(RateB));
	}
	/** Sanctioned division by a TimeRate: the denominator never drops below the
	 * guard, so TimeRate=0 cannot cause a division by zero. */
	inline float TimeRateSafeDivide(float Value, float Rate)
	{
		return Value / FMath::Max(TimeRateClamp(Rate), TimeRateDivisionGuard);
	}
	/** Bounded catch-up: at most this many fixed steps per game tick. */
	constexpr int32 MaxStepsPerTick = 8;
	/** Backlog cap, seconds; time beyond this is dropped && counted in diagnostics. */
	constexpr float MaxBacklogSeconds = 0.25f;

	/** Cap for a single cast's oriented velocity delta, m/s. */
	constexpr float MaxVelocityDeltaMs = 30.0f;
	/** Cap for a single cast's gravity acceleration delta, m/s^2. */
	constexpr float MaxGravityDeltaMs2 = 30.0f;
	/** Duration of a granted gravity-delta status, seconds. */
	constexpr float GravityStatusSeconds = 3.0f;

	// LOG-44 addendum: cosmic sphere (star/BH) and Illusion duplicate scale with
	// resonance via sqrt (diminishing growth, no cap, evaluable progression).
	// Radius_uu = 200 + 40*sqrt(R); Lifetime_s = 3 + 0.3*sqrt(R). WorldRules balance.
	constexpr float CosmicRadiusBaseUU = 200.0f;
	constexpr float CosmicRadiusPerSqrt = 40.0f;
	constexpr float CosmicLifeBaseS = 3.0f;
	constexpr float CosmicLifePerSqrt = 0.3f;
	inline float CosmicRadiusUU(float Resonance)
	{
		return CosmicRadiusBaseUU + CosmicRadiusPerSqrt * FMath::Sqrt(FMath::Max(0.0f, Resonance));
	}
	inline float CosmicLifetimeS(float Resonance)
	{
		return CosmicLifeBaseS + CosmicLifePerSqrt * FMath::Sqrt(FMath::Max(0.0f, Resonance));
	}

	// LOG-44 playtest design: V dash scales with resonance (sqrt, diminishing);
	// double-Shift dash is a fixed constant for combat control. Tuning, owner-adjustable.
	constexpr float VDashBaseUU = 200.0f;
	constexpr float VDashPerSqrt = 126.5f;   // R10 ~ 600uu, R100 ~ 1465uu, R400 ~ 2730uu
	constexpr float ShiftDashUU = 1200.0f;   // fixed, independent of resonance
	inline float VDashDistanceUU(float Resonance)
	{
		return VDashBaseUU + VDashPerSqrt * FMath::Sqrt(FMath::Max(0.0f, Resonance));
	}

	// OWNER FEATURE 14 (penetrating energy cast, all schools): a cast carries a
	// separate ENERGY budget derived FROM resonance (same sqrt family as the cosmic
	// sphere) and propagates along the aim path, applying the school effect to each
	// object until the budget is exhausted. Resonance itself is NEVER depleted by
	// propagation (LOG-43 non-depleting counter); this budget only prices penetration.
	// Owner-tunable balance constants.
	constexpr float CastEnergyBase = 100.0f;
	constexpr float CastEnergyPerSqrt = 50.0f;
	inline float CastEnergyBudget(float Resonance)
	{
		return CastEnergyBase + CastEnergyPerSqrt * FMath::Sqrt(FMath::Max(0.0f, Resonance));
	}
	// OWNER FEATURE 14 refinement: cast energy is REAL MATERIAL PHYSICS, not a
	// generic formula. The per-hit penetration toll is the physical energy (Joules)
	// the school effect deposits into a reference body of the target material,
	// mapped to budget units by CastEnergyJoulesPerUnit. Fire/Ice price the enthalpy
	// to ignition/freeze (cp + latent plateaus, FMaterialProfile); the other schools
	// price their FFieldState delta (work, life/death force, entropy, charge*voltage,
	// ...). See RuneCastEnergyCostJ / RuneCastEnergyCost below.
	//
	// CALIBRATION (tuning, owner-adjustable): 1 budget unit = 1 kJ. The reference
	// penetration body is 1 litre of material (mass = density * 0.001 m^3). With
	// these: Wood branch ignite ~ 160 units, Stone ~ 343, Iron clamps to Max.
	// R10 budget ~ 258 affords ONE wood hit; R100 ~ 600 affords several; R900 ~ 1600
	// affords ten. The toll is priced at STANDARD ambient state (not the live body
	// temperature) so repeated casts price a body consistently.
	constexpr float CastEnergyJoulesPerUnit = 1000.0f;
	constexpr float CastEnergyReferenceVolumeM3 = 0.001f;
	constexpr float CastEnergyCostMin = 25.0f;
	constexpr float CastEnergyCostMax = 500.0f;
	/** OWNER FEATURE 14 improvement: propagation is ENERGY-driven (continues while
	 *  Energy > 0, each penetrated object pays RuneCastEnergyCost). This is only a
	 *  large safety ceiling against runaway traces, NOT a gameplay hit cap. */
	constexpr int32 CastEnergySafetyMaxHits = 64;

	/** Maximum grantable temporary resistance. */
	constexpr float ResistanceMax = 0.8f;
	/** Duration of a granted resistance status, seconds. */
	constexpr float ResistanceDurationSeconds = 5.0f;

	/** Stored temperature clamp, kelvin. */
	constexpr float TemperatureMinK = 0.0f;
	constexpr float TemperatureMaxK = 3000.0f;
	/** Stored charge clamp, gameplay charge units. */
	constexpr float ChargeMax = 1000.0f;
	/** Effective heat capacity floor. */
	constexpr float HeatCapacityFloor = 0.1f;

	/** Thermal relaxation towards ambient: dT/dt = -(T - Ambient)/tau. */
	constexpr float ThermalRelaxTauSeconds = 10.0f;
	/** Passive charge decay: dQ/dt = -Q/tau. */
	constexpr float ChargeDecayTauSeconds = 5.0f;
	/** Contact charge leak time constant per unit of contact conductivity, seconds. */
	constexpr float ContactChargeTauSeconds = 1.0f;

	/** Heat damage rate per kelvin outside the comfort band, HP/s per K. */
	constexpr float HeatDamagePerKelvin = 0.02f;
	/** Heat damage hot threshold, kelvin. */
	constexpr float HeatHotThresholdK = 333.15f;
	/** Heat damage cold threshold, kelvin. */
	constexpr float HeatColdThresholdK = 273.15f;
	/** Heat damage rate cap, HP/s. */
	constexpr float HeatDamageCapHPs = 20.0f;
	/** Current damage per unit of charge that leaves through contacts, HP. */
	constexpr float ContactChargeDamagePerUnit = 0.1f;

	/** Pair heat exchange coupling: k = this * min(conductivityA, conductivityB), 1/s. */
	constexpr float HeatExchangeCoupling = 0.1f;
	/** Two opt-in components whose collision bounds are within this distance are in contact, cm. */
	constexpr float ContactProximityCm = 10.0f;
	/** Broadphase (contact cache) refresh period, seconds. */
	constexpr float BroadphasePeriodSeconds = 0.1f;
	/** Maximum cached contact pairs; excess pairs are dropped && counted. */
	constexpr int32 MaxCachedPairs = 1000;

	/** Default ambient temperature, kelvin. */
	constexpr float DefaultAmbientTemperatureK = 293.15f;
	/** Sleep tolerances: component at ambient/no charge with no statuses is asleep. */
	constexpr float SleepTemperatureToleranceK = 0.01f;
	constexpr float SleepChargeTolerance = 0.01f;
	/** Residual snap threshold: relaxation/decay values below this jump straight to rest
	 * so the component can fall asleep in finite time. */
	constexpr float SleepSnapTolerance = 0.5f;

	/** Shared with the legacy Step 3A heal path: 1 point of positive LifeForce gain heals this much HP. */
	constexpr float HealPerLifeForce = 100.0f;

	/** LOG-44 F2: Death/Space/Chaos school channels surfaced as cast outcomes. */
	constexpr float DeathDamagePerForce = 100.0f;      // necrosis HP per DeathForce unit
	constexpr float SpaceBlinkPerDistortion = 1000.0f; // cm blink per SpaceDistortion unit
	constexpr float ChaosImpulsePerEntropy = 20.0f;    // m/s random impulse per Entropy unit
	constexpr float ChaosDamagePerEntropy = 50.0f;     // HP random damage per Entropy unit

	/** LOG-44 F4: Time/Memory/Nature/Blood school channels surfaced as cast outcomes. */
	constexpr float BloodLifestealFraction = 0.5f;     // fraction of necrosis damage healed to caster
	constexpr float NatureRegenDurationSeconds = 5.0f; // regen status lifetime
	constexpr float NatureRegenPerSecond = 10.0f;      // HP per second while regenerating

	/** Mechanic 5 (MagicBackground): fraction of the medium's excitation states that one
	 * unit of normalized background magic permanently occupies. Grounded in the project's
	 * existing heat-capacity model (the only energy-storage physics in the runtime):
	 * a cast's thermal/charge energy divides by the effective heat capacity, && states
	 * already occupied by the background no longer absorb cast energy, so the capacity
	 * that resists a cast shrinks by the occupied fraction:
	 *
	 *   C_eff(MB) = C_eff(0) * (1 - ExcitationOccupancy * MB),  ExcitationOccupancy = 0.5
	 *   W_MB      = C_eff(0) / C_eff(MB) = 1 / (1 - 0.5 * MB)
	 *
	 * Assumptions (documented per user decision):
	 *  - MagicBackground in [0,1] is a normalized excited-state population (Boltzmann-
	 *    style pre-excitation of the medium), not a new force; it touches only the two
	 *    ambient-energy storage channels the field already ties it to (temperature
	 *    deviation && stored charge - see FEnvironmentState::MagicBackground).
	 *  - ExcitationOccupancy = 0.5: one unit of background magic occupies half of the
	 *    absorbing states (linear density-of-states occupancy); keeps W_MB bounded in
	 *    [1, 2] for MB in [0, 1] so a saturated background at most doubles a cast.
	 *  - Neutral by construction: W_MB(0) = 1 exactly, so default environments are
	 *    bit-identical to the pre-Mechanic-5 solver.
	 * Thermal shock, heal, kinetics && gravity are force/life channels, not ambient
	 * energy storage, && are NOT scaled by the background. */
	constexpr float MagicBackgroundExcitationOccupancy = 0.5f;

	/** Mechanic 5: multiplicative weight applied to TemperatureDelta/ChargeDelta,
	 * 1 / (1 - ExcitationOccupancy * MB); 1.0 when MagicBackground = 0. */
	static float MagicBackgroundWeight(float MagicBackground)
	{
		const float MB = FMath::Clamp(MagicBackground, 0.0f, 1.0f);
		return 1.0f / FMath::Max(1.0f - MagicBackgroundExcitationOccupancy * MB, 0.25f);
	}

	// -----------------------------------------------------------------------
	// OWNER FEATURE 14 refinement: field-derived cast energy (REAL physics).
	// Every school prices the energy its FFieldState delta deposits into the
	// target material. Thermal schools (Fire/Ice) use the EXISTING enthalpy model
	// (FMaterialProfile::EnthalpyJPerKgAtTemperature) so specific heats and latent
	// fusion/vaporization plateaus are absorbed exactly as AddHeatEnergy does; the
	// cast budget is spent on real absorbed energy and an insufficient deposit
	// leaves a PARTIAL effect (below ignition / on the fusion plateau). The other
	// schools price their field channel in Joules via documented per-kg coefficients.
	// Nothing here invents new physics: it reads the same profile/field the solver
	// (URuneEffectSolver::BuildEffectPackage) and the enthalpy model already use.
	// -----------------------------------------------------------------------

	// Per-field-unit energy coefficients (Joules per kg per unit of FFieldState
	// delta). Tuning, owner-adjustable; grounded in the gameplay channel scales
	// (LifeForce/DeathForce/Entropy/... are normalized 0..1).
	constexpr float CastPhysLifeEnergyJPerKg = 200000.0f;   // Life/Nature: vital energy
	constexpr float CastPhysDeathEnergyJPerKg = 200000.0f;  // Death/Blood: necrosis drain
	constexpr float CastPhysChaosEnergyJPerKg = 150000.0f;  // Chaos: entropy destabilization
	constexpr float CastPhysOrderEnergyJPerKg = 100000.0f;  // Order: resistance stabilization
	constexpr float CastPhysSpaceEnergyJPerKg = 300000.0f;  // Space: distortion * distance
	constexpr float CastPhysTimeEnergyJPerKg = 250000.0f;   // Time: rate dilation energy
	constexpr float CastPhysMemoryEnergyJPerKg = 120000.0f; // Memory: echo energy
	constexpr float CastPhysVoidEnergyJPerUnit = 1000.0f;   // Void: LOG-43 price (per unit, not per kg)
	constexpr float CastPhysGravityWorkDistanceM = 1.0f;    // pull-to-well reference displacement, m
	constexpr float CastPhysChargeVoltageFloorV = 1.0f;     // EM: voltage floor when potential ~ 0

	/** Mass of the reference penetration body: density * reference volume (kg). */
	inline float CastPhysReferenceMassKg(const FMaterialProfile& Material)
	{
		return FMath::Max(Material.Density_kgm3, 0.0f) * CastEnergyReferenceVolumeM3;
	}

	/** Fire: enthalpy (J) to heat MassKg from TCurrentK to the ignition anchor
	 *  (ChemTuning::WoodIgnitionTemperatureK, 450 K). The enthalpy difference covers
	 *  cp and any phase plateau crossed — same model AddHeatEnergy integrates. */
	inline float CastPhysFireEnergyJ(const FMaterialProfile& Material, float MassKg, float TCurrentK)
	{
		const float T0 = FMath::Max(TCurrentK, 0.0f);
		const float TTarget = FMath::Max(ChemTuning::WoodIgnitionTemperatureK, T0);
		const float DH = Material.EnthalpyJPerKgAtTemperature(TTarget) - Material.EnthalpyJPerKgAtTemperature(T0);
		return FMath::Max(MassKg, 0.0f) * FMath::Max(DH, 0.0f);
	}

	/** Ice: enthalpy (J) removed to cool MassKg from TCurrentK to the freeze point
	 *  (MeltingPoint_K). For a liquid above the freeze point the enthalpy difference
	 *  includes the latent fusion plateau (mass*LatentHeatFusion) plus sensible cp. */
	inline float CastPhysIceEnergyJ(const FMaterialProfile& Material, float MassKg, float TCurrentK)
	{
		const float T0 = FMath::Max(TCurrentK, 0.0f);
		const float TFreeze = FMath::Min(Material.MeltingPoint_K, T0);
		const float DH = Material.EnthalpyJPerKgAtTemperature(T0) - Material.EnthalpyJPerKgAtTemperature(TFreeze);
		return FMath::Max(MassKg, 0.0f) * FMath::Max(DH, 0.0f);
	}

	/** Physics-derived cast energy (Joules) for the lead school, target material,
	 *  current field state and the field delta the cast deposits. MassKg is the
	 *  target body mass (density*volume). Thermal schools read the enthalpy model;
	 *  Gravity prices work F*d = m*|g_delta|*d; Life/Death/Chaos/Order/Space/Time/
	 *  Memory price their normalized channel per kg; Motion/Wind price kinetic
	 *  energy; charge prices ΔCharge*voltage (EM); Void prices the LOG-43 delta. */
	inline float RuneCastEnergyCostJ(EElement School, const FMaterialProfile& Material,
		const FFieldState& Current, const FFieldState& Delta, float MassKg)
	{
		const float Mass = FMath::Max(MassKg, 0.0f);
		switch (School)
		{
		case EElement::Fire:
			return CastPhysFireEnergyJ(Material, Mass, Current.Temperature);
		case EElement::Ice:
			return CastPhysIceEnergyJ(Material, Mass, Current.Temperature);
		case EElement::Gravity:
			return Mass * Delta.Gravity.Size() * CastPhysGravityWorkDistanceM;
		case EElement::Life:
		case EElement::Nature:
			return Mass * FMath::Abs(Delta.LifeForce) * CastPhysLifeEnergyJPerKg;
		case EElement::Death:
		case EElement::Blood:
			return Mass * FMath::Abs(Delta.DeathForce) * CastPhysDeathEnergyJPerKg;
		case EElement::Chaos:
			return Mass * FMath::Abs(Delta.Entropy) * CastPhysChaosEnergyJPerKg;
		case EElement::Order:
			return Mass * FMath::Abs(Delta.Resistance) * CastPhysOrderEnergyJPerKg;
		case EElement::Space:
			return Mass * FMath::Abs(Delta.SpaceDistortion) * CastPhysSpaceEnergyJPerKg;
		case EElement::Time:
			return Mass * FMath::Abs(Delta.TimeRate) * CastPhysTimeEnergyJPerKg;
		case EElement::Memory:
			return Mass * FMath::Abs(Delta.Memory) * CastPhysMemoryEnergyJPerKg;
		case EElement::Motion:
		case EElement::Wind:
			return 0.5f * Mass * Delta.Velocity.SizeSquared();
		default:
			break;
		}
		// None/Knowledge/Illusion and any unlisted school ride the ambient-energy
		// channels: thermal enthalpy of the requested temperature delta, charge
		// energy ΔQ*V, and the LOG-43 void price. FFieldState::Temperature defaults
		// to the canonical ambient (293.15 K — an ABSOLUTE state value), so a
		// default-constructed delta carries NO thermal request: price the deviation
		// from that baseline, never the raw field value (which would add a full
		// ambient heat-up, m*cp*293.15, to every charge/void-only cast).
		const float ThermalDeltaK = Delta.Temperature - DefaultAmbientTemperatureK;
		const float T0 = FMath::Max(Current.Temperature, 0.0f);
		const float ThermalJ = Mass * FMath::Abs(
			Material.EnthalpyJPerKgAtTemperature(T0 + ThermalDeltaK)
			- Material.EnthalpyJPerKgAtTemperature(T0));
		const float ChargeJ = FMath::Abs(Delta.Charge)
			* FMath::Max(FMath::Abs(Current.ElectricPotential), CastPhysChargeVoltageFloorV);
		const float VoidJ = FMath::Abs(Delta.Void) * CastPhysVoidEnergyJPerUnit;
		return ThermalJ + ChargeJ + VoidJ;
	}

	/** Reference penetration toll (budget units) for a material: the physics energy
	 *  to ignite a reference body (CastPhysReferenceMassKg) at standard ambient,
	 *  mapped to budget units. State-INDEPENDENT (uses DefaultAmbientTemperatureK,
	 *  not the live body temperature) so repeated casts price a body consistently.
	 *  Wood ~ 160, Stone ~ 343, Iron clamps to Max — wood cheaper than stone. */
	inline float RuneCastEnergyCost(const FMaterialProfile& Material)
	{
		const float Joules = CastPhysFireEnergyJ(Material, CastPhysReferenceMassKg(Material), DefaultAmbientTemperatureK);
		return FMath::Clamp(Joules / CastEnergyJoulesPerUnit, CastEnergyCostMin, CastEnergyCostMax);
	}

	/** School-aware reference penetration toll (budget units). Prices the school's
	 *  full effect on a reference body at standard ambient state with a unit field
	 *  delta. For Fire this equals the single-argument toll above (ignition). */
	inline float RuneCastEnergyCost(EElement School, const FMaterialProfile& Material)
	{
		FFieldState Current; // canonical ambient default (Temperature 293.15 K)
		FFieldState Delta;
		Delta.Entropy = 0.0f; Delta.LifeForce = 0.0f; Delta.DeathForce = 0.0f;
		Delta.Resistance = 0.0f; Delta.Memory = 0.0f; Delta.SpaceDistortion = 0.0f;
		Delta.TimeRate = 0.0f; Delta.Charge = 0.0f; Delta.Void = 0.0f;
		// Neutral thermal request: the ambient branch of RuneCastEnergyCostJ measures
		// Delta.Temperature against DefaultAmbientTemperatureK, so the canonical
		// ambient (not 0) is the zero-request baseline here. Keeps the None/
		// Knowledge/Illusion reference toll at the Min clamp, as before.
		Delta.Temperature = DefaultAmbientTemperatureK;
		Delta.Gravity = FVector::ZeroVector; Delta.Velocity = FVector::ZeroVector;
		switch (School)
		{
		case EElement::Gravity: Delta.Gravity = FVector(0.0f, 0.0f, -static_cast<float>(PhysicalUnits::StandardGravity)); break;
		case EElement::Life:
		case EElement::Nature: Delta.LifeForce = 1.0f; break;
		case EElement::Death:
		case EElement::Blood: Delta.DeathForce = 1.0f; break;
		case EElement::Chaos: Delta.Entropy = 1.0f; break;
		case EElement::Order: Delta.Resistance = 1.0f; break;
		case EElement::Space: Delta.SpaceDistortion = 1.0f; break;
		case EElement::Time: Delta.TimeRate = 1.0f; break;
		case EElement::Memory: Delta.Memory = 1.0f; break;
		case EElement::Motion:
		case EElement::Wind: Delta.Velocity = FVector(1.0f, 0.0f, 0.0f); break;
		default: break; // Fire/Ice/None: thermal schools use Current.Temperature only
		}
		const float Joules = RuneCastEnergyCostJ(School, Material, Current, Delta, CastPhysReferenceMassKg(Material));
		return FMath::Clamp(Joules / CastEnergyJoulesPerUnit, CastEnergyCostMin, CastEnergyCostMax);
	}

	// -----------------------------------------------------------------------
	// FEATURE 19: lightning -> metal melting, calibrated from the physics budget.
	// A lightning impulse injects current I for CastPhysLightningImpulseSeconds; the
	// EM network dissipates Joule heat E = I^2*R*t (EMNetworkSubsystem) which flows
	// through ApplyHeatEnergy into the enthalpy model. We calibrate I so a fraction
	// (CastPhysLightningJouleFraction) of the resonance-derived cast budget becomes
	// that Joule heat at a reference contact resistance:
	//   I(R) = sqrt( CastEnergyBudget(R)*JoulesPerUnit*Fraction / (R_ref * t) ).
	// Low resonance -> small I -> heating/sparks only; high resonance -> I large
	// enough to reach t_melt + latent fusion -> molten metal. Emergent from the
	// material's conductivity/cp/t_melt/latent, not scripted. Tuning, owner-adjustable.
	// -----------------------------------------------------------------------
	constexpr float CastPhysLightningJouleFraction = 0.043f;
	constexpr float CastPhysLightningRefResistanceOhm = 2.0f;
	constexpr float CastPhysLightningImpulseSeconds = 0.1f;
	inline float CastPhysicsLightningAmperes(float Resonance)
	{
		const float BudgetJ = CastEnergyBudget(Resonance) * CastEnergyJoulesPerUnit;
		const float JouleJ = BudgetJ * CastPhysLightningJouleFraction;
		return FMath::Sqrt(JouleJ / (CastPhysLightningRefResistanceOhm * CastPhysLightningImpulseSeconds));
	}
}

/** Explicit material profile for an opt-in URunePhysicsComponent target.
 * Coefficients are dimensionless gameplay values SI-normalized against the Stone
 * anchor (EnvNorm, FieldState.h; LOG-17/F2a). Humidity in [0,1] is applied EXACTLY
 * ONCE by URuneEffectSolver::ApplyChain — GetEffective* return dry coefficients.
 * For material types without dedicated fracture tuning the FEnvironmentState fallback applies. */
USTRUCT(BlueprintType)
struct GAME_API FRunePhysicsProfile
{
	GENERATED_BODY()

	/** Builds a profile from the SI-normalized FEnvironmentState coefficients of a
	 *  material; also fills the SI calibration trio from EnvNorm::ReferenceFor. */
	static FRunePhysicsProfile FromMaterial(EMaterialType Material, float Humidity);

	/** Dry heat capacity with safety floor: max(0.1, HeatCapacity).
	 *  Humidity is applied once by the solver (F2a dedup), not here. */
	float GetEffectiveHeatCapacity() const;

	/** Dry conductivity clamped non-negative: max(0, Conductivity). */
	float GetEffectiveConductivity() const;

	/** Restores the FEnvironmentState this profile was derived from (for ApplyChain);
	 *  preserves identity, raw coefficients (overrides) and SI calibration (F2a). */
	FEnvironmentState ToEnvironmentState() const;

	/** Dominant material; coefficients above are its canonical gameplay values. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Profile")
	EMaterialType Material = EMaterialType::Stone;

	/** Relative heat capacity (dimensionless gameplay coefficient, SI-normalized
	 *  against Stone; F2a). ClampMin 0: Air's volumetric ratio is ~5.8e-4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Profile",
		meta = (ClampMin = "0.0", ClampMax = "10.0"))
	float HeatCapacity = 1.0f;

	/** Relative thermal conductivity (dimensionless gameplay coefficient). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Profile",
		meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float Conductivity = 0.1f;

	/** Scales the chain-wide thermal shock (from FEnvironmentState). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Profile",
		meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float MaterialBrittleness = 0.8f;

	/** Thermal shock at which the profile fractures. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Profile",
		meta = (ClampMin = "0.0"))
	float FractureThreshold = 50.0f;

	/** Humidity in [0,1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Profile",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Humidity = 0.0f;

	/** Calibration assumptions (SI; not gameplay canon): material physical properties. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Calibration", meta = (ClampMin = "0.0"))
	float DensityKgPerM3 = 1000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Calibration", meta = (ClampMin = "0.0"))
	float SpecificHeatJPerKgK = 1000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Calibration", meta = (ClampMin = "0.0"))
	float ConductivityWPerMK = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Calibration", meta = (ClampMin = "0.0"))
	float FractureEnergyJ = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Calibration", meta = (ClampMin = "0.0"))
	float FrictionCoefficient = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Calibration", meta = (ClampMin = "0.0"))
	float RestitutionCoefficient = 0.2f;

	float GetVolumetricHeatCapacityJPerM3K() const { return DensityKgPerM3 * SpecificHeatJPerKgK; }
};

/** Closed-world energy accounting contract (F1 calibration layer; gameplay does not consume it yet). */
USTRUCT(BlueprintType)
struct GAME_API FEnergyLedger
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Energy") float EMagicInputJ = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Energy") float DeltaEThermalJ = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Energy") float EKineticJ = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Energy") float EFractureJ = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Energy") float EChargeEquivalentJ = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics|Energy") float ELossJ = 0.0f;

	float SumOutputsJ() const { return DeltaEThermalJ + EKineticJ + EFractureJ + EChargeEquivalentJ + ELossJ; }
	float ConservationResidualJ() const { return EMagicInputJ - SumOutputsJ(); }
	bool IsFiniteNonNegative() const
	{
		return RunePhysicsTuning::IsFiniteNonNegative(EMagicInputJ) && RunePhysicsTuning::IsFiniteNonNegative(DeltaEThermalJ) && RunePhysicsTuning::IsFiniteNonNegative(EKineticJ) && RunePhysicsTuning::IsFiniteNonNegative(EFractureJ) && RunePhysicsTuning::IsFiniteNonNegative(EChargeEquivalentJ) && RunePhysicsTuning::IsFiniteNonNegative(ELossJ);
	}
	bool IsConserved(float ToleranceJ = 1.e-3f) const { return IsFiniteNonNegative() && FMath::IsNearlyZero(ConservationResidualJ(), ToleranceJ); }
};

/** Diagnostic-only observation. Joule channels remain zero/unknown until a mapping is approved.
 * Signed state deltas/residuals are NOT energies and may be negative. */
struct GAME_API FRuneCastEnergyDiagnostics
{
	FEnergyLedger Ledger;
	bool bJouleMappingKnown = false;
	bool bFiniteObservation = true;
	float PreTemperatureK = 0.0f;
	float PostTemperatureK = 0.0f;
	float PreCharge = 0.0f;
	float PostCharge = 0.0f;
	float RequestedTemperatureDeltaK = 0.0f;
	float RequestedChargeDelta = 0.0f;
	float UnappliedTemperatureDeltaK = 0.0f;
	float UnappliedChargeDelta = 0.0f;

	void Begin(float TemperatureK, float Charge, float DeltaTemperatureK, float DeltaCharge);
	void Complete(float TemperatureK, float Charge);
};

/** Existing contact exchange uses dimensionless gameplay capacities, NOT Joules.
 * Record its signed transfer separately so no fake conversion enters FEnergyLedger. */
struct GAME_API FRuneContactHeatDiagnostics
{
	bool bFiniteObservation = true;
	float TransferGameplayEnergy = 0.0f;
	float DeltaGameplayEnergyA = 0.0f;
	float DeltaGameplayEnergyB = 0.0f;
	float ResidualGameplayEnergy() const { return DeltaGameplayEnergyA + DeltaGameplayEnergyB; }
	static FRuneContactHeatDiagnostics Observe(float Transfer);
};

/** F5 diagnostic ownership only. Channels use different units and are never summed as Joules. */
enum class ERuneSourceSinkOwner : uint8 { Environment, Solver, WorldSubsystem, ChargeFlow };
enum class ERuneSourceSinkChannel : uint8 { EnvironmentSourceEstimateJ, CastTemperatureDeltaK, CastChargeDelta, ContactHeatGameplay, ContactChargeSink, PassiveChargeSink };

struct GAME_API FRuneSourceSinkObservation
{
	ERuneSourceSinkChannel Channel = ERuneSourceSinkChannel::EnvironmentSourceEstimateJ;
	ERuneSourceSinkOwner Owner = ERuneSourceSinkOwner::Environment;
	bool bKnown = false;
	bool bInvalidDiagnostic = false;
	float Amount = 0.0f;
	static ERuneSourceSinkOwner ExpectedOwner(ERuneSourceSinkChannel Channel);
	/** Magnitudes must be finite/nonnegative; signed physical deltas belong in pair diagnostics. */
	static FRuneSourceSinkObservation Observe(ERuneSourceSinkChannel Channel, ERuneSourceSinkOwner Owner, float Magnitude, bool bAvailable = true);
};

/** One ledger per event/step. Wrong ownership or repeated channels are rejected, never accumulated. */
struct GAME_API FRuneSourceSinkLedger
{
	TArray<FRuneSourceSinkObservation> Observations;
	bool bDuplicateDiagnostic = false;
	bool bOwnershipDiagnostic = false;
	bool Record(const FRuneSourceSinkObservation& Observation);
	bool AreAllKnown() const;
};

struct GAME_API FRuneContactPairObservation
{
	bool bKnown = false;
	bool bInvalidDiagnostic = false;
	float DeltaGameplayEnergyA = 0.0f;
	float DeltaGameplayEnergyB = 0.0f;
	static FRuneContactPairObservation Observe(float SignedTransfer, bool bAvailable = true);
};

struct GAME_API FRuneChargeSinkObservation
{
	FRuneSourceSinkObservation Contact;
	FRuneSourceSinkObservation Passive;
	bool bKnown = false;
	bool bInvalidDiagnostic = false;
	/** Takes magnitudes of observed outflow/share, not charge-to-Joule conversion. */
	static FRuneChargeSinkObservation Observe(float TotalOutflowMagnitude, float ContactShareMagnitude, bool bAvailable = true);
};

/** F4 report-only fracture accounting. No field changes scatter or enforces a threshold. */
struct GAME_API FRuneFractureSnapshot
{
	bool bFiniteObservation = true;
	bool bMassKnown = false;
	bool bCellMassKnown = false;
	bool bRequiredEnergyKnown = false;
	bool bAvailableEnergyKnown = false;
	bool bAllocatedEnergyKnown = false;
	bool bAggregateMomentumUnknown = true;
	bool bAngularMomentumNotImplemented = true;
	/** Prototype geometry has 30 cm cells on a 33 cm pitch; debris mass is not asserted to conserve intact mass. */
	bool bMassConservationUnknown = true;
	bool bCellCoverageGap = true;
	int32 CellCount = 0;
	float CellEdgeCm = 0.0f;
	/** Per-cell volume and mass, never aggregate values. */
	float CellVolumeM3 = 0.0f;
	float CellMassKg = 0.0f;
	float TotalCellMassKg = 0.0f;
	/** Intact source body volume and mass derived from SourceExtentCm (half-extents). */
	float AggregateVolumeM3 = 0.0f;
	float AggregateMassKg = 0.0f;
	float RequiredFractureEnergyJ = 0.0f;
	float AvailableFractureEnergyJ = 0.0f;
	float AllocatedFractureEnergyJ = 0.0f;
	float FractureEnergyLossJ = 0.0f;

	static FRuneFractureSnapshot Build(const FRunePhysicsProfile& Profile,
		const FVector& SourceExtentCm, int32 InCellCount, float InCellEdgeCm,
		float RequiredEnergyJ = -1.0f, float AvailableEnergyJ = -1.0f,
		float CellVolumeOverrideM3 = 0.0f);
	bool IsFiniteNonNegative() const;
};

/** F3 momentum observability. SI values are authoritative; unknown mass is never invented. */
struct GAME_API FRuneMomentumDiagnostics
{
	bool bFiniteObservation = true;
	bool bMassKnown = false;
	bool bAppliedDeltaKnown = false;
	bool bAngularNotImplemented = true;
	float MassKg = 0.0f;
	FVector VelocityMs = FVector::ZeroVector;
	FVector RequestedDeltaVms = FVector::ZeroVector;
	FVector AppliedDeltaVms = FVector::ZeroVector;
	FVector DeltaMomentumKgMs = FVector::ZeroVector;
	FVector LinearMomentumKgMs = FVector::ZeroVector;
	FVector GravityImpulseKgMs = FVector::ZeroVector;

	static FRuneMomentumDiagnostics UnknownKinematic(const FVector& RequestedDeltaVms);
	/** Records an unsupported/unknown-mass gravity request without inventing an impulse. */
	static FRuneMomentumDiagnostics UnknownGravity(const FVector& GravityDeltaMs2);
	/** Records a known mass and requested delta; applied delta remains unknown until observed. */
	static FRuneMomentumDiagnostics RequestedSimulatedMass(float MassKg, const FVector& RequestedDeltaVms);
	/** Records an observed delta-v and its resulting delta-momentum; absolute p needs velocity. */
	static FRuneMomentumDiagnostics FromSimulatedMass(float MassKg, const FVector& RequestedDeltaVms, const FVector& AppliedDeltaVms);
	/** Computes absolute linear momentum p=m*v from an observed SI velocity. */
	static FRuneMomentumDiagnostics FromMassAndVelocity(float MassKg, const FVector& VelocityMs);
	static FRuneMomentumDiagnostics Gravity(float MassKg, const FVector& GravityDeltaMs2, float DeltaSeconds);
	bool IsFiniteNonNegative() const;
};

/** Pure effect package computed from one cast. All values are post-protection, world-space and
 * metric (m/s, m/s^2, K, charge units); the executor applies them exactly once. */
USTRUCT(BlueprintType)
struct GAME_API FRuneEffectPackage
{
	GENERATED_BODY()

	/** False when validation rejected the cast before any side effects. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bValid = false;

	/** Human-readable rejection reason when bValid is false. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	FString RejectionReason;

	/** Incoming thermal shock after resistance (damage && fracture signal). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float ThermalShock = 0.0f;

	/** Positive LifeForce gain * HealPerLifeForce; never attenuated by resistance. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float HealAmount = 0.0f;

	/** Oriented velocity delta, m/s, already capped at MaxVelocityDeltaMs. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	FVector VelocityDelta = FVector::ZeroVector;

	/** Extra gravity acceleration delta, m/s^2, already capped at MaxGravityDeltaMs2. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	FVector GravityDelta = FVector::ZeroVector;

	/** Temperature delta, kelvin (divided by effective heat capacity, resistance applied). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float TemperatureDelta = 0.0f;

	/** Stored charge delta in gameplay units, resistance applied. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float ChargeDelta = 0.0f;

	/** Requested temporary resistance grant, clamped to [0, ResistanceMax]. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float ResistanceGain = 0.0f;

	/** LOG-44 F2: necrosis HP from positive DeathForce gain, resistance applied. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float DeathDamage = 0.0f;

	/** LOG-44 F2: blink distance in cm from positive SpaceDistortion gain, resistance applied. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float SpaceBlinkDistanceCm = 0.0f;

	/** LOG-44 F2: normalized positive Entropy gain, resistance applied. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float ChaosIntensity = 0.0f;

	/** LOG-44 F4: signed TimeRate gain, resistance applied (Time school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float TimeRateDelta = 0.0f;

	/** LOG-44 F4: positive Memory gain, resistance applied (Memory school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	float MemoryDelta = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasDeath = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasSpace = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasChaos = false;

	/** LOG-44 F4: Time school channel present (nonzero TimeRate delta). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasTime = false;

	/** LOG-44 F4: Memory school channel present (positive Memory delta). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasMemory = false;

	/** LOG-44 F4: Nature school channel present (rides the positive heal channel). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasNature = false;

	/** True when the attenuated thermal shock exceeds the profile's fracture threshold. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bFractured = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasThermalShock = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasHeal = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasKinetics = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasGravity = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasHeat = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasCharge = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Package")
	bool bHasResistance = false;
};

/** Structured result of one cast: which channels were really applied or unsupported. */
USTRUCT(BlueprintType)
struct GAME_API FRuneCastOutcome
{
	GENERATED_BODY()

	/** True when the cast took the legacy Step 3A path (no URunePhysicsComponent). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bLegacyPath = false;

	/** True when validation rejected the cast before any side effects. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bRejected = false;

	/** Thermal shock damage applied (or fracture hide without Health). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bDamageApplied = false;

	/** LifeForce healing really applied. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bHealApplied = false;

	/** Kinetic impulse or character launch applied. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bImpulseApplied = false;

	/** Gravity-delta status granted/replaced. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bGravityApplied = false;

	/** Physical state changed (temperature, charge, resistance, fracture hide). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bStateChangeApplied = false;

	/** LOG-44 F2: necrosis damage applied (Death school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bDeathApplied = false;

	/** LOG-44 F2: sweep blink along the cast direction applied (Space school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bSpaceApplied = false;

	/** LOG-44 F2: unstable random impulse/damage applied (Chaos school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bChaosApplied = false;

	/** LOG-44 F4: per-actor time dilation applied (Time school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bTimeApplied = false;

	/** LOG-44 F4: memory echo recorded (Memory school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bMemoryApplied = false;

	/** LOG-44 F4: regen status granted (Nature school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bNatureApplied = false;

	/** LOG-44 F4: necrosis lifesteal healed the caster (Blood school). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bBloodApplied = false;

	/** Cast requested kinetics but the target body cannot carry them (non-simulating). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bUnsupportedKinetics = false;

	/** Cast requested extra gravity but the target cannot carry it (character). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Outcome")
	bool bUnsupportedGravity = false;

	bool AnyEffect() const
	{
		return bDamageApplied || bHealApplied || bImpulseApplied || bGravityApplied || bStateChangeApplied
			|| bDeathApplied || bSpaceApplied || bChaosApplied
			|| bTimeApplied || bMemoryApplied || bNatureApplied || bBloodApplied;
	}
};

/** Cast context supplied by the caster: hit primitive/bone/position && view direction.
 * Holds only a weak primitive reference, never long-lived raw pointers. */
USTRUCT(BlueprintType)
struct GAME_API FRuneCastContext
{
	GENERATED_BODY()

	/** World-space cast direction (camera forward). Defaults to +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics")
	FVector CastDirection = FVector(1.0f, 0.0f, 0.0f);

	/** World-space hit position. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics")
	FVector HitPosition = FVector::ZeroVector;

	/** Hit bone name, NAME_None for body. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics")
	FName HitBone = NAME_None;

	/** Weak hit primitive reference. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics")
	TWeakObjectPtr<UPrimitiveComponent> HitComponent;

	/** Caster identity for observation/attribution (optional, weak). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics")
	TWeakObjectPtr<AActor> CasterActor;

	/** Resolved cast speed (uint8 of ECastSpeed) for observation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics")
	uint8 CastSpeed = 1;
};

