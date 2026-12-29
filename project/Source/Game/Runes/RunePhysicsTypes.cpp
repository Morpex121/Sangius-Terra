#include "RunePhysicsTypes.h"
#include "FieldState.h"

bool FRuneBodyGeometry::IsFiniteNonNegative() const
{
	return !CollisionExtentCm.ContainsNaN() &&
		RunePhysicsTuning::IsFiniteNonNegative(VolumeM3) &&
		RunePhysicsTuning::IsFiniteNonNegative(MassKg);
}

FRuneBodyGeometry FRuneBodyGeometry::Resolve(const FVector& InExtentCm, float DensityKgPerM3, float VolumeM3Override)
{
	FRuneBodyGeometry Result;
	Result.CollisionExtentCm = InExtentCm;
	const bool bValidExtent = !InExtentCm.ContainsNaN() && InExtentCm.X > 0.0f && InExtentCm.Y > 0.0f && InExtentCm.Z > 0.0f;
	const bool bValidDensity = RunePhysicsTuning::IsFiniteNonNegative(DensityKgPerM3) && DensityKgPerM3 > 0.0f;
	const bool bValidOverride = RunePhysicsTuning::IsFiniteNonNegative(VolumeM3Override) && VolumeM3Override > 0.0f;
	Result.bUsedVolumeOverride = bValidOverride;
	Result.bUsedSafeFallback = !bValidExtent || !bValidDensity;
	Result.VolumeM3 = bValidOverride
		? VolumeM3Override
		: (bValidExtent
			? RunePhysicsTuning::UECmToMeters(InExtentCm.X) * RunePhysicsTuning::UECmToMeters(InExtentCm.Y) * RunePhysicsTuning::UECmToMeters(InExtentCm.Z)
			: 1.0e-6f);
	Result.MassKg = bValidDensity ? DensityKgPerM3 * Result.VolumeM3 : 0.0f;
	return Result;
}

FRunePhysicsProfile FRunePhysicsProfile::FromMaterial(EMaterialType Material, float Humidity)
{
	FRunePhysicsProfile Profile;
	Profile.Material = Material;
	Profile.Humidity = FMath::Clamp(Humidity, 0.0f, 1.0f);

	// F2a (LOG-17): gameplay coefficients are SI-normalized against the Stone
	// anchor by the FEnvironmentState getters (EnvNorm, FieldState.h) — no
	// separate gameplay table here. The SI calibration trio is populated from
	// the same reference profile so the profile carries auditable SI data.
	FEnvironmentState Env;
	Env.Material = Material;
	Profile.HeatCapacity = Env.GetHeatCapacity();
	Profile.Conductivity = Env.GetConductivity();
	Env.ApplyMaterialDefaults();
	Profile.MaterialBrittleness = Env.MaterialBrittleness;
	Profile.FractureThreshold = Env.FractureThreshold;

	const EnvNorm::FSiReference& Si = EnvNorm::ReferenceFor(Material);
	Profile.DensityKgPerM3 = Si.DensityKgPerM3;
	Profile.SpecificHeatJPerKgK = Si.SpecificHeatJPerKgK;
	Profile.ConductivityWPerMK = Si.ConductivityWPerMK;

	return Profile;
}

// F2a dedup: humidity is applied EXACTLY ONCE, in URuneEffectSolver::ApplyChain
// (RuneEffectSolver.cpp). These getters return the raw (dry) SI-normalized
// coefficient with only the safety floor/clamp; Profile.Humidity travels to the
// solver via ToEnvironmentState(). The former *(1+Humidity) duplicate is removed.
float FRunePhysicsProfile::GetEffectiveHeatCapacity() const
{
	return FMath::Max(RunePhysicsTuning::HeatCapacityFloor, HeatCapacity);
}

float FRunePhysicsProfile::GetEffectiveConductivity() const
{
	return FMath::Max(0.0f, Conductivity);
}

FEnvironmentState FRunePhysicsProfile::ToEnvironmentState() const
{
	FEnvironmentState Env;
	Env.Material = Material;
	Env.Humidity = Humidity;
	Env.MaterialBrittleness = MaterialBrittleness;
	Env.FractureThreshold = FractureThreshold;
	// F2a: preserve identity AND SI through the round trip — raw gameplay
	// coefficients go into the overrides (getters return them verbatim), the SI
	// calibration trio is copied so no SI information is lost at this seam.
	Env.HeatCapacityOverride = HeatCapacity;
	Env.ConductivityOverride = Conductivity;
	Env.DensityKgPerM3 = DensityKgPerM3;
	Env.SpecificHeatJPerKgK = SpecificHeatJPerKgK;
	Env.ConductivityWPerMK = ConductivityWPerMK;
	return Env;
}

