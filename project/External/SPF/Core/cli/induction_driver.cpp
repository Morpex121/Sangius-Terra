// Line-protocol demonstration/test driver for the C++17 induction API.
#include "spf/Induction.h"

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

void PrintVec(const char* Name, const std::vector<double>& V)
{
    std::cout << ",\"" << Name << "\":[";
    for (std::size_t I = 0; I < V.size(); ++I)
    {
        if (I) std::cout << ",";
        std::cout << V[I];
    }
    std::cout << "]";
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

void ReadMat(std::vector<std::vector<double>>& M, std::istringstream& In, int N)
{
    for (int I = 0; I < N; ++I)
        for (int J = 0; J < N; ++J)
            if (!ReadNumber(In, M[I][J])) throw std::runtime_error("matrix token");
}

void BadProtocol()
{
    PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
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
        if (Cmd == "open_circuit")
        {
            double Rate = 0.0;
            if (!(In >> Rate))
            {
                BadProtocol();
                continue;
            }
            double Emf = 0, Vopen = 0;
            EmStatus St;
            const bool Ok = OpenCircuitEmf(Rate, Emf, Vopen, St);
            PrintStatus(St);
            if (Ok) std::cout << ",\"emf_V\":" << Emf << ",\"terminal_voltage_open_V\":" << Vopen;
            std::cout << "}\n";
            std::cout.flush();
            continue;
        }
        if (Cmd != "simulate")
        {
            BadProtocol();
            continue;
        }
        InductionProtocol P;
        int Steps = 0, N = 0;
        std::string ModeStr, OriginStr;
        if (!(In >> Steps >> N >> P.DtS >> P.T0S >> ModeStr >> P.LambdaOmegaRadS >> OriginStr) ||
            N < 1 || N > kInductionMaxCoils)
        {
            BadProtocol();
            continue;
        }
        P.Steps = Steps;
        if (ModeStr == "constant") P.LambdaMode = EInductionLambdaMode::Constant;
        else if (ModeStr == "ramp") P.LambdaMode = EInductionLambdaMode::Ramp;
        else if (ModeStr == "sinusoid") P.LambdaMode = EInductionLambdaMode::Sinusoid;
        else { BadProtocol(); continue; }
        if (OriginStr == "time") P.LambdaOrigin = EInductionLambdaOrigin::ExternalTimeField;
        else if (OriginStr == "motion") P.LambdaOrigin = EInductionLambdaOrigin::PrescribedMotion;
        else { BadProtocol(); continue; }
        auto ReadVec = [&](std::vector<double>& V) -> bool
        {
            V.assign(N, 0.0);
            for (int I = 0; I < N; ++I) if (!ReadNumber(In, V[I])) return false;
            return true;
        };
        try
        {
            if (!ReadVec(P.Rdiag) || !ReadVec(P.I0) || !ReadVec(P.Vconst) || !ReadVec(P.Lambda0) ||
                !ReadVec(P.LambdaRate) || !ReadVec(P.LambdaAmp) || !ReadVec(P.LambdaPhase))
            {
                BadProtocol();
                continue;
            }
            P.L0.assign(N, std::vector<double>(N, 0.0));
            P.DLdt.assign(N, std::vector<double>(N, 0.0));
            ReadMat(P.L0, In, N);
            ReadMat(P.DLdt, In, N);
        }
        catch (...)
        {
            BadProtocol();
            continue;
        }
        InductionResult R;
        EmStatus St;
        const bool Ok = SimulateInduction(P, R, St);
        PrintStatus(St);
        if (Ok)
        {
            std::cout << ",\"steps_completed\":" << R.StepsCompleted
                      << ",\"t_final_s\":" << R.TFinalS;
            PrintVec("final_current_A", R.FinalCurrentA);
            PrintVec("final_flux_linkage_Wb", R.FinalFluxLinkageWb);
            std::cout << ",\"final_Wmag_J\":" << R.FinalWmagJ
                      << ",\"delta_Wmag_J\":" << R.DeltaWmagJ
                      << ",\"Q_Joule_total_J\":" << R.QJouleTotalJ
                      << ",\"W_port_source_total_J\":" << R.WPortSourceTotalJ
                      << ",\"W_ext_field_source_into_total_J\":" << R.WExtFieldSourceIntoTotalJ
                      << ",\"W_mech_out_by_field_total_J\":" << R.WMechOutByFieldTotalJ
                      << ",\"external_mechanical_input_total_J\":" << R.ExternalMechanicalInputTotalJ
                      << ",\"energy_residual_J\":" << R.EnergyResidualJ
                      << ",\"max_step_energy_residual_J\":" << R.MaxStepEnergyResidualJ
                      << ",\"max_solver_residual\":" << R.MaxSolverResidual
                      << ",\"lossless_R0_confirmed\":" << (R.bLosslessR0 ? "true" : "false")
                      << ",\"compensation_J\":" << R.CompensationJ;
            std::cout << ",\"step_i_after_A\":[";
            for (std::size_t S = 0; S < R.Steps.size(); ++S)
            {
                if (S) std::cout << ",";
                std::cout << "[";
                for (std::size_t J = 0; J < R.Steps[S].IAfterA.size(); ++J)
                {
                    if (J) std::cout << ",";
                    std::cout << R.Steps[S].IAfterA[J];
                }
                std::cout << "]";
            }
            std::cout << "],\"step_Q_Joule_J\":[";
            for (std::size_t S = 0; S < R.Steps.size(); ++S)
            {
                if (S) std::cout << ",";
                std::cout << R.Steps[S].QJouleJ;
            }
            std::cout << "],\"step_delta_Wmag_J\":[";
            for (std::size_t S = 0; S < R.Steps.size(); ++S)
            {
                if (S) std::cout << ",";
                std::cout << R.Steps[S].DeltaWmagJ;
            }
            std::cout << "],\"step_W_mech_J\":[";
            for (std::size_t S = 0; S < R.Steps.size(); ++S)
            {
                if (S) std::cout << ",";
                std::cout << R.Steps[S].WMechOutByFieldJ;
            }
            std::cout << "],\"step_energy_residual_J\":[";
            for (std::size_t S = 0; S < R.Steps.size(); ++S)
            {
                if (S) std::cout << ",";
                std::cout << R.Steps[S].EnergyResidualJ;
            }
            std::cout << "]";
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
