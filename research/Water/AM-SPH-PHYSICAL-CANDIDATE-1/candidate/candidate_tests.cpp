// AM-SPH-PHYSICAL-CANDIDATE-1 standalone native tests (C++17, no UE, no external deps).
#include "sph_candidate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace WaterSphCandidate;
namespace
{
constexpr double Pi = 3.141592653589793238462643383279502884;

std::string Num(double X)
{
    if (!std::isfinite(X)) return "null";
    std::ostringstream S;
    S << std::setprecision(17) << X;
    return S.str();
}

struct ParticleSnapshot
{
    std::vector<Particle> Parts;
    bool SameAs(const std::vector<Particle>& O) const
    {
        if (Parts.size() != O.size()) return false;
        for (size_t I = 0; I < Parts.size(); ++I)
        {
            const Particle& A = Parts[I];
            const Particle& B = O[I];
            if (A.Id != B.Id) return false;
            auto EqV = [](const Vec3& X, const Vec3& Y) { return X.x == Y.x && X.y == Y.y && X.z == Y.z; };
            if (!EqV(A.Pos, B.Pos) || !EqV(A.Vel, B.Vel)) return false;
            if (A.MassKg != B.MassKg || A.RadiusM != B.RadiusM ||
                A.DensityKgM3 != B.DensityKgM3 || A.PressurePa != B.PressurePa) return false;
        }
        return true;
    }
};

Particle MakeP(int64_t Id, Vec3 Pos, Vec3 Vel, double Mass, double Radius,
               double Rho = 0.0, double Press = 0.0)
{
    Particle X;
    X.Id = Id; X.Pos = Pos; X.Vel = Vel; X.MassKg = Mass; X.RadiusM = Radius;
    X.DensityKgM3 = Rho; X.PressurePa = Press;
    return X;
}

Core MakeLattice(int NX, int NY, int NZ, double Dx, double Spacing,
                 bool bCenter = true, double VelAmp = 0.0)
{
    Core C;
    int64_t Id = 1;
    const double M = 1000.0 * Dx * Dx * Dx;
    for (int I = 0; I < NX; ++I)
        for (int J = 0; J < NY; ++J)
            for (int K = 0; K < NZ; ++K)
            {
                Vec3 P((I - (bCenter ? 0.5 * (NX - 1) : 0.0)) * Dx * Spacing,
                       (J - (bCenter ? 0.5 * (NY - 1) : 0.0)) * Dx * Spacing,
                       (K - (bCenter ? 0.5 * (NZ - 1) : 0.0)) * Dx * Spacing);
                Vec3 V(0.0, 0.0, 0.0);
                if (VelAmp != 0.0)
                {
                    V = Vec3(((I + J + K) % 2 ? 1.0 : -1.0) * VelAmp, 0.0, 0.0);
                }
                C.Particles.push_back(MakeP(Id++, P, V, M, Dx));
            }
    return C;
}

double ComputeUFor(const Params& P, const std::vector<Particle>& Parts)
{
    Core T; T.P = P; T.Particles = Parts;
    T.P.GravityMS2 = Vec3();
    if (T.RefreshDensityPressure() != StatusCode::OK) return std::numeric_limits<double>::quiet_NaN();
    return T.InternalEnergyJ();
}

std::string EmitFixtures()
{
    std::ostringstream O;
    O << "{\n  \"classification\": \"OFFLINE_NATIVE_CANDIDATE\",\n  \"model\": \"C1_C2_localCFL\",\n  \"fixtures\": {\n";
    bool FirstFixture = true;
    auto StartFixture = [&](const char* Name, Core& C)
    {
        if (!FirstFixture) O << ",\n";
        FirstFixture = false;
        O << "    \"" << Name << "\": {\n";
        const PolicyResult Pol = C.EvaluateState();
        C.P.CflSafety = 1.0;
        const StatusCode St = C.RefreshDensityPressure();
        std::vector<double> Rho, Press;
        for (const Particle& X : C.Particles) { Rho.push_back(X.DensityKgM3); Press.push_back(X.PressurePa); }
        std::vector<Vec3> Accel;
        C.ComputeAcceleration(Rho, Press, Accel, nullptr);
        O << "      \"policy_status\": \"" << StatusName(Pol.Status) << "\",\n";
        O << "      \"refresh_status\": \"" << StatusName(St) << "\",\n";
        O << "      \"particles\": [\n";
        for (size_t I = 0; I < C.Particles.size(); ++I)
        {
            const Particle& X = C.Particles[I];
            O << "        {\"id\": " << X.Id
              << ", \"pos\": [" << Num(X.Pos.x) << ", " << Num(X.Pos.y) << ", " << Num(X.Pos.z) << "]"
              << ", \"vel\": [" << Num(X.Vel.x) << ", " << Num(X.Vel.y) << ", " << Num(X.Vel.z) << "]"
              << ", \"mass\": " << Num(X.MassKg) << ", \"radius\": " << Num(X.RadiusM)
              << ", \"rho\": " << Num(X.DensityKgM3) << ", \"pressure\": " << Num(X.PressurePa)
              << ", \"accel\": [" << Num(Accel[I].x) << ", " << Num(Accel[I].y) << ", " << Num(Accel[I].z) << "]}";
            if (I + 1 < C.Particles.size()) O << ",";
            O << "\n";
        }
        O << "      ]\n    }";
    };
    // F1: two equal-H grains different masses/velocities
    {
        Core C;
        C.Particles.push_back(MakeP(1, Vec3(-0.008, 0.002, -0.001), Vec3(0.12, -0.03, 0.05), 0.008, 0.02));
        C.Particles.push_back(MakeP(2, Vec3(0.009, -0.003, 0.002), Vec3(-0.07, 0.04, 0.01), 0.012, 0.02));
        StartFixture("F1_equal_H_diff_mass", C);
    }
    // F2: compressed 3x3x3 uniform fine patch
    {
        Core C = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.15);
        StartFixture("F2_compressed_3x3x3", C);
    }
    // F3: separate noninteracting classes (fine r=.02, coarse r=.04, gap d=.20 > maxH=.08)
    {
        Core C;
        C.Particles.push_back(MakeP(1, Vec3(0.0, 0.0, 0.0), Vec3(0.01, 0.0, 0.0), 0.008, 0.02));
        C.Particles.push_back(MakeP(2, Vec3(0.20, 0.0, 0.0), Vec3(0.0, -0.02, 0.0), 0.064, 0.04));
        StartFixture("F3_separate_classes_gap", C);
    }
    O << "\n  }\n}\n";
    return O.str();
}

