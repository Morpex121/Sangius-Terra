// AM-SPH-PHYSICAL-CANDIDATE-1 standalone C++17 candidate core.
#include "sph_candidate.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>

namespace WaterSphCandidate
{
namespace
{
constexpr double Pi = 3.141592653589793238462643383279502884;
constexpr double Inf = std::numeric_limits<double>::infinity();
constexpr double Eps = 1.0e-300;

bool Finite(const Vec3& V) { return std::isfinite(V.x) && std::isfinite(V.y) && std::isfinite(V.z); }
double CrossNorm(const Vec3& V) { return V.size(); }

bool SameClass(const Params& P, double H1, double H2)
{
    return std::fabs(H1 - H2) <= P.ResolutionEqualRelTol * std::max(H1, H2);
}

bool ValidateParticleFields(const Params& P, const Particle& X, std::string& Why)
{
    if (!Finite(X.Pos) || !Finite(X.Vel)) { Why = "non-finite position or velocity"; return false; }
    if (!std::isfinite(X.MassKg) || X.MassKg <= 0.0) { Why = "mass must be finite >0"; return false; }
    if (!std::isfinite(X.RadiusM) || X.RadiusM <= 0.0) { Why = "radius must be finite >0"; return false; }
    if (X.H() <= 0.0 || !std::isfinite(X.H())) { Why = "support must be finite >0"; return false; }
    if (!std::isfinite(P.B_Pa) || !std::isfinite(P.Gamma) || !(P.Rho0KgM3 > 0.0))
    {
        Why = "invalid EOS parameters";
        return false;
    }
    return true;
}

bool ValidateBaseList(const Params& P, const std::vector<Particle>& Parts, std::string& Why)
{
    if (Parts.empty()) { Why = "state has no particles"; return false; }
    if (static_cast<int32_t>(Parts.size()) > P.MaxParticles)
    {
        Why = "particle count exceeds max_particles";
        return false;
    }
    std::set<int64_t> Ids;
    for (const Particle& X : Parts)
    {
        if (!ValidateParticleFields(P, X, Why)) return false;
        if (!Ids.insert(X.Id).second) { Why = "duplicate particle id"; return false; }
    }
    return true;
}

struct MassPL
{
    double M = 0.0;
    Vec3 P, L;
};

MassPL ComputeMassPL(const std::vector<Particle>& Parts, const Vec3& Origin)
{
    MassPL R;
    for (const Particle& X : Parts)
    {
        R.M += X.MassKg;
        const Vec3 Mom = X.Vel * X.MassKg;
        R.P += Mom;
        R.L += (X.Pos - Origin).cross(Mom);
    }
    return R;
}

InvariantErrors CheckInvariantErrors(const Params& P, const std::vector<Particle>& Before,
                                     const std::vector<Particle>& After, const Vec3& Origin)
{
    const MassPL B = ComputeMassPL(Before, Origin);
    const MassPL A = ComputeMassPL(After, Origin);
    InvariantErrors E;
    E.MassErrorKg = std::fabs(A.M - B.M);
    E.LinearMomentumErrorKgMS = (A.P - B.P).size();
    E.AngularMomentumErrorKgM2S = (A.L - B.L).size();
    const double ScaleM = std::max({1.0, std::fabs(B.M), std::fabs(A.M)});
    const double ScaleP = std::max({1.0, B.P.size(), A.P.size()});
    const double ScaleL = std::max({1.0, B.L.size(), A.L.size()});
    E.bOk = E.MassErrorKg <= std::max(P.ConservationAbsTol, P.ConservationRelTol * ScaleM)
         && E.LinearMomentumErrorKgMS <= std::max(P.ConservationAbsTol, P.ConservationRelTol * ScaleP)
         && E.AngularMomentumErrorKgM2S <= std::max(P.ConservationAbsTol, P.ConservationRelTol * ScaleL);
    return E;
}

void ResolveBoundary(const Params& P, Particle& X)
{
    if (!P.bHasBoundary) return;
    const double R = X.RadiusM;
    auto Axis = [&](double& Pos, double& Vel, double MinC, double MaxC)
    {
        if (Pos < MinC + R)
        {
            Pos = MinC + R;
            if (Vel < 0.0)
            {
                const double In = -Vel;
                Vel = (In >= P.WakeImpactSpeedMS) ? In * P.BoundaryRestitution : 0.0;
            }
        }
        if (Pos > MaxC - R)
        {
            Pos = MaxC - R;
            if (Vel > 0.0)
            {
                const double In = Vel;
                Vel = (In >= P.WakeImpactSpeedMS) ? -In * P.BoundaryRestitution : 0.0;
            }
        }
    };
    Axis(X.Pos.x, X.Vel.x, P.BoundaryMin.x, P.BoundaryMax.x);
    Axis(X.Pos.y, X.Vel.y, P.BoundaryMin.y, P.BoundaryMax.y);
    Axis(X.Pos.z, X.Vel.z, P.BoundaryMin.z, P.BoundaryMax.z);
}
} // namespace

double Vec3::size() const { return std::sqrt(size_sq()); }

const char* StatusName(StatusCode S)
{
    switch (S)
    {
    case StatusCode::OK: return "OK";
    case StatusCode::UNIFORM_INTERACTION_SUPPORTED: return "UNIFORM_INTERACTION_SUPPORTED";
    case StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP: return "SEPARATE_RESOLUTIONS_NO_OVERLAP";
    case StatusCode::MIXED_RESOLUTION_UNSUPPORTED: return "MIXED_RESOLUTION_UNSUPPORTED";
    case StatusCode::INVALID_INPUT: return "INVALID_INPUT";
    case StatusCode::BUDGET_EXCEEDED: return "BUDGET_EXCEEDED";
    case StatusCode::REFUSED_NEAR_COINCIDENT_PARTICLES: return "REFUSED_NEAR_COINCIDENT_PARTICLES";
    case StatusCode::DENSITY_OUT_OF_DOMAIN: return "DENSITY_OUT_OF_DOMAIN";
    case StatusCode::REFUSED_CFL_INVALID_STATE: return "REFUSED_CFL_INVALID_STATE";
    case StatusCode::CFL_WORK_EXHAUSTED: return "CFL_WORK_EXHAUSTED";
    case StatusCode::CFL_POST_CHECK_FAILED: return "CFL_POST_CHECK_FAILED";
    case StatusCode::TRANSITION_REFERENCE_ALLOWED: return "TRANSITION_REFERENCE_ALLOWED";
    case StatusCode::TRANSITION_REFUSED_MIXED_RESOLUTION: return "TRANSITION_REFUSED_MIXED_RESOLUTION";
    case StatusCode::TRANSITION_REFUSED_INVARIANT_VIOLATION: return "TRANSITION_REFUSED_INVARIANT_VIOLATION";
    case StatusCode::UNSUPPORTED_OPERATION: return "UNSUPPORTED_OPERATION";
    }
    return "UNKNOWN";
}

double Core::Poly6W(double RM, double HM)
{
    if (!(RM >= 0.0 && RM < HM)) return 0.0;
    const double Q = HM * HM - RM * RM;
    return 315.0 / (64.0 * Pi * std::pow(HM, 9.0)) * Q * Q * Q;
}

Vec3 Core::Poly6Grad(const Vec3& Diff, double HM)
{
    const double R2 = Diff.size_sq();
    if (!(R2 > 0.0 && R2 < HM * HM)) return Vec3();
    const double Q = HM * HM - R2;
    const double Factor = -945.0 / (32.0 * Pi * std::pow(HM, 9.0)) * Q * Q;
    return Diff * Factor;
}

double Core::Pressure(const Params& InP, double Rho)
{
    const double S = Rho / InP.Rho0KgM3;
    return InP.B_Pa * (std::pow(S, InP.Gamma) - 1.0);
}

double Core::DpDrho(const Params& InP, double Rho)
{
    const double S = Rho / InP.Rho0KgM3;
    return InP.B_Pa * InP.Gamma / InP.Rho0KgM3 * std::pow(S, InP.Gamma - 1.0);
}

double Core::SoundSpeed(const Params& InP, double Rho) { return std::sqrt(DpDrho(InP, Rho)); }

double Core::SpecificInternalEnergy(const Params& InP, double Rho)
{
    const double S = Rho / InP.Rho0KgM3;
    return (InP.B_Pa / InP.Rho0KgM3) *
           (((std::pow(S, InP.Gamma - 1.0) - 1.0) / (InP.Gamma - 1.0)) + (1.0 / S) - 1.0);
}

void Core::CanonicalizeById()
{
    std::sort(Particles.begin(), Particles.end(),
              [](const Particle& A, const Particle& B) { return A.Id < B.Id; });
}

PolicyResult Core::EvaluateState() const
{
    PolicyResult R;
    R.ParticleCount = static_cast<int32_t>(Particles.size());
    std::string Why;
    if (Particles.empty()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "state has no particles"; return R; }
    if (static_cast<int32_t>(Particles.size()) > P.MaxParticles)
    {
        R.Status = StatusCode::BUDGET_EXCEEDED; R.Reason = "particle count exceeds max_particles"; return R;
    }
    std::map<int64_t, const Particle*> ById;
    for (const Particle& X : Particles)
    {
        if (!ValidateParticleFields(P, X, Why)) { R.Status = StatusCode::INVALID_INPUT; R.Reason = Why; return R; }
        if (!ById.emplace(X.Id, &X).second) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "duplicate particle id"; return R; }
    }
    // Canonical id-sorted iteration (SPF normalizes state sorted by id).
    std::vector<const Particle*> Ordered;
    Ordered.reserve(ById.size());
    for (const auto& KV : ById) Ordered.push_back(KV.second);
    const size_t N = Ordered.size();
    for (size_t I = 0; I < N; ++I)
    {
        for (size_t J = I + 1; J < N; ++J)
        {
            const double D = (Ordered[I]->Pos - Ordered[J]->Pos).size();
            if (D <= P.NearPairDistanceM)
            {
                R.Status = StatusCode::REFUSED_NEAR_COINCIDENT_PARTICLES;
                R.Reason = "distinct particles within near-pair distance";
                return R;
            }
        }
    }
    // Resolution classes grouped by the declared relative tolerance (not printf keys),
    // so near-equal supports within 1e-9*max(H) stay one class.
    std::vector<double> Classes;
    for (const Particle* X : Ordered)
    {
        const double H = X->H();
        bool bKnown = false;
        for (double Rep : Classes)
        {
            if (SameClass(P, H, Rep)) { bKnown = true; break; }
        }
        if (!bKnown) Classes.push_back(H);
    }
    for (size_t I = 0; I < N; ++I)
    {
        const Particle& A = *Ordered[I];
        const double HA = A.H();
        for (size_t J = I + 1; J < N; ++J)
        {
            const Particle& B = *Ordered[J];
            const double HB = B.H();
            if (SameClass(P, HA, HB)) continue;
            const double D = (A.Pos - B.Pos).size();
            const double MaxH = std::max(HA, HB);
            if (D < MaxH)
            {
                Conflict C;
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
                  [](const Conflict& X, const Conflict& Y)
                  {
                      return X.A != Y.A ? X.A < Y.A : X.B < Y.B;
                  });
        std::set<int64_t> Affected;
        for (const Conflict& C : R.Conflicts) { Affected.insert(C.A); Affected.insert(C.B); }
        R.AffectedIds.assign(Affected.begin(), Affected.end());
        R.Status = StatusCode::MIXED_RESOLUTION_UNSUPPORTED;
        R.Reason = "MIXED_RESOLUTION_SUPPORT_OVERLAP";
        R.bMixedPhysicsComputed = false;
        return R;
    }
    if (Classes.size() > 1)
    {
        // Distinct resolution classes present, no interacting mixed pair detected above.
        R.Status = StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP;
        R.Reason = "DIFFERENT_RESOLUTION_CLASSES_NONINTERACTING_GAP";
        R.bSeparateNoninteracting = true;
        return R;
    }
    R.Status = StatusCode::UNIFORM_INTERACTION_SUPPORTED;
    R.Reason = "SAME_PHYSICAL_RESOLUTION_CLASS_WITHIN_SUPPORT";
    R.bUniformPatch = true;
    return R;
}

StatusCode Core::EvaluateDensityFor(const std::vector<Particle>& Parts, std::vector<double>& OutRho,
                                    std::vector<double>& OutPress, int64_t* OutPairVisits) const
{
    const size_t N = Parts.size();
    OutRho.assign(N, 0.0);
    OutPress.assign(N, 0.0);
    std::vector<double> H(N), H2(N), Norm(N), Mass(N);
    for (size_t I = 0; I < N; ++I)
    {
        H[I] = Parts[I].H();
        H2[I] = H[I] * H[I];
        Norm[I] = 315.0 / (64.0 * Pi * std::pow(H[I], 9.0));
        Mass[I] = Parts[I].MassKg;
        OutRho[I] = Mass[I] * Norm[I] * H2[I] * H2[I] * H2[I]; // m_i * W(0,H_i)
    }
    for (size_t I = 0; I < N; ++I)
    {
        for (size_t J = I + 1; J < N; ++J)
        {
            const Vec3 Diff = Parts[I].Pos - Parts[J].Pos;
            const double R2 = Diff.size_sq();
            const double MaxH = std::max(H[I], H[J]);
            const double MaxH2 = MaxH * MaxH;
            if (R2 < MaxH2)
            {
                const double MaxNorm = (H[I] >= H[J]) ? Norm[I] : Norm[J];
                const double Q = MaxH2 - R2;
                const double W = MaxNorm * Q * Q * Q;
                OutRho[I] += Mass[J] * W;
                OutRho[J] += Mass[I] * W;
            }
        }
    }
    for (size_t I = 0; I < N; ++I)
    {
        const double Rho = OutRho[I];
        if (!std::isfinite(Rho) || Rho < P.DensityMinKgM3 || Rho > P.DensityMaxKgM3)
        {
            return StatusCode::DENSITY_OUT_OF_DOMAIN;
        }
        OutPress[I] = Pressure(P, Rho);
    }
    if (OutPairVisits) *OutPairVisits += static_cast<int64_t>(N * (N > 0 ? N - 1 : 0) / 2);
    return StatusCode::OK;
}

StatusCode Core::EvaluateForceFor(const std::vector<Particle>& Parts, const std::vector<double>& Rho,
                                  const std::vector<double>& Press, std::vector<Vec3>& OutForce,
                                  int64_t* OutPairVisits) const
{
    const size_t N = Parts.size();
    OutForce.assign(N, Vec3());
    std::vector<double> H(N), H2(N), Norm(N), Mass(N), Cinv(N);
    for (size_t I = 0; I < N; ++I)
    {
        H[I] = Parts[I].H();
        H2[I] = H[I] * H[I];
        Norm[I] = 315.0 / (64.0 * Pi * std::pow(H[I], 9.0));
        Mass[I] = Parts[I].MassKg;
        Cinv[I] = Press[I] / (Rho[I] * Rho[I]);
    }
    for (size_t I = 0; I < N; ++I)
    {
        for (size_t J = I + 1; J < N; ++J)
        {
            const Vec3 Diff = Parts[I].Pos - Parts[J].Pos;
            const double R2 = Diff.size_sq();
            const double MaxH = std::max(H[I], H[J]);
            const double MaxH2 = MaxH * MaxH;
            if (R2 >= MaxH2) continue;
            if (R2 <= 0.0) return StatusCode::REFUSED_NEAR_COINCIDENT_PARTICLES;
            const double MaxNorm = (H[I] >= H[J]) ? Norm[I] : Norm[J];
            const double Q = MaxH2 - R2;
            const double Scalar = 6.0 * Mass[I] * Mass[J] * (Cinv[I] + Cinv[J]) * MaxNorm * Q * Q;
            const Vec3 F = Diff * Scalar;
            OutForce[I] += F;
            OutForce[J] -= F;
        }
    }
    if (OutPairVisits) *OutPairVisits += static_cast<int64_t>(N * (N > 0 ? N - 1 : 0) / 2);
    return StatusCode::OK;
}

StatusCode Core::ComputeDensityPressure(std::vector<double>* OutRho, std::vector<double>* OutPress,
                                        int64_t* OutPairVisits) const
{
    const PolicyResult Policy = EvaluateState();
    if (Policy.Status != StatusCode::UNIFORM_INTERACTION_SUPPORTED &&
        Policy.Status != StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP)
    {
        return Policy.Status;
    }
    std::vector<Particle> Ordered = Particles;
    std::sort(Ordered.begin(), Ordered.end(),
              [](const Particle& A, const Particle& B) { return A.Id < B.Id; });
    std::vector<double> Rho, Press;
    const StatusCode St = EvaluateDensityFor(Ordered, Rho, Press, OutPairVisits);
    if (St != StatusCode::OK) return St;
    if (OutRho) *OutRho = Rho;
    if (OutPress) *OutPress = Press;
    return StatusCode::OK;
}

StatusCode Core::ComputeAcceleration(const std::vector<double>& Rho, const std::vector<double>& Press,
                                     std::vector<Vec3>& OutAccel, int64_t* OutPairVisits) const
{
    const PolicyResult Policy = EvaluateState();
    if (Policy.Status != StatusCode::UNIFORM_INTERACTION_SUPPORTED &&
        Policy.Status != StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP)
    {
        return Policy.Status;
    }
    std::vector<Particle> Ordered = Particles;
    std::sort(Ordered.begin(), Ordered.end(),
              [](const Particle& A, const Particle& B) { return A.Id < B.Id; });
    if (Rho.size() != Ordered.size() || Press.size() != Ordered.size()) return StatusCode::INVALID_INPUT;
    std::vector<Vec3> Force;
    const StatusCode St = EvaluateForceFor(Ordered, Rho, Press, Force, OutPairVisits);
    if (St != StatusCode::OK) return St;
    OutAccel.resize(Ordered.size());
    for (size_t I = 0; I < Ordered.size(); ++I)
    {
        OutAccel[I] = Force[I] / Ordered[I].MassKg + P.GravityMS2;
    }
    return StatusCode::OK;
}

StatusCode Core::RefreshDensityPressure()
{
    const PolicyResult Policy = EvaluateState();
    if (Policy.Status != StatusCode::UNIFORM_INTERACTION_SUPPORTED &&
        Policy.Status != StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP)
    {
        return Policy.Status;
    }
    CanonicalizeById();
    std::vector<double> Rho, Press;
    const StatusCode St = EvaluateDensityFor(Particles, Rho, Press, nullptr);
    if (St != StatusCode::OK) return St;
    for (size_t I = 0; I < Particles.size(); ++I)
    {
        Particles[I].DensityKgM3 = Rho[I];
        Particles[I].PressurePa = Press[I];
    }
    return StatusCode::OK;
}

StepResult Core::Step(double DtS)
{
    StepResult R;
    if (!(std::isfinite(DtS) && DtS > 0.0)) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "dt must be finite >0"; return R; }
    if (Particles.empty()) { R.Status = StatusCode::OK; return R; }
    const PolicyResult Policy = EvaluateState();
    if (Policy.Status != StatusCode::UNIFORM_INTERACTION_SUPPORTED &&
        Policy.Status != StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP)
    {
        R.Status = Policy.Status;
        R.Reason = Policy.Reason;
        R.Conflicts = Policy.Conflicts;
        R.AffectedIds = Policy.AffectedIds;
        return R; // state byte-unchanged on refusal
    }
    CanonicalizeById();
    const size_t N = Particles.size();
    const int64_t Checks = static_cast<int64_t>(N * (N > 0 ? N - 1 : 0) / 2);
    int64_t Visits = Checks; // initial policy pair scan
    if (P.MaxPairVisits > 0 && Visits > P.MaxPairVisits)
    {
        R.Status = StatusCode::CFL_WORK_EXHAUSTED;
        R.RemainingS = DtS;
        R.PairVisits = Visits;
        R.RefusedSubstep = 0;
        R.Reason = "pair-visit budget exhausted by policy scan";
        return R;
    }
    double Remaining = DtS;
    const double LoopEps = DtS * 1.0e-12;
    std::vector<double> Rho, Press, PostRho, PostPress;
    std::vector<Vec3> Accel;
    std::vector<Particle> BeforeSubstep = Particles;
    while (Remaining > LoopEps)
    {
        if (P.MaxSubsteps > 0 && R.Substeps >= P.MaxSubsteps)
        {
            R.Status = StatusCode::CFL_WORK_EXHAUSTED;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "max_substeps exhausted";
            return R;
        }
        if (P.MaxPairVisits > 0 && Visits + 4 * Checks > P.MaxPairVisits)
        {
            R.Status = StatusCode::CFL_WORK_EXHAUSTED;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "pair-visit budget exhausted before substep";
            return R;
        }
        StatusCode St = EvaluateDensityFor(Particles, Rho, Press, &Visits);
        if (St != StatusCode::OK) { R.Status = St; R.Reason = "density/EOS domain failure"; R.RemainingS = Remaining; R.PairVisits = Visits; return R; }
        std::vector<Vec3> Force;
        St = EvaluateForceFor(Particles, Rho, Press, Force, &Visits);
        if (St != StatusCode::OK) { R.Status = St; R.Reason = "force failure"; R.RemainingS = Remaining; R.PairVisits = Visits; return R; }
        Accel.resize(N);
        for (size_t I = 0; I < N; ++I) Accel[I] = Force[I] / Particles[I].MassKg + P.GravityMS2;

        double HMin = Inf, CMax = 0.0, VMax = 0.0, AMax = 0.0;
        for (size_t I = 0; I < N; ++I)
        {
            const double H = Particles[I].H();
            HMin = std::min(HMin, H);
            CMax = std::max(CMax, SoundSpeed(P, Rho[I]));
            VMax = std::max(VMax, Particles[I].Vel.size());
            AMax = std::max(AMax, Accel[I].size());
        }
        const double DtAcoustic = (CMax > Eps) ? P.CflAcousticCoeff * HMin / CMax : Inf;
        const double DtAdvective = (VMax > Eps) ? P.CflAdvectiveCoeff * HMin / VMax : Inf;
        const double Nu = (P.ViscosityPaS > 0.0) ? P.ViscosityPaS / P.Rho0KgM3 : 0.0;
        const double DtViscous = (Nu > Eps) ? P.CflViscousCoeff * HMin * HMin / Nu : Inf;
        const double DtAccel = (AMax > Eps) ? std::sqrt(P.CflAccelCoeff * HMin / AMax) : Inf;
        const double DtLimit = std::min({DtAcoustic, DtAdvective, DtViscous, DtAccel});
        if (!(std::isfinite(DtLimit) && DtLimit > 0.0))
        {
            R.Status = StatusCode::REFUSED_CFL_INVALID_STATE;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "non-finite or non-positive dt_limit";
            return R;
        }
        const double Target = P.CflSafety * DtLimit;
        const double DtSub = std::min(Remaining, Target);
        if (!(std::isfinite(DtSub) && DtSub > 0.0))
        {
            R.Status = StatusCode::REFUSED_CFL_INVALID_STATE;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "invalid substep dt";
            return R;
        }
        R.MaxStartRatioAcoustic = std::max(R.MaxStartRatioAcoustic, DtSub / DtAcoustic);
        R.MaxStartRatioAdvective = std::max(R.MaxStartRatioAdvective, std::isfinite(DtAdvective) ? DtSub / DtAdvective : 0.0);
        R.MaxStartRatioViscous = std::max(R.MaxStartRatioViscous, std::isfinite(DtViscous) ? DtSub / DtViscous : 0.0);
        R.MaxStartRatioAccel = std::max(R.MaxStartRatioAccel, std::isfinite(DtAccel) ? DtSub / DtAccel : 0.0);
        R.MinDtS = (R.Substeps == 0) ? DtSub : std::min(R.MinDtS, DtSub);
        R.MaxDtS = std::max(R.MaxDtS, DtSub);

        BeforeSubstep = Particles;
        for (size_t I = 0; I < N; ++I)
        {
            Particle& X = Particles[I];
            X.Vel += Accel[I] * DtSub;
            X.Pos += X.Vel * DtSub;
            ResolveBoundary(P, X);
        }
        // C2 policy re-check on the tentative post-integration state BEFORE any post
        // density/force/eos computation or publication: a SEPARATE-class gap closing into
        // mixed overlap must refuse atomically and restore the last completed substep.
        {
            Core Tentative;
            Tentative.P = P;
            Tentative.Particles = Particles;
            const PolicyResult PostPolicy = Tentative.EvaluateState();
            Visits += Checks;
            if (PostPolicy.Status != StatusCode::UNIFORM_INTERACTION_SUPPORTED &&
                PostPolicy.Status != StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP)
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
        if (St != StatusCode::OK)
        {
            Particles = BeforeSubstep;
            R.Status = St;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "post-substep density/EOS domain failure";
            return R;
        }
        double HMinPost = Inf, CMaxPost = 0.0;
        for (size_t I = 0; I < N; ++I)
        {
            HMinPost = std::min(HMinPost, Particles[I].H());
            CMaxPost = std::max(CMaxPost, SoundSpeed(P, PostRho[I]));
        }
        const double PostRatio = (HMinPost > Eps && CMaxPost > 0.0)
            ? DtSub * CMaxPost / (0.4 * HMinPost) : 0.0;
        R.MaxPostAcousticRatio = std::max(R.MaxPostAcousticRatio, PostRatio);
        if (PostRatio > 1.0 + 1.0e-12)
        {
            Particles = BeforeSubstep;
            R.Status = StatusCode::CFL_POST_CHECK_FAILED;
            R.RemainingS = Remaining;
            R.PairVisits = Visits;
            R.RefusedSubstep = static_cast<int32_t>(R.Substeps);
            R.Reason = "post-substep acoustic ratio exceeds 1";
            return R;
        }
        for (size_t I = 0; I < N; ++I)
        {
            Particles[I].DensityKgM3 = PostRho[I];
            Particles[I].PressurePa = PostPress[I];
        }
        ++R.Substeps;
        Remaining -= DtSub;
        if (Remaining < LoopEps) Remaining = 0.0;
    }
    R.Status = StatusCode::OK;
    R.RemainingS = Remaining;
    R.PairVisits = Visits;
    return R;
}

TransitionResult Core::EvaluateTransition(const TransitionProposal& Proposal) const
{
    TransitionResult R;
    std::string Why;
    if (Particles.empty()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "state has no particles"; return R; }
    if (static_cast<int32_t>(Particles.size()) > P.MaxParticles)
    {
        R.Status = StatusCode::BUDGET_EXCEEDED; R.Reason = "particle count exceeds max_particles"; return R;
    }
    std::map<int64_t, Particle> Work;
    for (const Particle& X : Particles)
    {
        if (!ValidateParticleFields(P, X, Why)) { R.Status = StatusCode::INVALID_INPUT; R.Reason = Why; return R; }
        if (Work.find(X.Id) != Work.end()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "duplicate particle id"; return R; }
        Work.emplace(X.Id, X);
    }
    if (Proposal.Operations.empty() || Proposal.Operations.size() > 256)
    {
        R.Status = StatusCode::INVALID_INPUT; R.Reason = "operations must be non-empty and <=256"; return R;
    }
    std::vector<std::pair<std::vector<Particle>, std::vector<Particle>>> LocalChanges;
    for (const TransitionOp& Op : Proposal.Operations)
    {
        if (Op.Kind == TransitionKind::Split)
        {
            auto It = Work.find(Op.Split.SourceId);
            if (It == Work.end()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "unknown split source id"; return R; }
            if (Op.Split.Children.empty()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "split needs children"; return R; }
            const Particle Source = It->second;
            std::vector<Particle> Before{Source};
            std::set<int64_t> ChildIds;
            for (const Particle& C : Op.Split.Children)
            {
                if (!ValidateParticleFields(P, C, Why)) { R.Status = StatusCode::INVALID_INPUT; R.Reason = Why; return R; }
                if (C.Id == Source.Id) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "split child id equals source"; return R; }
                if (!ChildIds.insert(C.Id).second) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "duplicate split child id"; return R; }
                if (Work.find(C.Id) != Work.end()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "split child id collides"; return R; }
            }
            Work.erase(It);
            for (const Particle& C : Op.Split.Children) Work.emplace(C.Id, C);
            LocalChanges.push_back({Before, Op.Split.Children});
        }
        else
        {
            if (Op.Merge.SourceIds.size() < 2) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "merge needs >=2 source ids"; return R; }
            std::set<int64_t> UniqueSources;
            std::vector<Particle> Before;
            for (int64_t Sid : Op.Merge.SourceIds)
            {
                if (!UniqueSources.insert(Sid).second) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "duplicate merge source id"; return R; }
                auto It = Work.find(Sid);
                if (It == Work.end()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "unknown merge source id"; return R; }
                Before.push_back(It->second);
            }
            const Particle& Child = Op.Merge.Child;
            if (!ValidateParticleFields(P, Child, Why)) { R.Status = StatusCode::INVALID_INPUT; R.Reason = Why; return R; }
            if (UniqueSources.count(Child.Id)) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "merge child id equals source"; return R; }
            if (Work.find(Child.Id) != Work.end()) { R.Status = StatusCode::INVALID_INPUT; R.Reason = "merge child id collides"; return R; }
            for (int64_t Sid : Op.Merge.SourceIds) Work.erase(Sid);
            Work.emplace(Child.Id, Child);
            LocalChanges.push_back({Before, std::vector<Particle>{Child}});
        }
    }
    std::vector<Particle> Result;
    Result.reserve(Work.size());
    for (const auto& KV : Work) Result.push_back(KV.second);
    if (static_cast<int32_t>(Result.size()) > P.MaxParticles)
    {
        R.Status = StatusCode::BUDGET_EXCEEDED; R.Reason = "result exceeds max_particles"; return R;
    }
    Core Tmp;
    Tmp.P = P;
    Tmp.Particles = Result;
    const PolicyResult Policy = Tmp.EvaluateState();
    if (Policy.Status == StatusCode::MIXED_RESOLUTION_UNSUPPORTED)
    {
        R.Status = StatusCode::TRANSITION_REFUSED_MIXED_RESOLUTION;
        R.Reason = "RESULT_CONFIGURATION_HAS_MIXED_RESOLUTION_CONFLICT";
        R.Conflicts = Policy.Conflicts;
        R.AffectedIds = Policy.AffectedIds;
        R.bInputMutated = false;
        return R;
    }
    if (Policy.Status != StatusCode::UNIFORM_INTERACTION_SUPPORTED &&
        Policy.Status != StatusCode::SEPARATE_RESOLUTIONS_NO_OVERLAP)
    {
        R.Status = StatusCode::INVALID_INPUT;
        R.Reason = Policy.Reason;
        return R;
    }
    std::vector<Particle> BeforeSorted = Particles;
    std::sort(BeforeSorted.begin(), BeforeSorted.end(),
              [](const Particle& A, const Particle& B) { return A.Id < B.Id; });
    R.GlobalInvariants = CheckInvariantErrors(P, BeforeSorted, Result, Proposal.OriginM);
    bool AllOk = R.GlobalInvariants.bOk;
    for (const auto& Change : LocalChanges)
    {
        const InvariantErrors E = CheckInvariantErrors(P, Change.first, Change.second, Proposal.OriginM);
        R.LocalInvariants.push_back(E);
        AllOk = AllOk && E.bOk;
    }
    R.ResultParticles = Result;
    if (!AllOk)
    {
        R.Status = StatusCode::TRANSITION_REFUSED_INVARIANT_VIOLATION;
        R.Reason = "MASS_LINEAR_OR_ANGULAR_MOMENTUM_NOT_CONSERVED";
        R.bInputMutated = false;
        return R;
    }
    // C2/R1 energy accounting on before/after (no compensation credit).
    std::vector<double> RhoB, PressB, RhoA, PressA;
    if (EvaluateDensityFor(BeforeSorted, RhoB, PressB, nullptr) != StatusCode::OK ||
        EvaluateDensityFor(Result, RhoA, PressA, nullptr) != StatusCode::OK)
    {
        R.Status = StatusCode::INVALID_INPUT; R.Reason = "energy accounting density failure"; return R;
    }
    double UB = 0.0, UA = 0.0, MeanPB = 0.0, MeanPA = 0.0;
    for (size_t I = 0; I < BeforeSorted.size(); ++I)
    {
        UB += BeforeSorted[I].MassKg * SpecificInternalEnergy(P, RhoB[I]);
        MeanPB += PressB[I];
    }
    for (size_t I = 0; I < Result.size(); ++I)
    {
        UA += Result[I].MassKg * SpecificInternalEnergy(P, RhoA[I]);
        MeanPA += PressA[I];
    }
    MeanPB /= static_cast<double>(BeforeSorted.size());
    MeanPA /= static_cast<double>(Result.size());
    R.UBeforerJ = UB;
    R.UAfterJ = UA;
    R.DeltaUJ = UA - UB;
    R.MeanPressureBeforePa = MeanPB;
    R.MeanPressureAfterPa = MeanPA;
    R.PressureEnergyJumpPa = MeanPA - MeanPB;
    R.CompensationJ = 0.0;
    R.bSafeForAutomaticAdaptation = false;
    R.bInputMutated = false;
    R.Status = StatusCode::TRANSITION_REFERENCE_ALLOWED;
    R.Reason = "RESULT_CONFIGURATION_ADMISSIBLE_AND_INVARIANTS_PRESERVED";
    return R;
}

