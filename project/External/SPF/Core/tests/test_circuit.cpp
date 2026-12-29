#include "spf/Circuits.h"
#include "spf/ThermalSnapshot.h"

#include <cmath>
#include <iostream>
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

CircuitElement E(const char* Id, ECircuitElementType Type, const char* A, const char* B, double Value)
{
    return CircuitElement{Id, Type, A, B, Value};
}

Circuit BasicCircuit()
{
    Circuit C;
    C.Revision = 1;
    C.Nodes = {"n0", "n1"};
    C.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 10.0),
        E("r1", ECircuitElementType::Resistor, "n1", "n0", 2.0),
    };
    return C;
}
} // namespace

int main()
{
    EmStatus St;
    double R = 0;
    Check(ConductorResistance(1.68e-8, 2.0, 1.0e-6, R, St) && Near(R, 0.0336, 1e-15),
        "C2_conductor_R_rho_L_over_A");
    Check(!ConductorResistance(-1.0, 2.0, 1.0e-6, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN",
        "C2_conductor_invalid_rho_refused");
    Check(LinearResistanceAtTemperature(1.68e-8, 2.0, 1.0e-6, 0.00393, 293.15, 300.0, 280.0, 400.0, R, St) &&
        Near(R, 0.0336 * (1.0 + 0.00393 * (300.0 - 293.15)), 1e-15),
        "C2_linear_R_T_fixture");
    Check(!LinearResistanceAtTemperature(1.68e-8, 2.0, 1.0e-6, 0.00393, 293.15, 500.0, 280.0, 400.0, R, St) &&
        St.Code == "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "C2_R_T_out_of_range_refused");

    CircuitSolution Sol;
    Circuit Simple = BasicCircuit();
    Check(SolveDcCircuit(Simple, Sol, St) &&
        Near(Sol.NodeVoltagesV["n1"], 10.0) && Near(Sol.NodeVoltagesV["n0"], 0.0) &&
        Near(Sol.ResistorCurrentsA["r1"], 5.0) && Near(Sol.ResistorPowersW["r1"], 50.0) &&
        Near(Sol.VoltageSourcePowersW["v1"], 50.0) && Near(Sol.LoadDissipationW, 50.0) &&
        Near(Sol.SourcePowerTotalDeliveredW, 50.0) && Sol.PowerBalanceResidualW <= 1e-10 &&
        Sol.MaxKclResidualA <= 1e-10 && Sol.MaxKvlResidualV <= 1e-10,
        "C1_simple_V10_R2_MNA_KCL_KVL_power");
    Check(Sol.GroundNodesUsed.size() == 1 && Sol.GroundNodesUsed[0] == "n0", "C3_auto_ground_lexicographic");

    Circuit Series;
    Series.Nodes = {"n0", "n1", "n2"};
    Series.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n2", "n0", 10.0),
        E("r1", ECircuitElementType::Resistor, "n2", "n1", 2.0),
        E("r2", ECircuitElementType::Resistor, "n1", "n0", 3.0),
    };
    Check(SolveDcCircuit(Series, Sol, St) &&
        Near(Sol.NodeVoltagesV["n2"], 10.0) && Near(Sol.NodeVoltagesV["n1"], 6.0) &&
        Near(Sol.ResistorCurrentsA["r1"], 2.0) && Near(Sol.ResistorCurrentsA["r2"], 2.0) &&
        Near(Sol.ResistorPowersW["r1"], 8.0) && Near(Sol.ResistorPowersW["r2"], 12.0) &&
        Near(Sol.SourcePowerTotalDeliveredW, 20.0),
        "C1_series_divider_power_balance");

    Circuit CurrentDriven;
    CurrentDriven.Nodes = {"n0", "n1"};
    CurrentDriven.Elements = {
        E("i1", ECircuitElementType::CurrentSource, "n1", "n0", 1.0),
        E("r1", ECircuitElementType::Resistor, "n1", "n0", 2.0),
    };
    Check(SolveDcCircuit(CurrentDriven, Sol, St) &&
        Near(Sol.NodeVoltagesV["n1"], 2.0) && Near(Sol.ResistorPowersW["r1"], 2.0) &&
        Near(Sol.CurrentSourcePowersW["i1"], 2.0) && Near(Sol.CurrentSourceCurrentsA["i1"], 1.0),
        "C1_current_source_injection_sign_power");

    Circuit OpenV;
    OpenV.Nodes = {"n0", "n1"};
    OpenV.Elements = {E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 5.0)};
    Check(SolveDcCircuit(OpenV, Sol, St) && Near(Sol.NodeVoltagesV["n1"], 5.0) &&
        Near(Sol.VoltageSourceCurrentsA["v1"], 0.0) && Near(Sol.LoadDissipationW, 0.0) &&
        Near(Sol.SourcePowerTotalDeliveredW, 0.0), "C4_open_circuit_zero_current_power");

    Circuit OpenI;
    OpenI.Nodes = {"n0", "n1"};
    OpenI.Elements = {E("i1", ECircuitElementType::CurrentSource, "n1", "n0", 1.0)};
    Check(!SolveDcCircuit(OpenI, Sol, St) && St.Code == "REFUSED_CONTRADICTORY_IDEAL_SOURCES",
        "C6_open_current_source_inconsistent_refused");
    Circuit ZeroOpenI = OpenI;
    ZeroOpenI.Elements[0].Value = 0.0;
    Check(!SolveDcCircuit(ZeroOpenI, Sol, St) && St.Code == "REFUSED_SINGULAR_NETWORK",
        "C6_zero_open_current_source_singular_refused");

    Circuit Contradictory;
    Contradictory.Nodes = {"n0", "n1"};
    Contradictory.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 1.0),
        E("v2", ECircuitElementType::VoltageSource, "n1", "n0", 2.0),
    };
    Check(!SolveDcCircuit(Contradictory, Sol, St) && St.Code == "REFUSED_CONTRADICTORY_IDEAL_SOURCES",
        "C5_contradictory_parallel_voltage_sources_refused");

    Circuit Redundant;
    Redundant.Nodes = {"n0", "n1"};
    Redundant.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 5.0),
        E("v2", ECircuitElementType::VoltageSource, "n1", "n0", 5.0),
    };
    Check(!SolveDcCircuit(Redundant, Sol, St) && St.Code == "REFUSED_SINGULAR_IDEAL_SOURCE_LOOP",
        "C5_consistent_parallel_voltage_source_loop_singular_refused");

    Circuit Loop3;
    Loop3.Nodes = {"n0", "n1", "n2"};
    Loop3.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 1.0),
        E("v2", ECircuitElementType::VoltageSource, "n2", "n1", 2.0),
        E("v3", ECircuitElementType::VoltageSource, "n2", "n0", 4.0),
    };
    Check(!SolveDcCircuit(Loop3, Sol, St) && St.Code == "REFUSED_CONTRADICTORY_IDEAL_SOURCES",
        "C5_three_voltage_source_loop_contradictory_refused");

    Circuit TwoComponents;
    TwoComponents.Nodes = {"n0", "n1", "m0", "m1"};
    TwoComponents.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 5.0),
        E("r1", ECircuitElementType::Resistor, "n1", "n0", 5.0),
        E("v2", ECircuitElementType::VoltageSource, "m1", "m0", 3.0),
        E("r2", ECircuitElementType::Resistor, "m1", "m0", 1.0),
    };
    Check(SolveDcCircuit(TwoComponents, Sol, St) && Near(Sol.NodeVoltagesV["n1"], 5.0) &&
        Near(Sol.NodeVoltagesV["m1"], 3.0) && Near(Sol.LoadDissipationW, 14.0) &&
        Sol.GroundNodesUsed.size() == 2 && Sol.GroundNodesUsed[0] == "m0" && Sol.GroundNodesUsed[1] == "n0",
        "C3_two_components_one_reference_each_auto");

    Circuit ExplicitGround = TwoComponents;
    ExplicitGround.GroundNodes = {"n0", "m0"};
    Check(SolveDcCircuit(ExplicitGround, Sol, St) && Near(Sol.NodeVoltagesV["n1"], 5.0) &&
        Near(Sol.NodeVoltagesV["m1"], 3.0), "C3_explicit_ground_reference_ok");
    Circuit BadGrounds = TwoComponents;
    BadGrounds.GroundNodes = {"n0", "n1"};
    Check(!SolveDcCircuit(BadGrounds, Sol, St) && St.Code == "REFUSED_INVALID_REFERENCE_CONFIGURATION",
        "C3_two_grounds_same_component_refused");
    Circuit MissingGround = TwoComponents;
    MissingGround.GroundNodes = {"n0"};
    Check(!SolveDcCircuit(MissingGround, Sol, St) && St.Code == "REFUSED_INVALID_REFERENCE_CONFIGURATION",
        "C3_missing_component_ground_refused");

    Circuit BadUnknownNode;
    BadUnknownNode.Nodes = {"n0", "n1"};
    BadUnknownNode.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 5.0),
        E("r1", ECircuitElementType::Resistor, "n1", "n2", 2.0),
    };
    Check(!SolveDcCircuit(BadUnknownNode, Sol, St) && St.Code == "REFUSED_UNKNOWN_NODE",
        "C7_unknown_node_refused");
    Circuit UnusedNode;
    UnusedNode.Nodes = {"n0", "n1", "n2"};
    UnusedNode.Elements = {E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 5.0)};
    Check(!SolveDcCircuit(UnusedNode, Sol, St) && St.Code == "REFUSED_UNUSED_NODE",
        "C7_unused_node_refused");
    Circuit SelfLoop;
    SelfLoop.Nodes = {"n0", "n1"};
    SelfLoop.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 5.0),
        E("r1", ECircuitElementType::Resistor, "n1", "n1", 2.0),
    };
    Check(!SolveDcCircuit(SelfLoop, Sol, St) && St.Code == "REFUSED_INVALID_ELEMENT",
        "C7_self_loop_element_refused");
    Circuit BadR;
    BadR.Nodes = {"n0", "n1"};
    BadR.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", 5.0),
        E("r1", ECircuitElementType::Resistor, "n1", "n0", -1.0),
    };
    Check(!SolveDcCircuit(BadR, Sol, St) && St.Code == "REFUSED_NUMERIC_DOMAIN",
        "C7_negative_resistor_refused");
    Circuit BadV;
    BadV.Nodes = {"n0", "n1"};
    BadV.Elements = {
        E("v1", ECircuitElementType::VoltageSource, "n1", "n0", std::nan("")),
        E("r1", ECircuitElementType::Resistor, "n1", "n0", 2.0),
    };
    Check(!SolveDcCircuit(BadV, Sol, St) && St.Code == "REFUSED_NONFINITE",
        "C7_nonfinite_source_refused");
    Circuit DupId = BasicCircuit();
    DupId.Elements[1].Id = "v1";
    Check(!SolveDcCircuit(DupId, Sol, St) && St.Code == "REFUSED_INVALID_SOURCE_ID",
        "C7_duplicate_element_id_refused");
    Circuit Stale = BasicCircuit();
    Stale.Revision = 0;
    Check(!SolveDcCircuit(Stale, Sol, St) && St.Code == "REFUSED_INVALID_TOPOLOGY",
        "C7_invalid_revision_refused");

    // Coupling to existing verified thermal API (stateful FThermalSession / ApplyThermalEnergy).
    spf::FThermalSession Session;
    spf::FThermalOpStatus TSt;
    Check(spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) &&
        TSt.bOk, "C8_thermal_session_initialize_copper_catalogue");
    Check(SolveDcCircuit(Simple, Sol, St) && Near(Sol.ResistorPowersW["r1"], 50.0),
        "C8_solve_for_joule_heat");
    spf::FThermalStateView Before{}, After{}, After2{};
    spf::FThermalLedgerView Ledger{}, Ledger2{};
    const double Q = Sol.ResistorPowersW["r1"] * 0.01; // 0.5 J
    Check(spf::ApplyThermalEnergy(Session, Q, Before, After, Ledger, TSt) &&
        Ledger.bEnergyConserved && Near(Ledger.AppliedHeatJ, Q, 1e-6) &&
        After.TemperatureK > Before.TemperatureK, "C8_thermal_apply_joule_once_energy_ledger");
    Check(spf::ApplyThermalEnergy(Session, Q, Before, After2, Ledger2, TSt) &&
        Ledger2.bEnergyConserved && After2.TemperatureK > After.TemperatureK &&
        Near(After.InternalEnergyJ + Q, After2.InternalEnergyJ, 1e-4),
        "C8_second_step_no_temperature_reset_energy_conserved");

    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
