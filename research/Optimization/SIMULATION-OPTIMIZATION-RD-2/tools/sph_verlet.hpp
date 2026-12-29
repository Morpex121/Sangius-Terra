// SIMULATION-OPTIMIZATION-RD-2: C3 Verlet pair-list prototype on top of C2.
// Candidate pairs are built with a skin margin, sorted once as half pairs
// (i<j) in lexicographic order, and reused across substeps until any particle
// drifts more than skin/2, count changes, or radius changes. Every support
// pair remains in the list (skin inequality), and support filtering happens
// at use with the exact baseline float expressions. Targets bitwise parity.
#pragma once
#include "sph_math.hpp"
#include "sph_csr.hpp"

namespace SphModel
{
class VerletCore
{
public:
    Params P;
    std::vector<Particle> Particles;
    Box Boundary;
    bool bHasBoundary = false;
    Probe* Pr = nullptr;
    uint64 NextId = 1;
    CsrGrid Grid;
    std::vector<std::pair<int32,int32>> Pairs;
    std::vector<Vec3> RefPos;
    std::vector<float> RefRadius;
    bool bListValid = false;
    double BuiltSkin = 0.0;
    double SkinFactor = 0.25; // skin = factor * max H at rebuild
    int64 Rebuilds = 0, Reuses = 0, DriftRejects = 0, RadiusRejects = 0;
    uint32 Mut = MutNone;
    int64 LastSubsteps = 1;
    std::vector<float> RhoScratch;
    std::vector<Vec3> AccelScratch;

    void SetBoundary(const Box& B) { Boundary = B; bHasBoundary = B.Valid; }
    uint64 AddLatticeGrain(const Vec3& Pos, const Vec3& Vel, float Dx)
    {
        Particle G; G.Pos = Pos; G.Vel = Vel;
        G.MassKg = P.RestDensityKgM3 * Dx * Dx * Dx * 1e-6f;
        G.RadiusCm = Dx; G.DensityKgM3 = P.RestDensityKgM3; G.Id = NextId++;
        Particles.push_back(G); bListValid = false; return G.Id;
    }

    double MaxH() const
    {
        double W = 0.0;
        for (const auto& G : Particles) W = std::fmax(W, 2.0 * G.RadiusCm);
        return W;
    }

    void BuildList()
    {
        const int32 N = static_cast<int32>(Particles.size());
        const double W = MaxH();
        const double Skin = (W > 0) ? SkinFactor * W : 0.0;
        BuiltSkin = Skin;
        Grid.Build(Particles, true, static_cast<float>(Skin), Pr);
        Pairs.clear(); RefPos.resize(N); RefRadius.resize(N);
        for (int32 I = 0; I < N; ++I) { RefPos[I] = Particles[I].Pos; RefRadius[I] = Particles[I].RadiusCm; }
        if (Grid.Full)
        {
            for (int32 I = 0; I < N; ++I) for (int32 J = I + 1; J < N; ++J) Pairs.emplace_back(I, J);
        }
        else
        {
            for (int32 I = 0; I < N; ++I)
            {
                const int32* Data; int32 Len; Grid.Row(I, Data, Len);
                for (int32 K = 0; K < Len; ++K)
                {
                    const int32 J = Data ? Data[K] : K;
                    if (J <= I) continue;
                    const Vec3 Diff = Particles[I].Pos - Particles[J].Pos;
                    const float Dist = static_cast<float>(Diff.Size());
                    const float HMax = 2.f * std::fmax(Particles[I].RadiusCm, Particles[J].RadiusCm);
                    const float Limit = HMax + ((Mut & MutTooSmallSkin) ? 0.f : static_cast<float>(Skin * 1.01));
                    if (Dist <= Limit) Pairs.emplace_back(I, J);
                }
            }
        }
        bListValid = true;
        ++Rebuilds;
        if (Pr) Pr->Bytes = std::max(Pr->Bytes, Grid.Bytes + Pairs.capacity() * sizeof(std::pair<int32,int32>));
    }

    void EnsureList()
    {
        if (!bListValid || RefPos.size() != Particles.size())
        {
            BuildList(); ++Reuses; return;
        }
        bool bRadiusChanged = false;
        if ((Mut & MutNoRadiusCheck) == 0)
        {
            for (size_t I = 0; I < Particles.size(); ++I)
                if (Particles[I].RadiusCm != RefRadius[I]) { bRadiusChanged = true; break; }
        }
        if (bRadiusChanged) { ++RadiusRejects; BuildList(); return; }
        if ((Mut & MutNoDisplacementCheck) == 0)
        {
            const double Limit2 = (BuiltSkin * 0.48) * (BuiltSkin * 0.48);
            for (size_t I = 0; I < Particles.size(); ++I)
            {
                const Vec3 D = Particles[I].Pos - RefPos[I];
                if (D.SizeSquared() > Limit2)
                {
                    ++DriftRejects;
                    BuildList();
                    return;
                }
            }
        }
        ++Reuses;
    }

