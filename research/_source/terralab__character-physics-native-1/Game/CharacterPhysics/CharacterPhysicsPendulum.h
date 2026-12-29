#pragma once

#include "CharacterPhysicsTypes.h"

namespace CharacterPhysicsNative
{
	struct FPendulumState
	{
		double Theta = 0.0;
		double Omega = 0.0;
	};

	struct FPendulumSummary
	{
		double MaxAbsThetaErrorLinearRad = 0.0;
		double PeriodRelError = 0.0;
		double NonlinearEnergyRelativeDrift = 0.0;
		double NonlinearStateErrorHighResRad = 0.0;
		double PeriodMeasuredS = 0.0;
		double PeriodAnalyticS = 0.0;
		double E0J = 0.0;
		bool bFinite = true;
	};

	struct FDoublePendulumState
	{
		double Theta1 = 0.0;
		double Omega1 = 0.0;
		double Theta2 = 0.0;
		double Omega2 = 0.0;
	};

	struct FDoublePendulumParams
	{
		double M1 = 1.2;
		double M2 = 0.8;
		double L1 = 0.45;
		double L2 = 0.35;
		double G = G0;
	};

	struct FDoublePendulumDeriv
	{
		double DTheta1 = 0.0;
		double DOmega1 = 0.0;
		double DTheta2 = 0.0;
		double DOmega2 = 0.0;
	};

	struct FDoublePendulumSummary
	{
		double StateErrorClosedVsLagrangianRad = 0.0;
		double StateErrorVsHighResRad = 0.0;
		double EnergyRelativeDrift = 0.0;
		bool bFinite = true;
	};

	struct FStaticLimbResult
	{
		double Theta1 = 0.0;
		double Theta2 = 0.0;
		double Omega1 = 0.0;
		double Omega2 = 0.0;
		double MaxAngleErrorRad = 0.0;
		double Tau1FinalNm = 0.0;
		double Tau2FinalNm = 0.0;
		bool bFinite = true;
	};

	struct FIK2LinkResult
	{
		bool bReachable = false;
		bool bClamped = false;
		bool bSingular = false;
		double REffM = 0.0;
		double Theta1Rad = 0.0;
		double Theta2Rad = 0.0;
		double XEffM = 0.0;
		double YEffM = 0.0;
	};

	struct FTwoLinkSummary
	{
		double StateErrorClosedVsLagrangianRad = 0.0;
		double StateErrorVsHighResRad = 0.0;
		double EnergyRelativeDrift = 0.0;
		double StaticHoldTorqueErrorShoulderNm = 0.0;
		double StaticHoldTorqueErrorElbowNm = 0.0;
		double StaticHoldAngleErrorRad = 0.0;
		double IKReachableMaxPositionErrorM = 0.0;
		double IKUnreachableClampedResidualErrorM = 0.0;
		bool bIKSingularFlagged = false;
		bool bFinite = true;
	};

	GAME_API FPendulumState RK4StepPendulum(const FPendulumState& In, double Length, double G, double Dt);
	GAME_API double PendulumEnergyJ(const FPendulumState& State, double MassKg, double Length, double G = G0);
	GAME_API FPendulumState SimulatePendulumScalar(double Theta0, double Omega0, double Length,
		double G, double Dt, double Duration);
	GAME_API bool RunPendulumScenario(FPendulumSummary& Out, EFailure& Failure);

	GAME_API FDoublePendulumDeriv DoublePendulumRhsClosed(const FDoublePendulumState& Y,
		const FDoublePendulumParams& P);
	GAME_API FDoublePendulumDeriv DoublePendulumRhsLagrangian(const FDoublePendulumState& Y,
		const FDoublePendulumParams& P);
	GAME_API FDoublePendulumState DoublePendulumRK4Step(const FDoublePendulumState& Y,
		const FDoublePendulumParams& P, bool bUseLagrangian, double Dt);
	GAME_API double DoublePendulumEnergyJ(const FDoublePendulumState& Y, const FDoublePendulumParams& P);
	GAME_API FPlanarPoint DoublePendulumTipM(const FDoublePendulumState& Y, double L1, double L2);
	GAME_API FDoublePendulumState SimulateDoublePendulum(const FDoublePendulumState& Y0,
		const FDoublePendulumParams& P, bool bUseLagrangian, double Dt, double Duration);
	GAME_API bool RunDoublePendulumScenario(FDoublePendulumSummary& Out, EFailure& Failure);

	GAME_API FPlanarPoint StaticLimbTorquesNm(double Theta1, double Theta2, double M1, double M2,
		double L1, double L2, double G = G0);
	GAME_API FStaticLimbResult SimulateStaticLimb(double Theta1Des, double Theta2Des, double M1,
		double M2, double L1, double L2, double G, double Dt, double Duration,
		double InitialOffset1, double InitialOffset2);

	GAME_API FIK2LinkResult AnalyticIK2Link(double X, double Y, double L1, double L2,
		double ElbowSign = 1.0);
	GAME_API bool RunTwoLinkScenario(FTwoLinkSummary& Out, EFailure& Failure);
}
