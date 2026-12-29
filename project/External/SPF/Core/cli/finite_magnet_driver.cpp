// Line-protocol demonstration/test driver for C++17 finite prescribed magnets.
#include "spf/FiniteMagnet.h"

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

bool ReadNumber(std::istringstream& In, double& Out)
{
    std::string Tok;
    if (!(In >> Tok)) return false;
    if (Tok == "nan" || Tok == "NaN" || Tok == "NAN") { Out = std::numeric_limits<double>::quiet_NaN(); return true; }
    if (Tok == "inf" || Tok == "Inf" || Tok == "INF") { Out = std::numeric_limits<double>::infinity(); return true; }
    if (Tok == "-inf" || Tok == "-Inf" || Tok == "-INF") { Out = -std::numeric_limits<double>::infinity(); return true; }
    char* End = nullptr;
    Out = std::strtod(Tok.c_str(), &End);
    return End != Tok.c_str() && *End == '\0';
}

void PrintVec(const char* Name, const double* V, int N)
{
    std::cout << ",\"" << Name << "\":[";
    for (int I = 0; I < N; ++I) { if (I) std::cout << ","; std::cout << V[I]; }
    std::cout << "]";
}

void PrintVec(const char* Name, const std::vector<double>& V)
{
    std::cout << ",\"" << Name << "\":[";
    for (std::size_t I = 0; I < V.size(); ++I) { if (I) std::cout << ","; std::cout << V[I]; }
    std::cout << "]";
}

void PrintIntVec(const char* Name, const std::vector<std::string>& V)
{
    std::cout << ",\"" << Name << "\":[";
    for (std::size_t I = 0; I < V.size(); ++I) { if (I) std::cout << ","; std::cout << Quote(V[I]); }
    std::cout << "]";
}

void BadProtocol()
{
    PrintStatus(EmStatus{false, "REFUSED_INVALID_PROTOCOL", "invalid arguments"});
    std::cout << "}\n";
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
        if (Cmd == "field" || Cmd == "pair" || Cmd == "cut" || Cmd == "badop")
        {
            FiniteMagnetProtocol P;
            P.Operation = (Cmd == "pair") ? 1 : 0;
            P.bCutOrStateTransfer = (Cmd == "cut");
            P.bInvalidProtocol = (Cmd == "badop");
            int N = 0;
            if (!(In >> N >> P.Point[0] >> P.Point[1] >> P.Point[2]))
            {
                BadProtocol(); continue;
            }
            if (N < 0 || N > 64) { BadProtocol(); continue; }
            bool ReadOk = true;
            for (int B = 0; B < N && ReadOk; ++B)
            {
                std::string Shape;
                if (!(In >> Shape)) { ReadOk = false; break; }
                FiniteMagnetBodyIn Body;
                if (Shape == "cylinder") Body.Shape = EFiniteMagnetShape::Cylinder;
                else if (Shape == "cuboid") Body.Shape = EFiniteMagnetShape::Cuboid;
                else Body.Shape = EFiniteMagnetShape::Unsupported;
                double* Fields[] = {&Body.D1, &Body.D2, &Body.D3, &Body.M_A_per_m,
                                    &Body.Center[0], &Body.Center[1], &Body.Center[2]};
                for (double* F : Fields) if (!ReadNumber(In, *F)) { ReadOk = false; break; }
                if (!ReadOk) break;
                Body.bHasRotation = true;
                for (int I = 0; I < 9; ++I)
                    if (!ReadNumber(In, Body.Rotation[I])) { ReadOk = false; break; }
                P.Bodies.push_back(Body);
            }
            if (!ReadOk) { BadProtocol(); continue; }
            if (Cmd == "pair")
            {
                FiniteMagnetPairResult R;
                EmStatus St;
                const bool Ok = EvaluateFiniteMagnetPair(P, R, St);
                PrintStatus(St);
                if (Ok)
                {
                    std::cout << ",\"operation\":\"pair\""
                              << ",\"interaction_energy_J\":" << R.InteractionEnergyJ;
                    PrintVec("force_on_a_N", R.ForceOnA_N.data(), 3);
                    PrintVec("force_on_b_N", R.ForceOnB_N.data(), 3);
                    PrintVec("torque_on_a_Nm", R.TorqueOnA_Nm.data(), 3);
                    PrintVec("torque_on_b_Nm", R.TorqueOnB_Nm.data(), 3);
                    PrintVec("total_torque_about_origin_Nm", R.TotalTorqueAboutOriginNm.data(), 3);
                    PrintVec("action_reaction_force_residual_N", R.ActionReactionForceResidualN.data(), 3);
                    PrintVec("torque_balance_residual_Nm", R.TorqueBalanceResidualNm.data(), 3);
                    std::cout << ",\"centers_m\":[[";
                    for (int J = 0; J < 3; ++J) { if (J) std::cout << ","; std::cout << R.CentersM[0][J]; }
                    std::cout << "],[";
                    for (int J = 0; J < 3; ++J) { if (J) std::cout << ","; std::cout << R.CentersM[1][J]; }
                    std::cout << "]]";
                    PrintVec("bounding_radii_m", R.BoundingRadiiM.data(), 2);
                    std::cout << ",\"bounding_gap_m\":" << R.BoundingGapM
                              << ",\"quadrature_nodes\":[" << R.QuadratureNodes[0] << "," << R.QuadratureNodes[1] << "]";
                }
            }
            else
            {
                FiniteMagnetFieldResult R;
                EmStatus St;
                const bool Ok = EvaluateFiniteMagnetField(P, R, St);
                PrintStatus(St);
                if (Ok)
                {
                    std::cout << ",\"operation\":\"field\"";
                    PrintVec("H_A_per_m", R.H_A_per_m.data(), 3);
                    PrintVec("B_T", R.B_T.data(), 3);
                    PrintIntVec("regions", R.Regions);
                    PrintVec("clearances_m", R.ClearancesM);
                    std::cout << ",\"bodies_count\":" << R.BodiesCount;
                }
            }
            std::cout << "}\n";
            std::cout.flush();
        }
        else
        {
            BadProtocol();
        }
    }
    return 0;
}