TransitionResult Core::ApplyTransition(const TransitionProposal& Proposal)
{
    TransitionResult R = EvaluateTransition(Proposal);
    if (R.Status == StatusCode::TRANSITION_REFERENCE_ALLOWED)
    {
        Particles = R.ResultParticles;
        R.bInputMutated = true;
    }
    return R;
}

Diagnostics Core::ComputeDiagnostics() const
{
    Diagnostics D;
    D.DensityMin = Inf;
    D.DensityMax = -Inf;
    D.PressureMin = Inf;
    D.PressureMax = -Inf;
    for (const Particle& X : Particles)
    {
        D.MassKg += X.MassKg;
        const Vec3 Mom = X.Vel * X.MassKg;
        D.LinearMomentum += Mom;
        D.AngularMomentum += X.Pos.cross(Mom);
        D.KineticEnergyJ += 0.5 * X.MassKg * X.Vel.size_sq();
        D.InternalEnergyJ += X.MassKg * SpecificInternalEnergy(P, X.DensityKgM3);
        D.GravitationalPotentialJ -= X.MassKg * P.GravityMS2.dot(X.Pos);
        D.DensityMin = std::min(D.DensityMin, X.DensityKgM3);
        D.DensityMax = std::max(D.DensityMax, X.DensityKgM3);
        D.PressureMin = std::min(D.PressureMin, X.PressurePa);
        D.PressureMax = std::max(D.PressureMax, X.PressurePa);
        if (X.PressurePa < 0.0) ++D.NegativePressureCount;
        D.MaxSpeed = std::max(D.MaxSpeed, X.Vel.size());
    }
    if (Particles.empty()) { D.DensityMin = D.DensityMax = D.PressureMin = D.PressureMax = 0.0; }
    D.TotalMechanicalJ = D.KineticEnergyJ + D.InternalEnergyJ + D.GravitationalPotentialJ;
    return D;
}

