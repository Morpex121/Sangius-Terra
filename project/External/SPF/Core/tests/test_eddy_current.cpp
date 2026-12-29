#include "spf/EddyCurrent.h"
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

EddyProtocol BaseTime()
{
    EddyProtocol P;
    P.Steps = 100; P.DtS = 0.005; P.T0S = 0.0;
    P.Mode = EEddyMode::TimeFlux; P.FluxMode = EEddyFluxMode::Constant;
    P.LH = 1.5; P.RCoilOhm = 0.6; P.RLoadOhm = 0.0; P.I0 = 2.0;
    P.Lambda0Wb = 0.0; P.LambdaRateWbPerS = 0.0; P.LambdaAmpWb = 0.0;
    P.LambdaOmegaRadS = 0.0; P.LambdaPhaseRad = 0.0;
    return P;
}

EddyProtocol BaseMotion(bool bRotation = false)
{
    EddyProtocol P;
    P.Steps = 100; P.DtS = 0.005; P.T0S = 0.0;
    P.Mode = EEddyMode::PrescribedMotion;
    P.MotionKind = bRotation ? EEddyMotionKind::Rotation : EEddyMotionKind::Translation;
    P.LH = 1.2; P.RCoilOhm = 0.4; P.RLoadOhm = 0.3; P.I0 = 0.0;
    P.Lambda0Wb = 0.0; P.LambdaRateWbPerS = 0.0; P.LambdaAmpWb = 0.0;
    P.LambdaOmegaRadS = 0.0; P.LambdaPhaseRad = 0.0;
    P.Q0 = 0.0; P.VPrescribed = 2.0; P.QMin = -10.0; P.QMax = 10.0; P.VMax = 100.0;
    P.KFluxWbPerUnit = 0.8; P.LambdaPmWb = 0.0;
    return P;
}
} // namespace

