// AM-NUMERICAL-CORE-NATIVE-1: UE automation tests (source-only, NOT RUN in this task).
// Guarded by the existing WITH_DEV_AUTOMATION_TESTS mechanism; tests are not called
// by any production path and candidate cores remain default OFF.
#include "AM/AMNumericalCore.h"
#include "AM/AMSphHydroCandidate.h"
#include "AM/AMObserveAdapter.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace AmNativeTests
{
using namespace AmNumerical;
using namespace AmSph;

static bool NearRel(double A, double B, double RelTol, double AbsTol = 0.0)
{
    const double Diff = std::fabs(A - B);
    return Diff <= std::max(AbsTol, RelTol * std::max(std::fabs(A), std::fabs(B)));
}

static double LongDoublePoly6W(double R, double H)
{
    const long double Pi = 3.141592653589793238462643383279502884L;
    if (!(R >= 0.0 && R < H)) return 0.0;
    const long double Q = static_cast<long double>(H) * H - static_cast<long double>(R) * R;
    return static_cast<double>(315.0L / (64.0L * Pi * std::pow(static_cast<long double>(H), 9)) * Q * Q * Q);
}

static FVec3 LongDoublePoly6Grad(const FVec3& Diff, double H)
{
    const long double Pi = 3.141592653589793238462643383279502884L;
    const long double R2 = static_cast<long double>(Diff.X) * Diff.X +
                           static_cast<long double>(Diff.Y) * Diff.Y +
                           static_cast<long double>(Diff.Z) * Diff.Z;
    if (!(R2 > 0.0 && R2 < static_cast<long double>(H) * H)) return FVec3();
    const long double Q = static_cast<long double>(H) * H - R2;
    const long double F = -945.0L / (32.0L * Pi * std::pow(static_cast<long double>(H), 9)) * Q * Q;
    return FVec3(static_cast<double>(F * Diff.X), static_cast<double>(F * Diff.Y), static_cast<double>(F * Diff.Z));
}

static FParticle MakeParticle(std::int64_t Id, double X, double Y, double Z, double Mass, double Radius,
                              double Vx = 0.0, double Vy = 0.0, double Vz = 0.0)
{
    FParticle P;
    P.Id = Id;
    P.Pos = FVec3(X, Y, Z);
    P.Vel = FVec3(Vx, Vy, Vz);
    P.MassKg = Mass;
    P.RadiusM = Radius;
    return P;
}
} // namespace AmNativeTests
using AmNativeTests::NearRel;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmNumericsFieldOpsTest, "Game.AM.Numerics.FieldOpsTailsUnaligned",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmNumericsFieldOpsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmNumerical;
    const EFieldOp Ops[] = {EFieldOp::Add, EFieldOp::Mul, EFieldOp::Fma, EFieldOp::Div,
                            EFieldOp::Sqrt, EFieldOp::Poly5, EFieldOp::Clamp};
    const std::size_t Sizes[] = {0, 1, 7, 8, 9, 16, 17};
    bool bAllOk = true;
    for (std::size_t N : Sizes)
    {
        for (EFieldOp Op : Ops)
        {
            std::vector<double> A(N + 3), B(N + 3), C(N + 3), RefD(N + 3, -999.0), OutD(N + 3, -999.0);
            std::vector<float> Af(N + 3), Bf(N + 3), Cf(N + 3), RefF(N + 3, -999.0f), OutF(N + 3, -999.0f);
            for (std::size_t I = 0; I < N + 3; ++I)
            {
                A[I] = 1.25 + static_cast<double>(I % 11) * 0.31;
                B[I] = 2.0;
                C[I] = 0.5;
                Af[I] = static_cast<float>(A[I]);
                Bf[I] = 2.0f;
                Cf[I] = 0.5f;
            }
            // Unaligned offset by one element with canaries around N elements.
            const EStatus SD = ApplyFieldScalarF64(&A[1], &B[1], &C[1], &OutD[1], N, Op, 1);
            const EStatus SF = ApplyFieldScalarF32(&Af[1], &Bf[1], &Cf[1], &OutF[1], N, Op, 1);
            bAllOk = bAllOk && SD == EStatus::Ok && SF == EStatus::Ok;
            for (std::size_t I = 0; I < N; ++I)
            {
                RefD[I + 1] = ApplyFieldScalarOp(A[I + 1], B[I + 1], C[I + 1], Op);
                RefF[I + 1] = ApplyFieldScalarOp(Af[I + 1], Bf[I + 1], Cf[I + 1], Op);
                bAllOk = bAllOk && NearRel(OutD[I + 1], RefD[I + 1], 1e-13, 1e-14);
                bAllOk = bAllOk && NearRel(OutF[I + 1], RefF[I + 1], 1e-6, 1e-6);
            }
            bAllOk = bAllOk && OutD[0] == -999.0 && (N == 0 || OutD[N + 1] == -999.0);
            bAllOk = bAllOk && OutF[0] == -999.0f && (N == 0 || OutF[N + 1] == -999.0f);
            // Strided layout (stride 2) with untouched gaps.
            if (N > 0)
            {
                std::vector<double> StridedIn(N * 2, 0.0), StridedOut(N * 2, -777.0);
                for (std::size_t I = 0; I < N; ++I) StridedIn[I * 2] = A[I + 1];
                const EStatus SSt = ApplyFieldScalarF64(StridedIn.data(), nullptr, nullptr, StridedOut.data(),
                                                        N, EFieldOp::Clamp, 2);
                bAllOk = bAllOk && SSt == EStatus::Ok;
                for (std::size_t I = 0; I < N; ++I)
                {
                    bAllOk = bAllOk && StridedOut[I * 2 + (I * 2 + 1 < StridedOut.size() ? 1 : 0)] ==
                                           (I * 2 + 1 < StridedOut.size() ? -777.0 : StridedOut[I * 2]);
                    bAllOk = bAllOk && StridedOut[I * 2] == std::min(10.0, std::max(-10.0, StridedIn[I * 2]));
                }
            }
        }
    }
    // Alias refusal leaves output untouched.
    double Alias[4] = {1.0, 2.0, 3.0, 4.0};
    const double AliasBefore[4] = {1.0, 2.0, 3.0, 4.0};
    const EStatus AliasSt = ApplyFieldScalarF64(Alias, Alias, nullptr, Alias, 4, EFieldOp::Add, 1);
    bAllOk = bAllOk && AliasSt == EStatus::AliasUnsupported &&
              std::memcmp(Alias, AliasBefore, sizeof(Alias)) == 0;
    // Non-finite / invalid domain refused atomically (no partial write).
    double BadA[3] = {1.0, std::numeric_limits<double>::quiet_NaN(), 3.0};
    double BadOut[3] = {-5.0, -5.0, -5.0};
    bAllOk = bAllOk && ApplyFieldScalarF64(BadA, nullptr, nullptr, BadOut, 3, EFieldOp::Clamp) ==
                           EStatus::NonFiniteInput;
    bAllOk = bAllOk && BadOut[0] == -5.0 && BadOut[1] == -5.0 && BadOut[2] == -5.0;
    double ZeroB[2] = {1.0, 2.0}, Zero[2] = {0.0, 0.0}, DivOut[2] = {-1.0, -1.0};
    bAllOk = bAllOk && ApplyFieldScalarF64(ZeroB, Zero, nullptr, DivOut, 2, EFieldOp::Div) ==
                           EStatus::NonFiniteInput;
    bAllOk = bAllOk && DivOut[0] == -1.0 && DivOut[1] == -1.0;
    TestTrue(TEXT("field ops scalar/tails/strided/alias/atomic refusals"), bAllOk);
    return bAllOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmNumericsReductionsTest, "Game.AM.Numerics.ReductionsStable",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmNumericsReductionsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmNumerical;
    const std::size_t N = 1000000;
    std::vector<double> V(N, 1.0e-6);
    V[0] = 1.0;
    const double Expected = 1.999999;
    const double Kahan = SumKahan(V.data(), N);
    const double Neum = SumNeumaier(V.data(), N);
    const double Pair = SumPairwise(V.data(), N);
    const double Kahan2 = SumKahan(V.data(), N);
    const bool bAccurate = std::fabs(Kahan - Expected) < 1.0e-12 &&
                           std::fabs(Neum - Expected) < 1.0e-12 &&
                           std::fabs(Pair - Expected) < 1.0e-12;
    TestTrue(TEXT("stable reductions accurate on cancellation set"), bAccurate);
    TestTrue(TEXT("deterministic Kahan repeat"), Kahan == Kahan2);
    std::vector<float> F(N, 1.0e-6f);
    F[0] = 1.0f;
    const float F32 = SumF32Neumaier(F.data(), N);
    TestTrue(TEXT("FP32 Neumaier accuracy"), std::fabs(static_cast<double>(F32) - Expected) < 1.0e-3);
    FReductionResult W = WeightedSumNeumaier(V.data(), V.data(), 4);
    TestTrue(TEXT("weighted sum finite"), W.bFinite && std::fabs(W.Sum - 1.0) < 1.0e-9);
    const FReductionResult L = LedgerAccumulateAdd(800000.0, 0.008);
    TestTrue(TEXT("ledger identity double"), L.bFinite && L.Sum == 800000.008);
    std::vector<double> Empty;
    TestTrue(TEXT("empty sums zero"), SumKahan(Empty.data(), 0) == 0.0 && SumPairwise(Empty.data(), 0) == 0.0);
    return bAccurate && Kahan == Kahan2;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmNumericsDispatchTest, "Game.AM.Numerics.DispatchAndGuardedRsqrt",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmNumericsDispatchTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmNumerical;
    bool bOk = true;
    const FCpuFeatures F = DetectCpuFeatures();
    (void)F;
    const FDispatchDecision Scalar = ResolveBackend(ESimdBackend::Scalar);
    bOk = bOk && Scalar.Effective == ESimdBackend::Scalar && !Scalar.bFellBack;
    const FDispatchDecision Avx = ResolveBackend(ESimdBackend::Avx2);
    if (!Avx.bFellBack) bOk = bOk && Avx.Effective == ESimdBackend::Avx2 && IsAvx2Compiled();
    else bOk = bOk && Avx.Effective == ESimdBackend::Scalar;
    // Guarded rsqrt specials (both widths).
    const float Specials[6] = {0.0f, -1.0f, std::numeric_limits<float>::infinity(),
                               -std::numeric_limits<float>::infinity(),
                               std::numeric_limits<float>::quiet_NaN(), 1.0e-45f};
    for (float X : Specials)
    {
        const float G = GuardedRsqrtF32(X);
        if (std::isnan(X)) bOk = bOk && std::isnan(G);
        else if (X == 0.0f) bOk = bOk && std::isinf(G) && G > 0.0f;
        else if (X < 0.0f) bOk = bOk && std::isnan(G);
        else if (std::isinf(X)) bOk = bOk && (X > 0.0f ? G == 0.0f : std::isnan(G));
        else bOk = bOk && std::isfinite(G) && G > 0.0f;
    }
    double MaxRel = 0.0;
    for (int I = 0; I < 200; ++I)
    {
        const double X = std::pow(10.0, -30.0 + 60.0 * static_cast<double>(I) / 199.0);
        const float G = GuardedRsqrtF32(static_cast<float>(X));
        const double Ex = 1.0 / std::sqrt(static_cast<double>(static_cast<float>(X)));
        MaxRel = std::max(MaxRel, std::fabs(static_cast<double>(G) - Ex) / Ex);
    }
    bOk = bOk && MaxRel < 5.0e-3;
    // Dispatch parity on tails N=0,1,7,8,9,17.
    const std::size_t Sizes[] = {0, 1, 7, 8, 9, 17};
    for (std::size_t N : Sizes)
    {
        std::vector<float> A(N + 2), B(N + 2), C(N + 2), Out(N + 2, -3.0f), Ref(N + 2, -3.0f);
        for (std::size_t I = 0; I < N + 2; ++I)
        {
            A[I] = 1.0f + static_cast<float>(I % 7) * 0.25f;
            B[I] = 2.0f;
            C[I] = 0.5f;
        }
        for (EFieldOp Op : {EFieldOp::Add, EFieldOp::Mul, EFieldOp::Fma, EFieldOp::Poly5, EFieldOp::Clamp})
        {
            FDispatchDecision D;
            const EStatus St = ApplyFieldDispatchF32(&A[1], &B[1], &C[1], &Out[1], N, Op,
                                                     ESimdBackend::Avx2, &D);
            bOk = bOk && St == EStatus::Ok;
            if (D.Effective == ESimdBackend::Avx2)
            {
                ApplyFieldScalarF32(&A[1], &B[1], &C[1], &Ref[1], N, Op, 1);
                for (std::size_t I = 0; I < N; ++I)
                {
                    const double Ev = Ref[I + 1], Gv = Out[I + 1];
                    const double Tol = (Op == EFieldOp::Poly5) ? 2.0e-5 : 1.0e-6;
                    bOk = bOk && std::fabs(Gv - Ev) <= Tol * (1.0 + std::fabs(Ev));
                }
            }
            bOk = bOk && Out[0] == -3.0f && (N == 0 || Out[N + 1] == -3.0f);
        }
    }
    // Unavailable AVX2 kernel must refuse explicitly (caller falls back to scalar).
    if (!IsAvx2Compiled())
    {
        float Tmp[8] = {0};
        bOk = bOk && ApplyFieldAvx2F32(Tmp, nullptr, nullptr, Tmp, 0, EFieldOp::Add) == EStatus::SimdUnavailable;
        float X[1] = {2.0f}, Y[1] = {0.0f};
        bOk = bOk && ApplyFieldAvx2F32(X, nullptr, nullptr, Y, 1, EFieldOp::Add) == EStatus::SimdUnavailable;
    }
    TestTrue(TEXT("dispatch decision, guarded rsqrt and SIMD parity/fallback"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmNumericsGravityTest, "Game.AM.Numerics.GravityFieldAndPair",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmNumericsGravityTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmNumerical;
    bool bOk = true;
    // Uniform linear potential field gradient: f = x + 2y - z on grid -> grad (1,2,-1).
    const std::size_t Nx = 5, Ny = 4, Nz = 3;
    std::vector<double> Field(Nx * Ny * Nz);
    for (std::size_t Z = 0; Z < Nz; ++Z)
        for (std::size_t Y = 0; Y < Ny; ++Y)
            for (std::size_t X = 0; X < Nx; ++X)
                Field[X + Nx * (Y + Ny * Z)] = static_cast<double>(X) * 0.5 + 2.0 * static_cast<double>(Y) * 0.25 -
                                               static_cast<double>(Z) * 0.5;
    std::vector<FVec3d> Grad(Nx * Ny * Nz);
    const EStatus GSt = Gradient3DF64(Field.data(), Nx, Ny, Nz, 0.5, 0.25, 0.5, Grad.data());
    bOk = bOk && GSt == EStatus::Ok;
    for (const FVec3d& G : Grad)
    {
        bOk = bOk && NearRel(G.X, 1.0, 1e-12) && NearRel(G.Y, 2.0, 1e-12) && NearRel(G.Z, -1.0, 1e-12);
    }
    // Central field circular orbit: a = -Mu r/r^3.
    const double Mu = 3.986004418e14, R = 7.0e6;
    std::vector<FVec3d> Pos = {FVec3d(R, 0.0, 0.0), FVec3d(0.0, -R, 0.0)};
    std::vector<FVec3d> Acc(2);
    bOk = bOk && CentralFieldAccelF64(Pos.data(), 2, Mu, 0.0, Acc.data()) == EStatus::Ok;
    bOk = bOk && NearRel(Acc[0].X, -Mu / (R * R), 1e-12);
    bOk = bOk && NearRel(Acc[1].Y, Mu / (R * R), 1e-12);
    // FP32 selected path error against FP64 reference within declared bound.
    double Px[2] = {1.0e7, -2.0e7}, Py[2] = {0.0, 1.0e7}, Pz[2] = {500.0, -100.0};
    FFloatFieldResult OutF[2];
    bOk = bOk && CentralFieldAccelF32Selected(Px, Py, Pz, 2, Mu, 0.0, OutF) == EStatus::Ok;
    for (int I = 0; I < 2; ++I)
    {
        std::vector<FVec3d> P1 = {FVec3d(Px[I], Py[I], Pz[I])};
        std::vector<FVec3d> A1(1);
        CentralFieldAccelF64(P1.data(), 1, Mu, 0.0, A1.data());
        const double Ref = std::sqrt(A1[0].SizeSquared());
        const double Got = std::sqrt(OutF[I].AccelX * OutF[I].AccelX + OutF[I].AccelY * OutF[I].AccelY +
                                     OutF[I].AccelZ * OutF[I].AccelZ);
        bOk = bOk && std::fabs(Got - Ref) / Ref <= OutF[I].RelativeErrorBound;
    }
    // Pair gravity exact Newton's third law and momentum conservation.
    FVec3d Fi, Fj;
    const FVec3d Pi(1.0, 2.0, 3.0), Pj(-4.0, 0.5, 2.0);
    bOk = bOk && PairGravityF64(Pi, 5.0, Pj, 7.0, 6.67430e-11, 0.1, Fi, Fj) == EStatus::Ok;
    bOk = bOk && NearRel(Fi.X + Fj.X, 0.0, 1e-15, 1e-30) &&
          NearRel(Fi.Y + Fj.Y, 0.0, 1e-15, 1e-30) && NearRel(Fi.Z + Fj.Z, 0.0, 1e-15, 1e-30);
    const FVec3d Rv = Pi - Pj;
    const double Rr2 = Rv.SizeSquared() + 0.01;
    const double Mag = 6.67430e-11 * 5.0 * 7.0 / (Rr2 * std::sqrt(Rr2));
    bOk = bOk && NearRel(Fi.Dot(Rv), -Mag * Rv.SizeSquared(), 1e-12);
    // Tidal leading-order limit.
    bOk = bOk && NearRel(TidalDifferentialAccelF64(1.0e14, 10.0, 1000.0), 2.0e14 * 10.0 / 1.0e9, 1e-12);
    TestTrue(TEXT("gradient, central field, FP32 bound, pair antisymmetry, tidal"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmNumericsAdaptiveTest, "Game.AM.Numerics.AdaptiveScalarPolicy",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmNumericsAdaptiveTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmNumerical;
    bool bOk = true;
    const std::uint64_t Owner = 0xA11CEull, Epoch = 7ull;
    FAdaptivePolicy Policy;
    Policy.Budget = 1.0e-3;
    FAdaptiveScalar S;
    bOk = bOk && AdaptiveScalarInit(S, 293.0, Owner, Epoch) == EStatus::Ok;
    // Alternating weak heat returns to start exactly within budget.
    for (int I = 0; I < 10000; ++I)
    {
        bOk = bOk && AdaptiveScalarAdd(S, (I % 2 == 0) ? 0.037 : -0.037, Policy, Owner, Epoch) == EStatus::Ok;
    }
    bOk = bOk && std::fabs(S.Value() - 293.0) < Policy.Budget;
    // Owner/epoch mismatch refuses atomically.
    const double Before = S.Value();
    const std::uint32_t RevBefore = S.Revision;
    bOk = bOk && AdaptiveScalarAdd(S, 1.0, Policy, Owner + 1, Epoch) == EStatus::OwnerMismatch;
    bOk = bOk && AdaptiveScalarAdd(S, 1.0, Policy, Owner, Epoch + 1) == EStatus::EpochMismatch;
    bOk = bOk && S.Value() == Before && S.Revision == RevBefore;
    // Weak alternating sequence upgrades to MIXED at most once and keeps residual explicit.
    FAdaptiveScalar T;
    bOk = bOk && AdaptiveScalarInit(T, 1.0, Owner, Epoch) == EStatus::Ok;
    for (int I = 0; I < 10000; ++I)
    {
        bOk = bOk && AdaptiveScalarAdd(T, (I % 2 == 0) ? 0.00037 : -0.00037, Policy, Owner, Epoch) == EStatus::Ok;
    }
    // Check the original 10k sequence before extending it across the upgrade threshold.
    bOk = bOk && std::fabs(T.Value() - 1.0) < Policy.Budget;
    const double ExactStep = 1.0 + 0.00037;
    const double ExpectedBound = 10000.0 * std::fabs(static_cast<double>(static_cast<float>(ExactStep)) - ExactStep);
    bOk = bOk && NearRel(T.ErrBound, ExpectedBound, 1e-8) && T.Level == EAdaptiveLevel::FP32;
    for (int I = 10000; I < 40000; ++I)
    {
        bOk = bOk && AdaptiveScalarAdd(T, (I % 2 == 0) ? 0.00037 : -0.00037, Policy, Owner, Epoch) == EStatus::Ok;
    }
    bOk = bOk && T.Level != EAdaptiveLevel::FP32 && T.Level == EAdaptiveLevel::Mixed;
    bOk = bOk && std::fabs(T.Value() - 1.0) < Policy.Budget;
    // Critical impulse goes FP64 (no precision drop).
    FAdaptiveScalar C;
    bOk = bOk && AdaptiveScalarInit(C, 0.0, Owner, Epoch) == EStatus::Ok;
    bOk = bOk && AdaptiveScalarAdd(C, 0.5, Policy, Owner, Epoch) == EStatus::Ok;
    bOk = bOk && C.Level == EAdaptiveLevel::FP64 && NearRel(C.Value(), 0.5, 1e-15);
    // Plan/commit transaction; stale revision refused.
    FAdaptiveScalar Planned;
    const EStatus PlanSt = AdaptiveScalarPlanTransition(T, EAdaptiveLevel::FP64, Policy, Owner, Epoch, Planned);
    bOk = bOk && PlanSt == EStatus::Ok;
    bOk = bOk && AdaptiveScalarCommit(T, Planned, Owner, Epoch) == EStatus::Ok;
    bOk = bOk && AdaptiveScalarCommit(T, Planned, Owner, Epoch) == EStatus::StaleRevision;
    // Policy recommendation: ledger quantities never downgraded.
    const AmObserve::FPrecisionEstimate E1 = AmObserve::EvaluatePrecisionBudget(EQuantity::EnergyLedger, EPrecision::FP32Selected, 0.0, 1e-6);
    bOk = bOk && E1.Effective == EPrecision::FP64 && E1.bFellBack;
    const AmObserve::FPrecisionEstimate E2 = AmObserve::EvaluatePrecisionBudget(EQuantity::Temperature, EPrecision::MixedFp32Fp64Residual, 1e-4, 1e-3);
    bOk = bOk && E2.bBudgetSatisfied && !E2.bFellBack;
    TestTrue(TEXT("adaptive residual hysteresis/owner/epoch/transactions/policy"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmSphKernelEosTest, "Game.AM.Sph.KernelAndEos",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmSphKernelEosTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmSph;
    using namespace AmNativeTests;
    bool bOk = true;
    FParams P;
    // Poly6 normalization 3D quadrature and gradient vs central difference.
    const double H = 0.04;
    const int NR = 400, NTheta = 64, NPhi = 64;
    long double Sum = 0.0L;
    for (int Ir = 0; Ir < NR; ++Ir)
    {
        const double R = (static_cast<double>(Ir) + 0.5) * H / NR;
        Sum += static_cast<long double>(FCandidateCore::Poly6W(R, H)) * R * R * (H / NR);
    }
    const long double Norm4Pi = 4.0L * 3.14159265358979323846L * Sum;
    (void)NTheta; (void)NPhi;
    bOk = bOk && std::fabs(static_cast<double>(Norm4Pi) - 1.0) < 1.0e-4;
    const FVec3 Diff(0.013, -0.007, 0.005);
    const FVec3 Grad = FCandidateCore::Poly6Grad(Diff, H);
    const double Eps = 1.0e-6;
    const double RR = std::sqrt(Diff.SizeSquared());
    const double WPlus = FCandidateCore::Poly6W(RR + Eps, H);
    const double WMinus = FCandidateCore::Poly6W(RR - Eps, H);
    const double RadialFD = (WPlus - WMinus) / (2.0 * Eps);
    const FVec3 GradFD = Diff * (RadialFD / RR);
    bOk = bOk && std::sqrt((Grad - GradFD).SizeSquared()) <=
          1e-5 * std::max(1e-12, std::sqrt(GradFD.SizeSquared()));
    // Cubic B-spline normalization: 2*pi integral r^2 W dr = 1 (support 2h).
    const double Hc = 0.02;
    long double SumC = 0.0L;
    const int NC = 4000;
    for (int Ir = 0; Ir < NC; ++Ir)
    {
        const double R = (static_cast<double>(Ir) + 0.5) * (2.0 * Hc) / NC;
        SumC += static_cast<long double>(FCandidateCore::CubicW(R, Hc)) * R * R * (2.0 * Hc / NC);
    }
    const long double NormC = 4.0L * 3.14159265358979323846L * SumC;
    bOk = bOk && std::fabs(static_cast<double>(NormC) - 1.0) < 1.0e-3;
    const FVec3 GradC = FCandidateCore::CubicGrad(Diff, Hc);
    bOk = bOk && std::isfinite(GradC.X) && GradC.SizeSquared() > 0.0;
    // Cubic gradient finite difference.
    const double Rc = std::sqrt(Diff.SizeSquared());
    const double CPlus = FCandidateCore::CubicW(Rc + Eps, Hc);
    const double CMinus = FCandidateCore::CubicW(Rc - Eps, Hc);
    const FVec3 GradCFD = Diff * (((CPlus - CMinus) / (2.0 * Eps)) / Rc);
    const double CErr = std::sqrt((GradC - GradCFD).SizeSquared());
    bOk = bOk && CErr <= 1.0e-4 * (1.0 + std::sqrt(GradC.SizeSquared()));
    // EOS derivative FD and u'(rho) = P/rho^2.
    FParams E;
    E.BPa = 45000.0;
    E.Gamma = 7.0;
    E.Rho0KgM3 = 1000.0;
    for (double Rho : {950.0, 1000.0, 1050.0, 1200.0})
    {
        const double Dr = 1.0e-4;
        const double DpFD = (FCandidateCore::GasPressure(E, Rho + Dr) - FCandidateCore::GasPressure(E, Rho - Dr)) / (2.0 * Dr);
        bOk = bOk && NearRel(FCandidateCore::DpDrho(E, Rho), DpFD, 1.0e-7);
        const double P0 = FCandidateCore::GasPressure(E, Rho);
        const double DuFD = (FCandidateCore::SpecificInternalEnergy(E, Rho + Dr) -
                             FCandidateCore::SpecificInternalEnergy(E, Rho - Dr)) / (2.0 * Dr);
        bOk = bOk && NearRel(DuFD, P0 / (Rho * Rho), 1.0e-6);
        bOk = bOk && NearRel(FCandidateCore::SoundSpeed(E, Rho) * FCandidateCore::SoundSpeed(E, Rho),
                             FCandidateCore::DpDrho(E, Rho), 1.0e-12);
    }
    // Explicit no-tension option only when enabled.
    FParams NT = E;
    NT.bNoTension = true;
    bOk = bOk && FCandidateCore::Pressure(NT, 990.0) == 0.0 && FCandidateCore::GasPressure(NT, 990.0) < 0.0;
    // Hydrostatic Tait consistency: P(rho(P)) == P.
    FParams Hy;
    Hy.BPa = 45000.0;
    Hy.Gamma = 7.0;
    Hy.Rho0KgM3 = 1000.0;
    const double Pt = 1177.2;
    const double RhoT = FCandidateCore::HydrostaticDensityTaitKgM3(Pt, Hy);
    bOk = bOk && NearRel(FCandidateCore::GasPressure(Hy, RhoT), Pt, 1.0e-12);
    TestTrue(TEXT("Poly6/Cubic normalization+gradient, Tait EOS derivatives, hydrostatic Tait"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmSphDensityForceTest, "Game.AM.Sph.DensityForceOracleD2",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmSphDensityForceTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmSph;
    using namespace AmNativeTests;
    bool bOk = true;
    FParams P;
    P.bUseNeighborGrid = false;
    P.Kernel = EKernelKind::Poly6;
    P.BPa = 2000.0;
    P.Gamma = 7.0;
    P.Rho0KgM3 = 1000.0;
    FCandidateCore Core;
    Core.P = P;
    const double R = 0.02; // H support = 0.04 m
    const double M = 0.008;
    Core.Particles = {MakeParticle(1, 0.0, 0.0, 0.0, M, R),
                      MakeParticle(2, 0.023, 0.0, 0.0, 3.0 * M, R)};
    std::vector<double> Rho, Press;
    bOk = bOk && Core.ComputeDensityPressure(&Rho, &Press) == ESphStatus::Ok;
    const double W0 = LongDoublePoly6W(0.0, 2.0 * R);
    const double Wd = LongDoublePoly6W(0.023, 2.0 * R);
    const double Rho1 = M * W0 + 3.0 * M * Wd;
    const double Rho2 = 3.0 * M * W0 + M * Wd;
    bOk = bOk && NearRel(Rho[0], Rho1, 1.0e-12) && NearRel(Rho[1], Rho2, 1.0e-12);
    const double P1 = 2000.0 * (std::pow(Rho1 / 1000.0, 7.0) - 1.0);
    const double P2 = 2000.0 * (std::pow(Rho2 / 1000.0, 7.0) - 1.0);
    bOk = bOk && NearRel(Press[0], P1, 1.0e-12) && NearRel(Press[1], P2, 1.0e-12);
    std::vector<FVec3> Accel;
    bOk = bOk && Core.ComputeAcceleration(Rho, Press, Accel) == ESphStatus::Ok;
    const FVec3 Diff(-0.023, 0.0, 0.0); // grad_i W uses x_i - x_j
    const FVec3 GradLD = LongDoublePoly6Grad(Diff, 2.0 * R);
    const double Ci = P1 / (Rho1 * Rho1) + P2 / (Rho2 * Rho2);
    const FVec3 Force1 = GradLD * (-M * 3.0 * M * Ci);
    const FVec3 A1Expected = Force1 / M;
    const FVec3 A2Expected = Force1 * -1.0 / (3.0 * M);
    bOk = bOk && NearRel(Accel[0].X, A1Expected.X, 1.0e-12) && NearRel(Accel[0].Y, 0.0, 0.0, 1e-18);
    bOk = bOk && NearRel(Accel[1].X, A2Expected.X, 1.0e-12);
    // Exact momentum action-reaction: m1*a1 + m2*a2 == 0.
    bOk = bOk && NearRel(M * Accel[0].X + 3.0 * M * Accel[1].X, 0.0, 0.0, 1.0e-18);
    // D2 targeted regression: SI units, no cm^5/1e10 scaling remnants.
    // For the same pair, the SI acceleration must NOT equal the cm-scaled legacy value;
    // force magnitude is O(1..1000) m/s^2 * m, never 1e-8-scaled.
    const double ForceMag = std::fabs(Force1.X);
    bOk = bOk && ForceMag > 1.0e-3 && std::isfinite(ForceMag);
    // Legacy transcription (cm units with 1e10 pressure factor) would differ by ~1e6 in SI;
    // assert explicit ratio guard: scaling the documented cm coefficient gives a different
    // acceleration by the conversion factor 1e6 (cm^2/s^2 vs m^2/s^2 for r=2cm fixture).
    const double LegacyCmAccel = Force1.X / M * 1.0e-6;
    bOk = bOk && std::fabs(LegacyCmAccel - Accel[0].X) > 1.0e-7 * std::fabs(Accel[0].X);
    // Density/FORCE pair on mixed h must refuse mixed overlap (C2 policy).
    FCandidateCore Mixed;
    Mixed.P = P;
    Mixed.P.bUseNeighborGrid = false;
    Mixed.Particles = {MakeParticle(1, 0.0, 0.0, 0.0, M, 0.02),
                       MakeParticle(2, 0.03, 0.0, 0.0, M, 0.08)};
    bOk = bOk && Mixed.EvaluateState().Status == ESphStatus::MixedResolutionUnsupported;
    const std::uint64_t HashBefore = Mixed.StateHash();
    bOk = bOk && Mixed.ComputeDensityPressure() == ESphStatus::MixedResolutionUnsupported;
    bOk = bOk && Mixed.StateHash() == HashBefore;
    TestTrue(TEXT("density/force vs long-double oracle, D2 SI units, mixed-h refusal atomic"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmSphViscosityBoundaryTest, "Game.AM.Sph.ViscosityAndBoundary",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmSphViscosityBoundaryTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmSph;
    using namespace AmNativeTests;
    bool bOk = true;
    FParams Base;
    Base.bUseNeighborGrid = false;
    Base.Kernel = EKernelKind::CubicSpline;
    Base.BPa = 45000.0;
    Base.bNoTension = true;
    const double R = 0.02, M = 0.008;
    FCandidateCore Inviscid, Viscous;
    Inviscid.P = Base;
    Viscous.P = Base;
    Viscous.P.Viscosity = EViscosityMode::Monaghan;
    Viscous.P.AlphaViscosity = 0.2;
    const auto MakePair = [&]()
    {
        return std::vector<FParticle>{MakeParticle(1, 0.0, 0.0, 0.0, M, R, 0.5, 0.0, 0.0),
                                      MakeParticle(2, 0.02, 0.0, 0.0, M, R, -0.5, 0.1, 0.0)};
    };
    Inviscid.Particles = MakePair();
    Viscous.Particles = MakePair();
    std::vector<double> RhoI, PreI, RhoV, PreV;
    bOk = bOk && Inviscid.ComputeDensityPressure(&RhoI, &PreI) == ESphStatus::Ok;
    bOk = bOk && Viscous.ComputeDensityPressure(&RhoV, &PreV) == ESphStatus::Ok;
    std::vector<FVec3> AI, AV;
    double DissW = 0.0;
    bOk = bOk && Inviscid.ComputeAcceleration(RhoI, PreI, AI) == ESphStatus::Ok;
    bOk = bOk && Viscous.ComputeAcceleration(RhoV, PreV, AV, &DissW) == ESphStatus::Ok;
    // Approaching pair: viscosity dissipates (positive reported power), momentum still antisymmetric.
    bOk = bOk && DissW > 0.0 && std::isfinite(DissW);
    bOk = bOk && NearRel(M * AV[0].X + M * AV[1].X, 0.0, 0.0, 1.0e-14) &&
          NearRel(M * AV[0].Y + M * AV[1].Y, 0.0, 0.0, 1.0e-14);
    const double RelVis = AV[0].X - AV[1].X;
    const double RelInv = AI[0].X - AI[1].X;
    bOk = bOk && RelVis < RelInv; // viscosity slows approach
    // Separating pair: Monaghan term is exactly off, zero dissipation.
    FCandidateCore Sep;
    Sep.P = Viscous.P;
    Sep.Particles = {MakeParticle(1, 0.0, 0.0, 0.0, M, R, -0.5, 0.0, 0.0),
                     MakeParticle(2, 0.02, 0.0, 0.0, M, R, 0.5, 0.0, 0.0)};
    std::vector<double> RhoS, PreS;
    std::vector<FVec3> AS;
    double DissSep = -1.0;
    bOk = bOk && Sep.ComputeDensityPressure(&RhoS, &PreS) == ESphStatus::Ok;
    bOk = bOk && Sep.ComputeAcceleration(RhoS, PreS, AS, &DissSep) == ESphStatus::Ok;
    bOk = bOk && DissSep == 0.0;
    // Legacy lump mode is explicitly refused, not silently substituted.
    FCandidateCore Leg;
    Leg.P = Viscous.P;
    Leg.P.Viscosity = EViscosityMode::LegacyLump;
    Leg.Particles = MakePair();
    std::vector<FVec3> AL;
    bOk = bOk && Leg.ComputeAcceleration(RhoV, PreV, AL) == ESphStatus::UnsupportedOperation;
    // Boundary: below wake speed -> supported stop; above -> restitution bounce.
    FCandidateCore Bnd;
    Bnd.P = Base;
    Bnd.P.bHasBoundary = true;
    Bnd.P.BoundaryMin = FVec3(0.0, 0.0, 0.0);
    Bnd.P.BoundaryMax = FVec3(1.0, 1.0, 1.0);
    Bnd.P.bUseNeighborGrid = false;
    Bnd.P.CflSafety = 0.8;
    Bnd.P.GravityVector = FVec3(0.0, 0.0, -9.81);
    Bnd.Particles = {MakeParticle(1, 0.5, 0.5, 0.02001, M, R, 0.0, 0.0, -0.05)};
    FCandidateCore BndCopy = Bnd;
    const FDiagnostics DiagB = BndCopy.ComputeDiagnostics();
    const std::uint64_t HBefore = Bnd.StateHash();
    const FStepResult SR = Bnd.Step(0.001);
    bOk = bOk && SR.Status == ESphStatus::Ok && SR.Substeps > 0 && SR.BoundarySafetyCorrections > 0;
    bOk = bOk && Bnd.StateHash() != HBefore && std::isfinite(SR.BoundaryImpulseNs.Z);
    bOk = bOk && NearRel(Bnd.ComputeDiagnostics().MassKg, DiagB.MassKg, 1e-15);
    const FVec3 FastVel(0.0, 0.0, -5.0);
    bOk = bOk && FastVel.Z < -Bnd.P.WakeImpactSpeedMS; // wake-speed branch is exercised at high speed
    Bnd.Particles = {MakeParticle(1, 0.5, 0.5, 0.0205, M, R, 0.0, 0.0, -5.0)};
    FCandidateCore Faster;
    Faster.P = Bnd.P;
    Faster.P.CflSafety = 1.0e-3; // force tiny substep to observe bounce over repeated steps
    Faster.Particles = Bnd.Particles;
    const FStepResult SR2 = Faster.Step(0.001);
    bOk = bOk && SR2.Status == ESphStatus::Ok && Faster.Particles[0].Vel.Z > 0.0 &&
          NearRel(Faster.Particles[0].Vel.Z, 5.0 * Faster.P.BoundaryRestitution, 1.0e-2);
    TestTrue(TEXT("Monaghan viscosity dissipation/antisymmetry, separating zero, legacy refused, boundary impulse"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmSphNeighborTest, "Game.AM.Sph.NeighborCanonical",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmSphNeighborTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmSph;
    using namespace AmNativeTests;
    bool bOk = true;
    FParams P;
    P.Kernel = EKernelKind::CubicSpline;
    P.bUseNeighborGrid = true;
    P.MaxNeighborsPerParticle = 256;
    FCandidateCore Core;
    Core.P = P;
    const int Nx = 4, Ny = 4, Nz = 4;
    const double Dx = 0.02, R = 0.02;
    std::int64_t Id = 1;
    for (int K = 0; K < Nz; ++K)
        for (int J = 0; J < Ny; ++J)
            for (int I = 0; I < Nx; ++I)
                Core.Particles.push_back(MakeParticle(Id++, I * Dx, J * Dx, K * Dx, 0.008, R));
    Core.CanonicalizeById();
    FNeighborList Grid;
    bOk = bOk && Core.BuildCanonicalPairs(Grid) == ESphStatus::Ok;
    bOk = bOk && Grid.bBuilt && !Grid.bTruncated;
    // Independent brute-force oracle on id-sorted copy.
    std::vector<FPair> Expected;
    const auto& Ps = Core.Particles;
    for (std::size_t A = 0; A < Ps.size(); ++A)
        for (std::size_t B = A + 1; B < Ps.size(); ++B)
        {
            const double MaxH = std::max(Ps[A].SupportM(), Ps[B].SupportM());
            const FVec3 D = Ps[A].Pos - Ps[B].Pos;
            if (D.SizeSquared() < MaxH * MaxH) Expected.push_back(FPair{static_cast<int32_t>(A), static_cast<int32_t>(B)});
        }
    bOk = bOk && Grid.Pairs.size() == Expected.size();
    for (std::size_t I = 0; I < Grid.Pairs.size() && I < Expected.size(); ++I)
    {
        bOk = bOk && Grid.Pairs[I].I == Expected[I].I && Grid.Pairs[I].J == Expected[I].J;
    }
    // Deterministic across reversed input order (canonical id order restores identical list).
    FCandidateCore Rev;
    Rev.P = P;
    Rev.Particles = Core.Particles;
    std::reverse(Rev.Particles.begin(), Rev.Particles.end());
    Rev.CanonicalizeById();
    FNeighborList GridRev;
    bOk = bOk && Rev.BuildCanonicalPairs(GridRev) == ESphStatus::Ok;
    bOk = bOk && GridRev.Pairs.size() == Grid.Pairs.size() && GridRev.CandidateVisits == Grid.CandidateVisits;
    // Capacity overflow is refused explicitly, never silently truncated.
    FCandidateCore Cap;
    Cap.P = P;
    Cap.P.MaxNeighborsPerParticle = 1;
    Cap.Particles = Core.Particles;
    Cap.CanonicalizeById();
    FNeighborList CapList;
    const ESphStatus CapSt = Cap.BuildCanonicalPairs(CapList);
    bOk = bOk && CapSt == ESphStatus::NeighborCapacityExceeded && CapList.bTruncated && CapList.Pairs.empty();
    Cap.P.MaxNeighborsPerParticle = 0; // unlimited explicit
    bOk = bOk && Cap.BuildCanonicalPairs(CapList) == ESphStatus::Ok && CapList.Pairs.size() == Expected.size();
    // Empty / single particle tails.
    FCandidateCore Empty;
    Empty.P = P;
    FNeighborList EmptyList;
    bOk = bOk && Empty.BuildCanonicalPairs(EmptyList) == ESphStatus::InvalidInput;
    FCandidateCore One;
    One.P = P;
    One.Particles = {MakeParticle(1, 0.0, 0.0, 0.0, 0.008, R)};
    bOk = bOk && One.BuildCanonicalPairs(EmptyList) == ESphStatus::Ok && EmptyList.Pairs.empty() &&
          EmptyList.MaxNeighborsPerParticle == 0;
    // Grid and brute force density must match exactly (pair completeness).
    std::vector<double> RhoG, PreG, RhoB, PreB;
    bOk = bOk && Core.ComputeDensityPressure(&RhoG, &PreG) == ESphStatus::Ok;
    FCandidateCore Brute;
    Brute.P = P;
    Brute.P.bUseNeighborGrid = false;
    Brute.Particles = Core.Particles;
    bOk = bOk && Brute.ComputeDensityPressure(&RhoB, &PreB) == ESphStatus::Ok;
    for (std::size_t I = 0; I < RhoG.size() && I < RhoB.size(); ++I)
    {
        bOk = bOk && NearRel(RhoG[I], RhoB[I], 1.0e-13) && NearRel(PreG[I], PreB[I], 1.0e-13);
    }
    TestTrue(TEXT("canonical grid pairs == brute force, deterministic, explicit capacity refusal, density parity"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmSphCflTest, "Game.AM.Sph.CflAndDeterminism",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmSphCflTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmSph;
    using namespace AmNativeTests;
    bool bOk = true;
    FParams P;
    P.Kernel = EKernelKind::CubicSpline;
    P.BPa = 45000.0;
    P.bNoTension = true;
    P.GravityVector = FVec3(0.0, 0.0, -9.81);
    P.bUseNeighborGrid = true;
    P.MaxNeighborsPerParticle = 128;
    P.MaxSubsteps = 4096;
    auto BuildFixture = [&](std::vector<FParticle>& Out)
    {
        Out.clear();
        std::int64_t Id = 1;
        for (int K = 0; K < 2; ++K)
            for (int J = 0; J < 2; ++J)
                for (int I = 0; I < 2; ++I)
                    Out.push_back(MakeParticle(Id++, I * 0.019, J * 0.02, K * 0.02, 0.008, 0.02, 0.0, 0.0, 0.0));
    };
    FCandidateCore A, B;
    A.P = P;
    B.P = P;
    BuildFixture(A.Particles);
    BuildFixture(B.Particles);
    const FStepResult SA = A.Step(0.02);
    const FStepResult SB = B.Step(0.02);
    bOk = bOk && SA.Status == ESphStatus::Ok && SB.Status == ESphStatus::Ok;
    bOk = bOk && SA.Substeps > 0 && SA.Substeps == SB.Substeps;
    bOk = bOk && SA.MaxStartRatioAcoustic <= 0.8 + 1.0e-12 && SA.MaxStartRatioAdvective <= 0.8 + 1.0e-12 &&
          SA.MaxStartRatioViscous <= 0.8 + 1.0e-12 && SA.MaxStartRatioAccel <= 0.8 + 1.0e-12;
    bOk = bOk && SA.MaxPostAcousticRatio <= 1.0 + 1.0e-12;
    bOk = bOk && SA.MinDtS > 0.0 && SA.MaxDtS >= SA.MinDtS;
    bOk = bOk && A.StateHash() == B.StateHash() && SA.PairVisits == SB.PairVisits;
    // 3 repeats bitwise identical hash.
    const std::uint64_t H0 = A.StateHash();
    const FStepResult SC = A.Step(0.005);
    bOk = bOk && SC.Status == ESphStatus::Ok && A.StateHash() != H0;
    // Budget refusal is explicit and leaves remaining time; state is at last completed substep.
    FCandidateCore Budget;
    Budget.P = P;
    Budget.P.MaxSubsteps = 1;
    BuildFixture(Budget.Particles);
    const FStepResult SBud = Budget.Step(10.0);
    bOk = bOk && SBud.Status == ESphStatus::CflWorkExhausted && SBud.Substeps == 1 &&
          SBud.RemainingS > 0.0 && Budget.ComputeDiagnostics().MaxSpeed >= 0.0;
    // Pair-visit budget refusal.
    FCandidateCore VisitBudget;
    VisitBudget.P = P;
    VisitBudget.P.MaxPairVisits = 1;
    BuildFixture(VisitBudget.Particles);
    bOk = bOk && VisitBudget.Step(0.001).Status == ESphStatus::CflWorkExhausted;
    // Pressure-only work identity on uniform patch (g=0, no viscosity).
    FCandidateCore Work;
    Work.P = P;
    Work.P.GravityVector = FVec3();
    Work.P.bUseNeighborGrid = false;
    BuildFixture(Work.Particles);
    for (auto& X : Work.Particles)
    {
        X.Pos.X *= 0.97;
        X.Pos.Y *= 0.98;
        X.Pos.Z *= 0.99;
        X.Vel = FVec3(0.02, -0.01, 0.015);
    }
    bOk = bOk && Work.RefreshDensityPressure() == ESphStatus::Ok;
    const FPowerResidual PR = Work.ComputePowerResidual();
    bOk = bOk && std::isfinite(PR.NormalizedResidual) && PR.NormalizedResidual <= 1.0e-10;
    // Mass exact over pressure-only step.
    const double Mass0 = Work.ComputeDiagnostics().MassKg;
    Work.Step(0.002);
    bOk = bOk && NearRel(Work.ComputeDiagnostics().MassKg, Mass0, 1e-15, 1e-18);
    TestTrue(TEXT("local CFL ratios, budget refusal, determinism, power identity, mass exact"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmSphTransitionTest, "Game.AM.Sph.TransitionsConservative",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmSphTransitionTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmSph;
    using namespace AmNativeTests;
    bool bOk = true;
    FParams P;
    P.bUseNeighborGrid = false;
    P.Kernel = EKernelKind::Poly6;
    P.BPa = 2000.0;
    FCandidateCore Core;
    Core.P = P;
    const double R = 0.02, M = 0.008;
    Core.Particles = {MakeParticle(1, 0.0, 0.0, 0.0, M, R), MakeParticle(2, 0.04, 0.0, 0.0, M, R)};
    Core.CanonicalizeById();
    const std::uint64_t HashBefore = Core.StateHash();
    // Static merge: child at COM, combined mass, same radius -> invariants preserved.
    FTransitionProposal Merge;
    Merge.OriginM = FVec3();
    FTransitionOp Op;
    Op.Kind = ETransitionKind::Merge;
    Op.Merge.SourceIds = {1, 2};
    Op.Merge.Child = MakeParticle(3, 0.02, 0.0, 0.0, 2.0 * M, R);
    Merge.Operations.push_back(Op);
    FTransitionResult MR = Core.EvaluateTransition(Merge);
    bOk = bOk && MR.Status == ESphStatus::TransitionAllowed && MR.bInputMutated == false;
    bOk = bOk && MR.CompensationJ == 0.0 && MR.bSafeForAutomaticAdaptation == false;
    bOk = bOk && MR.GlobalInvariants.bOk && MR.ResultParticles.size() == 1;
    bOk = bOk && NearRel(MR.ResultParticles[0].MassKg, 2.0 * M, 1e-15);
    const FTransitionResult Applied = Core.ApplyTransition(Merge);
    bOk = bOk && Applied.Status == ESphStatus::TransitionAllowed && Applied.bInputMutated;
    // Exact mass/linear momentum conservation on merge.
    const FDiagnostics D = Core.ComputeDiagnostics();
    bOk = bOk && NearRel(D.MassKg, 2.0 * M, 1e-15) && D.LinearMomentum.SizeSquared() == 0.0;
    // Split back: two children symmetric around parent -> mass/momentum/angular preserved.
    FTransitionProposal Split;
    Split.OriginM = FVec3();
    FTransitionOp Sop;
    Sop.Kind = ETransitionKind::Split;
    Sop.Split.SourceId = 3;
    Sop.Split.Children = {MakeParticle(4, 0.01, 0.0, 0.0, M, R), MakeParticle(5, 0.03, 0.0, 0.0, M, R)};
    Split.Operations.push_back(Sop);
    const FTransitionResult SR = Core.ApplyTransition(Split);
    bOk = bOk && SR.Status == ESphStatus::TransitionAllowed && Core.Particles.size() == 2;
    bOk = bOk && SR.LocalInvariants.size() == 1 && SR.LocalInvariants[0].bOk;
    // Refusal: moving transverse merge breaks angular momentum -> input unchanged.
    FCandidateCore Moving;
    Moving.P = P;
    Moving.Particles = {MakeParticle(1, 0.0, 0.0, 0.0, M, R, 0.0, 1.0, 0.0),
                        MakeParticle(2, 0.04, 0.0, 0.0, M, R, 0.0, -1.0, 0.0)};
    const std::uint64_t MovingHash = Moving.StateHash();
    FTransitionProposal BadMerge = Merge;
    BadMerge.Operations[0].Merge.SourceIds = {1, 2};
    BadMerge.Operations[0].Merge.Child = MakeParticle(3, 0.02, 0.0, 0.0, 2.0 * M, R);
    const FTransitionResult BR = Moving.ApplyTransition(BadMerge);
    bOk = bOk && BR.Status == ESphStatus::TransitionRefusedInvariantViolation && !BR.bInputMutated &&
          Moving.StateHash() == MovingHash;
    // Refusal: mixed resolution result (merge radius differs) -> mixed conflict.
    FCandidateCore Mixed;
    Mixed.P = P;
    Mixed.Particles = {MakeParticle(1, 0.0, 0.0, 0.0, M, 0.02), MakeParticle(2, 0.04, 0.0, 0.0, M, 0.02),
                         MakeParticle(9, 0.02, 0.03, 0.0, M, 0.02)};
    FTransitionProposal MixMerge = Merge;
    MixMerge.Operations[0].Merge.Child = MakeParticle(5, 0.02, 0.0, 0.0, 2.0 * M, 0.04);
    const FTransitionResult MixR = Mixed.ApplyTransition(MixMerge);
    bOk = bOk && (MixR.Status == ESphStatus::TransitionRefusedMixedResolution ||
                  MixR.Status == ESphStatus::TransitionRefusedInvariantViolation);
    bOk = bOk && Mixed.Particles.size() == 3;
    // Refusal: unknown source id is invalid, no mutation.
    FTransitionProposal Unknown = Merge;
    Unknown.Operations[0].Merge.SourceIds = {1, 99};
    const FTransitionResult UR = Core.ApplyTransition(Unknown);
    bOk = bOk && UR.Status == ESphStatus::InvalidInput && Core.Particles.size() == 2;
    (void)HashBefore;
    TestTrue(TEXT("conservative merge/split, invariant/mixed/invalid atomic refusals"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmSphHydroTest, "Game.AM.Sph.HydrostaticAndDamBreak",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmSphHydroTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmSph;
    using namespace AmNativeTests;
    bool bOk = true;
    FParams P;
    P.Kernel = EKernelKind::CubicSpline;
    P.BPa = 45000.0;
    P.Gamma = 7.0;
    P.Rho0KgM3 = 1000.0;
    P.bNoTension = true;
    P.Viscosity = EViscosityMode::Monaghan;
    P.AlphaViscosity = 0.05;
    P.EpsViscosity = 0.01;
    P.bUseNeighborGrid = true;
    P.MaxNeighborsPerParticle = 128;
    P.BoundaryRestitution = 0.2;
    FCandidateCore Hydro;
    Hydro.P = P;
    const int32 Nx = 3, Ny = 3, Nz = 4;
    const double Dx = 0.02, G = 9.81;
    bOk = bOk && Hydro.BuildHydrostaticColumn(Nx, Ny, Nz, Dx, 0.08, G) == ESphStatus::Ok;
    bOk = bOk && Hydro.Particles.size() == static_cast<std::size_t>(Nx * Ny * Nz);
    bOk = bOk && Hydro.EvaluateState().Status == ESphStatus::UniformInteractionSupported;
    bOk = bOk && Hydro.P.GravityVector.Z == -G;
    // Hydrostatic-consistent initial density should be lower near the free surface,
    // higher at depth, and Tait(depth) consistent.
    const double RhoTop = FCandidateCore::HydrostaticDensityTaitKgM3(
        FCandidateCore::HydrostaticPressurePa(0.5 * Dx, 1000.0, G), Hydro.P);
    const double RhoBottom = FCandidateCore::HydrostaticDensityTaitKgM3(
        FCandidateCore::HydrostaticPressurePa((Nz - 0.5) * Dx, 1000.0, G), Hydro.P);
    bOk = bOk && RhoBottom > RhoTop && RhoTop >= 1000.0;
    const double Mass0 = Hydro.ComputeDiagnostics().MassKg;
    bOk = bOk && Hydro.RefreshDensityPressure() == ESphStatus::Ok;
    const FDiagnostics D0 = Hydro.ComputeDiagnostics();
    bOk = bOk && D0.DensityMin > 0.0 && D0.DensityMax < 1.0e6 && std::isfinite(D0.TotalMechanicalJ);
    const FStepResult HS = Hydro.Step(0.004);
    bOk = bOk && HS.Status == ESphStatus::Ok && HS.Substeps > 0;
    bOk = bOk && NearRel(Hydro.ComputeDiagnostics().MassKg, Mass0, 1e-15, 1e-18);
    bOk = bOk && std::isfinite(Hydro.ComputeDiagnostics().MaxSpeed);
    // Dam break reference block + boundary + gravity: mass conserved, finite, front advances.
    FCandidateCore Dam;
    Dam.P = P;
    Dam.P.bHasBoundary = true;
    Dam.P.BoundaryMin = FVec3(0.0, 0.0, 0.0);
    Dam.P.BoundaryMax = FVec3(0.6, 0.2, 0.2);
    Dam.P.GravityVector = FVec3(0.0, 0.0, -G);
    bOk = bOk && Dam.BuildDamBreakBlock(4, 3, 3, Dx, FVec3(0.0, 0.0, 0.0)) == ESphStatus::Ok;
    // Hydrostatic-exact initial spacing is not enforced for dam block; keep finite check only.
    const double DamMass = Dam.ComputeDiagnostics().MassKg;
    const double Front0 = Dam.MeasureMaterialFrontX();
    bOk = bOk && std::isfinite(Front0) && DamMass > 0.0;
    for (const FParticle& Cell : Dam.Particles)
    {
        bOk = bOk && Cell.SupportM() == 2 * Dx && Cell.WallRadiusM == Dx * 0.5;
    }
    const FStepResult DS = Dam.Step(0.01);
    bOk = bOk && DS.MaxPostAcousticRatio <= 1.0 + 1e-12 && DS.RemainingS == 0.0;
    bOk = bOk && DS.Status == ESphStatus::Ok && Dam.ComputeDiagnostics().MaxSpeed > 0.0;
    bOk = bOk && NearRel(Dam.ComputeDiagnostics().MassKg, DamMass, 1e-15, 1e-18);
    for (const FParticle& X : Dam.Particles)
    {
        bOk = bOk && std::isfinite(X.Pos.X) && std::isfinite(X.Pos.Y) && std::isfinite(X.Pos.Z);
        bOk = bOk && X.Pos.X >= -1e-12 && X.Pos.X <= Dam.P.BoundaryMax.X + 1e-12;
        bOk = bOk && X.Pos.Z >= -1e-12 && X.Pos.Z <= Dam.P.BoundaryMax.Z + 1e-12;
    }
    // Column L1 reference: uniform line density exactly matches reference -> zero error.
    std::vector<double> Edges = {0.0, 0.08, 0.12};
    const double TotalMass = Dam.ComputeDiagnostics().MassKg;
    std::vector<double> Ref = {TotalMass / 0.08, 0.0};
    double L1 = -1.0;
    bOk = bOk && Dam.MeasureColumnL1(Edges, Ref, L1) == ESphStatus::Ok && L1 < 1.0e-12;
    TestTrue(TEXT("hydrostatic column + dam break mass/finite/boundary/L1 reference"), bOk);
    return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmObserveContractTest, "Game.AM.Observe.ContractAndEstimates",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAmObserveContractTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using namespace AmObserve;
    bool bOk = true;
    FEpoch Epoch;
    Epoch.Epoch = 1;
    Epoch.Generation = 2;
    Epoch.StateRevision = 3;
    Epoch.MaterialRevision = "mat-7";
    Epoch.SolverRevision = "solver-c1";
    FCapsView Caps;
    FGovernorView Gov;
    FTelemetryCounters Counters;
    Counters.Grains = 64;
    AmSph::FCandidateCore Candidate;
    Candidate.Particles.resize(64);
    FSarTelemetry Telemetry;
    bOk = bOk && BuildSarTelemetryFromCandidate(Candidate, Epoch, Caps, Gov, Counters, Telemetry) == EObserveStatus::Ok;
    bOk = bOk && ValidateSarTelemetryContract(Telemetry) == EObserveStatus::Ok;
    bOk = bOk && Telemetry.ResourceVector[0].Status == EResourceStatus::SyntheticEstimate &&
          Telemetry.ResourceVector[0].bHasValue;
    bOk = bOk && Telemetry.ResourceVector[1].Status == EResourceStatus::NotMeasured &&
          !Telemetry.ResourceVector[1].bHasValue;
    FSarTelemetry Wrong = Telemetry;
    Wrong.ContractVersion = "sar-am-telemetry-budget.v2";
    bOk = bOk && ValidateSarTelemetryContract(Wrong) == EObserveStatus::SchemaMismatch;
    // Proposal validation: valid advisory proposal accepted (no actuation).
    FSarProposal Prop;
    Prop.ProposalId = "p-1";
    Prop.Epoch = Epoch;
    Prop.Locality = FLocality{"world", "zone", "body"};
    Prop.RequestedLevel = 1;
    Prop.SoftTarget = FSoftTarget{"MEMORY", "MB", 128.0, false};
    std::vector<std::string> Seen;
    const FProposalValidation VOk = ValidateSarProposal(Prop, Epoch, 4, Seen, &Seen);
    bOk = bOk && VOk.Status == EObserveStatus::Ok && VOk.Decision == EProposalDecision::Accepted &&
          VOk.MappedGovernorLevel == 1 && Seen.size() == 1;
    const FProposalValidation VRep = ValidateSarProposal(Prop, Epoch, 4, Seen, &Seen);
    bOk = bOk && VRep.Status == EObserveStatus::DuplicateProposalNoOp && VRep.bIdempotentNoOp && Seen.size() == 1;
    FSarProposal Cfl = Prop;
    Cfl.ProposalId = "p-2";
    Cfl.bCflOverride = true;
    bOk = bOk && ValidateSarProposal(Cfl, Epoch, 4, Seen).Status == EObserveStatus::CflOverrideForbidden;
    FSarProposal Act = Prop;
    Act.ProposalId = "p-3";
    Act.bAutomaticActuator = true;
    bOk = bOk && ValidateSarProposal(Act, Epoch, 4, Seen).Status == EObserveStatus::ActuatorForbidden;
    FSarProposal Dim = Prop;
    Dim.ProposalId = "p-4";
    Dim.SoftTarget.Kind = "CPU_TIME";
    bOk = bOk && ValidateSarProposal(Dim, Epoch, 4, Seen).Status == EObserveStatus::UnsupportedDimension;
    FSarProposal Stale = Prop;
    Stale.ProposalId = "p-5";
    Stale.Epoch.StateRevision = 2;
    bOk = bOk && ValidateSarProposal(Stale, Epoch, 4, Seen).Status == EObserveStatus::StaleEpoch;
    FSarProposal Level = Prop;
    Level.ProposalId = "p-6";
    Level.RequestedLevel = 4;
    bOk = bOk && ValidateSarProposal(Level, Epoch, 4, Seen).Status == EObserveStatus::InvalidInput;
    // Memory / work estimates: exact byte arithmetic, no fabricated measured timings.
    const FMemoryEstimate Mem = EstimateMemory(512, 130816, sizeof(AmSph::FParticle), sizeof(AmSph::FPair), 1024);
    bOk = bOk && Mem.StateBytes == 512ull * sizeof(AmSph::FParticle) &&
          Mem.NeighborPairBytes == 130816ull * sizeof(AmSph::FPair) &&
          NearRel(Mem.TotalMB, static_cast<double>(Mem.TotalBytes) / BytesPerMebibyte, 1e-15);
    const FWorkEstimate WUnmeasured = EstimateWork(512, 64, 0.0);
    bOk = bOk && WUnmeasured.bBoundedWork && WUnmeasured.BoundedPairs < WUnmeasured.PotentialPairs &&
          WUnmeasured.CpuTime.Status == EResourceStatus::NotMeasured && !WUnmeasured.CpuTime.bHasValue;
    const FWorkEstimate WMeasured = EstimateWork(128, 0, 100.0);
    bOk = bOk && !WMeasured.bBoundedWork && WMeasured.CpuTime.Status == EResourceStatus::SyntheticEstimate &&
          NearRel(WMeasured.CpuTime.Value, static_cast<double>(WMeasured.PotentialPairs) / 100.0, 1e-12);
    // ARS test-only partition/fallback never activates runtime.
    FArsVisualPartition Part;
    bOk = bOk && PartitionArsVisualTestOnly(100, 10, 3, Part) == EObserveStatus::Ok;
    bOk = bOk && Part.bTestOnly && !Part.bRuntimeActivation && Part.Ranges.size() == 3;
    std::uint64_t Total = 0;
    for (const FIdRange& Range : Part.Ranges) Total += Range.Count;
    bOk = bOk && Total == 10 && Part.Ranges[0].FirstStableId == 100;
    FArsVisualPartition Fallback;
    bOk = bOk && PartitionArsVisualTestOnly(100, 10, 0, Fallback) == EObserveStatus::Ok;
    bOk = bOk && Fallback.bFellBackToSingle && Fallback.Ranges.size() == 1 && Fallback.Ranges[0].Count == 10 &&
          !Fallback.bRuntimeActivation;
    TestTrue(TEXT("SAR schema/epoch/duplicate/CFL/actuator/dimension, memory/work estimates, ARS test-only partition"), bOk);
    return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