namespace
{
	bool IsFiniteVector(const FVector& Value)
	{
		return FMath::IsFinite(Value.X) && FMath::IsFinite(Value.Y) && FMath::IsFinite(Value.Z);
	}

	float ObserveFinite(float Value, bool& bFinite)
	{
		if (FMath::IsFinite(Value)) { return Value; }
		bFinite = false;
		return 0.0f;
	}
}

void FRuneCastEnergyDiagnostics::Begin(float TemperatureK, float Charge, float DeltaTemperatureK, float DeltaCharge)
{
	*this = FRuneCastEnergyDiagnostics();
	PreTemperatureK = ObserveFinite(TemperatureK, bFiniteObservation);
	PreCharge = ObserveFinite(Charge, bFiniteObservation);
	RequestedTemperatureDeltaK = ObserveFinite(DeltaTemperatureK, bFiniteObservation);
	RequestedChargeDelta = ObserveFinite(DeltaCharge, bFiniteObservation);
	PostTemperatureK = PreTemperatureK;
	PostCharge = PreCharge;
}

void FRuneCastEnergyDiagnostics::Complete(float TemperatureK, float Charge)
{
	PostTemperatureK = ObserveFinite(TemperatureK, bFiniteObservation);
	PostCharge = ObserveFinite(Charge, bFiniteObservation);
	UnappliedTemperatureDeltaK = ObserveFinite(RequestedTemperatureDeltaK - (PostTemperatureK - PreTemperatureK), bFiniteObservation);
	UnappliedChargeDelta = ObserveFinite(RequestedChargeDelta - (PostCharge - PreCharge), bFiniteObservation);
}

FRuneContactHeatDiagnostics FRuneContactHeatDiagnostics::Observe(float Transfer)
{
	FRuneContactHeatDiagnostics Result;
	Result.TransferGameplayEnergy = ObserveFinite(Transfer, Result.bFiniteObservation);
	Result.DeltaGameplayEnergyA = -Result.TransferGameplayEnergy;
	Result.DeltaGameplayEnergyB = Result.TransferGameplayEnergy;
	return Result;
}

FRuneFractureSnapshot FRuneFractureSnapshot::Build(const FRunePhysicsProfile& Profile,
	const FVector& SourceExtentCm, int32 InCellCount, float InCellEdgeCm,
	float RequiredEnergyJ, float AvailableEnergyJ, float CellVolumeOverrideM3)
{
	FRuneFractureSnapshot Result;
	Result.CellCount = FMath::Max(0, InCellCount);
	Result.CellEdgeCm = InCellEdgeCm;
	// CellEdgeCm is the full edge of each debris cube (30 cm), not a half-extent.
	const FRuneBodyGeometry CellGeometry = FRuneBodyGeometry::Resolve(
		FVector(InCellEdgeCm), Profile.DensityKgPerM3, CellVolumeOverrideM3);
	Result.CellVolumeM3 = CellGeometry.VolumeM3;
	Result.CellMassKg = CellGeometry.MassKg;
	Result.TotalCellMassKg = Result.CellMassKg * static_cast<float>(Result.CellCount);
	// SourceExtentCm is the intact body's half-extents (the scatter caller passes 50 cm).
	const FRuneBodyGeometry AggregateGeometry = FRuneBodyGeometry::Resolve(
		SourceExtentCm * 2.0f, Profile.DensityKgPerM3);
	Result.AggregateVolumeM3 = AggregateGeometry.VolumeM3;
	Result.AggregateMassKg = AggregateGeometry.MassKg;
	Result.bCellMassKnown = CellGeometry.IsFiniteNonNegative() && InCellCount >= 0 && FMath::IsFinite(InCellEdgeCm) && InCellEdgeCm > 0.0f;
	Result.bMassKnown = Result.bCellMassKnown;
	Result.RequiredFractureEnergyJ = RequiredEnergyJ;
	Result.AvailableFractureEnergyJ = AvailableEnergyJ;
	Result.bRequiredEnergyKnown = RunePhysicsTuning::IsFiniteNonNegative(RequiredEnergyJ);
	Result.bAvailableEnergyKnown = RunePhysicsTuning::IsFiniteNonNegative(AvailableEnergyJ);
	if (Result.bRequiredEnergyKnown && Result.bAvailableEnergyKnown)
	{
		Result.AllocatedFractureEnergyJ = FMath::Min(RequiredEnergyJ, AvailableEnergyJ);
		Result.FractureEnergyLossJ = FMath::Max(0.0f, AvailableEnergyJ - Result.AllocatedFractureEnergyJ);
		Result.bAllocatedEnergyKnown = true;
	}
	Result.bFiniteObservation = Result.bCellMassKnown && Result.bRequiredEnergyKnown && Result.bAvailableEnergyKnown;
	return Result;
}

