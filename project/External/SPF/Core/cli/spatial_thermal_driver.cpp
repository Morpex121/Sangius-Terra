// Line-protocol driver for SPF-SPATIAL-THERMAL-CONDUCTION-1.
#include "spf/SpatialThermal.h"

#include <cmath>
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
void PrintStrVec(const char* Name, const std::vector<std::string>& V)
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
        if (Cmd != "cond") { BadProtocol(); continue; }
        std::string GType;
        int Steps = 0, SubBudget = 0, NC = 0, NE = 0, NB = 0;
        double Dt = 0.0;
        long long EdgeBudget = 0;
        if (!(In >> GType >> Steps)) { BadProtocol(); continue; }
        if (!ReadNumber(In, Dt) || !(In >> SubBudget >> EdgeBudget >> NC >> NE >> NB) || NC < 0 || NE < 0 || NB < 0)
        {
            BadProtocol(); continue;
        }
        ThermalGraphProtocol P;
        if (GType == "1d_slab") P.GraphType = EThermalGraphType::Slab1D;
        else if (GType == "2d_orthogonal") P.GraphType = EThermalGraphType::Orthogonal2D;
        else if (GType == "declared_graph") P.GraphType = EThermalGraphType::Declared;
        else if (GType == "bad") P.GraphType = EThermalGraphType::Bad;
        else P.GraphType = EThermalGraphType::Unsupported;
        P.Steps = Steps; P.DtS = Dt; P.SubstepBudget = SubBudget; P.EdgeEvalBudget = EdgeBudget;
        bool OkRead = true;
        for (int I = 0; I < NC && OkRead; ++I)
        {
            std::string Kind; int HasK = 0;
            if (!(In >> Kind >> HasK)) { OkRead = false; break; }
            ThermalCellSpec C;
            C.bConstantCapacity = (Kind == "cc");
            C.MaterialId = Kind;
            C.bHasK = (HasK != 0);
            double* Fields[] = {&C.MassKg, &C.VolumeM3, &C.CFixtureJPerK, &C.T0K, &C.TminK, &C.TmaxK, &C.K_WPerMK};
            for (double* F : Fields) if (!ReadNumber(In, *F)) { OkRead = false; break; }
            if (OkRead) P.Cells.push_back(C);
        }
        for (int I = 0; I < NE && OkRead; ++I)
        {
            ThermalEdgeSpec E; int HasG = 0;
            if (!(In >> E.I >> E.J >> HasG)) { OkRead = false; break; }
            E.bExplicitG = (HasG != 0);
            double* Fields[] = {&E.G_WPerK, &E.AreaM2, &E.LengthIM, &E.LengthJM, &E.ContactM2KPerW};
            for (double* F : Fields) if (!ReadNumber(In, *F)) { OkRead = false; break; }
            if (OkRead) P.Edges.push_back(E);
        }
        for (int I = 0; I < NB && OkRead; ++I)
        {
            std::string Type; ThermalBcSpec B;
            if (!(In >> Type >> B.Cell)) { OkRead = false; break; }
            if (Type == "flux") B.Type = EThermalBcType::Flux;
            else if (Type == "temp") B.Type = EThermalBcType::PrescribedTemperature;
            else if (Type == "dirichlet") B.Type = EThermalBcType::Dirichlet;
            else B.Type = EThermalBcType::Bad;
            double* Fields[] = {&B.Value, &B.Extra, &B.AreaM2};
            for (double* F : Fields) if (!ReadNumber(In, *F)) { OkRead = false; break; }
            if (OkRead) P.Bcs.push_back(B);
        }
        if (!OkRead) { BadProtocol(); continue; }
        ThermalGraphResult R; EmStatus St;
        const bool Ok = SimulateThermalGraph(P, R, St);
        PrintStatus(St);
        if (Ok)
        {
            std::cout << ",\"graph_type\":" << Quote(R.GraphType)
                      << ",\"cells\":" << R.Cells << ",\"edges\":" << R.Edges
                      << ",\"boundary_conditions\":" << R.BoundaryConditions
                      << ",\"steps\":" << R.Steps << ",\"dt_s\":" << R.DtS
                      << ",\"total_duration_s\":" << R.TotalDurationS
                      << ",\"substeps_per_step\":" << R.SubstepsPerStep
                      << ",\"substeps_total\":" << R.SubstepsTotal
                      << ",\"noop_substeps\":" << R.NoopSubsteps
                      << ",\"stable_dt_estimate_s\":";
            if (std::isfinite(R.StableDtEstimateS)) std::cout << R.StableDtEstimateS; else std::cout << "null";
            std::cout << ",\"stability_safety_factor\":" << R.StabilitySafetyFactor
                      << ",\"edge_count_evaluated\":" << R.EdgeCountEvaluated
                      << ",\"thermal_api_calls\":" << R.ThermalApiCalls
                      << ",\"cell_update_count\":" << R.CellUpdateCount
                      << ",\"initial_total_internal_energy_J\":" << R.InitialTotalInternalEnergyJ
                      << ",\"total_internal_energy_J\":" << R.TotalInternalEnergyJ
                      << ",\"delta_total_internal_energy_J\":" << R.DeltaTotalInternalEnergyJ
                      << ",\"external_reservoir_energy_change_J\":" << R.ExternalReservoirEnergyChangeJ
                      << ",\"external_flux_into_cells_J\":" << R.ExternalFluxIntoCellsJ
                      << ",\"external_prescribed_temperature_into_cells_J\":" << R.ExternalPrescribedTemperatureIntoCellsJ
                      << ",\"external_dirichlet_reservoir_change_J\":" << R.ExternalDirichletReservoirChangeJ
                      << ",\"edge_exchange_residual_J\":" << R.EdgeExchangeResidualJ
                      << ",\"max_step_energy_residual_J\":" << R.MaxStepEnergyResidualJ
                      << ",\"energy_residual_J\":" << R.EnergyResidualJ
                      << ",\"compensation_J\":" << R.CompensationJ;
            PrintVec("final_temperature_K", R.FinalTemperatureK);
            PrintVec("final_internal_energy_J", R.FinalInternalEnergyJ);
            PrintStrVec("final_phase", R.FinalPhase);
            PrintVec("final_solid_fraction", R.FinalSolidFraction);
        }
        std::cout << "}\n";
        std::cout.flush();
    }
    return 0;
}
