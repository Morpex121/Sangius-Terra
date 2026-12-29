// Line-protocol driver for SPF-EM-RLC-DYNAMICS-REFERENCE-1.
#include "spf/RLC.h"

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
        if (Cmd != "rlc") { BadProtocol(); continue; }
        std::string Topo;
        int Steps = 0, Flag = 0, NEvents = 0;
        if (!(In >> Topo >> Steps)) { BadProtocol(); continue; }
        RlcProtocol P;
        if (Topo == "rc") P.Topology = ERlcTopology::RC;
        else if (Topo == "rl") P.Topology = ERlcTopology::RL;
        else if (Topo == "rlc") P.Topology = ERlcTopology::RLC;
        else if (Topo == "bad") P.Topology = ERlcTopology::Bad;
        else P.Topology = ERlcTopology::Unsupported;
        P.Steps = Steps;
        double* Fields[] = {&P.DtS, &P.RCoilOhm, &P.RLoadOhm, &P.LH, &P.CF,
                            &P.Q0C, &P.I0A, &P.VoltageInitialV};
        bool OkRead = true;
        for (double* F : Fields) if (!ReadNumber(In, *F)) { OkRead = false; break; }
        if (!OkRead || !(In >> Flag >> NEvents) || NEvents < 0 || NEvents > 10000)
        {
            BadProtocol(); continue;
        }
        P.bTopologyEvent = (Flag != 0);
        for (int I = 0; I < NEvents && OkRead; ++I)
        {
            RlcEvent Ev;
            if (!ReadNumber(In, Ev.TimeS) || !ReadNumber(In, Ev.VoltageV)) OkRead = false;
            else P.Events.push_back(Ev);
        }
        if (!OkRead) { BadProtocol(); continue; }
        RlcResult R; EmStatus St;
        const bool Ok = SimulateRlc(P, R, St);
        PrintStatus(St);
        if (Ok)
        {
            std::cout << ",\"topology\":" << Quote(R.Topology)
                      << ",\"steps\":" << R.Steps << ",\"dt_s\":" << R.DtS
                      << ",\"total_duration_s\":" << R.TotalDurationS
                      << ",\"R_coil_ohm\":" << R.RCoilOhm << ",\"R_load_ohm\":" << R.RLoadOhm
                      << ",\"R_total_ohm\":" << R.RTotalOhm
                      << ",\"L_H\":" << R.LH << ",\"C_F\":" << R.CF
                      << ",\"final_source_voltage_V\":" << R.FinalSourceVoltageV
                      << ",\"final_q_C\":" << R.FinalQC << ",\"final_i_A\":" << R.FinalIA
                      << ",\"final_v_C_V\":" << R.FinalVCV
                      << ",\"final_capacitor_voltage_V\":" << R.FinalVCV
                      << ",\"final_flux_linkage_Wb\":" << R.FinalFluxLinkageWb
                      << ",\"final_stored_energy_J\":" << R.FinalStoredEnergyJ
                      << ",\"initial_stored_energy_J\":" << R.InitialStoredEnergyJ
                      << ",\"delta_stored_energy_J\":" << R.DeltaStoredEnergyJ
                      << ",\"W_source_total_J\":" << R.WSourceTotalJ
                      << ",\"Q_total_J\":" << R.QTotalJ
                      << ",\"Q_coil_total_J\":" << R.QCoilTotalJ
                      << ",\"Q_load_total_J\":" << R.QLoadTotalJ
                      << ",\"energy_residual_J\":" << R.EnergyResidualJ
                      << ",\"max_step_energy_residual_J\":" << R.MaxStepEnergyResidualJ
                      << ",\"compensation_J\":" << R.CompensationJ
                      << ",\"max_abs_current_A\":" << R.MaxAbsCurrentA
                      << ",\"substeps\":" << R.Substeps
                      << ",\"state_transition_calls\":" << R.StateTransitionCalls;
            std::vector<double> Sq, Si, Sw, Sqy, Sqc, Sql, Sdu, Sres;
            for (const auto& S : R.StepsDetail)
            {
                Sq.push_back(S.QEndC); Si.push_back(S.IEndA);
                Sw.push_back(S.WSourceJ); Sqy.push_back(S.QTotalJ);
                Sqc.push_back(S.QCoilJ); Sql.push_back(S.QLoadJ);
                Sdu.push_back(S.DeltaStoredEnergyJ); Sres.push_back(S.EnergyResidualJ);
            }
            PrintVec("step_q_C", Sq); PrintVec("step_i_A", Si);
            PrintVec("step_W_source_J", Sw); PrintVec("step_Q_total_J", Sqy);
            PrintVec("step_Q_coil_J", Sqc); PrintVec("step_Q_load_J", Sql);
            PrintVec("step_delta_stored_energy_J", Sdu); PrintVec("step_energy_residual_J", Sres);
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