    void AccumulateForcePair(int32 i, int32 j, const Vec3& Diff, float PairH, std::vector<Vec3>& Accel)
    {
        const Particle& Pit = Particles[i];
        const Particle& Pj = Particles[j];
        constexpr float M5ToCm5 = 100.f * 100.f * 100.f * 100.f * 100.f;
        const float POverRho = (Pit.PressurePa + Pj.PressurePa) / (Pit.DensityKgM3 * Pj.DensityKgM3) * M5ToCm5;
        const Vec3 Gradient = Poly6GradW(Diff, PairH);
        if (Pit.MassKg == Pj.MassKg)
        {
            const Vec3 Common = Pit.MassKg * POverRho * Gradient;
            Accel[i] -= Common; Accel[j] += Common;
        }
        else if (Pit.MassKg > 0 && Pj.MassKg > 0)
        {
            const Vec3 Force = Gradient * (double(Pit.MassKg) * Pj.MassKg * POverRho);
            Accel[i] -= Force / double(Pit.MassKg);
            Accel[j] += Force / double(Pj.MassKg);
        }
    }

    void ComputeDensityPressure()
    {
        EnsureList();
        const int32 N = static_cast<int32>(Particles.size());
        RhoScratch.resize(N);
        for (int32 i = 0; i < N; ++i)
            RhoScratch[i] = (Mut & MutSkipSelfDensity) ? 0.f : Particles[i].MassKg * Poly6W(0.f, 2.f * Particles[i].RadiusCm);
        for (size_t K = 0; K < Pairs.size(); ++K)
        {
            const int32 i = Pairs[K].first, j = Pairs[K].second;
            const Particle& Pi = Particles[i];
            const Particle& Pj = Particles[j];
            const Vec3 Diff = Pi.Pos - Pj.Pos;
            const float Dist = static_cast<float>(Diff.Size());
            if (Pr) { ++Pr->Candidates; if (Dist < 2.f * std::fmax(Pi.RadiusCm, Pj.RadiusCm)) ++Pr->Hits; ++Pr->PairDistanceTests; }
            const float Hi = 2.f * Pi.RadiusCm;
            const float Hj = 2.f * Pj.RadiusCm;
            if (Mut & MutWrongKernelH)
            {
                RhoScratch[i] += Pj.MassKg * Poly6W(Dist, Hi);
                RhoScratch[j] += Pi.MassKg * Poly6W(Dist, Hi);
            }
            else
            {
                RhoScratch[i] += Pj.MassKg * Poly6W(Dist, Hj);
                RhoScratch[j] += Pi.MassKg * Poly6W(Dist, Hi);
            }
            if (Mut & MutDuplicatePair)
            {
                RhoScratch[i] += Pj.MassKg * Poly6W(Dist, Hj);
                RhoScratch[j] += Pi.MassKg * Poly6W(Dist, Hi);
            }
        }
        for (int32 i = 0; i < N; ++i)
        {
            Particle& Pit = Particles[i];
            Pit.DensityKgM3 = RhoScratch[i] * 1e6f;
            Pit.PressurePa = PressureOf(Pit.DensityKgM3, P);
        }
    }

