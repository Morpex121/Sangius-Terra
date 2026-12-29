// AM-NUMERICAL-CORE-NATIVE-1: shared Adaptive Matter numerical utilities.
// Local candidate, pure C++17 (no UObject, no global state, no production call sites).
// SI doubles are the reference; FP32 is a selected per-quantity path; ledgers and
// identities stay FP64. Provenance: SPF-AM-UNIFIED-MATTER-CORE-1 (b9582e2b),
// AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 (7b79c63d), AM-VECTORIZED-PHYSICS-KERNELS-RD-2
// (e8ef8494). See Game/docs/AM-NUMERICAL-CORE-NATIVE-1/SOURCE_MAP.md.
#pragma once

#include <cstddef>
#include <cstdint>

namespace AmNumerical
{
// ---------------------------------------------------------------------------
// Precision policy: per quantity, never a global typedef switch.
// ---------------------------------------------------------------------------
enum class EPrecision : std::uint8_t
{
    FP64 = 0,
    FP32Selected = 1,
    MixedFp32Fp64Residual = 2,
    QuantizedBounded = 3
};

enum class EQuantity : std::uint8_t
{
    Position = 0,
    Velocity,
    Mass,
    Enthalpy,
    Temperature,
    Pressure,
    Density,
    Force,
    EnergyLedger,
    RuneCost,
    Presentation
};

EPrecision RecommendedPrecision(EQuantity Quantity);
bool IsLedgerIdentityQuantity(EQuantity Quantity);

enum class EStatus : std::uint8_t
{
    Ok = 0,
    NonFiniteInput,
    EmptyInput,
    RangeRefused,
    BufferTooSmall,
    AliasUnsupported,
    SimdUnavailable,
    OwnerMismatch,
    StaleRevision,
    EpochMismatch,
    InvalidTransition,
    TxConflict
};

const char* StatusName(EStatus Status);

// ---------------------------------------------------------------------------
// Small geometric type (SI metres).
// ---------------------------------------------------------------------------
struct FVec3d
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;

    FVec3d() = default;
    FVec3d(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}

    FVec3d operator+(const FVec3d& Other) const { return FVec3d(X + Other.X, Y + Other.Y, Z + Other.Z); }
    FVec3d operator-(const FVec3d& Other) const { return FVec3d(X - Other.X, Y - Other.Y, Z - Other.Z); }
    FVec3d operator*(double Scale) const { return FVec3d(X * Scale, Y * Scale, Z * Scale); }
    FVec3d operator/(double Scale) const { return FVec3d(X / Scale, Y / Scale, Z / Scale); }
    FVec3d& operator+=(const FVec3d& Other) { X += Other.X; Y += Other.Y; Z += Other.Z; return *this; }
    FVec3d& operator-=(const FVec3d& Other) { X -= Other.X; Y -= Other.Y; Z -= Other.Z; return *this; }
    double Dot(const FVec3d& Other) const { return X * Other.X + Y * Other.Y + Z * Other.Z; }
    FVec3d Cross(const FVec3d& Other) const
    {
        return FVec3d(Y * Other.Z - Z * Other.Y, Z * Other.X - X * Other.Z, X * Other.Y - Y * Other.X);
    }
    double SizeSquared() const { return Dot(*this); }
};

bool IsFinite(double Value);
bool IsFinite(const FVec3d& Value);

// ---------------------------------------------------------------------------
// Field kernels (AoS contiguous or strided, unaligned pointers, no aliasing
// between Out and any input; alias is refused before any write).
// ---------------------------------------------------------------------------
enum class EFieldOp : std::uint8_t
{
    Add = 0,
    Mul,
    Fma,
    Div,
    Sqrt,
    Poly5,
    Clamp,
    GuardedRsqrt
};

// Returns false when any lane is non-finite/out-of-domain before writing.
bool FieldInputsValid(const double* A, const double* B, const double* C, std::size_t N, EFieldOp Op);
bool FieldInputsValid(const float* A, const float* B, const float* C, std::size_t N, EFieldOp Op);

// Out[i*Stride] = Op(A[i*Stride], B[i*Stride], C[i*Stride]).
// Stride is in elements (>=1). N==0 is Ok. Alias with Out is refused.
EStatus ApplyFieldScalarF64(const double* A, const double* B, const double* C, double* Out,
                            std::size_t N, EFieldOp Op, std::size_t Stride = 1);
EStatus ApplyFieldScalarF32(const float* A, const float* B, const float* C, float* Out,
                            std::size_t N, EFieldOp Op, std::size_t Stride = 1);

// Guarded reciprocal square root. Invalid domains return IEEE-consistent
// NaN/+Inf (never clamped); Newton iterations apply only to finite positive input.
double GuardedRsqrtF64(double Value);
float GuardedRsqrtF32(float Value);
float RsqrtNewtonScalar(float Value, int Iterations);
double ApplyFieldScalarOp(double A, double B, double C, EFieldOp Op);
float ApplyFieldScalarOp(float A, float B, float C, EFieldOp Op);

// ---------------------------------------------------------------------------
// CPU feature detection and dispatch. AVX2 is used only when BOTH the current
// translation unit was compiled with an AVX2 target and the OS/CPU support
// AVX2 + XSAVE YMM state. Scalar fallback is always available.
// ---------------------------------------------------------------------------
struct FCpuFeatures
{
    bool bSSE2 = false;
    bool bOSXSAVE = false;
    bool bAVX = false;
    bool bAVX2 = false;
    bool bXCR0Ymm = false;

    bool Avx2Usable() const { return bAVX && bAVX2 && bOSXSAVE && bXCR0Ymm; }
};

FCpuFeatures DetectCpuFeatures();
bool IsAvx2Compiled();
enum class ESimdBackend : std::uint8_t { Scalar = 0, Avx2 = 1 };