int main()
{
    EmStatus St;
    EddyResult R;
    // Exact constant-EMF step R=0 linear limit.
    EddyExactStep ES;
    Check(EddyExactConstantEmfStep(2.0, 0.0, 1.0, 4.0, 0.5, ES, St) &&
        Near(ES.IAfterA, 2.0, 1e-14) && ES.QTotalJ == 0.0 &&
        Near(ES.IntegralIDtAs, 0.75, 1e-14), "EDDY_exact_step_R0_linear_limit");
    // Exact decay analytic i0*exp(-Rt/L), Q=0.5 L i0^2 (1-exp(-2Rt/L)).
    EddyProtocol P = BaseTime();
    const double L = P.LH, Rd = P.RCoilOhm, I0 = P.I0;
    const double T = P.Steps * P.DtS;
    Check(SimulateEddyCurrent(P, R, St) && R.bOk &&
        Near(R.FinalCurrentA, I0 * std::exp(-Rd * T / L), 1e-11) &&
        Near(R.QCoilTotalJ, 0.5 * L * I0 * I0 * (1.0 - std::exp(-2.0 * Rd * T / L)), 1e-10) &&
        Near(R.DeltaWmagJ, -R.QCoilTotalJ, 1e-10) &&
        Near(R.EnergyResidualJ, 0.0, 1e-10) && R.WSourceTotalJ == 0.0 &&
        Near(R.ImpulseEmTotal, 0.0, 1e-14),
        "EDDY_time_flux_constant_free_decay_exact_energy");
    // Small x stability (tiny R*dt/L): no division by zero, expm1/series stable.
    P = BaseTime(); P.RCoilOhm = 1e-6; P.RLoadOhm = 0.0; P.DtS = 1e-3; P.Steps = 10; P.I0 = 1.0;
    const double xsmall = P.RCoilOhm * P.DtS / P.LH;
    const double Tsm = P.Steps * P.DtS;
    Check(SimulateEddyCurrent(P, R, St) && R.bOk && xsmall > 0.0 && xsmall < 1e-6 &&
        Near(R.FinalCurrentA, std::exp(-xsmall * P.Steps), 1e-10) &&
        Near(R.QCoilTotalJ, 0.5 * P.LH * (1.0 - std::exp(-2.0 * xsmall * P.Steps)), 1e-10) &&
        Near(R.EnergyResidualJ, 0.0, 1e-10),
        "EDDY_small_x_expm1_series_stable");
    // Constant ramp EMF exact: i_inf=e/R+(i0-e/R)exp(-Rt/L).
    P = BaseTime(); P.FluxMode = EEddyFluxMode::Ramp; P.LambdaRateWbPerS = -3.0; P.I0 = 0.5; P.RCoilOhm = 0.8;
    const double E = 3.0, Rr = P.RCoilOhm;
    Check(SimulateEddyCurrent(P, R, St) && R.bOk &&
        Near(R.FinalCurrentA, E / Rr + (0.5 - E / Rr) * std::exp(-Rr * T / L), 1e-10) &&
        Near(R.WSourceTotalJ, R.DeltaWmagJ + R.QCoilTotalJ, 1e-9) &&
        Near(R.EnergyResidualJ, 0.0, 1e-10) && R.WSourceTotalJ > 0.0,
        "EDDY_time_flux_ramp_constant_emf_exact_work");
    // Sinusoid current vs independent closed-form phasor+transient.
    P = BaseTime(); P.FluxMode = EEddyFluxMode::Sinusoid;
    P.LambdaAmpWb = 0.5; P.LambdaOmegaRadS = 2.0; P.LambdaPhaseRad = 0.3;
    P.Lambda0Wb = 0.0; P.RCoilOhm = 0.2; P.RLoadOhm = 0.1; P.I0 = 0.4;
    P.Steps = 400; P.DtS = 0.001;
    const double omega = 2.0, amp = 0.5, phase = 0.3, Rt = 0.3;
    const double Tsin = P.Steps * P.DtS;
    const double eph = -amp * omega;
    const double er = eph * std::cos(phase), ei = eph * std::sin(phase);
    const double zr = Rt, zi = omega * P.LH, zd = zr * zr + zi * zi;
    const double isr = (er * zr + ei * zi) / zd, isi = (ei * zr - er * zi) / zd;
    const double steady_t = isr * std::cos(omega * Tsin) - isi * std::sin(omega * Tsin);
    const double exact_i = steady_t + (0.4 - isr) * std::exp(-Rt * Tsin / P.LH);
    Check(SimulateEddyCurrent(P, R, St) && R.bOk &&
        Near(R.FinalCurrentA, exact_i, 2e-4) &&
        Near(R.EnergyResidualJ, 0.0, 1e-9) && R.QCoilTotalJ > 0.0 && R.QLoadTotalJ > 0.0,
        "EDDY_time_flux_sinusoid_matches_closed_form_phasor_order2");
    // High stiffness large x=Rt*dt/L: exact exponential is non-oscillatory positive decay.
    P = BaseTime(); P.LH = 0.001; P.RCoilOhm = 25.0; P.RLoadOhm = 0.0; P.I0 = 2.0; P.DtS = 0.002; P.Steps = 5;
    EddyResult Stiff;
    Check(SimulateEddyCurrent(P, Stiff, St) && Stiff.bOk &&
        Stiff.FinalCurrentA > 0.0 && Stiff.FinalCurrentA < 1e-100 &&
        Stiff.Steps.size() == 5 && Stiff.Steps[0].IAfterA > 0.0 && Stiff.Steps[1].IAfterA >= 0.0 &&
        Near(Stiff.QCoilTotalJ, 0.5 * P.LH * P.I0 * P.I0, 1e-10) &&
        Near(Stiff.EnergyResidualJ, 0.0, 1e-10),
        "EDDY_high_stiffness_exact_decay_nonoscillatory");
    // Static imposed field, zero current: no heating, no source work, idle steps.
    P = BaseTime(); P.Lambda0Wb = 5.0; P.RCoilOhm = 0.0; P.RLoadOhm = 0.0; P.I0 = 0.0; P.Steps = 20; P.DtS = 0.01;
    Check(SimulateEddyCurrent(P, R, St) && R.bOk && R.FinalCurrentA == 0.0 &&
        R.QCoilTotalJ == 0.0 && R.QLoadTotalJ == 0.0 && R.WSourceTotalJ == 0.0 &&
        R.DeltaWmagJ == 0.0 && R.IdleSteps == 20 && R.ActiveSteps == 0,
        "EDDY_static_field_zero_current_no_heating_idle");
    // Prescribed translation braking: F=i*k, e=-k*v, F*v=-e*i, actuator pays Q+Wmag.
    P = BaseMotion(false); P.I0 = 0.0; P.DtS = 0.002; P.Steps = 100;
    EddyResult Mot;
    Check(SimulateEddyCurrent(P, Mot, St) && Mot.bOk &&
        Mot.ExternalMechanicalWorkInputJ > 0.0 && Mot.WSourceTotalJ == 0.0 &&
        Mot.QCoilTotalJ > 0.0 && Mot.QLoadTotalJ > 0.0 &&
        Near(Mot.ExternalMechanicalWorkInputJ, Mot.DeltaWmagJ + Mot.QCoilTotalJ + Mot.QLoadTotalJ, 1e-9) &&
        Near(Mot.EnergyResidualJ, 0.0, 1e-10) &&
        Mot.FinalQ > 0.0 && Mot.FinalCurrentA < 0.0 &&
        Near(Mot.WMechOutByFieldTotalJ, -Mot.ExternalMechanicalWorkInputJ, 1e-9),
        "EDDY_prescribed_translation_braking_ledger");
    // Per-step reciprocity F*v + e*i == 0 and actuator/holder reactions explicit.
    double max_power_err = 0.0;
    for (const auto& SV : Mot.Steps)
    {
        const double v = P.VPrescribed;
        const double power_err = SV.ForceEm * v + SV.EmfUsedV * SV.AverageCurrentA;
        max_power_err = std::max(max_power_err, std::abs(power_err));
    }
    Check(max_power_err <= 1e-10 && Near(Mot.ImpulseEmTotal, -Mot.ExternalActuatorConstraintImpulse, 1e-12) &&
        Near(Mot.ImpulseEmTotal, -Mot.AnchoredFieldHolderReactionImpulse, 1e-12) &&
        !Mot.bClosedIsolatedSystem,
        "EDDY_prescribed_translation_force_emf_reciprocity_and_external_reaction");
    // Translation reversal flips current/force/work sign.
    EddyProtocol PRev = P; PRev.VPrescribed = -P.VPrescribed;
    EddyResult Rev;
    Check(SimulateEddyCurrent(PRev, Rev, St) && Rev.bOk &&
        Near(Rev.FinalCurrentA, -Mot.FinalCurrentA, 1e-10) &&
        Near(Rev.ImpulseEmTotal, -Mot.ImpulseEmTotal, 1e-10) &&
        Near(Rev.ExternalMechanicalWorkInputJ, Mot.ExternalMechanicalWorkInputJ, 1e-10) &&
        Near(Rev.QCoilTotalJ, Mot.QCoilTotalJ, 1e-10),
        "EDDY_prescribed_motion_reversal_sign_consistent");
    // Rotation sinusoidal motion: emf/force signs and no-motion zero excitation.
    P = BaseMotion(true); P.LambdaPmWb = 0.5; P.Q0 = 0.3; P.VPrescribed = 2.0; P.I0 = 0.0; P.DtS = 0.001; P.Steps = 100;
    EddyResult Rot;
    Check(SimulateEddyCurrent(P, Rot, St) && Rot.bOk &&
        Rot.QCoilTotalJ > 0.0 && Rot.ExternalMechanicalWorkInputJ > 0.0 &&
        Near(Rot.EnergyResidualJ, 0.0, 1e-10) &&
        Near(Rot.ExternalMechanicalWorkInputJ, Rot.DeltaWmagJ + Rot.QCoilTotalJ + Rot.QLoadTotalJ, 1e-9) &&
        Rot.Steps[0].ForceEm * P.VPrescribed + Rot.Steps[0].EmfUsedV * Rot.Steps[0].AverageCurrentA <= 1e-12,
        "EDDY_prescribed_rotation_sinusoid_reciprocity_braking");
    P = BaseMotion(true); P.LambdaPmWb = 0.5; P.Q0 = 0.3; P.VPrescribed = 0.0; P.I0 = 0.0; P.DtS = 0.001; P.Steps = 20;
    Check(SimulateEddyCurrent(P, R, St) && R.bOk && R.QCoilTotalJ == 0.0 &&
        R.ExternalMechanicalWorkInputJ == 0.0 &&
        R.ExternalMechanicalWorkOutputJ == 0.0 &&
        R.IdleSteps == 20,
        "EDDY_prescribed_rotation_no_motion_zero_heating");
    // R=0 lossless prescribed motion: Q=0 exact, reversible mechanical/field exchange, compensation 0.
    P = BaseMotion(false); P.RCoilOhm = 0.0; P.RLoadOhm = 0.0; P.VPrescribed = 1.0; P.I0 = 0.0; P.DtS = 0.002; P.Steps = 50;
    EddyResult Loss;
    Check(SimulateEddyCurrent(P, Loss, St) && Loss.bOk && Loss.bLosslessR0 &&
        Loss.QCoilTotalJ == 0.0 && Loss.QLoadTotalJ == 0.0 && Loss.WSourceTotalJ == 0.0 &&
        Near(Loss.DeltaWmagJ, Loss.ExternalMechanicalWorkInputJ, 1e-10) &&
        Near(Loss.EnergyResidualJ, 0.0, 1e-10) && Loss.CompensationJ == 0.0,
        "EDDY_R0_lossless_reversible_mechanical_field_exchange");
    // R=0 time flux: no heating, linear current, source work = Delta Wmag.
    P = BaseTime(); P.FluxMode = EEddyFluxMode::Ramp; P.RCoilOhm = 0.0; P.RLoadOhm = 0.0; P.LambdaRateWbPerS = -2.0; P.I0 = 0.0; P.Steps = 30; P.DtS = 0.01;
    EddyResult LossT;
    Check(SimulateEddyCurrent(P, LossT, St) && LossT.bOk &&
        Near(LossT.FinalCurrentA, 2.0 * 0.3 / 1.5, 1e-12) &&
        LossT.QCoilTotalJ == 0.0 && LossT.QLoadTotalJ == 0.0 &&
        Near(LossT.WSourceTotalJ, LossT.DeltaWmagJ, 1e-10) && LossT.CompensationJ == 0.0,
        "EDDY_R0_time_ramp_exact_no_heat_reversible");
    // Coil/load separation and exact zero for Rc=0.
    P = BaseMotion(false); P.RCoilOhm = 0.0; P.RLoadOhm = 0.8; P.DtS = 0.002; P.Steps = 40;
    EddyResult Split;
    Check(SimulateEddyCurrent(P, Split, St) && Split.bOk &&
        Split.QCoilTotalJ == 0.0 && Split.QLoadTotalJ > 0.0 && Split.bQCoilExactZeroR0 &&
        Near(Split.ExternalMechanicalWorkInputJ, Split.DeltaWmagJ + Split.QLoadTotalJ, 1e-9),
        "EDDY_load_only_resistance_coil_heat_exact_zero");
    // Initial current energy release: Wmag decreases by Q.
    P = BaseTime(); P.RLoadOhm = 0.5; P.RCoilOhm = 0.2; P.I0 = 2.5; P.Steps = 80; P.DtS = 0.004;
    EddyResult Rel;
    Check(SimulateEddyCurrent(P, Rel, St) && Rel.bOk &&
        Rel.DeltaWmagJ < 0.0 && Near(-Rel.DeltaWmagJ, Rel.QCoilTotalJ + Rel.QLoadTotalJ, 1e-10) &&
        Rel.WSourceTotalJ == 0.0 && Near(Rel.EnergyResidualJ, 0.0, 1e-10),
        "EDDY_initial_current_energy_release_conserved");
    // Unit scaling: scaling L,R,lambda by factors with same time constant scales Q and currents appropriately.
    P = BaseMotion(false); P.LH = 1.0; P.RCoilOhm = 0.5; P.RLoadOhm = 0.0; P.KFluxWbPerUnit = 1.0; P.VPrescribed = 1.0; P.I0 = 0.0; P.DtS = 0.002; P.Steps = 40;
    EddyResult U1, U2;
    EddyProtocol P2 = P; P2.LH = 2.0; P2.RCoilOhm = 1.0; P2.KFluxWbPerUnit = 4.0; P2.RLoadOhm = 0.0;
    Check(SimulateEddyCurrent(P, U1, St) && SimulateEddyCurrent(P2, U2, St) && U1.bOk && U2.bOk &&
        Near(U2.FinalCurrentA, 2.0 * U1.FinalCurrentA, 1e-10) &&
        Near(U2.QCoilTotalJ, 8.0 * U1.QCoilTotalJ, 1e-9) &&
        Near(U2.EnergyResidualJ, 0.0, 1e-10) && Near(U1.EnergyResidualJ, 0.0, 1e-10),
        "EDDY_unit_scaling_ohm_H_flux_energy");
    // Atomic refusals.
    P = BaseTime(); P.LH = 0.0;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_INVALID_INDUCTANCE" && R.Steps.empty() && !R.bOk,
        "EDDY_refuse_zero_L");
    P = BaseTime(); P.LH = 1e-13;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_INVALID_INDUCTANCE" && R.Steps.empty(),
        "EDDY_refuse_near_zero_L");
    P = BaseTime(); P.RCoilOhm = -0.1;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_NEGATIVE_RESISTANCE" && R.Steps.empty(),
        "EDDY_refuse_negative_R");
    P = BaseTime(); P.DtS = std::numeric_limits<double>::quiet_NaN();
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_NONFINITE" && R.Steps.empty(),
        "EDDY_refuse_nonfinite_dt");
    P = BaseTime(); P.DtS = 0.1;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_DT_STABILITY_LIMIT" && R.Steps.empty(),
        "EDDY_refuse_dt_max");
    P = BaseTime(); P.FluxMode = EEddyFluxMode::Sinusoid; P.LambdaAmpWb = 1.0; P.LambdaOmegaRadS = 100.0; P.DtS = 0.01;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_DT_STABILITY_LIMIT" && R.Steps.empty(),
        "EDDY_refuse_sinusoid_omega_dt");
    P = BaseMotion(false); P.DtS = 0.05; P.VPrescribed = 2.0; P.QMax = 100.0;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_DT_STABILITY_LIMIT" && R.Steps.empty(),
        "EDDY_refuse_coordinate_step");
    P = BaseMotion(false); P.Q0 = 0.0; P.QMin = -1.0; P.QMax = 0.5; P.VPrescribed = 1.0; P.DtS = 0.01; P.Steps = 100;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_OUT_OF_Q_BOUNDS" && R.Steps.empty(),
        "EDDY_refuse_trajectory_q_bounds");
    P = BaseMotion(false); P.VPrescribed = 500.0; P.VMax = 100.0;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_SPEED_LIMIT" && R.Steps.empty(),
        "EDDY_refuse_speed_limit");
    P = BaseTime(); P.Steps = kEddyMaxSteps + 1;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED" && R.Steps.empty(),
        "EDDY_refuse_budget");
    P = BaseTime(); P.LH = 1e-4; P.RCoilOhm = 0.0; P.RLoadOhm = 0.0; P.I0 = 1e9; P.DtS = 0.05; P.Steps = 1;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_OVERFLOW" && R.Steps.empty(),
        "EDDY_refuse_overflow_energy_or_current");
    P = BaseTime(); P.I0 = std::numeric_limits<double>::infinity();
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_NONFINITE" && R.Steps.empty(),
        "EDDY_refuse_nonfinite_current");
    P = BaseTime(); P.bUnsupportedSpatial = true;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_UNSUPPORTED_SPATIAL_MODEL" && R.Steps.empty(),
        "EDDY_refuse_spatial_geometry_fail_closed");
    P = BaseTime(); P.DtS = 0.0;
    Check(!SimulateEddyCurrent(P, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN" && R.Steps.empty(),
        "EDDY_refuse_invalid_dt_domain");
    // Existing verified thermal API receives Q_coil once; load heat is separate and not applied.
    P = BaseMotion(false); P.RCoilOhm = 0.4; P.RLoadOhm = 0.6; P.DtS = 0.002; P.Steps = 1000;
    EddyResult Gen;
    Check(SimulateEddyCurrent(P, Gen, St) && Gen.bOk && Gen.QCoilTotalJ > 0.0 && Gen.QLoadTotalJ > 0.0 &&
        Near(Gen.QCoilTotalJ + Gen.QLoadTotalJ, Gen.QTotalLossJ, 1e-12),
        "EDDY_solve_motion_for_coil_and_load_heat_split");
    spf::FThermalSession Session;
    spf::FThermalOpStatus TSt;
    Check(spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk,
        "EDDY_thermal_session_initialize_copper");
    spf::FThermalStateView Before{}, After{};
    spf::FThermalLedgerView Ledger{};
    // Existing verified thermal API stores float32 internal energy (~0.0039 J ULP near 53340 J);
    // applied_heat_J is rounded to that lattice while requested/ledger energy is conserved.
    Check(spf::ApplyThermalEnergy(Session, Gen.QCoilTotalJ, Before, After, Ledger, TSt) &&
        Ledger.bEnergyConserved && Near(Ledger.AppliedHeatJ, Gen.QCoilTotalJ, 5e-3) &&
        Near(Ledger.AppliedResidualJ, 0.0, 1e-6) &&
        After.TemperatureK > Before.TemperatureK && Gen.QLoadTotalJ > 0.0,
        "EDDY_coil_heat_applied_once_load_heat_separate_native_thermal");
    // No synthetic compensation / clamp on every successful case.
    Check(U1.CompensationJ == 0.0 && Loss.CompensationJ == 0.0 && Mot.CompensationJ == 0.0 &&
        Stiff.CompensationJ == 0.0, "EDDY_compensation_zero_no_clamp");

    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
