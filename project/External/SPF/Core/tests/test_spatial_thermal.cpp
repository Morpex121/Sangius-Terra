#include "spf/SpatialThermal.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace
{
using namespace spf::em;
int Passed = 0, Failed = 0;
bool Near(double A, double B, double Tol = 1e-8) { return std::abs(A - B) <= Tol; }
void Check(bool b, const char* Name)
{
    if (b) { ++Passed; std::cout << "PASS " << Name << "\n"; }
    else { ++Failed; std::cout << "FAIL " << Name << "\n"; }
}
ThermalCellSpec CC(double T, double C = 1000.0, double mass = 1.0, double vol = 1e-3, double k = 1.0)
{
    ThermalCellSpec Cc; Cc.bConstantCapacity = true; Cc.MassKg = mass; Cc.VolumeM3 = vol;
    Cc.CFixtureJPerK = C; Cc.T0K = T; Cc.TminK = 1.0; Cc.TmaxK = 2000.0;
    Cc.bHasK = true; Cc.K_WPerMK = k; return Cc;
}
ThermalEdgeSpec EG(int I, int J, double G)
{
    ThermalEdgeSpec E; E.I = I; E.J = J; E.bExplicitG = true; E.G_WPerK = G; return E;
}
ThermalGraphProtocol Slab(int N, double T0, double T1, double G, double dt, int steps = 1)
{
    ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = steps; P.DtS = dt;
    for (int I = 0; I < N; ++I)
        P.Cells.push_back(CC(N == 2 ? (I == 0 ? T0 : T1) : T0 + (T1 - T0) * I / std::max(1, N - 1)));
    for (int I = 0; I + 1 < N; ++I) P.Edges.push_back(EG(I, I + 1, G));
    return P;
}
}

