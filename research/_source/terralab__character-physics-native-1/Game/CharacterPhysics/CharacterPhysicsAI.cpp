#include "CharacterPhysicsAI.h"

namespace CharacterPhysicsNative
{
	uint32 RequiredAbilityBit(EPhysicsActionKind Kind)
	{
		switch (Kind)
		{
		case EPhysicsActionKind::Move: return AbilityBits::Move;
		case EPhysicsActionKind::Jump: return AbilityBits::Jump;
		case EPhysicsActionKind::Dash: return AbilityBits::Dash;
		case EPhysicsActionKind::DoubleJump: return AbilityBits::DoubleJump;
		case EPhysicsActionKind::Grapple: return AbilityBits::Grapple;
		case EPhysicsActionKind::Attack: return AbilityBits::Attack;
		case EPhysicsActionKind::Recover: return AbilityBits::Recover;
		case EPhysicsActionKind::Block: return AbilityBits::Block;
		case EPhysicsActionKind::Teleport: return AbilityBits::Teleport;
		default: return 0u;
		}
	}

	FAIActionEvaluation EvaluateAction(const FObservablePhysicsFeatures& Observation,
		const FAIActionRequest& Request)
	{
		FAIActionEvaluation Out;
		if (Observation.bDead)
		{
			Out.Reason = TEXT("dead");
			return Out;
		}
		const uint32 Needed = RequiredAbilityBit(Request.Kind);
		if (Needed == 0u || (Observation.AvailableAbilitiesMask & Needed) == 0u)
		{
			Out.Reason = TEXT("ability_unavailable");
			return Out;
		}
		if (Observation.bActionInProgress && !Observation.bObservedActionCompleted)
		{
			Out.Reason = TEXT("action_not_completed_observed");
			return Out;
		}
		if (!FMath::IsFinite(Observation.BalanceAngleRad) || !IsFiniteVector(Observation.SelfVelocityMs)
			|| !FMath::IsFinite(Observation.SupportMarginM))
		{
			Out.Reason = TEXT("invalid_observation");
			return Out;
		}
		if (Observation.bFieldDangerKnown
			&& (!FMath::IsFinite(Observation.FieldMagnitudeMs2) || !IsFiniteVector(Observation.LocalFieldAccelMs2)))
		{
			Out.Reason = TEXT("invalid_observation");
			return Out;
		}
		if (Observation.bTargetObserved
			&& (!FMath::IsFinite(Observation.TargetDistanceM) || !IsFiniteVector(Observation.TargetPositionM)
				|| !IsFiniteVector(Observation.TargetVelocityMs)))
		{
			Out.Reason = TEXT("invalid_observation");
			return Out;
		}
		const bool bOffBalance = FMath::Abs(Observation.BalanceAngleRad) >= AIBalanceDangerRad;
		const bool bFieldDanger = Observation.bFieldDangerKnown
			&& Observation.FieldMagnitudeMs2 >= AIFieldDangerMs2;
		if (bOffBalance && Request.Kind != EPhysicsActionKind::Recover
			&& Request.Kind != EPhysicsActionKind::Block)
		{
			Out.Reason = TEXT("off_balance_requires_recovery");
			return Out;
		}
		if (bFieldDanger)
		{
			switch (Request.Kind)
			{
			case EPhysicsActionKind::Jump:
			case EPhysicsActionKind::Dash:
			case EPhysicsActionKind::DoubleJump:
			case EPhysicsActionKind::Grapple:
			case EPhysicsActionKind::Teleport:
				Out.Reason = TEXT("dangerous_field");
				return Out;
			default:
				break;
			}
		}
		switch (Request.Kind)
		{
		case EPhysicsActionKind::Move:
			Out.bAdmissible = true;
			Out.bUseful = true;
			Out.Utility = 1.0 + 0.01 * Observation.SelfVelocityMs.Size();
			if (bFieldDanger) { Out.Utility += 1.0; }
			if (Observation.bTargetObserved) { Out.Utility += 0.05; }
			Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::Jump:
			if (!Observation.bGrounded) { Out.Reason = TEXT("airborne"); break; }
			Out.bAdmissible = true; Out.bUseful = true; Out.Utility = 1.2; Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::Dash:
			Out.bAdmissible = true; Out.bUseful = true; Out.Utility = 1.4; Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::DoubleJump:
			if (Observation.bGrounded) { Out.Reason = TEXT("already_grounded"); break; }
			Out.bAdmissible = true; Out.bUseful = true; Out.Utility = 1.3; Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::Grapple:
			Out.bAdmissible = true; Out.bUseful = true; Out.Utility = 1.1; Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::Attack:
			if (!Observation.bTargetObserved)
			{
				Out.Reason = TEXT("target_unobserved");
				break;
			}
			if (Observation.TargetDistanceM > AIAttackReachM)
			{
				Out.Reason = TEXT("out_of_reach");
				break;
			}
			Out.bAdmissible = true;
			Out.bUseful = true;
			Out.Utility = 2.0 + (AIAttackReachM - FMath::Max(0.0, Observation.TargetDistanceM));
			Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::Recover:
			Out.bAdmissible = true;
			Out.bUseful = bOffBalance || !Observation.bGrounded || Observation.bRecovering
				|| Observation.bJointLimitSaturated;
			Out.Utility = 0.1 + 10.0 * FMath::Abs(Observation.BalanceAngleRad)
				+ (Observation.bGrounded ? 0.0 : 2.0)
				+ (Observation.bRecovering ? 1.0 : 0.0)
				+ (Observation.bJointLimitSaturated ? 0.5 : 0.0)
				+ (bFieldDanger ? 2.0 : 0.0);
			Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::Block:
			Out.bAdmissible = true;
			Out.bUseful = true;
			Out.Utility = 1.0 + (Observation.bHasRecentImpact ? 0.5 : 0.0) + (bFieldDanger ? 3.0 : 0.0);
			Out.Reason = TEXT("ok");
			break;
		case EPhysicsActionKind::Teleport:
			Out.bAdmissible = true; Out.bUseful = true; Out.Utility = 1.5; Out.Reason = TEXT("ok");
			break;
		default:
			Out.Reason = TEXT("unknown_action");
			break;
		}
		return Out;
	}

