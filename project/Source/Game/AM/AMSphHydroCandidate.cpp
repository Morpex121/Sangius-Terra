// AM-NUMERICAL-CORE-NATIVE-1: local SPH hydrodynamic candidate (SI double).
// OFFLINE_REFERENCE_CANDIDATE: default OFF, no production call sites.
#include "AM/AMSphHydroCandidate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>

namespace AmSph
{
namespace Detail
{
constexpr double AmSphPi = 3.141592653589793238462643383279502884;
constexpr double AmSphEps = 1.0e-300;

inline double AmSphCube(double X) { return X * X * X; }
inline double AmSphCbrt(double X) { return std::cbrt(X); }

inline bool AmSphFiniteVec(const FVec3& V)
{
    return std::isfinite(V.X) && std::isfinite(V.Y) && std::isfinite(V.Z);
}

inline bool AmSphSameClass(const FParams& P, double H1, double H2)
{
    return std::fabs(H1 - H2) <= P.ResolutionEqualRelTol * std::max(H1, H2);
}

inline bool AmSphValidateParticleFields(const FParams& P, const FParticle& X, std::string& Why)
{
    if (!AmSphFiniteVec(X.Pos) || !AmSphFiniteVec(X.Vel))
    {
        Why = "non-finite position or velocity";
        return false;
    }
    if (!std::isfinite(X.MassKg) || X.MassKg <= 0.0)
    {
        Why = "mass must be finite >0";
        return false;
    }
    if (!std::isfinite(X.WallRadiusM) || X.WallRadiusM < 0.0 || !std::isfinite(X.RadiusM) || X.RadiusM <= 0.0)
    {
        Why = "radius must be finite >0";
        return false;
    }
    if (!(X.H() > 0.0) || !std::isfinite(X.H()))
    {
        Why = "support must be finite >0";
        return false;
    }
    if (!std::isfinite(P.BPa) || !std::isfinite(P.Gamma) || !(P.Rho0KgM3 > 0.0) ||
        !(P.Gamma > 1.0))
    {
        Why = "invalid EOS parameters";
        return false;
    }
    if (!std::isfinite(X.TemperatureK))
    {
        Why = "non-finite temperature";
        return false;
    }
    return true;
}

inline bool AmSphValidateBaseList(const FParams& P, const std::vector<FParticle>& Parts, std::string& Why)
{
    if (Parts.empty())
    {
        Why = "state has no particles";
        return false;
    }
    if (static_cast<int32_t>(Parts.size()) > P.MaxParticles)
    {
        Why = "particle count exceeds max_particles";
        return false;
    }
    std::set<std::int64_t> Ids;
    for (const FParticle& X : Parts)
    {
        if (!AmSphValidateParticleFields(P, X, Why)) return false;
        if (!Ids.insert(X.Id).second)
        {
            Why = "duplicate particle id";
            return false;
        }
    }
    return true;
}

struct FAmSphMassPL
{
    double M = 0.0;
    FVec3 P;
    FVec3 L;
};

inline FAmSphMassPL AmSphComputeMassPL(const std::vector<FParticle>& Parts, const FVec3& Origin)
{
    FAmSphMassPL R;
    for (const FParticle& X : Parts)
    {
        R.M += X.MassKg;
        const FVec3 Mom = X.Vel * X.MassKg;
        R.P = R.P + Mom;
        R.L = R.L + (X.Pos - Origin).Cross(Mom);
    }
    return R;
}

inline FInvariantErrors AmSphCheckInvariantErrors(const FParams& P,
                                                  const std::vector<FParticle>& Before,
                                                  const std::vector<FParticle>& After,
                                                  const FVec3& Origin)
{
    const FAmSphMassPL B = AmSphComputeMassPL(Before, Origin);
    const FAmSphMassPL A = AmSphComputeMassPL(After, Origin);
    FInvariantErrors E;
    E.MassErrorKg = std::fabs(A.M - B.M);
    const FVec3 DP = A.P - B.P;
    const FVec3 DL = A.L - B.L;
    E.LinearMomentumErrorKgMS = std::sqrt(DP.SizeSquared());
    E.AngularMomentumErrorKgM2S = std::sqrt(DL.SizeSquared());
    const double ScaleM = std::max({1.0, std::fabs(B.M), std::fabs(A.M)});
    const double ScaleP = std::max({1.0, std::sqrt(B.P.SizeSquared()), std::sqrt(A.P.SizeSquared())});
    const double ScaleL = std::max({1.0, std::sqrt(B.L.SizeSquared()), std::sqrt(A.L.SizeSquared())});
    E.bOk = E.MassErrorKg <= std::max(P.ConservationAbsTol, P.ConservationRelTol * ScaleM) &&
            E.LinearMomentumErrorKgMS <= std::max(P.ConservationAbsTol, P.ConservationRelTol * ScaleP) &&
            E.AngularMomentumErrorKgM2S <= std::max(P.ConservationAbsTol, P.ConservationRelTol * ScaleL);
    return E;
}

inline void AmSphResolveBoundary(const FParams& P, FParticle& X, FVec3& InOutImpulse,
                                 int32_t& InOutSafetyCorrections)
{
    if (!P.bHasBoundary) return;
    const double R = X.WallRadiusM > 0.0 ? X.WallRadiusM : X.RadiusM;
    // Explicit per-axis handling for clarity and no lambda-capture aliasing.
    if (X.Pos.X < P.BoundaryMin.X + R)
    {
        const double OldV = X.Vel.X;
        X.Pos.X = P.BoundaryMin.X + R;
        if (X.Vel.X < 0.0)
        {
            const double In = -X.Vel.X;
            X.Vel.X = (In >= P.WakeImpactSpeedMS) ? In * P.BoundaryRestitution : 0.0;
        }
        InOutImpulse.X += X.MassKg * (X.Vel.X - OldV);
        ++InOutSafetyCorrections;
    }
    if (X.Pos.X > P.BoundaryMax.X - R)
    {
        const double OldV = X.Vel.X;
        X.Pos.X = P.BoundaryMax.X - R;
        if (X.Vel.X > 0.0)
        {
            const double In = X.Vel.X;
            X.Vel.X = (In >= P.WakeImpactSpeedMS) ? -In * P.BoundaryRestitution : 0.0;
        }
        InOutImpulse.X += X.MassKg * (X.Vel.X - OldV);
        ++InOutSafetyCorrections;
    }
    if (X.Pos.Y < P.BoundaryMin.Y + R)
    {
        const double OldV = X.Vel.Y;
        X.Pos.Y = P.BoundaryMin.Y + R;
        if (X.Vel.Y < 0.0)
        {
            const double In = -X.Vel.Y;
            X.Vel.Y = (In >= P.WakeImpactSpeedMS) ? In * P.BoundaryRestitution : 0.0;
        }
        InOutImpulse.Y += X.MassKg * (X.Vel.Y - OldV);
        ++InOutSafetyCorrections;
    }
    if (X.Pos.Y > P.BoundaryMax.Y - R)
    {
        const double OldV = X.Vel.Y;
        X.Pos.Y = P.BoundaryMax.Y - R;
        if (X.Vel.Y > 0.0)
        {
            const double In = X.Vel.Y;
            X.Vel.Y = (In >= P.WakeImpactSpeedMS) ? -In * P.BoundaryRestitution : 0.0;
        }
        InOutImpulse.Y += X.MassKg * (X.Vel.Y - OldV);
        ++InOutSafetyCorrections;
    }
    if (X.Pos.Z < P.BoundaryMin.Z + R)
    {
        const double OldV = X.Vel.Z;
        X.Pos.Z = P.BoundaryMin.Z + R;
        if (X.Vel.Z < 0.0)
        {
            const double In = -X.Vel.Z;
            X.Vel.Z = (In >= P.WakeImpactSpeedMS) ? In * P.BoundaryRestitution : 0.0;
        }
        InOutImpulse.Z += X.MassKg * (X.Vel.Z - OldV);
        ++InOutSafetyCorrections;
    }
    if (X.Pos.Z > P.BoundaryMax.Z - R)
    {
        const double OldV = X.Vel.Z;
        X.Pos.Z = P.BoundaryMax.Z - R;
        if (X.Vel.Z > 0.0)
        {
            const double In = X.Vel.Z;
            X.Vel.Z = (In >= P.WakeImpactSpeedMS) ? -In * P.BoundaryRestitution : 0.0;
        }
        InOutImpulse.Z += X.MassKg * (X.Vel.Z - OldV);
        ++InOutSafetyCorrections;
    }
}

inline bool AmSphHeapLess(const FPair& A, const FPair& B)
{
    return (A.I != B.I) ? (A.I < B.I) : (A.J < B.J);
}
} // namespace Detail

const char* SphStatusName(ESphStatus Status)
{
    switch (Status)
    {
    case ESphStatus::Ok: return "OK";
    case ESphStatus::UniformInteractionSupported: return "UNIFORM_INTERACTION_SUPPORTED";
    case ESphStatus::SeparateResolutionsNoOverlap: return "SEPARATE_RESOLUTIONS_NO_OVERLAP";
    case ESphStatus::MixedResolutionUnsupported: return "MIXED_RESOLUTION_UNSUPPORTED";
    case ESphStatus::InvalidInput: return "INVALID_INPUT";
    case ESphStatus::BudgetExceeded: return "BUDGET_EXCEEDED";
    case ESphStatus::RefusedNearCoincident: return "REFUSED_NEAR_COINCIDENT_PARTICLES";
    case ESphStatus::DensityOutOfDomain: return "DENSITY_OUT_OF_DOMAIN";
    case ESphStatus::RefusedCflInvalidState: return "REFUSED_CFL_INVALID_STATE";
    case ESphStatus::CflWorkExhausted: return "CFL_WORK_EXHAUSTED";
    case ESphStatus::CflPostCheckFailed: return "CFL_POST_CHECK_FAILED";
    case ESphStatus::NeighborCapacityExceeded: return "NEIGHBOR_CAPACITY_EXCEEDED";
    case ESphStatus::TransitionAllowed: return "TRANSITION_REFERENCE_ALLOWED";
    case ESphStatus::TransitionRefusedMixedResolution: return "TRANSITION_REFUSED_MIXED_RESOLUTION";
    case ESphStatus::TransitionRefusedInvariantViolation: return "TRANSITION_REFUSED_INVARIANT_VIOLATION";
    case ESphStatus::UnsupportedOperation: return "UNSUPPORTED_OPERATION";
    }
    return "UNKNOWN";
}

// ---------------------------------------------------------------------------
// Kernels and EOS (SI double reference)
// ---------------------------------------------------------------------------
double FCandidateCore::Poly6W(double RM, double HSupportM)
{
    if (!(RM >= 0.0 && RM < HSupportM) || !(HSupportM > 0.0)) return 0.0;
    const double Q = HSupportM * HSupportM - RM * RM;
    return 315.0 / (64.0 * Detail::AmSphPi * std::pow(HSupportM, 9.0)) * Q * Q * Q;
}

FVec3 FCandidateCore::Poly6Grad(const FVec3& Diff, double HSupportM)
{
    if (!(HSupportM > 0.0)) return FVec3();
    const double R2 = Diff.SizeSquared();
    if (!(R2 > 0.0 && R2 < HSupportM * HSupportM)) return FVec3();
    const double Q = HSupportM * HSupportM - R2;
    const double Factor = -945.0 / (32.0 * Detail::AmSphPi * std::pow(HSupportM, 9.0)) * Q * Q;
    return Diff * Factor;
}

double FCandidateCore::CubicW(double RM, double HSmoothM)
{
    if (!(RM >= 0.0 && HSmoothM > 0.0)) return 0.0;
    const double Q = RM / HSmoothM;
    if (Q >= 2.0) return 0.0;
    double Poly = 0.0;
    if (Q < 1.0) Poly = 1.0 - 1.5 * Q * Q + 0.75 * Q * Q * Q;
    else
    {
        const double D = 2.0 - Q;
        Poly = 0.25 * D * D * D;
    }
    return Poly / (Detail::AmSphPi * HSmoothM * HSmoothM * HSmoothM);
}

FVec3 FCandidateCore::CubicGrad(const FVec3& Diff, double HSmoothM)
{
    if (!(HSmoothM > 0.0)) return FVec3();
    const double R2 = Diff.SizeSquared();
    const double R = std::sqrt(R2);
    if (!(R > 1.0e-14)) return FVec3();
    const double Q = R / HSmoothM;
    if (Q >= 2.0) return FVec3();
    const double Hh4 = HSmoothM * HSmoothM * HSmoothM * HSmoothM;
    double Radial = 0.0;
    if (Q < 1.0) Radial = (-3.0 * Q + 2.25 * Q * Q) / (Detail::AmSphPi * Hh4 * R);
    else
    {
        const double D = 2.0 - Q;
        Radial = (-0.75 * D * D) / (Detail::AmSphPi * Hh4 * R);
    }
    return Diff * Radial;
}

double FCandidateCore::KernelW(const FParams& InP, double RM, double HSupportM)
{
    if (InP.Kernel == EKernelKind::CubicSpline)
    {
        return CubicW(RM, 0.5 * HSupportM);
    }
    return Poly6W(RM, HSupportM);
}

FVec3 FCandidateCore::KernelGrad(const FParams& InP, const FVec3& Diff, double HSupportM)
{
    if (InP.Kernel == EKernelKind::CubicSpline)
    {
        return CubicGrad(Diff, 0.5 * HSupportM);
    }
    return Poly6Grad(Diff, HSupportM);
}

double FCandidateCore::GasPressure(const FParams& InP, double Rho)
{
    const double S = Rho / InP.Rho0KgM3;
    return InP.BPa * (std::pow(S, InP.Gamma) - 1.0);
}

double FCandidateCore::Pressure(const FParams& InP, double Rho)
{
    const double G = GasPressure(InP, Rho);
    return ApplyPressureBoundary(G,InP.bNoTension);
}

double FCandidateCore::DpDrho(const FParams& InP, double Rho)
{
    const double S = Rho / InP.Rho0KgM3;
    return InP.BPa * InP.Gamma / InP.Rho0KgM3 * std::pow(S, InP.Gamma - 1.0);
}

double FCandidateCore::SoundSpeed(const FParams& InP, double Rho)
{
    return std::sqrt(DpDrho(InP, Rho));
}

double FCandidateCore::SpecificInternalEnergy(const FParams& InP, double Rho)
{
    const double S = Rho / InP.Rho0KgM3;
    const double U = (InP.BPa / InP.Rho0KgM3) *
                     (((std::pow(S, InP.Gamma - 1.0) - 1.0) / (InP.Gamma - 1.0)) + (1.0 / S) - 1.0);
    if (InP.bNoTension && S < 1.0) return 0.0;
    return U;
}

double FCandidateCore::MonaghanPi(const FParams& InP, double RhoI, double RhoJ, double CI, double CJ,
                                  double SupportM, const FVec3& Rij, const FVec3& Vi, const FVec3& Vj)
{
    if (InP.Viscosity != EViscosityMode::Monaghan || !(InP.AlphaViscosity > 0.0)) return 0.0;
    const double VBAR = 0.5 * (CI + CJ);
    const double RHOBAR = 0.5 * (RhoI + RhoJ);
    const double VDotR = (Vi - Vj).Dot(Rij);
    if (!(VDotR < 0.0)) return 0.0; // only approaching pairs dissipate
    const double R2 = Rij.SizeSquared();
    const double Eps2 = InP.EpsViscosity * InP.EpsViscosity * SupportM * SupportM;
    const double Denom = RHOBAR * (R2 + Eps2);
    if (!(Denom > 0.0)) return 0.0;
    return -InP.AlphaViscosity * VBAR * SupportM * VDotR / Denom;
}

double FCandidateCore::HydrostaticPressurePa(double DepthBelowSurfaceM, double Rho0KgM3, double GravityMS2)
{
    return Rho0KgM3 * GravityMS2 * DepthBelowSurfaceM;
}

double FCandidateCore::HydrostaticDensityTaitKgM3(double PressurePa, const FParams& InP)
{
    const double Base = 1.0 + PressurePa / InP.BPa;
    if (Base <= 0.0) return InP.Rho0KgM3;
    return InP.Rho0KgM3 * std::pow(Base, 1.0 / InP.Gamma);
}

// ---------------------------------------------------------------------------
// Canonical neighbor pair enumeration (grid, complete, deterministic, explicit capacity)
// ---------------------------------------------------------------------------
ESphStatus FCandidateCore::BuildCanonicalPairs(FNeighborList& OutPairs) const
{
    OutPairs.Pairs.clear();
    OutPairs.CandidateVisits = 0;
    OutPairs.MaxNeighborsPerParticle = 0;
    OutPairs.bTruncated = false;
    OutPairs.bBuilt = false;
    if (Particles.empty()) return ESphStatus::InvalidInput;
    std::vector<const FParticle*> Ordered;
    Ordered.reserve(Particles.size());
    for (const FParticle& X : Particles) Ordered.push_back(&X);
    std::sort(Ordered.begin(), Ordered.end(),
              [](const FParticle* A, const FParticle* B) { return A->Id < B->Id; });
    double MaxSupport = 0.0;
    for (const FParticle* X : Ordered) MaxSupport = std::max(MaxSupport, X->SupportM());
    if (!(MaxSupport > 0.0) || !std::isfinite(MaxSupport)) return ESphStatus::InvalidInput;
    const double Cell = MaxSupport;
    const double InvCell = 1.0 / Cell;
    const FVec3 MinPos = Ordered[0]->Pos;
    FVec3 GridMin = MinPos;
    for (const FParticle* X : Ordered)
    {
        GridMin.X = std::min(GridMin.X, X->Pos.X);
        GridMin.Y = std::min(GridMin.Y, X->Pos.Y);
        GridMin.Z = std::min(GridMin.Z, X->Pos.Z);
    }
    auto KeyOf = [&](const FParticle& X) -> std::array<int32_t, 3>
    {
        return {static_cast<int32_t>(std::floor((X.Pos.X - GridMin.X) * InvCell)),
                static_cast<int32_t>(std::floor((X.Pos.Y - GridMin.Y) * InvCell)),
                static_cast<int32_t>(std::floor((X.Pos.Z - GridMin.Z) * InvCell))};
    };
    std::map<std::array<int32_t, 3>, std::vector<int32_t>> Cells;
    for (int32_t I = 0; I < static_cast<int32_t>(Ordered.size()); ++I)
    {
        Cells[KeyOf(*Ordered[static_cast<std::size_t>(I)])].push_back(I);
    }
    std::vector<int32_t> NeighborCount(Ordered.size(), 0);
    std::vector<FPair> Pairs;
    const int32_t N = static_cast<int32_t>(Ordered.size());
    for (int32_t I = 0; I < N; ++I)
    {
        const FParticle& A = *Ordered[static_cast<std::size_t>(I)];
        const std::array<int32_t, 3> KI = KeyOf(A);
        for (int32_t DX = -1; DX <= 1; ++DX)
        {
            for (int32_t DY = -1; DY <= 1; ++DY)
            {
                for (int32_t DZ = -1; DZ <= 1; ++DZ)
                {
                    const std::array<int32_t, 3> K = {KI[0] + DX, KI[1] + DY, KI[2] + DZ};
                    auto It = Cells.find(K);
                    if (It == Cells.end()) continue;
                    for (int32_t J : It->second)
                    {
                        if (J <= I) continue;
                        ++OutPairs.CandidateVisits;
                        const FParticle& B = *Ordered[static_cast<std::size_t>(J)];
                        const double MaxH = std::max(A.SupportM(), B.SupportM());
                        const FVec3 D = A.Pos - B.Pos;
                        if (D.SizeSquared() < MaxH * MaxH)
                        {
                            Pairs.push_back(FPair{I, J});
                            ++NeighborCount[static_cast<std::size_t>(I)];
                            ++NeighborCount[static_cast<std::size_t>(J)];
                        }
                    }
                }
            }
        }
    }
    int32_t MaxCount = 0;
    for (int32_t C : NeighborCount) MaxCount = std::max(MaxCount, C);
    OutPairs.MaxNeighborsPerParticle = MaxCount;
    if (P.MaxNeighborsPerParticle > 0 && MaxCount > P.MaxNeighborsPerParticle)
    {
        // Never silently truncate: refuse with explicit flag and empty published list.
        OutPairs.bTruncated = true;
        OutPairs.bBuilt = false;
        OutPairs.Pairs.clear();
        return ESphStatus::NeighborCapacityExceeded;
    }
    std::sort(Pairs.begin(), Pairs.end(), Detail::AmSphHeapLess);
    OutPairs.Pairs = std::move(Pairs);
    OutPairs.bBuilt = true;
    return ESphStatus::Ok;
}

void FCandidateCore::CanonicalizeById()
{
    std::sort(Particles.begin(), Particles.end(),
              [](const FParticle& A, const FParticle& B) { return A.Id < B.Id; });
}

FPolicyResult FCandidateCore::EvaluateState() const
{
    FPolicyResult R;
    R.ParticleCount = static_cast<int32_t>(Particles.size());
    std::string Why;
    if (Particles.empty())
    {
        R.Status = ESphStatus::InvalidInput;
        R.Reason = "state has no particles";
        return R;
    }
    if (static_cast<int32_t>(Particles.size()) > P.MaxParticles)
    {
        R.Status = ESphStatus::BudgetExceeded;
        R.Reason = "particle count exceeds max_particles";
        return R;
    }
    std::map<std::int64_t, const FParticle*> ById;
    for (const FParticle& X : Particles)
    {
        if (!Detail::AmSphValidateParticleFields(P, X, Why))
        {
            R.Status = ESphStatus::InvalidInput;
            R.Reason = Why;
            return R;
        }
        if (!ById.emplace(X.Id, &X).second)
        {
            R.Status = ESphStatus::InvalidInput;
            R.Reason = "duplicate particle id";
            return R;
        }
    }
    std::vector<const FParticle*> Ordered;
    Ordered.reserve(ById.size());
    for (const auto& KV : ById) Ordered.push_back(KV.second);
    const std::size_t N = Ordered.size();
    for (std::size_t I = 0; I < N; ++I)
    {
        for (std::size_t J = I + 1; J < N; ++J)
        {
            const FVec3 D = Ordered[I]->Pos - Ordered[J]->Pos;
            if (std::sqrt(D.SizeSquared()) <= P.NearPairDistanceM)
            {
                R.Status = ESphStatus::RefusedNearCoincident;
                R.Reason = "distinct particles within near-pair distance";
                return R;
            }
        }
    }
    std::vector<double> Classes;
    for (const FParticle* X : Ordered)
    {
        const double H = X->SupportM();
        bool bKnown = false;
        for (double Rep : Classes)
        {
            if (Detail::AmSphSameClass(P, H, Rep))
            {
                bKnown = true;
                break;
            }
        }
        if (!bKnown) Classes.push_back(H);
    }
    for (std::size_t I = 0; I < N; ++I)
    {
        const FParticle& A = *Ordered[I];
        const double HA = A.SupportM();
        for (std::size_t J = I + 1; J < N; ++J)
        {
            const FParticle& B = *Ordered[J];
            const double HB = B.SupportM();
            if (Detail::AmSphSameClass(P, HA, HB)) continue;
            const double D = std::sqrt((A.Pos - B.Pos).SizeSquared());
            const double MaxH = std::max(HA, HB);
            if (D < MaxH)
            {
                FConflict C;
                C.A = std::min(A.Id, B.Id);
                C.B = std::max(A.Id, B.Id);
                C.DistanceM = D;
                C.MaxSupportM = MaxH;
                C.OverlapM = MaxH - D;
                C.HA = (C.A == A.Id) ? HA : HB;
                C.HB = (C.B == B.Id) ? HB : HA;
                R.Conflicts.push_back(C);
            }
        }
    }
    if (!R.Conflicts.empty())
    {
        std::sort(R.Conflicts.begin(), R.Conflicts.end(),
                  [](const FConflict& X, const FConflict& Y)
                  { return X.A != Y.A ? X.A < Y.A : X.B < Y.B; });
        std::set<std::int64_t> Affected;
        for (const FConflict& C : R.Conflicts)
        {
            Affected.insert(C.A);
            Affected.insert(C.B);
        }
        R.AffectedIds.assign(Affected.begin(), Affected.end());
        R.Status = ESphStatus::MixedResolutionUnsupported;
        R.Reason = "MIXED_RESOLUTION_SUPPORT_OVERLAP";
        R.bMixedPhysicsComputed = false;
        return R;
    }
    if (Classes.size() > 1)
    {
        R.Status = ESphStatus::SeparateResolutionsNoOverlap;
        R.Reason = "DIFFERENT_RESOLUTION_CLASSES_NONINTERACTING_GAP";
        R.bSeparateNoninteracting = true;
        return R;
    }
    R.Status = ESphStatus::UniformInteractionSupported;
    R.Reason = "SAME_PHYSICAL_RESOLUTION_CLASS_WITHIN_SUPPORT";
    R.bUniformPatch = true;
    return R;
}

ESphStatus FCandidateCore::EvaluateDensityFor(const std::vector<FParticle>& Parts,
                                              std::vector<double>& OutRho,
                                              std::vector<double>& OutPress,
                                              std::int64_t* OutPairVisits,
                                              bool* OutNeighborRefused) const
{
    const std::size_t N = Parts.size();
    OutRho.assign(N, 0.0);
    OutPress.assign(N, 0.0);
    if (OutNeighborRefused) *OutNeighborRefused = false;
    std::vector<double> H(N), Mass(N), Radius(N);
    for (std::size_t I = 0; I < N; ++I)
    {
        H[I] = Parts[I].SupportM();
        Radius[I] = Parts[I].RadiusM;
        Mass[I] = Parts[I].MassKg;
        OutRho[I] = Mass[I] * KernelW(P, 0.0, H[I]);
    }
    auto AddPair = [&](const FParticle& A, const FParticle& B, std::size_t I, std::size_t J)
    {
        const FVec3 Diff = A.Pos - B.Pos;
        const double R2 = Diff.SizeSquared();
        const double MaxH = std::max(H[I], H[J]);
        if (R2 < MaxH * MaxH && R2 > 0.0)
        {
            const double W = KernelW(P, std::sqrt(R2), MaxH);
            OutRho[I] += Mass[J] * W;
            OutRho[J] += Mass[I] * W;
        }
    };
    if (P.bUseNeighborGrid)
    {
        FNeighborList NL;
        const ESphStatus St = BuildCanonicalPairs(NL);
        if (OutPairVisits) *OutPairVisits += NL.CandidateVisits;
        if (St != ESphStatus::Ok)
        {
            if (OutNeighborRefused) *OutNeighborRefused = (St == ESphStatus::NeighborCapacityExceeded);
            return St;
        }
        for (const FPair& Pr : NL.Pairs)
        {
            AddPair(Parts[static_cast<std::size_t>(Pr.I)], Parts[static_cast<std::size_t>(Pr.J)],
                    static_cast<std::size_t>(Pr.I), static_cast<std::size_t>(Pr.J));
        }
    }
    else
    {
        for (std::size_t I = 0; I < N; ++I)
        {
            for (std::size_t J = I + 1; J < N; ++J)
            {
                AddPair(Parts[I], Parts[J], I, J);
            }
        }
        if (OutPairVisits) *OutPairVisits += static_cast<std::int64_t>(N * (N > 0 ? N - 1 : 0) / 2);
    }
    for (std::size_t I = 0; I < N; ++I)
    {
        const double Rho = OutRho[I];
        if (!std::isfinite(Rho) || Rho < P.DensityMinKgM3 || Rho > P.DensityMaxKgM3)
        {
            return ESphStatus::DensityOutOfDomain;
        }
        OutPress[I] = Pressure(P, Rho);
    }
    return ESphStatus::Ok;
}

ESphStatus FCandidateCore::EvaluateForceFor(const std::vector<FParticle>& Parts,
                                            const std::vector<double>& Rho,
                                            const std::vector<double>& Press,
                                            std::vector<FVec3>& OutForce,
                                            double* OutViscousDissipationW,
                                            std::int64_t* OutPairVisits,
                                            bool* OutNeighborRefused) const
{
    const std::size_t N = Parts.size();
    OutForce.assign(N, FVec3());
    if (OutViscousDissipationW) *OutViscousDissipationW = 0.0;
    if (OutNeighborRefused) *OutNeighborRefused = false;
    if (P.Viscosity == EViscosityMode::LegacyLump)
    {
        // Not silently substituted: legacy lump viscosity is not ported in this candidate.
        return ESphStatus::UnsupportedOperation;
    }
    if (Rho.size() != N || Press.size() != N) return ESphStatus::InvalidInput;
    std::vector<double> H(N), Mass(N), Cinv(N), Sound(N);
    for (std::size_t I = 0; I < N; ++I)
    {
        H[I] = Parts[I].SupportM();
        Mass[I] = Parts[I].MassKg;
        if (!(Rho[I] > 0.0) || !std::isfinite(Rho[I])) return ESphStatus::DensityOutOfDomain;
        Cinv[I] = Press[I] / (Rho[I] * Rho[I]);
        Sound[I] = SoundSpeed(P, Rho[I]);
    }
    double DissipationW = 0.0;
    auto AddPair = [&](const FParticle& A, const FParticle& B, std::size_t I, std::size_t J)
    {
        const FVec3 Diff = A.Pos - B.Pos;
        const double R2 = Diff.SizeSquared();
        const double MaxH = std::max(H[I], H[J]);
        if (R2 >= MaxH * MaxH) return;
        if (R2 <= 0.0) return;
        const FVec3 Grad = KernelGrad(P, Diff, MaxH);
        double POverRho = Cinv[I] + Cinv[J];
        double ViscPowerContribution = 0.0;
        if (P.Viscosity == EViscosityMode::Monaghan && P.AlphaViscosity > 0.0)
        {
            const double Pi = MonaghanPi(P, Rho[I], Rho[J], Sound[I], Sound[J], MaxH, Diff, A.Vel, B.Vel);
            if (Pi != 0.0)
            {
                POverRho += Pi;
                const double MM = Mass[I] * Mass[J];
                const FVec3 FviscI = Grad * (-MM * Pi);
                const FVec3 VRel = A.Vel - B.Vel;
                // Power of viscous pair force on relative motion: negative while dissipating.
                const double PowerPair = FviscI.Dot(VRel);
                ViscPowerContribution = (PowerPair < 0.0) ? -PowerPair : 0.0;
            }
        }
        const double Scalar = -Mass[I] * Mass[J] * POverRho;
        const FVec3 F = Grad * Scalar;
        OutForce[I] = OutForce[I] + F;
        OutForce[J] = OutForce[J] - F; // exact pair antisymmetry
        DissipationW += ViscPowerContribution;
    };
    if (P.bUseNeighborGrid)
    {
        FNeighborList NL;
        const ESphStatus St = BuildCanonicalPairs(NL);
        if (OutPairVisits) *OutPairVisits += NL.CandidateVisits;
        if (St != ESphStatus::Ok)
        {
            if (OutNeighborRefused) *OutNeighborRefused = (St == ESphStatus::NeighborCapacityExceeded);
            return St;
        }
        for (const FPair& Pr : NL.Pairs)
        {
            AddPair(Parts[static_cast<std::size_t>(Pr.I)], Parts[static_cast<std::size_t>(Pr.J)],
                    static_cast<std::size_t>(Pr.I), static_cast<std::size_t>(Pr.J));
        }
    }
    else
    {
        for (std::size_t I = 0; I < N; ++I)
        {
            for (std::size_t J = I + 1; J < N; ++J) AddPair(Parts[I], Parts[J], I, J);
        }
        if (OutPairVisits) *OutPairVisits += static_cast<std::int64_t>(N * (N > 0 ? N - 1 : 0) / 2);
    }
    if (OutViscousDissipationW) *OutViscousDissipationW = DissipationW;
    return ESphStatus::Ok;
}

ESphStatus FCandidateCore::ComputeDensityPressure(std::vector<double>* OutRho,
                                                  std::vector<double>* OutPressure,
                                                  std::int64_t* OutPairVisits)
{
    const FPolicyResult Policy = EvaluateState();
    if (Policy.Status != ESphStatus::UniformInteractionSupported &&
        Policy.Status != ESphStatus::SeparateResolutionsNoOverlap)
    {
        return Policy.Status;
    }
    std::vector<FParticle> Ordered = Particles;
    std::sort(Ordered.begin(), Ordered.end(),
              [](const FParticle& A, const FParticle& B) { return A.Id < B.Id; });
    // EvaluateDensityFor uses BuildCanonicalPairs on this->Particles; align member order
    // (callers expect no mutation of ids on density query; build against Ordered via P copy).
    FCandidateCore Temp = *this;
    Temp.Particles = Ordered;
    std::vector<double> Rho, Press;
    const ESphStatus St = Temp.EvaluateDensityFor(Ordered, Rho, Press, OutPairVisits);
    if (St != ESphStatus::Ok) return St;
    if (OutRho) *OutRho = Rho;
    if (OutPressure) *OutPressure = Press;
    return ESphStatus::Ok;
}

ESphStatus FCandidateCore::ComputeAcceleration(const std::vector<double>& Rho,
                                               const std::vector<double>& Press,
                                               std::vector<FVec3>& OutAccel,
                                               double* OutViscousDissipationW,
                                               std::int64_t* OutPairVisits) const
{
    const FPolicyResult Policy = EvaluateState();
    if (Policy.Status != ESphStatus::UniformInteractionSupported &&
        Policy.Status != ESphStatus::SeparateResolutionsNoOverlap)
    {
        return Policy.Status;
    }
    const std::size_t N = Particles.size();
    if (Rho.size() != N || Press.size() != N) return ESphStatus::InvalidInput;
    std::vector<std::size_t> Idx(N);
    for (std::size_t I = 0; I < N; ++I) Idx[I] = I;
    std::sort(Idx.begin(), Idx.end(),
              [&](std::size_t A, std::size_t B) { return Particles[A].Id < Particles[B].Id; });
    std::vector<FParticle> Ordered(N);
    std::vector<double> OrderedRho(N), OrderedPress(N);
    for (std::size_t I = 0; I < N; ++I)
    {
        Ordered[I] = Particles[Idx[I]];
        OrderedRho[I] = Rho[Idx[I]];
        OrderedPress[I] = Press[Idx[I]];
    }
    std::vector<FVec3> Force;
    const ESphStatus St = EvaluateForceFor(Ordered, OrderedRho, OrderedPress, Force,
                                           OutViscousDissipationW, OutPairVisits);
    if (St != ESphStatus::Ok) return St;
    OutAccel.resize(Ordered.size());
    for (std::size_t I = 0; I < Ordered.size(); ++I)
    {
        OutAccel[I] = Force[I] / Ordered[I].MassKg + P.GravityVector;
    }
    return ESphStatus::Ok;
}

ESphStatus FCandidateCore::RefreshDensityPressure()
{
    const FPolicyResult Policy = EvaluateState();
    if (Policy.Status != ESphStatus::UniformInteractionSupported &&
        Policy.Status != ESphStatus::SeparateResolutionsNoOverlap)
    {
        return Policy.Status;
    }
    CanonicalizeById();
    std::vector<double> Rho, Press;
    const ESphStatus St = EvaluateDensityFor(Particles, Rho, Press, nullptr);
    if (St != ESphStatus::Ok) return St;
    for (std::size_t I = 0; I < Particles.size(); ++I)
    {
        Particles[I].DensityKgM3 = Rho[I];
        Particles[I].PressurePa = Press[I];
    }
    return ESphStatus::Ok;
}

FStepResult FCandidateCore::Step(double DtS)
{
    FStepResult R;
    if (!(std::isfinite(DtS) && DtS > 0.0))
    {
        R.Status = ESphStatus::InvalidInput;
        R.Reason = "dt must be finite >0";
        return R;
    }
    if (Particles.empty())
    {
        R.Status = ESphStatus::Ok;
        return R;
    }
    const FPolicyResult Policy = EvaluateState();
    if (Policy.Status != ESphStatus::UniformInteractionSupported &&
        Policy.Status != ESphStatus::SeparateResolutionsNoOverlap)
    {
        R.Status = Policy.Status;
        R.Reason = Policy.Reason;
        R.Conflicts = Policy.Conflicts;
        R.AffectedIds = Policy.AffectedIds;
        return R;
    }
    CanonicalizeById();
    const std::size_t N = Particles.size();
    const std::int64_t Checks = static_cast<std::int64_t>(N * (N > 0 ? N - 1 : 0) / 2);
    std::int64_t Visits = Checks;
    if (P.MaxPairVisits > 0 && Visits > P.MaxPairVisits)
    {
        R.Status = ESphStatus::CflWorkExhausted;
        R.RemainingS = DtS;
        R.PairVisits = Visits;
        R.RefusedSubstep = 0;
        R.Reason = "pair-visit budget exhausted by policy scan";
        return R;
    }
    double Remaining = DtS;
    const double LoopEps = DtS * 1.0e-12;
    std::vector<double> Rho, Press, PostRho, PostPress;
    std::vector<FVec3> Accel;
    std::vector<FParticle> BeforeSubstep = Particles;
    while (Remaining > LoopEps)
    {
        if (P.MaxSubsteps > 0 && R.Substeps >= P.MaxSubsteps)
        {
            R.Status = ESphStatus::CflWorkExhausted;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "max_substeps exhausted";
            return R;
        }
        if (P.MaxPairVisits > 0 && Visits + 4 * Checks > P.MaxPairVisits)
        {
            R.Status = ESphStatus::CflWorkExhausted;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "pair-visit budget exhausted before substep";
            return R;
        }
        bool bNeighborRefused = false;
        ESphStatus St = EvaluateDensityFor(Particles, Rho, Press, &Visits, &bNeighborRefused);
        if (St != ESphStatus::Ok)
        {
            R.Status = St;
            R.Reason = (St == ESphStatus::NeighborCapacityExceeded)
                           ? "neighbor capacity exceeded (no silent truncation)"
                           : "density/EOS domain failure";
            R.bNeighborCapacityExceeded = bNeighborRefused;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            return R;
        }
        std::vector<FVec3> Force;
        double ViscDissW = 0.0;
        St = EvaluateForceFor(Particles, Rho, Press, Force, &ViscDissW, &Visits, &bNeighborRefused);
        if (St != ESphStatus::Ok)
        {
            R.Status = St;
            R.Reason = (St == ESphStatus::NeighborCapacityExceeded)
                           ? "neighbor capacity exceeded in force loop"
                           : ((St == ESphStatus::UnsupportedOperation) ? "legacy lump viscosity unsupported"
                                                                       : "force failure");
            R.bNeighborCapacityExceeded = bNeighborRefused;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            return R;
        }
        Accel.resize(N);
        for (std::size_t I = 0; I < N; ++I)
        {
            Accel[I] = Force[I] / Particles[I].MassKg + P.GravityVector;
        }

        double HMin = 1.0e300, CMax = 0.0, VMax = 0.0, AMax = 0.0;
        for (std::size_t I = 0; I < N; ++I)
        {
            HMin = std::min(HMin, Particles[I].SupportM());
            CMax = std::max(CMax, SoundSpeed(P, Rho[I]));
            const double Speed = std::sqrt(Particles[I].Vel.SizeSquared());
            VMax = std::max(VMax, Speed);
            AMax = std::max(AMax, std::sqrt(Accel[I].SizeSquared()));
        }
        const double DtAcoustic = (CMax > Detail::AmSphEps) ? P.CflAcousticCoeff * HMin / CMax : 1.0e300;
        const double DtAdvective = (VMax > Detail::AmSphEps) ? P.CflAdvectiveCoeff * HMin / VMax : 1.0e300;
        const double Nu = (P.LegacyMuPaS > 0.0) ? P.LegacyMuPaS / P.Rho0KgM3 : 0.0;
        const double DtViscous = (Nu > Detail::AmSphEps) ? P.CflViscousCoeff * HMin * HMin / Nu : 1.0e300;
        const double DtAccel = (AMax > Detail::AmSphEps) ? std::sqrt(P.CflAccelCoeff * HMin / AMax) : 1.0e300;
        const double DtLimit = std::min({DtAcoustic, DtAdvective, DtViscous, DtAccel});
        if (!(std::isfinite(DtLimit) && DtLimit > 0.0))
        {
            R.Status = ESphStatus::RefusedCflInvalidState;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "non-finite or non-positive dt_limit";
            return R;
        }
        const double DtSub = std::min(Remaining, P.CflSafety * DtLimit);
        if (!(std::isfinite(DtSub) && DtSub > 0.0))
        {
            R.Status = ESphStatus::RefusedCflInvalidState;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "invalid substep dt";
            return R;
        }
        R.MaxStartRatioAcoustic = std::max(R.MaxStartRatioAcoustic, DtSub / DtAcoustic);
        R.MaxStartRatioAdvective = std::max(R.MaxStartRatioAdvective,
                                            std::isfinite(DtAdvective) ? DtSub / DtAdvective : 0.0);
        R.MaxStartRatioViscous = std::max(R.MaxStartRatioViscous,
                                          std::isfinite(DtViscous) ? DtSub / DtViscous : 0.0);
        R.MaxStartRatioAccel = std::max(R.MaxStartRatioAccel,
                                        std::isfinite(DtAccel) ? DtSub / DtAccel : 0.0);
        R.MinDtS = (R.Substeps == 0) ? DtSub : std::min(R.MinDtS, DtSub);
        R.MaxDtS = std::max(R.MaxDtS, DtSub);

        BeforeSubstep = Particles;
        for (std::size_t I = 0; I < N; ++I)
        {
            FParticle& X = Particles[I];
            const FVec3 OldVel = X.Vel;
            X.Vel = X.Vel + Accel[I] * DtSub;
            X.Pos = X.Pos + X.Vel * DtSub;
            Detail::AmSphResolveBoundary(P, X, R.BoundaryImpulseNs, R.BoundarySafetyCorrections);
            (void)OldVel;
        }
        {
            FCandidateCore Tentative;
            Tentative.P = P;
            Tentative.Particles = Particles;
            const FPolicyResult PostPolicy = Tentative.EvaluateState();
            Visits += Checks;
            if (PostPolicy.Status != ESphStatus::UniformInteractionSupported &&
                PostPolicy.Status != ESphStatus::SeparateResolutionsNoOverlap)
            {
                Particles = BeforeSubstep;
                R.Status = PostPolicy.Status;
                R.Conflicts = PostPolicy.Conflicts;
                R.AffectedIds = PostPolicy.AffectedIds;
                R.Reason = std::string("mid-step policy refusal: ") + PostPolicy.Reason;
                R.RemainingS = Remaining;
                R.PairVisits = Visits;
                R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
                return R;
            }
        }
        St = EvaluateDensityFor(Particles, PostRho, PostPress, &Visits);
        if (St != ESphStatus::Ok)
        {
            Particles = BeforeSubstep;
            R.Status = St;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "post-substep density/EOS domain failure";
            return R;
        }
        double HMinPost = 1.0e300, CMaxPost = 0.0;
        for (std::size_t I = 0; I < N; ++I)
        {
            HMinPost = std::min(HMinPost, Particles[I].SupportM());
            CMaxPost = std::max(CMaxPost, SoundSpeed(P, PostRho[I]));
        }
        const double PostRatio = (HMinPost > Detail::AmSphEps && CMaxPost > 0.0)
                                     ? DtSub * CMaxPost / (0.4 * HMinPost)
                                     : 0.0;
        R.MaxPostAcousticRatio = std::max(R.MaxPostAcousticRatio, PostRatio);
        if (PostRatio > 1.0 + 1.0e-12)
        {
            Particles = BeforeSubstep;
            R.Status = ESphStatus::CflPostCheckFailed;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "post-substep acoustic ratio exceeds 1";
            return R;
        }
        R.ViscousDissipatedJ += ViscDissW * DtSub;
        for (std::size_t I = 0; I < N; ++I)
        {
            Particles[I].DensityKgM3 = PostRho[I];
            Particles[I].PressurePa = PostPress[I];
        }
        ++R.Substeps;
        Remaining -= DtSub;
        if (Remaining < LoopEps) Remaining = 0.0;
    }
    R.Status = ESphStatus::Ok;
    R.RemainingS = Remaining;
    R.PairVisits = Visits;
    return R;
}

FTransitionResult FCandidateCore::EvaluateTransition(const FTransitionProposal& Proposal) const
{
    FTransitionResult R;
    std::string Why;
    if (Particles.empty())
    {
        R.Status = ESphStatus::InvalidInput;
        R.Reason = "state has no particles";
        return R;
    }
    if (static_cast<int32_t>(Particles.size()) > P.MaxParticles)
    {
        R.Status = ESphStatus::BudgetExceeded;
        R.Reason = "particle count exceeds max_particles";
        return R;
    }
    std::map<std::int64_t, FParticle> Work;
    for (const FParticle& X : Particles)
    {
        if (!Detail::AmSphValidateParticleFields(P, X, Why))
        {
            R.Status = ESphStatus::InvalidInput;
            R.Reason = Why;
            return R;
        }
        if (Work.find(X.Id) != Work.end())
        {
            R.Status = ESphStatus::InvalidInput;
            R.Reason = "duplicate particle id";
            return R;
        }
        Work.emplace(X.Id, X);
    }
    if (Proposal.Operations.empty() || Proposal.Operations.size() > 256)
    {
        R.Status = ESphStatus::InvalidInput;
        R.Reason = "operations must be non-empty and <=256";
        return R;
    }
    std::vector<std::pair<std::vector<FParticle>, std::vector<FParticle>>> LocalChanges;
    for (const FTransitionOp& Op : Proposal.Operations)
    {
        if (Op.Kind == ETransitionKind::Split)
        {
            auto It = Work.find(Op.Split.SourceId);
            if (It == Work.end())
            {
                R.Status = ESphStatus::InvalidInput;
                R.Reason = "unknown split source id";
                return R;
            }
            if (Op.Split.Children.empty())
            {
                R.Status = ESphStatus::InvalidInput;
                R.Reason = "split needs children";
                return R;
            }
            const FParticle Source = It->second;
            std::vector<FParticle> Before{Source};
            std::set<std::int64_t> ChildIds;
            for (const FParticle& C : Op.Split.Children)
            {
                if (!Detail::AmSphValidateParticleFields(P, C, Why))
                {
                    R.Status = ESphStatus::InvalidInput;
                    R.Reason = Why;
                    return R;
                }
                if (C.Id == Source.Id)
                {
                    R.Status = ESphStatus::InvalidInput;
                    R.Reason = "split child id equals source";
                    return R;
                }
                if (!ChildIds.insert(C.Id).second)
                {
                    R.Status = ESphStatus::InvalidInput;
                    R.Reason = "duplicate split child id";
                    return R;
                }
                if (Work.find(C.Id) != Work.end())
                {
                    R.Status = ESphStatus::InvalidInput;
                    R.Reason = "split child id collides";
                    return R;
                }
            }
            Work.erase(It);
            for (const FParticle& C : Op.Split.Children) Work.emplace(C.Id, C);
            LocalChanges.push_back({Before, Op.Split.Children});
        }
        else
        {
            if (Op.Merge.SourceIds.size() < 2)
            {
                R.Status = ESphStatus::InvalidInput;
                R.Reason = "merge needs >=2 source ids";
                return R;
            }
            std::set<std::int64_t> UniqueSources;
            std::vector<FParticle> Before;
            for (std::int64_t Sid : Op.Merge.SourceIds)
            {
                if (!UniqueSources.insert(Sid).second)
                {
                    R.Status = ESphStatus::InvalidInput;
                    R.Reason = "duplicate merge source id";
                    return R;
                }
                auto It = Work.find(Sid);
                if (It == Work.end())
                {
                    R.Status = ESphStatus::InvalidInput;
                    R.Reason = "unknown merge source id";
                    return R;
                }
                Before.push_back(It->second);
            }
            const FParticle& Child = Op.Merge.Child;
            if (!Detail::AmSphValidateParticleFields(P, Child, Why))
            {
                R.Status = ESphStatus::InvalidInput;
                R.Reason = Why;
                return R;
            }
            if (UniqueSources.count(Child.Id))
            {
                R.Status = ESphStatus::InvalidInput;
                R.Reason = "merge child id equals source";
                return R;
            }
            if (Work.find(Child.Id) != Work.end())
            {
                R.Status = ESphStatus::InvalidInput;
                R.Reason = "merge child id collides";
                return R;
            }
            for (std::int64_t Sid : Op.Merge.SourceIds) Work.erase(Sid);
            Work.emplace(Child.Id, Child);
            LocalChanges.push_back({Before, std::vector<FParticle>{Child}});
        }
    }
    std::vector<FParticle> Result;
    Result.reserve(Work.size());
    for (const auto& KV : Work) Result.push_back(KV.second);
    if (static_cast<int32_t>(Result.size()) > P.MaxParticles)
    {
        R.Status = ESphStatus::BudgetExceeded;
        R.Reason = "result exceeds max_particles";
        return R;
    }
    FCandidateCore Tmp;
    Tmp.P = P;
    Tmp.Particles = Result;
    const FPolicyResult Policy = Tmp.EvaluateState();
    if (Policy.Status == ESphStatus::MixedResolutionUnsupported)
    {
        R.Status = ESphStatus::TransitionRefusedMixedResolution;
        R.Reason = "RESULT_CONFIGURATION_HAS_MIXED_RESOLUTION_CONFLICT";
        R.Conflicts = Policy.Conflicts;
        R.AffectedIds = Policy.AffectedIds;
        R.bInputMutated = false;
        return R;
    }
    if (Policy.Status != ESphStatus::UniformInteractionSupported &&
        Policy.Status != ESphStatus::SeparateResolutionsNoOverlap)
    {
        R.Status = ESphStatus::InvalidInput;
        R.Reason = Policy.Reason;
        return R;
    }
    std::vector<FParticle> BeforeSorted = Particles;
    std::sort(BeforeSorted.begin(), BeforeSorted.end(),
              [](const FParticle& A, const FParticle& B) { return A.Id < B.Id; });
    R.GlobalInvariants = Detail::AmSphCheckInvariantErrors(P, BeforeSorted, Result, Proposal.OriginM);
    bool AllOk = R.GlobalInvariants.bOk;
    for (const auto& Change : LocalChanges)
    {
        const FInvariantErrors E =
            Detail::AmSphCheckInvariantErrors(P, Change.first, Change.second, Proposal.OriginM);
        R.LocalInvariants.push_back(E);
        AllOk = AllOk && E.bOk;
    }
    R.ResultParticles = Result;
    if (!AllOk)
    {
        R.Status = ESphStatus::TransitionRefusedInvariantViolation;
        R.Reason = "MASS_LINEAR_OR_ANGULAR_MOMENTUM_NOT_CONSERVED";
        R.bInputMutated = false;
        return R;
    }
    std::vector<double> RhoB, PressB, RhoA, PressA;
    FCandidateCore TmpB;
    TmpB.P = P;
    TmpB.Particles = BeforeSorted;
    FCandidateCore TmpA;
    TmpA.P = P;
    TmpA.Particles = Result;
    if (TmpB.EvaluateDensityFor(BeforeSorted, RhoB, PressB, nullptr) != ESphStatus::Ok ||
        TmpA.EvaluateDensityFor(Result, RhoA, PressA, nullptr) != ESphStatus::Ok)
    {
        R.Status = ESphStatus::InvalidInput;
        R.Reason = "energy accounting density failure";
        return R;
    }
    double UB = 0.0, UA = 0.0, MeanPB = 0.0, MeanPA = 0.0;
    for (std::size_t I = 0; I < BeforeSorted.size(); ++I)
    {
        UB += BeforeSorted[I].MassKg * SpecificInternalEnergy(P, RhoB[I]);
        MeanPB += PressB[I];
    }
    for (std::size_t I = 0; I < Result.size(); ++I)
    {
        UA += Result[I].MassKg * SpecificInternalEnergy(P, RhoA[I]);
        MeanPA += PressA[I];
    }
    MeanPB /= static_cast<double>(BeforeSorted.size());
    MeanPA /= static_cast<double>(Result.size());
    R.UBeforeJ = UB;
    R.UAfterJ = UA;
    R.DeltaUJ = UA - UB;
    R.MeanPressureBeforePa = MeanPB;
    R.MeanPressureAfterPa = MeanPA;
    R.PressureEnergyJumpPa = MeanPA - MeanPB;
    R.CompensationJ = 0.0;
    R.bSafeForAutomaticAdaptation = false;
    R.bInputMutated = false;
    R.Status = ESphStatus::TransitionAllowed;
    R.Reason = "RESULT_CONFIGURATION_ADMISSIBLE_AND_INVARIANTS_PRESERVED";
    return R;
}

FTransitionResult FCandidateCore::ApplyTransition(const FTransitionProposal& Proposal)
{
    FTransitionResult R = EvaluateTransition(Proposal);
    if (R.Status == ESphStatus::TransitionAllowed)
    {
        Particles = R.ResultParticles;
        R.bInputMutated = true;
    }
    return R;
}

FDiagnostics FCandidateCore::ComputeDiagnostics() const
{
    FDiagnostics D;
    D.DensityMin = 1.0e300;
    D.DensityMax = -1.0e300;
    D.PressureMin = 1.0e300;
    D.PressureMax = -1.0e300;
    for (const FParticle& X : Particles)
    {
        D.MassKg += X.MassKg;
        const FVec3 Mom = X.Vel * X.MassKg;
        D.LinearMomentum = D.LinearMomentum + Mom;
        D.AngularMomentum = D.AngularMomentum + X.Pos.Cross(Mom);
        D.KineticEnergyJ += 0.5 * X.MassKg * X.Vel.SizeSquared();
        D.InternalEnergyJ += X.MassKg * SpecificInternalEnergy(P, X.DensityKgM3);
        D.GravitationalPotentialJ -= X.MassKg * P.GravityVector.Dot(X.Pos);
        D.DensityMin = std::min(D.DensityMin, X.DensityKgM3);
        D.DensityMax = std::max(D.DensityMax, X.DensityKgM3);
        D.PressureMin = std::min(D.PressureMin, X.PressurePa);
        D.PressureMax = std::max(D.PressureMax, X.PressurePa);
        if (X.PressurePa < 0.0) ++D.NegativePressureCount;
        D.MaxSpeed = std::max(D.MaxSpeed, std::sqrt(X.Vel.SizeSquared()));
    }
    if (Particles.empty())
    {
        D.DensityMin = D.DensityMax = D.PressureMin = D.PressureMax = 0.0;
    }
    D.TotalMechanicalJ = D.KineticEnergyJ + D.InternalEnergyJ + D.GravitationalPotentialJ;
    return D;
}

double FCandidateCore::InternalEnergyJ() const
{
    double U = 0.0;
    for (const FParticle& X : Particles) U += X.MassKg * SpecificInternalEnergy(P, X.DensityKgM3);
    return U;
}

FPowerResidual FCandidateCore::ComputePowerResidual() const
{
    FPowerResidual R;
    std::vector<FParticle> Ordered = Particles;
    std::sort(Ordered.begin(), Ordered.end(),
              [](const FParticle& A, const FParticle& B) { return A.Id < B.Id; });
    FCandidateCore Temp = *this;
    Temp.Particles = Ordered;
    std::vector<double> Rho, Press;
    const ESphStatus DSt = Temp.EvaluateDensityFor(Ordered, Rho, Press, nullptr);
    if (DSt != ESphStatus::Ok) return R;
    std::vector<FVec3> Force;
    double DissW = 0.0;
    const ESphStatus FSt = Temp.EvaluateForceFor(Ordered, Rho, Press, Force, &DissW, nullptr);
    if (FSt != ESphStatus::Ok) return R;
    const std::size_t N = Ordered.size();
    for (std::size_t I = 0; I < N; ++I) R.KineticPowerW += Force[I].Dot(Ordered[I].Vel);
    for (std::size_t I = 0; I < N; ++I)
    {
        const FParticle& A = Ordered[I];
        const double HA = A.SupportM();
        double Drho = 0.0;
        for (std::size_t J = 0; J < N; ++J)
        {
            if (I == J) continue;
            const FParticle& B = Ordered[J];
            const FVec3 Diff = A.Pos - B.Pos;
            const double HEff = std::max(HA, B.SupportM());
            const FVec3 G = KernelGrad(P, Diff, HEff);
            Drho += B.MassKg * G.Dot(A.Vel - B.Vel);
        }
        R.InternalEnergyRateW += A.MassKg * Press[I] / (Rho[I] * Rho[I]) * Drho;
    }
    R.ViscousDissipationW = DissW;
    R.ResidualW = R.KineticPowerW + R.InternalEnergyRateW + R.ViscousDissipationW;
    R.ScaleW = std::fabs(R.KineticPowerW) + std::fabs(R.InternalEnergyRateW) +
               std::fabs(R.ViscousDissipationW);
    R.NormalizedResidual = std::fabs(R.ResidualW) / std::max(R.ScaleW, 1.0e-30);
    return R;
}

void FCandidateCore::HashMix(std::uint64_t& H, std::uint64_t Bits)
{
    H ^= Bits + 0x9E3779B97F4A7C15ull + (H << 6) + (H >> 2);
}

void FCandidateCore::HashDouble(std::uint64_t& H, double D)
{
    std::uint64_t Bits = 0;
    std::memcpy(&Bits, &D, sizeof(Bits));
    HashMix(H, Bits);
}

std::uint64_t FCandidateCore::StateHash() const
{
    std::uint64_t H = 1469598103934665603ull;
    HashMix(H, static_cast<std::uint64_t>(Particles.size()));
    for (const FParticle& X : Particles)
    {
        HashMix(H, static_cast<std::uint64_t>(X.Id));
        HashDouble(H, X.Pos.X);
        HashDouble(H, X.Pos.Y);
        HashDouble(H, X.Pos.Z);
        HashDouble(H, X.Vel.X);
        HashDouble(H, X.Vel.Y);
        HashDouble(H, X.Vel.Z);
        HashDouble(H, X.MassKg);
        HashDouble(H, X.RadiusM);
        if (X.WallRadiusM > 0.0) HashDouble(H, X.WallRadiusM);
        HashDouble(H, X.DensityKgM3);
        HashDouble(H, X.PressurePa);
        HashDouble(H, X.TemperatureK);
    }
    return H;
}

// ---------------------------------------------------------------------------
// Reference builders (test-only; not production initialization)
// ---------------------------------------------------------------------------
ESphStatus FCandidateCore::BuildHydrostaticColumn(int32_t Nx, int32_t Ny, int32_t Nz, double DxM,
                                                  double FreeSurfaceZM, double GravityMS2)
{
    if (Nx <= 0 || Ny <= 0 || Nz <= 0 || !(DxM > 0.0) || !std::isfinite(FreeSurfaceZM) ||
        !std::isfinite(GravityMS2) || GravityMS2 < 0.0)
    {
        return ESphStatus::InvalidInput;
    }
    if (Nx * Ny * Nz > P.MaxParticles) return ESphStatus::BudgetExceeded;
    Particles.clear();
    const double Mass = P.Rho0KgM3 * DxM * DxM * DxM;
    std::int64_t NextId = 1;
    double LayerZ = FreeSurfaceZM;
    for (int32_t K = 0; K < Nz; ++K)
    {
        const double DepthCenter = (static_cast<double>(K) + 0.5) * DxM;
        const double Pressure = HydrostaticPressurePa(DepthCenter, P.Rho0KgM3, GravityMS2);
        const double Rho = HydrostaticDensityTaitKgM3(Pressure, P);
        const double Spacing = DxM * Detail::AmSphCbrt(P.Rho0KgM3 / Rho);
        LayerZ -= 0.5 * (K == 0 ? DxM : Spacing);
        for (int32_t J = 0; J < Ny; ++J)
        {
            for (int32_t I = 0; I < Nx; ++I)
            {
                FParticle X;
                X.Id = NextId++;
                X.Pos = FVec3((static_cast<double>(I) + 0.5) * DxM,
                              (static_cast<double>(J) + 0.5) * DxM, LayerZ);
                X.Vel = FVec3();
                X.MassKg = Mass;
                X.RadiusM = DxM;
                X.DensityKgM3 = P.Rho0KgM3;
                Particles.push_back(X);
            }
        }
        LayerZ -= 0.5 * Spacing;
    }
    P.GravityVector = FVec3(0.0, 0.0, -GravityMS2);
    CanonicalizeById();
    return ESphStatus::Ok;
}

ESphStatus FCandidateCore::BuildDamBreakBlock(int32_t Nx, int32_t Ny, int32_t Nz, double DxM,
                                              const FVec3& OriginM)
{
    if (Nx <= 0 || Ny <= 0 || Nz <= 0 || !(DxM > 0.0) || !Detail::AmSphFiniteVec(OriginM))
    {
        return ESphStatus::InvalidInput;
    }
    if (Nx * Ny * Nz > P.MaxParticles) return ESphStatus::BudgetExceeded;
    Particles.clear();
    const double Mass = P.Rho0KgM3 * DxM * DxM * DxM;
    std::int64_t NextId = 1;
    for (int32_t K = 0; K < Nz; ++K)
    {
        for (int32_t J = 0; J < Ny; ++J)
        {
            for (int32_t I = 0; I < Nx; ++I)
            {
                FParticle X;
                X.Id = NextId++;
                X.Pos = FVec3(OriginM.X + (static_cast<double>(I) + 0.5) * DxM,
                              OriginM.Y + (static_cast<double>(J) + 0.5) * DxM,
                              OriginM.Z + (static_cast<double>(K) + 0.5) * DxM);
                // Cell centres start half a spacing from each wall. Kernel support remains 2*DxM.
                X.WallRadiusM = 0.5 * DxM;
                X.Vel = FVec3();
                X.MassKg = Mass;
                X.RadiusM = DxM;
                X.DensityKgM3 = P.Rho0KgM3;
                Particles.push_back(X);
            }
        }
    }
    CanonicalizeById();
    return ESphStatus::Ok;
}

double FCandidateCore::MeasureMaterialFrontX() const
{
    if (Particles.empty()) return std::numeric_limits<double>::quiet_NaN();
    double MaxX = Particles[0].Pos.X;
    for (const FParticle& X : Particles) MaxX = std::max(MaxX, X.Pos.X);
    return MaxX;
}

ESphStatus FCandidateCore::MeasureColumnL1(const std::vector<double>& BinEdgesM,
                                           const std::vector<double>& ReferenceLineDensityKgM,
                                           double& OutL1Relative) const
{
    if (BinEdgesM.size() < 2 || ReferenceLineDensityKgM.size() + 1 != BinEdgesM.size())
    {
        return ESphStatus::InvalidInput;
    }
    const std::size_t Bins = ReferenceLineDensityKgM.size();
    for (std::size_t B = 0; B + 1 < BinEdgesM.size(); ++B)
    {
        if (!(BinEdgesM[B + 1] > BinEdgesM[B])) return ESphStatus::InvalidInput;
    }
    std::vector<double> MassKg(Bins, 0.0);
    for (const FParticle& X : Particles)
    {
        if (!std::isfinite(X.Pos.X)) return ESphStatus::InvalidInput;
        for (std::size_t B = 0; B < Bins; ++B)
        {
            if (X.Pos.X >= BinEdgesM[B] && X.Pos.X < BinEdgesM[B + 1])
            {
                MassKg[B] += X.MassKg;
                break;
            }
        }
    }
    double AbsErr = 0.0, RefSum = 0.0;
    for (std::size_t B = 0; B < Bins; ++B)
    {
        const double Width = BinEdgesM[B + 1] - BinEdgesM[B];
        const double LineDensity = MassKg[B] / Width;
        AbsErr += std::fabs(LineDensity - ReferenceLineDensityKgM[B]) * Width;
        RefSum += std::fabs(ReferenceLineDensityKgM[B]) * Width;
    }
    if (!std::isfinite(AbsErr) || !std::isfinite(RefSum)) return ESphStatus::InvalidInput;
    OutL1Relative = (RefSum > 0.0) ? AbsErr / RefSum : AbsErr;
    return ESphStatus::Ok;
}

} // namespace AmSph