bool FRuneFractureSnapshot::IsFiniteNonNegative() const
{
	return bFiniteObservation && CellCount >= 0 && RunePhysicsTuning::IsFiniteNonNegative(CellEdgeCm)
		&& RunePhysicsTuning::IsFiniteNonNegative(CellVolumeM3) && RunePhysicsTuning::IsFiniteNonNegative(CellMassKg)
		&& RunePhysicsTuning::IsFiniteNonNegative(TotalCellMassKg)
		&& RunePhysicsTuning::IsFiniteNonNegative(AggregateVolumeM3) && RunePhysicsTuning::IsFiniteNonNegative(AggregateMassKg)
		&& RunePhysicsTuning::IsFiniteNonNegative(RequiredFractureEnergyJ)
		&& RunePhysicsTuning::IsFiniteNonNegative(AvailableFractureEnergyJ) && RunePhysicsTuning::IsFiniteNonNegative(AllocatedFractureEnergyJ)
		&& RunePhysicsTuning::IsFiniteNonNegative(FractureEnergyLossJ);
}

FRuneMomentumDiagnostics FRuneMomentumDiagnostics::UnknownKinematic(const FVector& InRequestedDeltaVms)
{
	FRuneMomentumDiagnostics Result;
	Result.RequestedDeltaVms = InRequestedDeltaVms;
	Result.bMassKnown = false;
	Result.bAppliedDeltaKnown = false;
	Result.bFiniteObservation = IsFiniteVector(InRequestedDeltaVms);
	return Result;
}

FRuneMomentumDiagnostics FRuneMomentumDiagnostics::UnknownGravity(const FVector& GravityDeltaMs2)
{
	FRuneMomentumDiagnostics Result;
	Result.bMassKnown = false;
	Result.bAppliedDeltaKnown = false;
	Result.bFiniteObservation = IsFiniteVector(GravityDeltaMs2);
	return Result;
}

FRuneMomentumDiagnostics FRuneMomentumDiagnostics::RequestedSimulatedMass(float InMassKg, const FVector& InRequestedDeltaVms)
{
	FRuneMomentumDiagnostics Result;
	Result.MassKg = InMassKg;
	Result.RequestedDeltaVms = InRequestedDeltaVms;
	Result.bMassKnown = RunePhysicsTuning::IsFiniteNonNegative(InMassKg);
	Result.bFiniteObservation = Result.bMassKnown && IsFiniteVector(InRequestedDeltaVms);
	return Result;
}

FRuneMomentumDiagnostics FRuneMomentumDiagnostics::FromSimulatedMass(float InMassKg, const FVector& InRequestedDeltaVms, const FVector& InAppliedDeltaVms)
{
	FRuneMomentumDiagnostics Result = RequestedSimulatedMass(InMassKg, InRequestedDeltaVms);
	Result.AppliedDeltaVms = InAppliedDeltaVms;
	Result.bAppliedDeltaKnown = IsFiniteVector(InAppliedDeltaVms);
	Result.bFiniteObservation = Result.bFiniteObservation && Result.bAppliedDeltaKnown && IsFiniteVector(InAppliedDeltaVms);
	if (Result.bFiniteObservation)
	{
		Result.DeltaMomentumKgMs = InAppliedDeltaVms * InMassKg;
	}
	return Result;
}

FRuneMomentumDiagnostics FRuneMomentumDiagnostics::FromMassAndVelocity(float InMassKg, const FVector& InVelocityMs)
{
	FRuneMomentumDiagnostics Result;
	Result.MassKg = InMassKg;
	Result.VelocityMs = InVelocityMs;
	Result.bMassKnown = RunePhysicsTuning::IsFiniteNonNegative(InMassKg);
	Result.bAppliedDeltaKnown = false;
	Result.bFiniteObservation = Result.bMassKnown && IsFiniteVector(InVelocityMs);
	if (Result.bFiniteObservation)
	{
		Result.LinearMomentumKgMs = InVelocityMs * InMassKg;
	}
	return Result;
}

FRuneMomentumDiagnostics FRuneMomentumDiagnostics::Gravity(float InMassKg, const FVector& GravityDeltaMs2, float DeltaSeconds)
{
	FRuneMomentumDiagnostics Result;
	Result.MassKg = InMassKg;
	Result.bMassKnown = RunePhysicsTuning::IsFiniteNonNegative(InMassKg);
	Result.bFiniteObservation = Result.bMassKnown && IsFiniteVector(GravityDeltaMs2) && FMath::IsFinite(DeltaSeconds) && DeltaSeconds >= 0.0f;
	if (Result.bFiniteObservation)
	{
		Result.GravityImpulseKgMs = GravityDeltaMs2 * (InMassKg * DeltaSeconds);
	}
	return Result;
}