	bool ForecastShortTrajectory(const FVector3d& StartPositionM,
		const FVector3d& StartVelocityMs, const FVector3d& LocalGravityMs2, double Dt,
		int32 Steps, TArray<FTrajectorySample>& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		constexpr int32 MaxForecastSteps = 64;
		if (!IsFiniteVector(StartPositionM) || !IsFiniteVector(StartVelocityMs)
			|| !IsFiniteVector(LocalGravityMs2) || !IsPositiveFinite(Dt))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		if (Steps <= 0 || Steps > MaxForecastSteps)
		{
			Failure = EFailure::Capacity;
			return false;
		}
		FVector3d P = StartPositionM;
		FVector3d V = StartVelocityMs;
		TArray<FTrajectorySample> Local;
		Local.Reserve(Steps);
		for (int32 I = 1; I <= Steps; ++I)
		{
			P = P + V * Dt + LocalGravityMs2 * (0.5 * Dt * Dt);
			V = V + LocalGravityMs2 * Dt;
			if (!IsFiniteVector(P) || !IsFiniteVector(V))
			{
				Failure = EFailure::NonFinite;
				return false;
			}
			FTrajectorySample Sample;
			Sample.TimeS = I * Dt;
			Sample.PositionM = P;
			Sample.VelocityMs = V;
			Local.Add(Sample);
		}
		Out = Local;
		return true;
	}

	bool SelectActionLimitedHorizon(const FObservablePhysicsFeatures& Observation,
		const TArray<FAIActionRequest>& Candidates, const FAISelectionConfig& Config,
		FAISelectionResult& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (Candidates.Num() <= 0 || Candidates.Num() > Config.MaxCandidates
			|| Config.MaxCandidates <= 0 || Config.MaxCandidates > 8
			|| Config.MaxHorizonSteps <= 0 || Config.MaxHorizonSteps > 16
			|| !IsNonNegativeFinite(Config.TieTolerance))
		{
			Failure = EFailure::Capacity;
			return false;
		}
		FAISelectionResult Result;
		Result.Evaluations.Reserve(Candidates.Num());
		int32 BestIndex = -1;
		double BestUtility = 0.0;
		for (int32 I = 0; I < Candidates.Num(); ++I)
		{
			const FAIActionEvaluation Eval = EvaluateAction(Observation, Candidates[I]);
			Result.Evaluations.Add(Eval);
			if (!Eval.bAdmissible || !Eval.bUseful)
			{
				continue;
			}
			bool bBetter = false;
			if (BestIndex < 0)
			{
				bBetter = true;
			}
			else if (Eval.Utility > BestUtility + Config.TieTolerance)
			{
				bBetter = true;
			}
			else if (FMath::Abs(Eval.Utility - BestUtility) <= Config.TieTolerance)
			{
				const FAIActionRequest& Cur = Candidates[I];
				const FAIActionRequest& Best = Candidates[BestIndex];
				if (Cur.ActionId < Best.ActionId)
				{
					bBetter = true;
				}
				else if (Cur.ActionId == Best.ActionId
					&& static_cast<uint8>(Cur.Kind) < static_cast<uint8>(Best.Kind))
				{
					bBetter = true;
				}
			}
			if (bBetter)
			{
				BestIndex = I;
				BestUtility = Eval.Utility;
			}
		}
		Result.bFound = BestIndex >= 0;
		Result.SelectedIndex = BestIndex;
		if (BestIndex >= 0)
		{
			Result.SelectedActionId = Candidates[BestIndex].ActionId;
			Result.SelectedKind = Candidates[BestIndex].Kind;
			Result.SelectedUtility = BestUtility;
		}
		Out = Result;
		return true;
	}
}
