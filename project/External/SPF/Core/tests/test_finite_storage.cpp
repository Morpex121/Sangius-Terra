#include "spf/FiniteStorage.h"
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
FiniteStorageProtocol Res()
{
    FiniteStorageProtocol P;
    P.Topology = EFiniteTopology::Resistor; P.Steps = 1; P.DtS = 5.0;
    P.ECapacityJ = 200.0; P.EAvailableJ = 100.0; P.VocV = 10.0; P.RintOhm = 1.0;
    P.ImaxA = 2.0; P.PterminalMaxW = 20.0; P.RcoilOhm = 0.0; P.RloadOhm = 9.0;
    return P;
}
FiniteStorageProtocol Rc(double Eav = 1000.0)
{
    FiniteStorageProtocol P;
    P.Topology = EFiniteTopology::RC; P.Steps = 1; P.DtS = 1.0;
    P.ECapacityJ = 1000.0; P.EAvailableJ = Eav; P.VocV = 10.0; P.RintOhm = 0.5;
    P.ImaxA = 100.0; P.PterminalMaxW = 1000.0; P.RloadOhm = 0.5; P.CF = 1.0;
    return P;
}
}

int main()
{
    EmStatus St; FiniteStorageResult R;
    // Resistor analytic full interval, depletion event split, rollback refusal/bound
    {
        FiniteStorageProtocol P = Res();
        Check(SimulateFiniteStorage(P, R, St) && R.bOk &&
            Near(R.FinalTerminalCurrentA, 1.0, 1e-12) && Near(R.FinalTerminalVoltageV, 9.0, 1e-12) &&
            Near(R.FinalTerminalPowerW, 9.0, 1e-12) &&
            Near(R.WSourceOcTotalJ, 50.0, 1e-10) && Near(R.WTerminalTotalJ, 45.0, 1e-10) &&
            Near(R.QInternalTotalJ, 5.0, 1e-10) && Near(R.QLoadTotalJ, 45.0, 1e-10) &&
            Near(R.FinalReservoirEnergyJ, 50.0, 1e-10) &&
            Near(R.ReservoirBalanceResidualJ, 0.0, 1e-9) && Near(R.FullLedgerResidualJ, 0.0, 1e-9) &&
            Near(R.CompensationJ, 0.0, 0.0), "FS_resistor_analytic_ledger");
        P.DtS = 15.0;
        Check(SimulateFiniteStorage(P, R, St) && R.bOk && R.bDepletedEventSplit &&
            R.bHasDepletedAtTime && Near(R.DepletedAtTimeS, 10.0, 1e-10) &&
            Near(R.FinalReservoirEnergyJ, 0.0, 0.0) && Near(R.ActiveDurationTotalS, 10.0, 1e-10) &&
            Near(R.QLoadTotalJ, 90.0, 1e-9) && Near(R.QInternalTotalJ, 10.0, 1e-9) &&
            Near(R.WSourceOcTotalJ, 100.0, 1e-9) && Near(R.FinalTerminalCurrentA, 0.0, 0.0) &&
            Near(R.FullLedgerResidualJ, 0.0, 1e-9), "FS_resistor_depletion_event_split_terminal_state");
        P.DepletionPolicy = EFiniteDepletionPolicy::Rollback;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_INSUFFICIENT_SOURCE_ENERGY" &&
            R.bHasAdmissibleInterval && Near(R.AdmissibleIntervalS, 10.0, 1e-9),
            "FS_resistor_rollback_refusal_admissible_bound");
        P = Res(); P.ImaxA = 0.5;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_SOURCE_OVERCURRENT", "FS_refuse_overcurrent");
        P = Res(); P.PterminalMaxW = 5.0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_SOURCE_OVERPOWER", "FS_refuse_overpower");
        P = Res(); P.EAvailableJ = 0.0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_SOURCE_DEPLETED", "FS_refuse_depleted");
    }
    // RC charge/changed reservoir, zero-draw steady, over-energy refusal bound, recharge refused
    {
        FiniteStorageProtocol P = Rc();
        Check(SimulateFiniteStorage(P, R, St) && R.bOk &&
            Near(R.WSourceOcTotalJ, 63.212055882855765, 1e-8) &&
            Near(R.WTerminalTotalJ, 41.59543796377108, 1e-8) &&
            Near(R.QInternalTotalJ, 21.616617919084682, 1e-8) &&
            Near(R.QLoadTotalJ, 21.616617919084682, 1e-8) &&
            Near(R.DeltaCircuitStoredEnergyJ, 19.9788200446864, 1e-8) &&
            Near(R.FullLedgerResidualJ, 0.0, 1e-9), "FS_rc_charge_full_closed_ledger");
        // steady charged zero-draw accepted with no energy change or internal heat
        FiniteStorageProtocol S = Rc(); S.Q0C = S.CF * S.VocV; S.EAvailableJ = 50.0; S.Steps = 2; S.DtS = 0.5;
        Check(SimulateFiniteStorage(S, R, St) && R.bOk && R.WSourceOcTotalJ == 0.0 &&
            R.QInternalTotalJ == 0.0 && R.QLoadTotalJ == 0.0 && R.FinalReservoirEnergyJ == 50.0 &&
            R.FinalQC == S.CF * S.VocV && R.FinalIA == 0.0,
            "FS_rc_zero_draw_steady_noop_exact");
        // insufficient energy rollback with admissible bound >0 and < requested
        FiniteStorageProtocol L = Rc(1.0); L.DtS = 1.0;
        Check(!SimulateFiniteStorage(L, R, St) && St.Code == "REFUSED_INSUFFICIENT_SOURCE_ENERGY" &&
            R.bHasAdmissibleInterval && R.AdmissibleIntervalS > 0.0 && R.AdmissibleIntervalS < 1.0,
            "FS_rc_insufficient_energy_refusal_bound");
        // overcharged capacitor initial state attempts recharge/negative current
        FiniteStorageProtocol Q = Rc(); Q.Q0C = Q.CF * Q.VocV * 2.0;
        Check(!SimulateFiniteStorage(Q, R, St) && St.Code == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED",
            "FS_rc_recharge_negative_current_refused");
    }
    // RL and RLC finite-source allowed interval ledger
    {
        FiniteStorageProtocol P;
        P.Topology = EFiniteTopology::RL; P.Steps = 1; P.DtS = 0.5;
        P.ECapacityJ = 100.0; P.EAvailableJ = 100.0; P.VocV = 10.0; P.RintOhm = 1.0;
        P.ImaxA = 10.0; P.PterminalMaxW = 1000.0; P.RloadOhm = 9.0; P.LH = 1.0;
        Check(SimulateFiniteStorage(P, R, St) && R.bOk &&
            Near(R.WSourceOcTotalJ, 4.0067379469990865, 1e-8) &&
            Near(R.WTerminalTotalJ, 3.6553926275957576, 1e-8) &&
            Near(R.QInternalTotalJ, 0.351345319403329, 1e-8) &&
            Near(R.QLoadTotalJ, 3.162107874629961, 1e-8) &&
            Near(R.DeltaCircuitStoredEnergyJ, 0.49328475296579577, 1e-8) &&
            Near(R.ReservoirBalanceResidualJ, 0.0, 1e-9), "FS_rl_finite_source_ledger");
        FiniteStorageProtocol C;
        C.Topology = EFiniteTopology::RLC; C.Steps = 1; C.DtS = 0.5;
        C.ECapacityJ = 100.0; C.EAvailableJ = 100.0; C.VocV = 1.0; C.RintOhm = 2.0;
        C.ImaxA = 10.0; C.PterminalMaxW = 1000.0; C.RloadOhm = 2.0; C.LH = 1.0; C.CF = 0.25;
        Check(SimulateFiniteStorage(C, R, St) && R.bOk &&
            Near(R.FinalQC, 0.06606027941427911, 1e-8) &&
            Near(R.FinalIA, 0.183939720585721, 1e-8) &&
            Near(R.WSourceOcTotalJ, 0.06606027941427911, 1e-8) &&
            Near(R.QInternalTotalJ, 0.02020772398855852, 1e-8) &&
            Near(R.QLoadTotalJ, 0.02020772398855852, 1e-8) &&
            Near(R.DeltaCircuitStoredEnergyJ, 0.025644831437161814, 1e-8) &&
            Near(R.FullLedgerResidualJ, 0.0, 1e-9), "FS_rlc_critical_finite_source_ledger");
        FiniteStorageProtocol U = C; U.CF = 1.0; // Rtot=4 < 2*sqrt(1/1)=2? 4>=2 actually overdamped; use L=10
        U.LH = 10.0; // 4^2=16 < 4*10/1=40 underdamped
        Check(!SimulateFiniteStorage(U, R, St) && St.Code == "REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE",
            "FS_rlc_underdamped_refused");
        FiniteStorageProtocol N = C; N.Q0C = 0.01;
        Check(!SimulateFiniteStorage(N, R, St) && St.Code == "REFUSED_SOURCE_RLC_UNSUPPORTED_SCOPE",
            "FS_rlc_nonzero_initial_refused");
    }
    // recharge/chemistry/E2 and invalid/capacity validations
    {
        FiniteStorageProtocol P = Res(); P.bRecharge = true;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "FS_refuse_recharge_operation");
        P = Res(); P.bExternalInput = true;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED", "FS_refuse_external_input");
        P = Res(); P.bBatteryChemistry = true;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_BATTERY_CHEMISTRY_NOT_MODELED", "FS_refuse_battery_chemistry");
        P = Res(); P.bE2Motor = true;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_E2_COUPLING_NOT_IMPLEMENTED", "FS_refuse_e2_motor");
        P = Res(); P.Topology = EFiniteTopology::Unsupported;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_UNSUPPORTED_TOPOLOGY", "FS_refuse_unsupported_topology");
        P = Res(); P.EAvailableJ = 300.0; P.ECapacityJ = 200.0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "FS_refuse_energy_over_capacity");
        P = Res(); P.ECapacityJ = 0.0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "FS_refuse_zero_capacity");
        P = Res(); P.RintOhm = -1.0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "FS_refuse_negative_internal_R");
        P = Res(); P.RloadOhm = 0.0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "FS_refuse_resistor_zero_load");
        P = Res(); P.Steps = 0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED", "FS_refuse_steps_budget");
        P = Res(); P.DtS = 0.0;
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "FS_refuse_dt_zero");
        P = Res(); P.VocV = std::numeric_limits<double>::quiet_NaN();
        Check(!SimulateFiniteStorage(P, R, St) && St.Code == "REFUSED_NONFINITE", "FS_refuse_nonfinite");
    }
    // existing verified thermal API receives Q_internal once (native stateless kernel + thermal application test)
    {
        spf::FThermalSession Session; spf::FThermalOpStatus TSt;
        Check(spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk,
            "FS_thermal_session_initialize_copper");
        FiniteStorageProtocol P = Rc();
        spf::FThermalStateView Before{}, After{}; spf::FThermalLedgerView Ledger{};
        Check(SimulateFiniteStorage(P, R, St) && R.bOk && R.QInternalTotalJ > 0.0, "FS_solve_internal_heat_for_thermal");
        Check(spf::ApplyThermalEnergy(Session, R.QInternalTotalJ, Before, After, Ledger, TSt) &&
            Ledger.bEnergyConserved && Near(Ledger.AppliedHeatJ, R.QInternalTotalJ, 5e-3) &&
            After.TemperatureK > Before.TemperatureK &&
            Near(R.WSourceOcTotalJ, R.WTerminalTotalJ + R.QInternalTotalJ, 1e-9) &&
            Near(R.FullLedgerResidualJ, 0.0, 1e-9),
            "FS_internal_heat_applied_once_existing_thermal");
    }
    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
