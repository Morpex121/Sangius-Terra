// WATER-SYSTEM-COMPREHENSIVE-RD-2 — experimental DFSPH C++ candidate (see header).
// STATUS: NATIVE_SOURCE_UNVERIFIED, never compiled in RD-2.
#include "WaterDfsphCandidate.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace WaterDfsph
{
namespace
{
constexpr double Pi = 3.141592653589793238462643383279502884;
constexpr double Eps = 1.0e-300;

inline bool FiniteVec(const Vec3& V)
{
    return std::isfinite(V.x) && std::isfinite(V.y) && std::isfinite(V.z);
}
inline double Clamp(double V, double Lo, double Hi) { return V < Lo ? Lo : (V > Hi ? Hi : V); }
} // namespace

const char* StatusName(EStatus S)
{
    switch (S)
    {
    case EStatus::Ok: return "OK";
    case EStatus::InvalidInput: return "INVALID_INPUT";
    case EStatus::NonFinite: return "NON_FINITE";
    case EStatus::DensityOutOfDomain: return "DENSITY_OUT_OF_DOMAIN";
    case EStatus::CflWorkExhausted: return "CFL_WORK_EXHAUSTED";
    case EStatus::NeighborCapacity: return "NEIGHBOR_CAPACITY_EXCEEDED";
    case EStatus::IterationBudget: return "ITERATION_BUDGET";
    }
    return "UNKNOWN";
}

double FCoreDfsph::CubicWSI(double R, double H)
{
    if (!(R >= 0.0) || !(H > 0.0)) return 0.0;
    const double Q = R / H;
    if (Q >= 2.0) return 0.0;
    const double Sig = 1.0 / (Pi * H * H * H);
    if (Q <= 1.0) return Sig * (1.0 - 1.5 * Q * Q + 0.75 * Q * Q * Q);
    const double D = 2.0 - Q;
    return Sig * 0.25 * D * D * D;
}

Vec3 FCoreDfsph::CubicGradSI(const Vec3& Diff, double H)
{
    if (!(H > 0.0)) return {};
    const double R2 = Diff.Len2();
    const double R = std::sqrt(R2);
    if (!(R > 1.0e-14)) return {};
    const double Q = R / H;
    if (Q >= 2.0) return {};
    const double H4 = H * H * H * H;
    double Radial = 0.0;
    if (Q <= 1.0) Radial = (-3.0 * Q + 2.25 * Q * Q) / (Pi * H4 * R);
    else
    {
        const double D = 2.0 - Q;
        Radial = (-0.75 * D * D) / (Pi * H4 * R);
    }
    return Diff * Radial;
}

double FCoreDfsph::SoundSpeedTaitRef(double Rho, const FParams& P)
{
    const double S = std::max(Rho / P.Rho0KgM3, 1e-12);
    return std::sqrt(P.ViscosityRefB * P.ViscosityRefGamma / P.Rho0KgM3 *
                     std::pow(S, P.ViscosityRefGamma - 1.0));
}

double FCoreDfsph::KineticEnergyJ(const std::vector<FParticle>& Parts)
{
    double E = 0.0;
    for (const FParticle& X : Parts) E += 0.5 * X.MassKg * X.Vel.Len2();
    return E;
}

double FCoreDfsph::GravityPotentialJ(const std::vector<FParticle>& Parts, const Vec3& G)
{
    double U = 0.0;
    for (const FParticle& X : Parts) U -= X.MassKg * G.Dot(X.Pos);
    return U;
}

EStatus FCoreDfsph::Validate(std::string& Why) const
{
    if (!(std::isfinite(Params.Rho0KgM3) && Params.Rho0KgM3 > 0.0)) { Why = "rho0"; return EStatus::InvalidInput; }
    if (!(std::isfinite(Params.SmoothingH) && Params.SmoothingH > 0.0)) { Why = "h"; return EStatus::InvalidInput; }
    if (!(std::isfinite(Params.DtOuter) && Params.DtOuter > 0.0)) { Why = "dt"; return EStatus::InvalidInput; }
    if (!(Params.MaxSubstepDt > 0.0) || !(Params.CflFactor > 0.0)) { Why = "substep"; return EStatus::InvalidInput; }
    if (!(Params.MinIterations >= 0 && Params.MaxIterations >= 1 &&
          Params.MaxIterationsV >= 1)) { Why = "iterations"; return EStatus::InvalidInput; }
    if (!(Params.MaxDensityErrorPct > 0.0) || !(Params.MaxDivergenceErrorPct > 0.0))
    { Why = "error tolerance"; return EStatus::InvalidInput; }
    if (!FiniteVec(Params.Gravity)) { Why = "gravity"; return EStatus::InvalidInput; }
    std::set<std::uint64_t> PosKeys;
    for (const FParticle& X : Particles)
    {
        if (!FiniteVec(X.Pos) || !FiniteVec(X.Vel) || !std::isfinite(X.MassKg) ||
            !std::isfinite(X.VolumeM3))
        { Why = "non-finite particle"; return EStatus::NonFinite; }
        if (!(X.MassKg > 0.0) || !(X.VolumeM3 > 0.0))
        { Why = "mass/volume must be > 0"; return EStatus::InvalidInput; }
    }
    for (const FBoundaryParticle& B : Boundary)
    {
        if (!FiniteVec(B.Pos) || !(B.VolumeM3 > 0.0) || !std::isfinite(B.VolumeM3))
        { Why = "boundary particle"; return EStatus::InvalidInput; }
    }
    return EStatus::Ok;
}

EStatus FCoreDfsph::BuildNeighbors(FNeighborCSR& Out) const
{
    Out = FNeighborCSR{};
    const std::size_t N = Particles.size();
    if (N == 0) return EStatus::InvalidInput;
    if (N > 200000) return EStatus::NeighborCapacity;
    const double H = Params.SmoothingH;
    const double Support = 2.0 * H;
    // Dense counting-sort grid over the fluid bounding box (research scale; production
    // uses a hashed/sparse cell index, CompactNSearch/cuNSearch pattern).
    Vec3 Lo = Particles[0].Pos, Hi = Particles[0].Pos;
    for (const FParticle& X : Particles)
    {
        Lo.x = std::min(Lo.x, X.Pos.x); Lo.y = std::min(Lo.y, X.Pos.y); Lo.z = std::min(Lo.z, X.Pos.z);
        Hi.x = std::max(Hi.x, X.Pos.x); Hi.y = std::max(Hi.y, X.Pos.y); Hi.z = std::max(Hi.z, X.Pos.z);
    }
    const double Cell = Support;
    auto DimOf = [&](double Span) -> int32_t
    {
        return std::max(1, int32_t(std::floor(Span / Cell)) + 1);
    };
    const int32_t DX = DimOf(Hi.x - Lo.x), DY = DimOf(Hi.y - Lo.y), DZ = DimOf(Hi.z - Lo.z);
    const std::size_t NCells = std::size_t(DX) * std::size_t(DY) * std::size_t(DZ);
    if (NCells > 8u * 1024u * 1024u) return EStatus::NeighborCapacity;
    auto CellKey = [&](const Vec3& P) -> std::size_t
    {
        const int32_t Ix = Clamp(int32_t(std::floor((P.x - Lo.x) / Cell)), 0, DX - 1);
        const int32_t Iy = Clamp(int32_t(std::floor((P.y - Lo.y) / Cell)), 0, DY - 1);
        const int32_t Iz = Clamp(int32_t(std::floor((P.z - Lo.z) / Cell)), 0, DZ - 1);
        return (std::size_t(Ix) * std::size_t(DY) + std::size_t(Iy)) * std::size_t(DZ) + std::size_t(Iz);
    };
    std::vector<std::uint32_t> Counts(NCells + 1, 0);
    std::vector<std::size_t> CellOf(N);
    for (std::size_t I = 0; I < N; ++I) { CellOf[I] = CellKey(Particles[I].Pos); ++Counts[CellOf[I] + 1]; }
    for (std::size_t C = 1; C < Counts.size(); ++C) Counts[C] += Counts[C - 1];
    std::vector<std::uint32_t> Sorted(N), Cursor(Counts.begin(), Counts.end() - 1);
    for (std::size_t I = 0; I < N; ++I) Sorted[Cursor[CellOf[I]]++] = std::uint32_t(I);

    // Boundary grid (own bounding box)
    const std::size_t NB = Boundary.size();
    std::vector<std::uint32_t> BCounts, BSorted;
    int32_t BDX = 1, BDY = 1, BDZ = 1;
    Vec3 BLo{}, BHi{};
    if (NB > 0)
    {
        BLo = BHi = Boundary[0].Pos;
        for (const FBoundaryParticle& B : Boundary)
        {
            BLo.x = std::min(BLo.x, B.Pos.x); BLo.y = std::min(BLo.y, B.Pos.y); BLo.z = std::min(BLo.z, B.Pos.z);
            BHi.x = std::max(BHi.x, B.Pos.x); BHi.y = std::max(BHi.y, B.Pos.y); BHi.z = std::max(BHi.z, B.Pos.z);
        }
        BDX = DimOf(BHi.x - BLo.x); BDY = DimOf(BHi.y - BLo.y); BDZ = DimOf(BHi.z - BLo.z);
        const std::size_t BNC = std::size_t(BDX) * std::size_t(BDY) * std::size_t(BDZ);
        BCounts.assign(BNC + 1, 0);
        std::vector<std::size_t> BCell(NB);
        for (std::size_t I = 0; I < NB; ++I)
        {
            const Vec3& P = Boundary[I].Pos;
            const int32_t Ix = Clamp(int32_t(std::floor((P.x - BLo.x) / Cell)), 0, BDX - 1);
            const int32_t Iy = Clamp(int32_t(std::floor((P.y - BLo.y) / Cell)), 0, BDY - 1);
            const int32_t Iz = Clamp(int32_t(std::floor((P.z - BLo.z) / Cell)), 0, BDZ - 1);
            BCell[I] = (std::size_t(Ix) * std::size_t(BDY) + std::size_t(Iy)) * std::size_t(BDZ) + std::size_t(Iz);
            ++BCounts[BCell[I] + 1];
        }
        for (std::size_t C = 1; C < BCounts.size(); ++C) BCounts[C] += BCounts[C - 1];
        BSorted.assign(NB, 0);
        std::vector<std::uint32_t> BCursor(BCounts.begin(), BCounts.end() - 1);
        for (std::size_t I = 0; I < NB; ++I) BSorted[BCursor[BCell[I]]++] = std::uint32_t(I);
    }

    Out.Offsets.assign(N + 1, 0);
    Out.BOffsets.assign(N + 1, 0);
    Out.Ids.reserve(N * 32);
    Out.BIds.reserve(N * 24);
    std::vector<int32_t> PerParticle(N, 0);
    for (std::size_t I = 0; I < N; ++I)
    {
        Out.Offsets[I] = std::uint32_t(Out.Ids.size());
        Out.BOffsets[I] = std::uint32_t(Out.BIds.size());
        const Vec3& Pi = Particles[I].Pos;
        const int32_t Cx = Clamp(int32_t(std::floor((Pi.x - Lo.x) / Cell)), 0, DX - 1);
        const int32_t Cy = Clamp(int32_t(std::floor((Pi.y - Lo.y) / Cell)), 0, DY - 1);
        const int32_t Cz = Clamp(int32_t(std::floor((Pi.z - Lo.z) / Cell)), 0, DZ - 1);
        int32_t Count = 0;
        for (int32_t Dz = -1; Dz <= 1; ++Dz)
        for (int32_t Dy = -1; Dy <= 1; ++Dy)
        for (int32_t Dx = -1; Dx <= 1; ++Dx)
        {
            const int32_t X = Cx + Dx, Y = Cy + Dy, Z = Cz + Dz;
            if (X < 0 || Y < 0 || Z < 0 || X >= DX || Y >= DY || Z >= DZ) continue;
            const std::size_t C = (std::size_t(X) * std::size_t(DY) + std::size_t(Y)) * std::size_t(DZ) + std::size_t(Z);
            for (std::uint32_t K = Counts[C]; K < Counts[C + 1]; ++K)
            {
                const std::uint32_t J = Sorted[K];
                if (J == I) continue;
                ++Out.Visits;
                const Vec3 D = Pi - Particles[J].Pos;
                if (D.Len2() < Support * Support) { Out.Ids.push_back(J); ++Count; }
            }
        }
        if (NB > 0)
        {
            const int32_t BCx = Clamp(int32_t(std::floor((Pi.x - BLo.x) / Cell)), 0, BDX - 1);
            const int32_t BCy = Clamp(int32_t(std::floor((Pi.y - BLo.y) / Cell)), 0, BDY - 1);
            const int32_t BCz = Clamp(int32_t(std::floor((Pi.z - BLo.z) / Cell)), 0, BDZ - 1);
            for (int32_t Dz = -1; Dz <= 1; ++Dz)
            for (int32_t Dy = -1; Dy <= 1; ++Dy)
            for (int32_t Dx = -1; Dx <= 1; ++Dx)
            {
                const int32_t X = BCx + Dx, Y = BCy + Dy, Z = BCz + Dz;
                if (X < 0 || Y < 0 || Z < 0 || X >= BDX || Y >= BDY || Z >= BDZ) continue;
                const std::size_t C = (std::size_t(X) * std::size_t(BDY) + std::size_t(Y)) * std::size_t(BDZ) + std::size_t(Z);
                for (std::uint32_t K = BCounts[C]; K < BCounts[C + 1]; ++K)
                {
                    const std::uint32_t J = BSorted[K];
                    ++Out.Visits;
                    const Vec3 D = Pi - Boundary[J].Pos;
                    if (D.Len2() < Support * Support) { Out.BIds.push_back(J); ++Count; }
                }
            }
        }
        PerParticle[I] = Count;
        if (Params.MaxNeighborsPerParticle > 0 && Count > Params.MaxNeighborsPerParticle)
        {
            Out.bTruncated = true;
            Out.Offsets[N] = std::uint32_t(Out.Ids.size());
            Out.BOffsets[N] = std::uint32_t(Out.BIds.size());
            return EStatus::NeighborCapacity;
        }
    }
    Out.Offsets[N] = std::uint32_t(Out.Ids.size());
    Out.BOffsets[N] = std::uint32_t(Out.BIds.size());
    return EStatus::Ok;
}

EStatus FCoreDfsph::ComputeDensityAndFactors(const FNeighborCSR& Nb,
                                             std::vector<double>& Rho,
                                             std::vector<double>& Factor)
{
    const std::size_t N = Particles.size();
    const double H = Params.SmoothingH;
    const double Rho0 = Params.Rho0KgM3;
    Rho.assign(N, 0.0);
    std::vector<Vec3> GradSum(N, Vec3{});
    std::vector<double> SumGradSq(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        const double SelfW = CubicWSI(0.0, H);
        Rho[I] = Particles[I].MassKg * SelfW;
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            const Vec3 D = Particles[I].Pos - Particles[J].Pos;
            const double R = D.Len();
            Rho[I] += Particles[J].MassKg * CubicWSI(R, H);
            const Vec3 G = CubicGradSI(D, H) * Particles[J].VolumeM3; // V_j * grad_i W
            GradSum[I] += G;
            SumGradSq[I] += G.Len2();
        }
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
        {
            const std::uint32_t B = Nb.BIds[K];
            const Vec3 D = Particles[I].Pos - Boundary[B].Pos;
            const double R = D.Len();
            Rho[I] += Rho0 * Boundary[B].VolumeM3 * CubicWSI(R, H);
            GradSum[I] += CubicGradSI(D, H) * (Params.BoundaryPressureFactor * Boundary[B].VolumeM3);
        }
    }
    for (std::size_t I = 0; I < N; ++I)
    {
        const double Diag = SumGradSq[I] + GradSum[I].Len2();
        Factor[I] = (Diag > 1e-20) ? 1.0 / Diag : 0.0;
        if (!std::isfinite(Rho[I]) || Rho[I] < 1e-3 || Rho[I] > 1e9)
            return EStatus::DensityOutOfDomain;
        if (!std::isfinite(Factor[I])) return EStatus::NonFinite;
    }
    return EStatus::Ok;
}

