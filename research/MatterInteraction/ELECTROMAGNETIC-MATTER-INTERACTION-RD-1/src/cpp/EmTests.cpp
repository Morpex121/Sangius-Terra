// Standalone C++17 golden tests for the candidate EM module.
// BUILD=NOT_RUN / TEST_EXECUTION_CPP=NOT_RUN in this package (compilers are forbidden here).
// Future run command (after Codex review):
//   cl /nologo /std:c++17 /EHsc /I src\cpp src\cpp\EmTests.cpp && EmTests.exe
//   (independent golden constants from tests/fixtures/golden.json)

#include "EmTypes.h"
#include "EmLayeredConduction.h"
#include "EmChargeThermalTransaction.h"
#include "EmBorisPusher.h"
#include "EmInduction.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace EmRd1;

static int GFailures = 0;
#define CHECK(COND, NAME) do { if (!(COND)) { ++GFailures; std::printf("FAIL %s\n", NAME); } \
                               else { std::printf("PASS %s\n", NAME); } } while (0)

static void TestLayered()
{
    const double sigma[3] = {5.8e7, 1.0e6, 1.0e-2};
    const double len[3] = {0.25, 0.5, 0.25};
    const double A = 1.0e-2;
    FLayeredConductionInput In{sigma, len, 3, A, 1.0, 0.0, 0.0};
    FLayeredConductionResult R;
    const FStatus St = SolveLayeredConduction1D(In, R);
    const double IExpected = 1.0 / (0.25 / (5.8e7 * A) + 0.5 / (1.0e6 * A) + 0.25 / (1.0e-2 * A));
    CHECK(St.Ok(), "layered_status_ok");
    CHECK(std::fabs(R.TotalCurrentA - IExpected) / IExpected < 1e-10, "layered_current_golden");
    CHECK(R.ScaledKirchhoffResidual < 1e-8, "layered_kirchhoff");
    // negative sigma rejected without mutating output
    const double badSigma[3] = {-1.0, 1.0, 1.0};
    FLayeredConductionInput Bad{sigma, len, 3, A, 1.0, 0.0, 0.0};
    Bad.SigmaSm = badSigma;
    FLayeredConductionResult Keep = R;
    const FStatus StBad = SolveLayeredConduction1D(Bad, R);
    CHECK(StBad.Code == EStatus::InvalidSigma, "layered_rejects_negative_sigma");
    CHECK(R.NodePotentialV == Keep.NodePotentialV && R.TotalCurrentA == Keep.TotalCurrentA, "layered_reject_no_mutation");
}

static void TestTransaction()
{
    FThermalState S;
    S.bHasMeltPlateau = true;
    S.TMeltingK = 600.0;
    S.LatentFusionJPerKg = 2.0e5;
    FJouleEvent E;
    E.Key = {1, 1, 1};
    E.CurrentGeneration = 1;
    E.EnergyJ = 4.0;
    const FThermalState Before = S;
    FTransactionPlan Plan = PlanJouleDeposit(S, E);
    CHECK(Plan.Status == ETransactionStatus::Planned && S.TotalEnthalpyJ() == Before.TotalEnthalpyJ(), "plan_no_mutation");
    CHECK(CommitPlan(Plan, S) == EStatus::Ok && std::fabs(S.TotalEnthalpyJ() - 4.0) < 1e-12, "commit_enthalpy");
    const double Ledger = S.LedgerJouleJ;
    const std::uint32_t Gen = S.Generation;
    const FTransactionPlan Dup = PlanJouleDeposit(S, E);
    CHECK(Dup.Status == ETransactionStatus::Duplicate && S.LedgerJouleJ == Ledger && S.Generation == Gen, "duplicate_rejected_unchanged");
    FJouleEvent Stale = E;
    Stale.Key = {1, 0, 2};
    Stale.CurrentGeneration = 0;
    const FTransactionPlan StalePlan = PlanJouleDeposit(S, Stale);
    CHECK(StalePlan.Status == ETransactionStatus::Rejected && StalePlan.Error == EStatus::StaleGeneration, "stale_rejected");
    // NaN energy rejected
    FJouleEvent Nan = E; Nan.Key = {2, 1, 3}; Nan.EnergyJ = std::nan("");
    const FTransactionPlan NanPlan = PlanJouleDeposit(S, Nan);
    CHECK(NanPlan.Status == ETransactionStatus::Rejected && NanPlan.Error == EStatus::NonFinite, "nan_rejected");
}

