// WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 — DFSPH R3 research candidate.
// STATUS: NATIVE_SOURCE_UNVERIFIED, BUILD_NOT_RUN (never compiled).
#include "WaterDfsphR3.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace WaterDfsphR3
{
namespace
{
constexpr double Pi = 3.141592653589793238462643383279502884;
constexpr double Eps = 1e-300;
bool Finite(double V) { return std::isfinite(V); }
bool FiniteVec(const Vec3& V) { return Finite(V.x) && Finite(V.y) && Finite(V.z); }
} // namespace

const char* StatusName(EStatus S)
{
    switch (S)
    {
    case EStatus::Ok: return "OK";
    case EStatus::InvalidInput: return "INVALID_INPUT";
    case EStatus::NonFiniteState: return "NON_FINITE_STATE";
    case EStatus::NonFiniteField: return "NON_FINITE_FIELD";
    case EStatus::InvalidMass: return "INVALID_MASS";
    case EStatus::InvalidH: return "INVALID_H";
    case EStatus::DensityOutOfDomain: return "DENSITY_OUT_OF_DOMAIN";
    case EStatus::NeighborCapacity: return "NEIGHBOR_CAPACITY_EXCEEDED";
    case EStatus::CflWorkExhausted: return "CFL_WORK_EXHAUSTED";
    case EStatus::RhoGuard: return "RHO_GUARD";
    case EStatus::BudgetExhausted: return "BUDGET_EXHAUSTED";
    }
    return "UNKNOWN";
}

double FCoreDfsphR3::CubicW(double R, double H)
{
    if (!(R >= 0.0) || !(H > 0.0)) return 0.0;
    const double Q = R / H;
    if (Q >= 2.0) return 0.0;
    const double Sig = 1.0 / (Pi * H * H * H);
    if (Q <= 1.0) return Sig * (1.0 - 1.5 * Q * Q + 0.75 * Q * Q * Q);
    const double D = 2.0 - Q;
    return Sig * 0.25 * D * D * D;
}

Vec3 FCoreDfsphR3::CubicGrad(const Vec3& Diff, double H)
{
    if (!(H > 0.0)) return {};
    const double R2 = Diff.Len2();
    const double R = std::sqrt(R2);
    if (!(R > 1e-14)) return {};
    const double Q = R / H;
    if (Q >= 2.0) return {};
    const double H4 = H * H * H * H;
    double Radial;
    if (Q <= 1.0) Radial = (-3.0 * Q + 2.25 * Q * Q) / (Pi * H4 * R);
    else { const double D = 2.0 - Q; Radial = (-0.75 * D * D) / (Pi * H4 * R); }
    return Diff * Radial;
}

double FCoreDfsphR3::SoundSpeedRef(double Rho, const FParams& P)
{
    const double S = std::max(Rho / P.Rho0KgM3, 1e-12);
    return std::sqrt(P.ViscosityRefB * P.ViscosityRefGamma / P.Rho0KgM3 *
                     std::pow(S, P.ViscosityRefGamma - 1.0));
}

double FCoreDfsphR3::Kinetic(const std::vector<FParticle>& Parts)
{
    double E = 0.0;
    for (const FParticle& X : Parts) E += 0.5 * X.MassKg * X.Vel.Len2();
    return E;
}

EStatus FCoreDfsphR3::Validate(std::string& Why) const
{
    if (!(Finite(Params.Rho0KgM3) && Params.Rho0KgM3 > 0.0)) { Why = "rho0"; return EStatus::InvalidInput; }
    if (!(Finite(Params.SmoothingH) && Params.SmoothingH > 0.0)) { Why = "h"; return EStatus::InvalidH; }
    if (!(Finite(Params.DtOuter) && Params.DtOuter > 0.0)) { Why = "dt"; return EStatus::InvalidInput; }
    if (!(Params.MaxSubstepDt > 0.0) || !(Params.CflFactor > 0.0) || !(Params.MaxIterations >= 1) ||
        !(Params.MaxIterationsV >= 1) || !(Params.MinIterations >= 0))
    { Why = "params"; return EStatus::InvalidInput; }
    if (!FiniteVec(Params.Gravity)) { Why = "gravity"; return EStatus::NonFiniteField; }
    for (const FParticle& X : Particles)
    {
        if (!FiniteVec(X.Pos) || !FiniteVec(X.Vel) || !Finite(X.MassKg) || !Finite(X.VolumeM3) || !Finite(X.DensityKgM3))
        { Why = "non-finite particle"; return EStatus::NonFiniteState; }
        if (!(X.MassKg > 0.0) || !(X.VolumeM3 > 0.0)) { Why = "mass/volume"; return EStatus::InvalidMass; }
    }
    for (const FBoundaryParticle& B : Boundary)
    {
        if (!FiniteVec(B.Pos) || !FiniteVec(B.Vel) || !(B.VolumeM3 > 0.0) || !Finite(B.VolumeM3))
        { Why = "boundary"; return EStatus::InvalidInput; }
    }
    return EStatus::Ok;
}

EStatus FCoreDfsphR3::BuildNeighbors(FNeighborCSR& Out, std::vector<Vec3>& OutGradFluid,
                                     std::vector<Vec3>& OutGradBoundary) const
{
    Out = FNeighborCSR{};
    OutGradFluid.clear(); OutGradBoundary.clear();
    const std::size_t N = Particles.size();
    if (N == 0) return EStatus::InvalidInput;
    const double H = Params.SmoothingH;
    const double Support = 2.0 * H;
    // Dense counting-sort grid for research scale; hashed grid for sparse production is
    // listed as PORT_MATRIX gap (GPU shader uses hashed cells).
    Vec3 Lo = Particles[0].Pos, Hi = Particles[0].Pos;
    for (const FParticle& X : Particles)
    {
        Lo.x = std::min(Lo.x, X.Pos.x); Lo.y = std::min(Lo.y, X.Pos.y); Lo.z = std::min(Lo.z, X.Pos.z);
        Hi.x = std::max(Hi.x, X.Pos.x); Hi.y = std::max(Hi.y, X.Pos.y); Hi.z = std::max(Hi.z, X.Pos.z);
    }
    auto Dim = [&](double Span) { return std::max(1, int32_t(std::floor(Span / Support)) + 1); };
    const int32_t DX = Dim(Hi.x - Lo.x), DY = Dim(Hi.y - Lo.y), DZ = Dim(Hi.z - Lo.z);
    const std::size_t NCells = std::size_t(DX) * DY * DZ;
    if (NCells > 8u * 1024u * 1024u) return EStatus::NeighborCapacity;
    auto CellKey = [&](const Vec3& P) -> std::size_t
    {
        int32_t Ix = std::min(DX - 1, std::max(0, int32_t(std::floor((P.x - Lo.x) / Support))));
        int32_t Iy = std::min(DY - 1, std::max(0, int32_t(std::floor((P.y - Lo.y) / Support))));
        int32_t Iz = std::min(DZ - 1, std::max(0, int32_t(std::floor((P.z - Lo.z) / Support))));
        return (std::size_t(Ix) * DY + Iy) * DZ + Iz;
    };
    std::vector<std::uint32_t> Counts(NCells + 1, 0), CellOf(N);
    for (std::size_t I = 0; I < N; ++I) { CellOf[I] = std::uint32_t(CellKey(Particles[I].Pos)); ++Counts[CellOf[I] + 1]; }
    for (std::size_t C = 1; C < Counts.size(); ++C) Counts[C] += Counts[C - 1];
    std::vector<std::uint32_t> Sorted(N), Cursor(Counts.begin(), Counts.end() - 1);
    for (std::size_t I = 0; I < N; ++I) Sorted[Cursor[CellOf[I]]++] = std::uint32_t(I);

    // Boundary grid (hashed would be better; dense on boundary bounding box here)
    const std::size_t NB = Boundary.size();
    std::vector<std::uint32_t> BCounts, BSorted;
    int32_t BDX = 1, BDY = 1, BDZ = 1; Vec3 BLo{}, BHi{};
    if (NB > 0)
    {
        BLo = BHi = Boundary[0].Pos;
        for (const FBoundaryParticle& B : Boundary)
        {
            BLo.x = std::min(BLo.x, B.Pos.x); BLo.y = std::min(BLo.y, B.Pos.y); BLo.z = std::min(BLo.z, B.Pos.z);
            BHi.x = std::max(BHi.x, B.Pos.x); BHi.y = std::max(BHi.y, B.Pos.y); BHi.z = std::max(BHi.z, B.Pos.z);
        }
        BDX = Dim(BHi.x - BLo.x); BDY = Dim(BHi.y - BLo.y); BDZ = Dim(BHi.z - BLo.z);
        const std::size_t BNC = std::size_t(BDX) * BDY * BDZ;
        if (BNC > 8u * 1024u * 1024u) return EStatus::NeighborCapacity;
        BCounts.assign(BNC + 1, 0);
        std::vector<std::size_t> BCell(NB);
        for (std::size_t I = 0; I < NB; ++I)
        {
            const Vec3& P = Boundary[I].Pos;
            int32_t Ix = std::min(BDX - 1, std::max(0, int32_t(std::floor((P.x - BLo.x) / Support))));
            int32_t Iy = std::min(BDY - 1, std::max(0, int32_t(std::floor((P.y - BLo.y) / Support))));
            int32_t Iz = std::min(BDZ - 1, std::max(0, int32_t(std::floor((P.z - BLo.z) / Support))));
            BCell[I] = (std::size_t(Ix) * BDY + Iy) * BDZ + Iz;
            ++BCounts[BCell[I] + 1];
        }
        for (std::size_t C = 1; C < BCounts.size(); ++C) BCounts[C] += BCounts[C - 1];
        BSorted.assign(NB, 0);
        std::vector<std::uint32_t> BCursor(BCounts.begin(), BCounts.end() - 1);
        for (std::size_t I = 0; I < NB; ++I) BSorted[BCursor[BCell[I]]++] = std::uint32_t(I);
    }

    Out.Offsets.assign(N + 1, 0); Out.BOffsets.assign(N + 1, 0);
    Out.Ids.reserve(N * 32); Out.BIds.reserve(N * 24);
    // Deterministic particle order: sorted by position key then original index? Baseline uses
    // particle vector order; deterministic because BuildNeighbors iterates sorted cell ranges.
    for (std::size_t I = 0; I < N; ++I)
    {
        Out.Offsets[I] = std::uint32_t(Out.Ids.size());
        Out.BOffsets[I] = std::uint32_t(Out.BIds.size());
        const Vec3& Pi = Particles[I].Pos;
        const std::size_t CI = CellOf[I];
        const int32_t Cx = int32_t(CI / (std::size_t(DY) * DZ));
        const int32_t Cy = int32_t((CI / DZ) % DY);
        const int32_t Cz = int32_t(CI % DZ);
        int32_t Count = 0;
        for (int32_t Dz = -1; Dz <= 1; ++Dz)
        for (int32_t Dy = -1; Dy <= 1; ++Dy)
        for (int32_t Dx = -1; Dx <= 1; ++Dx)
        {
            const int32_t X = Cx + Dx, Y = Cy + Dy, Z = Cz + Dz;
            if (X < 0 || Y < 0 || Z < 0 || X >= DX || Y >= DY || Z >= DZ) continue;
            const std::size_t C = (std::size_t(X) * DY + Y) * DZ + Z;
            for (std::uint32_t K = Counts[C]; K < Counts[C + 1]; ++K)
            {
                const std::uint32_t J = Sorted[K];
                if (J == I) continue;
                ++Out.Visits;
                const Vec3 D = Pi - Particles[J].Pos;
                if (D.Len2() < Support * Support)
                {
                    Out.Ids.push_back(J);
                    OutGradFluid.push_back(CubicGrad(D, H) * Particles[J].VolumeM3);
                    ++Count;
                }
            }
        }
        if (NB > 0)
        {
            const int32_t BCx = std::min(BDX - 1, std::max(0, int32_t(std::floor((Pi.x - BLo.x) / Support))));
            const int32_t BCy = std::min(BDY - 1, std::max(0, int32_t(std::floor((Pi.y - BLo.y) / Support))));
            const int32_t BCz = std::min(BDZ - 1, std::max(0, int32_t(std::floor((Pi.z - BLo.z) / Support))));
            for (int32_t Dz = -1; Dz <= 1; ++Dz)
            for (int32_t Dy = -1; Dy <= 1; ++Dy)
            for (int32_t Dx = -1; Dx <= 1; ++Dx)
            {
                const int32_t X = BCx + Dx, Y = BCy + Dy, Z = BCz + Dz;
                if (X < 0 || Y < 0 || Z < 0 || X >= BDX || Y >= BDY || Z >= BDZ) continue;
                const std::size_t C = (std::size_t(X) * BDY + Y) * BDZ + Z;
                for (std::uint32_t K = BCounts[C]; K < BCounts[C + 1]; ++K)
                {
                    const std::uint32_t J = BSorted[K];
                    ++Out.Visits;
                    const Vec3 D = Pi - Boundary[J].Pos;
                    if (D.Len2() < Support * Support)
                    {
                        Out.BIds.push_back(J);
                        OutGradBoundary.push_back(CubicGrad(D, H) * Boundary[J].VolumeM3);
                        ++Count;
                    }
                }
            }
        }
        if (Params.MaxNeighborsPerParticle > 0 && Count > Params.MaxNeighborsPerParticle)
        {
            Out.bTruncated = true; Out.Ids.clear(); Out.BIds.clear();
            OutGradFluid.clear(); OutGradBoundary.clear();
            Out.Offsets[N] = 0; Out.BOffsets[N] = 0;
            return EStatus::NeighborCapacity;
        }
    }
    Out.Offsets[N] = std::uint32_t(Out.Ids.size());
    Out.BOffsets[N] = std::uint32_t(Out.BIds.size());
    return EStatus::Ok;
}

bool FCoreDfsphR3::BuildVerletNeighbors(FNeighborCSR& Out, std::vector<Vec3>& OutGradFluid,
                                        std::vector<Vec3>& OutGradBoundary)
{
    // Candidate list with skin: rebuild when max displacement > skin/2; filter to true pairs.
    double HMax = 0.0;
    for (const FParticle& X : Particles) HMax = std::max(HMax, 2.0 * Params.SmoothingH);
    const double Skin = Variant.SkinFactor * HMax;
    bool bNeed = !Verlet.Valid || Verlet.RefPos.size() != Particles.size();
    if (!bNeed)
    {
        double MaxDisp = 0.0;
        for (std::size_t I = 0; I < Particles.size(); ++I)
            MaxDisp = std::max(MaxDisp, (Particles[I].Pos - Verlet.RefPos[I]).Len());
        bNeed = MaxDisp > 0.5 * Verlet.SkinM;
    }
    if (bNeed)
    {
        // Temporal rebuild uses BuildNeighbors at enlarged support; filter below to true pairs.
        FParams Saved = Params;
        Params.SmoothingH = Saved.SmoothingH + 0.5 * Skin;
        std::vector<Vec3> Gf, Gb; FNeighborCSR Wide;
        EStatus St = BuildNeighbors(Wide, Gf, Gb);
        Params = Saved;
        if (St != EStatus::Ok) return false;
        Verlet.PairI.clear(); Verlet.PairJ.clear();
        for (std::size_t I = 0; I < Particles.size(); ++I)
            for (std::uint32_t K = Wide.Offsets[I]; K < Wide.Offsets[I + 1]; ++K)
                if (Wide.Ids[K] > I) { Verlet.PairI.push_back(std::uint32_t(I)); Verlet.PairJ.push_back(Wide.Ids[K]); }
        Verlet.RefPos.resize(Particles.size());
        for (std::size_t I = 0; I < Particles.size(); ++I) Verlet.RefPos[I] = Particles[I].Pos;
        Verlet.SkinM = Skin; Verlet.Valid = true; ++Verlet.Rebuilds;
    }
    Out = FNeighborCSR{};
    OutGradFluid.clear(); OutGradBoundary.clear();
    const std::size_t N = Particles.size();
    Out.Offsets.assign(N + 1, 0);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> TruePairs;
    for (std::size_t P = 0; P < Verlet.PairI.size(); ++P)
    {
        const std::uint32_t I = Verlet.PairI[P], J = Verlet.PairJ[P];
        const Vec3 D = Particles[I].Pos - Particles[J].Pos;
        if (D.Len2() < 4.0 * Params.SmoothingH * Params.SmoothingH) TruePairs.push_back({I, J});
    }
    std::sort(TruePairs.begin(), TruePairs.end());
    std::vector<std::vector<std::uint32_t>> Adj(N);
    for (const auto& Pr : TruePairs) { Adj[Pr.first].push_back(Pr.second); Adj[Pr.second].push_back(Pr.first); }
    for (std::size_t I = 0; I < N; ++I)
    {
        std::sort(Adj[I].begin(), Adj[I].end());
        Out.Offsets[I] = std::uint32_t(Out.Ids.size());
        for (std::uint32_t J : Adj[I])
        {
            Out.Ids.push_back(J);
            OutGradFluid.push_back(CubicGrad(Particles[I].Pos - Particles[J].Pos, Params.SmoothingH) *
                                   Particles[J].VolumeM3);
        }
    }
    Out.Offsets[N] = std::uint32_t(Out.Ids.size());
    Out.BOffsets.assign(N + 1, 0);
    ++Out.Visits;
    return true;
}

EStatus FCoreDfsphR3::ComputeDensityAndFactor(const FNeighborCSR& Nb, std::vector<double>& Rho,
                                              std::vector<double>& Factor) const
{
    const std::size_t N = Particles.size();
    const double H = Params.SmoothingH, Rho0 = Params.Rho0KgM3;
    Rho.assign(N, 0.0);
    std::vector<Vec3> GradSum(N, Vec3{}); std::vector<double> SumSq(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        Rho[I] = Particles[I].MassKg * CubicW(0.0, H);
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            const double R = (Particles[I].Pos - Particles[J].Pos).Len();
            Rho[I] += Particles[J].MassKg * CubicW(R, H);
            GradSum[I] += CubicGrad(Particles[I].Pos - Particles[J].Pos, H) * Particles[J].VolumeM3;
            SumSq[I] += (CubicGrad(Particles[I].Pos - Particles[J].Pos, H) * Particles[J].VolumeM3).Len2();
        }
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
        {
            const std::uint32_t B = Nb.BIds[K];
            const Vec3 D = Particles[I].Pos - Boundary[B].Pos;
            Rho[I] += Rho0 * Boundary[B].VolumeM3 * CubicW(D.Len(), H);
            GradSum[I] += CubicGrad(D, H) * (Variant.BoundaryPressureFactor * Boundary[B].VolumeM3);
        }
        if (!Finite(Rho[I]) || Rho[I] < 1e-3 || Rho[I] > 1e9) return EStatus::DensityOutOfDomain;
    }
    Factor.resize(N);
    for (std::size_t I = 0; I < N; ++I)
    {
        const double Diag = SumSq[I] + GradSum[I].Len2();
        Factor[I] = (Diag > 1e-20) ? 1.0 / Diag : 0.0;
        if (!Finite(Factor[I])) return EStatus::NonFiniteState;
    }
    return EStatus::Ok;
}

