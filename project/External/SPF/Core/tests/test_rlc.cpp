#include "spf/RLC.h"
#include "spf/ThermalSnapshot.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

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
RlcProtocol Base(ERlcTopology T)
{
    RlcProtocol P; P.Topology = T; P.Steps = 1; P.DtS = 0.1;
    return P;
}
}

int main()
{
    EmStatus St; RlcResult R;
    // RC charge/discharge analytic + events
    {
        RlcProtocol P = Base(ERlcTopology::RC);
        P.RCoilOhm = 2.0; P.RLoadOhm = 0.0; P.CF = 0.5; P.Q0C = 0.0; P.VoltageInitialV = 10.0;
        P.Steps = 10; P.DtS = 0.1;
        const double qexp = 5.0 * (1.0 - std::exp(-1.0));
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalQC, qexp, 1e-10) &&
            Near(R.FinalIA, (10.0 - 0.0) / 2.0 * std::exp(-1.0), 1e-9) &&
            Near(R.WSourceTotalJ, 10.0 * qexp, 1e-9) &&
            Near(R.QCoilTotalJ, 10.0 * qexp - 0.5 * qexp * qexp / 0.5, 1e-8) &&
            std::abs(R.EnergyResidualJ) < 1e-10 && Near(R.CompensationJ, 0.0, 0.0),
            "RLC_rc_charge_analytic_time_constant");
        // discharge V=0 from initial q
        P.VoltageInitialV = 0.0; P.Q0C = 5.0;
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalQC, 5.0 * std::exp(-1.0), 1e-10) &&
            Near(R.WSourceTotalJ, 0.0, 1e-14) && R.QCoilTotalJ > 0.0 &&
            Near(R.DeltaStoredEnergyJ, -R.QCoilTotalJ, 1e-9) &&
            Near(R.FinalStoredEnergyJ, 0.5 * 5.0 * 5.0 / 0.5 * std::exp(-2.0), 1e-9),
            "RLC_rc_discharge_passive_energy");
        // exact event split: V=10 for 0.1 then 0 for 0.9 equals direct closed form piecewise q
        RlcProtocol E = Base(ERlcTopology::RC);
        E.RCoilOhm = 1.0; E.CF = 1.0; E.DtS = 1.0; E.VoltageInitialV = 10.0;
        E.Events = {{0.1, 0.0}};
        const double q1 = 10.0 * (1.0 - std::exp(-0.1));
        const double qexp2 = q1 * std::exp(-0.9);
        Check(SimulateRlc(E, R, St) && R.bOk && Near(R.FinalQC, qexp2, 1e-10) &&
            Near(R.WSourceTotalJ, 10.0 * q1, 1e-9) && Near(R.EnergyResidualJ, 0.0, 1e-10),
            "RLC_rc_exact_event_split_charge_continuity");
        // negative source work: overcharged capacitor returns energy to source
        RlcProtocol N = Base(ERlcTopology::RC);
        N.RCoilOhm = 1.0; N.CF = 1.0; N.Q0C = 20.0; N.VoltageInitialV = 5.0; N.DtS = 1.0;
        Check(SimulateRlc(N, R, St) && R.bOk && R.WSourceTotalJ < 0.0 &&
            Near(R.WSourceTotalJ, R.DeltaStoredEnergyJ + R.QTotalJ, 1e-9),
            "RLC_rc_negative_source_work_reflected");
    }
    // RL step/decay/stiff
    {
        RlcProtocol P = Base(ERlcTopology::RL);
        P.RCoilOhm = 2.0; P.RLoadOhm = 1.0; P.LH = 1.5; P.I0A = 0.0; P.VoltageInitialV = 3.0;
        P.Steps = 10; P.DtS = 0.1;
        const double iexp = 1.0 * (1.0 - std::exp(-2.0));
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalIA, iexp, 1e-10) &&
            Near(R.QTotalJ, R.QCoilTotalJ + R.QLoadTotalJ, 1e-12) &&
            Near(R.QLoadTotalJ, 0.5 * R.QCoilTotalJ, 1e-10) &&
            std::abs(R.EnergyResidualJ) < 1e-10, "RLC_rl_step_split_heat_analytic");
        // zero source passive decay
        P.VoltageInitialV = 0.0; P.I0A = 2.0; P.Steps = 1; P.DtS = 0.5;
        const double i0 = 2.0;
        const double iexp2 = i0 * std::exp(-3.0 * 0.5 / 1.5);
        const double qexp = 0.5 * 1.5 * i0 * i0 * (1.0 - std::exp(-2.0));
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalIA, iexp2, 1e-10) &&
            Near(R.QTotalJ, qexp, 1e-9) && Near(R.WSourceTotalJ, 0.0, 1e-14) &&
            R.DeltaStoredEnergyJ < 0.0 && Near(R.DeltaStoredEnergyJ, -R.QTotalJ, 1e-9),
            "RLC_rl_decay_passive_energy");
        // stiff x=2.4 exact positive non-oscillatory (E1 default defect not repeated)
        P.VoltageInitialV = 0.0; P.I0A = 2.0; P.RCoilOhm = 0.6; P.RLoadOhm = 0.0;
        P.Steps = 1; P.DtS = 6.0;
        const double exact = 2.0 * std::exp(-2.4);
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalIA, exact, 1e-10) && R.FinalIA > 0.0 &&
            Near(R.FinalStoredEnergyJ, 0.5 * 1.5 * exact * exact, 1e-9) &&
            Near(R.WSourceTotalJ, 0.0, 1e-14), "RLC_rl_stiff_x_2p4_exact_positive_no_oscillation");
    }
    // RLC lossless resonance and energy/phase
    {
        RlcProtocol P = Base(ERlcTopology::RLC);
        P.LH = 1.0; P.CF = 1.0; P.RCoilOhm = 0.0; P.RLoadOhm = 0.0;
        P.Q0C = 1.0; P.I0A = 0.0; P.VoltageInitialV = 0.0; P.DtS = std::acos(-1.0) / 2.0;
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalQC, 0.0, 1e-10) &&
            Near(R.FinalIA, -1.0, 1e-10) && R.QTotalJ == 0.0 && Near(R.QCoilTotalJ, 0.0, 0.0) &&
            Near(R.QLoadTotalJ, 0.0, 0.0) && Near(R.FinalStoredEnergyJ, 0.5, 1e-10) &&
            Near(R.EnergyResidualJ, 0.0, 1e-10), "RLC_lossless_LC_quarter_cycle_exact");
        // long phase many cycles + back to start
        const double pi2 = 2.0 * std::acos(-1.0);
        P.DtS = 5.0 * pi2;
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalQC, 1.0, 1e-8) &&
            Near(R.FinalIA, 0.0, 1e-8) && R.QTotalJ == 0.0 &&
            Near(R.FinalStoredEnergyJ, 0.5, 1e-9), "RLC_lossless_long_time_phase_preserved");
        // lossless source step driven energy balance
        RlcProtocol D = Base(ERlcTopology::RLC);
        D.LH = 0.1; D.CF = 1e-4; D.RCoilOhm = 0.0; D.RLoadOhm = 0.0; D.VoltageInitialV = 10.0;
        D.Steps = 100; D.DtS = 1e-4;
        Check(SimulateRlc(D, R, St) && R.bOk && R.QTotalJ == 0.0 &&
            Near(R.WSourceTotalJ, R.DeltaStoredEnergyJ, 1e-8) && std::abs(R.EnergyResidualJ) < 1e-9,
            "RLC_lossless_source_driven_energy_balance");
    }
    // RLC analytic critical/overdamped and underdamped sanity
    {
        RlcProtocol P = Base(ERlcTopology::RLC);
        P.LH = 1.0; P.CF = 1.0; P.RCoilOhm = 2.0; P.RLoadOhm = 0.0; // critical alpha=1,w0=1
        P.Q0C = 0.0; P.I0A = 0.0; P.VoltageInitialV = 1.0; P.DtS = 0.5;
        // x0=-1,y0=0: x(t)=e^{-t}(-1 - t); y(t)= t e^{-t}; q=1+x
        const double xexp = std::exp(-0.5) * (-1.0 - 0.5);
        const double yexp = 0.5 * std::exp(-0.5);
        Check(SimulateRlc(P, R, St) && R.bOk && Near(R.FinalQC, 1.0 + xexp, 1e-9) &&
            Near(R.FinalIA, yexp, 1e-9) && std::abs(R.EnergyResidualJ) < 1e-9,
            "RLC_critical_damping_analytic");
        // overdamped and underdamped energy closure, decay, steady DC
        for (double RR : {4.0, 0.4})
        {
            RlcProtocol Q = P; Q.RCoilOhm = RR; Q.Steps = 50; Q.DtS = 0.2;
            Check(SimulateRlc(Q, R, St) && R.bOk && std::abs(R.EnergyResidualJ) < 1e-8 &&
                Near(R.QCoilTotalJ, R.QTotalJ, 1e-12),
                RR > 2.0 ? "RLC_overdamped_energy_closure" : "RLC_underdamped_energy_closure");
        }
        RlcProtocol S = P; S.RCoilOhm = 5.0; S.Steps = 100; S.DtS = 1.0;
        Check(SimulateRlc(S, R, St) && R.bOk && Near(R.FinalQC, 1.0, 1e-6) &&
            Near(R.FinalIA, 0.0, 1e-6), "RLC_steady_state_dc");
    }
    // RLC source polarity reversal exact event, zero source, zero state no-op
    {
        RlcProtocol P = Base(ERlcTopology::RLC);
        P.LH = 0.5; P.CF = 0.2; P.RCoilOhm = 0.4; P.RLoadOhm = 0.2; P.VoltageInitialV = 5.0;
        P.Steps = 2; P.DtS = 0.5; P.Events = {{0.5, -5.0}};
        Check(SimulateRlc(P, R, St) && R.bOk && R.FinalQC < 0.0 && R.FinalIA < 0.0 &&
            std::abs(R.EnergyResidualJ) < 1e-9 && R.Substeps == 2 &&
            Near(R.QCoilTotalJ, (0.4 / 0.6) * R.QTotalJ, 1e-10) &&
            Near(R.QLoadTotalJ, (0.2 / 0.6) * R.QTotalJ, 1e-10),
            "RLC_polarity_reversal_event_heat_split");
        RlcProtocol Z = P; Z.VoltageInitialV = 0.0; Z.Events = {}; Z.Steps = 5; Z.DtS = 1.0;
        Z.Q0C = 0.0; Z.I0A = 0.0;
        Check(SimulateRlc(Z, R, St) && R.bOk && R.FinalQC == 0.0 && R.FinalIA == 0.0 &&
            R.WSourceTotalJ == 0.0 && R.QTotalJ == 0.0 && R.EnergyResidualJ == 0.0,
            "RLC_zero_state_noop_exact");
    }
    // invalid/refusal taxonomy
    {
        RlcProtocol P = Base(ERlcTopology::RC);
        P.RCoilOhm = 1.0; P.CF = 1.0;
        RlcProtocol X = P; X.RCoilOhm = 0.0; X.RLoadOhm = 0.0;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "RLC_refuse_rc_zero_R");
        X = P; X.CF = -1.0;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "RLC_refuse_negative_C");
        X = P; X.Topology = ERlcTopology::Unsupported;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_UNSUPPORTED_TOPOLOGY", "RLC_refuse_unsupported_topology");
        X = P; X.DtS = 1e-15;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "RLC_refuse_dt_out_of_range");
        X = P; X.Steps = 0;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED", "RLC_refuse_steps_budget");
        X = P; X.Events = {{0.5, 1.0}, {0.5, 2.0}}; X.DtS = 1.0;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_CONFLICTING_EVENT", "RLC_refuse_conflicting_event");
        X = P; X.Events = {{2.0, 1.0}};
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_EVENT_OUT_OF_RANGE", "RLC_refuse_event_out_of_range");
        X = P; X.bTopologyEvent = true;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_TOPOLOGY_EVENT_NOT_MODELED", "RLC_refuse_topology_event");
        X = P; X.VoltageInitialV = std::numeric_limits<double>::quiet_NaN();
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_NONFINITE", "RLC_refuse_nonfinite");
        X = P; X.RCoilOhm = -1.0;
        Check(!SimulateRlc(X, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "RLC_refuse_negative_R");
        X = P; X.Topology = ERlcTopology::RL; X.LH = 0.5; X.CF = 0.0;
        Check(SimulateRlc(X, R, St) && R.bOk, "RLC_accept_rl_valid");
    }
    // existing verified thermal API receives Q_coil once (native stateless math parity + thermal application)
    {
        spf::FThermalSession Session; spf::FThermalOpStatus TSt;
        Check(spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk,
            "RLC_thermal_session_initialize_copper");
        RlcProtocol P = Base(ERlcTopology::RC);
        P.RCoilOhm = 2.0; P.CF = 0.5; P.VoltageInitialV = 10.0; P.Steps = 10; P.DtS = 0.1;
        spf::FThermalStateView Before{}, After{}; spf::FThermalLedgerView Ledger{};
        Check(SimulateRlc(P, R, St) && R.bOk && R.QCoilTotalJ > 0.0, "RLC_solve_heat_for_thermal");
        Check(spf::ApplyThermalEnergy(Session, R.QCoilTotalJ, Before, After, Ledger, TSt) &&
            Ledger.bEnergyConserved && Near(Ledger.AppliedHeatJ, R.QCoilTotalJ, 5e-3) &&
            After.TemperatureK > Before.TemperatureK &&
            Near(R.WSourceTotalJ, R.DeltaStoredEnergyJ + R.QTotalJ, 1e-9),
            "RLC_coil_heat_applied_once_existing_thermal");
    }
    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
