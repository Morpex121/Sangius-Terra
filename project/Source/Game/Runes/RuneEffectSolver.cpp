#include "RuneEffectSolver.h"
#include "RuneMatrix.h"
#include "Casting/CastDispatcher.h"
#include "RuneEffects.h"
#include "UObject/UObjectGlobals.h"

FFieldState URuneEffectSolver::Solve(const TArray<FRune>& Chain, const FFieldState& Current)
{
	if (!ValidateChain(Chain)) return FFieldState();
	FRuneChain Wrapped;
	Wrapped.Runes = Chain;
	FEnvironmentState Env;
	return URuneMatrix::ApplyChain(Wrapped, Current, Env);
}

bool URuneEffectSolver::ValidateChain(const TArray<FRune>& Chain)
{
	if (Chain.Num() < 1 || Chain.Num() > RuneTuning::Resonance_MaxChainLength)
	{
		return false;
	}

	const UEnum* Enum = StaticEnum<ERuneId>();
	const int32 MaxId = static_cast<int32>(Enum ? Enum->GetMaxEnumValue() : 0);

	for (const FRune& Rune : Chain)
	{
		const int32 IdValue = static_cast<int32>(Rune.Id);
		if (IdValue < 0 || IdValue >= MaxId)
		{
			return false;
		}
		if (!FMath::IsFinite(Rune.Magnitude))
		{
			return false;
		}
		if (Rune.Magnitude < 0.1f || Rune.Magnitude > 10.0f)
		{
			return false;
		}
	}
	return true;
}

void URuneEffectSolver::ComputeCastBasis(FVector CastDirection, FVector& OutForward, FVector& OutRight, FVector& OutUp)
{
	FVector Forward = CastDirection;
	if (Forward.ContainsNaN() || Forward.SizeSquared() < KINDA_SMALL_NUMBER)
	{
		Forward = FVector::ForwardVector;
	}
	Forward.Normalize();

	// World-up projected off the forward axis; switch to the Y axis for near-vertical looks
	// so the basis stays stable when the projection degenerates.
	FVector ReferenceUp = FVector::UpVector;
	if (FMath::Abs(Forward.Z) > 0.99f)
	{
		ReferenceUp = FVector::YAxisVector;
	}

	FVector Up = ReferenceUp - Forward * FVector::DotProduct(Forward, ReferenceUp);
	if (Up.SizeSquared() < 1e-8f)
	{
		Up = FVector::YAxisVector;
	}
	Up.Normalize();

	OutForward = Forward;
	OutUp = Up;
	OutRight = FVector::CrossProduct(Up, Forward);
}

FRuneEffectPackage URuneEffectSolver::BuildEffectPackage(
	const TArray<FRune>& Chain, const FEnvironmentState& Env, FVector CastDirection, float ResistanceSnapshot)
{
	return ResolvePackage(Chain, Env, CastDirection, ResistanceSnapshot, nullptr);
}

