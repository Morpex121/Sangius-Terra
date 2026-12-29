// SIMULATION-OPTIMIZATION-RD-2: faithful standalone replica of the BASELINE
// WaterSph neighbor grid and force step at base SHA edf378e7.
// Source: Runes/WaterSphNeighbors.h, Runes/WaterSphCore.cpp (ComputeDensityPressure,
// StepForces, Step, CflSubstepCount, ResolveBoundary).
#pragma once
#include "sph_math.hpp"
#include <unordered_map>

namespace SphModel
{
struct CellKey
{
    int32 X = 0, Y = 0, Z = 0;
    bool operator==(const CellKey& O) const { return X == O.X && Y == O.Y && Z == O.Z; }
};
struct CellHash
{
    size_t operator()(const CellKey& C) const
    {
        return static_cast<size_t>(static_cast<uint32>(C.X) * 73856093u ^
            static_cast<uint32>(C.Y) * 19349663u ^ static_cast<uint32>(C.Z) * 83492791u);
    }
};

class BaselineGrid
{
public:
    std::unordered_map<CellKey, int32, CellHash> Head;
    std::vector<CellKey> Key;
    std::vector<int32> Next, Ordered, All;
    CellKey Last{std::numeric_limits<int32>::max(), 0, 0};
    bool Full = false;
    int32 N = 0;

    BaselineGrid(const std::vector<Particle>& P, bool Force, Probe* Pr)
    {
        N = static_cast<int32>(P.size());
        Full = !Build(P, Force);
        if (Pr) { ++Pr->Builds; if (Full) ++Pr->Fallbacks; }
    }

    bool Build(const std::vector<Particle>& P, bool Force)
    {
        double W = 0;
        for (const auto& G : P)
        {
            const float H = 2.f * G.RadiusCm;
            if (!std::isfinite(H) || H < 0 ||
                (Force && (!(G.DensityKgM3 > 0) || !std::isfinite(G.PressurePa)))) return false;
            W = std::fmax(W, double(H));
        }
        if (!(W > 0)) return false;
        Key.reserve(P.size());
        Next.reserve(P.size());
        Head.reserve(P.size());
        for (int32 I = 0; I < static_cast<int32>(P.size()); ++I)
        {
            const auto& X = P[I].Pos;
            if (X.ContainsNaN() || X.GetAbsMax() >= W * 16777216.) return false;
            const CellKey Cell{static_cast<int32>(std::floor(X.X / W)),
                static_cast<int32>(std::floor(X.Y / W)), static_cast<int32>(std::floor(X.Z / W))};
            Key.push_back(Cell);
            int32& First = Head.emplace(Cell, -1).first->second;
            Next.push_back(First);
            First = I;
        }
        return true;
    }

    const std::vector<int32>& Sequential()
    {
        if (All.empty())
        {
            All.reserve(N);
            for (int32 J = 0; J < N; ++J) All.push_back(J);
        }
        return All;
    }

    const std::vector<int32>& PressureRow(int32 I, float Gravity)
    {
        return Gravity == 0.f ? Sequential() : Row(I);
    }

    const std::vector<int32>& Row(int32 I, Probe* Pr = nullptr)
    {
        if (Full) return Sequential();
        const auto& C = Key[I];
        if (C == Last) return Ordered.size() == static_cast<size_t>(N) ? Sequential() : Ordered;
        Last = C;
        if (Pr) ++Pr->RowGathers;
        Ordered.clear();
        for (int32 Z = -1; Z <= 1; ++Z)
        for (int32 Y = -1; Y <= 1; ++Y)
        for (int32 X = -1; X <= 1; ++X)
        {
            const auto It = Head.find(CellKey{C.X + X, C.Y + Y, C.Z + Z});
            if (It != Head.end())
                for (int32 J = It->second; J != -1; J = Next[J]) Ordered.push_back(J);
        }
        if (Ordered.size() == static_cast<size_t>(N)) return Sequential();
        if (Pr) ++Pr->RowSorts;
        std::sort(Ordered.begin(), Ordered.end());
        return Ordered;
    }

    uint64 Bytes() const
    {
        return (Head.bucket_count() * (sizeof(void*) + sizeof(CellKey)) + Head.size() * (sizeof(CellKey) + sizeof(int32) + 16)) +
            Key.capacity() * sizeof(CellKey) + (Next.capacity() + Ordered.capacity() + All.capacity()) * sizeof(int32);
    }
};

class BaselineCore
{
public:
    Params P;
    std::vector<Particle> Particles;
    Box Boundary;
    bool bHasBoundary = false;
    int64 LastSubsteps = 1;
    Probe* Pr = nullptr;
    uint64 NextId = 1;

    void SetBoundary(const Box& B) { Boundary = B; bHasBoundary = B.Valid; }