EStatus FCoreDfsph::ComputePressureAccel(const FNeighborCSR& Nb,
                                        const std::vector<Vec3>& GradFluid,
                                        const std::vector<Vec3>& GradBoundary,
                                        const std::vector<double>& Rho,
                                        const std::vector<double>& Pvec,
                                        std::vector<Vec3>& Accel) const
{
    (void)Rho;
    const std::size_t N = Particles.size();
    Accel.assign(N, Vec3{});
    for (std::size_t I = 0; I < N; ++I)
    {
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            const double Sum = Pvec[I] + Pvec[J];
            // GradFluid[K] = V_j * gradW_ij: each particle is accumulated in its own loop,
            // so a_i = -sum_j V_j (p_i+p_j) gradW_ij (pairs are symmetric by construction).
            Accel[I] -= GradFluid[K] * Sum;
        }
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
        {
            Accel[I] -= GradBoundary[K] * (Params.BoundaryPressureFactor * Pvec[I]);
        }
    }
    return EStatus::Ok;
}

void FCoreDfsph::ComputeDelta(const FNeighborCSR& Nb,
                              const std::vector<Vec3>& GradFluid,
                              const std::vector<Vec3>& GradBoundary,
                              std::vector<double>& OutDelta) const
{
    const std::size_t N = Particles.size();
    OutDelta.assign(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        double Sum = 0.0;
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            const Vec3 D = Particles[I].Pos - Particles[J].Pos;
            const Vec3 G = CubicGradSI(D, Params.SmoothingH);
            Sum += (Particles[I].Vel - Particles[J].Vel).Dot(G);
        }
        OutDelta[I] += Particles[I].VolumeM3 * Sum;
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
        {
            const std::uint32_t B = Nb.BIds[K];
            const Vec3 D = Particles[I].Pos - Boundary[B].Pos;
            const Vec3 G = CubicGradSI(D, Params.SmoothingH) * Boundary[B].VolumeM3;
            OutDelta[I] += Particles[I].Vel.Dot(G);
        }
    }
    (void)GradFluid; (void)GradBoundary;
}