bool FRuneMomentumDiagnostics::IsFiniteNonNegative() const
{
	return bFiniteObservation && RunePhysicsTuning::IsFiniteNonNegative(MassKg) &&
		IsFiniteVector(RequestedDeltaVms) && IsFiniteVector(AppliedDeltaVms) &&
		IsFiniteVector(DeltaMomentumKgMs) && IsFiniteVector(LinearMomentumKgMs) && IsFiniteVector(GravityImpulseKgMs);
}

ERuneSourceSinkOwner FRuneSourceSinkObservation::ExpectedOwner(ERuneSourceSinkChannel Channel)
{
	switch (Channel)
	{
	case ERuneSourceSinkChannel::EnvironmentSourceEstimateJ: return ERuneSourceSinkOwner::Environment;
	case ERuneSourceSinkChannel::CastTemperatureDeltaK:
	case ERuneSourceSinkChannel::CastChargeDelta: return ERuneSourceSinkOwner::Solver;
	case ERuneSourceSinkChannel::ContactHeatGameplay: return ERuneSourceSinkOwner::WorldSubsystem;
	default: return ERuneSourceSinkOwner::ChargeFlow;
	}
}

FRuneSourceSinkObservation FRuneSourceSinkObservation::Observe(ERuneSourceSinkChannel Channel, ERuneSourceSinkOwner Owner, float Magnitude, bool bAvailable)
{
	FRuneSourceSinkObservation Result;
	Result.Channel = Channel;
	Result.Owner = Owner;
	Result.Amount = Magnitude; // Preserve invalid input for diagnosis; never clamp it into conservation.
	Result.bInvalidDiagnostic = !RunePhysicsTuning::IsFiniteNonNegative(Magnitude) || Owner != ExpectedOwner(Channel);
	Result.bKnown = bAvailable && !Result.bInvalidDiagnostic;
	return Result;
}

bool FRuneSourceSinkLedger::Record(const FRuneSourceSinkObservation& Observation)
{
	if (Observation.Owner != FRuneSourceSinkObservation::ExpectedOwner(Observation.Channel))
	{
		bOwnershipDiagnostic = true;
		return false;
	}
	for (const FRuneSourceSinkObservation& Existing : Observations)
	{
		if (Existing.Channel == Observation.Channel)
		{
			bDuplicateDiagnostic = true;
			return false;
		}
	}
	Observations.Add(Observation);
	return true;
}

bool FRuneSourceSinkLedger::AreAllKnown() const
{
	if (Observations.IsEmpty() || bDuplicateDiagnostic || bOwnershipDiagnostic) { return false; }
	for (const FRuneSourceSinkObservation& Observation : Observations)
	{
		if (!Observation.bKnown || Observation.bInvalidDiagnostic || !RunePhysicsTuning::IsFiniteNonNegative(Observation.Amount)) { return false; }
	}
	return true;
}

FRuneContactPairObservation FRuneContactPairObservation::Observe(float SignedTransfer, bool bAvailable)
{
	FRuneContactPairObservation Result;
	Result.bInvalidDiagnostic = !FMath::IsFinite(SignedTransfer);
	Result.bKnown = bAvailable && !Result.bInvalidDiagnostic;
	Result.DeltaGameplayEnergyA = -SignedTransfer;
	Result.DeltaGameplayEnergyB = SignedTransfer;
	return Result;
}

FRuneChargeSinkObservation FRuneChargeSinkObservation::Observe(float TotalOutflowMagnitude, float ContactShareMagnitude, bool bAvailable)
{
	FRuneChargeSinkObservation Result;
	Result.bInvalidDiagnostic = !RunePhysicsTuning::IsFiniteNonNegative(TotalOutflowMagnitude)
		|| !RunePhysicsTuning::IsFiniteNonNegative(ContactShareMagnitude) || ContactShareMagnitude > TotalOutflowMagnitude;
	Result.Contact = FRuneSourceSinkObservation::Observe(ERuneSourceSinkChannel::ContactChargeSink, ERuneSourceSinkOwner::ChargeFlow, ContactShareMagnitude, bAvailable && !Result.bInvalidDiagnostic);
	Result.Passive = FRuneSourceSinkObservation::Observe(ERuneSourceSinkChannel::PassiveChargeSink, ERuneSourceSinkOwner::ChargeFlow, TotalOutflowMagnitude - ContactShareMagnitude, bAvailable && !Result.bInvalidDiagnostic);
	Result.bKnown = Result.Contact.bKnown && Result.Passive.bKnown;
	return Result;
}