FRuneEffectPackage URuneEffectSolver::ResolvePackage(const TArray<FRune>& Chain, const FEnvironmentState& Env,
	FVector CastDirection, float ResistanceSnapshot, const FCastRequest* Request)
{
	FRuneEffectPackage Package;
	if (Request && &Request->GetRuneChain().Runes != &Chain)
	{
		Package.RejectionReason = TEXT("request does not own this chain");
		return Package;
	}

	if (!ValidateChain(Chain))
	{
		Package.RejectionReason = TEXT("invalid chain (length/rune id/magnitude)");
		return Package;
	}

	if (CastDirection.ContainsNaN() || CastDirection.SizeSquared() < KINDA_SMALL_NUMBER)
	{
		Package.RejectionReason = TEXT("cast direction is non-finite or zero");
		return Package;
	}
	if (!FMath::IsFinite(ResistanceSnapshot) ||
		!FMath::IsFinite(Env.Humidity) ||
		!FMath::IsFinite(Env.MaterialBrittleness) ||
		!FMath::IsFinite(Env.FractureThreshold) ||
		!FMath::IsFinite(Env.MagicBackground))
	{
		Package.RejectionReason = TEXT("non-finite environment/resistance input");
		return Package;
	}

	// Protection snapshot taken before the cast; heal is never attenuated.
	const float Resistance = FMath::Clamp(ResistanceSnapshot, 0.0f, RunePhysicsTuning::ResistanceMax);
	const float Factor = 1.0f - Resistance;

	FVector Forward, Right, Up;
	ComputeCastBasis(CastDirection, Forward, Right, Up);

	FFieldState Initial;
	FFieldState Result;
	if (Request)
	{
		const auto Dispatched = DispatchCast(*Request, Initial, Env);
		if (!Dispatched.bSuccess)
		{
			Package.RejectionReason = TEXT("invalid or duplicate cast");
			return Package;
		}
		Result = Dispatched.AppliedState;
	}
	else
	{
		FRuneChain RuneChain;
		RuneChain.Runes = Chain;
		Result = URuneMatrix::ApplyChain(RuneChain, Initial, Env);
	}

	if (!FMath::IsFinite(Result.ThermalShock) || !FMath::IsFinite(Result.LifeForce) ||
		Result.Velocity.ContainsNaN() || Result.Gravity.ContainsNaN() ||
		!FMath::IsFinite(Result.Temperature) || !FMath::IsFinite(Result.Charge) ||
		!FMath::IsFinite(Result.Resistance))
	{
		Package.RejectionReason = TEXT("matrix produced a non-finite field state");
		return Package;
	}

	Package.ThermalShock = Result.ThermalShock * Factor;
	Package.HealAmount =
		FMath::Max(0.0f, Result.LifeForce - Initial.LifeForce) * RunePhysicsTuning::HealPerLifeForce;

	// Orient the field-space velocity delta ONCE, at the pure/runtime boundary.
	FVector WorldVelocity = Result.Velocity - Initial.Velocity;
	WorldVelocity = Forward * WorldVelocity.X + Right * WorldVelocity.Y + Up * WorldVelocity.Z;
	WorldVelocity *= Factor;
	if (WorldVelocity.Size() > RunePhysicsTuning::MaxVelocityDeltaMs)
	{
		WorldVelocity = WorldVelocity.GetSafeNormal() * RunePhysicsTuning::MaxVelocityDeltaMs;
	}
	Package.VelocityDelta = WorldVelocity;

	FVector GravityDelta = (Result.Gravity - Initial.Gravity) * Factor;
	if (GravityDelta.Size() > RunePhysicsTuning::MaxGravityDeltaMs2)
	{
		GravityDelta = GravityDelta.GetSafeNormal() * RunePhysicsTuning::MaxGravityDeltaMs2;
	}
	Package.GravityDelta = GravityDelta;

	// Mechanic 5 (MagicBackground): the background pre-excites the medium, so
	// part of the states that would absorb cast energy are already occupied and
	// the effective heat capacity resisting a cast shrinks:
	//   C_eff(MB) = C_eff(0) * (1 - ExcitationOccupancy * MB)
	//   W_MB      = 1 / (1 - ExcitationOccupancy * MB)  in [1, 2] for MB in [0, 1]
	// Applied ONLY to the ambient-energy storage channels (temperature deviation
	// and stored charge) the field already ties to MagicBackground; W(0) = 1
	// exactly, so default environments are unchanged. Formula and assumptions
	// documented at RunePhysicsTuning::MagicBackgroundWeight.
	const float MagicWeight = RunePhysicsTuning::MagicBackgroundWeight(Env.MagicBackground);

	// F2a: THE single humidity application point. Env.GetHeatCapacity() returns the
	// raw SI-normalized (dry) coefficient; FRunePhysicsProfile::GetEffective* no
	// longer folds humidity in (the former duplicate was removed). Env.Humidity
	// reaches this path via FRunePhysicsProfile::ToEnvironmentState().
	const float Humidity = FMath::Clamp(Env.Humidity, 0.0f, 1.0f);
	const float EffectiveHeatCapacity = FMath::Max(
		RunePhysicsTuning::HeatCapacityFloor, Env.GetHeatCapacity() * (1.0f + Humidity));
	Package.TemperatureDelta =
		(Result.Temperature - Initial.Temperature) * Factor * MagicWeight / EffectiveHeatCapacity;

	Package.ChargeDelta = (Result.Charge - Initial.Charge) * Factor * MagicWeight;
	Package.ResistanceGain = FMath::Clamp(
		FMath::Max(0.0f, Result.Resistance - Initial.Resistance), 0.0f, RunePhysicsTuning::ResistanceMax);

	// LOG-44 F2: Death/Space/Chaos field channels become cast outcomes; only positive
	// gains manifest, attenuated by resistance like the other damage channels.
	Package.DeathDamage = FMath::Max(0.0f, Result.DeathForce - Initial.DeathForce)
		* RunePhysicsTuning::DeathDamagePerForce * Factor;
	Package.SpaceBlinkDistanceCm = FMath::Max(0.0f, Result.SpaceDistortion - Initial.SpaceDistortion)
		* RunePhysicsTuning::SpaceBlinkPerDistortion * Factor;
	Package.ChaosIntensity = FMath::Max(0.0f, Result.Entropy - Initial.Entropy) * Factor;

	// LOG-44 F4: Time/Memory field channels become cast outcomes; Nature rides the heal channel.
	Package.TimeRateDelta = (Result.TimeRate - Initial.TimeRate) * Factor;
	Package.MemoryDelta = FMath::Max(0.0f, Result.Memory - Initial.Memory) * Factor;

	Package.bFractured = Package.ThermalShock > Env.FractureThreshold + KINDA_SMALL_NUMBER;

	Package.bHasThermalShock = FMath::Abs(Result.ThermalShock) > KINDA_SMALL_NUMBER;
	Package.bHasHeal = Package.HealAmount > KINDA_SMALL_NUMBER;
	Package.bHasKinetics = WorldVelocity.SizeSquared() > KINDA_SMALL_NUMBER;
	Package.bHasGravity = GravityDelta.SizeSquared() > KINDA_SMALL_NUMBER;
	Package.bHasHeat = FMath::Abs(Package.TemperatureDelta) > KINDA_SMALL_NUMBER;
	Package.bHasCharge = FMath::Abs(Package.ChargeDelta) > KINDA_SMALL_NUMBER;
	Package.bHasResistance = Package.ResistanceGain > KINDA_SMALL_NUMBER;
	Package.bHasDeath = Package.DeathDamage > KINDA_SMALL_NUMBER;
	Package.bHasSpace = Package.SpaceBlinkDistanceCm > KINDA_SMALL_NUMBER;
	Package.bHasChaos = Package.ChaosIntensity > KINDA_SMALL_NUMBER;
	Package.bHasTime = FMath::Abs(Package.TimeRateDelta) > KINDA_SMALL_NUMBER;
	Package.bHasMemory = Package.MemoryDelta > KINDA_SMALL_NUMBER;
	Package.bHasNature = Package.HealAmount > KINDA_SMALL_NUMBER;

	Package.bValid = true;
	return Package;
}