    void StepForces(float DtS)
    {
        EnsureList();
        const int32 N = static_cast<int32>(Particles.size());
        AccelScratch.resize(N);
        for (int32 i = 0; i < N; ++i) AccelScratch[i] = Vec3(0.f, 0.f, -P.GravityCmS2);
        auto PairOrder = [&](auto&& Fn)
        {
            if (Mut & MutReversePairOrder)
            {
                for (size_t R = Pairs.size(); R-- > 0;) Fn(Pairs[R].first, Pairs[R].second);
            }
            else
            {
                for (size_t K = 0; K < Pairs.size(); ++K) Fn(Pairs[K].first, Pairs[K].second);
            }
        };
        int64 Counter = 0;
        PairOrder([&](int32 i, int32 j)
        {
            ++Counter;
            if ((Mut & MutDropPair) && (Counter % 17) == 0) return;
            const Particle& Pi = Particles[i];
            const Particle& Pj = Particles[j];
            const Vec3 Diff = Pi.Pos - Pj.Pos;
            const float Dist = static_cast<float>(Diff.Size());
            const float PairH = 2.f * std::fmax(Pi.RadiusCm, Pj.RadiusCm);
            const bool InSupport = Dist > KINDA_SMALL_NUMBER && Dist < PairH;
            if (Pr) { ++Pr->Candidates; if (InSupport) ++Pr->Hits; ++Pr->PairDistanceTests; }
            if (!InSupport) return;
            AccumulateForcePair(i, j, Diff, PairH, AccelScratch);
        });
        Counter = 0;
        PairOrder([&](int32 i, int32 j)
        {
            ++Counter;
            if ((Mut & MutDropPair) && (Counter % 17) == 0) return;
            const Particle& Pi = Particles[i];
            const Particle& Pj = Particles[j];
            const Vec3 Diff = Pi.Pos - Pj.Pos;
            const float Dist = static_cast<float>(Diff.Size());
            const float H = 2.f * std::fmax(Pi.RadiusCm, Pj.RadiusCm);
            if (Pr) { ++Pr->Candidates; if (Dist > KINDA_SMALL_NUMBER && Dist < H) ++Pr->Hits; ++Pr->PairDistanceTests; }
            if (Dist < H && Dist > KINDA_SMALL_NUMBER)
            {
                const Vec3 Rel = Pj.Vel - Pi.Vel;
                const float W = Poly6W(Dist, H);
                const Vec3 Damp = P.Viscosity * 10.f * W * Rel;
                AccelScratch[i] += Damp / std::fmax(Pi.MassKg, KINDA_SMALL_NUMBER);
                AccelScratch[j] -= Damp / std::fmax(Pj.MassKg, KINDA_SMALL_NUMBER);
            }
        });
        for (int32 i = 0; i < N; ++i)
        {
            Particle& Pit = Particles[i];
            Pit.Vel += AccelScratch[i] * DtS;
            Pit.Pos += Pit.Vel * DtS;
            const double KE = 0.5 * static_cast<double>(Pit.MassKg) * Pit.Vel.SizeSquared() * 1e-4;
            const double PE = static_cast<double>(Pit.MassKg) * P.GravityCmS2 * std::fmax(Pit.Pos.Z, 0.0) * 1e-4;
            Pit.EnergyJ = static_cast<float>(KE + PE);
        }
    }

    void ResolveBoundary()
    {
        if (!bHasBoundary) return;
        const float Rest = P.BoundaryRestitution;
        const float ImpactMin = P.WakeImpactSpeedCmS;
        auto Axis = [&](double& PosC, double& VelC, double WMin, double WMax, double R)
        {
            if (PosC < WMin + R) { PosC = WMin + R; if (VelC < 0.f) { const double In = -VelC; VelC = (In >= ImpactMin) ? In * Rest : 0.f; } }
            if (PosC > WMax - R) { PosC = WMax - R; if (VelC > 0.f) { const double In = VelC; VelC = (In >= ImpactMin) ? -In * Rest : 0.f; } }
        };
        for (Particle& Q : Particles)
        {
            Axis(Q.Pos.X, Q.Vel.X, Boundary.Min.X, Boundary.Max.X, Q.RadiusCm);
            Axis(Q.Pos.Y, Q.Vel.Y, Boundary.Min.Y, Boundary.Max.Y, Q.RadiusCm);
            Axis(Q.Pos.Z, Q.Vel.Z, Boundary.Min.Z, Boundary.Max.Z, Q.RadiusCm);
        }
    }
    int32 CflSubstepCount(float DtS) const
    {
        if (DtS <= 0.f || Particles.empty()) return 1;
        float HMax = 0.f, RhoMax = P.RestDensityKgM3, VMax = 0.f;
        for (const Particle& Q : Particles)
        {
            HMax = std::fmax(HMax, 2.f * Q.RadiusCm);
            RhoMax = std::fmax(RhoMax, Q.DensityKgM3);
            VMax = std::fmax(VMax, static_cast<float>(Q.Vel.Size()));
        }
        if (HMax <= KINDA_SMALL_NUMBER) return 1;
        const float Rho0 = P.RestDensityKgM3;
        const float C0 = 100.f * std::sqrt(P.StiffnessPa * P.PolyGamma / Rho0);
        const float CSound = C0 * std::pow(RhoMax / Rho0, 3.f);
        const float Nu = P.Viscosity / Rho0 * 1e4f;
        float DtLimit = 0.4f * HMax / std::fmax(CSound, KINDA_SMALL_NUMBER);
        if (VMax > KINDA_SMALL_NUMBER) DtLimit = std::fmin(DtLimit, 0.4f * HMax / VMax);
        DtLimit = std::fmin(DtLimit, 0.125f * HMax * HMax / std::fmax(Nu, KINDA_SMALL_NUMBER));
        return std::max(1, static_cast<int32>(std::ceil(DtS / std::fmax(DtLimit, KINDA_SMALL_NUMBER))));
    }
    void Step(float DtS)
    {
        ComputeDensityPressure();
        const int32 N = CflSubstepCount(DtS);
        LastSubsteps = N;
        const float DtSub = DtS / N;
        for (int32 K = 0; K < N; ++K)
        {
            StepForces(DtSub);
            ResolveBoundary();
            if (K + 1 < N) ComputeDensityPressure();
        }
    }
};
} // namespace SphModel
