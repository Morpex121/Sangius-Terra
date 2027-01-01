#include "CastDispatcher.h"
#include "ReplayProtection.h"
#include "../Runes/RuneEffectSolver.h"
#include "../Runes/RuneMatrix.h"

namespace
{
bool CastVecFinite(const FVector& V)
{
    return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
}

bool CastStateFinite(const FFieldState& S)
{
    return FMath::IsFinite(S.Temperature) && FMath::IsFinite(S.ThermalShock) &&
        FMath::IsFinite(S.ThermalShockMultiplier) && FMath::IsFinite(S.Charge) &&
        CastVecFinite(S.Velocity) && CastVecFinite(S.Wind) && CastVecFinite(S.MagneticField) &&
        FMath::IsFinite(S.ElectricPotential) && CastVecFinite(S.Gravity) &&
        FMath::IsFinite(S.LightFlux) && FMath::IsFinite(S.Entropy) && FMath::IsFinite(S.LifeForce) &&
        FMath::IsFinite(S.DeathForce) && FMath::IsFinite(S.Void) && FMath::IsFinite(S.TimeRate) &&
        FMath::IsFinite(S.Resistance) && FMath::IsFinite(S.Memory) && FMath::IsFinite(S.SpaceDistortion);
}

bool CastEnvFinite(const FEnvironmentState& E)
{
    return FMath::IsFinite(E.Humidity) && FMath::IsFinite(E.HeatCapacityOverride) &&
        FMath::IsFinite(E.ConductivityOverride) && FMath::IsFinite(E.DensityKgPerM3) &&
        FMath::IsFinite(E.SpecificHeatJPerKgK) && FMath::IsFinite(E.ConductivityWPerMK) &&
        FMath::IsFinite(E.MaterialBrittleness) && FMath::IsFinite(E.FractureThreshold) &&
        FMath::IsFinite(E.MagicBackground);
}
} // namespace

FCastResult DispatchCast(const FCastRequest& Request, const FFieldState& CurrentState, const FEnvironmentState& Env)
{
    FCastResult Result;
    const FRuneChain& Chain = Request.GetRuneChain();
    if (!URuneEffectSolver::ValidateChain(Chain.Runes))
        return Result;
    if (!CastStateFinite(CurrentState) || !CastEnvFinite(Env) ||
        !CastVecFinite(Request.GetTargetPoint()))
        return Result;
    if (!FReplayProtection::IsValidCast(Request.GetCastId()))
        return Result;

    FFieldState AppliedState;
    // Strict chain application validates inputs and the complete result before
    // publishing or burning the cast id.
    if (!URuneMatrix::TryApplyChain(Chain, CurrentState, Env, AppliedState) ||
        !CastStateFinite(AppliedState))
        return Result;
    if (!FReplayProtection::RegisterCast(Request.GetCastId()))
        return Result;
    Result.ResultingFieldDelta.Temperature = AppliedState.Temperature - CurrentState.Temperature;
    Result.ResultingFieldDelta.ThermalShock = AppliedState.ThermalShock - CurrentState.ThermalShock;
    Result.ResultingFieldDelta.Charge = AppliedState.Charge - CurrentState.Charge;
    Result.ResultingFieldDelta.Velocity = AppliedState.Velocity - CurrentState.Velocity;
    Result.ResultingFieldDelta.Gravity = AppliedState.Gravity - CurrentState.Gravity;
    Result.ResultingFieldDelta.LightFlux = AppliedState.LightFlux - CurrentState.LightFlux;
    Result.ResultingFieldDelta.Entropy = AppliedState.Entropy - CurrentState.Entropy;
    Result.ResultingFieldDelta.LifeForce = AppliedState.LifeForce - CurrentState.LifeForce;
    Result.ResultingFieldDelta.DeathForce = AppliedState.DeathForce - CurrentState.DeathForce;
    Result.ResultingFieldDelta.Void = AppliedState.Void - CurrentState.Void;
    Result.ResultingFieldDelta.TimeRate = AppliedState.TimeRate - CurrentState.TimeRate;
    Result.ResultingFieldDelta.Resistance = AppliedState.Resistance - CurrentState.Resistance;
    Result.ResultingFieldDelta.Memory = AppliedState.Memory - CurrentState.Memory;
    Result.ResultingFieldDelta.SpaceDistortion = AppliedState.SpaceDistortion - CurrentState.SpaceDistortion;
    Result.AppliedState = AppliedState;
    Result.bSuccess = true;
    return Result;
}