    uint64 AddLatticeGrain(const Vec3& Pos, const Vec3& Vel, float Dx)
    {
        Particle G;
        G.Pos = Pos; G.Vel = Vel;
        G.MassKg = P.RestDensityKgM3 * Dx * Dx * Dx * 1e-6f;
        G.RadiusCm = Dx;
        G.DensityKgM3 = P.RestDensityKgM3;
        G.Id = NextId++;
        Particles.push_back(G);
        return G.Id;
    }

    void ComputeDensityPressure()
    {
        BaselineGrid Grid(Particles, false, Pr);
        if (Pr) Pr->Bytes = std::max(Pr->Bytes, Grid.Bytes());
        const int32 N = static_cast<int32>(Particles.size());
        for (int32 i = 0; i < N; ++i)
        {
            Particle& Pit = Particles[i];
            const float H = 2.f * Pit.RadiusCm;
            float Rho = Pit.MassKg * Poly6W(0.f, H);
            const auto& Row = Grid.Row(i, Pr);
            for (const int32 j : Row)
            {
                if (i == j) continue;
                const Particle& Pj = Particles[j];
                const Vec3 Diff = Pit.Pos - Pj.Pos;
                const float Dist = static_cast<float>(Diff.Size());
                if (Pr) { ++Pr->Candidates; if (Dist < 2.f * Pj.RadiusCm) ++Pr->Hits; ++Pr->PairDistanceTests; }
                Rho += Pj.MassKg * Poly6W(Dist, 2.f * Pj.RadiusCm);
            }
            Pit.DensityKgM3 = Rho * 1e6f;
            Pit.PressurePa = PressureOf(Pit.DensityKgM3, P);
        }
    }