struct FDispatchDecision
{
    ESimdBackend Requested = ESimdBackend::Scalar;
    ESimdBackend Effective = ESimdBackend::Scalar;
    bool bFellBack = false;
    const char* Reason = "";
};

// Pure deterministic decision; no mutable cache.
FDispatchDecision ResolveBackend(ESimdBackend Requested);

// Dispatch wrapper: selects scalar or compiled AVX2 implementation per call.
EStatus ApplyFieldDispatchF32(const float* A, const float* B, const float* C, float* Out,
                              std::size_t N, EFieldOp Op, ESimdBackend Requested,
                              FDispatchDecision* OutDecision = nullptr);

// Isolated AVX2 kernel (compiled only with an AVX2 compiler target; returns
// SimdUnavailable otherwise so the caller must fall back to scalar).
EStatus ApplyFieldAvx2F32(const float* A, const float* B, const float* C, float* Out,
                          std::size_t N, EFieldOp Op);

// ---------------------------------------------------------------------------
// Stable reductions (deterministic fixed order; optional element stride).
// ---------------------------------------------------------------------------
double SumNaive(const double* Values, std::size_t N, std::size_t Stride = 1);
double SumKahan(const double* Values, std::size_t N, std::size_t Stride = 1);
double SumNeumaier(const double* Values, std::size_t N, std::size_t Stride = 1);
double SumPairwise(const double* Values, std::size_t N, std::size_t Stride = 1);
float SumF32Neumaier(const float* Values, std::size_t N, std::size_t Stride = 1);

struct FReductionResult
{
    double Sum = 0.0;
    double Compensation = 0.0;
    bool bFinite = true;
};

FReductionResult WeightedSumNeumaier(const double* Values, const double* Weights, std::size_t N);

// ---------------------------------------------------------------------------
// Field gradient (uniform 3D grid, cell-centred, Nx*Ny*Nz, index = X + Nx*(Y + Ny*Z)).
// Out edges use one-sided first differences; interior uses central differences.
// ---------------------------------------------------------------------------
EStatus Gradient3DF64(const double* Field, std::size_t Nx, std::size_t Ny, std::size_t Nz,
                      double Dx, double Dy, double Dz, FVec3d* OutGrad);

// ---------------------------------------------------------------------------
// Gravity / pair math (Newtonian, SI). Softened central field:
//   a = -Mu * r / (|r|^2 + Softening^2)^(3/2)
// Pair form computes one interaction and applies Newton's third law exactly.
// ---------------------------------------------------------------------------
EStatus CentralFieldAccelF64(const FVec3d* Positions, std::size_t N, double Mu,
                             double SofteningM, FVec3d* OutAccel);

struct FFloatFieldResult
{
    float AccelX = 0.0f;
    float AccelY = 0.0f;
    float AccelZ = 0.0f;
    double RelativeErrorBound = 0.0;
};

// FP32 selected compute path: inputs are local-frame FP64 offsets, arithmetic is
// FP32 with guarded rsqrt + 1 Newton iteration, output is FP32 acceleration and a
// conservative relative error bound (for budget checks against the FP64 reference).
EStatus CentralFieldAccelF32Selected(const double* PosX, const double* PosY, const double* PosZ,
                                     std::size_t N, double Mu, double SofteningM,
                                     FFloatFieldResult* OutAccel);

EStatus PairGravityF64(const FVec3d& PiM, double MassI, const FVec3d& PjM, double MassJ,
                       double G, double SofteningM, FVec3d& OutForceI, FVec3d& OutForceJ);

double TidalDifferentialAccelF64(double Mu, double BodyRadiusM, double DistanceM);

// ---------------------------------------------------------------------------
// FP32 stored + FP64 residual adaptive scalar candidate (hysteresis, single
// owner, epoch/revision transaction; no silent precision downgrade).
// Proposed contract from AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1, not ratified.
// ---------------------------------------------------------------------------
enum class EAdaptiveLevel : std::uint8_t { FP32 = 0, Mixed = 1, FP64 = 2 };

struct FAdaptivePolicy
{
    double Budget = 1.0e-3;        // absolute error budget in quantity units
    double UpgradeFraction = 0.8;
    double CriticalFactor = 100.0;
    double DowngradeFraction = 0.2;
    std::uint32_t QuietHold = 5;
};

struct FAdaptiveScalar
{
    double Stored = 0.0;
    double Residual = 0.0;
    double ErrBound = 0.0;
    EAdaptiveLevel Level = EAdaptiveLevel::FP32;
    std::uint32_t Hold = 0;
    std::uint32_t Revision = 0;
    std::uint64_t Epoch = 0;
    std::uint64_t Owner = 0;

    double Value() const { return Stored + Residual; }
};

EStatus AdaptiveScalarInit(FAdaptiveScalar& S, double Value, std::uint64_t Owner, std::uint64_t Epoch);
EStatus AdaptiveScalarAdd(FAdaptiveScalar& S, double Delta, const FAdaptivePolicy& Policy,
                          std::uint64_t Owner, std::uint64_t Epoch);
EStatus AdaptiveScalarPlanTransition(const FAdaptiveScalar& S, EAdaptiveLevel Target,
                                     const FAdaptivePolicy& Policy, std::uint64_t Owner,
                                     std::uint64_t Epoch, FAdaptiveScalar& OutPlanned);
EStatus AdaptiveScalarCommit(FAdaptiveScalar& S, const FAdaptiveScalar& Planned,
                             std::uint64_t Owner, std::uint64_t Epoch);

// Ledger-like double identity (no adaptive reduction): exact accumulation helper.
FReductionResult LedgerAccumulateAdd(double Current, double Delta);

} // namespace AmNumerical