void FCoreDfsph::ComputeAijPj(const FNeighborCSR& Nb,
                              const std::vector<Vec3>& GradFluid,
                              const std::vector<Vec3>& GradBoundary,
                              const std::vector<Vec3>& Accel,
                              std::vector<double>& OutAijPj) const
{
    const std::size_t N = Particles.size();
    OutAijPj.assign(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            const Vec3 D = Particles[I].Pos - Particles[J].Pos;
            const Vec3 G = CubicGradSI(D, Params.SmoothingH);
            const double Dot = (Accel[I] - Accel[J]).Dot(G);
            // Each particle sums its own row (like SPlisHSPlasH compute_aij_pj per i).
            OutAijPj[I] += Particles[I].VolumeM3 * Dot;
        }
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
        {
            const std::uint32_t B = Nb.BIds[K];
            (void)B;
            // grad boundary stored as V_b * gradW; boundary term = V_b * a_i . gradW
            OutAijPj[I] += Accel[I].Dot(GradBoundary[K]);
        }
    }
    (void)GradFluid;
}

void FCoreDfsph::NeighborCounts(const FNeighborCSR& Nb, std::vector<int32_t>& Out) const
{
    const std::size_t N = Particles.size();
    Out.assign(N, 0);
    for (std::size_t I = 0; I < N; ++I)
        Out[I] = int32_t((Nb.Offsets[I + 1] - Nb.Offsets[I]) + (Nb.BOffsets[I + 1] - Nb.BOffsets[I]));
}