double Core::InternalEnergyJ() const
{
    double U = 0.0;
    for (const Particle& X : Particles) U += X.MassKg * SpecificInternalEnergy(P, X.DensityKgM3);
    return U;
}

PowerResidual Core::ComputePowerResidual() const
{
    PowerResidual R;
    std::vector<Particle> Ordered = Particles;
    std::sort(Ordered.begin(), Ordered.end(),
              [](const Particle& A, const Particle& B) { return A.Id < B.Id; });
    std::vector<double> Rho, Press;
    if (EvaluateDensityFor(Ordered, Rho, Press, nullptr) != StatusCode::OK) return R;
    std::vector<Vec3> Force;
    if (EvaluateForceFor(Ordered, Rho, Press, Force, nullptr) != StatusCode::OK) return R;
    const size_t N = Ordered.size();
    for (size_t I = 0; I < N; ++I) R.KineticPowerW += Force[I].dot(Ordered[I].Vel);
    for (size_t I = 0; I < N; ++I)
    {
        const Particle& A = Ordered[I];
        const double HA = A.H();
        double Drho = 0.0;
        for (size_t J = 0; J < N; ++J)
        {
            if (I == J) continue;
            const Particle& B = Ordered[J];
            const Vec3 Diff = A.Pos - B.Pos;
            const double HEff = std::max(HA, B.H());
            const Vec3 G = Poly6Grad(Diff, HEff);
            Drho += B.MassKg * G.dot(A.Vel - B.Vel);
        }
        R.InternalEnergyRateW += A.MassKg * Press[I] / (Rho[I] * Rho[I]) * Drho;
    }
    R.ResidualW = R.KineticPowerW + R.InternalEnergyRateW;
    R.ScaleW = std::fabs(R.KineticPowerW) + std::fabs(R.InternalEnergyRateW);
    R.NormalizedResidual = std::fabs(R.ResidualW) / std::max(R.ScaleW, 1.0e-30);
    return R;
}

void Core::HashMix(uint64_t& H, uint64_t Bits)
{
    H ^= Bits + 0x9E3779B97F4A7C15ull + (H << 6) + (H >> 2);
}

void Core::HashDouble(uint64_t& H, double D)
{
    uint64_t Bits = 0;
    std::memcpy(&Bits, &D, sizeof(Bits));
    HashMix(H, Bits);
}

uint64_t Core::StateHash() const
{
    uint64_t H = 1469598103934665603ull;
    HashMix(H, static_cast<uint64_t>(Particles.size()));
    for (const Particle& X : Particles)
    {
        HashMix(H, static_cast<uint64_t>(X.Id));
        HashDouble(H, X.Pos.x); HashDouble(H, X.Pos.y); HashDouble(H, X.Pos.z);
        HashDouble(H, X.Vel.x); HashDouble(H, X.Vel.y); HashDouble(H, X.Vel.z);
        HashDouble(H, X.MassKg);
        HashDouble(H, X.RadiusM);
        HashDouble(H, X.DensityKgM3);
        HashDouble(H, X.PressurePa);
    }
    return H;
}
} // namespace WaterSphCandidate
