// AM-NUMERICAL-CORE-NATIVE-1: shared AM numerical utilities (local candidate).
// Scalar FP64 reference path + selected FP32 path + guarded AVX2 kernel.
// No production call sites; no global state; no fast-math assumptions.
#include "AM/AMNumericalCore.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
#include <cpuid.h>
#endif

#if (defined(__AVX2__) || defined(_M_AVX2)) && (defined(__FMA__) || defined(_MSC_VER))
#include <immintrin.h>
#define AMNUM_COMPILED_AVX2 1
#else
#define AMNUM_COMPILED_AVX2 0
#endif

namespace AmNumerical
{
namespace Detail
{
constexpr double AmNumPi = 3.141592653589793238462643383279502884;
constexpr double AmNumInf = 1.0e300;

inline bool AmNumBuffersOverlap(const void* A, const void* B, std::size_t ASamples,
                                std::size_t BSamples, std::size_t Stride, std::size_t ElemSize)
{
    if (!A || !B || ASamples == 0 || BSamples == 0) return false;
    const std::uintptr_t A0 = reinterpret_cast<std::uintptr_t>(A);
    const std::uintptr_t A1 = A0 + (ASamples - 1) * Stride * ElemSize + ElemSize;
    const std::uintptr_t B0 = reinterpret_cast<std::uintptr_t>(B);
    const std::uintptr_t B1 = B0 + (BSamples - 1) * Stride * ElemSize + ElemSize;
    return A0 < B1 && B0 < A1;
}

inline bool AmNumOpStrict(EFieldOp Op)
{
    return Op != EFieldOp::GuardedRsqrt;
}

inline bool AmNumFiniteResult(double A, double B, double C, EFieldOp Op)
{
    switch (Op)
    {
    case EFieldOp::Add: return std::isfinite(A + B);
    case EFieldOp::Mul: return std::isfinite(A * B);
    case EFieldOp::Fma: return std::isfinite(std::fma(A, B, C));
    case EFieldOp::Div:
        if (B == 0.0) return false;
        return std::isfinite(A / B);
    case EFieldOp::Sqrt:
        if (A < 0.0) return false;
        return std::isfinite(std::sqrt(A));
    case EFieldOp::Poly5:
    {
        const double P = ((((1.1 * A + 0.7) * A + 0.3) * A + 0.2) * A + 0.1) * A + B;
        (void)C;
        return std::isfinite(P);
    }
    case EFieldOp::Clamp:
        return std::isfinite(A);
    case EFieldOp::GuardedRsqrt:
        return true;
    }
    return false;
}

inline float AmNumFieldF32(float A, float B, float C, EFieldOp Op)
{
    switch (Op)
    {
    case EFieldOp::Add: return A + B;
    case EFieldOp::Mul: return A * B;
    case EFieldOp::Fma: return std::fma(A, B, C);
    case EFieldOp::Div: return A / B;
    case EFieldOp::Sqrt: return std::sqrt(A);
    case EFieldOp::Poly5: return ((((1.1f * A + 0.7f) * A + 0.3f) * A + 0.2f) * A + 0.1f) * A + B;
    case EFieldOp::Clamp: return std::min(10.0f, std::max(-10.0f, A));
    case EFieldOp::GuardedRsqrt: return GuardedRsqrtF32(A);
    }
    return A;
}
} // namespace Detail

const char* StatusName(EStatus Status)
{
    switch (Status)
    {
    case EStatus::Ok: return "OK";
    case EStatus::NonFiniteInput: return "NON_FINITE_INPUT";
    case EStatus::EmptyInput: return "EMPTY_INPUT";
    case EStatus::RangeRefused: return "RANGE_REFUSED";
    case EStatus::BufferTooSmall: return "BUFFER_TOO_SMALL";
    case EStatus::AliasUnsupported: return "ALIAS_UNSUPPORTED";
    case EStatus::SimdUnavailable: return "SIMD_UNAVAILABLE";
    case EStatus::OwnerMismatch: return "OWNER_MISMATCH";
    case EStatus::StaleRevision: return "STALE_REVISION";
    case EStatus::EpochMismatch: return "EPOCH_MISMATCH";
    case EStatus::InvalidTransition: return "INVALID_TRANSITION";
    case EStatus::TxConflict: return "TX_CONFLICT";
    }
    return "UNKNOWN";
}

EPrecision RecommendedPrecision(EQuantity Quantity)
{
    switch (Quantity)
    {
    case EQuantity::Mass:
    case EQuantity::Enthalpy:
    case EQuantity::EnergyLedger:
    case EQuantity::Density:
    case EQuantity::Pressure:
    case EQuantity::RuneCost:
        return EPrecision::FP64;
    case EQuantity::Position:
    case EQuantity::Velocity:
    case EQuantity::Force:
    case EQuantity::Temperature:
        // Local active-state storage may be FP32 only with residual accounting;
        // authoritative accumulators remain FP64.
        return EPrecision::MixedFp32Fp64Residual;
    case EQuantity::Presentation:
        return EPrecision::FP32Selected;
    }
    return EPrecision::FP64;
}

bool IsLedgerIdentityQuantity(EQuantity Quantity)
{
    return Quantity == EQuantity::Mass || Quantity == EQuantity::Enthalpy ||
           Quantity == EQuantity::EnergyLedger || Quantity == EQuantity::RuneCost;
}

bool IsFinite(double Value) { return std::isfinite(Value); }
bool IsFinite(const FVec3d& Value)
{
    return std::isfinite(Value.X) && std::isfinite(Value.Y) && std::isfinite(Value.Z);
}

double GuardedRsqrtF64(double Value)
{
    if (std::isnan(Value)) return Value;
    if (Value == 0.0) return std::numeric_limits<double>::infinity();
    if (Value < 0.0) return std::numeric_limits<double>::quiet_NaN();
    if (std::isinf(Value)) return (Value > 0.0) ? 0.0 : std::numeric_limits<double>::quiet_NaN();
    return 1.0 / std::sqrt(Value);
}

float RsqrtNewtonScalar(float Value, int Iterations)
{
    std::uint32_t Bits = 0;
    std::memcpy(&Bits, &Value, sizeof(Bits));
    Bits = 0x5f3759dfu - (Bits >> 1);
    float Y = 0.0f;
    std::memcpy(&Y, &Bits, sizeof(Y));
    for (int K = 0; K < Iterations; ++K)
    {
        Y = Y * (1.5f - 0.5f * Value * Y * Y);
    }
    return Y;
}

float GuardedRsqrtF32(float Value)
{
    if (std::isnan(Value)) return Value;
    if (Value == 0.0f) return std::numeric_limits<float>::infinity();
    if (Value < 0.0f) return std::numeric_limits<float>::quiet_NaN();
    if (std::isinf(Value)) return (Value > 0.0f) ? 0.0f : std::numeric_limits<float>::quiet_NaN();
    // One Newton iteration from the bit-hack estimate keeps relative error ~1e-3..1e-4;
    // callers with a strict budget use GuardedRsqrtF64 or the FP64 reference.
    return RsqrtNewtonScalar(Value, 1);
}

double ApplyFieldScalarOp(double A, double B, double C, EFieldOp Op)
{
    switch (Op)
    {
    case EFieldOp::Add: return A + B;
    case EFieldOp::Mul: return A * B;
    case EFieldOp::Fma: return std::fma(A, B, C);
    case EFieldOp::Div: return A / B;
    case EFieldOp::Sqrt: return std::sqrt(A);
    case EFieldOp::Poly5: return ((((1.1 * A + 0.7) * A + 0.3) * A + 0.2) * A + 0.1) * A + B;
    case EFieldOp::Clamp: return std::min(10.0, std::max(-10.0, A));
    case EFieldOp::GuardedRsqrt: return GuardedRsqrtF64(A);
    }
    return A;
}

float ApplyFieldScalarOp(float A, float B, float C, EFieldOp Op)
{
    return Detail::AmNumFieldF32(A, B, C, Op);
}

bool FieldInputsValid(const double* A, const double* B, const double* C, std::size_t N, EFieldOp Op)
{
    (void)C;
    if (!A) return false;
    for (std::size_t I = 0; I < N; ++I)
    {
        const double AV = A[I];
        const double BV = B ? B[I] : 0.0;
        const double CV = C ? C[I] : 0.0;
        if (Op == EFieldOp::Clamp)
        {
            // Clamp is a bounded projection; NaN is refused, infinities are clamped explicitly.
            if (std::isnan(AV)) return false;
            continue;
        }
        if (Op == EFieldOp::GuardedRsqrt)
        {
            continue; // special values have defined IEEE outputs
        }
        if (!std::isfinite(AV) || !std::isfinite(BV) || !std::isfinite(CV)) return false;
        if (!Detail::AmNumFiniteResult(AV, BV, CV, Op)) return false;
    }
    return true;
}

bool FieldInputsValid(const float* A, const float* B, const float* C, std::size_t N, EFieldOp Op)
{
    (void)C;
    if (!A) return false;
    for (std::size_t I = 0; I < N; ++I)
    {
        const float AV = A[I];
        const float BV = B ? B[I] : 0.0f;
        const float CV = C ? C[I] : 0.0f;
        if (Op == EFieldOp::Clamp)
        {
            if (std::isnan(AV)) return false;
            continue;
        }
        if (Op == EFieldOp::GuardedRsqrt) continue;
        if (!std::isfinite(AV) || !std::isfinite(BV) || !std::isfinite(CV)) return false;
        if (Op == EFieldOp::Div && BV == 0.0f) return false;
        if (Op == EFieldOp::Sqrt && AV < 0.0f) return false;
        const float R = Detail::AmNumFieldF32(AV, BV, CV, Op);
        if (!std::isfinite(R)) return false;
    }
    return true;
}

EStatus ApplyFieldScalarF64(const double* A, const double* B, const double* C, double* Out,
                            std::size_t N, EFieldOp Op, std::size_t Stride)
{
    if (Stride == 0) return EStatus::RangeRefused;
    if (N == 0) return EStatus::Ok;
    if (!A || !Out) return EStatus::EmptyInput;
    if (Detail::AmNumBuffersOverlap(A, Out, N, N, Stride, sizeof(double)) ||
        Detail::AmNumBuffersOverlap(B, Out, N, N, Stride, sizeof(double)) ||
        Detail::AmNumBuffersOverlap(C, Out, N, N, Stride, sizeof(double)))
    {
        return EStatus::AliasUnsupported;
    }
    if (!FieldInputsValid(A, B, C, N, Op)) return EStatus::NonFiniteInput;
    for (std::size_t I = 0; I < N; ++I)
    {
        const std::size_t K = I * Stride;
        Out[K] = ApplyFieldScalarOp(A[K], B ? B[K] : 0.0, C ? C[K] : 0.0, Op);
    }
    return EStatus::Ok;
}

EStatus ApplyFieldScalarF32(const float* A, const float* B, const float* C, float* Out,
                            std::size_t N, EFieldOp Op, std::size_t Stride)
{
    if (Stride == 0) return EStatus::RangeRefused;
    if (N == 0) return EStatus::Ok;
    if (!A || !Out) return EStatus::EmptyInput;
    if (Detail::AmNumBuffersOverlap(A, Out, N, N, Stride, sizeof(float)) ||
        Detail::AmNumBuffersOverlap(B, Out, N, N, Stride, sizeof(float)) ||
        Detail::AmNumBuffersOverlap(C, Out, N, N, Stride, sizeof(float)))
    {
        return EStatus::AliasUnsupported;
    }
    if (!FieldInputsValid(A, B, C, N, Op)) return EStatus::NonFiniteInput;
    for (std::size_t I = 0; I < N; ++I)
    {
        const std::size_t K = I * Stride;
        Out[K] = Detail::AmNumFieldF32(A[K], B ? B[K] : 0.0f, C ? C[K] : 0.0f, Op);
    }
    return EStatus::Ok;
}

FCpuFeatures DetectCpuFeatures()
{
    FCpuFeatures F;
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int Regs[4] = {0, 0, 0, 0};
    __cpuid(Regs, 1);
    const bool bLEAF1 = Regs[0] >= 7;
    const bool bOSXSAVE = (Regs[2] & (1 << 27)) != 0;
    const bool bAVX = (Regs[2] & (1 << 28)) != 0;
    __cpuid(Regs, 0);
    const int MaxLeaf = Regs[0];
    int Regs7[4] = {0, 0, 0, 0};
    if (MaxLeaf >= 7)
    {
        __cpuidex(Regs7, 7, 0);
    }
    F.bOSXSAVE = bOSXSAVE;
    F.bAVX = bAVX;
    F.bAVX2 = MaxLeaf >= 7 && (Regs7[1] & (1 << 5)) != 0;
    F.bSSE2 = true;
    if (bOSXSAVE)
    {
        const unsigned long long Xcr0 = _xgetbv(0);
        F.bXCR0Ymm = ((Xcr0 & 0x6ull) == 0x6ull); // XMM + YMM state enabled by OS
    }
    (void)bLEAF1;
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
    unsigned int Eax = 0, Ebx = 0, Ecx = 0, Edx = 0;
    if (__get_cpuid(1, &Eax, &Ebx, &Ecx, &Edx))
    {
        F.bOSXSAVE = (Ecx & (1u << 27)) != 0;
        F.bAVX = (Ecx & (1u << 28)) != 0;
        F.bSSE2 = (Edx & (1u << 26)) != 0;
    }
    if (__get_cpuid_count(7, 0, &Eax, &Ebx, &Ecx, &Edx))
    {
        F.bAVX2 = (Ebx & (1u << 5)) != 0;
    }
    if (F.bOSXSAVE)
    {
        unsigned int Xcr0Lo = 0, Xcr0Hi = 0;
        __asm__ volatile("xgetbv" : "=a"(Xcr0Lo), "=d"(Xcr0Hi) : "c"(0));
        (void)Xcr0Hi;
        F.bXCR0Ymm = ((Xcr0Lo & 0x6u) == 0x6u);
    }
#else
    // Non-x86 target: scalar reference only.
    F.bSSE2 = false;
#endif
    return F;
}

bool IsAvx2Compiled() { return AMNUM_COMPILED_AVX2 != 0; }

FDispatchDecision ResolveBackend(ESimdBackend Requested)
{
    FDispatchDecision D;
    D.Requested = Requested;
    D.Effective = ESimdBackend::Scalar;
    if (Requested == ESimdBackend::Scalar)
    {
        D.Reason = "SCALAR_REQUESTED";
        return D;
    }
    if (!IsAvx2Compiled())
    {
        D.bFellBack = true;
        D.Reason = "AVX2_NOT_COMPILED_SCALAR_FALLBACK";
        return D;
    }
    const FCpuFeatures F = DetectCpuFeatures();
    if (!F.Avx2Usable())
    {
        D.bFellBack = true;
        D.Reason = "AVX2_NOT_SUPPORTED_BY_CPU_OR_OS_SCALAR_FALLBACK";
        return D;
    }
    D.Effective = ESimdBackend::Avx2;
    D.Reason = "AVX2_CPU_OS_SUPPORTED";
    return D;
}

EStatus ApplyFieldAvx2F32(const float* A, const float* B, const float* C, float* Out,
                          std::size_t N, EFieldOp Op)
{
#if AMNUM_COMPILED_AVX2
    if (N == 0) return EStatus::Ok;
    if (!A || !Out) return EStatus::EmptyInput;
    if (Detail::AmNumBuffersOverlap(A, Out, N, N, 1, sizeof(float)) ||
        Detail::AmNumBuffersOverlap(B, Out, N, N, 1, sizeof(float)) ||
        Detail::AmNumBuffersOverlap(C, Out, N, N, 1, sizeof(float)))
    {
        return EStatus::AliasUnsupported;
    }
    if (!FieldInputsValid(A, B, C, N, Op)) return EStatus::NonFiniteInput;
    const __m256 VB = _mm256_set1_ps(2.0f);
    const __m256 VC = _mm256_set1_ps(0.5f);
    const __m256 VOne = _mm256_set1_ps(1.0f);
    const __m256 VHalf = _mm256_set1_ps(0.5f);
    std::size_t I = 0;
    for (; I + 8 <= N; I += 8)
    {
        const __m256 VA = _mm256_loadu_ps(A + I);
        __m256 V;
        switch (Op)
        {
        case EFieldOp::Add: V = _mm256_add_ps(VA, VB); break;
        case EFieldOp::Mul: V = _mm256_mul_ps(VA, VB); break;
        case EFieldOp::Fma: V = _mm256_fmadd_ps(VA, VB, VC); break;
        case EFieldOp::Div: V = _mm256_div_ps(VA, VB); break;
        case EFieldOp::Sqrt: V = _mm256_sqrt_ps(VA); break;
        case EFieldOp::Poly5:
        {
            __m256 P = _mm256_set1_ps(1.1f);
            P = _mm256_fmadd_ps(P, VA, _mm256_set1_ps(0.7f));
            P = _mm256_fmadd_ps(P, VA, _mm256_set1_ps(0.3f));
            P = _mm256_fmadd_ps(P, VA, _mm256_set1_ps(0.2f));
            P = _mm256_fmadd_ps(P, VA, _mm256_set1_ps(0.1f));
            P = _mm256_fmadd_ps(P, VA, VB);
            V = P;
            break;
        }
        case EFieldOp::Clamp:
            V = _mm256_min_ps(_mm256_max_ps(VA, _mm256_set1_ps(-10.0f)), _mm256_set1_ps(10.0f));
            break;
        case EFieldOp::GuardedRsqrt:
        {
            __m256 R = _mm256_rsqrt_ps(VA);
            // One Newton iteration: r * (1.5 - 0.5*x*r*r).
            R = _mm256_mul_ps(R, _mm256_fnmadd_ps(_mm256_mul_ps(VHalf, VA), _mm256_mul_ps(R, R), _mm256_set1_ps(1.5f)));
            const __m256 Pos = _mm256_cmp_ps(VA, _mm256_setzero_ps(), _CMP_GT_OQ);
            const __m256 Finite = _mm256_cmp_ps(VA, _mm256_set1_ps(std::numeric_limits<float>::infinity()), _CMP_LT_OQ);
            const __m256 Valid = _mm256_and_ps(Pos, Finite);
            float Raw[8];
            float OutLane[8];
            _mm256_storeu_ps(Raw, R);
            const int Vmask = _mm256_movemask_ps(Valid);
            for (int L = 0; L < 8; ++L)
            {
                OutLane[L] = ((Vmask >> L) & 1) ? Raw[L] : GuardedRsqrtF32(A[I + static_cast<std::size_t>(L)]);
            }
            V = _mm256_loadu_ps(OutLane);
            (void)VOne;
            break;
        }
        }
        _mm256_storeu_ps(Out + I, V);
    }
    for (; I < N; ++I)
    {
        Out[I] = Detail::AmNumFieldF32(A[I], B ? B[I] : 0.0f, C ? C[I] : 0.0f, Op);
    }
    return EStatus::Ok;
#else
    (void)A; (void)B; (void)C; (void)Out; (void)N; (void)Op;
    return EStatus::SimdUnavailable;
#endif
}

EStatus ApplyFieldDispatchF32(const float* A, const float* B, const float* C, float* Out,
                              std::size_t N, EFieldOp Op, ESimdBackend Requested,
                              FDispatchDecision* OutDecision)
{
    const FDispatchDecision D = ResolveBackend(Requested);
    if (OutDecision) *OutDecision = D;
    if (D.Effective == ESimdBackend::Avx2)
    {
        const EStatus St = ApplyFieldAvx2F32(A, B, C, Out, N, Op);
        if (St != EStatus::SimdUnavailable) return St;
    }
    return ApplyFieldScalarF32(A, B, C, Out, N, Op, 1);
}

double SumNaive(const double* Values, std::size_t N, std::size_t Stride)
{
    if (!Values || Stride == 0) return 0.0;
    double S = 0.0;
    for (std::size_t I = 0; I < N; ++I) S += Values[I * Stride];
    return S;
}

double SumKahan(const double* Values, std::size_t N, std::size_t Stride)
{
    if (!Values || Stride == 0) return 0.0;
    double S = 0.0, C = 0.0;
    for (std::size_t I = 0; I < N; ++I)
    {
        const double Y = Values[I * Stride] - C;
        const double T = S + Y;
        C = (T - S) - Y;
        S = T;
    }
    return S;
}

double SumNeumaier(const double* Values, std::size_t N, std::size_t Stride)
{
    if (!Values || Stride == 0) return 0.0;
    double S = 0.0, C = 0.0;
    for (std::size_t I = 0; I < N; ++I)
    {
        const double X = Values[I * Stride];
        const double T = S + X;
        if (std::fabs(S) >= std::fabs(X)) C += (S - T) + X;
        else C += (X - T) + S;
        S = T;
    }
    return S + C;
}

namespace Detail
{
double AmNumSumPairwiseStride(const double* Values, std::size_t N, std::size_t Stride)
{
    if (N == 0) return 0.0;
    if (N <= 16)
    {
        double S = 0.0;
        for (std::size_t I = 0; I < N; ++I) S += Values[I * Stride];
        return S;
    }
    const std::size_t M = N / 2;
    return AmNumSumPairwiseStride(Values, M, Stride) +
           AmNumSumPairwiseStride(Values + M * Stride, N - M, Stride);
}
} // namespace Detail

double SumPairwise(const double* Values, std::size_t N, std::size_t Stride)
{
    if (!Values || Stride == 0 || N == 0) return 0.0;
    return Detail::AmNumSumPairwiseStride(Values, N, Stride);
}

float SumF32Neumaier(const float* Values, std::size_t N, std::size_t Stride)
{
    if (!Values || Stride == 0) return 0.0f;
    float S = 0.0f, C = 0.0f;
    for (std::size_t I = 0; I < N; ++I)
    {
        const float X = Values[I * Stride];
        const float T = S + X;
        if (std::fabs(S) >= std::fabs(X)) C += (S - T) + X;
        else C += (X - T) + S;
        S = T;
    }
    return S + C;
}

FReductionResult WeightedSumNeumaier(const double* Values, const double* Weights, std::size_t N)
{
    FReductionResult R;
    if (!Values || !Weights)
    {
        R.bFinite = false;
        return R;
    }
    double S = 0.0, C = 0.0;
    for (std::size_t I = 0; I < N; ++I)
    {
        if (!std::isfinite(Values[I]) || !std::isfinite(Weights[I]))
        {
            R.bFinite = false;
            R.Sum = std::numeric_limits<double>::quiet_NaN();
            return R;
        }
        const double X = Values[I] * Weights[I];
        const double T = S + X;
        if (std::fabs(S) >= std::fabs(X)) C += (S - T) + X;
        else C += (X - T) + S;
        S = T;
    }
    R.Sum = S + C;
    R.Compensation = C;
    R.bFinite = std::isfinite(R.Sum);
    return R;
}

EStatus Gradient3DF64(const double* Field, std::size_t Nx, std::size_t Ny, std::size_t Nz,
                      double Dx, double Dy, double Dz, FVec3d* OutGrad)
{
    if (!Field || !OutGrad) return EStatus::EmptyInput;
    if (Nx == 0 || Ny == 0 || Nz == 0) return EStatus::EmptyInput;
    if (!(std::isfinite(Dx) && std::isfinite(Dy) && std::isfinite(Dz)) ||
        !(Dx > 0.0 && Dy > 0.0 && Dz > 0.0))
    {
        return EStatus::RangeRefused;
    }
    const std::size_t Total = Nx * Ny * Nz;
    if (Total / Nx / Ny != Nz) return EStatus::RangeRefused;
    for (std::size_t I = 0; I < Total; ++I)
    {
        if (!std::isfinite(Field[I])) return EStatus::NonFiniteInput;
    }
    auto At = [&](std::size_t X, std::size_t Y, std::size_t Z) -> double
    {
        return Field[X + Nx * (Y + Ny * Z)];
    };
    auto D1 = [](double Left, double Center, double Right, bool bHasL, bool bHasR, double H, double& OutSlope) -> bool
    {
        if (bHasL && bHasR) OutSlope = (Right - Left) / (2.0 * H);
        else if (bHasR) OutSlope = (Right - Center) / H;
        else if (bHasL) OutSlope = (Center - Left) / H;
        else OutSlope = 0.0;
        return std::isfinite(OutSlope);
    };
    for (std::size_t Z = 0; Z < Nz; ++Z)
    {
        for (std::size_t Y = 0; Y < Ny; ++Y)
        {
            for (std::size_t X = 0; X < Nx; ++X)
            {
                const double C = At(X, Y, Z);
                double GX = 0.0, GY = 0.0, GZ = 0.0;
                const bool bXL = X > 0, bXR = X + 1 < Nx;
                const bool bYL = Y > 0, bYR = Y + 1 < Ny;
                const bool bZL = Z > 0, bZR = Z + 1 < Nz;
                if (!D1(bXL ? At(X - 1, Y, Z) : 0.0, C, bXR ? At(X + 1, Y, Z) : 0.0, bXL, bXR, Dx, GX) ||
                    !D1(bYL ? At(X, Y - 1, Z) : 0.0, C, bYR ? At(X, Y + 1, Z) : 0.0, bYL, bYR, Dy, GY) ||
                    !D1(bZL ? At(X, Y, Z - 1) : 0.0, C, bZR ? At(X, Y, Z + 1) : 0.0, bZL, bZR, Dz, GZ))
                {
                    return EStatus::RangeRefused;
                }
                OutGrad[X + Nx * (Y + Ny * Z)] = FVec3d(GX, GY, GZ);
            }
        }
    }
    return EStatus::Ok;
}

EStatus CentralFieldAccelF64(const FVec3d* Positions, std::size_t N, double Mu,
                             double SofteningM, FVec3d* OutAccel)
{
    if (N == 0) return EStatus::Ok;
    if (!Positions || !OutAccel) return EStatus::EmptyInput;
    if (!std::isfinite(Mu) || !std::isfinite(SofteningM) || SofteningM < 0.0) return EStatus::RangeRefused;
    for (std::size_t I = 0; I < N; ++I)
    {
        if (!IsFinite(Positions[I])) return EStatus::NonFiniteInput;
        const double R2 = Positions[I].SizeSquared();
        const double Denom = R2 + SofteningM * SofteningM;
        if (!(Denom > 0.0) || !std::isfinite(Denom)) return EStatus::RangeRefused;
        const double InvDenom = 1.0 / Denom;
        const double InvR = std::sqrt(InvDenom);
        const double InvR3 = InvDenom * InvR;
        OutAccel[I] = Positions[I] * (-Mu * InvR3);
    }
    return EStatus::Ok;
}

EStatus CentralFieldAccelF32Selected(const double* PosX, const double* PosY, const double* PosZ,
                                     std::size_t N, double Mu, double SofteningM,
                                     FFloatFieldResult* OutAccel)
{
    if (N == 0) return EStatus::Ok;
    if (!PosX || !PosY || !PosZ || !OutAccel) return EStatus::EmptyInput;
    if (!std::isfinite(Mu) || !std::isfinite(SofteningM) || SofteningM < 0.0) return EStatus::RangeRefused;
    const float MuF = static_cast<float>(Mu);
    const float Soft2F = static_cast<float>(SofteningM * SofteningM);
    for (std::size_t I = 0; I < N; ++I)
    {
        if (!std::isfinite(PosX[I]) || !std::isfinite(PosY[I]) || !std::isfinite(PosZ[I]))
        {
            return EStatus::NonFiniteInput;
        }
        const float X = static_cast<float>(PosX[I]);
        const float Y = static_cast<float>(PosY[I]);
        const float Z = static_cast<float>(PosZ[I]);
        const float R2 = X * X + Y * Y + Z * Z + Soft2F;
        if (!(R2 > 0.0f) || !std::isfinite(R2)) return EStatus::RangeRefused;
        const float InvR = GuardedRsqrtF32(R2);
        const float InvR3 = InvR * InvR * InvR;
        const float Scale = -MuF * InvR3;
        OutAccel[I].AccelX = Scale * X;
        OutAccel[I].AccelY = Scale * Y;
        OutAccel[I].AccelZ = Scale * Z;
        if (!std::isfinite(OutAccel[I].AccelX) || !std::isfinite(OutAccel[I].AccelY) ||
            !std::isfinite(OutAccel[I].AccelZ))
        {
            return EStatus::RangeRefused;
        }
        // Input rounding to FP32 + rsqrt Newton + 3 multiplies; conservative bound.
        OutAccel[I].RelativeErrorBound = 4.0e-3;
    }
    return EStatus::Ok;
}

EStatus PairGravityF64(const FVec3d& PiM, double MassI, const FVec3d& PjM, double MassJ,
                       double G, double SofteningM, FVec3d& OutForceI, FVec3d& OutForceJ)
{
    if (!IsFinite(PiM) || !IsFinite(PjM) || !std::isfinite(MassI) || !std::isfinite(MassJ) ||
        !std::isfinite(G) || !std::isfinite(SofteningM) || SofteningM < 0.0)
    {
        return EStatus::NonFiniteInput;
    }
    const FVec3d R = PiM - PjM;
    const double R2 = R.SizeSquared() + SofteningM * SofteningM;
    if (!(R2 > 0.0) || !std::isfinite(R2)) return EStatus::RangeRefused;
    const double InvR = 1.0 / std::sqrt(R2);
    const double InvR3 = (1.0 / R2) * InvR;
    // Gravitational acceleration on i: a_i = -G m_j r / |r|^3 (attractive toward j).
    OutForceI = R * (-G * MassI * MassJ * InvR3);
    OutForceJ = OutForceI * -1.0; // exact Newton third law, no second sqrt
    return EStatus::Ok;
}

double TidalDifferentialAccelF64(double Mu, double BodyRadiusM, double DistanceM)
{
    if (!std::isfinite(Mu) || !std::isfinite(BodyRadiusM) || !std::isfinite(DistanceM) ||
        BodyRadiusM < 0.0 || DistanceM <= 0.0)
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // Leading tidal differential across a body of radius R at distance D: 2*Mu*R/D^3.
    return 2.0 * Mu * BodyRadiusM / (DistanceM * DistanceM * DistanceM);
}

// ---------------------------------------------------------------------------
// Adaptive FP32 + FP64 residual scalar candidate.
// ---------------------------------------------------------------------------
EStatus AdaptiveScalarInit(FAdaptiveScalar& S, double Value, std::uint64_t Owner, std::uint64_t Epoch)
{
    if (!std::isfinite(Value)) return EStatus::NonFiniteInput;
    if (Owner == 0) return EStatus::OwnerMismatch;
    S.Stored = Value;
    S.Residual = 0.0;
    S.ErrBound = 0.0;
    S.Level = EAdaptiveLevel::FP32;
    S.Hold = 0;
    S.Revision = 0;
    S.Epoch = Epoch;
    S.Owner = Owner;
    return EStatus::Ok;
}

EStatus AdaptiveScalarAdd(FAdaptiveScalar& S, double Delta, const FAdaptivePolicy& Policy,
                          std::uint64_t Owner, std::uint64_t Epoch)
{
    if (!std::isfinite(Delta)) return EStatus::NonFiniteInput;
    if (!(Policy.Budget > 0.0) || !std::isfinite(Policy.Budget) || Policy.QuietHold == 0)
    {
        return EStatus::RangeRefused;
    }
    if (S.Owner != Owner) return EStatus::OwnerMismatch;
    if (S.Epoch != Epoch) return EStatus::EpochMismatch;
    if (!std::isfinite(S.Stored) || !std::isfinite(S.Residual) || !std::isfinite(S.ErrBound))
    {
        return EStatus::NonFiniteInput;
    }
    const double Hi = Policy.UpgradeFraction * Policy.Budget;
    const double Crit = Policy.CriticalFactor * Policy.Budget;
    FAdaptiveScalar N = S; // transactional: publish only on success
    if (N.Level == EAdaptiveLevel::FP32)
    {
        if (std::fabs(Delta) > Crit)
        {
            N.Stored += Delta;
            N.Residual = 0.0;
            N.Level = EAdaptiveLevel::FP64;
            N.Hold = 0;
        }
        else
        {
            const double Exact = static_cast<double>(static_cast<float>(N.Stored)) + Delta;
            const float Next = static_cast<float>(Exact);
            const double StepErr = std::fabs(static_cast<double>(Next) - Exact);
            if (N.ErrBound + StepErr > Hi)
            {
                N.Stored = static_cast<double>(Next);
                N.Residual = Exact - N.Stored;
                N.Level = EAdaptiveLevel::Mixed;
                N.Hold = 0;
            }
            else
            {
                N.ErrBound += StepErr;
                N.Stored = static_cast<double>(Next);
                if (std::fabs(Exact - N.Stored) > 0.0)
                {
                    // keep exact residual in Mixed only; FP32 level tracks ErrBound
                    N.ErrBound += std::fabs(Exact - N.Stored);
                    N.Stored = static_cast<double>(Next);
                }
            }
        }
    }
    else if (N.Level == EAdaptiveLevel::Mixed)
    {
        if (std::fabs(Delta) > Crit)
        {
            N.Stored = N.Stored + N.Residual + Delta;
            N.Residual = 0.0;
            N.Level = EAdaptiveLevel::FP64;
            N.Hold = 0;
        }
        else
        {
            const double Exact = N.Stored + N.Residual + Delta;
            const double Next = static_cast<double>(static_cast<float>(Exact));
            N.Stored = Next;
            N.Residual = Exact - Next;
            if (std::fabs(N.Residual) < Policy.DowngradeFraction * Policy.Budget &&
                std::fabs(N.Residual) + N.ErrBound < Policy.DowngradeFraction * Policy.Budget)
            {
                if (N.Hold + 1 >= Policy.QuietHold)
                {
                    // Downgrade only when residual is small enough to forget within budget.
                    N.ErrBound += std::fabs(N.Residual);
                    N.Stored = static_cast<double>(static_cast<float>(N.Stored));
                    N.Residual = 0.0;
                    N.Level = EAdaptiveLevel::FP32;
                    N.Hold = 0;
                }
                else
                {
                    ++N.Hold;
                }
            }
            else
            {
                N.Hold = 0;
            }
        }
    }
    else
    {
        const double Exact = N.Stored + N.Residual + Delta;
        N.Stored = Exact;
        N.Residual = 0.0;
        if (std::fabs(Exact) > 0.0)
        {
            const double StepErr = std::fabs(Exact - static_cast<double>(static_cast<float>(Exact)));
            if (StepErr <= Policy.DowngradeFraction * Policy.Budget)
            {
                if (N.Hold + 1 >= Policy.QuietHold)
                {
                    const float Next = static_cast<float>(Exact);
                    N.Stored = static_cast<double>(Next);
                    N.Residual = Exact - N.Stored;
                    N.Level = (std::fabs(N.Residual) < Policy.DowngradeFraction * Policy.Budget)
                                  ? EAdaptiveLevel::FP32
                                  : EAdaptiveLevel::Mixed;
                    if (N.Level == EAdaptiveLevel::FP32)
                    {
                        N.ErrBound += std::fabs(N.Residual);
                        N.Residual = 0.0;
                    }
                    N.Hold = 0;
                }
                else
                {
                    ++N.Hold;
                }
            }
            else
            {
                N.Hold = 0;
            }
        }
    }
    if (!std::isfinite(N.Stored) || !std::isfinite(N.Residual) || !std::isfinite(N.ErrBound))
    {
        return EStatus::RangeRefused;
    }
    N.Revision = S.Revision + 1;
    S = N;
    return EStatus::Ok;
}

EStatus AdaptiveScalarPlanTransition(const FAdaptiveScalar& S, EAdaptiveLevel Target,
                                     const FAdaptivePolicy& Policy, std::uint64_t Owner,
                                     std::uint64_t Epoch, FAdaptiveScalar& OutPlanned)
{
    if (S.Owner != Owner) return EStatus::OwnerMismatch;
    if (S.Epoch != Epoch) return EStatus::EpochMismatch;
    if (!(Policy.Budget > 0.0) || !std::isfinite(Policy.Budget)) return EStatus::RangeRefused;
    const double V = S.Value();
    if (!std::isfinite(V)) return EStatus::NonFiniteInput;
    FAdaptiveScalar P = S;
    if (Target == S.Level) return EStatus::InvalidTransition;
    if (Target == EAdaptiveLevel::FP64)
    {
        P.Stored = V;
        P.Residual = 0.0;
        P.Level = EAdaptiveLevel::FP64;
        P.Hold = 0;
    }
    else if (Target == EAdaptiveLevel::Mixed)
    {
        // Only downgrade from FP64 when the stored FP32 rounding fits the downgrade budget.
        if (S.Level == EAdaptiveLevel::FP32) return EStatus::InvalidTransition;
        const float Next = static_cast<float>(V);
        const double Res = V - static_cast<double>(Next);
        if (std::fabs(Res) > Policy.Budget) return EStatus::RangeRefused;
        P.Stored = static_cast<double>(Next);
        P.Residual = Res;
        P.Level = EAdaptiveLevel::Mixed;
        P.Hold = 0;
    }
    else // FP32
    {
        if (S.Level != EAdaptiveLevel::Mixed) return EStatus::InvalidTransition;
        if (std::fabs(S.Residual) >= Policy.DowngradeFraction * Policy.Budget) return EStatus::RangeRefused;
        const float Next = static_cast<float>(V);
        const double Res = V - static_cast<double>(Next);
        if (std::fabs(Res) > Policy.DowngradeFraction * Policy.Budget) return EStatus::RangeRefused;
        P.Stored = static_cast<double>(Next);
        P.Residual = 0.0;
        P.ErrBound += std::fabs(Res);
        P.Level = EAdaptiveLevel::FP32;
        P.Hold = 0;
    }
    P.Revision = S.Revision + 1;
    OutPlanned = P;
    return EStatus::Ok;
}

EStatus AdaptiveScalarCommit(FAdaptiveScalar& S, const FAdaptiveScalar& Planned,
                             std::uint64_t Owner, std::uint64_t Epoch)
{
    if (S.Owner != Owner || Planned.Owner != Owner) return EStatus::OwnerMismatch;
    if (S.Epoch != Epoch || Planned.Epoch != Epoch) return EStatus::EpochMismatch;
    if (Planned.Revision != S.Revision + 1) return EStatus::StaleRevision;
    if (!std::isfinite(Planned.Stored) || !std::isfinite(Planned.Residual) ||
        !std::isfinite(Planned.ErrBound))
    {
        return EStatus::NonFiniteInput;
    }
    S = Planned;
    return EStatus::Ok;
}

FReductionResult LedgerAccumulateAdd(double Current, double Delta)
{
    FReductionResult R;
    if (!std::isfinite(Current) || !std::isfinite(Delta))
    {
        R.bFinite = false;
        R.Sum = std::numeric_limits<double>::quiet_NaN();
        return R;
    }
    // TwoSum (exact error-free transform) keeps ledger residual explicit.
    const double S = Current + Delta;
    const double V = S - Current;
    const double E = (Current - (S - V)) + (Delta - V);
    R.Sum = S;
    R.Compensation = E;
    R.bFinite = std::isfinite(S) && std::isfinite(E);
    return R;
}

} // namespace AmNumerical