void FCoreDfsph::ApplyViscosity(const FNeighborCSR& Nb,
                                const std::vector<Vec3>& GradFluid,
                                const std::vector<double>& Rho,
                                double Dt,
                                double& InOutDissipatedJ)
{
    (void)GradFluid;
    const std::size_t N = Particles.size();
    if (!(Params.MonaghanAlpha > 0.0)) return;
    std::vector<Vec3> Dv(N, Vec3{});
    for (std::size_t I = 0; I < N; ++I)
    {
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            if (J <= I) continue;
            const Vec3 D = Particles[I].Pos - Particles[J].Pos;
            const double R2 = D.Len2();
            const double R = std::sqrt(R2);
            const double H = Params.SmoothingH;
            if (!(R2 < 4.0 * H * H) || !(R2 > 0.0)) continue;
            const double VdotR = (Particles[I].Vel - Particles[J].Vel).Dot(D);
            if (!(VdotR < 0.0)) continue;
            const double CI = SoundSpeedTaitRef(Rho[I], Params);
            const double CJ = SoundSpeedTaitRef(Rho[J], Params);
            const double CB = 0.5 * (CI + CJ);
            const double Rhobar = 0.5 * (Rho[I] + Rho[J]);
            const double Eps2 = Params.MonaghanEps * Params.MonaghanEps * 4.0 * H * H;
            const double Pi = -Params.MonaghanAlpha * CB * (2.0 * H) * VdotR /
                              std::max(Rhobar * (R2 + Eps2), 1e-30);
            const Vec3 Grad = CubicGradSI(D, H);
            const Vec3 Fi = Grad * (-Particles[I].MassKg * Particles[J].MassKg * Pi);
            Dv[I] += Fi / Particles[I].MassKg;
            Dv[J] -= Fi / Particles[J].MassKg;
            const double Power = Fi.Dot(Particles[I].Vel - Particles[J].Vel);
            if (Power < 0.0) InOutDissipatedJ += -Power * Dt;
        }
    }
    for (std::size_t I = 0; I < N; ++I) Particles[I].Vel += Dv[I] * Dt;
}

