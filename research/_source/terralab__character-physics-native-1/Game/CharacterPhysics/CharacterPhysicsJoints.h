#pragma once

#include "CharacterPhysicsTypes.h"

namespace CharacterPhysicsNative
{
	struct FImpedanceGains
	{
		double KpNmPerRad = 0.0;
		double KdNmSPerRad = 0.0;
	};

	/** Impedance-scaled gains: Kp = J*w^2, Kd = 2*zeta*J*w. */
	GAME_API FImpedanceGains ComputeImpedanceGains(double InertiaKgM2, double OmegaN, double Zeta);

	struct FPDJointResult
	{
		double Theta = 0.0;
		double Omega = 0.0;
		double MaxAbsTheta = 0.0;
		double FinalAbsTheta = 0.0;
		double LimitImpulse = 0.0;
		double ActuatorWorkProxyJ = 0.0;
		bool bDiverged = false;
		bool bFinite = true;
	};

	GAME_API FPDJointResult SimulatePDJoint(double Theta0, double ThetaTarget, double InertiaKgM2,
		double Kp, double Kd, double Dt, double Duration, bool bTorqueLimited = false,
		double TorqueMaxNm = 0.0, bool bClampLimit = false, double ClampLimitRad = 0.0);

	struct FPDStabilitySummary
	{
		bool bNominalGridMaxAbsThetaNeverExceedsInitial = false;
		double NominalGridFinalAbsThetaRad = 0.0;
		double NominalGridMaxMassResponseDifferenceRad = 0.0;
		bool bDt025NominalDiverges = false;
		double FixedGainMassResponseSpreadRad = 0.0;
		bool bFixedGainLowMassDt160Unstable = false;
		double ZeroDampingFinalThetaAbsRad = 0.0;
		bool bFinite = true;
	};

	GAME_API bool RunPDStabilityScenario(FPDStabilitySummary& Out, EFailure& Failure);

	// --- Reduced-order authoritative chain (hybrid H core) ---
	struct FReducedLink
	{
		double MassKg = 1.0;
		double LinkLengthM = 0.3;
		double InertiaKgM2 = 0.09;
	};

	struct FReducedJoint
	{
		double Kp = 0.0;
		double Kd = 0.0;
		double TorqueMaxNm = 0.0;         // used when bTorqueLimited
		bool bTorqueLimited = false;
		bool bLimitEnabled = false;
		double LimitMinRad = -Pi;
		double LimitMaxRad = Pi;
	};

	struct FReducedChainSpec
	{
		int32 LinkCount = 0;
		FReducedLink Links[MaxLinks];
		FReducedJoint Joints[MaxLinks];
		double GravityMs2 = G0;
		double GravityTorqueScale = 0.0;  // 0 = generalized planar links without gravity torque
	};

	struct FSubstepPolicy
	{
		double FixedDt = 1.0 / 60.0;      // logical step requested by caller
		double MaxSubstepDt = 1.0 / 240.0;
		int32 MaxSubsteps = 8;
		double MaxGlobalTorqueNm = 220.0; // physical plausibility ceiling (explicit)
	};

	struct FActuatorLedger
	{
		double SignedWorkJ = 0.0;
		double PositiveWorkJ = 0.0;
		double NegativeWorkJ = 0.0;
		double MagnitudeWorkProxyJ = 0.0;
		double LimitImpulseNs = 0.0;
		int32 SaturatedSteps = 0;
		int32 LimitedSteps = 0;
		int32 SubstepsExecuted = 0;
		bool bFinite = true;
	};

	struct FReducedChainState
	{
		double Q[MaxLinks] = {};
		double Omega[MaxLinks] = {};
		double RootZM = 0.0;
		double RootVzMs = 0.0;
		double GroundZM = 0.0;
		double TimeS = 0.0;
	};

	GAME_API bool ComputeSubstepCount(double Dt, const FSubstepPolicy& Policy, int32& OutSubsteps,
		EFailure& Failure);

	/** One bounded logical step: substeps <= MaxSubsteps, torque clamp, joint limits,
	 *  semi-implicit Euler. Rejects (without publishing Out) on invalid input, capacity
	 *  or non-finite/diverged state. Work is recorded in the separate actuator ledger. */
	GAME_API bool StepReducedChain(const FReducedChainSpec& Spec, const double* DesiredQ,
		const FReducedChainState& In, const FSubstepPolicy& Policy, FReducedChainState& Out,
		FActuatorLedger& InOutLedger, EFailure& Failure);
}
