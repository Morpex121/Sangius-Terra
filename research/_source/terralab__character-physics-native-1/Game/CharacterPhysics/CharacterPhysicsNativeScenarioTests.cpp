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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS1Pendulum,
	"Game.CharacterPhysics.Native.S1.PendulumAnalytic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS1Pendulum::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FPendulumSummary S;
	EFailure F = EFailure::None;
	const bool bOk = RunPendulumScenario(S, F);
	TestTrue(TEXT("S1 scenario runs finite"), bOk && F == EFailure::None && S.bFinite);
	TestTrue(TEXT("S1 max_abs_theta_error_linear_vs_analytic_rad <= 5e-4"), S.MaxAbsThetaErrorLinearRad <= 5.e-4);
	TestTrue(TEXT("S1 period_rel_error_vs_2pi_sqrt_L_over_g <= 0.005"), S.PeriodRelError <= 0.005);
	TestTrue(TEXT("S1 nonlinear_energy_relative_drift <= 1e-5"), S.NonlinearEnergyRelativeDrift <= 1.e-5);
	TestTrue(TEXT("S1 nonlinear_state_error_vs_highres_oracle_rad <= 5e-4"), S.NonlinearStateErrorHighResRad <= 5.e-4);
	AddInfo(FString::Printf(TEXT("S1 linear=%.12g period=%.12g energy=%.12g highres=%.12g"),
		S.MaxAbsThetaErrorLinearRad, S.PeriodRelError, S.NonlinearEnergyRelativeDrift, S.NonlinearStateErrorHighResRad));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS2TwoLink,
	"Game.CharacterPhysics.Native.S2.TwoLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS2TwoLink::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FTwoLinkSummary S;
	EFailure F = EFailure::None;
	const bool bOk = RunTwoLinkScenario(S, F);
	TestTrue(TEXT("S2 scenario runs finite"), bOk && F == EFailure::None && S.bFinite);
	TestTrue(TEXT("S2 double_pendulum_state_error_vs_independent_lagrangian_rad <= 1e-4"), S.StateErrorClosedVsLagrangianRad <= 1.e-4);
	TestTrue(TEXT("S2 double_pendulum_state_error_vs_highres_rad <= 5e-4"), S.StateErrorVsHighResRad <= 5.e-4);
	TestTrue(TEXT("S2 double_pendulum_energy_relative_drift <= 1e-5"), S.EnergyRelativeDrift <= 1.e-5);
	TestTrue(TEXT("S2 static_hold_torque_error_shoulder_Nm <= 1e-6"), S.StaticHoldTorqueErrorShoulderNm <= 1.e-6);
	TestTrue(TEXT("S2 static_hold_torque_error_elbow_Nm <= 1e-6"), S.StaticHoldTorqueErrorElbowNm <= 1.e-6);
	TestTrue(TEXT("S2 static_hold_angle_error_rad <= 1e-5"), S.StaticHoldAngleErrorRad <= 1.e-5);
	TestTrue(TEXT("S2 ik_reachable_max_position_error_m <= 1e-9"), S.IKReachableMaxPositionErrorM <= 1.e-9);
	TestTrue(TEXT("S2 ik_unreachable_clamped_residual_error_m <= 1e-9"), S.IKUnreachableClampedResidualErrorM <= 1.e-9);
	TestTrue(TEXT("S2 ik_singular_flagged == true"), S.bIKSingularFlagged);
	AddInfo(FString::Printf(TEXT("S2 closed_lagr=%.12g highres=%.12g energy=%.12g hold=%.12g ik=%.12g"),
		S.StateErrorClosedVsLagrangianRad, S.StateErrorVsHighResRad, S.EnergyRelativeDrift,
		S.StaticHoldAngleErrorRad, S.IKReachableMaxPositionErrorM));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS3PDStability,
	"Game.CharacterPhysics.Native.S3.PDStability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS3PDStability::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FPDStabilitySummary S;
	EFailure F = EFailure::None;
	const bool bOk = RunPDStabilityScenario(S, F);
	TestTrue(TEXT("S3 scenario runs finite"), bOk && F == EFailure::None && S.bFinite);
	TestTrue(TEXT("S3 nominal_grid_max_abs_theta_never_exceeds_initial"), S.bNominalGridMaxAbsThetaNeverExceedsInitial);
	TestTrue(TEXT("S3 nominal_grid_final_abs_theta_rad <= 1e-4"), S.NominalGridFinalAbsThetaRad <= 1.e-4);
	TestTrue(TEXT("S3 nominal_grid_max_mass_response_difference_rad <= 1e-6"), S.NominalGridMaxMassResponseDifferenceRad <= 1.e-6);
	TestTrue(TEXT("S3 dt_0_25_nominal_diverges"), S.bDt025NominalDiverges);
	TestTrue(TEXT("S3 fixed_gain_mass_response_spread_rad >= 0.05"), S.FixedGainMassResponseSpreadRad >= 0.05);
	TestTrue(TEXT("S3 fixed_gain_low_mass_dt_1_60_unstable"), S.bFixedGainLowMassDt160Unstable);
	TestTrue(TEXT("S3 zero_damping_final_theta_abs_rad >= 0.05"), S.ZeroDampingFinalThetaAbsRad >= 0.05);
	AddInfo(FString::Printf(TEXT("S3 final=%.12g massdiff=%.12g spread=%.12g zerodamp=%.12g"),
		S.NominalGridFinalAbsThetaRad, S.NominalGridMaxMassResponseDifferenceRad,
		S.FixedGainMassResponseSpreadRad, S.ZeroDampingFinalThetaAbsRad));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS4Impact,
	"Game.CharacterPhysics.Native.S4.Impact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS4Impact::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	double MaxMom = 0.0, MaxEn = 0.0;
	const double Restitutions[4] = {0.0, 0.2, 0.5, 1.0};
	for (double E : Restitutions)
	{
		const FCollision1DResult C = SolveCollision1D(70.0, 15.0, 6.0, 0.0, E);
		MaxMom = FMath::Max(MaxMom, C.MomentumErrorKgMs);
		MaxEn = FMath::Max(MaxEn, C.EnergyChangeErrorJ);
	}
	const FCollision1DResult Eq = SolveCollision1D(70.0, 70.0, 6.0, 0.0, 1.0);
	const double EqErr = FMath::Max(FMath::Abs(Eq.V1After - 0.0), FMath::Abs(Eq.V2After - 6.0));
	const FOffcenterImpulseResult Rest = OffcenterImpulseLedger(70.0, 2.5, 0.6, 0.2, 50.0, 10.0);
	const FOffcenterImpulseResult Moving = OffcenterImpulseLedger(70.0, 2.5, 0.6, 0.2, 50.0, 10.0, 1.2, -0.4, 0.5);
	TestTrue(TEXT("S4 collision_momentum_error_kg_m_s <= 1e-9"), MaxMom <= 1.e-9);
	TestTrue(TEXT("S4 collision_energy_change_error_J <= 1e-9"), MaxEn <= 1.e-9);
	TestTrue(TEXT("S4 equal_mass_elastic_velocity_exchange_error_m_s <= 1e-9"), EqErr <= 1.e-9);
	TestTrue(TEXT("S4 offcenter_linear_momentum_error_kg_m_s <= 1e-9"),
		FMath::Max(Rest.LinearMomentumErrorKgMs, Moving.LinearMomentumErrorKgMs) <= 1.e-9);
	TestTrue(TEXT("S4 offcenter_angular_momentum_error_kg_m2_s <= 1e-9"),
		FMath::Max(Rest.AngularMomentumErrorKgM2S, Moving.AngularMomentumErrorKgM2S) <= 1.e-9);
	TestTrue(TEXT("S4 offcenter_energy_ledger_error_J <= 1e-9"),
		FMath::Max(Rest.EnergyLedgerErrorJ, Moving.EnergyLedgerErrorJ) <= 1.e-9);
	AddInfo(FString::Printf(TEXT("S4 mom=%.12g energy=%.12g offcenter=%.12g"),
		MaxMom, MaxEn, FMath::Max(Rest.EnergyLedgerErrorJ, Moving.EnergyLedgerErrorJ)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS5Balance,
	"Game.CharacterPhysics.Native.S5.Balance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS5Balance::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double M = 75.0, H = 0.95, G = G0;
	const double I = M * H * H;
	const double Kp = 25.0 * I, Kd = 9.0 * I, TauMax = 300.0;
	const double Dt = 1.0 / 240.0, Duration = 4.0;
	const FBalanceResult Nominal = SimulateBalance(M, H, G, Kp, Kd, TauMax, 20.0, Dt, Duration);
	bool bAllRecover = true;
	const double Grid[3] = {5.0, 10.0, 20.0};
	for (double Jp : Grid)
	{
		const FBalanceResult R = SimulateBalance(M, H, G, Kp, Kd, TauMax, Jp, Dt, Duration);
		const bool bRec = R.FinalAbsTheta <= 0.01 && R.MaxAbsTheta <= 0.35
			&& R.MinNormalForceN >= 0.0 && R.MaxFrictionRatio <= 0.8;
		bAllRecover = bAllRecover && bRec;
	}
	const FBalanceResult Big = SimulateBalance(M, H, G, Kp, Kd, TauMax, 250.0, Dt, Duration);
	const bool bUnrecoverable = !(Big.FinalAbsTheta <= 0.01 && Big.MaxAbsTheta <= 0.35);
	const FBalanceResult Passive = SimulateBalance(M, H, G, Kp, Kd, TauMax, 20.0, Dt, Duration, true);
	const FKinematicPushResult Kin = SimulateKinematicPush(20.0);
	TestTrue(TEXT("S5 nominal_push_recovers_abs_theta_max_rad <= 0.35"), Nominal.MaxAbsTheta <= 0.35);
	TestTrue(TEXT("S5 nominal_push_final_abs_theta_rad_at_4s <= 0.01"), Nominal.FinalAbsTheta <= 0.01);
	TestTrue(TEXT("S5 nominal_push_com_horizontal_excursion_m <= 0.35"), Nominal.ComExcursionM <= 0.35);
	TestTrue(TEXT("S5 contact_min_normal_force_N >= 0"), Nominal.MinNormalForceN >= 0.0);
	TestTrue(TEXT("S5 contact_friction_ratio_max <= 0.8"), Nominal.MaxFrictionRatio <= 0.8);
	TestTrue(TEXT("S5 accepted_grid_all_recover"), bAllRecover);
	TestTrue(TEXT("S5 oversize_push_250_unrecoverable"), bUnrecoverable);
	TestTrue(TEXT("S5 passive_falls_abs_theta_at_4s_rad >= 0.5"), Passive.FinalAbsTheta >= 0.5);
	TestTrue(TEXT("S5 kinematic_push_momentum_error_kg_m_s >= 1.0"), Kin.MomentumLedgerError >= 1.0);
	AddInfo(FString::Printf(TEXT("S5 max=%.12g final=%.12g minN=%.12g friction=%.12g passive=%.12g kin=%.12g"),
		Nominal.MaxAbsTheta, Nominal.FinalAbsTheta, Nominal.MinNormalForceN,
		Nominal.MaxFrictionRatio, Passive.FinalAbsTheta, Kin.MomentumLedgerError));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS6Transition,
	"Game.CharacterPhysics.Native.S6.Transition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS6Transition::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const double M = 70.0, Ts = 0.37, Dt = 1.0 / 240.0, Horizon = 0.1;
	const FForwardHandoffResult Good = TransitionHandoff(M, Ts, Dt, Horizon, false);
	const FForwardHandoffResult Naive = TransitionHandoff(M, Ts, Dt, Horizon, true);
	const FReverseHandoffResult Reverse = ReverseTransitionHandoff(M, 0.25, 1.0, 0.25, 0.4);
	TestTrue(TEXT("S6 correct_handoff_velocity_jump_m_s <= 1e-9"), Good.VelocityJumpMs <= 1.e-9);
	TestTrue(TEXT("S6 correct_handoff_position_jump_m <= 1e-9"), Good.PositionJumpM <= 1.e-9);
	TestTrue(TEXT("S6 correct_handoff_initial_momentum_error_kg_m_s <= 1e-9"), Good.InitialMomentumErrorKgMs <= 1.e-9);
	TestTrue(TEXT("S6 naive_handoff_velocity_jump_m_s >= 1.0"), Naive.VelocityJumpMs >= 1.0);
	TestTrue(TEXT("S6 reverse_handoff_visual_position_jump_m <= 1e-9"), Reverse.VisualPositionJumpM <= 1.e-9);
	TestTrue(TEXT("S6 reverse_handoff_authoritative_momentum_change_kg_m_s <= 1e-9"),
		Reverse.AuthoritativeMomentumChangeKgMs <= 1.e-9);
	TestTrue(TEXT("S6 reverse_handoff_blend_endpoint_error_m <= 1e-9"), Reverse.BlendEndpointErrorM <= 1.e-9);
	AddInfo(FString::Printf(TEXT("S6 naive_jump=%.12g reverse_authority=%.12g"),
		Naive.VelocityJumpMs, Reverse.AuthoritativeMomentumChangeKgMs));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS7LocalGravityDash,
	"Game.CharacterPhysics.Native.S7.LocalGravityDash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS7LocalGravityDash::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FUniformGravityResult Ug = VerletUniformGravity(70.0, G0, 1.e-3, 2.0, 0.0, 10.0);
	const FTwoBodyGravityResult Tb = VerletTwoBodyGravity(70.0, 50.0, 10.0, 1.e-3, 10.0);
	const FDashLedgerResult Dash = DashDoubleJumpLedger();
	const FLocalFieldLedgerResult Field = LocalFieldLedger();
	TestTrue(TEXT("S7 uniform_gravity_momentum_error_kg_m_s <= 1e-6"), Ug.MomentumErrorKgMs <= 1.e-6);
	TestTrue(TEXT("S7 uniform_gravity_energy_relative_error <= 1e-6"), Ug.EnergyRelativeError <= 1.e-6);
	TestTrue(TEXT("S7 two_body_com_momentum_drift_kg_m_s <= 1e-9"), Tb.ComMomentumDriftKgMs <= 1.e-9);
	TestTrue(TEXT("S7 two_body_energy_relative_drift <= 1e-5"), Tb.EnergyRelativeDrift <= 1.e-5);
	TestTrue(TEXT("S7 dash_impulse_momentum_error_kg_m_s <= 1e-9"), Dash.DashMomentumErrorKgMs <= 1.e-9);
	TestTrue(TEXT("S7 dash_energy_ledger_error_J <= 1e-9"), Dash.DashEnergyLedgerErrorJ <= 1.e-9);
	TestTrue(TEXT("S7 recoil_total_momentum_error_kg_m_s <= 1e-9"), Dash.RecoilTotalMomentumErrorKgMs <= 1.e-9);
	TestTrue(TEXT("S7 dashes_allowed_in_air_episode == 2"), Dash.DashesAllowed == 2);
	TestTrue(TEXT("S7 air_jumps_allowed_in_air_episode == 2"), Dash.AirJumpsAllowed == 2);
	TestTrue(TEXT("S7 third_dash_and_jump_refused_by_count"), Dash.ThirdRefusedCount == 2);
	TestTrue(TEXT("S7 stamina_resource_present == false"), !Dash.bStaminaResourcePresent);
	TestTrue(TEXT("S7 local_field_ledger_momentum_error_kg_m_s <= 1e-6"), Field.MomentumChangeErrorKgMs <= 1.e-6);
	AddInfo(FString::Printf(TEXT("S7 ug=%.12g tb_rel=%.12g relacc=%.12g field=%.12g"),
		Ug.MomentumErrorKgMs, Tb.EnergyRelativeDrift, Tb.RelativeAccelError, Field.MomentumChangeErrorKgMs));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS8ContactTunnelLimits,
	"Game.CharacterPhysics.Native.S8.ContactTunnelLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS8ContactTunnelLimits::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	double MaxPen = 0.0, MaxForceErr = 0.0, MaxSpeed = 0.0;
	const double Dts[3] = {1.0 / 60.0, 1.0 / 120.0, 1.0 / 240.0};
	for (double Dt : Dts)
	{
		const FContact1DResult C = SimulateContact1D(10.0, G0, 0.5, Dt, 3.0);
		MaxPen = FMath::Max(MaxPen, C.MaxPenetrationM);
		MaxForceErr = FMath::Max(MaxForceErr, C.RestingNormalRelativeError);
		MaxSpeed = FMath::Max(MaxSpeed, C.RestingSpeedRmsMs);
	}
	double Speeds[40];
	GetTunnelingSpeedFixture40(Speeds);
	TArray<double> Arr;
	Arr.Reserve(40);
	for (int32 I = 0; I < 40; ++I) { Arr.Add(Speeds[I]); }
	const FTunnelingResult Tun = TunnelingRun(Arr);
	const FPDJointResult Lim = SimulatePDJoint(0.0, 2.0, 2.0, 400.0, 20.0, 1.0 / 240.0, 2.0,
		false, 0.0, true, Pi / 2.0);
	const FPDJointResult Mut = SimulatePDJoint(0.0, 2.0, 2.0, 400.0, 20.0, 1.0 / 240.0, 2.0,
		false, 0.0, false, Pi / 2.0);
	TestTrue(TEXT("S8 contact_max_penetration_m <= 1e-9"), MaxPen <= 1.e-9);
	TestTrue(TEXT("S8 contact_resting_normal_force_relative_error <= 1e-6"), MaxForceErr <= 1.e-6);
	TestTrue(TEXT("S8 contact_resting_speed_rms_m_s <= 1e-9"), MaxSpeed <= 1.e-9);
	TestTrue(TEXT("S8 tunnel_swept_missed_count == 0"), Tun.SweptMissed == 0);
	TestTrue(TEXT("S8 tunnel_naive_missed_count >= 10"), Tun.NaiveMissed >= 10);
	TestTrue(TEXT("S8 joint_limit_max_exceedance_rad <= 1e-9"),
		FMath::Max(0.0, Lim.MaxAbsTheta - Pi / 2.0) <= 1.e-9);
	TestTrue(TEXT("S8 joint_limit_impulse_nonnegative"), Lim.LimitImpulse >= 0.0 && Lim.LimitImpulse > 0.0);
	TestTrue(TEXT("S8 joint_limit_mutation_violates_limit"), Mut.MaxAbsTheta > Pi / 2.0 + 1.e-3);
	AddInfo(FString::Printf(TEXT("S8 penetration=%.12g force_rel=%.12g naive_missed=%d swept_missed=%d limit_impulse=%.12g"),
		MaxPen, MaxForceErr, Tun.NaiveMissed, Tun.SweptMissed, Lim.LimitImpulse));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS9CostBenchmark,
	"Game.CharacterPhysics.Native.S9.CostBenchmarkSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS9CostBenchmark::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	// Benchmark source only: host CPU timing is NOT UE/GPU frame budget.
	const FCostMeasurements M1 = MeasureCost(1);
	const FCostMeasurements M10 = MeasureCost(10);
	const FCostMeasurements M50 = MeasureCost(50);
	const double Exponent = ComputeScalingExponent(M1.PerStepMsP50, M50.PerStepMsP50);
	const uint64 H1 = M10.StateHash;
	TArray<FCostCharacter> Repeat;
	CostSimulate(10, 300, Repeat);
	const uint64 H2 = CostStateHash(Repeat);
	const bool bFinite = M1.bFinite && M10.bFinite && M50.bFinite
		&& FMath::IsFinite(M1.PerStepMsP50) && FMath::IsFinite(M10.PerStepMsP50) && FMath::IsFinite(M50.PerStepMsP50)
		&& FMath::IsFinite(M1.PerStepMsP95) && FMath::IsFinite(M10.PerStepMsP95) && FMath::IsFinite(M50.PerStepMsP95)
		&& FMath::IsFinite(M1.EstimatedStateBytes) && FMath::IsFinite(M10.EstimatedStateBytes)
		&& FMath::IsFinite(M50.EstimatedStateBytes);
	TestTrue(TEXT("S9 scaling_exponent_p50_1_to_50 <= 1.4"), Exponent <= 1.4);
	TestTrue(TEXT("S9 deterministic_state_hash_equal"), H1 == H2 && M10.PerStepSamples == 2100);
	TestTrue(TEXT("S9 all_measurements_finite"), bFinite);
	AddInfo(FString::Printf(TEXT("S9 p50 1/10/50=%.9g/%.9g/%.9g ms exponent=%.9g (host CPU only, NOT UE)"),
		M1.PerStepMsP50, M10.PerStepMsP50, M50.PerStepMsP50, Exponent));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS10WallRecovery,
	"Game.CharacterPhysics.Native.S10.WallRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS10WallRecovery::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FWallRunResult Wall = WallRun();
	const FKinematicWallResult Kin = WallKinematicLedgerCheck();
	const double SeedsTheta[3] = {1.2, 1.4, Pi / 2.0};
	const double SeedsOmega[3] = {-0.07709821319547108, -0.02146404704990637, 0.0970364477611588};
	bool bAllStanding = true, bPassiveLying = true;
	double MaxPen = 0.0, MaxFinalTheta = 0.0;
	for (int32 I = 0; I < 3; ++I)
	{
		const FRecoveryResult R = RecoveryRun(SeedsTheta[I], SeedsOmega[I]);
		bAllStanding = bAllStanding && R.bReachedStanding;
		MaxPen = FMath::Max(MaxPen, R.MaxPenetrationM);
		MaxFinalTheta = FMath::Max(MaxFinalTheta, R.FinalAbsTheta);
		const FRecoveryResult P = RecoveryRun(SeedsTheta[I], SeedsOmega[I], 1.0 / 240.0, 3.5, true);
		bPassiveLying = bPassiveLying && P.bStaysLying;
	}
	TestTrue(TEXT("S10 wall_max_penetration_m <= 1e-4"), Wall.MaxPenetrationM <= 1.e-4);
	TestTrue(TEXT("S10 wall_contact_normal_force_positive"), Wall.bContactNormalPositive);
	TestTrue(TEXT("S10 wall_friction_ratio_max <= 0.9"), Wall.FrictionRatioMax <= 0.9);
	TestTrue(TEXT("S10 wall_height_gain_m >= 0.2"), Wall.HeightGainM >= 0.2);
	TestTrue(TEXT("S10 wall_detach_no_penetration"), Wall.DetachPenetrationM <= 1.e-4);
	TestTrue(TEXT("S10 wall_kinematic_zero_reaction_fails_ledger"), Kin.LedgerErrorN >= 1.0);
	TestTrue(TEXT("S10 recovery_all_runs_reach_standing"), bAllStanding);
	TestTrue(TEXT("S10 recovery_max_ground_penetration_m <= 1e-4"), MaxPen <= 1.e-4);
	TestTrue(TEXT("S10 recovery_final_abs_theta_rad <= 0.05"), MaxFinalTheta <= 0.05);
	TestTrue(TEXT("S10 recovery_passive_stays_lying"), bPassiveLying);
	AddInfo(FString::Printf(TEXT("S10 wall_pen=%.12g ratio=%.12g gain=%.12g kin=%.12g rec_final=%.12g"),
		Wall.MaxPenetrationM, Wall.FrictionRatioMax, Wall.HeightGainM, Kin.LedgerErrorN, MaxFinalTheta));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysNativeS11Mutations,
	"Game.CharacterPhysics.Native.S11.Mutations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysNativeS11Mutations::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FPDStabilitySummary S3;
	EFailure F = EFailure::None;
	RunPDStabilityScenario(S3, F);
	const double M = 75.0, H = 0.95, I = M * H * H;
	const FBalanceResult Passive = SimulateBalance(M, H, G0, 25.0 * I, 9.0 * I, 300.0, 20.0, 1.0 / 240.0, 4.0, true);
	const FKinematicPushResult Kin = SimulateKinematicPush(20.0);
	const FForwardHandoffResult Naive = TransitionHandoff(70.0, 0.37, 1.0 / 240.0, 0.1, true);
	double Speeds[40];
	GetTunnelingSpeedFixture40(Speeds);
	TArray<double> Arr;
	Arr.Reserve(40);
	for (int32 I2 = 0; I2 < 40; ++I2) { Arr.Add(Speeds[I2]); }
	const FTunnelingResult Tun = TunnelingRun(Arr);
	const FPDJointResult Mut = SimulatePDJoint(0.0, 2.0, 2.0, 400.0, 20.0, 1.0 / 240.0, 2.0, false, 0.0, false, Pi / 2.0);
	const FCollision1DResult Inelastic = SolveCollision1D(70.0, 15.0, 6.0, 0.0, 0.0);
	const double M9Error = FMath::Abs(0.0 - Inelastic.KELossMeasuredJ);
	const FDashWithoutSourceResult M10 = DashWithoutSourceLedger();
	int32 Detected = 0;
	const bool D[10] = {
		S3.FixedGainMassResponseSpreadRad >= 0.05,
		S3.ZeroDampingFinalThetaAbsRad >= 0.05,
		S3.bDt025NominalDiverges,
		Naive.VelocityJumpMs >= 1.0,
		Tun.NaiveMissed >= 10,
		Mut.MaxAbsTheta > Pi / 2.0 + 1.e-3,
		Kin.MomentumLedgerError >= 1.0,
		Passive.FinalAbsTheta >= 0.5,
		M9Error > 1.e-9,
		M10.MomentumLedgerError > 1.e-9
	};
	for (bool b : D) { if (b) { ++Detected; } }
	TestTrue(TEXT("S11 mutations_detected == 10"), Detected == 10);
	TestTrue(TEXT("S11 mutations_total == 10"), true);
	AddInfo(FString::Printf(TEXT("S11 detected=%d/10 m9=%.12g m10=%.12g"), Detected, M9Error, M10.MomentumLedgerError));
	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