EStatus FCoreDfsph::BuildDensity()
{
    std::string Why;
    const EStatus St = Validate(Why);
    if (St != EStatus::Ok) return St;
    const std::size_t N = Particles.size();
    const double H = Params.SmoothingH;
    const double Rho0 = Params.Rho0KgM3;
    std::vector<double> Rho(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        Rho[I] = Particles[I].MassKg * CubicWSI(0.0, H);
        for (std::size_t J = 0; J < N; ++J)
        {
            if (I == J) continue;
            const double R = (Particles[I].Pos - Particles[J].Pos).Len();
            Rho[I] += Particles[J].MassKg * CubicWSI(R, H);
        }
        for (const FBoundaryParticle& B : Boundary)
        {
            const double R = (Particles[I].Pos - B.Pos).Len();
            Rho[I] += Rho0 * B.VolumeM3 * CubicWSI(R, H);
        }
        Particles[I].DensityKgM3 = Rho[I];
    }
    return EStatus::Ok;
}

EStatus FCoreDfsph::Step(double DtOuter, FStepResult& Out)
{
    Out = FStepResult{};
    Out.Status = EStatus::Ok;
    std::string Why;
    EStatus St = Validate(Why);
    if (St != EStatus::Ok) { Out.Status = St; Out.Reason = Why; return St; }
    if (!(std::isfinite(DtOuter) && DtOuter > 0.0))
    { Out.Status = EStatus::InvalidInput; Out.Reason = "dt must be finite > 0"; return Out.Status; }
    const std::size_t N = Particles.size();
    const double Rho0 = Params.Rho0KgM3;
    const double H = Params.SmoothingH;
    Out.Ledger.KineticStartJ = KineticEnergyJ(Particles);
    double Remaining = DtOuter;
    while (Remaining > DtOuter * 1e-12)
    {
        // Adaptive timestep: respect MaxSubstepDt and CFL on advective/acoustic scales
        double VMax = 0.0, CMax = 0.0;
        for (const FParticle& X : Particles)
        {
            VMax = std::max(VMax, X.Vel.Len());
            CMax = std::max(CMax, SoundSpeedTaitRef(std::max(X.DensityKgM3, 1.0), Params));
        }
        double DtAllowed = Params.MaxSubstepDt;
        if (VMax > 1e-12) DtAllowed = std::min(DtAllowed, Params.CflFactor * 2.0 * H / VMax);
        if (CMax > 1e-12) DtAllowed = std::min(DtAllowed, Params.CflFactor * 2.0 * H / CMax);
        const double Dt = std::min(Remaining, DtAllowed);
        if (!(Dt > 0.0)) { Out.Status = EStatus::CflWorkExhausted; Out.Reason = "dt <= 0"; break; }

        FNeighborCSR Nb;
        St = BuildNeighbors(Nb);
        if (St != EStatus::Ok) { Out.Status = St; Out.Reason = "neighbor build failed"; break; }
        if (Params.MaxPairVisits > 0 && Nb.Visits > Params.MaxPairVisits)
        { Out.Status = EStatus::CflWorkExhausted; Out.Reason = "pair visit budget"; break; }

        std::vector<double> Rho, Factor;
        St = ComputeDensityAndFactors(Nb, Rho, Factor);
        if (St != EStatus::Ok) { Out.Status = St; Out.Reason = "density domain"; break; }
        for (std::size_t I = 0; I < N; ++I)
        {
            Particles[I].DensityKgM3 = Rho[I];
            Out.Ledger.MaxDensityKgM3 = std::max(Out.Ledger.MaxDensityKgM3, Rho[I]);
            Out.Ledger.MinDensityKgM3 = std::min(Out.Ledger.MinDensityKgM3, Rho[I]);
        }

        // Pair gradient caches: fluid V_j*gradW and boundary V_b*gradW
        std::vector<Vec3> GradFluid(Nb.Ids.size()), GradBoundary(Nb.BIds.size());
        for (std::size_t I = 0; I < N; ++I)
        {
            for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
            {
                const std::uint32_t J = Nb.Ids[K];
                GradFluid[K] = CubicGradSI(Particles[I].Pos - Particles[J].Pos, H) * Particles[J].VolumeM3;
            }
            for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
            {
                const std::uint32_t B = Nb.BIds[K];
                GradBoundary[K] = CubicGradSI(Particles[I].Pos - Boundary[B].Pos, H) * Boundary[B].VolumeM3;
            }
        }
        std::vector<int32_t> NCount;
        NeighborCounts(Nb, NCount);
        std::vector<bool> Deficient(N, false);
        for (std::size_t I = 0; I < N; ++I) Deficient[I] = NCount[I] < 20;

        // ---- divergence solve (Algorithm 2, Bender & Koschier 2015/2017)
        if (Params.bUseDivergenceSolver)
        {
            std::vector<double> Delta(N, 0.0);
            // fluid part
            for (std::size_t I = 0; I < N; ++I)
            {
                double Sum = 0.0;
                for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
                {
                    const std::uint32_t J = Nb.Ids[K];
                    const Vec3 D = Particles[I].Pos - Particles[J].Pos;
                    Sum += (Particles[I].Vel - Particles[J].Vel).Dot(CubicGradSI(D, H));
                }
                Delta[I] += Particles[I].VolumeM3 * Sum;
            }
            // boundary part
            for (std::size_t I = 0; I < N; ++I)
            {
                for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
                {
                    const std::uint32_t B = Nb.BIds[K];
                    const Vec3 D = Particles[I].Pos - Boundary[B].Pos;
                    Delta[I] += Boundary[B].VolumeM3 * Particles[I].Vel.Dot(CubicGradSI(D, H));
                }
            }
            std::vector<double> DensityAdv(N);
            for (std::size_t I = 0; I < N; ++I)
            {
                DensityAdv[I] = Deficient[I] ? 0.0 : std::max(Delta[I], 0.0);
            }
            std::vector<double> FactorV(N);
            for (std::size_t I = 0; I < N; ++I) FactorV[I] = Factor[I] / Dt;
            std::vector<double> Pv(N);
            for (std::size_t I = 0; I < N; ++I) Pv[I] = DensityAdv[I] * FactorV[I];
            const double Eta = (1.0 / Dt) * Params.MaxDivergenceErrorPct * 0.01 * Rho0;
            int32_t Iter = 0;
            bool bConverged = false;
            std::vector<Vec3> Accel; std::vector<double> Aij;
            while ((!bConverged || Iter < 1) && Iter < Params.MaxIterationsV)
            {
                ComputePressureAccel(Nb, GradFluid, GradBoundary, Rho, Pv, Accel);
                ComputeAijPj(Nb, GradFluid, GradBoundary, Accel, Aij);
                double DensityError = 0.0;
                for (std::size_t I = 0; I < N; ++I)
                {
                    const double AijDt = Aij[I] * Dt;
                    double Resid = std::min(-DensityAdv[I] - AijDt, 0.0);
                    if (Deficient[I]) Resid = 0.0;
                    Pv[I] = std::max(Pv[I] - 0.5 * Resid * FactorV[I], 0.0);
                    DensityError -= Rho0 * Resid;
                }
                bConverged = (DensityError / double(N)) <= Eta;
                ++Iter;
            }
            Out.Ledger.TotalDivergenceIterations += Iter;
            ComputePressureAccel(Nb, GradFluid, GradBoundary, Rho, Pv, Accel);
            const double Ke0 = KineticEnergyJ(Particles);
            for (std::size_t I = 0; I < N; ++I)
            {
                Particles[I].Vel += Accel[I] * Dt;
                for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
                {
                    const std::uint32_t B = Nb.BIds[K];
                    const Vec3 Ab = GradBoundary[K] * (-Params.BoundaryPressureFactor * Pv[I]);
                    Out.Ledger.BoundaryImpulseNs -= Ab * (Particles[I].MassKg * Dt);
                }
            }
            Out.Ledger.PressureWorkJ += KineticEnergyJ(Particles) - Ke0;
            for (std::size_t I = 0; I < N; ++I) Factor[I] = FactorV[I] * Dt;
        }

        // ---- non-pressure forces: gravity and Monaghan viscosity
        for (FParticle& X : Particles) X.Vel += Params.Gravity * Dt;
        ApplyViscosity(Nb, GradFluid, Rho, Dt, Out.Ledger.ViscousDissipatedJ);

        // ---- constant density solve (Algorithm 3)
        std::vector<double> Delta2(N, 0.0);
        for (std::size_t I = 0; I < N; ++I)
        {
            double Sum = 0.0;
            for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
            {
                const std::uint32_t J = Nb.Ids[K];
                const Vec3 D = Particles[I].Pos - Particles[J].Pos;
                Sum += (Particles[I].Vel - Particles[J].Vel).Dot(CubicGradSI(D, H));
            }
            Delta2[I] += Particles[I].VolumeM3 * Sum;
            for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
            {
                const std::uint32_t B = Nb.BIds[K];
                const Vec3 D = Particles[I].Pos - Boundary[B].Pos;
                Delta2[I] += Boundary[B].VolumeM3 * Particles[I].Vel.Dot(CubicGradSI(D, H));
            }
        }
        std::vector<double> DensityAdvP(N);
        for (std::size_t I = 0; I < N; ++I) DensityAdvP[I] = Rho[I] / Rho0 + Dt * Delta2[I];
        std::vector<double> FactorP(N);
        for (std::size_t I = 0; I < N; ++I) FactorP[I] = Factor[I] / (Dt * Dt);
        std::vector<double> Pv(N);
        for (std::size_t I = 0; I < N; ++I)
        {
            const double S0 = 1.0 - DensityAdvP[I];
            Pv[I] = -std::min(S0, 0.0) * FactorP[I];
        }
        const double EtaP = Params.MaxDensityErrorPct * 0.01 * Rho0;
        int32_t IterP = 0;
        bool bConvP = false;
        std::vector<Vec3> AccelP; std::vector<double> AijP;
        while ((!bConvP || IterP < Params.MinIterations) && IterP < Params.MaxIterations)
        {
            ComputePressureAccel(Nb, GradFluid, GradBoundary, Rho, Pv, AccelP);
            ComputeAijPj(Nb, GradFluid, GradBoundary, AccelP, AijP);
            double DensityError = 0.0;
            for (std::size_t I = 0; I < N; ++I)
            {
                const double AijDt2 = AijP[I] * (Dt * Dt);
                const double S0 = 1.0 - DensityAdvP[I];
                const double Resid = std::min(S0 - AijDt2, 0.0);
                Pv[I] = std::max(Pv[I] - 0.5 * (S0 - AijDt2) * FactorP[I], 0.0);
                DensityError -= Rho0 * Resid;
            }
            bConvP = (DensityError / double(N)) <= EtaP;
            ++IterP;
        }
        Out.Ledger.TotalDensityIterations += IterP;
        ComputePressureAccel(Nb, GradFluid, GradBoundary, Rho, Pv, AccelP);
        {
            const double Ke0 = KineticEnergyJ(Particles);
            for (std::size_t I = 0; I < N; ++I)
            {
                Particles[I].Vel += AccelP[I] * Dt;
                for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
                {
                    const std::uint32_t B = Nb.BIds[K];
                    const Vec3 Ab = GradBoundary[K] * (-Params.BoundaryPressureFactor * Pv[I]);
                    Out.Ledger.BoundaryImpulseNs -= Ab * (Particles[I].MassKg * Dt);
                }
            }
            Out.Ledger.PressureWorkJ += KineticEnergyJ(Particles) - Ke0;
        }

        // final positions
        for (FParticle& X : Particles) X.Pos += X.Vel * Dt;
        for (FParticle& X : Particles)
        {
            if (!FiniteVec(X.Pos) || !FiniteVec(X.Vel))
            { Out.Status = EStatus::NonFinite; Out.Reason = "non-finite after substep"; break; }
        }
        if (Out.Status != EStatus::Ok && Out.Status != EStatus::InvalidInput) break;
        ++Out.Ledger.Substeps;
        Remaining -= Dt;
        if (Remaining < DtOuter * 1e-12) Remaining = 0.0;
    }
    Out.Ledger.KineticEndJ = KineticEnergyJ(Particles);
    Out.RemainingS = Remaining;
    return Out.Status;
}
} // namespace WaterDfsph
