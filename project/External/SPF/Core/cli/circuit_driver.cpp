// Line-protocol demonstration/test driver for the C++17 DC circuit API.
// One whitespace-token command per line; one JSON object per line.
#include "spf/Circuits.h"

#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;

std::string Quote(const std::string& S)
{
    std::ostringstream O;
    O << '"';
    for (char C : S)
    {
        if (C == '"' || C == '\\') O << '\\';
        O << C;
    }
    O << '"';
    return O.str();
}

void PrintStatus(const EmStatus& S)
{
    std::cout << "{\"status\":" << Quote(S.Code) << ",\"ok\":" << (S.bOk ? "true" : "false");
    if (!S.Message.empty()) std::cout << ",\"reason\":" << Quote(S.Message);
}

void PrintMap(const char* Name, const std::map<std::string, double>& M)
{
    std::cout << ",\"" << Name << "\":{";
    bool First = true;
    for (const auto& KV : M)
    {
        if (!First) std::cout << ",";
        First = false;
        std::cout << Quote(KV.first) << ":" << KV.second;
    }
    std::cout << "}";
}

void PrintScalar(const char* Name, double V)
{
    std::cout << ",\"" << Name << "\":" << V;
}

bool ReadFinite(std::istringstream& In, double& Out)
{
    if (!(In >> Out)) return false;
    return std::isfinite(Out) || !std::isfinite(Out); // permit NaN/Inf token to reach validation refusal
}
} // namespace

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
        if (Cmd != "solve")
        {
            PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "unknown command"});
            std::cout << "}\n";
            continue;
        }
        Circuit C;
        int Rev = 0;
        std::size_t NN = 0;
        if (!(In >> Rev) || !(In >> NN) || NN > kCircuitMaxNodes)
        {
            PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid header"});
            std::cout << "}\n";
            continue;
        }
        C.Revision = Rev;
        bool ParseOk = true;
        for (std::size_t I = 0; I < NN; ++I)
        {
            std::string N;
            if (!(In >> N)) { ParseOk = false; break; }
            C.Nodes.push_back(N);
        }
        std::size_t NG = 0;
        if (ParseOk && !(In >> NG)) ParseOk = false;
        for (std::size_t I = 0; ParseOk && I < NG; ++I)
        {
            std::string G;
            if (!(In >> G)) { ParseOk = false; break; }
            C.GroundNodes.push_back(G);
        }
        std::size_t NE = 0;
        if (ParseOk && !(In >> NE)) ParseOk = false;
        for (std::size_t I = 0; ParseOk && I < NE; ++I)
        {
            std::string Kind, Id, A, B;
            double Val = 0.0;
            if (!(In >> Kind >> Id >> A >> B >> Val)) { ParseOk = false; break; }
            CircuitElement E;
            E.Id = Id;
            E.NodeA = A;
            E.NodeB = B;
            E.Value = Val;
            if (Kind == "R") E.Type = ECircuitElementType::Resistor;
            else if (Kind == "V") E.Type = ECircuitElementType::VoltageSource;
            else if (Kind == "I") E.Type = ECircuitElementType::CurrentSource;
            else { ParseOk = false; break; }
            C.Elements.push_back(E);
        }
        if (!ParseOk)
        {
            PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid circuit tokens"});
            std::cout << "}\n";
            continue;
        }
        CircuitSolution Sol;
        EmStatus St;
        const bool Ok = SolveDcCircuit(C, Sol, St);
        PrintStatus(St);
        if (Ok)
        {
            std::cout << ",\"revision\":" << Sol.Revision
                      << ",\"unknown_count\":" << Sol.UnknownCount
                      << ",\"rank\":" << Sol.Rank;
            PrintMap("node_voltages_V", Sol.NodeVoltagesV);
            PrintMap("resistor_currents_A", Sol.ResistorCurrentsA);
            PrintMap("resistor_powers_W", Sol.ResistorPowersW);
            PrintMap("voltage_source_currents_A", Sol.VoltageSourceCurrentsA);
            PrintMap("voltage_source_powers_W", Sol.VoltageSourcePowersW);
            PrintMap("current_source_currents_A", Sol.CurrentSourceCurrentsA);
            PrintMap("current_source_powers_W", Sol.CurrentSourcePowersW);
            PrintScalar("load_dissipation_W", Sol.LoadDissipationW);
            PrintScalar("source_power_total_delivered_W", Sol.SourcePowerTotalDeliveredW);
            PrintScalar("power_balance_residual_W", Sol.PowerBalanceResidualW);
            PrintScalar("max_kcl_residual_A", Sol.MaxKclResidualA);
            PrintScalar("max_kvl_residual_V", Sol.MaxKvlResidualV);
            PrintScalar("solver_residual_max", Sol.SolverResidualMax);
            std::cout << ",\"ground_nodes_used\":[";
            for (std::size_t I = 0; I < Sol.GroundNodesUsed.size(); ++I)
            {
                if (I) std::cout << ",";
                std::cout << Quote(Sol.GroundNodesUsed[I]);
            }
            std::cout << "]";
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