    void StepForces(float DtS)
    {
        BaselineGrid Grid(Particles, true, Pr);
        if (Pr) Pr->Bytes = std::max(Pr->Bytes, Grid.Bytes());
        const int32 N = static_cast<int32>(Particles.size());
        std::vector<Vec3> Accel(N);
        for (int32 i = 0; i < N; ++i) Accel[i] = Vec3(0.f, 0.f, -P.GravityCmS2);
        for (int32 i = 0; i < N; ++i)
        {
            const Particle& Pit = Particles[i];
            const float H = 2.f * Pit.RadiusCm;
            const auto& Row = Grid.PressureRow(i, P.GravityCmS2);
            for (const int32 j : Row)
            {
                if (i == j) continue;
                const Particle& Pj = Particles[j];
                const Vec3 Diff = Pit.Pos - Pj.Pos;
                const float Dist = static_cast<float>(Diff.Size());
                const float Hj = 2.f * Pj.RadiusCm;
                const float PairH = std::fmax(H, Hj);
                const bool InSupport = Dist > KINDA_SMALL_NUMBER && Dist < PairH;
                if (Pr) { ++Pr->Candidates; if (InSupport) ++Pr->Hits; ++Pr->PairDistanceTests; }
                if (j <= i || !InSupport) continue;
                constexpr float M5ToCm5 = 100.f * 100.f * 100.f * 100.f * 100.f;
                const float POverRho = (Pit.PressurePa + Pj.PressurePa) / (Pit.DensityKgM3 * Pj.DensityKgM3) * M5ToCm5;
                const Vec3 Gradient = Poly6GradW(Diff, PairH);
                if (Pit.MassKg == Pj.MassKg)
                {
                    const Vec3 Common = Pit.MassKg * POverRho * Gradient;
                    Accel[i] -= Common;
                    Accel[j] += Common;
                }
                else if (Pit.MassKg > 0 && Pj.MassKg > 0)
                {
                    const Vec3 Force = Gradient * (double(Pit.MassKg) * Pj.MassKg * POverRho);
                    Accel[i] -= Force / double(Pit.MassKg);
                    Accel[j] += Force / double(Pj.MassKg);
                }
            }
        }
        for (int32 i = 0; i < N; ++i)
        {
            const auto& Row = Grid.Row(i, Pr);
            for (const int32 j : Row)
            {
                if (j <= i) continue;
                const Vec3 Diff = Particles[i].Pos - Particles[j].Pos;
                const float Dist = static_cast<float>(Diff.Size());
                const float H = 2.f * std::fmax(Particles[i].RadiusCm, Particles[j].RadiusCm);
                if (Pr) { ++Pr->Candidates; if (Dist > KINDA_SMALL_NUMBER && Dist < H) ++Pr->Hits; ++Pr->PairDistanceTests; }
                if (Dist < H && Dist > KINDA_SMALL_NUMBER)
                {
                    const Vec3 Rel = Particles[j].Vel - Particles[i].Vel;
                    const float W = Poly6W(Dist, H);
                    const Vec3 Damp = P.Viscosity * 10.f * W * Rel;
                    Accel[i] += Damp / std::fmax(Particles[i].MassKg, KINDA_SMALL_NUMBER);
                    Accel[j] -= Damp / std::fmax(Particles[j].MassKg, KINDA_SMALL_NUMBER);
                }
            }
        }
        for (int32 i = 0; i < N; ++i)
        {
            Particle& Pit = Particles[i];
            Pit.Vel += Accel[i] * DtS;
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
            if (PosC < WMin + R)
            {
                PosC = WMin + R;
                if (VelC < 0.f) { const double In = -VelC; VelC = (In >= ImpactMin) ? In * Rest : 0.f; }
            }
            if (PosC > WMax - R)
            {
                PosC = WMax - R;
                if (VelC > 0.f) { const double In = VelC; VelC = (In >= ImpactMin) ? -In * Rest : 0.f; }
            }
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

    void ReferenceDensity()
    {
        const int32 N = static_cast<int32>(Particles.size());
        for (int32 i = 0; i < N; ++i)
        {
            Particle& Pit = Particles[i];
            const float H = 2.f * Pit.RadiusCm;
            float Rho = Pit.MassKg * Poly6W(0.f, H);
            for (int32 j = 0; j < N; ++j)
            {
                if (i == j) continue;
                const Particle& Pj = Particles[j];
                const Vec3 Diff = Pit.Pos - Pj.Pos;
                Rho += Pj.MassKg * Poly6W(static_cast<float>(Diff.Size()), 2.f * Pj.RadiusCm);
            }
            Pit.DensityKgM3 = Rho * 1e6f;
            Pit.PressurePa = PressureOf(Pit.DensityKgM3, P);
        }
    }

    void ReferenceForces(float DtS)
    {
        const int32 N = static_cast<int32>(Particles.size());
        std::vector<Vec3> Accel(N);
        for (int32 i = 0; i < N; ++i) Accel[i] = Vec3(0.f, 0.f, -P.GravityCmS2);
        for (int32 i = 0; i < N; ++i)
        {
            const Particle& Pit = Particles[i];
            const float H = 2.f * Pit.RadiusCm;
            for (int32 j = 0; j < N; ++j)
            {
                if (i == j) continue;
                const Particle& Pj = Particles[j];
                const Vec3 Diff = Pit.Pos - Pj.Pos;
                const float Dist = static_cast<float>(Diff.Size());
                const float Hj = 2.f * Pj.RadiusCm;
                const float PairH = std::fmax(H, Hj);
                const bool InSupport = Dist > KINDA_SMALL_NUMBER && Dist < PairH;
                if (j <= i || !InSupport) continue;
                constexpr float M5ToCm5 = 100.f * 100.f * 100.f * 100.f * 100.f;
                const float POverRho = (Pit.PressurePa + Pj.PressurePa) / (Pit.DensityKgM3 * Pj.DensityKgM3) * M5ToCm5;
                const Vec3 Gradient = Poly6GradW(Diff, PairH);
                if (Pit.MassKg == Pj.MassKg)
                {
                    const Vec3 Common = Pit.MassKg * POverRho * Gradient;
                    Accel[i] -= Common;
                    Accel[j] += Common;
                }
                else if (Pit.MassKg > 0 && Pj.MassKg > 0)
                {
                    const Vec3 Force = Gradient * (double(Pit.MassKg) * Pj.MassKg * POverRho);
                    Accel[i] -= Force / double(Pit.MassKg);
                    Accel[j] += Force / double(Pj.MassKg);
                }
            }
        }
        for (int32 i = 0; i < N; ++i)
        {
            for (int32 j = i + 1; j < N; ++j)
            {
                const Vec3 Diff = Particles[i].Pos - Particles[j].Pos;
                const float Dist = static_cast<float>(Diff.Size());
                const float H = 2.f * std::fmax(Particles[i].RadiusCm, Particles[j].RadiusCm);
                if (Dist < H && Dist > KINDA_SMALL_NUMBER)
                {
                    const Vec3 Rel = Particles[j].Vel - Particles[i].Vel;
                    const float W = Poly6W(Dist, H);
                    const Vec3 Damp = P.Viscosity * 10.f * W * Rel;
                    Accel[i] += Damp / std::fmax(Particles[i].MassKg, KINDA_SMALL_NUMBER);
                    Accel[j] -= Damp / std::fmax(Particles[j].MassKg, KINDA_SMALL_NUMBER);
                }
            }
        }
        for (int32 i = 0; i < N; ++i)
        {
            Particle& Pit = Particles[i];
            Pit.Vel += Accel[i] * DtS;
            Pit.Pos += Pit.Vel * DtS;
            const double KE = 0.5 * static_cast<double>(Pit.MassKg) * Pit.Vel.SizeSquared() * 1e-4;
            const double PE = static_cast<double>(Pit.MassKg) * P.GravityCmS2 * std::fmax(Pit.Pos.Z, 0.0) * 1e-4;
            Pit.EnergyJ = static_cast<float>(KE + PE);
        }
    }
};

} // namespace SphModel