static void TestBoris()
{
    FBorisState S;
    S.VelocityMPerS = {1.0, 0.0, 0.0};
    const double dt = 1e-2;
    double K0 = 0.0;
    BorisKineticEnergyJ(S, 1.0, K0);
    double MaxDrift = 0.0;
    for (int i = 0; i < 1000; ++i)
    {
        const EStatus St = BorisPush(S, 1.0, 1.0, {0.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, dt);
        if (!St.Ok()) { CHECK(false, "boris_status"); return; }
        double K = 0.0;
        BorisKineticEnergyJ(S, 1.0, K);
        MaxDrift = std::fmax(MaxDrift, std::fabs(K - K0) / K0);
    }
    CHECK(MaxDrift < 1e-10, "boris_energy_conservation");
    const double CX = S.PositionM.X, CY = S.PositionM.Y - (-1.0);
    const double Rad = std::sqrt(CX * CX + CY * CY);
    CHECK(std::fabs(Rad - 1.0) < 1e-2, "boris_gyroradius_golden");
    FBorisState Bad = S; Bad.VelocityMPerS.X = std::nan("");
    const FBorisState Snapshot = Bad;
    const EStatus StBad = BorisPush(Bad, 1.0, 1.0, {0, 0, 0}, {0, 0, 1}, dt);
    CHECK(StBad == EStatus::NonFinite && std::isnan(Bad.PositionM.X) == std::isnan(Snapshot.PositionM.X), "boris_nan_rejected");
    CHECK(BorisPush(Bad, 1.0, 1.0, {0, 0, 0}, {0, 0, 1}, 0.0) == EStatus::InvalidDt, "boris_dt_rejected");
}

static void TestInduction()
{
    FRLState S;
    const double R = 2.0, L = 1.0, Emf = 0.5, dt = 1e-3;
    double MaxErr = 0.0, HeatTotal = 0.0, Heat = 0.0;
    for (int k = 0; k < 3000; ++k)
    {
        if (AdvanceRLBackwardEuler(S, R, L, Emf, dt, Heat) != EStatus::Ok) { CHECK(false, "rl_status"); return; }
        HeatTotal += Heat;
        const double T = (k + 1) * dt;
        const double IEx = (Emf / R) * (1.0 - std::exp(-R * T / L));
        MaxErr = std::fmax(MaxErr, std::fabs(S.CurrentA - IEx));
    }
    CHECK(MaxErr <= 5e-3, "rl_analytic_error");
    FDiffusionInput In;
    In.SigmaSPerM = 1.0e6;
    In.LengthM = 10.0 * std::sqrt(2.0 / (kMu0 * 1.0e6) / In.OmegaRadPerS);
    In.Cells = 200;
    In.Steps = 400;
    In.DtS = (2.0 * kPi / In.OmegaRadPerS) / 400.0;
    double Err = 0.0;
    const EStatus StD = RunMagneticDiffusion1D(In, Err);
    CHECK(StD.Ok() && Err <= 5e-3, "diffusion_1d_analytic");
}

int main()
{
    TestLayered();
    TestTransaction();
    TestBoris();
    TestInduction();
    std::printf(GFailures == 0 ? "ALL PASS\n" : "FAILURES=%d\n", GFailures);
    return GFailures == 0 ? 0 : 1;
}
