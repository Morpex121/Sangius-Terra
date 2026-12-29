// Line-protocol demonstration/test driver for the C++17 eddy-current kernel.
#include "spf/EddyCurrent.h"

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

void PrintIntVec(const char* Name, const std::vector<int>& V)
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
        if (Cmd != "simulate")
        {
            BadProtocol();
            continue;
        }
        EddyProtocol P;
        int Steps = 0;
        std::string Mode, FluxMode, MotionKind;
        if (!(In >> Steps >> Mode >> FluxMode >> MotionKind))
        {
            BadProtocol();
            continue;
        }
        P.Steps = Steps;
        if (Mode == "time") P.Mode = EEddyMode::TimeFlux;
        else if (Mode == "motion") P.Mode = EEddyMode::PrescribedMotion;
        else if (Mode == "spatial") { P.bUnsupportedSpatial = true; P.Mode = EEddyMode::TimeFlux; }
        else { BadProtocol(); continue; }
        if (FluxMode == "constant") P.FluxMode = EEddyFluxMode::Constant;
        else if (FluxMode == "ramp") P.FluxMode = EEddyFluxMode::Ramp;
        else if (FluxMode == "sinusoid") P.FluxMode = EEddyFluxMode::Sinusoid;
        else { BadProtocol(); continue; }
        if (MotionKind == "translation") P.MotionKind = EEddyMotionKind::Translation;
        else if (MotionKind == "rotation") P.MotionKind = EEddyMotionKind::Rotation;
        else { BadProtocol(); continue; }
        double* Fields[] = {
            &P.DtS, &P.T0S, &P.LH, &P.RCoilOhm, &P.RLoadOhm, &P.I0,
            &P.Lambda0Wb, &P.LambdaRateWbPerS, &P.LambdaAmpWb, &P.LambdaOmegaRadS, &P.LambdaPhaseRad,
            &P.Q0, &P.VPrescribed, &P.QMin, &P.QMax, &P.VMax, &P.KFluxWbPerUnit, &P.LambdaPmWb};
        bool ReadOk = true;
        for (double* F : Fields) if (!ReadNumber(In, *F)) { ReadOk = false; break; }
        if (!ReadOk)
        {
            BadProtocol();
            continue;
        }
        EddyResult R;
        EmStatus St;
        const bool Ok = SimulateEddyCurrent(P, R, St);
        PrintStatus(St);
        if (Ok)
        {
            std::cout << ",\"steps_completed\":" << R.StepsCompleted
                      << ",\"t_final_s\":" << R.TFinalS
                      << ",\"final_current_A\":" << R.FinalCurrentA
                      << ",\"final_q\":" << R.FinalQ
                      << ",\"final_velocity\":" << R.FinalVelocity
                      << ",\"final_lambda_ext_Wb\":" << R.FinalLambdaExtWb
                      << ",\"final_flux_linkage_total_Wb\":" << R.FinalFluxLinkageTotalWb
                      << ",\"final_Wmag_J\":" << R.FinalWmagJ
                      << ",\"delta_Wmag_J\":" << R.DeltaWmagJ
                      << ",\"Q_coil_total_J\":" << R.QCoilTotalJ
                      << ",\"Q_load_total_J\":" << R.QLoadTotalJ
                      << ",\"Q_total_loss_J\":" << R.QTotalLossJ
                      << ",\"W_source_total_J\":" << R.WSourceTotalJ
                      << ",\"W_field_source_total_J\":" << R.WFieldSourceTotalJ
                      << ",\"external_mechanical_work_input_J\":" << R.ExternalMechanicalWorkInputJ
                      << ",\"external_mechanical_work_output_J\":" << R.ExternalMechanicalWorkOutputJ
                      << ",\"W_mech_out_by_field_total_J\":" << R.WMechOutByFieldTotalJ
                      << ",\"energy_residual_J\":" << R.EnergyResidualJ
                      << ",\"max_step_energy_residual_J\":" << R.MaxStepEnergyResidualJ
                      << ",\"compensation_J\":" << R.CompensationJ
                      << ",\"impulse_em_total\":" << R.ImpulseEmTotal
                      << ",\"external_actuator_constraint_impulse\":" << R.ExternalActuatorConstraintImpulse
                      << ",\"anchored_field_holder_reaction_impulse\":" << R.AnchoredFieldHolderReactionImpulse
                      << ",\"lossless_R0\":" << (R.bLosslessR0 ? "true" : "false")
                      << ",\"Q_coil_exact_zero_R0\":" << (R.bQCoilExactZeroR0 ? "true" : "false")
                      << ",\"Q_load_exact_zero_R0\":" << (R.bQLoadExactZeroR0 ? "true" : "false")
                      << ",\"closed_isolated_system\":" << (R.bClosedIsolatedSystem ? "true" : "false")
                      << ",\"closed_isolated_angular_momentum_claimed\":" << (R.bClosedIsolatedAngularMomentumClaimed ? "true" : "false")
                      << ",\"active_steps\":" << R.ActiveSteps
                      << ",\"idle_steps\":" << R.IdleSteps;
            std::vector<double> SIb, SIa, SE, SAvg, SQc, SQl, SWs, SWm, SF, SImp, SDW, SRes, SX;
            std::vector<int> SAct;
            for (const auto& S : R.Steps)
            {
                SIb.push_back(S.IBeforeA); SIa.push_back(S.IAfterA);
                SE.push_back(S.EmfUsedV); SAvg.push_back(S.AverageCurrentA);
                SQc.push_back(S.QCoilJ); SQl.push_back(S.QLoadJ);
                SWs.push_back(S.WSourceJ); SWm.push_back(S.ExternalMechanicalWorkInputJ);
                SF.push_back(S.ForceEm); SImp.push_back(S.ImpulseEm);
                SDW.push_back(S.DeltaWmagJ); SRes.push_back(S.EnergyResidualJ);
                SX.push_back(S.XOverTau); SAct.push_back(S.bActiveEvent ? 1 : 0);
            }
            PrintVec("step_i_before_A", SIb);
            PrintVec("step_i_after_A", SIa);
            PrintVec("step_emf_used_V", SE);
            PrintVec("step_average_current_A", SAvg);
            PrintVec("step_Q_coil_J", SQc);
            PrintVec("step_Q_load_J", SQl);
            PrintVec("step_W_source_J", SWs);
            PrintVec("step_external_mechanical_work_input_J", SWm);
            PrintVec("step_force_em", SF);
            PrintVec("step_impulse_em", SImp);
            PrintVec("step_delta_Wmag_J", SDW);
            PrintVec("step_energy_residual_J", SRes);
            PrintVec("step_x_Rt_over_L", SX);
            PrintIntVec("step_active_event", SAct);
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
