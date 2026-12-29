// Line-protocol driver for SPF-EM-FINITE-ENERGY-STORAGE-1.
#include "spf/FiniteStorage.h"

#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;
std::string Quote(const std::string& S)
{
    std::ostringstream O; O << '"';
    for (char C : S) { if (C == '"' || C == '\\') O << '\\'; O << C; }
    O << '"'; return O.str();
}
void PrintStatus(const EmStatus& S)
{
    std::cout << "{\"status\":" << Quote(S.Code) << ",\"ok\":" << (S.bOk ? "true" : "false");
    if (!S.Message.empty()) std::cout << ",\"reason\":" << Quote(S.Message);
}
bool ReadNumber(std::istringstream& In, double& Out)
{
    std::string T;
    if (!(In >> T)) return false;
    if (T == "nan" || T == "NaN" || T == "NAN") { Out = std::numeric_limits<double>::quiet_NaN(); return true; }
    if (T == "inf" || T == "Inf" || T == "INF") { Out = std::numeric_limits<double>::infinity(); return true; }
    if (T == "-inf" || T == "-Inf" || T == "-INF") { Out = -std::numeric_limits<double>::infinity(); return true; }
    char* E = nullptr; Out = std::strtod(T.c_str(), &E);
    return E != T.c_str() && *E == '\0';
}
void PrintVec(const char* Name, const std::vector<double>& V)
{
    std::cout << ",\"" << Name << "\":[";
    for (std::size_t I = 0; I < V.size(); ++I) { if (I) std::cout << ","; std::cout << V[I]; }
    std::cout << "]";
}
void BadProtocol()
{
    PrintStatus(EmStatus{false, "REFUSED_INVALID_PROTOCOL", "invalid arguments"});
    std::cout << "}\n";
}
}

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    std::string Line;
    while (std::getline(std::cin, Line))
    {
        std::istringstream In(Line);
        std::string Cmd;
        if (!(In >> Cmd) || Cmd.empty() || Cmd[0] == '#') continue;
        if (Cmd != "storage") { BadProtocol(); continue; }
        std::string Topo, Policy;
        int Steps = 0, Flags = 0;
        if (!(In >> Topo >> Steps)) { BadProtocol(); continue; }
        FiniteStorageProtocol P;
        if (Topo == "resistor") P.Topology = EFiniteTopology::Resistor;
        else if (Topo == "rc") P.Topology = EFiniteTopology::RC;
        else if (Topo == "rl") P.Topology = EFiniteTopology::RL;
        else if (Topo == "rlc") P.Topology = EFiniteTopology::RLC;
        else if (Topo == "bad") P.Topology = EFiniteTopology::Bad;
        else P.Topology = EFiniteTopology::Unsupported;
        P.Steps = Steps;
        double* Fields[] = {&P.DtS, &P.ECapacityJ, &P.EAvailableJ, &P.VocV, &P.RintOhm,
                            &P.ImaxA, &P.PterminalMaxW, &P.RcoilOhm, &P.RloadOhm,
                            &P.LH, &P.CF, &P.Q0C, &P.I0A};
        bool OkRead = true;
        for (double* F : Fields) if (!ReadNumber(In, *F)) { OkRead = false; break; }
        if (!OkRead || !(In >> Policy >> Flags))
        {
            BadProtocol(); continue;
        }
        if (Policy == "event") P.DepletionPolicy = EFiniteDepletionPolicy::EventSplitResistorOnly;
        else if (Policy == "rollback") P.DepletionPolicy = EFiniteDepletionPolicy::Rollback;
        else P.DepletionPolicy = EFiniteDepletionPolicy::Bad;
        P.bRecharge = (Flags & 1) != 0;
        P.bBatteryChemistry = (Flags & 2) != 0;
        P.bE2Motor = (Flags & 4) != 0;
        P.bExternalInput = (Flags & 8) != 0;
        FiniteStorageResult R; EmStatus St;
        const bool Ok = SimulateFiniteStorage(P, R, St);
        PrintStatus(St);
        if (!Ok && R.bHasAdmissibleInterval)
            std::cout << ",\"admissible_interval_s\":" << R.AdmissibleIntervalS;
        if (Ok)
        {
            std::cout << ",\"topology\":" << Quote(R.Topology)
                      << ",\"steps\":" << R.Steps << ",\"dt_s\":" << R.DtS
                      << ",\"total_duration_s\":" << R.TotalDurationS
                      << ",\"E_capacity_J\":" << R.ECapacityJ
                      << ",\"initial_reservoir_energy_J\":" << R.InitialReservoirEnergyJ
                      << ",\"final_reservoir_energy_J\":" << R.FinalReservoirEnergyJ
                      << ",\"delta_reservoir_energy_J\":" << R.DeltaReservoirEnergyJ
                      << ",\"V_oc_V\":" << R.VocV << ",\"R_int_ohm\":" << R.RintOhm
                      << ",\"R_coil_ohm\":" << R.RcoilOhm << ",\"R_load_ohm\":" << R.RloadOhm
                      << ",\"R_total_ohm\":" << R.RtotalOhm
                      << ",\"L_H\":" << R.LH << ",\"C_F\":" << R.CF
                      << ",\"final_q_C\":" << R.FinalQC << ",\"final_i_A\":" << R.FinalIA
                      << ",\"initial_circuit_stored_energy_J\":" << R.InitialCircuitStoredEnergyJ
                      << ",\"final_circuit_stored_energy_J\":" << R.FinalCircuitStoredEnergyJ
                      << ",\"delta_circuit_stored_energy_J\":" << R.DeltaCircuitStoredEnergyJ
                      << ",\"final_terminal_current_A\":" << R.FinalTerminalCurrentA
                      << ",\"final_terminal_voltage_V\":" << R.FinalTerminalVoltageV
                      << ",\"final_terminal_power_W\":" << R.FinalTerminalPowerW
                      << ",\"W_source_oc_total_J\":" << R.WSourceOcTotalJ
                      << ",\"W_terminal_total_J\":" << R.WTerminalTotalJ
                      << ",\"Q_internal_total_J\":" << R.QInternalTotalJ
                      << ",\"Q_coil_total_J\":" << R.QCoilTotalJ
                      << ",\"Q_load_total_J\":" << R.QLoadTotalJ
                      << ",\"Q_circuit_resistive_total_J\":" << R.QCircuitResistiveTotalJ
                      << ",\"reservoir_balance_residual_J\":" << R.ReservoirBalanceResidualJ
                      << ",\"full_ledger_residual_J\":" << R.FullLedgerResidualJ
                      << ",\"source_work_residual_J\":" << R.SourceWorkResidualJ
                      << ",\"circuit_terminal_residual_J\":" << R.CircuitTerminalResidualJ
                      << ",\"max_step_ledger_residual_J\":" << R.MaxStepLedgerResidualJ
                      << ",\"compensation_J\":" << R.CompensationJ
                      << ",\"depleted_event_split\":" << (R.bDepletedEventSplit ? "true" : "false")
                      << ",\"depleted_at_time_s\":" << (R.bHasDepletedAtTime ? std::to_string(R.DepletedAtTimeS) : std::string("null"))
                      << ",\"active_duration_total_s\":" << R.ActiveDurationTotalS
                      << ",\"requested_duration_total_s\":" << R.RequestedDurationTotalS;
            std::vector<double> S1, S2, S3, S4, S5, S6, S7, S8, S9, S10;
            for (const auto& S : R.StepsDetail)
            {
                S1.push_back(S.EAfterJ); S2.push_back(S.DeltaReservoirEnergyJ);
                S3.push_back(S.WSourceOcJ); S4.push_back(S.WTerminalJ);
                S5.push_back(S.QInternalJ); S6.push_back(S.QLoadJ);
                S7.push_back(S.DeltaCircuitStoredEnergyJ); S8.push_back(S.FullLedgerResidualJ);
                S9.push_back(S.TerminalCurrentA); S10.push_back(S.QC);
            }
            PrintVec("step_E_after_J", S1); PrintVec("step_delta_reservoir_J", S2);
            PrintVec("step_W_source_oc_J", S3); PrintVec("step_W_terminal_J", S4);
            PrintVec("step_Q_internal_J", S5); PrintVec("step_Q_load_J", S6);
            PrintVec("step_delta_circuit_stored_J", S7); PrintVec("step_full_ledger_residual_J", S8);
            PrintVec("step_terminal_current_A", S9); PrintVec("step_q_C", S10);
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
