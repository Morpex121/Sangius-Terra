#include "spf/Induction.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;
int GPassed = 0;
int GFailed = 0;

bool Near(double A, double B, double Tol = 1e-10) { return std::abs(A - B) <= Tol; }

void Check(bool bCondition, const char* Name)
{
    if (bCondition)
    {
        ++GPassed;
        std::cout << "PASS " << Name << "\n";
    }
    else
    {
        ++GFailed;
        std::cout << "FAIL " << Name << "\n";
    }
}

InductionProtocol ScalarProtocol(double L, double R, double I0, int Steps, double Dt)
{
    InductionProtocol P;
    P.Steps = Steps;
    P.DtS = Dt;
    P.T0S = 0.0;
    P.L0 = {{L}};
    P.DLdt = {{0.0}};
    P.Rdiag = {R};
    P.I0 = {I0};
    P.Vconst = {0.0};
    P.Lambda0 = {0.0};
    P.LambdaRate = {0.0};
    P.LambdaAmp = {0.0};
    P.LambdaPhase = {0.0};
    P.LambdaMode = EInductionLambdaMode::Constant;
    P.LambdaOrigin = EInductionLambdaOrigin::ExternalTimeField;
    return P;
}
} // namespace

int main()
{
    EmStatus St;
    double Emf = 0, Vopen = 0;
    Check(OpenCircuitEmf(2.0, Emf, Vopen, St) && Near(Emf, -2.0) && Near(Vopen, 2.0),
        "E1_faraday_open_emf_sign_ramp");
    Check(OpenCircuitEmf(0.0, Emf, Vopen, St) && Near(Emf, 0.0) && Near(Vopen, 0.0),
        "E1_constant_flux_zero_emf");
    Check(OpenCircuitEmf(-3.0, Emf, Vopen, St) && Near(Emf, 3.0) && Near(Vopen, -3.0),
        "E1_orientation_sign_flip");

    // RL step: L=1, R=1, V=10, T=1; i=10*(1-exp(-1)).
    InductionProtocol Step = ScalarProtocol(1.0, 1.0, 0.0, 100, 0.01);
    Step.Vconst = {10.0};
    InductionResult R;
    Check(SimulateInduction(Step, R, St) && R.bOk &&
        Near(R.FinalCurrentA[0], 10.0 * (1.0 - std::exp(-1.0)), 1e-4) &&
        Near(R.EnergyResidualJ, 0.0, 1e-9) && R.MaxSolverResidual <= 1e-11,
        "E1_RL_step_vs_analytic");
    // RL decay: L=2,R=1,i0=1,T=1; i=exp(-0.5).
    InductionProtocol Decay = ScalarProtocol(2.0, 1.0, 1.0, 100, 0.01);
    Check(SimulateInduction(Decay, R, St) && R.bOk &&
        Near(R.FinalCurrentA[0], std::exp(-0.5), 1e-5) &&
        Near(R.DeltaWmagJ + R.QJouleTotalJ, 0.0, 1e-9) &&
        Near(R.WPortSourceTotalJ, 0.0, 1e-12) && R.QJouleTotalJ > 0.0,
        "E1_decay_loss_magnetic_equals_heat");
    // Lossless constant current.
    InductionProtocol Lossless = ScalarProtocol(3.0, 0.0, 2.0, 20, 0.01);
    Check(SimulateInduction(Lossless, R, St) && R.bOk && R.bLosslessR0 &&
        Near(R.FinalCurrentA[0], 2.0, 1e-12) && Near(R.QJouleTotalJ, 0.0, 1e-15) &&
        Near(R.DeltaWmagJ, 0.0, 1e-12) && Near(R.WPortSourceTotalJ, 0.0, 1e-12),
        "E1_lossless_R0_no_fictitious_dissipation");
    // External time flux ramp: L=1,R=0,i0=0,lambda_rate=2,dt=0.1,10 steps -> i=-2.
    InductionProtocol Ramp = ScalarProtocol(1.0, 0.0, 0.0, 10, 0.1);
    Ramp.LambdaMode = EInductionLambdaMode::Ramp;
    Ramp.LambdaRate = {2.0};
    Check(SimulateInduction(Ramp, R, St) && R.bOk &&
        Near(R.FinalCurrentA[0], -2.0, 1e-10) && Near(R.WExtFieldSourceIntoTotalJ, 2.0, 1e-9) &&
        Near(R.DeltaWmagJ, 2.0, 1e-9) && Near(R.QJouleTotalJ, 0.0, 1e-15) &&
        Near(R.WMechOutByFieldTotalJ, 0.0, 1e-12),
        "E1_external_time_flux_ramp_energy");
    // Prescribed motion flux ramp: mechanical work carries energy (external input +2).
    InductionProtocol MotionRamp = Ramp;
    MotionRamp.LambdaOrigin = EInductionLambdaOrigin::PrescribedMotion;
    Check(SimulateInduction(MotionRamp, R, St) && R.bOk &&
        Near(R.WExtFieldSourceIntoTotalJ, 0.0, 1e-12) &&
        Near(R.WMechOutByFieldTotalJ, -2.0, 1e-9) &&
        Near(R.ExternalMechanicalInputTotalJ, 2.0, 1e-9) &&
        Near(R.EnergyResidualJ, 0.0, 1e-9),
        "E1_prescribed_motion_motional_emf_energy");
    // Variable L lossless: L0=2,dLdt=1,R=0,i0=1,T=1 => L=3,i=2/3.
    InductionProtocol VarL = ScalarProtocol(2.0, 0.0, 1.0, 100, 0.01);
    VarL.DLdt = {{1.0}};
    Check(SimulateInduction(VarL, R, St) && R.bOk &&
        Near(R.FinalCurrentA[0], 2.0 / 3.0, 1e-10) &&
        Near(R.DeltaWmagJ, 2.0 / 3.0 - 1.0, 1e-9) &&
        Near(R.WMechOutByFieldTotalJ, 1.0 / 3.0, 1e-9) &&
        Near(R.ExternalMechanicalInputTotalJ, -1.0 / 3.0, 1e-9) &&
        Near(R.EnergyResidualJ, 0.0, 1e-9),
        "E1_variable_L_lossless_motional_energy");

    // Coupled coils symmetric modal decay: L=[[2,1],[1,2]], R=[1,1].
    InductionProtocol Common;
    Common.Steps = 1000; Common.DtS = 0.001; Common.T0S = 0.0;
    Common.L0 = {{2.0, 1.0}, {1.0, 2.0}}; Common.DLdt = {{0.0, 0.0}, {0.0, 0.0}};
    Common.Rdiag = {1.0, 1.0}; Common.I0 = {1.0, 1.0};
    Common.Vconst = {0.0, 0.0}; Common.Lambda0 = {0.0, 0.0};
    Common.LambdaRate = {0.0, 0.0}; Common.LambdaAmp = {0.0, 0.0}; Common.LambdaPhase = {0.0, 0.0};
    Common.LambdaMode = EInductionLambdaMode::Constant;
    Check(SimulateInduction(Common, R, St) && R.bOk &&
        Near(R.FinalCurrentA[0], std::exp(-1.0 / 3.0), 1e-5) &&
        Near(R.FinalCurrentA[1], std::exp(-1.0 / 3.0), 1e-5) &&
        Near(R.EnergyResidualJ, 0.0, 1e-9),
        "E1_coupled_common_mode_analytic");
    InductionProtocol Diff = Common;
    Diff.I0 = {1.0, -1.0};
    Check(SimulateInduction(Diff, R, St) && R.bOk &&
        Near(R.FinalCurrentA[0], std::exp(-1.0), 1e-5) &&
        Near(R.FinalCurrentA[1], -std::exp(-1.0), 1e-5),
        "E1_coupled_differential_mode_analytic");
    InductionProtocol Perm = Common;
    Perm.L0 = {{2.0, 1.0}, {1.0, 2.0}};
    Perm.I0 = {1.0, 1.0};
    Check(SimulateInduction(Perm, R, St) && R.bOk && Near(R.FinalCurrentA[0], R.FinalCurrentA[1], 1e-12),
        "E1_coupled_reciprocity_permutation");

    // Matrix validation.
    InductionMatrixInfo Info;
    Check(ValidateInductanceMatrix({{2.0, 0.5}, {0.5, 1.0}}, Info, St) && St.bOk &&
        Info.MinEigenvalue > 0.0 && Info.ConditionNumber > 1.0,
        "E1_matrix_spd_accepted_full_eigen");
    Check(!ValidateInductanceMatrix({{1.0, 2.0}, {2.0, 1.0}}, Info, St) &&
        St.Code == "REFUSED_INDEFINITE_INDUCTANCE", "E1_matrix_indefinite_refused");
    Check(!ValidateInductanceMatrix({{1.0, 0.5}, {0.4, 1.0}}, Info, St) &&
        St.Code == "REFUSED_NONSYMMETRIC_INDUCTANCE", "E1_matrix_nonsymmetric_refused");
    Check(!ValidateInductanceMatrix({{1.0, 1.0}, {1.0, 1.0}}, Info, St) &&
        St.Code == "REFUSED_SINGULAR_INDUCTANCE", "E1_matrix_singular_refused");
    Check(!ValidateInductanceMatrix({{1.0, 1.0 - 5.0e-11}, {1.0 - 5.0e-11, 1.0}}, Info, St) &&
        St.Code == "REFUSED_NEAR_SINGULAR_INDUCTANCE", "E1_matrix_near_singular_refused");
    Check(!ValidateInductanceMatrix({{1.0, 0.0}, {0.0, 5.0e-10}}, Info, St) &&
        St.Code == "REFUSED_ILL_CONDITIONED_INDUCTANCE", "E1_matrix_ill_conditioned_refused");
    std::vector<std::vector<double>> PairwiseIndef = {{1.0, 0.9, 0.9}, {0.9, 1.0, -0.9}, {0.9, -0.9, 1.0}};
    Check(!ValidateInductanceMatrix(PairwiseIndef, Info, St) &&
        St.Code == "REFUSED_INDEFINITE_INDUCTANCE", "E1_full_eigen_not_pairwise_only");
    InductionProtocol BadL = ScalarProtocol(1.0, 1.0, 0.0, 1, 0.1);
    BadL.L0 = {{std::numeric_limits<double>::quiet_NaN()}};
    Check(!SimulateInduction(BadL, R, St) && St.Code == "REFUSED_NONFINITE", "E1_nonfinite_L_refused");
    InductionProtocol BadR = ScalarProtocol(1.0, -1.0, 0.0, 1, 0.1);
    Check(!SimulateInduction(BadR, R, St) && St.Code == "REFUSED_NEGATIVE_RESISTANCE", "E1_negative_R_refused");
    InductionProtocol BadDt = ScalarProtocol(1.0, 1.0, 0.0, 1, 0.0);
    Check(!SimulateInduction(BadDt, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "E1_invalid_dt_refused");
    InductionProtocol Budget = ScalarProtocol(1.0, 1.0, 0.0, kInductionMaxSteps + 1, 0.1);
    Check(!SimulateInduction(Budget, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED", "E1_budget_refused");
    InductionProtocol Overflow = ScalarProtocol(1.0e-8, 0.0, 0.0, 1, 1.0e3);
    Overflow.Vconst = {1.0e9};
    Check(!SimulateInduction(Overflow, R, St) && St.Code == "REFUSED_OVERFLOW", "E1_overflow_refused");

    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