void FCoreDfsphR3::PressureAccel(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
                                 const std::vector<Vec3>& GradBoundary, const std::vector<double>& Pvec,
                                 std::vector<Vec3>& Accel) const
{
    const std::size_t N = Particles.size();
    Accel.assign(N, Vec3{});
    for (std::size_t I = 0; I < N; ++I)
    {
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            Accel[I] -= GradFluid[K] * (Pvec[I] + Pvec[J]);
        }
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
            Accel[I] -= GradBoundary[K] * (Variant.BoundaryPressureFactor * Pvec[I]);
    }
}

void FCoreDfsphR3::Delta(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
                         const std::vector<Vec3>& GradBoundary, std::vector<double>& Out) const
{
    const std::size_t N = Particles.size();
    Out.assign(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        double Sum = 0.0;
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            // GradFluid[K] = V_j gradW_ij; divide by V_j to get gradW for (v_i-v_j)
            const double Vj = std::max(Particles[J].VolumeM3, Eps);
            Sum += (Particles[I].Vel - Particles[J].Vel).Dot(GradFluid[K] * (1.0 / Vj));
        }
        Out[I] += Particles[I].VolumeM3 * Sum;
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
        {
            const std::uint32_t B = Nb.BIds[K];
            const double Vb = std::max(Boundary[B].VolumeM3, Eps);
            const Vec3 G = GradBoundary[K] * (1.0 / Vb);
            Out[I] += Boundary[B].VolumeM3 * (Particles[I].Vel - Boundary[B].Vel).Dot(G);
        }
    }
}

