// SIMULATION-OPTIMIZATION-RD-2: optimized neighbor representation C1/C2.
// C1: one cell-row CSR build per unchanged particle state, reused by density
//     and forces (baseline rebuilds the grid twice and re-sorts rows).
// C2: C1 + symmetric half-pair loops (each pair visited once, ascending order)
//     + symmetric density accumulation in the exact baseline summation order.
// C3: C2 + Verlet pair list with skin and displacement invalidation
//     (sph_verlet.hpp). All candidates target bitwise-identical state.
#pragma once
#include "sph_math.hpp"
#include "sph_baseline.hpp"

namespace SphModel
{
enum MutationFlags : uint32
{
    MutNone = 0,
    MutDropPair = 1u << 0,       // drop every 17th pair in pressure/visc
    MutDuplicatePair = 1u << 1,  // add first pair twice in density
    MutWrongKernelH = 1u << 2,   // symmetric density uses H_i for both directions
    MutReversePairOrder = 1u << 3, // walk pairs in reverse order (FP order break)
    MutSwapAccelSign = 1u << 4,  // pressure pair updates signs swapped
    MutNoRadiusCheck = 1u << 5,  // cache ignores radius changes (Verlet)
    MutNoDisplacementCheck = 1u << 6, // Verlet ignores drift beyond skin/2
    MutTooSmallSkin = 1u << 7,   // Verlet builds with support radius only (no skin)
    MutSkipSelfDensity = 1u << 8 // symmetric density omits self term
};

class CsrGrid
{
public:
    struct Bucket { int32 First = -1; int32 RowId = -1; };
    std::unordered_map<CellKey, Bucket, CellHash> Head;
    std::vector<CellKey> Key;
    std::vector<int32> Next;
    std::vector<int32> RowOffset, RowItems, RowOfParticle;
    std::vector<uint8_t> RowSequential;
    std::vector<int32> OrderedScratch;
    bool Full = false;
    int32 N = 0;
    double Width = 0.0;
    uint64 Bytes = 0;

    // Persistent buffers: clear() keeps capacity across builds.
    void Build(const std::vector<Particle>& P, bool Force, float SkinCm, Probe* Pr)
    {
        N = static_cast<int32>(P.size());
        Head.clear(); Key.clear(); Next.clear();
        RowOffset.clear(); RowItems.clear(); RowOfParticle.clear();
        RowSequential.clear();
        Full = false;
        double W = 0.0;
        for (const auto& G : P)
        {
            const float H = 2.f * G.RadiusCm;
            if (!std::isfinite(H) || H < 0 ||
                (Force && (!(G.DensityKgM3 > 0) || !std::isfinite(G.PressurePa)))) { Full = true; break; }
            W = std::fmax(W, double(H));
        }
        if (!Full && !(W > 0)) Full = true;
        if (Full)
        {
            Width = 0.0;
            RowOfParticle.assign(N, -1);
            if (Pr) { ++Pr->Builds; ++Pr->Fallbacks; }
            return;
        }
        Width = W + double(SkinCm);
        Key.reserve(P.size()); Next.reserve(P.size()); Head.reserve(P.size());
        for (int32 I = 0; I < static_cast<int32>(P.size()); ++I)
        {
            const auto& X = P[I].Pos;
            if (X.ContainsNaN() || X.GetAbsMax() >= W * 16777216.) { Full = true; break; }
            const CellKey Cell{static_cast<int32>(std::floor(X.X / Width)),
                static_cast<int32>(std::floor(X.Y / Width)), static_cast<int32>(std::floor(X.Z / Width))};
            Key.push_back(Cell);
            Bucket& B = Head.emplace(Cell, Bucket{}).first->second;
            Next.push_back(B.First);
            B.First = I;
        }
        if (Full)
        {
            Key.clear(); Next.clear(); Head.clear(); RowOfParticle.assign(N, -1);
            if (Pr) { ++Pr->Builds; ++Pr->Fallbacks; }
            return;
        }
        // One sorted candidate row per occupied cell (not per particle).
        RowOfParticle.assign(N, -1);
        int32 RowCount = 0;
        for (auto& KV : Head)
        {
            const CellKey& C = KV.first;
            const int32 RowId = RowCount++;
            KV.second.RowId = RowId;
            RowOffset.push_back(static_cast<int32>(RowItems.size()));
            OrderedScratch.clear();
            for (int32 Z = -1; Z <= 1; ++Z)
            for (int32 Y = -1; Y <= 1; ++Y)
            for (int32 X = -1; X <= 1; ++X)
            {
                const auto It = Head.find(CellKey{C.X + X, C.Y + Y, C.Z + Z});
                if (It != Head.end())
                    for (int32 J = It->second.First; J != -1; J = Next[J]) OrderedScratch.push_back(J);
            }
            if (Pr) ++Pr->RowGathers;
            if (OrderedScratch.size() == static_cast<size_t>(N))
            {
                // Same contract as baseline: full set -> sequential row.
                RowSequential.push_back(1);
            }
            else
            {
                if (Pr) ++Pr->RowSorts;
                std::sort(OrderedScratch.begin(), OrderedScratch.end());
                RowItems.insert(RowItems.end(), OrderedScratch.begin(), OrderedScratch.end());
                RowSequential.push_back(0);
            }
        }
        RowOffset.push_back(static_cast<int32>(RowItems.size()));
        for (int32 I = 0; I < N; ++I)
        {
            const auto It = Head.find(Key[I]);
            RowOfParticle[I] = It == Head.end() ? -1 : It->second.RowId;
        }
        if (Pr) ++Pr->Builds;
        Bytes = (RowItems.capacity() + RowOffset.capacity()) * sizeof(int32) +
            Head.bucket_count() * (sizeof(void*) + sizeof(CellKey)) + Head.size() * (sizeof(CellKey) + 16);
        if (Pr) Pr->Bytes = std::max(Pr->Bytes, Bytes);
    }

