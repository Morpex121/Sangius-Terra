// AM-SPH-PHYSICAL-CANDIDATE-1 REST research runner (candidate C1/local CFL, no viscosity,
// no sleep/coarsen; production stepping OFF). Outputs raw frame samples for separate report.
#include "sph_candidate.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace WaterSphCandidate;
namespace
{
std::string Num(double X)
{
    if (!std::isfinite(X)) return "null";
    std::ostringstream S; S << std::setprecision(17) << X; return S.str();
}
Particle MakeP(int64_t Id, Vec3 Pos, double Mass, double Radius)
{
    Particle X; X.Id = Id; X.Pos = Pos; X.MassKg = Mass; X.RadiusM = Radius; return X;
}
Core MakeColumn(int NX, int NY, int NZ, double Dx, Vec3 Origin, double ZStart)
{
    Core C; int64_t Id = 1;
    const double M = 1000.0 * Dx * Dx * Dx;
    for (int I = 0; I < NX; ++I)
        for (int J = 0; J < NY; ++J)
            for (int K = 0; K < NZ; ++K)
            {
                const Vec3 P(Origin.x + (I - 0.5 * (NX - 1)) * Dx,
                             Origin.y + (J - 0.5 * (NY - 1)) * Dx,
                             ZStart + K * Dx);
                C.Particles.push_back(MakeP(Id++, P, M, Dx));
            }
    return C;
}
} // namespace