void FCoreDfsphR3::AijPj(const FNeighborCSR& Nb, const std::vector<Vec3>& Accel,
                         const std::vector<Vec3>& GradBoundary, std::vector<double>& Out) const
{
    const std::size_t N = Particles.size();
    Out.assign(N, 0.0);
    for (std::size_t I = 0; I < N; ++I)
    {
        double Sum = 0.0;
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            const double Vj = std::max(Particles[J].VolumeM3, Eps);
            // GradFluid not passed here in header signature; recompute gradW from positions.
            const Vec3 G = CubicGrad(Particles[I].Pos - Particles[J].Pos, Params.SmoothingH);
            Sum += (Accel[I] - Accel[J]).Dot(G);
        }
        double Val = Particles[I].VolumeM3 * Sum;
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
            Val += Accel[I].Dot(GradBoundary[K]);
        Out[I] = Val;
    }
}

void FCoreDfsphR3::Viscosity(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
                             const std::vector<double>& Rho, double Dt, double& DissJ)
{
    if (!(Params.MonaghanAlpha > 0.0)) return;
    const std::size_t N = Particles.size();
    std::vector<Vec3> Dv(N, Vec3{});
    const double H = Params.SmoothingH;
    for (std::size_t I = 0; I < N; ++I)
    {
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            if (J <= I) continue;
            const Vec3 D = Particles[I].Pos - Particles[J].Pos;
            const double R2 = D.Len2(), R = std::sqrt(R2);
            if (!(R2 < 4.0 * H * H) || !(R2 > 0.0)) continue;
            const double VdotR = (Particles[I].Vel - Particles[J].Vel).Dot(D);
            if (!(VdotR < 0.0)) continue;
            const double CB = 0.5 * (SoundSpeedRef(Rho[I], Params) + SoundSpeedRef(Rho[J], Params));
            const double Rhobar = 0.5 * (Rho[I] + Rho[J]);
            const double Eps2 = Params.MonaghanEps * Params.MonaghanEps * 4.0 * H * H;
            const double PiV = -Params.MonaghanAlpha * CB * (2.0 * H) * VdotR /
                               std::max(Rhobar * (R2 + Eps2), 1e-30);
            const Vec3 Fi = CubicGrad(D, H) * (-Particles[I].MassKg * Particles[J].MassKg * PiV);
            Dv[I] += Fi * (1.0 / Particles[I].MassKg);
            Dv[J] -= Fi * (1.0 / Particles[J].MassKg);
            const double Power = Fi.Dot(Particles[I].Vel - Particles[J].Vel);
            if (Power < 0.0) DissJ += -Power * Dt;
        }
    }
    for (std::size_t I = 0; I < N; ++I) Particles[I].Vel += Dv[I] * Dt;
}

