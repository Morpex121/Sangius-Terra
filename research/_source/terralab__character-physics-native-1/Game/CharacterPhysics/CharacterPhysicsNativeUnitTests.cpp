#include "Misc/AutomationTest.h"
#include "CharacterPhysicsTypes.h"
#include "CharacterPhysicsPendulum.h"
#include "CharacterPhysicsJoints.h"
#include "CharacterPhysicsContact.h"
#include "CharacterPhysicsBalance.h"
#include "CharacterPhysicsTransition.h"
#include "CharacterPhysicsAI.h"
#include "CharacterPhysicsAdapters.h"
#include "CharacterPhysicsBenchmark.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitPendulumAnalytic,
	"Game.CharacterPhysics.Native.Unit.PendulumSmallAngleMatchesAnalytic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitPendulumAnalytic::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FPendulumSummary S;
	EFailure F = EFailure::None;
	TestTrue(TEXT("pendulum summary"), RunPendulumScenario(S, F));
	TestTrue(TEXT("small angle matches analytic < 5e-4"), S.MaxAbsThetaErrorLinearRad < 5.e-4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitPendulumEnergy,
	"Game.CharacterPhysics.Native.Unit.PendulumEnergyConserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitPendulumEnergy::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FPendulumSummary S;
	EFailure F = EFailure::None;
	TestTrue(TEXT("pendulum summary"), RunPendulumScenario(S, F));
	TestTrue(TEXT("nonlinear energy conserved < 1e-5"), S.NonlinearEnergyRelativeDrift < 1.e-5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitDoublePendulumTwoFormulations,
	"Game.CharacterPhysics.Native.Unit.DoublePendulumTwoFormulationsAgree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitDoublePendulumTwoFormulations::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FDoublePendulumParams P;
	FDoublePendulumState Y0; Y0.Theta1 = 1.1; Y0.Omega1 = 0.0; Y0.Theta2 = 0.4; Y0.Omega2 = 0.0;
	FDoublePendulumState A = Y0, B = Y0;
	double MaxErr = 0.0;
	for (int32 I = 0; I < 1000; ++I)
	{
		A = DoublePendulumRK4Step(A, P, false, 1.e-3);
		B = DoublePendulumRK4Step(B, P, true, 1.e-3);
		MaxErr = FMath::Max(MaxErr, FMath::Abs(A.Theta1 - B.Theta1));
		MaxErr = FMath::Max(MaxErr, FMath::Abs(A.Omega1 - B.Omega1));
		MaxErr = FMath::Max(MaxErr, FMath::Abs(A.Theta2 - B.Theta2));
		MaxErr = FMath::Max(MaxErr, FMath::Abs(A.Omega2 - B.Omega2));
	}
	TestTrue(TEXT("two formulations agree < 1e-9"), MaxErr < 1.e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitIKReachableClamped,
	"Game.CharacterPhysics.Native.Unit.TwoLinkIKReachableAndClamped",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitIKReachableClamped::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double L1 = 0.4, L2 = 0.35;
	const double Targets[4][2] = {{0.3, 0.2}, {-0.2, 0.4}, {0.6, 0.3}, {0.1, -0.3}};
	for (int32 I = 0; I < 4; ++I)
	{
		const FIK2LinkResult R = AnalyticIK2Link(Targets[I][0], Targets[I][1], L1, L2);
		TestTrue(TEXT("reachable target error < 1e-10"),
			FMath::Abs(R.XEffM - Targets[I][0]) < 1.e-10 && FMath::Abs(R.YEffM - Targets[I][1]) < 1.e-10);
	}
	const FIK2LinkResult Far = AnalyticIK2Link(2.0, 0.0, L1, L2);
	TestTrue(TEXT("far target clamped"), Far.bClamped);
	TestTrue(TEXT("far effective radius"), FMath::Abs(FMath::Sqrt(Far.XEffM * Far.XEffM + Far.YEffM * Far.YEffM) - (L1 + L2)) < 1.e-10);
	const FIK2LinkResult Near = AnalyticIK2Link(0.01, 0.0, L1, L2);
	TestTrue(TEXT("near target clamped"), Near.bClamped);
	TestTrue(TEXT("near effective radius"), FMath::Abs(FMath::Sqrt(Near.XEffM * Near.XEffM + Near.YEffM * Near.YEffM) - FMath::Abs(L1 - L2)) < 1.e-10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitStaticLimbTorque,
	"Game.CharacterPhysics.Native.Unit.StaticLimbGravityTorque",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitStaticLimbTorque::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double M1 = 2.0, M2 = 1.5, L1 = 0.4, L2 = 0.35, T1 = -0.35, T2 = 0.6;
	const FStaticLimbResult R = SimulateStaticLimb(T1, T2, M1, M2, L1, L2, G0, 1.0 / 240.0, 2.0, 0.0, 0.0);
	const FPlanarPoint Tau = StaticLimbTorquesNm(T1, T2, M1, M2, L1, L2, G0);
	TestTrue(TEXT("shoulder torque matches analytic < 1e-6"), FMath::Abs(R.Tau1FinalNm - Tau.X) < 1.e-6);
	TestTrue(TEXT("elbow torque matches analytic < 1e-6"), FMath::Abs(R.Tau2FinalNm - Tau.Y) < 1.e-6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitPDImpedanceMassIndependent,
	"Game.CharacterPhysics.Native.Unit.PDImpedanceScalingMassIndependent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitPDImpedanceMassIndependent::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double L = 0.3, Wn = 20.0, Zeta = 0.7, Dt = 1.0 / 60.0;
	const double Masses[4] = {0.2, 1.0, 5.0, 20.0};
	FPDJointResult Ref;
	bool bHaveRef = false;
	bool bOk = true;
	for (double M : Masses)
	{
		const double J = M * L * L;
		const FImpedanceGains G = ComputeImpedanceGains(J, Wn, Zeta);
		const FPDJointResult R = SimulatePDJoint(0.5, 0.0, J, G.KpNmPerRad, G.KdNmSPerRad, Dt, 2.0);
		bOk = bOk && !R.bDiverged;
		if (!bHaveRef) { Ref = R; bHaveRef = true; }
		else
		{
			bOk = bOk && FMath::Abs(R.Theta - Ref.Theta) < 1.e-9 && FMath::Abs(R.Omega - Ref.Omega) < 1.e-9;
		}
	}
	TestTrue(TEXT("impedance scaled responses equal"), bOk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitPDTooLargeDtUnstable,
	"Game.CharacterPhysics.Native.Unit.PDTooLargeDtUnstable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitPDTooLargeDtUnstable::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double J = 1.0 * 0.3 * 0.3;
	const FPDJointResult R = SimulatePDJoint(0.5, 0.0, J, J * 400.0, 2.0 * 0.7 * J * 20.0, 0.25, 2.0);
	TestTrue(TEXT("dt=0.25 diverges"), R.bDiverged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitImpactLedger,
	"Game.CharacterPhysics.Native.Unit.ImpactMomentumEnergyLedger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitImpactLedger::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double Es[4] = {0.0, 0.2, 0.5, 1.0};
	bool bOk = true;
	for (double E : Es)
	{
		const FCollision1DResult R = SolveCollision1D(70.0, 15.0, 6.0, 0.0, E);
		bOk = bOk && R.MomentumErrorKgMs < 1.e-9 && R.EnergyChangeErrorJ < 1.e-9;
	}
	const FCollision1DResult Eq = SolveCollision1D(70.0, 70.0, 6.0, 0.0, 1.0);
	bOk = bOk && FMath::Abs(Eq.V1After - 0.0) < 1.e-12 && FMath::Abs(Eq.V2After - 6.0) < 1.e-12;
	TestTrue(TEXT("impact ledger invariants"), bOk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitOffcenterImpulse,
	"Game.CharacterPhysics.Native.Unit.OffcenterImpulseMomentumEnergy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitOffcenterImpulse::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FOffcenterImpulseResult R = OffcenterImpulseLedger(70.0, 2.5, 0.6, 0.2, 50.0, 10.0, 1.2, -0.4, 0.5);
	TestTrue(TEXT("linear momentum error < 1e-9"), R.LinearMomentumErrorKgMs < 1.e-9);
	TestTrue(TEXT("angular momentum error < 1e-9"), R.AngularMomentumErrorKgM2S < 1.e-9);
	TestTrue(TEXT("energy ledger error < 1e-9"), R.EnergyLedgerErrorJ < 1.e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitTransitionVelocityJump,
	"Game.CharacterPhysics.Native.Unit.TransitionVelocityJump",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitTransitionVelocityJump::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FForwardHandoffResult Good = TransitionHandoff(70.0, 0.37, 1.0 / 240.0, 0.1, false);
	const FForwardHandoffResult Naive = TransitionHandoff(70.0, 0.37, 1.0 / 240.0, 0.1, true);
	const FForwardHandoffResult BadPose = TransitionHandoff(70.0, 0.37, 1.0 / 240.0, 0.1, false, 0.1);
	TestTrue(TEXT("good velocity jump < 1e-9"), Good.VelocityJumpMs < 1.e-9);
	TestTrue(TEXT("naive velocity jump > 1"), Naive.VelocityJumpMs > 1.0);
	TestTrue(TEXT("bad pose detected"), BadPose.bMutationPositionJumpDetected);
	const FReverseHandoffResult Rev = ReverseTransitionHandoff(70.0, 0.25, 1.0, 0.25, 0.4);
	TestTrue(TEXT("reverse visual jump < 1e-9"), Rev.VisualPositionJumpM < 1.e-9);
	TestTrue(TEXT("reverse authority momentum change < 1e-9"), Rev.AuthoritativeMomentumChangeKgMs < 1.e-9);
	const FReverseHandoffResult BadRevPose = ReverseTransitionHandoff(70.0, 0.25, 1.0, 0.4, 0.4, 0.1, 1.0 / 240.0, 0.0, true);
	const FReverseHandoffResult BadRevImp = ReverseTransitionHandoff(70.0, 0.25, 1.0, 0.25, 0.4, 0.1, 1.0 / 240.0, 5.0, false);
	TestTrue(TEXT("bad reverse pose detected"), BadRevPose.bMutationJumpDetected);
	TestTrue(TEXT("bad reverse impulse detected"), BadRevImp.bMutationImpulseDetected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitMissingDashKinematicPush,
	"Game.CharacterPhysics.Native.Unit.MissingDashSourceAndKinematicPushMutations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitMissingDashKinematicPush::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FDashWithoutSourceResult M10 = DashWithoutSourceLedger();
	const FKinematicPushResult Kin = SimulateKinematicPush(20.0);
	TestTrue(TEXT("dash without source detected"), M10.MomentumLedgerError > 1.e-9);
	TestTrue(TEXT("kinematic push ledger error > 1"), Kin.MomentumLedgerError > 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitLocalGravityDashLedger,
	"Game.CharacterPhysics.Native.Unit.LocalGravityAndDashLedger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitLocalGravityDashLedger::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FUniformGravityResult Ug = VerletUniformGravity(70.0, G0, 1.e-3, 2.0, 0.0, 0.0);
	const FTwoBodyGravityResult Tb = VerletTwoBodyGravity(70.0, 50.0, 10.0, 1.e-3, 2.0);
	const FDashLedgerResult Dash = DashDoubleJumpLedger();
	TestTrue(TEXT("uniform gravity momentum error < 1e-6"), Ug.MomentumErrorKgMs < 1.e-6);
	TestTrue(TEXT("uniform gravity energy rel < 1e-6"), Ug.EnergyRelativeError < 1.e-6);
	TestTrue(TEXT("two body com drift < 1e-9"), Tb.ComMomentumDriftKgMs < 1.e-9);
	TestTrue(TEXT("relative accel error < 1e-12"), Tb.RelativeAccelError < 1.e-12);
	TestTrue(TEXT("2 dashes and 2 air jumps"), Dash.DashesAllowed == 2 && Dash.AirJumpsAllowed == 2);
	TestTrue(TEXT("third refused count 2"), Dash.ThirdRefusedCount == 2);
	TestTrue(TEXT("dash momentum error 0"), Dash.DashMomentumErrorKgMs <= 1.e-12);
	TestTrue(TEXT("no stamina resource"), !Dash.bStaminaResourcePresent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitContactRestStable,
	"Game.CharacterPhysics.Native.Unit.ContactRestIsStable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitContactRestStable::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double Dts[3] = {1.0 / 60.0, 1.0 / 120.0, 1.0 / 240.0};
	bool bOk = true;
	for (double Dt : Dts)
	{
		const FContact1DResult C = SimulateContact1D(10.0, G0, 0.5, Dt, 3.0);
		bOk = bOk && C.MaxPenetrationM <= 1.e-9 && C.RestingNormalRelativeError < 1.e-6 && C.RestingSpeedRmsMs < 1.e-9;
	}
	TestTrue(TEXT("contact rest stable for dt grid"), bOk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitSweptCCDVsNaive,
	"Game.CharacterPhysics.Native.Unit.SweptCCDVsNaiveTunneling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitSweptCCDVsNaive::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	TArray<double> Speeds;
	for (int32 I = 0; I < 40; ++I) { Speeds.Add(1.0 + 2.5 * I); }
	const FTunnelingResult R = TunnelingRun(Speeds);
	TestTrue(TEXT("swept missed 0"), R.SweptMissed == 0);
	TestTrue(TEXT("naive missed >= 10"), R.NaiveMissed >= 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitJointLimitClamp,
	"Game.CharacterPhysics.Native.Unit.JointLimitClampsNegativeDoesNot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitJointLimitClamp::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FPDJointResult Lim = SimulatePDJoint(0.0, 2.0, 2.0, 400.0, 20.0, 1.0 / 240.0, 2.0, false, 0.0, true, Pi / 2.0);
	const FPDJointResult Mut = SimulatePDJoint(0.0, 2.0, 2.0, 400.0, 20.0, 1.0 / 240.0, 2.0, false, 0.0, false, Pi / 2.0);
	TestTrue(TEXT("clamped <= pi/2 + 1e-9"), Lim.MaxAbsTheta <= Pi / 2.0 + 1.e-9);
	TestTrue(TEXT("limit impulse positive"), Lim.LimitImpulse > 0.0);
	TestTrue(TEXT("mutation violates limit"), Mut.MaxAbsTheta > Pi / 2.0 + 1.e-3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitBalanceRecovery,
	"Game.CharacterPhysics.Native.Unit.BalanceRecoversNegativePassiveFalls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitBalanceRecovery::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double M = 75.0, H = 0.95, I = M * H * H;
	const FBalanceResult Active = SimulateBalance(M, H, G0, 25.0 * I, 9.0 * I, 300.0, 20.0, 1.0 / 240.0, 4.0);
	const FBalanceResult Passive = SimulateBalance(M, H, G0, 25.0 * I, 9.0 * I, 300.0, 20.0, 1.0 / 240.0, 4.0, true);
	TestTrue(TEXT("active final theta < 0.01"), Active.FinalAbsTheta < 0.01);
	TestTrue(TEXT("passive final theta > 0.5"), Passive.FinalAbsTheta > 0.5);
	TestTrue(TEXT("active min N >= 0"), Active.MinNormalForceN >= 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysUnitWallRecovery,
	"Game.CharacterPhysics.Native.Unit.WallRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysUnitWallRecovery::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FWallRunResult Wall = WallRun();
	TestTrue(TEXT("wall max penetration <= 1e-4"), Wall.MaxPenetrationM <= 1.e-4);
	TestTrue(TEXT("wall contact normal positive"), Wall.bContactNormalPositive);
	TestTrue(TEXT("wall contact threshold ok"), Wall.bContactThresholdOk);
	TestTrue(TEXT("wall friction ratio <= 0.9"), Wall.FrictionRatioMax <= 0.9);
	TestTrue(TEXT("wall height gain >= 0.2"), Wall.HeightGainM >= 0.2);
	TestTrue(TEXT("preprojection violation < 1e-3"), Wall.PreProjectionViolationM < 1.e-3);
	const double Thetas[3] = {1.2, 1.4, Pi / 2.0};
	bool bOk = true;
	for (double Th0 : Thetas)
	{
		const FRecoveryResult R = RecoveryRun(Th0, 0.0);
		bOk = bOk && R.bReachedStanding && R.MaxPenetrationM == 0.0;
		const FRecoveryResult P = RecoveryRun(Th0, 0.0, 1.0 / 240.0, 3.5, true);
		bOk = bOk && P.bStaysLying;
	}
	TestTrue(TEXT("recovery active stands and passive stays lying"), bOk);
	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