    // Returns pointer/length of ascending candidate row for particle I.
    void Row(int32 I, const int32*& OutData, int32& OutLen) const
    {
        if (Full) { OutData = nullptr; OutLen = N; return; }
        const int32 R = RowOfParticle[I];
        if (R < 0) { OutData = nullptr; OutLen = N; return; }
        if (RowSequential[static_cast<size_t>(R)] != 0) { OutData = nullptr; OutLen = N; return; }
        const int32 Begin = RowOffset[R];
        const int32 End = RowOffset[R + 1];
        OutData = RowItems.data() + Begin;
        OutLen = End - Begin;
    }
};

class CsrCore
{
public:
    Params P;
    std::vector<Particle> Particles;
    Box Boundary;
    bool bHasBoundary = false;
    Probe* Pr = nullptr;
    uint64 NextId = 1;
    CsrGrid Grid;
    bool bCacheValid = false;
    std::vector<Vec3> SnapshotPos;
    std::vector<float> SnapshotRadius;
    uint64 CacheBuilds = 0, CacheReuses = 0;
    std::vector<float> RhoScratch;
    std::vector<Vec3> AccelScratch;
    int64 LastSubsteps = 1;
    uint32 Mut = MutNone;
    bool bSymmetric = true;

    void SetBoundary(const Box& B) { Boundary = B; bHasBoundary = B.Valid; }
    uint64 AddLatticeGrain(const Vec3& Pos, const Vec3& Vel, float Dx)
    {
        Particle G; G.Pos = Pos; G.Vel = Vel;
        G.MassKg = P.RestDensityKgM3 * Dx * Dx * Dx * 1e-6f;
        G.RadiusCm = Dx; G.DensityKgM3 = P.RestDensityKgM3; G.Id = NextId++;
        Particles.push_back(G); bCacheValid = false; return G.Id;
    }

    bool StateMatchesCache() const
    {
        if (!bCacheValid || SnapshotPos.size() != Particles.size()) return false;
        for (size_t I = 0; I < Particles.size(); ++I)
        {
            if (Particles[I].Pos != SnapshotPos[I]) return false;
            if ((Mut & MutNoRadiusCheck) == 0 && Particles[I].RadiusCm != SnapshotRadius[I]) return false;
        }
        return true;
    }
    void RememberState()
    {
        SnapshotPos.resize(Particles.size());
        SnapshotRadius.resize(Particles.size());
        for (size_t I = 0; I < Particles.size(); ++I)
        { SnapshotPos[I] = Particles[I].Pos; SnapshotRadius[I] = Particles[I].RadiusCm; }
        bCacheValid = true;
    }
    void EnsureGrid(bool Force)
    {
        if (StateMatchesCache())
        {
            // Same positions; baseline force build validates pressure separately.
            ++CacheReuses;
            return;
        }
        Grid.Build(Particles, Force, 0.f, Pr);
        RememberState();
        ++CacheBuilds;
    }

