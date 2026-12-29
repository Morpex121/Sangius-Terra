// Line-protocol demonstration/test driver for C++17 magnetic material response.
#include "spf/MagneticMaterials.h"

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
    if (T == "nan" || T == "NaN") { Out = std::numeric_limits<double>::quiet_NaN(); return true; }
    if (T == "inf" || T == "Inf") { Out = std::numeric_limits<double>::infinity(); return true; }
    if (T == "-inf" || T == "-Inf") { Out = -std::numeric_limits<double>::infinity(); return true; }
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
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    std::string Line;
    while (std::getline(std::cin, Line))
    {
        std::istringstream In(Line);
        std::string OpTok, ModelTok;
        if (!(In >> OpTok >> ModelTok) || OpTok.empty() || OpTok[0] == '#')
        {
            continue;
        }
        MagMaterialProtocol P;
        if (OpTok == "rev_point") P.Operation = EMagMaterialOp::RevPoint;
        else if (OpTok == "rev_history") P.Operation = EMagMaterialOp::RevHistory;
        else if (OpTok == "hyst_history") P.Operation = EMagMaterialOp::HystHistory;
        else if (OpTok == "cut") P.Operation = EMagMaterialOp::Cut;
        else if (OpTok == "catalog") P.Operation = EMagMaterialOp::Catalog;
        else if (OpTok == "temperature_dependence") P.Operation = EMagMaterialOp::TempDependence;
        else if (OpTok == "couple_finite_magnet") P.Operation = EMagMaterialOp::Couple;
        else if (OpTok == "badop") P.Operation = EMagMaterialOp::Bad;
        else { BadProtocol(); continue; }
        if (ModelTok == "linear") P.Model = EMagMaterialModel::Linear;
        else if (ModelTok == "tanh") P.Model = EMagMaterialModel::Tanh;
        else if (ModelTok == "play") P.Model = EMagMaterialModel::Play;
        else P.Model = EMagMaterialModel::Bad;
        double* Fields[] = {&P.NDemag, &P.VolumeM3, &P.TemperatureK, &P.TempMinK, &P.TempMaxK,
                            &P.Chi, &P.Ms, &P.Hs};
        bool OkRead = true;
        for (double* F : Fields) if (!ReadNumber(In, *F)) { OkRead = false; break; }
        int NW = 0, NR = 0, NHist = 0;
        if (!OkRead || !(In >> NW >> NR >> NHist) || NW < 0 || NW > 1000 || NR < 0 || NR > 1000 || NHist < 0 || NHist > 20000)
        {
            BadProtocol(); continue;
        }
        for (int I = 0; I < NW && OkRead; ++I) { double V; if (!ReadNumber(In, V)) OkRead = false; else P.Weights.push_back(V); }
        for (int I = 0; I < NR && OkRead; ++I) { double V; if (!ReadNumber(In, V)) OkRead = false; else P.Thresholds.push_back(V); }
        for (int I = 0; I < NHist && OkRead; ++I) { double V; if (!ReadNumber(In, V)) OkRead = false; else P.History.push_back(V); }
        if (!OkRead) { BadProtocol(); continue; }
        MagMaterialResult R; EmStatus St;
        const bool Ok = SimulateMagneticMaterial(P, R, St);
        PrintStatus(St);
        if (Ok)
        {
            std::cout << ",\"operation\":" << Quote(R.Operation) << ",\"model\":" << Quote(R.Model)
                      << ",\"N_demag\":" << R.NDemag << ",\"volume_m3\":" << R.VolumeM3
                      << ",\"temperature_K\":" << R.TemperatureK
                      << ",\"final_H_applied_A_per_m\":" << R.FinalHApplied
                      << ",\"final_H_int_A_per_m\":" << R.FinalHInt
                      << ",\"final_M_A_per_m\":" << R.FinalM
                      << ",\"final_B_T\":" << R.FinalB
                      << ",\"final_magnetic_moment_Am2\":" << R.FinalMomentAm2
                      << ",\"final_polarization_T\":" << R.FinalPolarizationT
                      << ",\"final_H_demag_A_per_m\":" << R.FinalHDemag
                      << ",\"final_material_energy_J\":" << R.FinalMaterialEnergyJ
                      << ",\"final_demag_energy_J\":" << R.FinalDemagEnergyJ
                      << ",\"final_total_stored_energy_J\":" << R.FinalTotalStoredEnergyJ
                      << ",\"final_material_coenergy_J\":" << R.FinalCoenergyJ
                      << ",\"delta_material_energy_J\":" << R.DeltaMaterialEnergyJ
                      << ",\"delta_demag_energy_J\":" << R.DeltaDemagEnergyJ
                      << ",\"delta_total_stored_energy_J\":" << R.DeltaTotalStoredEnergyJ
                      << ",\"W_source_total_J\":" << R.WSourceTotalJ
                      << ",\"Q_diss_total_J\":" << R.QDissTotalJ
                      << ",\"energy_residual_J\":" << R.EnergyResidualJ
                      << ",\"max_step_energy_residual_J\":" << R.MaxStepEnergyResidualJ
                      << ",\"max_solver_residual\":" << R.MaxSolverResidual
                      << ",\"max_solver_iterations\":" << R.MaxSolverIterations
                      << ",\"compensation_J\":" << R.CompensationJ
                      << ",\"hysteresis_loss\":" << R.HysteresisLoss;
            PrintVec("final_play_states_A_per_m", R.FinalPlayStates);
            std::vector<double> Sa, Sh, Sm, Sb, Sw, Sq, Sr, Si, Sd, Sme, Sde, Ste, Sdme, Sdem, Sdt, Smx;
            for (const auto& S : R.Steps)
            {
                Sa.push_back(S.HApplied); Sh.push_back(S.HInt); Sm.push_back(S.M); Sb.push_back(S.B);
                Sw.push_back(S.WSourceJ); Sq.push_back(S.QDissJ); Sr.push_back(S.EnergyResidualJ);
                Si.push_back(S.IntegralHintDBJ); Sd.push_back(S.MaxPlayDelta);
                Sme.push_back(S.MaterialEnergyJ); Sde.push_back(S.DemagEnergyJ); Ste.push_back(S.TotalStoredEnergyJ);
                Sdme.push_back(S.DeltaMaterialEnergyJ); Sdem.push_back(S.DeltaDemagEnergyJ); Sdt.push_back(S.DeltaTotalStoredJ);
                Smx.push_back(S.MomentAm2);
            }
            PrintVec("step_H_applied_A_per_m", Sa); PrintVec("step_H_int_A_per_m", Sh);
            PrintVec("step_M_A_per_m", Sm); PrintVec("step_B_T", Sb);
            PrintVec("step_W_source_J", Sw); PrintVec("step_Q_diss_J", Sq);
            PrintVec("step_energy_residual_J", Sr); PrintVec("step_integral_Hint_dB_J", Si);
            PrintVec("step_max_play_delta_A_per_m", Sd); PrintVec("step_material_energy_J", Sme);
            PrintVec("step_demag_energy_J", Sde); PrintVec("step_total_stored_energy_J", Ste);
            PrintVec("step_delta_material_energy_J", Sdme); PrintVec("step_delta_demag_energy_J", Sdem);
            PrintVec("step_delta_total_stored_energy_J", Sdt); PrintVec("step_magnetic_moment_Am2", Smx);
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
