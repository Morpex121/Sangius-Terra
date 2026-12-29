// AM-SPH-PHYSICAL-CANDIDATE-1 standalone C++17 candidate core (SI double precision).
// OFFLINE_REFERENCE_CANDIDATE: not linked into Unreal; production stepping OFF.
// Implements OPT-F1 (SPF C1 symmetric pair-support conservative force inside a uniform
// patch), OPT-M2 (SPF C2 uniform-patch policy with atomic MIXED_RESOLUTION_UNSUPPORTED
// refusal), OPT-C1/C2 local per-substep CFL with explicit work-budget refusal.
// Integrator retained: explicit kick-drift Euler (production scheme; integrator change
// NOT authorized by owner decision). No viscosity term in this conservative core.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace WaterSphCandidate
{
struct Vec3
{
    double x = 0.0, y = 0.0, z = 0.0;
    Vec3() = default;
    Vec3(double InX, double InY, double InZ) : x(InX), y(InY), z(InZ) {}
    Vec3 operator+(const Vec3& O) const { return {x + O.x, y + O.y, z + O.z}; }
    Vec3 operator-(const Vec3& O) const { return {x - O.x, y - O.y, z - O.z}; }
    Vec3 operator*(double S) const { return {x * S, y * S, z * S}; }
    Vec3 operator/(double S) const { return {x / S, y / S, z / S}; }
    Vec3& operator+=(const Vec3& O) { x += O.x; y += O.y; z += O.z; return *this; }
    Vec3& operator-=(const Vec3& O) { x -= O.x; y -= O.y; z -= O.z; return *this; }
    double dot(const Vec3& O) const { return x * O.x + y * O.y + z * O.z; }
    Vec3 cross(const Vec3& O) const
    {
        return {y * O.z - z * O.y, z * O.x - x * O.z, x * O.y - y * O.x};
    }
    double size_sq() const { return dot(*this); }
    double size() const;
};

struct Params
{
    double B_Pa = 2000.0;
    double Gamma = 7.0;
    double Rho0KgM3 = 1000.0;
    Vec3 GravityMS2{0.0, 0.0, 0.0};
    double ViscosityPaS = 0.0; // local CFL viscous criterion only; no viscosity force in candidate core
    int32_t MaxParticles = 4096;
    double ResolutionEqualRelTol = 1.0e-9;
    double ConservationAbsTol = 1.0e-12;
    double ConservationRelTol = 1.0e-12;
    double NearPairDistanceM = 1.0e-9;
    double DensityMinKgM3 = 1.0e-3;
    double DensityMaxKgM3 = 1.0e9;
    double CflSafety = 0.8;
    double CflAcousticCoeff = 0.4;
    double CflAdvectiveCoeff = 0.4;
    double CflViscousCoeff = 0.125;
    double CflAccelCoeff = 0.25;
    int32_t MaxSubsteps = 4096;
    int64_t MaxPairVisits = 0; // 0 = unlimited; budget never overrides CFL limits
    bool bHasBoundary = false;
    Vec3 BoundaryMin{0.0, 0.0, 0.0};
    Vec3 BoundaryMax{0.0, 0.0, 0.0};
    double BoundaryRestitution = 0.2;
    double WakeImpactSpeedMS = 1.0; // production 100 cm/s in SI
};

struct Particle
{
    int64_t Id = 0;
    Vec3 Pos, Vel;
    double MassKg = 0.0;
    double RadiusM = 0.0;
    double DensityKgM3 = 0.0;
    double PressurePa = 0.0;
    double H() const { return 2.0 * RadiusM; }
};

enum class StatusCode
{
    OK = 0,
    UNIFORM_INTERACTION_SUPPORTED,
    SEPARATE_RESOLUTIONS_NO_OVERLAP,
    MIXED_RESOLUTION_UNSUPPORTED,
    INVALID_INPUT,
    BUDGET_EXCEEDED,
    REFUSED_NEAR_COINCIDENT_PARTICLES,
    DENSITY_OUT_OF_DOMAIN,
    REFUSED_CFL_INVALID_STATE,
    CFL_WORK_EXHAUSTED,
    CFL_POST_CHECK_FAILED,
    TRANSITION_REFERENCE_ALLOWED,
    TRANSITION_REFUSED_MIXED_RESOLUTION,
    TRANSITION_REFUSED_INVARIANT_VIOLATION,
    UNSUPPORTED_OPERATION
};

const char* StatusName(StatusCode S);

struct Conflict
{
    int64_t A = 0, B = 0;
    double DistanceM = 0.0, MaxSupportM = 0.0, OverlapM = 0.0;
    double HA = 0.0, HB = 0.0;
};

struct PolicyResult
{
    StatusCode Status = StatusCode::INVALID_INPUT;
    std::string Reason;
    std::vector<Conflict> Conflicts;
    std::vector<int64_t> AffectedIds;
    int32_t ParticleCount = 0;
    bool bMixedPhysicsComputed = false;
    bool bUniformPatch = false;
    bool bSeparateNoninteracting = false;
};

struct StepResult
{
    StatusCode Status = StatusCode::INVALID_INPUT;
    int64_t Substeps = 0;
    int64_t PairVisits = 0;
    double RemainingS = 0.0;
    double MinDtS = 0.0, MaxDtS = 0.0;
    double MaxStartRatioAcoustic = 0.0, MaxStartRatioAdvective = 0.0;
    double MaxStartRatioViscous = 0.0, MaxStartRatioAccel = 0.0;
    double MaxPostAcousticRatio = 0.0;
    int32_t RefusedSubstep = -1;
    std::vector<Conflict> Conflicts;
    std::vector<int64_t> AffectedIds;
    std::string Reason;
};

enum class TransitionKind : uint8_t { Split = 0, Merge = 1 };

struct SplitOp
{
    int64_t SourceId = 0;
    std::vector<Particle> Children;
};

struct MergeOp
{
    std::vector<int64_t> SourceIds;
    Particle Child;
};

struct TransitionOp
{
    TransitionKind Kind = TransitionKind::Split;
    SplitOp Split;
    MergeOp Merge;
};

struct TransitionProposal
{
    std::vector<TransitionOp> Operations;
    Vec3 OriginM{0.0, 0.0, 0.0}; // origin for angular momentum; 0,0,0 default
};

struct InvariantErrors
{
    double MassErrorKg = 0.0;
    double LinearMomentumErrorKgMS = 0.0;
    double AngularMomentumErrorKgM2S = 0.0;
    bool bOk = false;
};

struct TransitionResult
{
    StatusCode Status = StatusCode::INVALID_INPUT;
    std::string Reason;
    std::vector<Particle> ResultParticles;
    std::vector<Conflict> Conflicts;
    std::vector<int64_t> AffectedIds;
    bool bInputMutated = false;
    InvariantErrors GlobalInvariants;
    std::vector<InvariantErrors> LocalInvariants;
    double DeltaUJ = 0.0;
    double PressureEnergyJumpPa = 0.0;
    double CompensationJ = 0.0;
    double UBeforerJ = 0.0;
    double UAfterJ = 0.0;
    double MeanPressureBeforePa = 0.0;
    double MeanPressureAfterPa = 0.0;
    bool bSafeForAutomaticAdaptation = false;
};

struct Diagnostics
{
    double MassKg = 0.0;
    Vec3 LinearMomentum;
    Vec3 AngularMomentum;
    double KineticEnergyJ = 0.0;
    double InternalEnergyJ = 0.0;
    double GravitationalPotentialJ = 0.0;
    double TotalMechanicalJ = 0.0;
    double DensityMin = 0.0, DensityMax = 0.0;
    double PressureMin = 0.0, PressureMax = 0.0;
    int32_t NegativePressureCount = 0;
    double MaxSpeed = 0.0;
};

struct PowerResidual
{
    double KineticPowerW = 0.0;
    double InternalEnergyRateW = 0.0;
    double ResidualW = 0.0;
    double ScaleW = 0.0;
    double NormalizedResidual = 0.0;
};

class Core
{
public:
    Params P;
    std::vector<Particle> Particles;

    // Kernel/EOS (SI double)
    static double Poly6W(double RM, double HM);
    static Vec3 Poly6Grad(const Vec3& Diff, double HM);
    static double Pressure(const Params& InP, double Rho);
    static double DpDrho(const Params& InP, double Rho);
    static double SoundSpeed(const Params& InP, double Rho);
    static double SpecificInternalEnergy(const Params& InP, double Rho);

    // Policy/state checks
    PolicyResult EvaluateState() const;
    StatusCode ComputeDensityPressure(std::vector<double>* OutRho = nullptr,
                                      std::vector<double>* OutPressure = nullptr,
                                      int64_t* OutPairVisits = nullptr) const;
    StatusCode ComputeAcceleration(const std::vector<double>& Rho,
                                   const std::vector<double>& Press,
                                   std::vector<Vec3>& OutAccel,
                                   int64_t* OutPairVisits = nullptr) const;
    // Convenience diagnostics on current particle state (fills Density/Pressure and accel)
    StatusCode RefreshDensityPressure();
    void CanonicalizeById();

    // Stepping with C2 policy gate and local CFL (OPT-C1/C2)
    StepResult Step(double DtS);

    // Explicit C2 transitions (SPF uniform-patch policy semantics); atomic
    TransitionResult EvaluateTransition(const TransitionProposal& Proposal) const;
    TransitionResult ApplyTransition(const TransitionProposal& Proposal);

    // Diagnostics / hashes / energy
    Diagnostics ComputeDiagnostics() const;
    double InternalEnergyJ() const;
    PowerResidual ComputePowerResidual() const;
    uint64_t StateHash() const;

private:
    StatusCode EvaluateDensityFor(const std::vector<Particle>& Parts,
                                  std::vector<double>& OutRho,
                                  std::vector<double>& OutPress,
                                  int64_t* OutPairVisits) const;
    StatusCode EvaluateForceFor(const std::vector<Particle>& Parts,
                                const std::vector<double>& Rho,
                                const std::vector<double>& Press,
                                std::vector<Vec3>& OutForce,
                                int64_t* OutPairVisits) const;
    static void HashMix(uint64_t& H, uint64_t Bits);
    static void HashDouble(uint64_t& H, double D);
};
} // namespace WaterSphCandidate
