// WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 — DFSPH R3 research candidate.
// STATUS: NATIVE_SOURCE_UNVERIFIED, BUILD_NOT_RUN (never compiled in RD-3).
// Evolved from RD-2 src/cpp/WaterDfsphCandidate.{h,cpp} (same algorithm baseline);
// adds ablation switches, warm-start, XSPH, per-particle acceleration field,
// moving boundary particles, boundary impulse/torque and independent pressure-work ledger.
// Not linked into production; no UE headers.
//
// Algorithm provenance: SPlisHSPlasH MIT SHA 043c373094728d599f4b3999a043fe6520bae662
// (TimeStepDFSPH.cpp, SPHKernels.h, Simulation.cpp CFL defaults), Akinci 2012 boundary
// volume, Monaghan 1992 viscosity, Xu/Lind particle shifting reference only.
#pragma once
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace WaterDfsphR3
{
struct Vec3
{
    double x = 0.0, y = 0.0, z = 0.0;
    Vec3() = default;
    Vec3(double X, double Y, double Z) : x(X), y(Y), z(Z) {}
    Vec3 operator+(const Vec3& O) const { return {x + O.x, y + O.y, z + O.z}; }
    Vec3 operator-(const Vec3& O) const { return {x - O.x, y - O.y, z - O.z}; }
    Vec3 operator*(double S) const { return {x * S, y * S, z * S}; }
    Vec3& operator+=(const Vec3& O) { x += O.x; y += O.y; z += O.z; return *this; }
    Vec3& operator-=(const Vec3& O) { x -= O.x; y -= O.y; z -= O.z; return *this; }
    double Dot(const Vec3& O) const { return x * O.x + y * O.y + z * O.z; }
    double Len2() const { return Dot(*this); }
    double Len() const { return std::sqrt(Len2()); }
};

enum class EStatus : std::uint8_t
{
    Ok = 0, InvalidInput, NonFiniteState, NonFiniteField, InvalidMass, InvalidH,
    DensityOutOfDomain, NeighborCapacity, CflWorkExhausted, RhoGuard, BudgetExhausted
};
const char* StatusName(EStatus S);

struct FVariant
{
    // Ablation switches; every switch corresponds to a frozen RD-3 experiment variant.
    double BoundaryPressureFactor = 1.0; // 1.0 baseline; 2.0 mirror-pressure test
    double XsphEpsilon = 0.0;            // 0.05 = V2_xsph
    bool bWarmStart = false;             // SPlisHSPlasH pressure warm-start
    bool bActiveResidualSet = false;     // skip zero-residual pressure updates (test only)
    bool bUseVerletSkin = false;         // candidate cache with skin 0.5*2h
    double SkinFactor = 0.5;
    double CflAccelCoeff = 0.25;         // force-based CFL (0 disables)
    int32_t MaxRetries = 3;              // rollback/retry on guard failure
    double RhoMaxGuardFactor = 1.5;      // guard vs rho0*RhoMaxGuardFactor
};

struct FParams
{
    double Rho0KgM3 = 1000.0;
    double SmoothingH = 0.02;
    double DtOuter = 1.0 / 60.0;
    double MaxSubstepDt = 0.005;
    double CflFactor = 0.5;
    int32_t MinIterations = 2;
    int32_t MaxIterations = 100;
    int32_t MaxIterationsV = 100;
    double MaxDensityErrorPct = 0.01;
    double MaxDivergenceErrorPct = 0.1;
    bool bUseDivergenceSolver = true;
    Vec3 Gravity{0.0, 0.0, -9.81};
    double MonaghanAlpha = 0.05;
    double MonaghanEps = 0.01;
    double ViscosityRefB = 2000.0;
    double ViscosityRefGamma = 7.0;
    int32_t MaxNeighborsPerParticle = 0; // 0 = unlimited; >0 = explicit refusal
    int64_t MaxPairVisits = 0;           // 0 = unlimited
    int64_t MaxSubstepsPerFrame = 4096;
    FVariant Variant;
};

struct FParticle
{
    Vec3 Pos, Vel;
    double MassKg = 0.0;
    double VolumeM3 = 0.0;
    double DensityKgM3 = 0.0;
};
struct FBoundaryParticle
{
    Vec3 Pos, Vel;      // Vel != 0 for moving piston/accelerating container
    double VolumeM3 = 0.0;
};
struct FCallbackAccel
{
    std::function<void(const std::vector<FParticle>&, double TimeS, std::vector<Vec3>& Out)> Fn;
};

struct FNeighborCSR
{
    std::vector<std::uint32_t> Offsets, Ids;
    std::vector<std::uint32_t> BOffsets, BIds;
    int64_t Visits = 0;
    bool bTruncated = false;
};
struct FVerletCache
{
    std::vector<Vec3> RefPos;
    double SkinM = 0.0;
    std::vector<std::uint32_t> PairI, PairJ; // candidate pairs
    int64_t Rebuilds = 0;
    bool Valid = false;
};

struct FLedgerR3
{
    double KineticStartJ = 0.0, KineticEndJ = 0.0;
    double PressureWorkJ = 0.0;        // delta KE identity
    double PressureWorkIndepJ = 0.0;   // sum m * v_mid . dv (independent impulse work)
    double WallWorkJ = 0.0;            // work by moving boundary particles
    double XsphDeltaKEJ = 0.0;
    double ViscousDissipatedJ = 0.0;
    double UnresolvedEnergyJ = 0.0;    // research channel (not converted to heat)
    double MinDensityKgM3 = 1e300, MaxDensityKgM3 = 0.0;
    Vec3 BoundaryImpulseOnBoundaryNs{};
    Vec3 BoundaryTorqueOnBoundaryNm{};
    int64_t Substeps = 0, IterationsP = 0, IterationsV = 0, Retries = 0;
    int64_t PairVisits = 0;
};
struct FStepResult
{
    EStatus Status = EStatus::InvalidInput;
    std::string Reason;
    FLedgerR3 Ledger;
    double RemainingS = 0.0;
};

class FCoreDfsphR3
{
public:
    FParams Params;
    FVariant Variant;
    std::vector<FParticle> Particles;
    std::vector<FBoundaryParticle> Boundary;
    FCallbackAccel ExternalAccel;
    FVerletCache Verlet;

    EStatus Validate(std::string& Why) const;
    EStatus BuildNeighbors(FNeighborCSR& Out, std::vector<Vec3>& OutGradFluid,
                           std::vector<Vec3>& OutGradBoundary) const;
    EStatus StepOuter(double DtOuter, FStepResult& Out, double TimeStartS = 0.0);

    static double CubicW(double R, double H);
    static Vec3 CubicGrad(const Vec3& Diff, double H);
    static double SoundSpeedRef(double Rho, const FParams& P);
    static double Kinetic(const std::vector<FParticle>& Parts);

    // Research helper API exposed for independent CPU fixtures (no production call sites).
    EStatus ComputeDensityAndFactor(const FNeighborCSR& Nb, std::vector<double>& Rho,
                                    std::vector<double>& Factor) const;
    void PressureAccel(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
                       const std::vector<Vec3>& GradBoundary, const std::vector<double>& Pvec,
                       std::vector<Vec3>& Accel) const;
    void Delta(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
               const std::vector<Vec3>& GradBoundary, std::vector<double>& Out) const;
    void AijPj(const FNeighborCSR& Nb, const std::vector<Vec3>& Accel,
               const std::vector<Vec3>& GradBoundary, std::vector<double>& Out) const;
    void Viscosity(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
                   const std::vector<double>& Rho, double Dt, double& DissJ);
    void ApplyPressureVelocity(const std::vector<Vec3>& Accel, const std::vector<double>& Pvec,
                               const FNeighborCSR& Nb, const std::vector<Vec3>& GradBoundary,
                               double Dt, FLedgerR3& Ledger, bool bDivergence);
    void Xsph(const FNeighborCSR& Nb, const std::vector<Vec3>& GradFluid,
              const std::vector<double>& Rho, double& DeltaKEJ);
    bool BuildVerletNeighbors(FNeighborCSR& Out, std::vector<Vec3>& GradFluid,
                              std::vector<Vec3>& GradBoundary);
};
} // namespace WaterDfsphR3
