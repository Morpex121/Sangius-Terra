// Line-protocol demonstration/test driver for the C++17 electromechanical API.
#include "spf/Electromechanical.h"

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
            std::string Coord;
            ElectromechanicalProtocol P;
            double TimeS = 0.0;
            if (!(In >> Coord >> P.Q0 >> P.VPrescribed >> P.LambdaPm >> P.KFlux >> TimeS))
            {
                BadProtocol();
                continue;
            }
            if (Coord == "rotation") P.Coord = EElectroMechCoord::Rotation;
            else if (Coord == "translation") P.Coord = EElectroMechCoord::Translation;
            else { BadProtocol(); continue; }
            double Emf = 0, Vopen = 0, Q = 0, Lam = 0;
            EmStatus St;
            const bool Ok = OpenCircuitElectroMechEmf(P, TimeS, Emf, Vopen, Q, Lam, St);
            PrintStatus(St);
            if (Ok) std::cout << ",\"q\":" << Q << ",\"flux_linkage_Wb\":" << Lam
                              << ",\"emf_V\":" << Emf << ",\"terminal_voltage_open_V\":" << Vopen;
            std::cout << "}\n";
            std::cout.flush();
            continue;
        }
        if (Cmd != "simulate")
        {
            BadProtocol();
            continue;
        }
        ElectromechanicalProtocol P;
        int Steps = 0;
        double* Fields[] = {
            &P.DtS, &P.T0S, &P.Q0, &P.V0, &P.VPrescribed, &P.Mass, &P.L0, &P.L1, &P.Lq,
            &P.LambdaPm, &P.KFlux, &P.RCoil, &P.RLoad, &P.VApplied, &P.FConst, &P.Damp,
            &P.QMin, &P.QMax, &P.VMax, &P.I0};
        if (!(In >> Steps))
        {
            BadProtocol();
            continue;
        }
        P.Steps = Steps;
        std::string Coord, Mode;
        if (!(In >> Coord >> Mode) || (Coord != "rotation" && Coord != "translation") ||
            (Mode != "free" && Mode != "prescribed"))
        {
            BadProtocol();
            continue;
        }
        P.Coord = Coord == "rotation" ? EElectroMechCoord::Rotation : EElectroMechCoord::Translation;
        P.Mode = Mode == "free" ? EElectroMechMode::Free : EElectroMechMode::Prescribed;
        bool ReadOk = true;
        for (double* F : Fields) if (!ReadNumber(In, *F)) { ReadOk = false; break; }
        if (!ReadOk)
        {
            BadProtocol();
            continue;
        }
        ElectromechanicalResult R;
        EmStatus St;
        const bool Ok = SimulateElectromechanical(P, R, St);
        PrintStatus(St);
        if (Ok)
        {
            std::cout << ",\"steps_completed\":" << R.StepsCompleted << ",\"t_final_s\":" << R.TFinalS
                      << ",\"final_current_A\":" << R.FinalCurrentA
                      << ",\"final_velocity\":" << R.FinalVelocity
                      << ",\"final_q\":" << R.FinalQ
                      << ",\"final_flux_linkage_Wb\":" << R.FinalFluxLinkageWb
                      << ",\"final_Wmag_J\":" << R.FinalWmagJ
                      << ",\"final_kinetic_energy_J\":" << R.FinalKineticEnergyJ
                      << ",\"delta_Wmag_J\":" << R.DeltaWmagJ
                      << ",\"delta_K_J\":" << R.DeltaKJ
                      << ",\"Q_coil_total_J\":" << R.QCoilTotalJ
                      << ",\"Q_load_total_J\":" << R.QLoadTotalJ
                      << ",\"Q_total_loss_J\":" << R.QTotalLossJ
                      << ",\"W_source_total_J\":" << R.WSourceTotalJ
                      << ",\"W_em_mech_total_J\":" << R.WEMMechTotalJ
                      << ",\"W_mech_ext_free_total_J\":" << R.WMechExtFreeTotalJ
                      << ",\"external_mechanical_work_input_J\":" << R.ExternalMechanicalWorkInputJ
                      << ",\"external_mechanical_work_output_J\":" << R.ExternalMechanicalWorkOutputJ
                      << ",\"mechanical_work_out_to_load_J\":" << R.MechanicalWorkOutToLoadJ
                      << ",\"energy_residual_J\":" << R.EnergyResidualJ
                      << ",\"max_step_energy_residual_J\":" << R.MaxStepEnergyResidualJ
                      << ",\"compensation_J\":" << R.CompensationJ
                      << ",\"impulse_em_total\":" << R.ImpulseEMTotal
                      << ",\"impulse_ext_total\":" << R.ImpulseExtTotal
                      << ",\"generalized_momentum_initial\":" << R.GeneralizedMomentumInitial
                      << ",\"generalized_momentum_final\":" << R.GeneralizedMomentumFinal
                      << ",\"generalized_momentum_change\":" << R.GeneralizedMomentumChange
                      << ",\"momentum_balance_residual\":" << R.MomentumBalanceResidual
                      << ",\"external_anchored_holder_reaction_impulse\":" << R.ExternalAnchoredHolderReactionImpulse
                      << ",\"external_actuator_constraint_impulse\":" << R.ExternalActuatorConstraintImpulse
                      << ",\"lossless_electrical_R0\":" << (R.bLosslessElectR0 ? "true" : "false");
            std::vector<double> SI, SV, SQ, SQc, SQl, SWs, SExt, SWem, SRes;
            for (const auto& S : R.Steps)
            {
                SI.push_back(S.IAfterA); SV.push_back(S.VAfter); SQ.push_back(S.QAfter);
                SQc.push_back(S.QCoilJ); SQl.push_back(S.QLoadJ); SWs.push_back(S.WSourceJ);
                SExt.push_back(S.ExternalMechanicalWorkInputJ); SWem.push_back(S.WEMMechJ);
                SRes.push_back(S.EnergyResidualJ);
            }
            PrintVec("step_i_after_A", SI);
            PrintVec("step_v_after", SV);
            PrintVec("step_q_after", SQ);
            PrintVec("step_Q_coil_J", SQc);
            PrintVec("step_Q_load_J", SQl);
            PrintVec("step_W_source_J", SWs);
            PrintVec("step_external_mechanical_work_input_J", SExt);
            PrintVec("step_W_em_mech_J", SWem);
            PrintVec("step_energy_residual_J", SRes);
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
