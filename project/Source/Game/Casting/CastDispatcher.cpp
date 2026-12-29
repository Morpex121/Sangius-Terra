#include "CastDispatcher.h"
#include "ReplayProtection.h"
#include "../Runes/RuneEffectSolver.h"
#include "../Runes/RuneMatrix.h"

FCastResult DispatchCast(const FCastRequest& Request, const FFieldState& CurrentState, const FEnvironmentState& Env)
{
    FCastResult Result;
    const FRuneChain& Chain = Request.GetRuneChain();
    if (!URuneEffectSolver::ValidateChain(Chain.Runes))
        return Result;
    if (!FReplayProtection::RegisterCast(Request.GetCastId()))
        return Result;

    const FFieldState AppliedState = URuneMatrix::ApplyChain(Chain, CurrentState, Env);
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