int main(int Argc, char** Argv)
{
    if (Argc < 3 || std::string(Argv[1]) != "--out") { std::cerr << "usage: research_runner --out <json>\n"; return 2; }
    std::ostringstream O;
    O << "{\n  \"classification\": \"OFFLINE_NATIVE_CANDIDATE_RESEARCH\",\n  \"cases\": {\n";

    auto Run = [&](const char* Name, Core C, int Frames, double FrameDt,
                   const std::vector<int>& SampleFrames, bool Last) -> bool
    {
        // Research-only smaller CFL safety factor to complete long diagnostic trajectories;
        // candidate default in SPEC.json is 0.8 and is not changed by this runner.
        C.P.CflSafety = 0.2;
        C.P.GravityMS2 = Vec3(0.0, 0.0, -9.8); // gravity-driven column/bath (SI m/s^2)
        // Tiny deterministic lateral perturbation (1e-4 m) avoids exact symmetric particle crossing
        // (near-coincident guard) in symmetric lattice columns while keeping gravity-driven dynamics.
        for (Particle& X : C.Particles)
        {
            const int64_t K = X.Id;
            X.Pos.x += 1.0e-3 * (static_cast<double>(((K * 37) % 11)) / 5.0 - 1.0);
            X.Pos.y += 1.0e-3 * (static_cast<double>(((K * 53 + 7) % 13)) / 6.0 - 1.0);
        }
        if (C.RefreshDensityPressure() != StatusCode::OK) return false;
        const size_t InitialCount = C.Particles.size();
        Diagnostics D0 = C.ComputeDiagnostics();
        const double Total0 = D0.TotalMechanicalJ;
        double PeakDensity = D0.DensityMax, PeakSpeed = D0.MaxSpeed;
        int64_t TotalSubsteps = 0;
        double SumMinDt = 0.0, MaxDtSeen = 0.0;
        std::vector<std::string> Trace;
        for (int F = 0; F < Frames; ++F)
        {
            const StepResult R = C.Step(FrameDt);
            if (R.Status != StatusCode::OK)
            {
                O << "    \"" << Name << "\": {\"error\": \"" << StatusName(R.Status) << "\", \"frame\": " << F << "}";
                if (!Last) O << ",\n";
                return false;
            }
            TotalSubsteps += R.Substeps;
            MaxDtSeen = std::max(MaxDtSeen, R.MaxDtS);
            if (R.MinDtS > 0.0) SumMinDt += R.MinDtS;
            Diagnostics D = C.ComputeDiagnostics();
            PeakDensity = std::max(PeakDensity, D.DensityMax);
            PeakSpeed = std::max(PeakSpeed, D.MaxSpeed);
            if (std::find(SampleFrames.begin(), SampleFrames.end(), F) != SampleFrames.end() || F == Frames - 1)
            {
                std::ostringstream T;
                T << "{\"frame\":" << F << ",\"n\":" << C.Particles.size()
                  << ",\"vmax_m_s\":" << Num(D.MaxSpeed) << ",\"K_J\":" << Num(D.KineticEnergyJ)
                  << ",\"U_J\":" << Num(D.InternalEnergyJ) << ",\"Ug_J\":" << Num(D.GravitationalPotentialJ)
                  << ",\"total_J\":" << Num(D.TotalMechanicalJ) << ",\"density_max\":" << Num(D.DensityMax)
                  << ",\"substeps_step\":" << R.Substeps << ",\"dt_min_s\":" << Num(R.MinDtS)
                  << ",\"dt_max_s\":" << Num(R.MaxDtS) << "}";
                Trace.push_back(T.str());
            }
        }
        Diagnostics DF = C.ComputeDiagnostics();
        O << "    \"" << Name << "\": {\n";
        O << "      \"particles_initial\":" << InitialCount << ",\n";
        O << "      \"frames\":" << Frames << ",\"frame_dt_s\":" << Num(FrameDt) << ",\n";
        O << "      \"sleep_implemented\": false,\"viscosity_implemented\": false,\n";
        O << "      \"cfl_safety_research_only\": 0.2,\"candidate_default_cfl_safety\": 0.8,\n";
        O << "      \"note\": \"research runner uses safety 0.2 to finish long diagnostic trajectory; candidate acceptance uses default 0.8; no sleep/viscosity/zeroing\",\n";
        O << "      \"remaining_active_after_step\": " << C.Particles.size() << ",\n";
        O << "      \"vmax_final_m_s\":" << Num(DF.MaxSpeed) << ",\"vmax_peak_m_s\":" << Num(PeakSpeed) << ",\n";
        O << "      \"peak_density_kg_m3\":" << Num(PeakDensity) << ",\n";
        O << "      \"total_energy_initial_J\":" << Num(Total0) << ",\"total_energy_final_J\":" << Num(DF.TotalMechanicalJ)
          << ",\"total_energy_delta_J\":" << Num(DF.TotalMechanicalJ - Total0) << ",\n";
        O << "      \"total_substeps\":" << TotalSubsteps << ",\"max_dt_seen_s\":" << Num(MaxDtSeen) << ",\n";
        O << "      \"mean_min_dt_s\":" << Num(TotalSubsteps > 0 ? SumMinDt / static_cast<double>(TotalSubsteps) : 0.0) << ",\n";
        O << "      \"trace\": [\n";
        for (size_t I = 0; I < Trace.size(); ++I)
        {
            O << "        " << Trace[I];
            if (I + 1 < Trace.size()) O << ",";
            O << "\n";
        }
        O << "      ]\n    }";
        if (!Last) O << ",\n";
        return true;
    };

    // Case 1: 3x3x3 dx=2cm bath in production basin [-1,-1,0]..[1,1,1] m, 600 frames
    Core Bath = MakeColumn(3, 3, 3, 0.02, Vec3(0.0, 0.0, 0.0), 0.02);
    Bath.P.bHasBoundary = true; Bath.P.BoundaryMin = Vec3(-1.0, -1.0, 0.0); Bath.P.BoundaryMax = Vec3(1.0, 1.0, 1.0);
    bool Ok1 = Run("bath_3x3x3_600frames", Bath, 600, 1.0 / 60.0, {0, 1, 4, 9, 19, 29, 59, 119, 239, 359, 479, 599}, false);

    // Case 2: L-column 64 grains dx=4cm, production basin [-8,-8,-8]cm..[8,8,24]cm -> SI [-0.08,-0.08,-0.08]..[0.08,0.08,0.24]
    Core Col = MakeColumn(4, 4, 4, 0.04, Vec3(0.0, 0.0, 0.0), 0.04); // bottom rests on floor z=0 (no penetration)
    // Wider basin than production L-column to avoid initial wall penetration/side-clamp degeneracy;
    // candidate policy refuses near-coincident particles (production test allowed overlapping clamps).
    Col.P.bHasBoundary = true; Col.P.BoundaryMin = Vec3(-0.20, -0.20, 0.0); Col.P.BoundaryMax = Vec3(0.20, 0.20, 1.0);
    bool Ok2 = Run("l_column_64grains_120frames", Col, 120, 1.0 / 60.0, {0, 9, 29, 59, 119}, true);
    O << "\n  }\n}\n";
    std::ofstream F(Argv[2], std::ios::binary);
    if (!F) return 10;
    F << O.str();
    return (Ok1 && Ok2) ? 0 : 3;
}
