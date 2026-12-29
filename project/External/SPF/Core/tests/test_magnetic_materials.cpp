#include "spf/MagneticMaterials.h"
#include "spf/ThermalSnapshot.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;
int GPassed = 0, GFailed = 0;
bool Near(double A, double B, double Tol = 1e-8) { return std::abs(A - B) <= Tol; }
void Check(bool b, const char* Name)
{
    if (b) { ++GPassed; std::cout << "PASS " << Name << "\n"; }
    else { ++GFailed; std::cout << "FAIL " << Name << "\n"; }
}
MagMaterialProtocol Base(EMagMaterialOp Op, EMagMaterialModel M)
{
    MagMaterialProtocol P;
    P.Operation = Op; P.Model = M;
    P.NDemag = 1.0 / 3.0; P.VolumeM3 = 2e-4; P.TemperatureK = 300.0; P.TempMinK = 280.0; P.TempMaxK = 400.0;
    return P;
}
} // namespace

int main()
{
    EmStatus St;
    MagMaterialResult R;
    // linear reversible point analytic with demag feedback
    {
        MagMaterialProtocol P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Linear);
        P.Chi = 20.0; P.History = {1e4};
        const double Mexp = 20.0 * 1e4 / (1.0 + P.NDemag * 20.0);
        const double Hint = 1e4 - P.NDemag * Mexp;
        Check(SimulateMagneticMaterial(P, R, St) && R.bOk &&
            Near(R.FinalM, Mexp, 1e-7) && Near(R.FinalHInt, Hint, 1e-7) &&
            Near(R.FinalB, kMagMatMu0 * (Hint + Mexp), 1e-12) &&
            Near(R.FinalTotalStoredEnergyJ, 0.5 * kMagMatMu0 * 1e4 * Mexp * P.VolumeM3, 1e-10) &&
            Near(R.EnergyResidualJ, 0.0, 1e-12) && R.QDissTotalJ == 0.0,
            "MM_linear_point_demag_analytic_energy");
        P.NDemag = 0.0;
        Check(SimulateMagneticMaterial(P, R, St) && R.bOk && Near(R.FinalM, 20.0 * 1e4, 1e-6) &&
            Near(R.FinalHInt, 1e4, 1e-9), "MM_linear_N0_analytic");
    }
    // tanh low-field linear limit, saturation monotone
    {
        MagMaterialProtocol P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Tanh);
        P.Ms = 1.2e6; P.Hs = 5e4; P.NDemag = 0.0; P.History = {10.0};
        Check(SimulateMagneticMaterial(P, R, St) && R.bOk &&
            Near(R.FinalM, P.Ms * std::tanh(10.0 / P.Hs), 1e-8) &&
            Near(R.FinalM / 10.0, P.Ms / P.Hs, 1e-3), "MM_tanh_lowfield_linear_limit");
        P.History = {1e6}; MagMaterialResult Rhi;
        Check(SimulateMagneticMaterial(P, Rhi, St) && Rhi.bOk && Rhi.FinalM > 0.999 * P.Ms && Rhi.FinalM < P.Ms + 1e-3,
            "MM_tanh_M_saturates_near_Ms");
        P.History = {1e8}; MagMaterialResult Rvhi;
        Check(SimulateMagneticMaterial(P, Rvhi, St) && Rvhi.bOk && Rvhi.FinalM < P.Ms + 1e-3 &&
            Rvhi.FinalB > 10.0 * Rhi.FinalB, "MM_tanh_B_grows_while_M_saturates");
        P.History = {-1e4, 1e4, 0.0};
        Check(SimulateMagneticMaterial(P, R, St) && R.bOk && Near(R.EnergyResidualJ, 0.0, 1e-10) &&
            Near(R.QDissTotalJ, 0.0, 1e-15), "MM_tanh_history_energy_no_loss");
    }
    // hysteresis closed cycle, state returns, Q=W, Hint dB = Q
    MagMaterialProtocol HP = Base(EMagMaterialOp::HystHistory, EMagMaterialModel::Play);
    HP.Weights = {0.5, 1.0}; HP.Thresholds = {2e3, 5e3};
    HP.History = {0.0, 2e4, -2e4, 2e4};
    MagMaterialResult H;
    Check(SimulateMagneticMaterial(HP, H, St) && H.bOk && H.QDissTotalJ > 0.0 &&
        std::abs(H.FinalM) > 1.0 && H.CompensationJ == 0.0,
        "MM_hysteresis_major_loop_dissipates");
    const auto& S1 = H.Steps[1]; const auto& S3 = H.Steps[3];
    double stateDiff = 0.0;
    for (std::size_t I = 0; I < S1.PlayStatesAfter.size(); ++I)
        stateDiff = std::max(stateDiff, std::abs(S1.PlayStatesAfter[I] - S3.PlayStatesAfter[I]));
    double qCycle = 0.0, wCycle = 0.0, hdbCycle = 0.0;
    for (int I = 2; I <= 3; ++I) { qCycle += H.Steps[I].QDissJ; wCycle += H.Steps[I].WSourceJ; hdbCycle += H.Steps[I].IntegralHintDBJ; }
    Check(stateDiff <= 1e-9 && Near(wCycle, qCycle, 1e-9) && Near(hdbCycle, qCycle, 1e-9) &&
        Near(H.Steps[3].TotalStoredEnergyJ - H.Steps[1].TotalStoredEnergyJ, 0.0, 1e-9),
        "MM_hysteresis_closed_cycle_stored_dissipation_HintdB");
    // zero-loss limit matches linear reversible
    {
        MagMaterialProtocol P0 = HP; P0.Weights = {5.0, 15.0}; P0.Thresholds = {0.0, 0.0};
        P0.History = {0.0, 1e4, -1e4, 1e4};
        MagMaterialProtocol PL = Base(EMagMaterialOp::RevHistory, EMagMaterialModel::Linear);
        PL.Chi = 20.0; PL.History = P0.History;
        MagMaterialResult R0, RL;
        Check(SimulateMagneticMaterial(P0, R0, St) && SimulateMagneticMaterial(PL, RL, St) && R0.bOk && RL.bOk &&
            R0.QDissTotalJ == 0.0 && Near(R0.FinalM, RL.FinalM, 1e-6) &&
            Near(R0.FinalB, RL.FinalB, 1e-9) && Near(R0.WSourceTotalJ, RL.WSourceTotalJ, 1e-8),
            "MM_hysteresis_zero_threshold_limit_matches_linear");
    }
    // partition/substep consistency for monotone segment
    {
        MagMaterialProtocol A = HP; A.History = {0.0, 2e4, -2e4};
        MagMaterialProtocol B = HP; B.History = {0.0, 1e4, 2e4, 0.5e4, -1e4, -2e4};
        MagMaterialResult RA, RB;
        Check(SimulateMagneticMaterial(A, RA, St) && SimulateMagneticMaterial(B, RB, St) && RA.bOk && RB.bOk &&
            Near(RA.FinalM, RB.FinalM, 1e-6) && Near(RA.QDissTotalJ, RB.QDissTotalJ, 1e-9) &&
            Near(RA.WSourceTotalJ, RB.WSourceTotalJ, 1e-9) && Near(RA.EnergyResidualJ, 0.0, 1e-10) &&
            Near(RB.EnergyResidualJ, 0.0, 1e-10),
            "MM_hysteresis_partition_substep_consistency");
    }
    // remanence/coercivity supported (single stop)
    {
        MagMaterialProtocol P = Base(EMagMaterialOp::HystHistory, EMagMaterialModel::Play);
        P.Weights = {1.0}; P.Thresholds = {1e3}; P.History = {0.0, 1e4, 0.0};
        MagMaterialResult RR;
        Check(SimulateMagneticMaterial(P, RR, St) && RR.bOk && RR.FinalM > 0.0,
            "MM_hysteresis_remanence_supported_after_removal");
    }
    // N invalid, etc
    {
        MagMaterialProtocol P = HP; P.NDemag = 1.2;
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_N_INVALID", "MM_refuse_invalid_N");
        P = HP; P.VolumeM3 = -1.0;
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_VOLUME_INVALID", "MM_refuse_invalid_volume");
        P = HP; P.TemperatureK = 500.0;
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_TEMPERATURE_OUT_OF_RANGE", "MM_refuse_temperature_out_of_range");
        P = HP; P.Operation = EMagMaterialOp::TempDependence;
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_TEMPERATURE_DEPENDENCE_NOT_MODELED", "MM_refuse_temperature_dependence");
        P = HP; P.Operation = EMagMaterialOp::Catalog;
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_CATALOG_MAGNETIC_PROPERTY_UNKNOWN", "MM_refuse_catalog_parameters");
        P = HP; P.Operation = EMagMaterialOp::Cut;
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED", "MM_refuse_cut_state_transfer");
        P = HP; P.Operation = EMagMaterialOp::Couple;
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_FINITE_MAGNET_COUPLING_NOT_SUPPORTED", "MM_refuse_finite_magnet_coupling");
        P = HP; P.Weights = {1.0}; P.Thresholds = {1.0, 2.0};
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_INVALID_PROTOCOL", "MM_refuse_play_length_mismatch");
        P = HP; P.Weights = {-1.0, 1.0};
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "MM_refuse_negative_weight");
        P = HP; P.Thresholds = {-1.0, 1.0};
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "MM_refuse_negative_threshold");
        P = HP; P.Weights.assign(33, 1.0); P.Thresholds.assign(33, 1.0);
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED", "MM_refuse_play_budget");
        P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Linear); P.Chi = -1.0; P.History = {100.0};
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "MM_refuse_negative_chi");
        P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Linear); P.Chi = 1.0; P.History = {std::numeric_limits<double>::quiet_NaN()};
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_NONFINITE", "MM_refuse_nonfinite_H");
        P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Tanh); P.Ms = -1.0; P.Hs = 1.0; P.History = {100.0};
        Check(!SimulateMagneticMaterial(P, R, St) && St.Code == "REFUSED_NEGATIVE_OR_INVALID_PARAMETER", "MM_refuse_negative_Ms");
        P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Linear); P.Chi = 20.0; P.History = {1e9}; P.VolumeM3 = 1e6; P.TemperatureK = 300.0; P.Ms = 0.0;
        MagMaterialResult Rov;
        Check(!SimulateMagneticMaterial(P, Rov, St) && (St.Code == "REFUSED_OVERFLOW" || St.Code == "REFUSED_ENERGY_LEDGER_RESIDUAL" || St.Code == "REFUSED_SOLVER_NOT_CONVERGED"),
            "MM_refuse_overflow_energy");
    }
    // native existing thermal API receives Q_diss once (play cycle)
    {
        spf::FThermalSession Session; spf::FThermalOpStatus TSt;
        Check(spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk,
            "MM_thermal_session_initialize_copper");
        spf::FThermalStateView Before{}, After{};
        spf::FThermalLedgerView Ledger{};
        Check(SimulateMagneticMaterial(HP, H, St) && H.bOk && H.QDissTotalJ > 0.0,
            "MM_solve_hysteresis_for_diss_heat");
        Check(spf::ApplyThermalEnergy(Session, H.QDissTotalJ, Before, After, Ledger, TSt) &&
            Ledger.bEnergyConserved && Near(Ledger.AppliedHeatJ, H.QDissTotalJ, 5e-3) &&
            After.TemperatureK > Before.TemperatureK &&
            Near(H.WSourceTotalJ, H.QDissTotalJ + H.FinalTotalStoredEnergyJ, 1e-9),
            "MM_dissipative_heat_applied_once_existing_thermal");
    }
    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
