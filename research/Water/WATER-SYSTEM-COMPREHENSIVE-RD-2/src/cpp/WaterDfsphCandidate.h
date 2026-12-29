// WATER-SYSTEM-COMPREHENSIVE-RD-2 — experimental DFSPH C++ candidate.
// STATUS: NATIVE_SOURCE_UNVERIFIED (never compiled in RD-2; pure C++17, no UE headers).
// NOT linked into production; no call site exists.
//
// Algorithm provenance (clean-room port of published equations):
//   SPlisHSPlasH (MIT) SHA 043c373094728d599f4b3999a043fe6520bae662,
//   SPlisHSPlasH/Pressure/DFSPH/TimeStepDFSPH.cpp:
//     computeDFSPHFactor, computeDensityAdv, computeDensityChange,
//     computePressureAccel, compute_aij_pj, pressureSolve, divergenceSolve.
//   Bender & Koschier 2015/2017 (DFSPH), Akinci et al. 2012 (boundary volume),
//   Monaghan 1992 (artificial viscosity).
// License notice: see LICENSE_NOTICES.md (MIT attribution retained).
//
// Units: SI metres, kilograms, seconds, Pa.
// Boundary model in this candidate: static boundary particle lattice + regular
// V_b = h^3 specialization (validated in CPU lab: lattice density rho0 at walls).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace WaterDfsph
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
    double Dot(const Vec3& O) const { return x * O.x + y * O.y + z * O.z; }
    double Len2() const { return Dot(*this); }
    double Len() const { return std::sqrt(Len2()); }
};

enum class EStatus : std::uint8_t
{
    Ok = 0,
    InvalidInput,
    NonFinite,
    DensityOutOfDomain,
    CflWorkExhausted,
    NeighborCapacity,
    IterationBudget
};
const char* StatusName(EStatus S);

struct FParams
{
    double Rho0KgM3 = 1000.0;
    double SmoothingH = 0.02;       // cubic B-spline h; support = 2h
    double DtOuter = 1.0 / 60.0;    // outer frame window
    double MaxSubstepDt = 0.005;    // SPlisHSPlasH default max timestep
    double CflFactor = 0.5;         // SPlisHSPlasH default CFL factor
    int32_t MinIterations = 2;
    int32_t MaxIterations = 100;
    int32_t MaxIterationsV = 100;
    double MaxDensityErrorPct = 0.01;
    double MaxDivergenceErrorPct = 0.1;
    bool bUseDivergenceSolver = true;
    Vec3 Gravity{0.0, 0.0, -9.81};
    double MonaghanAlpha = 0.05;
    double MonaghanEps = 0.01;
    double BoundaryPressureFactor = 1.0; // 1.0 = literal SPlisHSPlasH Akinci boundary term
    double ViscosityRefB = 2000.0;       // only for Monaghan c(rho) scaling (lab matches AM)
    double ViscosityRefGamma = 7.0;
    std::int64_t MaxPairVisits = 0;      // 0 = unlimited
    int32_t MaxNeighborsPerParticle = 0; // 0 = unlimited (explicit refusal if >0 and exceeded)
};

struct FParticle
{
    Vec3 Pos;
    Vec3 Vel;
    double MassKg = 0.0;
    double VolumeM3 = 0.0;   // h^3 (regular lattice) or mass/rho0
    double DensityKgM3 = 0.0;
};

struct FBoundaryParticle
{
    Vec3 Pos;
    double VolumeM3 = 0.0;
};

struct FNeighborCSR
{
    std::vector<std::uint32_t> Offsets; // N+1
    std::vector<std::uint32_t> Ids;     // fluid neighbours (exclude self)
    std::vector<std::uint32_t> BOffsets; // N+1
    std::vector<std::uint32_t> BIds;     // boundary neighbour indices
    std::int64_t Visits = 0;
    bool bTruncated = false;
};

struct FLedger
{
    double KineticStartJ = 0.0, KineticEndJ = 0.0;
    double PressureWorkJ = 0.0;      // work done by pressure impulses (W_pressure)
    double ViscousDissipatedJ = 0.0;
    double MaxDensityKgM3 = 0.0, MinDensityKgM3 = 1e300;
    Vec3 BoundaryImpulseNs{};
    std::int64_t Substeps = 0;
    std::int64_t TotalDensityIterations = 0;
    std::int64_t TotalDivergenceIterations = 0;
};

struct FStepResult
{
    EStatus Status = EStatus::InvalidInput;
    std::string Reason;
    FLedger Ledger;
    double RemainingS = 0.0;
    double MaxRatioAcoustic = 0.0;
    double MaxRatioAdvective = 0.0;
};

class FCoreDfsph
{
public:
    FParams Params;
    std::vector<FParticle> Particles;
    std::vector<FBoundaryParticle> Boundary;

    EStatus Validate(std::string& Why) const;
    EStatus BuildDensity();                         // rho from current positions
    EStatus BuildNeighbors(FNeighborCSR& Out) const;
    EStatus Step(double DtOuter, FStepResult& Out); // adaptive substepped DFSPH

    // Lab-validated math (also mirrored in scripts/rd2_lab.py):
    static double CubicWSI(double R, double H);
    static Vec3 CubicGradSI(const Vec3& Diff, double H);
    static double SoundSpeedTaitRef(double Rho, const FParams& P);
    static double KineticEnergyJ(const std::vector<FParticle>& Parts);
    static double GravityPotentialJ(const std::vector<FParticle>& Parts, const Vec3& G);

private:
    EStatus ComputeDensityAndFactors(const FNeighborCSR& Nb,
                                     std::vector<double>& Rho,
                                     std::vector<double>& Factor);
    EStatus ComputePressureAccel(const FNeighborCSR& Nb,
                                 const std::vector<Vec3>& GradFluid,
                                 const std::vector<Vec3>& GradBoundary,
                                 const std::vector<double>& Rho,
                                 const std::vector<double>& Pvec,
                                 std::vector<Vec3>& Accel) const;
    void ComputeDelta(const FNeighborCSR& Nb,
                      const std::vector<Vec3>& GradFluid,
                      const std::vector<Vec3>& GradBoundary,
                      std::vector<double>& OutDelta) const;
    void ComputeAijPj(const FNeighborCSR& Nb,
                      const std::vector<Vec3>& GradFluid,
                      const std::vector<Vec3>& GradBoundary,
                      const std::vector<Vec3>& Accel,
                      std::vector<double>& OutAijPj) const;
    void NeighborCounts(const FNeighborCSR& Nb, std::vector<int32_t>& Out) const;
    void ApplyViscosity(const FNeighborCSR& Nb,
                        const std::vector<Vec3>& GradFluid,
                        const std::vector<double>& Rho,
                        double Dt,
                        double& InOutDissipatedJ);
};
} // namespace WaterDfsph
