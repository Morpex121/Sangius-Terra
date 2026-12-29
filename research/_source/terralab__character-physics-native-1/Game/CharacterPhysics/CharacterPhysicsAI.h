#pragma once

#include "CharacterPhysicsTypes.h"

namespace CharacterPhysicsNative
{
	namespace AbilityBits
	{
		constexpr uint32 Move = 1u << 0;
		constexpr uint32 Jump = 1u << 1;
		constexpr uint32 Dash = 1u << 2;
		constexpr uint32 DoubleJump = 1u << 3;
		constexpr uint32 Grapple = 1u << 4;
		constexpr uint32 Attack = 1u << 5;
		constexpr uint32 Recover = 1u << 6;
		constexpr uint32 Block = 1u << 7;
		constexpr uint32 Teleport = 1u << 8;
	}

	enum class EPhysicsActionKind : uint8
	{
		Move,
		Jump,
		Dash,
		DoubleJump,
		Grapple,
		Attack,
		Recover,
		Block,
		Teleport
	};

	GAME_API uint32 RequiredAbilityBit(EPhysicsActionKind Kind);

	/** Strictly observable physics features for an action decision. There is no
	 *  actor role/faction field: the same rules apply to every actor (player, AI, Reaper).
	 *  Unknown data is represented by its explicit b*Known/b*Observed flags and must not be read. */
	struct FObservablePhysicsFeatures
	{
		bool bDead = false;
		bool bGrounded = false;
		FVector3d GroundNormal = FVector3d(0.0, 0.0, 1.0);
		double SupportMarginM = 0.0;
		double BalanceAngleRad = 0.0;
		FVector3d SelfVelocityMs = FVector3d::ZeroVector;
		uint32 AvailableAbilitiesMask = 0;

		bool bTargetObserved = false;
		double TargetDistanceM = 0.0;
		FVector3d TargetVelocityMs = FVector3d::ZeroVector;
		FVector3d TargetPositionM = FVector3d::ZeroVector;

		bool bFieldDangerKnown = false;
		FVector3d LocalFieldAccelMs2 = FVector3d::ZeroVector;
		double FieldMagnitudeMs2 = 0.0;

		bool bActionInProgress = false;
		bool bObservedActionCompleted = false;
		double ActionTimeRemainingS = 0.0;
		bool bRecovering = false;
		bool bJointLimitSaturated = false;
		bool bHasRecentImpact = false;
		FVector3d RecentImpactImpulseNs = FVector3d::ZeroVector;
		FVector3d RecentImpactPointM = FVector3d::ZeroVector;
		bool bEnergySourceRecent = false;
	};

	struct FAIActionRequest
	{
		int32 ActionId = 0;
		EPhysicsActionKind Kind = EPhysicsActionKind::Move;
		FVector3d Direction = FVector3d::ZeroVector;
		double RequestedImpulseNs = 0.0;
		double DurationS = 0.0;
	};

	struct FAIActionEvaluation
	{
		bool bAdmissible = false;
		bool bUseful = false;
		double Utility = 0.0;
		FString Reason;
	};

	constexpr double AIBalanceDangerRad = 0.35;
	constexpr double AIAttackReachM = 2.0;
	constexpr double AIFieldDangerMs2 = 15.0;

	GAME_API FAIActionEvaluation EvaluateAction(const FObservablePhysicsFeatures& Observation,
		const FAIActionRequest& Request);

	struct FTrajectorySample
	{
		double TimeS = 0.0;
		FVector3d PositionM = FVector3d::ZeroVector;
		FVector3d VelocityMs = FVector3d::ZeroVector;
	};

	GAME_API bool ForecastShortTrajectory(const FVector3d& StartPositionM,
		const FVector3d& StartVelocityMs, const FVector3d& LocalGravityMs2, double Dt,
		int32 Steps, TArray<FTrajectorySample>& Out, EFailure& Failure);

	struct FAISelectionConfig
	{
		int32 MaxHorizonSteps = 4;
		int32 MaxCandidates = 8;
		double TieTolerance = 1.e-9;
	};

	struct FAISelectionResult
	{
		bool bFound = false;
		int32 SelectedIndex = -1;
		int32 SelectedActionId = 0;
		EPhysicsActionKind SelectedKind = EPhysicsActionKind::Move;
		double SelectedUtility = 0.0;
		TArray<FAIActionEvaluation> Evaluations;
	};

	/** Test-only bounded action selection. Never called by production behavior; deterministic
	 *  tie-break by lowest ActionId, then action kind, then candidate index. */
	GAME_API bool SelectActionLimitedHorizon(const FObservablePhysicsFeatures& Observation,
		const TArray<FAIActionRequest>& Candidates, const FAISelectionConfig& Config,
		FAISelectionResult& Out, EFailure& Failure);
}
