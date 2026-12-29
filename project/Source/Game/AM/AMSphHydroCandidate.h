// AM-NUMERICAL-CORE-NATIVE-1: local SPH hydrodynamic candidate (SI double).
// Live water uses the Tait sound speed and the free-surface pressure policy.
// Integration and pressure forces remain owned by WaterSph::FCore.
// Provenance: AM-SPH-PHYSICAL-CANDIDATE-1 (de40b0c4, OPT-F1/C1/C2),
// SPH-PRESSURE-FORM-1 (24ac777e), SPH-HYDRODYNAMIC-CORRECTION-RD-2 (53e45606, cubic
// B-spline + Monaghan viscosity + neighbor list + hydrostatic/dam-break reference).
#pragma once

#include "AM/AMNumericalCore.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace AmSph
{
using FVec3 = AmNumerical::FVec3d;

enum class ESphStatus : std::uint8_t
{
    Ok = 0,
    UniformInteractionSupported,
    SeparateResolutionsNoOverlap,
    MixedResolutionUnsupported,
    InvalidInput,
    BudgetExceeded,
    RefusedNearCoincident,
    DensityOutOfDomain,
    RefusedCflInvalidState,
    CflWorkExhausted,
    CflPostCheckFailed,
    NeighborCapacityExceeded,
    TransitionAllowed,
    TransitionRefusedMixedResolution,
    TransitionRefusedInvariantViolation,
    UnsupportedOperation
};

const char* SphStatusName(ESphStatus Status);

enum class EKernelKind : std::uint8_t { Poly6 = 0, CubicSpline = 1 };
enum class EViscosityMode : std::uint8_t { None = 0, Monaghan = 1, LegacyLump = 2 };

struct FParams
{
    // EOS (Tait). Defaults match production WaterSphCore (B=2000, gamma=7, rho0=1000).
    double BPa = 2000.0;
    double Gamma = 7.0;
    double Rho0KgM3 = 1000.0;
    double GravityMS2 = 0.0; // gravity is supplied as +g vector along -Z by caller if wanted
    FVec3 GravityVector{0.0, 0.0, 0.0};
    bool bNoTension = false; // RD2 corrected option: P >= 0 only when explicitly enabled
    EKernelKind Kernel = EKernelKind::Poly6;
    EViscosityMode Viscosity = EViscosityMode::None;
    double AlphaViscosity = 0.05; // Monaghan alpha
    double EpsViscosity = 0.01;   // Monaghan epsilon (ratio to support)
    double LegacyMuPaS = 0.018;   // production lump viscosity; local CFL uses ViscosityPaS

    int32_t MaxParticles = 4096;
    double ResolutionEqualRelTol = 1.0e-9;
    double ConservationAbsTol = 1.0e-12;
    double ConservationRelTol = 1.0e-12;
    double NearPairDistanceM = 1.0e-9;
    double DensityMinKgM3 = 1.0e-3;
    double DensityMaxKgM3 = 1.0e9;

    // Local CFL (OPT-C1/C2); budget never overrides CFL.
    double CflSafety = 0.8;
    double CflAcousticCoeff = 0.4;
    double CflAdvectiveCoeff = 0.4;
    double CflViscousCoeff = 0.125;
    double CflAccelCoeff = 0.25;
    int32_t MaxSubsteps = 4096;
    std::int64_t MaxPairVisits = 0; // 0 == unlimited

    // Boundary (hard box, production e=0 below wake speed else restitution).
    bool bHasBoundary = false;
    FVec3 BoundaryMin{0.0, 0.0, 0.0};
    FVec3 BoundaryMax{0.0, 0.0, 0.0};
    double BoundaryRestitution = 0.2;
    double WakeImpactSpeedMS = 1.0; // production 100 cm/s in SI

    // Neighbor grid policy (RD2 corrected): bounded neighbor count is explicit.
    bool bUseNeighborGrid = true;
    int32_t MaxNeighborsPerParticle = 256; // <=0 means unlimited (still explicit pair visits)
};

struct FParticle
{
    std::int64_t Id = 0;
    FVec3 Pos;
    FVec3 Vel;
    double MassKg = 0.0;
    double RadiusM = 0.0; // Poly6 support H = 2*r; cubic smoothing h = r (support 2h = 2*r)
    double DensityKgM3 = 0.0;
    double PressurePa = 0.0;
    double TemperatureK = 293.15;
    double WallRadiusM = 0.0; // zero keeps the original particle contact radius

    double SupportM() const { return 2.0 * RadiusM; }
    double H() const { return SupportM(); }
};

struct FPair
{
    int32_t I = 0; // index into canonical id-sorted array, I < J
    int32_t J = 0;
};

struct FNeighborList
{
    std::vector<FPair> Pairs;
    std::int64_t CandidateVisits = 0;
    std::int32_t MaxNeighborsPerParticle = 0;
    bool bTruncated = false;
    bool bBuilt = false;
};

struct FConflict
{
    std::int64_t A = 0, B = 0;
    double DistanceM = 0.0, MaxSupportM = 0.0, OverlapM = 0.0;
    double HA = 0.0, HB = 0.0;
};

struct FPolicyResult
{
    ESphStatus Status = ESphStatus::InvalidInput;
    std::string Reason;
    std::vector<FConflict> Conflicts;
    std::vector<std::int64_t> AffectedIds;
    int32_t ParticleCount = 0;
    bool bMixedPhysicsComputed = false;
    bool bUniformPatch = false;
    bool bSeparateNoninteracting = false;
};

struct FStepResult
{
    ESphStatus Status = ESphStatus::InvalidInput;
    std::int64_t Substeps = 0;
    std::int64_t PairVisits = 0;
    double RemainingS = 0.0;
    double MinDtS = 0.0, MaxDtS = 0.0;
    double MaxStartRatioAcoustic = 0.0, MaxStartRatioAdvective = 0.0;
    double MaxStartRatioViscous = 0.0, MaxStartRatioAccel = 0.0;
    double MaxPostAcousticRatio = 0.0;
    double ViscousDissipatedJ = 0.0; // physical dissipation, reported separately from residual
    FVec3 BoundaryImpulseNs;
    int32_t BoundarySafetyCorrections = 0;
    int32_t RefusedSubstep = -1;
    bool bNeighborCapacityExceeded = false;
    std::vector<FConflict> Conflicts;
    std::vector<std::int64_t> AffectedIds;
    std::string Reason;
};

enum class ETransitionKind : std::uint8_t { Split = 0, Merge = 1 };

struct FSplitOp
{
    std::int64_t SourceId = 0;
    std::vector<FParticle> Children;
};

struct FMergeOp
{
    std::vector<std::int64_t> SourceIds;
    FParticle Child;
};

struct FTransitionOp
{
    ETransitionKind Kind = ETransitionKind::Split;
    FSplitOp Split;
    FMergeOp Merge;
};

struct FTransitionProposal
{
    std::vector<FTransitionOp> Operations;
    FVec3 OriginM{0.0, 0.0, 0.0};
};

struct FInvariantErrors
{
    double MassErrorKg = 0.0;
    double LinearMomentumErrorKgMS = 0.0;
    double AngularMomentumErrorKgM2S = 0.0;
    bool bOk = false;
};

struct FTransitionResult
{
    ESphStatus Status = ESphStatus::InvalidInput;
    std::string Reason;
    std::vector<FParticle> ResultParticles;
    std::vector<FConflict> Conflicts;
    std::vector<std::int64_t> AffectedIds;
    bool bInputMutated = false;
    FInvariantErrors GlobalInvariants;
    std::vector<FInvariantErrors> LocalInvariants;
    double DeltaUJ = 0.0;
    double PressureEnergyJumpPa = 0.0;
    double CompensationJ = 0.0;
    double UBeforeJ = 0.0;
    double UAfterJ = 0.0;
    double MeanPressureBeforePa = 0.0;
    double MeanPressureAfterPa = 0.0;
    bool bSafeForAutomaticAdaptation = false;
};

struct FDiagnostics
{
    double MassKg = 0.0;
    FVec3 LinearMomentum;
    FVec3 AngularMomentum;
    double KineticEnergyJ = 0.0;
    double InternalEnergyJ = 0.0;
    double GravitationalPotentialJ = 0.0;
    double TotalMechanicalJ = 0.0;
    double DensityMin = 0.0, DensityMax = 0.0;
    double PressureMin = 0.0, PressureMax = 0.0;
    int32_t NegativePressureCount = 0;
    double MaxSpeed = 0.0;
};

struct FPowerResidual
{
    double KineticPowerW = 0.0;
    double InternalEnergyRateW = 0.0;
    double ViscousDissipationW = 0.0;
    double ResidualW = 0.0;
    double ScaleW = 0.0;
    double NormalizedResidual = 0.0;
};

class FCandidateCore
{
public:
    FParams P;
    std::vector<FParticle> Particles;

    // Kernel / EOS (SI double).
    static double Poly6W(double RM, double HSupportM);
    static FVec3 Poly6Grad(const FVec3& Diff, double HSupportM);
    static double CubicW(double RM, double HSmoothM);
    static FVec3 CubicGrad(const FVec3& Diff, double HSmoothM);
    static double KernelW(const FParams& InP, double RM, double HSupportM);
    static FVec3 KernelGrad(const FParams& InP, const FVec3& Diff, double HSupportM);
    static double GasPressure(const FParams& InP, double Rho);
    static double ApplyPressureBoundary(double GaugePa,bool bNoTension)
    {
        return bNoTension && GaugePa<0. ? 0. : GaugePa;
    }
    static double Pressure(const FParams& InP, double Rho); // applies no-tension when enabled
    static double DpDrho(const FParams& InP, double Rho);
    static double SoundSpeed(const FParams& InP, double Rho);
    static double SpecificInternalEnergy(const FParams& InP, double Rho);
    // Monaghan pair viscosity scalar Pi (negative while approaching): Pa*s^2/m^3?
    // In SI: Pi has pressure units divided by rho -> P/rho^2 uses (P/rho_i^2 + P/rho_j^2);
    // Monaghan Pi_ij [Pa] added as (Pi_ij/rho_bar^2) * 2 is folded by caller as pair pressure.
    static double MonaghanPi(const FParams& InP, double RhoI, double RhoJ, double CI, double CJ,
                             double SupportM, const FVec3& Rij, const FVec3& Vi, const FVec3& Vj);

    // Reference hydrostatic helpers (Tait-consistent).
    static double HydrostaticPressurePa(double DepthBelowSurfaceM, double Rho0KgM3, double GravityMS2);
    static double HydrostaticDensityTaitKgM3(double PressurePa, const FParams& InP);

    // Canonical pair enumeration (sorted by particle id; complete; explicit capacity refusal).
    ESphStatus BuildCanonicalPairs(FNeighborList& OutPairs) const;

    // Policy/state checks.
    FPolicyResult EvaluateState() const;
    ESphStatus ComputeDensityPressure(std::vector<double>* OutRho = nullptr,
                                      std::vector<double>* OutPressure = nullptr,
                                      std::int64_t* OutPairVisits = nullptr);
    ESphStatus ComputeAcceleration(const std::vector<double>& Rho,
                                   const std::vector<double>& Press,
                                   std::vector<FVec3>& OutAccel,
                                   double* OutViscousDissipationW = nullptr,
                                   std::int64_t* OutPairVisits = nullptr) const;
    ESphStatus RefreshDensityPressure();
    void CanonicalizeById();

    // Stepping with C2 policy gate and per-substep local CFL (OPT-C1/C2).
    FStepResult Step(double DtS);

    // Explicit C2 transitions (conservative invariants, atomic refusal).
    FTransitionResult EvaluateTransition(const FTransitionProposal& Proposal) const;
    FTransitionResult ApplyTransition(const FTransitionProposal& Proposal);

    // Diagnostics / hash / energy.
    FDiagnostics ComputeDiagnostics() const;
    double InternalEnergyJ() const;
    FPowerResidual ComputePowerResidual() const;
    std::uint64_t StateHash() const;

    // Reference builders (test-only, not production initialization).
    ESphStatus BuildHydrostaticColumn(int32_t Nx, int32_t Ny, int32_t Nz, double DxM,
                                      double FreeSurfaceZM, double GravityMS2);
    ESphStatus BuildDamBreakBlock(int32_t Nx, int32_t Ny, int32_t Nz, double DxM,
                                  const FVec3& OriginM);
    double MeasureMaterialFrontX() const;
    // Bin edges are x positions (m); reference values are column line densities
    // (kg/m = mass in bin / bin width). Returns relative L1 error vs reference.
    ESphStatus MeasureColumnL1(const std::vector<double>& BinEdgesM,
                               const std::vector<double>& ReferenceLineDensityKgM,
                               double& OutL1Relative) const;

private:
    ESphStatus EvaluateDensityFor(const std::vector<FParticle>& Parts,
                                  std::vector<double>& OutRho,
                                  std::vector<double>& OutPress,
                                  std::int64_t* OutPairVisits,
                                  bool* OutNeighborRefused = nullptr) const;
    ESphStatus EvaluateForceFor(const std::vector<FParticle>& Parts,
                                const std::vector<double>& Rho,
                                const std::vector<double>& Press,
                                std::vector<FVec3>& OutForce,
                                double* OutViscousDissipationW,
                                std::int64_t* OutPairVisits,
                                bool* OutNeighborRefused = nullptr) const;
    static void HashMix(std::uint64_t& H, std::uint64_t Bits);
    static void HashDouble(std::uint64_t& H, double D);
};

} // namespace AmSph
