#include "spf/Electromechanical.h"
#include "spf/ThermalSnapshot.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace
{
using namespace spf::em;
int GPassed = 0;
int GFailed = 0;

bool Near(double A, double B, double Tol = 1e-8) { return std::abs(A - B) <= Tol; }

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

ElectromechanicalProtocol Base()
{
    ElectromechanicalProtocol P;
    P.Steps = 200; P.DtS = 0.005; P.T0S = 0.0;
    P.Coord = EElectroMechCoord::Rotation; P.Mode = EElectroMechMode::Prescribed;
    P.Q0 = 0.0; P.V0 = 0.0; P.VPrescribed = 5.0; P.Mass = 0.1;
    P.L0 = 0.2; P.L1 = 0.0; P.Lq = 0.0; P.LambdaPm = 0.5; P.KFlux = 0.0;
    P.RCoil = 0.2; P.RLoad = 1.0; P.VApplied = 0.0; P.FConst = 0.0; P.Damp = 0.0;
    P.QMin = -100.0; P.QMax = 100.0; P.VMax = 100.0; P.I0 = 0.0;
    return P;
}
} // namespace

int main()
{
    EmStatus St;
    double Emf = 0, Vopen = 0, Qout = 0, Lam = 0;
    ElectromechanicalProtocol Open = Base();
    Check(OpenCircuitElectroMechEmf(Open, 0.0, Emf, Vopen, Qout, Lam, St) &&
        Near(Lam, 0.5, 1e-12) && Near(Emf, 0.0, 1e-12), "E2_open_circuit_rotation_flux_max_emf_zero");
    Check(OpenCircuitElectroMechEmf(Open, 0.3, Emf, Vopen, Qout, Lam, St) &&
        Near(Qout, 1.5, 1e-12) && Near(Emf, 0.5 * std::sin(1.5) * 5.0, 1e-9) &&
        Near(Vopen, -Emf, 1e-12), "E2_open_circuit_rotation_sinusoid_sign");
    ElectromechanicalProtocol TransOpen = Base();
    TransOpen.Coord = EElectroMechCoord::Translation; TransOpen.Q0 = 0.0;
    TransOpen.VPrescribed = 2.0; TransOpen.LambdaPm = 0.0; TransOpen.KFlux = 1.0;
    Check(OpenCircuitElectroMechEmf(TransOpen, 0.0, Emf, Vopen, Qout, Lam, St) &&
        Near(Emf, -2.0, 1e-12) && Near(Vopen, 2.0, 1e-12),
        "E2_open_circuit_translation_linear_sign");

    ElectromechanicalResult R;
    // Prescribed loaded generator.
    Check(SimulateElectromechanical(Base(), R, St) && R.bOk &&
        R.ExternalMechanicalWorkInputJ > 0.0 &&
        R.QCoilTotalJ > 0.0 && R.QLoadTotalJ > 0.0 && R.DeltaWmagJ > 0.0 &&
        Near(R.ExternalMechanicalWorkInputJ, R.DeltaWmagJ + R.QCoilTotalJ + R.QLoadTotalJ, 1e-4) &&
        std::abs(R.EnergyResidualJ) <= 1e-5 && std::abs(R.MomentumBalanceResidual) <= 1e-9 &&
        Near(R.ExternalMechanicalWorkOutputJ, -R.ExternalMechanicalWorkInputJ, 1e-12),
        "E2_prescribed_loaded_generator_actuator_pays_energy");
    // Free rotor coasting generator.
    ElectromechanicalProtocol Coast = Base();
    Coast.Mode = EElectroMechMode::Free; Coast.DtS = 0.002; Coast.Steps = 200;
    Coast.V0 = 10.0; Coast.Mass = 0.05; Coast.VPrescribed = 0.0;
    Check(SimulateElectromechanical(Coast, R, St) && R.bOk &&
        R.DeltaKJ < 0.0 && R.WSourceTotalJ == 0.0 && R.ExternalMechanicalWorkInputJ == 0.0 &&
        Near(R.DeltaWmagJ + R.DeltaKJ + R.QCoilTotalJ + R.QLoadTotalJ, 0.0, 1e-4) &&
        std::abs(R.EnergyResidualJ) <= 1e-5 && Near(R.MomentumBalanceResidual, 0.0, 1e-9),
        "E2_free_rotor_coast_losses_from_kinetic");
    // Free motor and sign reversal.
    ElectromechanicalProtocol Motor = Base();
    Motor.Mode = EElectroMechMode::Free; Motor.DtS = 0.002; Motor.Steps = 500;
    Motor.Q0 = 0.0; Motor.V0 = 0.0; Motor.Mass = 0.05; Motor.VApplied = 5.0;
    Motor.RCoil = 0.5; Motor.RLoad = 0.0; Motor.FConst = -0.05; Motor.Damp = 0.01;
    ElectromechanicalResult RM;
    Check(SimulateElectromechanical(Motor, RM, St) && RM.bOk &&
        RM.WSourceTotalJ > 0.0 && RM.FinalKineticEnergyJ > 0.0 && RM.QCoilTotalJ > 0.0 &&
        Near(RM.WSourceTotalJ + RM.ExternalMechanicalWorkInputJ,
             RM.DeltaWmagJ + RM.DeltaKJ + RM.QCoilTotalJ + RM.QLoadTotalJ, 1e-4) &&
        std::abs(RM.EnergyResidualJ) <= 1e-5, "E2_motor_source_pays_kinetic_and_losses");
    ElectromechanicalProtocol MotorNeg = Motor;
    MotorNeg.VApplied = -5.0;
    ElectromechanicalResult RN;
    Check(SimulateElectromechanical(MotorNeg, RN, St) && RN.bOk &&
        RN.FinalCurrentA * RM.FinalCurrentA < 0.0 && RN.ExternalMechanicalWorkInputJ < 0.0 &&
        RN.WSourceTotalJ > 0.0 && std::abs(RN.EnergyResidualJ) <= 1e-5,
        "E2_motor_sign_reversal_consistent_power");
    // Lossless closed isolated free system: Wmag + K conserved, Q=0.
    ElectromechanicalProtocol Lossless = Base();
    Lossless.Mode = EElectroMechMode::Free; Lossless.DtS = 0.002; Lossless.Steps = 300;
    Lossless.V0 = 2.0; Lossless.Mass = 0.05; Lossless.VPrescribed = 0.0;
    Lossless.RCoil = 0.0; Lossless.RLoad = 0.0; Lossless.VApplied = 0.0;
    ElectromechanicalResult RL;
    Check(SimulateElectromechanical(Lossless, RL, St) && RL.bOk && RL.bLosslessElectR0 &&
        RL.QCoilTotalJ == 0.0 && RL.QLoadTotalJ == 0.0 && RL.WSourceTotalJ == 0.0 &&
        RL.ExternalMechanicalWorkInputJ == 0.0 &&
        Near(RL.DeltaWmagJ + RL.DeltaKJ, 0.0, 3e-4) && std::abs(RL.EnergyResidualJ) <= 1e-5,
        "E2_lossless_closed_system_no_energy_gain");
    // Translation coasting generator.
    ElectromechanicalProtocol CoastT = Base();
    CoastT.Coord = EElectroMechCoord::Translation; CoastT.Mode = EElectroMechMode::Free;
    CoastT.DtS = 0.002; CoastT.Steps = 200; CoastT.Q0 = 0.0; CoastT.QMin = -10.0; CoastT.QMax = 10.0;
    CoastT.V0 = 2.0; CoastT.VPrescribed = 0.0; CoastT.Mass = 0.05;
    CoastT.L0 = 0.2; CoastT.L1 = 0.0; CoastT.LambdaPm = 0.0; CoastT.KFlux = 1.0;
    CoastT.RCoil = 0.1; CoastT.RLoad = 1.0; CoastT.VApplied = 0.0;
    ElectromechanicalResult RT;
    Check(SimulateElectromechanical(CoastT, RT, St) && RT.bOk &&
        RT.FinalQ > 0.0 && RT.DeltaKJ < 0.0 && RT.QLoadTotalJ > 0.0 &&
        Near(RT.DeltaWmagJ + RT.DeltaKJ + RT.QCoilTotalJ + RT.QLoadTotalJ, 0.0, 1e-4) &&
        std::abs(RT.EnergyResidualJ) <= 1e-5, "E2_translation_slider_generator_ledger");
    // Zero coupling: mechanical velocity constant, no mechanical work.
    ElectromechanicalProtocol ZeroC = CoastT;
    ZeroC.KFlux = 0.0; ZeroC.Lq = 0.0; ZeroC.RCoil = 0.0; ZeroC.RLoad = 0.0; ZeroC.I0 = 0.0;
    Check(SimulateElectromechanical(ZeroC, RT, St) && RT.bOk &&
        Near(RT.FinalVelocity, 2.0, 1e-12) && Near(RT.FinalKineticEnergyJ, 0.5 * 0.05 * 4.0, 1e-12) &&
        Near(RT.WEMMechTotalJ, 0.0, 1e-12) && Near(RT.DeltaKJ, 0.0, 1e-12),
        "E2_zero_coupling_mechanical_decoupled");
    // Variable-L reluctance (L = 0.5 + 0.2 cos q), no PM flux, closed loop with current -> torque/energy.
    ElectromechanicalProtocol Rel = Base();
    Rel.Mode = EElectroMechMode::Free; Rel.DtS = 0.002; Rel.Steps = 200;
    Rel.L0 = 0.5; Rel.L1 = 0.2; Rel.LambdaPm = 0.0; Rel.RCoil = 0.2; Rel.RLoad = 0.5;
    Rel.Mass = 0.05; Rel.Q0 = 0.4; Rel.V0 = 0.0; Rel.VPrescribed = 0.0; Rel.I0 = 1.0;
    Check(SimulateElectromechanical(Rel, RT, St) && RT.bOk && std::abs(RT.EnergyResidualJ) <= 1e-5 &&
        Near(RT.WSourceTotalJ + RT.ExternalMechanicalWorkInputJ,
             RT.DeltaWmagJ + RT.DeltaKJ + RT.QCoilTotalJ + RT.QLoadTotalJ, 1e-4),
        "E2_variable_L_reluctance_energy_ledger");

    // Bounds / invalid / atomic refusals.
    ElectromechanicalProtocol Bad = Base();
    Bad.Q0 = 200.0;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_OUT_OF_Q_BOUNDS", "E2_initial_q_out_of_bounds_refused");
    Bad = Coast; Bad.QMin = -1.0; Bad.QMax = 0.1; Bad.V0 = 1.0; Bad.DtS = 0.02; Bad.Steps = 20;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_OUT_OF_Q_BOUNDS", "E2_step_q_out_of_bounds_refused");
    Bad = Base(); Bad.VPrescribed = 500.0; Bad.VMax = 100.0;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_SPEED_LIMIT", "E2_speed_limit_refused");
    Bad = Base(); Bad.DtS = 0.1;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_DT_STABILITY_LIMIT", "E2_dt_max_refused");
    Bad = Base(); Bad.DtS = 0.01; Bad.RCoil = 5.0; Bad.RLoad = 5.0;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_DT_STABILITY_LIMIT", "E2_electrical_cfl_refused");
    Bad = Base(); Bad.DtS = 0.05; Bad.VPrescribed = 2.0;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_DT_STABILITY_LIMIT", "E2_coordinate_step_limit_refused");
    Bad = Base(); Bad.Mass = 0.0;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_INVALID_INERTIA_OR_MASS", "E2_zero_inertia_refused");
    Bad = Base(); Bad.RCoil = -0.1;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_NEGATIVE_RESISTANCE", "E2_negative_resistance_refused");
    Bad = Base(); Bad.L0 = 0.2; Bad.L1 = 0.3;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_INVALID_INDUCTANCE", "E2_nonpositive_L_refused");
    Bad = Base(); Bad.DtS = std::numeric_limits<double>::quiet_NaN();
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_NONFINITE", "E2_nonfinite_dt_refused");
    Bad = Base(); Bad.Steps = kElectroMechMaxSteps + 1;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED", "E2_budget_refused");
    Bad = Base(); Bad.DtS = 0.05; Bad.VPrescribed = 0.0; Bad.L0 = 1.0e-4; Bad.L1 = 0.0;
    Bad.RCoil = 0.0; Bad.RLoad = 0.0; Bad.VApplied = 1.0e9; Bad.Steps = 1;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_OVERFLOW", "E2_overflow_refused");
    Bad = Base(); Bad.Damp = -0.1;
    Check(!SimulateElectromechanical(Bad, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "E2_negative_damping_refused");

    // Coupling of Q_coil to existing verified thermal API (not load heat).
    spf::FThermalSession Session;
    spf::FThermalOpStatus TSt;
    Check(spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk,
        "E2_thermal_session_initialize_copper");
    ElectromechanicalResult Gen;
    Check(SimulateElectromechanical(Base(), Gen, St) && Gen.bOk && Gen.QCoilTotalJ > 0.0,
        "E2_solve_generator_for_coil_heat");
    spf::FThermalStateView Before{}, After{};
    spf::FThermalLedgerView Ledger{};
    Check(spf::ApplyThermalEnergy(Session, Gen.QCoilTotalJ, Before, After, Ledger, TSt) &&
        Ledger.bEnergyConserved && Near(Ledger.AppliedHeatJ, Gen.QCoilTotalJ, 1e-3) &&
        After.TemperatureK > Before.TemperatureK && Gen.QLoadTotalJ > 0.0,
        "E2_coil_heat_applied_once_load_heat_separate");

    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
