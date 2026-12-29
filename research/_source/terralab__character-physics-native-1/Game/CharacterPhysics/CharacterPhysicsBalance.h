#pragma once

#include "CharacterPhysicsTypes.h"

namespace CharacterPhysicsNative
{
	struct FBalanceResult
	{
		double Theta = 0.0;
		double Omega = 0.0;
		double MaxAbsTheta = 0.0;
		double ComExcursionM = 0.0;
		double MinNormalForceN = 0.0;
		double MaxFrictionRatio = 0.0;
		double FinalAbsTheta = 0.0;
		bool bFinite = true;
	};

	GAME_API FBalanceResult SimulateBalance(double MassKg, double ComHeightM, double G,
		double Kp, double Kd, double TauMaxNm, double PushImpulseNs, double Dt,
		double Duration, bool bPassive = false);

	struct FKinematicPushResult
	{
		double PrescribedDeltaP = 0.0;
		double ExpectedImpulse = 0.0;
		double MomentumLedgerError = 0.0;
	};

	GAME_API FKinematicPushResult SimulateKinematicPush(double PushImpulse,
		double MassKg = 75.0, double Dt = 1.0 / 240.0, double Duration = 0.5);

	struct FWallRunResult
	{
		double MaxPenetrationM = 0.0;
		double PreProjectionViolationM = 0.0;
		double ContactNormalMinN = 0.0;
		double FrictionRatioMax = 0.0;
		double HeightGainM = 0.0;
		double FinalY = 0.0;
		double DetachPenetrationM = 0.0;
		double FrictionForceNeededN = 0.0;
		bool bContactNormalPositive = false;
		bool bContactThresholdOk = false;
		bool bFinite = true;
	};

	GAME_API FWallRunResult WallRun(double Dt = 1.0 / 240.0);

	struct FKinematicWallResult
	{
		double RequiredForceN = 0.0;
		double ContactForceN = 0.0;
		double MeasuredAccelerationMs2 = 0.0;
		double LedgerErrorN = 0.0;
	};

	GAME_API FKinematicWallResult WallKinematicLedgerCheck(double MassKg = 75.0,
		double UpAccelMs2 = 2.0, double G = G0, double Dt = 1.0 / 240.0, double Duration = 0.5);

	struct FRecoveryResult
	{
		double FinalZ = 0.0;
		double FinalAbsTheta = 0.0;
		double FinalVz = 0.0;
		double FinalOmega = 0.0;
		double MaxPenetrationM = 0.0;
		double SolverPreprojectionViolationM = 0.0;
		double ActuatorWorkProxyJ = 0.0;
		bool bReachedStanding = false;
		bool bStaysLying = false;
		bool bFinite = true;
	};

	GAME_API FRecoveryResult RecoveryRun(double Theta0, double Omega0,
		double Dt = 1.0 / 240.0, double Duration = 3.5, bool bPassive = false);

	struct FUpDirectionResult
	{
		bool bHasGravity = false;
		FVector3d Up = FVector3d(0.0, 0.0, 1.0);
	};

	/** Arbitrary local gravity: up = normalize(-g). At zero g the fallback up is kept
	 *  stably (no invented gravity); invalid fallback fails closed via Out.Up = Zero. */
	GAME_API bool ResolveUpDirection(const FVector3d& LocalGravityMs2,
		const FVector3d& FallbackUp, FVector3d& OutUp, bool& bOutHasGravity, EFailure& Failure);

	struct FRecoveryProjectionResult
	{
		double MaxPenetrationM = 0.0;
		double LastCorrectionM = 0.0;
		double LastNormalImpulseNs = 0.0;
		int32 ProjectionCount = 0;
	};

	/** Explicit bounded ground projection: z >= zMin, non-negative normal impulse,
	 *  reject (fail-closed, no partial write) when penetration exceeds MaxCorrectionM. */
	GAME_API bool ProjectGroundContact(double ZMin, double MassKg, double Dt, double MaxCorrectionM,
		double& InOutZ, double& InOutVz, FRecoveryProjectionResult& InOutDiag, EFailure& Failure);
}