float URuneEffectSolver::ComputeHeatExchange(
	float TemperatureA, float TemperatureB, float HeatCapacityA, float HeatCapacityB,
	float ConductivityA, float ConductivityB, float DeltaSeconds)
{
	const float DeltaT = TemperatureA - TemperatureB;
	if (FMath::Abs(DeltaT) < 1e-6f)
	{
		return 0.0f;
	}

	const float Coupling = RunePhysicsTuning::HeatExchangeCoupling * FMath::Min(ConductivityA, ConductivityB);
	if (Coupling <= 0.0f)
	{
		return 0.0f;
	}

	float Energy = Coupling * DeltaT * DeltaSeconds;

	const float Ca = FMath::Max(RunePhysicsTuning::HeatCapacityFloor, HeatCapacityA);
	const float Cb = FMath::Max(RunePhysicsTuning::HeatCapacityFloor, HeatCapacityB);
	const float EqualizationEnergy = DeltaT / (1.0f / Ca + 1.0f / Cb);
	if (FMath::Abs(Energy) > FMath::Abs(EqualizationEnergy))
	{
		Energy = FMath::Sign(Energy) * FMath::Abs(EqualizationEnergy);
	}
	return Energy;
}

float URuneEffectSolver::ComputeChargeOutflow(
	float Charge, float ContactRateSum, float DeltaSeconds, float& OutContactShare)
{
	OutContactShare = 0.0f;
	if (!FMath::IsFinite(Charge) || FMath::Abs(Charge) < 1e-8f)
	{
		return 0.0f;
	}

	const float LambdaContact = FMath::Max(0.0f, ContactRateSum) / RunePhysicsTuning::ContactChargeTauSeconds;
	const float LambdaPassive = 1.0f / RunePhysicsTuning::ChargeDecayTauSeconds;
	const float LambdaSum = LambdaContact + LambdaPassive;

	const float TotalOut = Charge * (1.0f - FMath::Exp(-LambdaSum * DeltaSeconds));
	OutContactShare = TotalOut * (LambdaContact / LambdaSum);
	return TotalOut;
}