    void AccumulateForcePair(int32 i, int32 j, const Vec3& Diff, float Dist, float PairH, std::vector<Vec3>& Accel)
    {
        const Particle& Pit = Particles[i];
        const Particle& Pj = Particles[j];
        constexpr float M5ToCm5 = 100.f * 100.f * 100.f * 100.f * 100.f;
        const float POverRho = (Pit.PressurePa + Pj.PressurePa) / (Pit.DensityKgM3 * Pj.DensityKgM3) * M5ToCm5;
        const Vec3 Gradient = Poly6GradW(Diff, PairH);
        if (Pit.MassKg == Pj.MassKg)
        {
            const Vec3 Common = Pit.MassKg * POverRho * Gradient;
            if (Mut & MutSwapAccelSign) { Accel[i] += Common; Accel[j] -= Common; }
            else { Accel[i] -= Common; Accel[j] += Common; }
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
        EnsureGrid(false);
        const int32 N = static_cast<int32>(Particles.size());
        if (!(Mut & MutSkipSelfDensity))
            for (int32 i = 0; i < N; ++i)
            {
                const float H = 2.f * Particles[i].RadiusCm;
                Particles[i].DensityKgM3 = Particles[i].MassKg * Poly6W(0.f, H);
            }
        else
            for (int32 i = 0; i < N; ++i) Particles[i].DensityKgM3 = 0.f;
        // Symmetric density: pair list order yields exact baseline per-target
        // ascending j order. Accumulate in a separate float array first.
        RhoScratch.resize(N);
        for (int32 i = 0; i < N; ++i) RhoScratch[i] = Particles[i].DensityKgM3;
        float* Rho = RhoScratch.data();
        for (int32 i = 0; i < N; ++i)
        {
            const int32* Data; int32 Len;
            Grid.Row(i, Data, Len);
            for (int32 K = 0; K < Len; ++K)
            {
                const int32 j = Data ? Data[K] : K;
                if (j <= i) continue; // half pair
                const Particle& Pi = Particles[i];
                const Particle& Pj = Particles[j];
                const Vec3 Diff = Pi.Pos - Pj.Pos;
                const float Dist = static_cast<float>(Diff.Size());
                if (Pr) { ++Pr->Candidates; if (Dist < 2.f * std::fmax(Pi.RadiusCm, Pj.RadiusCm)) ++Pr->Hits; ++Pr->PairDistanceTests; }
                const float Hi = 2.f * Pi.RadiusCm;
                const float Hj = 2.f * Pj.RadiusCm;
                if (Mut & MutWrongKernelH)
                {
                    Rho[i] += Pj.MassKg * Poly6W(Dist, Hi);
                    Rho[j] += Pi.MassKg * Poly6W(Dist, Hi);
                }
                else
                {
                    Rho[i] += Pj.MassKg * Poly6W(Dist, Hj);
                    Rho[j] += Pi.MassKg * Poly6W(Dist, Hi);
                }
                if (Mut & MutDuplicatePair)
                {
                    Rho[i] += Pj.MassKg * Poly6W(Dist, Hj);
                    Rho[j] += Pi.MassKg * Poly6W(Dist, Hi);
                }
            }
        }
        for (int32 i = 0; i < N; ++i)
        {
            Particle& Pit = Particles[i];
            Pit.DensityKgM3 = Rho[i] * 1e6f;
            Pit.PressurePa = PressureOf(Pit.DensityKgM3, P);
        }
    }

    void StepForces(float DtS)
    {
        EnsureGrid(true);
        const int32 N = static_cast<int32>(Particles.size());
        AccelScratch.resize(N);
        std::vector<Vec3>& Accel = AccelScratch;
        for (int32 i = 0; i < N; ++i) Accel[i] = Vec3(0.f, 0.f, -P.GravityCmS2);
        int64 PairCounter = 0;
        auto ForEachPair = [&](auto&& Fn)
        {
            if (Mut & MutReversePairOrder)
            {
                std::vector<std::pair<int32,int32>> All;
                for (int32 i = 0; i < N; ++i)
                {
                    const int32* Data; int32 Len; Grid.Row(i, Data, Len);
                    for (int32 K = 0; K < Len; ++K)
                    {
                        const int32 j = Data ? Data[K] : K;
                        if (j > i) All.emplace_back(i, j);
                    }
                }
                for (auto It = All.rbegin(); It != All.rend(); ++It) Fn(It->first, It->second);
                return;
            }
            for (int32 i = 0; i < N; ++i)
            {
                const int32* Data; int32 Len; Grid.Row(i, Data, Len);
                for (int32 K = 0; K < Len; ++K)
                {
                    const int32 j = Data ? Data[K] : K;
                    if (j <= i) continue;
                    ++PairCounter;
                    if ((Mut & MutDropPair) && (PairCounter % 17) == 0) continue;
                    Fn(i, j);
                }
            }
        };
        ForEachPair([&](int32 i, int32 j)
        {
            const Particle& Pit = Particles[i];
            const Particle& Pj = Particles[j];
            const Vec3 Diff = Pit.Pos - Pj.Pos;
            const float Dist = static_cast<float>(Diff.Size());
            const float H = 2.f * Pit.RadiusCm;
            const float Hj = 2.f * Pj.RadiusCm;
            const float PairH = std::fmax(H, Hj);
            const bool InSupport = Dist > KINDA_SMALL_NUMBER && Dist < PairH;
            if (Pr) { ++Pr->Candidates; if (InSupport) ++Pr->Hits; ++Pr->PairDistanceTests; }
            if (!InSupport) return;
            AccumulateForcePair(i, j, Diff, Dist, PairH, Accel);
        });
        // Viscosity: second pass over the same half-pair set (baseline order
        // stays pressure-all then viscosity-all).
        PairCounter = 0;
        ForEachPair([&](int32 i, int32 j)
        {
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
                Accel[i] += Damp / std::fmax(Pi.MassKg, KINDA_SMALL_NUMBER);
                Accel[j] -= Damp / std::fmax(Pj.MassKg, KINDA_SMALL_NUMBER);
            }
        });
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