void FCoreDfsphR3::Xsph(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
                        const std::vector<double>& Rho, double& DeltaKEJ)
{
    (void)GradFluid;
    if (!(Variant.XsphEpsilon > 0.0)) return;
    const std::size_t N = Particles.size();
    const double Ke0 = Kinetic(Particles);
    std::vector<Vec3> V0(N); for (std::size_t I = 0; I < N; ++I) V0[I] = Particles[I].Vel;
    const double H = Params.SmoothingH;
    for (std::size_t I = 0; I < N; ++I)
    {
        Vec3 Sum{};
        for (std::uint32_t K = Nb.Offsets[I]; K < Nb.Offsets[I + 1]; ++K)
        {
            const std::uint32_t J = Nb.Ids[K];
            const Vec3 D = Particles[I].Pos - Particles[J].Pos;
            const double W = CubicW(D.Len(), H);
            Sum += (V0[J] - V0[I]) * (Particles[J].MassKg / std::max(Rho[J], 1e-12) * W);
        }
        Particles[I].Vel = V0[I] + Sum * Variant.XsphEpsilon;
    }
    DeltaKEJ += Kinetic(Particles) - Ke0;
}

void FCoreDfsphR3::ApplyPressureVelocity(const std::vector<Vec3>& Accel,
                                         const std::vector<double>& Pvec,
                                         const FNeighborCSR& Nb,
                                         const std::vector<Vec3>& GradBoundary,
                                         double Dt, FLedgerR3& Ledger, bool bDivergence)
{
    (void)bDivergence;
    const double Ke0 = Kinetic(Particles);
    double Windep = 0.0;
    for (std::size_t I = 0; I < Particles.size(); ++I)
    {
        const Vec3 Dv = Accel[I] * Dt;
        const Vec3 Vmid = Particles[I].Vel + Dv * 0.5;
        Windep += Particles[I].MassKg * Vmid.Dot(Dv);
        Particles[I].Vel += Dv;
    }
    Ledger.PressureWorkIndepJ += Windep;
    Ledger.PressureWorkJ += Kinetic(Particles) - Ke0;
    // Boundary reaction impulse/torque and wall work (force on boundary = -m_i*a_bnd).
    for (std::size_t I = 0; I < Particles.size(); ++I)
    {
        for (std::uint32_t K = Nb.BOffsets[I]; K < Nb.BOffsets[I + 1]; ++K)
        {
            const std::uint32_t B = Nb.BIds[K];
            const Vec3 Ab = GradBoundary[K] * (-Variant.BoundaryPressureFactor * Pvec[I]);
            const Vec3 Jb = Ab * (-Particles[I].MassKg * Dt);
            Ledger.BoundaryImpulseOnBoundaryNs += Jb;
            Ledger.BoundaryTorqueOnBoundaryNm += Vec3(
                Boundary[B].Pos.y * Jb.z - Boundary[B].Pos.z * Jb.y,
                Boundary[B].Pos.z * Jb.x - Boundary[B].Pos.x * Jb.z,
                Boundary[B].Pos.x * Jb.y - Boundary[B].Pos.y * Jb.x);
            Ledger.WallWorkJ += Particles[I].MassKg * Ab.Dot(Boundary[B].Vel) * Dt;
        }
    }
}