int RunTests(const std::string& OutPath)
{
    std::ostringstream O;
    O << "{\n  \"gate\": \"AM-SPH-PHYSICAL-CANDIDATE-1\",\n  \"classification\": \"OFFLINE_NATIVE_CANDIDATE\",\n  \"tests\": {\n";
    bool FirstTest = true;
    auto TestHeader = [&](const char* Id)
    {
        if (!FirstTest) O << ",\n";
        FirstTest = false;
        O << "    \"" << Id << "\": {";
    };
    auto TestFooter = [&](bool Pass, const std::string& Details)
    {
        O << "\"pass\": " << (Pass ? "true" : "false") << ", \"details\": " << Details << "}";
    };

    // ---------- T1 policy ----------
    bool T1 = true;
    {
        Core C;
        C.Particles.push_back(MakeP(1, Vec3(-0.01, 0.11, 0.07), Vec3(), 0.008, 0.02, 111.0, 222.0));
        C.Particles.push_back(MakeP(2, Vec3(0.02, 0.11, 0.07), Vec3(), 0.064, 0.04, 333.0, 444.0));
        const ParticleSnapshot Before{C.Particles};
        const PolicyResult Pol = C.EvaluateState();
        const StepResult St = C.Step(1.0e-4);
        const bool bMixedRefused = Pol.Status == StatusCode::MIXED_RESOLUTION_UNSUPPORTED &&
                                   Pol.Conflicts.size() == 1 && Pol.AffectedIds.size() == 2;
        const bool bStepRefused = St.Status == StatusCode::MIXED_RESOLUTION_UNSUPPORTED;
        T1 = T1 && bMixedRefused && bStepRefused && Before.SameAs(C.Particles);

        Core Gap;
        Gap.Particles.push_back(MakeP(1, Vec3(0.0, 0.0, 0.0), Vec3(), 0.008, 0.02));
        Gap.Particles.push_back(MakeP(2, Vec3(0.08, 0.0, 0.0), Vec3(), 0.064, 0.04));
        const PolicyResult GapSt = Gap.EvaluateState();
        Gap.Particles[1].Pos = Vec3(0.08 * (1.0 - 1.0e-9), 0.0, 0.0);
        const PolicyResult CloseSt = Gap.EvaluateState();
        Core Same;
        Same.Particles.push_back(MakeP(1, Vec3(0.0, 0.0, 0.0), Vec3(), 0.008, 0.02));
        Same.Particles.push_back(MakeP(2, Vec3(0.04, 0.0, 0.0), Vec3(), 0.008, 0.02));
        const PolicyResult SameSt = Same.EvaluateState();
        Core Tol;
        Tol.Particles.push_back(MakeP(1, Vec3(0.0, 0.0, 0.0), Vec3(), 0.008, 0.5));
        Tol.Particles.push_back(MakeP(2, Vec3(0.1, 0.0, 0.0), Vec3(), 0.008, 0.50000000025));
        const PolicyResult TolSt = Tol.EvaluateState();
        Core Mid;
        Mid.Particles.push_back(MakeP(1, Vec3(0.0, 0.0, 0.0), Vec3(10.0, 0.0, 0.0), 0.008, 0.02));
        Mid.Particles.push_back(MakeP(2, Vec3(0.09, 0.0, 0.0), Vec3(-10.0, 0.0, 0.0), 0.064, 0.04));
        const PolicyResult MidBefore = Mid.EvaluateState();
        const ParticleSnapshot MidSnap{Mid.Particles};
        const StepResult MidStep = Mid.Step(0.01);
        const bool bMidRefused = MidBefore.Status == StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP &&
                                 MidStep.Status == StatusCode::MIXED_RESOLUTION_UNSUPPORTED &&
                                 !MidStep.Conflicts.empty() && MidSnap.SameAs(Mid.Particles) &&
                                 MidStep.Substeps == 0 && MidStep.RemainingS == 0.01;
        const bool bTol = TolSt.Status == StatusCode::UNIFORM_INTERACTION_SUPPORTED;
        bool bInv = true;
        Core E1; bInv = bInv && E1.EvaluateState().Status == StatusCode::INVALID_INPUT; // empty
        E1.Particles.push_back(MakeP(1, Vec3(), Vec3(), 0.008, 0.02));
        E1.Particles.push_back(MakeP(1, Vec3(0.05, 0, 0), Vec3(), 0.008, 0.02));
        bInv = bInv && E1.EvaluateState().Status == StatusCode::INVALID_INPUT; // duplicate id
        Core E2; E2.Particles.push_back(MakeP(1, Vec3(), Vec3(), 0.0, 0.02));
        bInv = bInv && E2.EvaluateState().Status == StatusCode::INVALID_INPUT; // mass <=0
        Core E3; E3.Particles.push_back(MakeP(1, Vec3(), Vec3(), 0.008, 0.02));
        E3.Particles.push_back(MakeP(2, Vec3(1e-10, 0, 0), Vec3(), 0.008, 0.02));
        bInv = bInv && E3.EvaluateState().Status == StatusCode::REFUSED_NEAR_COINCIDENT_PARTICLES;
        Core E4; E4.P.MaxParticles = 1;
        E4.Particles.push_back(MakeP(1, Vec3(), Vec3(), 0.008, 0.02));
        E4.Particles.push_back(MakeP(2, Vec3(0.05, 0, 0), Vec3(), 0.008, 0.02));
        bInv = bInv && E4.EvaluateState().Status == StatusCode::BUDGET_EXCEEDED;
        const bool bBoundary = GapSt.Status == StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP &&
                               CloseSt.Status == StatusCode::MIXED_RESOLUTION_UNSUPPORTED &&
                               SameSt.Status == StatusCode::UNIFORM_INTERACTION_SUPPORTED;
        T1 = T1 && bInv && bBoundary && bTol && bMidRefused;
        std::ostringstream D;
        D << "{\"mixed_conflicts\":" << Pol.Conflicts.size()
          << ",\"mixed_status\":\"" << StatusName(Pol.Status) << "\""
          << ",\"step_status\":\"" << StatusName(St.Status) << "\""
          << ",\"state_unchanged\":" << (Before.SameAs(C.Particles) ? "true" : "false")
          << ",\"gap_status\":\"" << StatusName(GapSt.Status) << "\""
          << ",\"close_status\":\"" << StatusName(CloseSt.Status) << "\""
          << ",\"same_boundary_status\":\"" << StatusName(SameSt.Status) << "\""
          << ",\"tolerance_same_class_status\":\"" << StatusName(TolSt.Status) << "\""
          << ",\"mid_step_refusal_status\":\"" << StatusName(MidStep.Status) << "\""
          << ",\"mid_step_refused_state_unchanged\":" << (bMidRefused ? "true" : "false")
          << ",\"invalid_cases_ok\":" << (bInv ? "true" : "false") << "}";
        TestHeader("T1_policy_refusals_gap_boundary_invalid");
        TestFooter(T1, D.str());
    }

    // ---------- T2 kernel/EOS ----------
    {
        const double H = 1.0;
        const int NSeg = 20000;
        const double Dr = H / NSeg;
        double Integral = 0.0;
        for (int I = 0; I <= NSeg; ++I)
        {
            const double R = I * Dr;
            const double W = Core::Poly6W(R, H);
            const double F = W * R * R;
            const double Weight = (I == 0 || I == NSeg) ? 1.0 : ((I % 2) ? 4.0 : 2.0);
            Integral += Weight * F;
        }
        Integral *= 4.0 * Pi * Dr / 3.0;
        const bool bNorm = std::fabs(Integral - 1.0) <= 1.0e-5;

        const double HH = 0.04;
        const Vec3 X0(0.003, -0.002, 0.001);
        const Vec3 G = Core::Poly6Grad(X0, HH);
        double FD[3];
        const double Eps = 1.0e-7;
        for (int Ax = 0; Ax < 3; ++Ax)
        {
            Vec3 E; if (Ax == 0) E.x = Eps; else if (Ax == 1) E.y = Eps; else E.z = Eps;
            const double WP = Core::Poly6W((X0 + E).size(), HH);
            const double WM = Core::Poly6W((X0 - E).size(), HH);
            FD[Ax] = (WP - WM) / (2.0 * Eps);
        }
        const Vec3 FDF(FD[0], FD[1], FD[2]);
        const double GradRel = (G - FDF).size() / std::max(FDF.size(), 1.0e-300);
        const bool bGrad = GradRel <= 1.0e-5;

        Params P;
        const double Rho = 1050.0;
        const double D = 1.0e-3;
        const double DpFD = (Core::Pressure(P, Rho + D) - Core::Pressure(P, Rho - D)) / (2.0 * D);
        const double DpExact = Core::DpDrho(P, Rho);
        const double EosRel = std::fabs(DpFD - DpExact) / std::max(std::fabs(DpExact), 1.0e-300);
        const bool bEos = EosRel <= 1.0e-6;

        const double DuFD = (Core::SpecificInternalEnergy(P, Rho + D) - Core::SpecificInternalEnergy(P, Rho - D)) / (2.0 * D);
        const double DuExact = Core::Pressure(P, Rho) / (Rho * Rho);
        const double URel = std::fabs(DuFD - DuExact) / std::max(std::fabs(DuExact), 1.0e-300);
        const bool bU = URel <= 1.0e-6;
        std::ostringstream Det;
        Det << "{\"poly6_integral\":" << Num(Integral) << ",\"grad_rel_error\":" << Num(GradRel)
            << ",\"eos_dpdrho_rel_error\":" << Num(EosRel) << ",\"u_prime_rel_error\":" << Num(URel) << "}";
        TestHeader("T2_kernel_eos_normalization_derivatives");
        TestFooter(bNorm && bGrad && bEos && bU, Det.str());
    }

    // ---------- T4 conservation ----------
    {
        Core C = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.12);
        if (C.RefreshDensityPressure() != StatusCode::OK) return 2;
        Diagnostics B = C.ComputeDiagnostics();
        const std::vector<Particle> MassBefore = C.Particles;
        bool bFinite = true;
        for (int S = 0; S < 20; ++S)
        {
            const StepResult R = C.Step(1.0e-4);
            if (R.Status != StatusCode::OK) { bFinite = false; break; }
        }
        Diagnostics A = C.ComputeDiagnostics();
        bool bMassExact = C.Particles.size() == MassBefore.size();
        for (size_t I = 0; I < C.Particles.size() && bMassExact; ++I)
            bMassExact = C.Particles[I].MassKg == MassBefore[I].MassKg;
        const double PScale = std::max({1.0, B.LinearMomentum.size(), A.LinearMomentum.size()});
        const double LScale = std::max({1.0, B.AngularMomentum.size(), A.AngularMomentum.size()});
        const double PDrift = (A.LinearMomentum - B.LinearMomentum).size() / PScale;
        const double LDrift = (A.AngularMomentum - B.AngularMomentum).size() / LScale;
        const double MassErr = std::fabs(A.MassKg - B.MassKg);
        const bool Pass = bFinite && bMassExact && MassErr == 0.0 && PDrift <= 1.0e-12 && LDrift <= 1.0e-12;
        std::ostringstream Det;
        Det << "{\"mass_error_kg\":" << Num(MassErr) << ",\"mass_fields_exact\":" << (bMassExact ? "true" : "false")
            << ",\"momentum_drift_rel\":" << Num(PDrift) << ",\"angular_drift_rel\":" << Num(LDrift)
            << ",\"P_initial\":" << Num(B.LinearMomentum.size()) << ",\"L_initial\":" << Num(B.AngularMomentum.size()) << "}";
        TestHeader("T4_conservation_mass_momentum_angular");
        TestFooter(Pass, Det.str());
    }

    // ---------- T5 discrete work + FD force ----------
    {
        Core Pw;
        Pw.Particles.push_back(MakeP(1, Vec3(-0.008, 0.002, -0.001), Vec3(0.12, -0.03, 0.05), 0.008, 0.02));
        Pw.Particles.push_back(MakeP(2, Vec3(0.009, -0.003, 0.002), Vec3(-0.07, 0.04, 0.01), 0.012, 0.02));
        const PowerResidual PR = Pw.ComputePowerResidual();
        const bool bPower = PR.NormalizedResidual <= 1.0e-10;

        Params Par;
        Core Fd;
        Fd.Particles.push_back(MakeP(1, Vec3(-0.008, 0.002, -0.001), Vec3(), 0.008, 0.02));
        Fd.Particles.push_back(MakeP(2, Vec3(0.009, -0.003, 0.002), Vec3(), 0.012, 0.02));
        Params CP = Fd.P;
        CP.GravityMS2 = Vec3();
        Fd.P = CP;
        if (Fd.RefreshDensityPressure() != StatusCode::OK) return 3;
        std::vector<double> Rho, Press;
        for (const Particle& X : Fd.Particles) { Rho.push_back(X.DensityKgM3); Press.push_back(X.PressurePa); }
        std::vector<Vec3> Acc;
        if (Fd.ComputeAcceleration(Rho, Press, Acc, nullptr) != StatusCode::OK) return 3;
        const std::vector<Particle> Base = Fd.Particles;
        double MaxErr = 0.0, MaxScale = 1.0;
        const double Eps = 1.0e-6;
        for (size_t I = 0; I < Base.size(); ++I)
        {
            const Vec3 Force = Acc[I] * Base[I].MassKg;
            for (int Ax = 0; Ax < 3; ++Ax)
            {
                std::vector<Particle> Plus = Base, Minus = Base;
                if (Ax == 0) { Plus[I].Pos.x += Eps; Minus[I].Pos.x -= Eps; }
                else if (Ax == 1) { Plus[I].Pos.y += Eps; Minus[I].Pos.y -= Eps; }
                else { Plus[I].Pos.z += Eps; Minus[I].Pos.z -= Eps; }
                const double UP = ComputeUFor(Fd.P, Plus);
                const double UM = ComputeUFor(Fd.P, Minus);
                const double FDC = (UP - UM) / (2.0 * Eps);
                const double FComp = (Ax == 0) ? Force.x : (Ax == 1) ? Force.y : Force.z;
                MaxErr = std::max(MaxErr, std::fabs(FDC + FComp)); // F_i = -dU/dx_i
                MaxScale = std::max({MaxScale, std::fabs(FComp), std::fabs(FDC)});
            }
        }
        const double FdRel = MaxErr / MaxScale;
        const bool Pass = bPower && FdRel <= 1.0e-6;
        std::ostringstream Det;
        Det << "{\"power_kinetic_W\":" << Num(PR.KineticPowerW)
            << ",\"power_internal_rate_W\":" << Num(PR.InternalEnergyRateW)
            << ",\"power_residual_W\":" << Num(PR.ResidualW)
            << ",\"power_normalized_residual\":" << Num(PR.NormalizedResidual)
            << ",\"fd_force_energy_rel_error\":" << Num(FdRel) << "}";
        TestHeader("T5_discrete_work_power_identity_fd_force");
        TestFooter(Pass, Det.str());
    }

    // ---------- T6 convergence / energy ----------
    {
        const double Horizon = 4.0e-3;
        const double Dts[3] = {4.0e-4, 2.0e-4, 1.0e-4};
        double AbsErr[3] = {0.0, 0.0, 0.0};
        double RawDE[3] = {0.0, 0.0, 0.0};
        double FinalK[3] = {0.0, 0.0, 0.0}, FinalU[3] = {0.0, 0.0, 0.0};
        bool bOk = true;
        for (int L = 0; L < 3; ++L)
        {
            Core C = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.05);
            if (C.RefreshDensityPressure() != StatusCode::OK) { bOk = false; break; }
            const Diagnostics D0 = C.ComputeDiagnostics();
            const int Steps = static_cast<int>(std::llround(Horizon / Dts[L]));
            for (int S = 0; S < Steps; ++S)
            {
                const StepResult R = C.Step(Dts[L]);
                if (R.Status != StatusCode::OK) { bOk = false; break; }
            }
            if (!bOk) break;
            const Diagnostics D1 = C.ComputeDiagnostics();
            RawDE[L] = D1.TotalMechanicalJ - D0.TotalMechanicalJ;
            AbsErr[L] = std::fabs(RawDE[L]);
            FinalK[L] = D1.KineticEnergyJ;
            FinalU[L] = D1.InternalEnergyJ;
        }
        auto Order = [](double ECoarse, double EFine)
        {
            if (EFine <= 1.0e-300 || ECoarse <= 1.0e-300) return 0.0;
            return std::log(ECoarse / EFine) / std::log(2.0);
        };
        const double P12 = Order(AbsErr[0], AbsErr[1]);
        const double P23 = Order(AbsErr[1], AbsErr[2]);
        const double MinP = std::min(P12, P23);
        bOk = bOk && AbsErr[2] <= 1.0e-3 && MinP >= 0.9;
        std::ostringstream Det;
        Det << "{\"horizon_s\":" << Num(Horizon) << ",\"dt_s\":[" << Num(Dts[0]) << "," << Num(Dts[1]) << "," << Num(Dts[2]) << "]"
            << ",\"delta_E_J\":[" << Num(RawDE[0]) << "," << Num(RawDE[1]) << "," << Num(RawDE[2]) << "]"
            << ",\"abs_error_J\":[" << Num(AbsErr[0]) << "," << Num(AbsErr[1]) << "," << Num(AbsErr[2]) << "]"
            << ",\"order_12\":" << Num(P12) << ",\"order_23\":" << Num(P23)
            << ",\"final_K_J\":[" << Num(FinalK[0]) << "," << Num(FinalK[1]) << "," << Num(FinalK[2]) << "]"
            << ",\"final_U_J\":[" << Num(FinalU[0]) << "," << Num(FinalU[1]) << "," << Num(FinalU[2]) << "]}";
        TestHeader("T6_energy_convergence_closed_patch");
        TestFooter(bOk, Det.str());
    }

    // ---------- T7 local CFL + work budget ----------
    {
        Core C = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.0);
        if (C.RefreshDensityPressure() != StatusCode::OK) return 4;
        const Diagnostics D0 = C.ComputeDiagnostics();
        const StepResult R = C.Step(1.0e-3);
        const bool bCfl = R.Status == StatusCode::OK &&
            R.MaxStartRatioAcoustic <= 0.8 + 1e-12 && R.MaxStartRatioAdvective <= 0.8 + 1e-12 &&
            R.MaxStartRatioViscous <= 0.8 + 1e-12 && R.MaxStartRatioAccel <= 0.8 + 1e-12 &&
            R.MaxPostAcousticRatio <= 1.0 + 1e-12;
        // explicit post-check refusal on a deliberately too-violent compressed fixture (not silent acceptance)
        Core V = MakeLattice(3, 3, 3, 0.02, 0.85, true, 0.20);
        V.RefreshDensityPressure();
        const StepResult RV = V.Step(1.0 / 60.0);
        const bool bPostRefusal = RV.Status == StatusCode::CFL_POST_CHECK_FAILED && RV.MaxPostAcousticRatio > 1.0;
        // work-budget refusal atomic (substep 0) and budget-equals-CFL (after 1 substep)
        Core B0 = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.0);
        B0.RefreshDensityPressure();
        const std::vector<Particle> Snap0 = B0.Particles;
        B0.P.MaxPairVisits = 100;
        const StepResult RB0 = B0.Step(1.0 / 60.0);
        const bool bBudget0 = RB0.Status == StatusCode::CFL_WORK_EXHAUSTED && RB0.Substeps == 0 &&
                              RB0.RemainingS == 1.0 / 60.0 && ParticleSnapshot{Snap0}.SameAs(B0.Particles);
        // Two ways to stop after exactly 1 substep: MaxSubsteps=1 vs pair-visit cap just above 1 substep.
        Core BA = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.0);
        BA.RefreshDensityPressure();
        BA.P.MaxSubsteps = 1;
        const StepResult RA = BA.Step(1.0 / 60.0);
        Core BB = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.0);
        BB.RefreshDensityPressure();
        const int64_t Checks = 27 * 26 / 2;
        BB.P.MaxPairVisits = Checks + 4 * Checks + 10; // policy + 1 substep (4 scans) + tiny margin < next substep
        const StepResult RB = BB.Step(1.0 / 60.0);
        const bool bBudgetEq = RA.Status == StatusCode::CFL_WORK_EXHAUSTED &&
                               RB.Status == StatusCode::CFL_WORK_EXHAUSTED &&
                               RA.Substeps == 1 && RB.Substeps == 1 &&
                               RA.PairVisits == RB.PairVisits &&
                               RA.MinDtS == RB.MinDtS && RA.MaxDtS == RB.MaxDtS &&
                               RA.RemainingS == RB.RemainingS && BA.StateHash() == BB.StateHash();
        const bool Pass = bCfl && bPostRefusal && bBudget0 && bBudgetEq;
        std::ostringstream Det;
        Det << "{\"substeps\":" << R.Substeps << ",\"min_dt_s\":" << Num(R.MinDtS) << ",\"max_dt_s\":" << Num(R.MaxDtS)
            << ",\"max_start_acoustic\":" << Num(R.MaxStartRatioAcoustic)
            << ",\"max_start_advective\":" << Num(R.MaxStartRatioAdvective)
            << ",\"max_start_viscous\":" << Num(R.MaxStartRatioViscous)
            << ",\"max_start_accel\":" << Num(R.MaxStartRatioAccel)
            << ",\"max_post_acoustic\":" << Num(R.MaxPostAcousticRatio)
            << ",\"pair_visits\":" << R.PairVisits
            << ",\"violent_fixture_status\":\"" << StatusName(RV.Status) << "\""
            << ",\"violent_post_acoustic\":" << Num(RV.MaxPostAcousticRatio)
            << ",\"budget_atomic_status\":\"" << StatusName(RB0.Status) << "\""
            << ",\"budget_equals_cfl\":" << (bBudgetEq ? "true" : "false")
            << ",\"density_before_min\":" << Num(D0.DensityMin) << ",\"density_before_max\":" << Num(D0.DensityMax)
            << "}";
        TestHeader("T7_local_cfl_limits_and_work_budget");
        TestFooter(Pass, Det.str());
    }

    // ---------- T8 determinism ----------
    {
        Core A = MakeLattice(3, 3, 3, 0.02, 0.95, true, 0.12);
        Core B = A;
        std::reverse(B.Particles.begin(), B.Particles.end());
        if (A.RefreshDensityPressure() != StatusCode::OK || B.RefreshDensityPressure() != StatusCode::OK) return 5;
        bool bOk = true;
        for (int S = 0; S < 10; ++S)
        {
            if (A.Step(2.0e-4).Status != StatusCode::OK || B.Step(2.0e-4).Status != StatusCode::OK) { bOk = false; break; }
        }
        const bool bHash = A.StateHash() == B.StateHash();
        const bool bArr = ParticleSnapshot{A.Particles}.SameAs(B.Particles);
        std::ostringstream Det;
        Det << "{\"hash_a\":" << A.StateHash() << ",\"hash_b\":" << B.StateHash()
            << ",\"hash_equal\":" << (bHash ? "true" : "false")
            << ",\"arrays_bitwise_equal\":" << (bArr ? "true" : "false") << "}";
        TestHeader("T8_determinism_repeat_and_input_order");
        TestFooter(bOk && bHash && bArr, Det.str());
    }

    // ---------- T9 transitions ----------
    {
        bool T9 = true;
        std::ostringstream Det;
        // Allowed static merge
        Core M;
        M.Particles.push_back(MakeP(1, Vec3(-0.01, 0.0, 0.0), Vec3(), 0.008, 0.02));
        M.Particles.push_back(MakeP(2, Vec3(0.01, 0.0, 0.0), Vec3(), 0.008, 0.02));
        const double RChild = std::cbrt(0.016 / 1000.0);
        TransitionProposal PM;
        TransitionOp OM; OM.Kind = TransitionKind::Merge;
        OM.Merge.SourceIds = {1, 2};
        OM.Merge.Child = MakeP(3, Vec3(0.0, 0.0, 0.0), Vec3(), 0.016, RChild);
        PM.Operations = {OM};
        const uint64_t HashM = M.StateHash();
        const TransitionResult RM = M.EvaluateTransition(PM);
        const bool bMergeAllowed = RM.Status == StatusCode::TRANSITION_REFERENCE_ALLOWED &&
            RM.GlobalInvariants.bOk && RM.CompensationJ == 0.0 && !RM.bSafeForAutomaticAdaptation &&
            !RM.bInputMutated && M.StateHash() == HashM && RM.ResultParticles.size() == 1;
        const TransitionResult RMA = M.ApplyTransition(PM);
        const bool bMergeApplied = RMA.Status == StatusCode::TRANSITION_REFERENCE_ALLOWED &&
            RMA.bInputMutated && M.Particles.size() == 1;
        T9 = T9 && bMergeAllowed && bMergeApplied;
        // Allowed static split (moving uniformly; preserves M/P/L)
        Core S;
        S.Particles.push_back(MakeP(10, Vec3(0.01, 0.005, 0.0), Vec3(0.2, -0.1, 0.0), 0.016, RChild));
        TransitionOp OS; OS.Kind = TransitionKind::Split;
        OS.Split.SourceId = 10;
        OS.Split.Children.push_back(MakeP(11, Vec3(0.01 - 0.006, 0.005, 0.0), Vec3(0.2, -0.1, 0.0), 0.008, 0.02));
        OS.Split.Children.push_back(MakeP(12, Vec3(0.01 + 0.006, 0.005, 0.0), Vec3(0.2, -0.1, 0.0), 0.008, 0.02));
        TransitionProposal PS; PS.Operations = {OS};
        const TransitionResult RS = S.EvaluateTransition(PS);
        const bool bSplitAllowed = RS.Status == StatusCode::TRANSITION_REFERENCE_ALLOWED &&
            RS.GlobalInvariants.bOk && RS.CompensationJ == 0.0 && RS.ResultParticles.size() == 2;
        T9 = T9 && bSplitAllowed;
        // Moving transverse merge refused on angular momentum
        Core L;
        L.Particles.push_back(MakeP(1, Vec3(-0.01, 0.0, 0.0), Vec3(0.0, 0.2, 0.0), 0.008, 0.02));
        L.Particles.push_back(MakeP(2, Vec3(0.01, 0.0, 0.0), Vec3(0.0, -0.2, 0.0), 0.008, 0.02));
        const uint64_t HashL = L.StateHash();
        TransitionProposal PL;
        TransitionOp OL; OL.Kind = TransitionKind::Merge; OL.Merge.SourceIds = {1, 2};
        OL.Merge.Child = MakeP(3, Vec3(0.0, 0.0, 0.0), Vec3(), 0.016, RChild);
        PL.Operations = {OL};
        const TransitionResult RL = L.EvaluateTransition(PL);
        const bool bMovingRefused = RL.Status == StatusCode::TRANSITION_REFUSED_INVARIANT_VIOLATION &&
            !RL.bInputMutated && L.StateHash() == HashL && !RL.GlobalInvariants.bOk;
        T9 = T9 && bMovingRefused;
        // Mixed-neighbor merge refused
        Core X;
        X.Particles.push_back(MakeP(1, Vec3(0.0, 0.0, 0.0), Vec3(), 0.008, 0.02));
        X.Particles.push_back(MakeP(2, Vec3(0.018, 0.0, 0.0), Vec3(), 0.008, 0.02));
        X.Particles.push_back(MakeP(3, Vec3(0.036, 0.0, 0.0), Vec3(), 0.008, 0.02));
        const uint64_t HashX = X.StateHash();
        TransitionProposal PX;
        TransitionOp OX; OX.Kind = TransitionKind::Merge; OX.Merge.SourceIds = {1, 2};
        OX.Merge.Child = MakeP(4, Vec3(0.009, 0.0, 0.0), Vec3(), 0.016, RChild);
        PX.Operations = {OX};
        const TransitionResult RX = X.EvaluateTransition(PX);
        const bool bMixedRefused = RX.Status == StatusCode::TRANSITION_REFUSED_MIXED_RESOLUTION &&
            !RX.bInputMutated && X.StateHash() == HashX && !RX.Conflicts.empty();
        T9 = T9 && bMixedRefused;
        Det << "{\"merge_allowed\":" << (bMergeAllowed ? "true" : "false")
            << ",\"merge_delta_U_J\":" << Num(RM.DeltaUJ) << ",\"merge_pressure_jump_Pa\":" << Num(RM.PressureEnergyJumpPa)
            << ",\"merge_compensation_J\":" << Num(RM.CompensationJ)
            << ",\"split_allowed\":" << (bSplitAllowed ? "true" : "false")
            << ",\"split_delta_U_J\":" << Num(RS.DeltaUJ) << ",\"split_pressure_jump_Pa\":" << Num(RS.PressureEnergyJumpPa)
            << ",\"moving_merge_status\":\"" << StatusName(RL.Status) << "\""
            << ",\"moving_merge_L_error\":" << Num(RL.GlobalInvariants.AngularMomentumErrorKgM2S)
            << ",\"mixed_merge_status\":\"" << StatusName(RX.Status) << "\""
            << ",\"mixed_merge_conflicts\":" << RX.Conflicts.size() << "}";
        TestHeader("T9_transitions_invariants_policy_compensation");
        TestFooter(T9, Det.str());
    }

    // ---------- T11 isolated C2 allowed merge/split Uc jump (8 fine <-> 1 coarse) ----------
    {
        // Source coarse dx=.04 m=.064 kg at origin; split into 8 fine dx=.02 m=.008 symmetric cube +-0.01 -> M/P/L exact.
        Core C;
        const double RCoarse = 0.04, RFine = 0.02;
        const double MCoarse = 1000.0 * RCoarse * RCoarse * RCoarse;
        const double MFine = 1000.0 * RFine * RFine * RFine;
        C.Particles.push_back(MakeP(1, Vec3(0.0, 0.0, 0.0), Vec3(0.0, 0.0, 0.0), MCoarse, RCoarse));
        TransitionProposal PS;
        TransitionOp OS; OS.Kind = TransitionKind::Split; OS.Split.SourceId = 1;
        int64_t Id = 10;
        const double Off[2] = {-0.01, 0.01};
        for (int I = 0; I < 2; ++I) for (int J = 0; J < 2; ++J) for (int K = 0; K < 2; ++K)
        {
            OS.Split.Children.push_back(MakeP(Id++, Vec3(Off[I], Off[J], Off[K]), Vec3(), MFine, RFine));
        }
        PS.Operations = {OS};
        const TransitionResult RS = C.EvaluateTransition(PS);
        bool bOk = RS.Status == StatusCode::TRANSITION_REFERENCE_ALLOWED && RS.CompensationJ == 0.0;
        double MergeDelta = 0.0, MergeJump = 0.0;
        if (bOk)
        {
            Core F; F.Particles = RS.ResultParticles;
            TransitionProposal PM;
            TransitionOp OM; OM.Kind = TransitionKind::Merge;
            for (const Particle& X : F.Particles) OM.Merge.SourceIds.push_back(X.Id);
            OM.Merge.Child = MakeP(99, Vec3(0.0, 0.0, 0.0), Vec3(), MCoarse, RCoarse);
            PM.Operations = {OM};
            const TransitionResult RM = F.EvaluateTransition(PM);
            MergeDelta = RM.DeltaUJ;
            MergeJump = RM.PressureEnergyJumpPa;
            bOk = bOk && RM.Status == StatusCode::TRANSITION_REFERENCE_ALLOWED && RM.CompensationJ == 0.0;
        }
        std::ostringstream Det;
        Det << "{\"split_status\":\"" << StatusName(RS.Status) << "\""
            << ",\"split_delta_U_J\":" << Num(RS.DeltaUJ)
            << ",\"split_pressure_jump_Pa\":" << Num(RS.PressureEnergyJumpPa)
            << ",\"merge_delta_U_J\":" << Num(MergeDelta)
            << ",\"merge_pressure_jump_Pa\":" << Num(MergeJump)
            << ",\"compensation_J\":" << Num(RS.CompensationJ)
            << ",\"safe_for_automatic_adaptation\":false}";
        TestHeader("T11_uniform_merge_split_uc_pressure_jump");
        TestFooter(bOk, Det.str());
    }

    O << "\n  }\n}\n";
    std::ofstream F(OutPath, std::ios::binary);
    if (!F) { std::cerr << "cannot write " << OutPath << "\n"; return 10; }
    F << O.str();
    return 0;
}
} // namespace

int main(int Argc, char** Argv)
{
    if (Argc >= 3 && std::string(Argv[1]) == "--emit-fixtures")
    {
        std::ofstream F(Argv[2], std::ios::binary);
        if (!F) return 10;
        F << EmitFixtures();
        return 0;
    }
    if (Argc >= 3 && std::string(Argv[1]) == "--out")
    {
        return RunTests(Argv[2]);
    }
    std::cerr << "usage: candidate_tests --out <json> | --emit-fixtures <json>\n";
    return 11;
}