int main()
{
    EmStatus St; ThermalGraphResult R;
    // insulated two-cell conservation + analytic Euler
    {
        ThermalGraphProtocol P = Slab(2, 300.0, 400.0, 10.0, 10.0, 1);
        Check(SimulateThermalGraph(P, R, St) && R.bOk && Near(R.FinalTemperatureK[0], 310.0, 1e-9) &&
            Near(R.FinalTemperatureK[1], 390.0, 1e-9) &&
            Near(R.TotalInternalEnergyJ, R.InitialTotalInternalEnergyJ, 1e-8) &&
            Near(R.EnergyResidualJ, 0.0, 1e-9) && Near(R.CompensationJ, 0.0, 0.0) &&
            Near(R.ExternalReservoirEnergyChangeJ, 0.0, 1e-12), "TH_insulated_two_cell_conservation");
        P.DtS = 1.0; P.Steps = 10;
        SimulateThermalGraph(P, R, St);
        const double texp = 350.0 - 50.0 * std::exp(-2.0 * 10.0 * 10.0 / 1000.0);
        Check(R.bOk && std::abs(R.FinalTemperatureK[0] - texp) < 0.1 &&
            std::abs(R.FinalTemperatureK[1] - (700.0 - texp)) < 0.1, "TH_two_cell_exponential_approach");
        // no-op exact equilibrium
        ThermalGraphProtocol E = Slab(2, 300.0, 300.0, 10.0, 1.0, 3);
        Check(SimulateThermalGraph(E, R, St) && R.bOk && R.NoopSubsteps == 3 &&
            R.EdgeCountEvaluated == 0 && Near(R.EnergyResidualJ, 0.0, 0.0), "TH_uniform_equilibrium_noop_exact");
    }
    // steady layered slab analytic flux: T_hot left dirichlet, T_cold right dirichlet, 3 cells, G each = 1/R
    {
        ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = 1; P.DtS = 100.0;
        P.Cells = {CC(400.0), CC(350.0), CC(300.0)};
        P.Cells[0].T0K = 400.0; P.Cells[2].T0K = 300.0; P.Cells[1].T0K = 350.0;
        P.Cells[0].bHasK = false; P.Cells[1].bHasK = false; P.Cells[0].bHasK = false;
        // explicit G=2 W/K each; dirichlet ends; middle floating C=1000; steady T=350; heat flow 2*(400-350)=100W into middle, 100W out
        P.Edges = {EG(0, 1, 2.0), EG(1, 2, 2.0)};
        ThermalBcSpec B0; B0.Type = EThermalBcType::Dirichlet; B0.Cell = 0; B0.Value = 400.0;
        ThermalBcSpec B2; B2.Type = EThermalBcType::Dirichlet; B2.Cell = 2; B2.Value = 300.0;
        P.Bcs = {B0, B2};
        Check(SimulateThermalGraph(P, R, St) && R.bOk && Near(R.FinalTemperatureK[1], 350.0, 1e-9) &&
            Near(R.EnergyResidualJ, 0.0, 1e-9), "TH_steady_layered_slab_flux_balanced");
        // transient with one dirichlet hot and insulated far end -> total energy decreases/increases tracked
        ThermalGraphProtocol Q; Q.GraphType = EThermalGraphType::Slab1D; Q.Steps = 1; Q.DtS = 1.0;
        Q.Cells = {CC(300.0), CC(300.0)};
        Q.Edges = {EG(0, 1, 10.0)};
        ThermalBcSpec Bc; Bc.Type = EThermalBcType::Dirichlet; Bc.Cell = 0; Bc.Value = 300.0;
        Q.Bcs = {Bc};
        Q.Cells[1].T0K = 310.0;
        Check(SimulateThermalGraph(Q, R, St) && R.bOk &&
            R.ExternalDirichletReservoirChangeJ > 0.0 && Near(R.EnergyResidualJ, 0.0, 1e-9),
            "TH_dirichlet_reservoir_ledger");
    }
    // flux and prescribed temperature BC, source once, external reservoir sign
    {
        ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = 1; P.DtS = 10.0;
        P.Cells = {CC(300.0)};
        ThermalBcSpec B; B.Type = EThermalBcType::Flux; B.Cell = 0; B.Value = 100.0; B.AreaM2 = 1.0;
        P.Bcs = {B};
        Check(SimulateThermalGraph(P, R, St) && R.bOk && Near(R.FinalTemperatureK[0], 301.0, 1e-9) &&
            Near(R.ExternalFluxIntoCellsJ, 1000.0, 1e-9) &&
            Near(R.ExternalReservoirEnergyChangeJ, -1000.0, 1e-9) &&
            Near(R.EnergyResidualJ, 0.0, 1e-9), "TH_flux_neumann_external_reservoir_sign_once");
        ThermalGraphProtocol T; T.GraphType = EThermalGraphType::Slab1D; T.Steps = 1; T.DtS = 10.0;
        T.Cells = {CC(300.0)};
        ThermalBcSpec Bt; Bt.Type = EThermalBcType::PrescribedTemperature; Bt.Cell = 0; Bt.Value = 400.0;
        Bt.Extra = 10.0; Bt.AreaM2 = 1.0;
        T.Bcs = {Bt};
        Check(SimulateThermalGraph(T, R, St) && R.bOk && Near(R.FinalTemperatureK[0], 310.0, 1e-9) &&
            Near(R.ExternalReservoirEnergyChangeJ, -10000.0, 1e-9) &&
            Near(R.EnergyResidualJ, 0.0, 1e-9), "TH_prescribed_temperature_external_reservoir");
    }
    // heterogeneous series conductance halves + contact resistance; zero k insulation
    {
        ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = 1; P.DtS = 1.0;
        P.Cells = {CC(300.0, 1000.0, 1.0, 1e-3, 2.0), CC(400.0, 1000.0, 1.0, 1e-3, 4.0)};
        P.Cells[0].bHasK = true; P.Cells[1].bHasK = true;
        ThermalEdgeSpec E; E.I = 0; E.J = 1; E.bExplicitG = false; E.AreaM2 = 0.01;
        E.LengthIM = 0.1; E.LengthJM = 0.1; E.ContactM2KPerW = 0.02;
        P.Edges = {E};
        // R = 0.1/(2*2*0.01)+0.1/(2*4*0.01)+0.02/0.01 = 2.5+1.25+2=5.75 => G=0.173913
        const double Gexp = 1.0 / 5.75;
        SimulateThermalGraph(P, R, St);
        Check(R.bOk && Near(R.FinalTemperatureK[0], 300.0 + Gexp * 100.0 * 1.0 / 1000.0, 1e-8) &&
            Near(R.ExternalReservoirEnergyChangeJ, 0.0, 1e-12), "TH_heterogeneous_series_contact_conductance");
        ThermalGraphProtocol Z = P; Z.Cells[0].K_WPerMK = 0.0;
        Check(SimulateThermalGraph(Z, R, St) && R.bOk && Near(R.FinalTemperatureK[0], 300.0, 0.0) &&
            Near(R.FinalTemperatureK[1], 400.0, 0.0) && R.EdgeCountEvaluated == 0,
            "TH_zero_conductance_insulation");
        ThermalGraphProtocol U = P; U.Cells[0].bHasK = false;
        Check(!SimulateThermalGraph(U, R, St) && St.Code == "REFUSED_THERMAL_CONDUCTIVITY_UNKNOWN",
            "TH_refuse_unknown_conductivity_geometry");
    }
    // verified material Copper via existing thermal API + phase Water plateau repeated steps
    {
        ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = 1; P.DtS = 1.0;
        ThermalCellSpec A; A.bConstantCapacity = false; A.MaterialId = "Copper"; A.MassKg = 1.0; A.VolumeM3 = 1e-4;
        A.T0K = 300.0; A.TminK = 280.0; A.TmaxK = 400.0; A.bHasK = true; A.K_WPerMK = 400.0;
        ThermalCellSpec B = A; B.T0K = 320.0;
        P.Cells = {A, B};
        ThermalEdgeSpec E; E.I = 0; E.J = 1; E.AreaM2 = 0.01; E.LengthIM = 0.01; E.LengthJM = 0.01;
        P.Edges = {E};
        Check(SimulateThermalGraph(P, R, St) && R.bOk && std::abs(R.EnergyResidualJ) < 1e-3,
            "TH_verified_material_copper_ledger");
        Check(R.bOk && R.FinalTemperatureK[0] < 320.0 && R.FinalTemperatureK[0] > 300.0 &&
            R.FinalTemperatureK[1] > 300.0 && R.FinalTemperatureK[1] < 320.0 &&
            R.FinalPhase[0] == "Solid" && R.FinalPhase[1] == "Solid",
            "TH_verified_material_copper_exchange");
    }
    // Water phase plateau/latent heat through existing verified thermal API repeated steps
    {
        ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = 2; P.DtS = 1.0;
        ThermalCellSpec W; W.bConstantCapacity = false; W.MaterialId = "Water"; W.MassKg = 0.001; W.VolumeM3 = 1e-6;
        W.T0K = 273.0; W.TminK = 250.0; W.TmaxK = 400.0;
        P.Cells = {W};
        ThermalBcSpec B; B.Type = EThermalBcType::Flux; B.Cell = 0; B.Value = 100.0; B.AreaM2 = 1.0;
        P.Bcs = {B};
        ThermalGraphResult R2;
        Check(SimulateThermalGraph(P, R2, St) && R2.bOk && Near(R2.FinalTemperatureK[0], 273.0, 0.05) &&
            R2.FinalSolidFraction[0] < 1.0 && Near(R2.DeltaTotalInternalEnergyJ, 200.0, 0.5) &&
            std::abs(R2.EnergyResidualJ) < 1e-3,
            "TH_water_phase_plateau_repeated_steps_existing_thermal_api");
        ThermalGraphProtocol P4 = P; P4.Steps = 4;
        SimulateThermalGraph(P4, R2, St);
        Check(R2.bOk && R2.FinalTemperatureK[0] > 273.5 && R2.FinalPhase[0] == "Liquid" &&
            Near(R2.DeltaTotalInternalEnergyJ, 400.0, 0.5) && std::abs(R2.EnergyResidualJ) < 1e-3,
            "TH_water_latent_heat_crossing_to_liquid_ledger");
    }
    // stability auto-substep + budget refusal + invalid refusals
    {
        ThermalGraphProtocol P = Slab(2, 300.0, 400.0, 1000.0, 10.0, 1);
        Check(SimulateThermalGraph(P, R, St) && R.bOk && R.SubstepsPerStep > 1 &&
            Near(R.EnergyResidualJ, 0.0, 1e-8), "TH_explicit_stability_auto_substeps");
        ThermalGraphProtocol L = P; L.SubstepBudget = 1;
        Check(!SimulateThermalGraph(L, R, St) && St.Code == "REFUSED_DT_STABILITY_BUDGET",
            "TH_refuse_substep_budget");
        ThermalGraphProtocol X = P; X.Cells[0].MassKg = -1.0;
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "TH_refuse_negative_mass");
        X = P; X.DtS = 0.0;
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_NUMERIC_DOMAIN", "TH_refuse_dt_zero");
        X = P; X.Steps = 0;
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED", "TH_refuse_steps_budget");
        X = P; X.Cells[0].T0K = std::numeric_limits<double>::quiet_NaN();
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_NONFINITE", "TH_refuse_nonfinite");
        X = P; X.GraphType = EThermalGraphType::Unsupported;
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_UNSUPPORTED_GRAPH_TYPE", "TH_refuse_unsupported_graph");
        X = P; X.Cells[0].bConstantCapacity = false; X.Cells[0].MaterialId = "NoSuchMaterial";
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_UNKNOWN_MATERIAL", "TH_refuse_unknown_material");
        X = P; X.Edges.push_back(EG(0, 1, 1.0));
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_DUPLICATE_EDGE", "TH_refuse_duplicate_edge");
        X = P; X.Edges = {EG(0, 0, 1.0)};
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_SELF_EDGE", "TH_refuse_self_edge");
        X = P; ThermalBcSpec D; D.Type = EThermalBcType::Dirichlet; D.Cell = 0; D.Value = 350.0; X.Bcs = {D};
        Check(!SimulateThermalGraph(X, R, St) && St.Code == "REFUSED_DIRICHLET_INITIAL_MISMATCH",
            "TH_refuse_dirichlet_initial_mismatch");
    }
    // out-of-valid range / hidden clamp detection on verified material
    {
        ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = 1; P.DtS = 1.0;
        ThermalCellSpec A; A.bConstantCapacity = false; A.MaterialId = "Copper"; A.MassKg = 0.01; A.VolumeM3 = 1e-6;
        A.T0K = 300.0; A.TminK = 280.0; A.TmaxK = 400.0;
        P.Cells = {A};
        ThermalBcSpec B; B.Type = EThermalBcType::Flux; B.Cell = 0; B.Value = -1.0e9; B.AreaM2 = 1e6;
        P.Bcs = {B};
        Check(!SimulateThermalGraph(P, R, St) && St.Code == "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE",
            "TH_refuse_clamp_negative_energy_or_valid_range");
        ThermalGraphProtocol S = Slab(2, 300.0, 400.0, 10.0, 10.0, 1); S.Cells[0].TmaxK = 305.0;
        // initial below 305 valid; flux drives above -> refusal; use flux
        ThermalBcSpec Fb; Fb.Type = EThermalBcType::Flux; Fb.Cell = 0; Fb.Value = 1e6; Fb.AreaM2 = 1.0; S.Bcs = {Fb};
        Check(!SimulateThermalGraph(S, R, St) && St.Code == "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE",
            "TH_refuse_constant_C_out_of_range");
    }
    std::cout << (Failed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return Failed == 0 ? 0 : 1;
}