EStatus FCoreDfsphR3::StepOuter(double DtOuter, FStepResult& Out, double TimeStartS)
{
    Out = FStepResult{}; Out.Status = EStatus::Ok;
    std::string Why;
    EStatus St = Validate(Why);
    if (St != EStatus::Ok) { Out.Status = St; Out.Reason = Why; return St; }
    if (!(Finite(DtOuter) && DtOuter > 0.0))
    { Out.Status = EStatus::InvalidInput; Out.Reason = "dt<=0"; return Out.Status; }
    // Validate external field before any mutation (H8 nonfinite field guard).
    std::vector<Vec3> AccelExternal;
    if (ExternalAccel.Fn)
    {
        ExternalAccel.Fn(Particles, TimeStartS, AccelExternal);
        if (AccelExternal.size() != Particles.size()) { Out.Status = EStatus::InvalidInput; return Out.Status; }
        for (const Vec3& A : AccelExternal)
            if (!FiniteVec(A)) { Out.Status = EStatus::NonFiniteField; return Out.Status; }
    }
    else AccelExternal.assign(Particles.size(), Params.Gravity);

    double Remaining = DtOuter;
    double Time = TimeStartS;
    double MaxSubDt = Params.MaxSubstepDt;
    std::vector<double> PrevP(Particles.size(), 0.0);
    bool bHavePrevP = false;
    Out.Ledger.KineticStartJ = Kinetic(Particles);
    while (Remaining > DtOuter * 1e-12)
    {
        if (Out.Ledger.Substeps >= Params.MaxSubstepsPerFrame) { Out.Status = EStatus::BudgetExhausted; break; }
        double VMax = 0.0, AMax = 0.0;
        for (std::size_t I = 0; I < Particles.size(); ++I)
        {
            VMax = std::max(VMax, Particles[I].Vel.Len());
            AMax = std::max(AMax, AccelExternal[I].Len());
        }
        double Dt = std::min(Remaining, MaxSubDt);
        if (VMax > 1e-12) Dt = std::min(Dt, Params.CflFactor * 2.0 * Params.SmoothingH / VMax);
        if (Variant.CflAccelCoeff > 0.0 && AMax > 1e-12)
            Dt = std::min(Dt, std::sqrt(Variant.CflAccelCoeff * Params.SmoothingH / AMax));
        Dt = std::max(Dt, 1e-8);
        // Snapshot for retry/rollback
        const std::vector<FParticle> BackupP = Particles;
        const std::vector<FBoundaryParticle> BackupB = Boundary;
        EStatus StepSt = EStatus::Ok;
        for (int32_t Attempt = 0; ; ++Attempt)
        {
            FNeighborCSR Nb; std::vector<Vec3> GradFluid, GradBoundary;
            bool bNbOk = Variant.bUseVerletSkin
                ? BuildVerletNeighbors(Nb, GradFluid, GradBoundary)
                : (BuildNeighbors(Nb, GradFluid, GradBoundary) == EStatus::Ok);
            if (!bNbOk) { StepSt = EStatus::NeighborCapacity; break; }
            if (Params.MaxPairVisits > 0 && Nb.Visits > Params.MaxPairVisits)
            { StepSt = EStatus::CflWorkExhausted; break; }
            Out.Ledger.PairVisits += Nb.Visits;
            std::vector<double> Rho, Factor;
            StepSt = ComputeDensityAndFactor(Nb, Rho, Factor);
            if (StepSt != EStatus::Ok) break;
            for (std::size_t I = 0; I < Particles.size(); ++I)
            {
                Particles[I].DensityKgM3 = Rho[I];
                Out.Ledger.MinDensityKgM3 = std::min(Out.Ledger.MinDensityKgM3, Rho[I]);
                Out.Ledger.MaxDensityKgM3 = std::max(Out.Ledger.MaxDensityKgM3, Rho[I]);
            }
            std::vector<int32_t> NCount(Particles.size(), 0);
            for (std::size_t I = 0; I < Particles.size(); ++I)
                NCount[I] = int32_t((Nb.Offsets[I + 1] - Nb.Offsets[I]) + (Nb.BOffsets[I + 1] - Nb.BOffsets[I]));
            const double Rho0 = Params.Rho0KgM3;

            // Divergence solve
            if (Params.bUseDivergenceSolver)
            {
                std::vector<double> Del; Delta(Nb, GradFluid, GradBoundary, Del);
                std::vector<double> DAdv(Particles.size());
                for (std::size_t I = 0; I < Particles.size(); ++I)
                    DAdv[I] = (NCount[I] < 20) ? 0.0 : std::max(Del[I], 0.0);
                std::vector<double> FactorV(Particles.size()), Pv(Particles.size());
                for (std::size_t I = 0; I < Particles.size(); ++I)
                    Pv[I] = DAdv[I] * (FactorV[I] = Factor[I] / Dt);
                const double Eta = (1.0 / Dt) * Params.MaxDivergenceErrorPct * 0.01 * Rho0;
                int32_t Iter = 0; bool bConv = false;
                std::vector<Vec3> A; std::vector<double> Aij;
                while ((!bConv || Iter < 1) && Iter < Params.MaxIterationsV)
                {
                    PressureAccel(Nb, GradFluid, GradBoundary, Pv, A);
                    AijPj(Nb, A, GradBoundary, Aij);
                    double Err = 0.0;
                    for (std::size_t I = 0; I < Particles.size(); ++I)
                    {
                        double Resid = std::min(-DAdv[I] - Aij[I] * Dt, 0.0);
                        if (NCount[I] < 20) Resid = 0.0;
                        if (!Variant.bActiveResidualSet || Resid != 0.0)
                            Pv[I] = std::max(Pv[I] - 0.5 * Resid * FactorV[I], 0.0);
                        Err -= Rho0 * Resid;
                    }
                    bConv = (Err / double(Particles.size())) <= Eta;
                    ++Iter;
                }
                Out.Ledger.IterationsV += Iter;
                PressureAccel(Nb, GradFluid, GradBoundary, Pv, A);
                ApplyPressureVelocity(A, Pv, Nb, GradBoundary, Dt, Out.Ledger, true);
                for (std::size_t I = 0; I < Particles.size(); ++I) Factor[I] = FactorV[I] * Dt;
            }
            // Non-pressure forces: external acceleration field + Monaghan viscosity
            for (std::size_t I = 0; I < Particles.size(); ++I) Particles[I].Vel += AccelExternal[I] * Dt;
            Viscosity(Nb, GradFluid, Rho, Dt, Out.Ledger.ViscousDissipatedJ);
            // Constant density solve
            std::vector<double> Del2; Delta(Nb, GradFluid, GradBoundary, Del2);
            std::vector<double> DAdvP(Particles.size()), FactorP(Particles.size()), S0(Particles.size());
            for (std::size_t I = 0; I < Particles.size(); ++I)
            {
                DAdvP[I] = Rho[I] / Rho0 + Dt * Del2[I];
                FactorP[I] = Factor[I] / (Dt * Dt);
                S0[I] = 1.0 - DAdvP[I];
            }
            std::vector<double> P(Particles.size());
            for (std::size_t I = 0; I < Particles.size(); ++I)
            {
                if (Variant.bWarmStart && bHavePrevP && DAdvP[I] > 1.0)
                    P[I] = 0.5 * std::min(PrevP[I] / (Dt * Dt), 0.00025);
                else P[I] = -std::min(S0[I], 0.0) * FactorP[I];
            }
            const double EtaP = Params.MaxDensityErrorPct * 0.01 * Rho0;
            int32_t IterP = 0; bool bConvP = false;
            std::vector<Vec3> A; std::vector<double> Aij;
            while ((!bConvP || IterP < Params.MinIterations) && IterP < Params.MaxIterations)
            {
                PressureAccel(Nb, GradFluid, GradBoundary, P, A);
                AijPj(Nb, A, GradBoundary, Aij);
                double Err = 0.0;
                for (std::size_t I = 0; I < Particles.size(); ++I)
                {
                    const double AijDt2 = Aij[I] * Dt * Dt;
                    const double Resid = std::min(S0[I] - AijDt2, 0.0);
                    if (!Variant.bActiveResidualSet || Resid != 0.0)
                        P[I] = std::max(P[I] - 0.5 * (S0[I] - AijDt2) * FactorP[I], 0.0);
                    Err -= Rho0 * Resid;
                }
                bConvP = (Err / double(Particles.size())) <= EtaP;
                ++IterP;
            }
            Out.Ledger.IterationsP += IterP;
            PressureAccel(Nb, GradFluid, GradBoundary, P, A);
            ApplyPressureVelocity(A, P, Nb, GradBoundary, Dt, Out.Ledger, false);
            if (Variant.bWarmStart)
            {
                PrevP = P; bHavePrevP = true;
                for (double& V : PrevP) V *= Dt * Dt;
            }
            Xsph(Nb, GradFluid, Rho, Out.Ledger.XsphDeltaKEJ);
            // Guard on density before accepting positions
            double MaxRho = 0.0;
            for (const FParticle& X : Particles) MaxRho = std::max(MaxRho, X.DensityKgM3);
            if (!Finite(MaxRho) || MaxRho > Variant.RhoMaxGuardFactor * Rho0)
            {
                StepSt = EStatus::RhoGuard;
            }
            if (StepSt == EStatus::Ok)
            {
                for (FParticle& X : Particles) X.Pos += X.Vel * Dt;
                for (FBoundaryParticle& B : Boundary) B.Pos += B.Vel * Dt;
                break;
            }
            if (Attempt >= Variant.MaxRetries)
            {
                Particles = BackupP; Boundary = BackupB;
                Out.Status = StepSt; Out.Reason = "guard/retry exhausted";
                return Out.Status;
            }
            Particles = BackupP; Boundary = BackupB;
            ++Out.Ledger.Retries;
            Dt *= 0.5; MaxSubDt = Dt;
        }
        if (StepSt != EStatus::Ok) { Out.Status = StepSt; break; }
        ++Out.Ledger.Substeps;
        Remaining -= Dt; Time += Dt;
        if (Remaining < DtOuter * 1e-12) Remaining = 0.0;
    }
    Out.Ledger.KineticEndJ = Kinetic(Particles);
    Out.RemainingS = Remaining;
    return Out.Status;
}
} // namespace WaterDfsphR3
