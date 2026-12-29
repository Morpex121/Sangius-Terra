#include "RuneRoomContactStep.h"

#include "RunePhysicsRoomSI.h"
#include <cfenv>
#include <cmath>
#include <limits>

namespace RuneRoomContactStep
{
namespace
{
struct FInterval
{
    double Lo = 0, Hi = 0;
    explicit FInterval(double Value = 0) : Lo(Value), Hi(Value) {}
    FInterval(double Lower, double Upper) : Lo(Lower), Hi(Upper) {}
    bool Valid() const { return FMath::IsFinite(Lo) && FMath::IsFinite(Hi) && Lo <= Hi; }
};
double Down(double Value)
{
    return std::nextafter(Value, -std::numeric_limits<double>::infinity());
}
double Up(double Value)
{
    return std::nextafter(Value, std::numeric_limits<double>::infinity());
}
FInterval Invalid()
{
    return FInterval(-std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity());
}
FInterval Add(FInterval A, FInterval B)
{
    if (!A.Valid() || !B.Valid()) { return Invalid(); }
    volatile double Lo = A.Lo + B.Lo, Hi = A.Hi + B.Hi;
    return FInterval(Down(Lo), Up(Hi));
}
FInterval Sub(FInterval A, FInterval B)
{
    if (!A.Valid() || !B.Valid()) { return Invalid(); }
    volatile double Lo = A.Lo - B.Hi, Hi = A.Hi - B.Lo;
    return FInterval(Down(Lo), Up(Hi));
}
FInterval Mul(FInterval A, FInterval B)
{
    if (!A.Valid() || !B.Valid()) { return Invalid(); }
    volatile double P0 = A.Lo * B.Lo, P1 = A.Lo * B.Hi;
    volatile double P2 = A.Hi * B.Lo, P3 = A.Hi * B.Hi;
    if (!FMath::IsFinite(double(P0)) || !FMath::IsFinite(double(P1)) ||
        !FMath::IsFinite(double(P2)) || !FMath::IsFinite(double(P3))) { return Invalid(); }
    return FInterval(Down(FMath::Min(FMath::Min(double(P0), double(P1)), FMath::Min(double(P2), double(P3)))),
        Up(FMath::Max(FMath::Max(double(P0), double(P1)), FMath::Max(double(P2), double(P3)))));
}
FInterval DividePositive(FInterval Numerator, FInterval Denominator)
{
    if (!Numerator.Valid() || !Denominator.Valid() || Denominator.Lo <= 0) { return Invalid(); }
    volatile double Q0 = Numerator.Lo / Denominator.Lo, Q1 = Numerator.Lo / Denominator.Hi;
    volatile double Q2 = Numerator.Hi / Denominator.Lo, Q3 = Numerator.Hi / Denominator.Hi;
    if (!FMath::IsFinite(double(Q0)) || !FMath::IsFinite(double(Q1)) ||
        !FMath::IsFinite(double(Q2)) || !FMath::IsFinite(double(Q3))) { return Invalid(); }
    return FInterval(Down(FMath::Min(FMath::Min(double(Q0), double(Q1)), FMath::Min(double(Q2), double(Q3)))),
        Up(FMath::Max(FMath::Max(double(Q0), double(Q1)), FMath::Max(double(Q2), double(Q3)))));
}
bool IntervalEnvironment()
{
    volatile double Tiny = std::numeric_limits<double>::denorm_min();
    volatile double One = 1.0, Twice = Tiny + Tiny, Product = Tiny * One;
    return std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits == 53 &&
        std::fegetround() == FE_TONEAREST && Twice > Tiny && Product == Tiny;
}
bool Finite(const FVector3d& V)
{
    return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
}
bool Fail(EFailure& Failure, EFailure Reason)
{
    Failure = Reason;
    return false;
}
EFailure RigidFailure(RuneRoomRigidBody::EFailure Reason)
{
    switch (Reason)
    {
    case RuneRoomRigidBody::EFailure::Conditioning:
    case RuneRoomRigidBody::EFailure::NonPositiveInertia: return EFailure::Conditioning;
    case RuneRoomRigidBody::EFailure::Convergence: return EFailure::Convergence;
    case RuneRoomRigidBody::EFailure::Conservation: return EFailure::Conservation;
    default: return EFailure::InvalidInput;
    }
}
bool NoSpinIdentity(const RuneRoomRigidBody::FState& State)
{
    const FQuat4d& Q = State.QBodyToWorld;
    const FVector3d& L = State.AngularMomentumWorld;
    return L.X == 0 && L.Y == 0 && L.Z == 0 && Q.X == 0 && Q.Y == 0 && Q.Z == 0 &&
        (Q.W == 1 || Q.W == -1);
}
bool RotateBounds(const FInterval* Local, const FInterval* Q, FInterval* Rotated)
{
    FInterval T[3];
    for (int32 A = 0; A < 3; ++A)
    {
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        T[A] = Mul(FInterval(2), Sub(Mul(Q[B], Local[C]), Mul(Q[C], Local[B])));
    }
    for (int32 A = 0; A < 3; ++A)
    {
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        Rotated[A] = Add(Add(Local[A], Mul(Q[3], T[A])),
            Sub(Mul(Q[B], T[C]), Mul(Q[C], T[B])));
        if (!Rotated[A].Valid()) { return false; }
    }
    return true;
}
bool UniversalRotationBounds(const FInput& Input, const FSettings& Settings,
    double& Chord, double* FutureGap)
{
    static_assert(RuneRoomRigidBody::QuaternionTolerance <= 1.e-8,
        "Universal quaternion component envelope requires the frozen near-unit tolerance");
    constexpr double ComponentUpper = 1.000001;
    const FQuat4d& Pose = Input.Initial.QBodyToWorld;
    const FInterval InitialQ[4] = { FInterval(Pose.X), FInterval(Pose.Y), FInterval(Pose.Z), FInterval(Pose.W) };
    const FInterval AnyQ[4] = { FInterval(-ComponentUpper, ComponentUpper),
        FInterval(-ComponentUpper, ComponentUpper), FInterval(-ComponentUpper, ComponentUpper),
        FInterval(-ComponentUpper, ComponentUpper) };
    const auto& Lattice = Input.Boundary->Lattice();
    const FIntVector D = Lattice.Dimensions();
    const FVector3d O = Lattice.OriginMeters(), S = Lattice.CellSizeMeters();
    const FVector3d COM = Input.Boundary->Mass().COMLocalM;
    if (!Finite(O) || !Finite(S) || !Finite(COM) || D.X <= 0 || D.Y <= 0 || D.Z <= 0 ||
        S.X <= 0 || S.Y <= 0 || S.Z <= 0) { return false; }
    FInterval Local[3];
    for (int32 Corner = 0; Corner < 8; ++Corner)
    {
        for (int32 A = 0; A < 3; ++A)
        {
            const double K = (Corner & (1 << A)) ? double(D[A]) : 0;
            const FInterval Value = Sub(Add(FInterval(O[A]), Mul(FInterval(K), FInterval(S[A]))), FInterval(COM[A]));
            if (!Value.Valid()) { return false; }
            Local[A] = Corner == 0 ? Value : FInterval(FMath::Min(Local[A].Lo, Value.Lo), FMath::Max(Local[A].Hi, Value.Hi));
        }
    }
    FInterval InitialRotation[3], AnyRotation[3], World[3];
    if (!RotateBounds(Local, InitialQ, InitialRotation) || !RotateBounds(Local, AnyQ, AnyRotation)) { return false; }
    FInterval Total(0);
    const FInterval Time(0, Settings.H);
    const FInterval HalfTimeSquared = Mul(Mul(FInterval(0.5), Time), Time);
    for (int32 A = 0; A < 3; ++A)
    {
        const FInterval Delta = Sub(AnyRotation[A], InitialRotation[A]);
        Total = Add(Total, FInterval(FMath::Max(FMath::Abs(Delta.Lo), FMath::Abs(Delta.Hi))));
        const FInterval Drift = Add(Mul(FInterval(Input.Initial.VelocityMs[A]), Time),
            Mul(FInterval(Settings.GravityMs2[A]), HalfTimeSquared));
        World[A] = Add(Add(FInterval(Input.Initial.COMWorldM[A]), Drift), AnyRotation[A]);
        if (!Delta.Valid() || !Total.Valid() || !World[A].Valid()) { return false; }
    }
    Chord = Total.Hi;
    for (int32 P = 0; P < 6; ++P)
    {
        FInterval Gap(0);
        for (int32 A = 0; A < 3; ++A)
        {
            Gap = Add(Gap, Mul(FInterval(Input.Planes[P].Inward[A]), World[A]));
        }
        Gap = Sub(Gap, FInterval(Input.Planes[P].Offset));
        if (!Gap.Valid()) { return false; }
        FutureGap[P] = Gap.Lo;
    }
    return FMath::IsFinite(Chord) && Chord >= 0;
}
bool TranslationBound(const RuneRoomRigidBody::FState& Initial, const FSettings& Settings, double& Out)
{
    const FInterval Time(0, Settings.H);
    const FInterval HalfTimeSquared = Mul(Mul(FInterval(0.5), Time), Time);
    FInterval Total(0);
    for (int32 Axis = 0; Axis < 3; ++Axis)
    {
        const FInterval Drift = Add(Mul(FInterval(Initial.VelocityMs[Axis]), Time),
            Mul(FInterval(Settings.GravityMs2[Axis]), HalfTimeSquared));
        const FInterval World = Add(FInterval(Initial.COMWorldM[Axis]), Drift);
        const FInterval Travel = Sub(World, FInterval(Initial.COMWorldM[Axis]));
        if (!Travel.Valid()) { return false; }
        Total = Add(Total, FInterval(FMath::Max(FMath::Abs(Travel.Lo), FMath::Abs(Travel.Hi))));
    }
    if (!Total.Valid() || Total.Hi < 0) { return false; }
    Out = Total.Hi;
    return true;
}
}

bool EncloseTensorInverse(const RuneRoomRigidBody::FTensor& Tensor,
    const FVectorEnclosure* RHS, uint64& IntegrationUsed, FInverseEnclosure& Out, EFailure& Failure)
{
    static_assert(InverseEnclosureUnits <= IntegrationWorkLimit, "Inverse tariff must fit shared ledger");
    if (IntegrationUsed > IntegrationWorkLimit || InverseEnclosureUnits > IntegrationWorkLimit - IntegrationUsed)
    { return Fail(Failure, EFailure::WorkLimit); }
    IntegrationUsed += InverseEnclosureUnits;
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
    return Fail(Failure, EFailure::Accuracy);
#else
    volatile double Normal = std::numeric_limits<double>::min(), Half = 0.5;
    volatile double SubnormalProduct = Normal * Half, SubnormalQuotient = Normal / 2.0;
    volatile double One = 1.0, HalfUlp = 0x1p-53, Tie = One + HalfUlp;
    if (!IntervalEnvironment() || sizeof(double) != 8 || std::numeric_limits<double>::radix != 2 ||
        std::numeric_limits<double>::max_exponent != 1024 || SubnormalProduct <= 0 ||
        SubnormalProduct != SubnormalQuotient || Tie != One ||
        Up(0.0) != std::numeric_limits<double>::denorm_min() ||
        Down(0.0) != -std::numeric_limits<double>::denorm_min() ||
        Up(1.0) != 0x1.0000000000001p0 || Down(1.0) != 0x1.fffffffffffffp-1)
    { return Fail(Failure, EFailure::Accuracy); }
    const FInterval A[3][3] = {
        { FInterval(Tensor.XX), FInterval(Tensor.XY), FInterval(Tensor.XZ) },
        { FInterval(Tensor.XY), FInterval(Tensor.YY), FInterval(Tensor.YZ) },
        { FInterval(Tensor.XZ), FInterval(Tensor.YZ), FInterval(Tensor.ZZ) }
    };
    for (int32 R = 0; R < 3; ++R)
    {
        for (int32 C = 0; C < 3; ++C)
        { if (!A[R][C].Valid()) { return Fail(Failure, EFailure::InvalidInput); } }
        if (RHS && (!FMath::IsFinite(RHS->Lower[R]) || !FMath::IsFinite(RHS->Upper[R]) ||
            RHS->Lower[R] > RHS->Upper[R])) { return Fail(Failure, EFailure::InvalidInput); }
    }
    FInterval Cofactor[3][3];
    for (int32 R = 0; R < 3; ++R)
    {
        const int32 R1 = (R + 1) % 3, R2 = (R + 2) % 3;
        for (int32 C = 0; C < 3; ++C)
        {
            const int32 C1 = (C + 1) % 3, C2 = (C + 2) % 3;
            Cofactor[R][C] = Sub(Mul(A[R1][C1], A[R2][C2]), Mul(A[R1][C2], A[R2][C1]));
            if (!Cofactor[R][C].Valid()) { return Fail(Failure, EFailure::Accuracy); }
        }
    }
    const FInterval Determinant = Add(Add(Mul(A[0][0], Cofactor[0][0]),
        Mul(A[0][1], Cofactor[0][1])), Mul(A[0][2], Cofactor[0][2]));
    if (!Determinant.Valid()) { return Fail(Failure, EFailure::Accuracy); }
    if (A[0][0].Lo <= 0 || Cofactor[2][2].Lo <= 0 || Determinant.Lo <= 0)
    { return Fail(Failure, EFailure::Conditioning); }
    FInverseEnclosure Candidate;
    FInterval Inverse[3][3];
    double MatrixNorm = 0, InverseNorm = 0;
    for (int32 C = 0; C < 3; ++C)
    {
        FInterval MatrixSum(0), InverseSum(0);
        for (int32 R = 0; R < 3; ++R)
        {
            Inverse[R][C] = DividePositive(Cofactor[C][R], Determinant);
            if (!Inverse[R][C].Valid()) { return Fail(Failure, EFailure::Accuracy); }
            Candidate.Entries[R][C].Lower = Inverse[R][C].Lo;
            Candidate.Entries[R][C].Upper = Inverse[R][C].Hi;
            MatrixSum = Add(MatrixSum, FInterval(FMath::Abs(A[R][C].Lo)));
            InverseSum = Add(InverseSum, FInterval(FMath::Max(FMath::Abs(Inverse[R][C].Lo),
                FMath::Abs(Inverse[R][C].Hi))));
        }
        if (!MatrixSum.Valid() || !InverseSum.Valid()) { return Fail(Failure, EFailure::Accuracy); }
        MatrixNorm = FMath::Max(MatrixNorm, MatrixSum.Hi);
        InverseNorm = FMath::Max(InverseNorm, InverseSum.Hi);
    }
    const FInterval Condition = Mul(FInterval(MatrixNorm), FInterval(InverseNorm));
    if (!Condition.Valid() || !FMath::IsFinite(InverseNorm) || InverseNorm <= 0)
    { return Fail(Failure, EFailure::Accuracy); }
    if (Condition.Hi > RuneRoomRigidBody::MaxCondition) { return Fail(Failure, EFailure::Conditioning); }
    if (RHS)
    {
        for (int32 R = 0; R < 3; ++R)
        {
            FInterval Sum(0);
            for (int32 C = 0; C < 3; ++C)
            { Sum = Add(Sum, Mul(Inverse[R][C], FInterval(RHS->Lower[C], RHS->Upper[C]))); }
            if (!Sum.Valid()) { return Fail(Failure, EFailure::Accuracy); }
            Candidate.Solution.Lower[R] = Sum.Lo;
            Candidate.Solution.Upper[R] = Sum.Hi;
        }
        Candidate.bHasSolution = true;
    }
    Candidate.InducedOneNormUpper = InverseNorm;
    Candidate.IntegrationUnits = InverseEnclosureUnits;
    Out = Candidate;
    Failure = EFailure::None;
    return true;
#endif
}

bool EncloseFixedImpulseConstruction(const RuneRoomRigidBody::FMassProperties& Mass,
    const RuneRoomRigidBody::FState& Initial, const RuneRoomRigidBody::FState& Rounded,
    const FVector3d& RoundedOmegaRadS, const FVector3d& ReferenceM,
    const FFixedImpulsePoint* Points, int32 Count, FFixedImpulsePointBounds* PointBounds,
    uint64& IntegrationUsed, FFixedImpulseBounds& Out, EFailure& Failure)
{
    if (IntegrationUsed > IntegrationWorkLimit || FixedImpulseBoundsUnits > IntegrationWorkLimit - IntegrationUsed)
    { return Fail(Failure, EFailure::WorkLimit); }
    IntegrationUsed += FixedImpulseBoundsUnits;
    if (Count < 1 || Count > MaxFixedImpulsePoints || !Points || !PointBounds)
    { return Fail(Failure, EFailure::InvalidInput); }
    const uint64 PointUnits = uint64(Count) * FixedImpulsePointBoundsUnits;
    if (PointUnits > IntegrationWorkLimit - IntegrationUsed) { return Fail(Failure, EFailure::WorkLimit); }
    IntegrationUsed += PointUnits;
    const FQuat4d& Q = Initial.QBodyToWorld;
    if (Q.X != 0 || Q.Y != 0 || Q.Z != 0 || (Q.W != 1 && Q.W != -1) ||
        !FMath::IsFinite(Mass.MassKg) || Mass.MassKg <= 0 || !Finite(Initial.COMWorldM) ||
        !Finite(Initial.VelocityMs) || !Finite(Initial.AngularMomentumWorld) ||
        !Finite(Rounded.VelocityMs) || !Finite(Rounded.AngularMomentumWorld) ||
        !Finite(RoundedOmegaRadS) || !Finite(ReferenceM)) { return Fail(Failure, EFailure::InvalidInput); }
    FInverseEnclosure Inverse;
    if (!EncloseTensorInverse(Mass.BodyInertia, nullptr, IntegrationUsed, Inverse, Failure)) { return false; }
    const auto Cross = [](const FInterval* A, const FInterval* B, FInterval* C)
    {
        for (int32 R = 0; R < 3; ++R)
        {
            const int32 S = (R + 1) % 3, T = (R + 2) % 3;
            C[R] = Sub(Mul(A[S], B[T]), Mul(A[T], B[S]));
        }
    };
    const auto Dot = [](const FInterval* A, const FInterval* B)
    {
        FInterval Sum(0);
        for (int32 R = 0; R < 3; ++R) { Sum = Add(Sum, Mul(A[R], B[R])); }
        return Sum;
    };
    const auto Solve = [&](const FInterval* B, FInterval* X)
    {
        for (int32 R = 0; R < 3; ++R)
        {
            X[R] = FInterval(0);
            for (int32 C = 0; C < 3; ++C)
            {
                X[R] = Add(X[R], Mul(FInterval(Inverse.Entries[R][C].Lower,
                    Inverse.Entries[R][C].Upper), B[C]));
            }
        }
    };
    const auto StoreVector = [](const FInterval* V, FVectorEnclosure& Destination)
    {
        for (int32 A = 0; A < 3; ++A)
        {
            if (!V[A].Valid()) { return false; }
            Destination.Lower[A] = V[A].Lo;
            Destination.Upper[A] = V[A].Hi;
        }
        return true;
    };
    const auto StoreScalar = [](FInterval V, FScalarEnclosure& Destination)
    {
        if (!V.Valid()) { return false; }
        Destination.Lower = V.Lo;
        Destination.Upper = V.Hi;
        return true;
    };
    FInterval V0[3], L0[3], L1[3], V1[3], JSum[3], ShellL[3], W0[3], W1[3];
    for (int32 A = 0; A < 3; ++A)
    {
        V0[A] = FInterval(Initial.VelocityMs[A]);
        L0[A] = L1[A] = FInterval(Initial.AngularMomentumWorld[A]);
    }
    for (int32 P = 0; P < Count; ++P)
    {
        FInterval R[3], S[3], J[3], Torque[3], ShellTorque[3];
        if (!Finite(Points[P].ImpulseNs) || !Finite(Points[P].TangentImpulseNs))
        { return Fail(Failure, EFailure::InvalidInput); }
        for (int32 A = 0; A < 3; ++A)
        {
            const FInterval X(Points[P].PositionM.Lower[A], Points[P].PositionM.Upper[A]);
            if (!X.Valid()) { return Fail(Failure, EFailure::InvalidInput); }
            R[A] = Sub(X, FInterval(Initial.COMWorldM[A]));
            S[A] = Sub(X, FInterval(ReferenceM[A]));
            J[A] = FInterval(Points[P].ImpulseNs[A]);
            JSum[A] = Add(JSum[A], J[A]);
        }
        Cross(R, J, Torque);
        Cross(S, J, ShellTorque);
        for (int32 A = 0; A < 3; ++A)
        {
            L1[A] = Add(L1[A], Torque[A]);
            ShellL[A] = Sub(ShellL[A], ShellTorque[A]);
        }
    }
    for (int32 A = 0; A < 3; ++A)
    { V1[A] = Add(V0[A], DividePositive(JSum[A], FInterval(Mass.MassKg))); }
    Solve(L0, W0);
    Solve(L1, W1);
    FFixedImpulseBounds Candidate;
    FInterval ShellJ[3], VR[3], LR[3], WR[3];
    for (int32 A = 0; A < 3; ++A)
    {
        ShellJ[A] = Sub(FInterval(0), JSum[A]);
        VR[A] = Sub(FInterval(Rounded.VelocityMs[A]), V1[A]);
        LR[A] = Sub(FInterval(Rounded.AngularMomentumWorld[A]), L1[A]);
        WR[A] = Sub(FInterval(RoundedOmegaRadS[A]), W1[A]);
    }
    if (!StoreVector(V1, Candidate.FinalVelocityMs) || !StoreVector(L1, Candidate.FinalAngularMomentumNms) ||
        !StoreVector(W0, Candidate.InitialOmegaRadS) || !StoreVector(W1, Candidate.FinalOmegaRadS) ||
        !StoreVector(VR, Candidate.VelocityResidualMs) || !StoreVector(LR, Candidate.AngularMomentumResidualNms) ||
        !StoreVector(WR, Candidate.OmegaResidualRadS) || !StoreVector(ShellJ, Candidate.ShellImpulseNs) ||
        !StoreVector(ShellL, Candidate.ShellAngularImpulseNms)) { return Fail(Failure, EFailure::Accuracy); }
    FInterval Work(0), TangentWork(0);
    for (int32 P = 0; P < Count; ++P)
    {
        FInterval R[3], InitialSpin[3], FinalSpin[3], InitialV[3], FinalV[3], Mid[3], J[3], JT[3];
        for (int32 A = 0; A < 3; ++A)
        {
            R[A] = Sub(FInterval(Points[P].PositionM.Lower[A], Points[P].PositionM.Upper[A]),
                FInterval(Initial.COMWorldM[A]));
            J[A] = FInterval(Points[P].ImpulseNs[A]);
            JT[A] = FInterval(Points[P].TangentImpulseNs[A]);
        }
        Cross(W0, R, InitialSpin);
        Cross(W1, R, FinalSpin);
        for (int32 A = 0; A < 3; ++A)
        {
            InitialV[A] = Add(V0[A], InitialSpin[A]);
            FinalV[A] = Add(V1[A], FinalSpin[A]);
            Mid[A] = Mul(FInterval(0.5), Add(InitialV[A], FinalV[A]));
        }
        const FInterval PointWork = Dot(J, Mid), PointTangentWork = Dot(JT, Mid);
        if (!StoreVector(InitialV, PointBounds[P].InitialVelocityMs) ||
            !StoreVector(FinalV, PointBounds[P].FinalVelocityMs) ||
            !StoreScalar(PointWork, PointBounds[P].MidpointWorkJ) ||
            !StoreScalar(PointTangentWork, PointBounds[P].TangentMidpointWorkJ))
        { return Fail(Failure, EFailure::Accuracy); }
        Work = Add(Work, PointWork);
        TangentWork = Add(TangentWork, PointTangentWork);
    }
    const FInterval K0 = Mul(FInterval(0.5), Add(Mul(FInterval(Mass.MassKg), Dot(V0, V0)), Dot(L0, W0)));
    const FInterval K1 = Mul(FInterval(0.5), Add(Mul(FInterval(Mass.MassKg), Dot(V1, V1)), Dot(L1, W1)));
    const FInterval DeltaK = Sub(K1, K0);
    if (!StoreScalar(K0, Candidate.KineticBeforeJ) || !StoreScalar(K1, Candidate.KineticAfterJ) ||
        !StoreScalar(DeltaK, Candidate.KineticChangeJ) || !StoreScalar(Work, Candidate.MidpointWorkJ) ||
        !StoreScalar(TangentWork, Candidate.TangentMidpointWorkJ) ||
        !StoreScalar(Sub(Work, DeltaK), Candidate.WorkKineticResidualJ))
    { return Fail(Failure, EFailure::Accuracy); }
    Candidate.IntegrationUnits = FixedImpulseBoundsUnits + PointUnits + Inverse.IntegrationUnits;
    Out = Candidate;
    Failure = EFailure::None;
    return true;
}

bool FindFirstEvent(const FInput& Input, const FSettings& Settings,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FEventBracket& Out, EFailure& Failure)
{
    constexpr uint64 Reservation = 4194304;
    if (IntegrationUsed > IntegrationWorkLimit || Reservation > IntegrationWorkLimit - IntegrationUsed)
    { return Fail(Failure, EFailure::WorkLimit); }
    IntegrationUsed += Reservation;
    if (Input.BodyCount != 1 || Input.Branch == EBranch::Pair)
    { return Fail(Failure, EFailure::PairNotImplemented); }
    if (Input.Branch == EBranch::Impact) { return Fail(Failure, EFailure::ImpactNotImplemented); }
    if (Input.Branch == EBranch::Sustained) { return Fail(Failure, EFailure::SustainedNotImplemented); }
    if (Input.Branch != EBranch::SeparatedFlight || !Input.Boundary ||
        !FMath::IsFinite(Settings.H) || Settings.H <= 0 || Settings.H > RuneRoomSI::Step ||
        !Finite(Settings.GravityMs2) || !Finite(Input.Initial.COMWorldM) ||
        !Finite(Input.Initial.VelocityMs) || !Finite(Input.Initial.AngularMomentumWorld))
    { return Fail(Failure, EFailure::InvalidInput); }
    if (!NoSpinIdentity(Input.Initial)) { return Fail(Failure, EFailure::UnsupportedMotion); }
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
    return Fail(Failure, EFailure::Accuracy);
#else
    if (!IntervalEnvironment()) { return Fail(Failure, EFailure::Accuracy); }
    FEventBracket Candidate;
    RuneRoomOccupiedContact::EFailure GeometryFailure = RuneRoomOccupiedContact::EFailure::None;
    const uint64 GeometryBefore = GeometryWork.Consumed();
    if (!Input.Boundary->ClassifyNonpenetratingShell(Input.Initial, Input.Planes,
        GeometryWork, Candidate.InitialBinding, GeometryFailure))
    {
        if (GeometryFailure == RuneRoomOccupiedContact::EFailure::WorkLimit)
        { return Fail(Failure, EFailure::WorkLimit); }
        if (GeometryFailure == RuneRoomOccupiedContact::EFailure::Accuracy)
        { return Fail(Failure, EFailure::Accuracy); }
        return Fail(Failure, EFailure::Geometry);
    }
    Candidate.Initial = Input.Initial;
    Candidate.Settings = Settings;
    Candidate.GeometryUnits = GeometryWork.Consumed() - GeometryBefore;
    Candidate.IntegrationUnits = Reservation;
    for (int32 P = 0; P < 6; ++P)
    {
        Candidate.Planes[P] = Input.Planes[P];
        const auto& Gap = Candidate.InitialBinding.Planes[P];
        if (!FMath::IsFinite(Gap.LowerM) || !FMath::IsFinite(Gap.UpperM) || Gap.LowerM > Gap.UpperM)
        { return Fail(Failure, EFailure::Accuracy); }
        if (Gap.Status == RuneRoomOccupiedContact::EGapStatus::Touching)
        { Candidate.PossiblePlaneMask |= uint8(1u << P); }
        else if (Gap.Status != RuneRoomOccupiedContact::EGapStatus::Separated)
        { return Fail(Failure, EFailure::Geometry); }
    }
    const auto EncloseMotion = [&](double Lo, double Hi) -> bool
    {
        const FInterval Time(Lo, Hi);
        const FInterval HalfSquared = Mul(Mul(FInterval(0.5), Time), Time);
        FInterval Drift[3];
        for (int32 A = 0; A < 3; ++A)
        {
            Drift[A] = Add(Mul(FInterval(Input.Initial.VelocityMs[A]), Time),
                Mul(FInterval(Settings.GravityMs2[A]), HalfSquared));
            const FInterval X = Add(FInterval(Input.Initial.COMWorldM[A]), Drift[A]);
            const FInterval V = Add(FInterval(Input.Initial.VelocityMs[A]), Mul(FInterval(Settings.GravityMs2[A]), Time));
            if (!X.Valid() || !V.Valid()) { return false; }
            Candidate.Motion.COMWorldM.Lower[A] = X.Lo; Candidate.Motion.COMWorldM.Upper[A] = X.Hi;
            Candidate.Motion.VelocityMs.Lower[A] = V.Lo; Candidate.Motion.VelocityMs.Upper[A] = V.Hi;
        }
        for (int32 P = 0; P < 6; ++P)
        {
            FInterval Gap(Candidate.InitialBinding.Planes[P].LowerM, Candidate.InitialBinding.Planes[P].UpperM);
            for (int32 A = 0; A < 3; ++A)
            { Gap = Add(Gap, Mul(FInterval(Input.Planes[P].Inward[A]), Drift[A])); }
            if (!Gap.Valid()) { return false; }
            Candidate.Motion.PlaneGapM[P] = {Gap.Lo, Gap.Hi};
        }
        return true;
    };
    if (Candidate.PossiblePlaneMask != 0)
    {
        Candidate.Status = EEventStatus::InitiallyContacting;
        Candidate.CertifiedUpperPlaneMask = Candidate.PossiblePlaneMask;
        if (!EncloseMotion(0, 0)) { return Fail(Failure, EFailure::Accuracy); }
        Out = Candidate;
        Failure = EFailure::None;
        return true;
    }
    // Exact-polynomial translation of the topology-bound initial minimum. No geometry query here.
    const auto Evaluate = [&](double Lo, double Hi, uint8& Possible, uint8& Nonpositive) -> bool
    {
        const FInterval Time(Lo, Hi);
        const FInterval HalfTimeSquared = Mul(Mul(FInterval(0.5), Time), Time);
        FInterval Drift[3];
        for (int32 A = 0; A < 3; ++A)
        {
            Drift[A] = Add(Mul(FInterval(Input.Initial.VelocityMs[A]), Time),
                Mul(FInterval(Settings.GravityMs2[A]), HalfTimeSquared));
            if (!Drift[A].Valid()) { return false; }
        }
        Possible = 0;
        Nonpositive = 0;
        for (int32 P = 0; P < 6; ++P)
        {
            FInterval Delta(0);
            for (int32 A = 0; A < 3; ++A)
            { Delta = Add(Delta, Mul(FInterval(Input.Planes[P].Inward[A]), Drift[A])); }
            const auto& InitialGap = Candidate.InitialBinding.Planes[P];
            const FInterval Gap = Add(FInterval(InitialGap.LowerM, InitialGap.UpperM), Delta);
            if (!Gap.Valid()) { return false; }
            if (Gap.Lo <= 0) { Possible |= uint8(1u << P); }
            if (Gap.Hi <= 0) { Nonpositive |= uint8(1u << P); }
        }
        return true;
    };
    struct FTimeRange { double Lo, Hi; };
    FTimeRange Pending[49];
    int32 Count = 1;
    Pending[0] = { 0, Settings.H };
    double CertifiedThrough = 0;
    const double Floor = Settings.H / 65536.0;
    if (!FMath::IsFinite(Floor) || Floor <= 0) { return Fail(Failure, EFailure::TemporalResolution); }
    while (Count > 0)
    {
        if (Candidate.IntervalEvaluations >= 64) { return Fail(Failure, EFailure::TemporalResolution); }
        const FTimeRange Range = Pending[--Count];
        ++Candidate.IntervalEvaluations;
        uint8 Possible = 0, Nonpositive = 0;
        if (!Evaluate(Range.Lo, Range.Hi, Possible, Nonpositive))
        { return Fail(Failure, EFailure::Accuracy); }
        if (Possible == 0)
        {
            CertifiedThrough = Range.Hi;
            continue;
        }
        const FInterval Width = Sub(FInterval(Range.Hi), FInterval(Range.Lo));
        if (!Width.Valid()) { return Fail(Failure, EFailure::Accuracy); }
        if (Width.Hi <= Floor)
        {
            uint8 UpperPossible = 0, UpperNonpositive = 0;
            if (!Evaluate(Range.Hi, Range.Hi, UpperPossible, UpperNonpositive))
            { return Fail(Failure, EFailure::Accuracy); }
            // Uncertain upper bounds are NOT overlap, and floor exhaustion is NOT an event.
            if (UpperNonpositive == 0 || Range.Lo != CertifiedThrough)
            { return Fail(Failure, EFailure::TemporalResolution); }
            Candidate.Status = EEventStatus::EventBracket;
            Candidate.LowerSeconds = Range.Lo;
            Candidate.UpperSeconds = Range.Hi;
            Candidate.PossiblePlaneMask = Possible;
            Candidate.CertifiedUpperPlaneMask = UpperNonpositive;
            if (!EncloseMotion(Range.Lo, Range.Hi)) { return Fail(Failure, EFailure::Accuracy); }
            Out = Candidate;
            Failure = EFailure::None;
            return true;
        }
        if (Candidate.Refinements >= 48 || Count + 2 > 49)
        { return Fail(Failure, EFailure::TemporalResolution); }
        const double Mid = Range.Lo + (Range.Hi - Range.Lo) * 0.5;
        if (!FMath::IsFinite(Mid) || Mid <= Range.Lo || Mid >= Range.Hi)
        { return Fail(Failure, EFailure::TemporalResolution); }
        ++Candidate.Refinements;
        Pending[Count++] = { Mid, Range.Hi };
        Pending[Count++] = { Range.Lo, Mid };
    }
    Candidate.Status = EEventStatus::NoEventCertified;
    Candidate.LowerSeconds = Settings.H;
    Candidate.UpperSeconds = Settings.H;
    if (!EncloseMotion(Settings.H, Settings.H)) { return Fail(Failure, EFailure::Accuracy); }
    Out = Candidate;
    Failure = EFailure::None;
    return true;
#endif
}

namespace
{
constexpr uint64 ImpactFixedUnits = 262144, ImpactPointUnits = 1179648;
static_assert(RuneRoomContact::SolverIterations == 8, "Impact tariff reserves exactly eight passes");
bool ImpactCharge(uint64 Units, uint64& Used, EFailure& Failure)
{
    if (Used > IntegrationWorkLimit || Units > IntegrationWorkLimit - Used)
    { return Fail(Failure, EFailure::WorkLimit); }
    Used += Units;
    return true;
}
bool ImpactConstructionAdmission(const FInput& Input)
{
    const FQuat4d& Q = Input.Initial.QBodyToWorld;
    if (Q.X != 0 || Q.Y != 0 || Q.Z != 0 || (Q.W != 1 && Q.W != -1)) { return false; }
    const auto& Lattice = Input.Boundary->Lattice();
    const FVector3d O = Lattice.OriginMeters(), S = Lattice.CellSizeMeters();
    const FVector3d C = Input.Boundary->Mass().COMLocalM;
    const FIntVector D = Lattice.Dimensions();
    for (int32 A = 0; A < 3; ++A)
    {
        if (D[A] <= 0 || !FMath::IsFinite(S[A]) || S[A] <= 0 ||
            !FMath::IsFinite(O[A]) || !FMath::IsFinite(C[A])) { return false; }
    }
    for (int32 P = 0; P < 6; ++P)
    {
        FVector3d Expected = FVector3d::ZeroVector;
        Expected[P / 2] = (P % 2 == 0) ? 1 : -1;
        if (Input.Planes[P].Inward != Expected ||
            !FMath::IsFinite(Input.Planes[P].Offset) ||
            (P % 2 == 1 && Input.Planes[P].Offset + Input.Planes[P - 1].Offset >= 0)) { return false; }
    }
    return true;
}
void ImpactBasis(const FVector3d& N, FVector3d& U, FVector3d& V)
{
    int32 Least = 0;
    for (int32 A = 1; A < 3; ++A) { if (FMath::Abs(N[A]) < FMath::Abs(N[Least])) { Least = A; } }
    FVector3d Axis = FVector3d::ZeroVector;
    Axis[Least] = 1;
    U = FVector3d::CrossProduct(N, Axis);
    V = FVector3d::CrossProduct(N, U);
}
bool ImpactVelocity(const RuneRoomRigidBody::FMassProperties& Mass,
    const RuneRoomRigidBody::FState& State, const FVector3d& Point, FVector3d& Out, EFailure& Failure)
{
    FVector3d Omega;
    RuneRoomRigidBody::EFailure RF;
    if (!RuneRoomRigidBody::Omega(Mass, State, Omega, RF)) { return Fail(Failure, RigidFailure(RF)); }
    Out = State.VelocityMs + FVector3d::CrossProduct(Omega, Point - State.COMWorldM);
    return Finite(Out) ? true : Fail(Failure, EFailure::Accuracy);
}
bool ImpactResponse(const RuneRoomRigidBody::FMassProperties& Mass,
    const RuneRoomRigidBody::FTensor& Tensor, const FVector3d& R, const FVector3d& D,
    FVector3d& Out, EFailure& Failure)
{
    FVector3d Angular;
    RuneRoomRigidBody::EFailure RF;
    if (!RuneRoomRigidBody::SolveSPD(Tensor, FVector3d::CrossProduct(R, D), Angular, RF))
    { return Fail(Failure, RigidFailure(RF)); }
    Out = D / Mass.MassKg + FVector3d::CrossProduct(Angular, R);
    return Finite(Out) ? true : Fail(Failure, EFailure::Accuracy);
}
bool ImpactApply(const RuneRoomRigidBody::FMassProperties& Mass, const FVector3d& Point,
    const FVector3d& J, RuneRoomRigidBody::FState& State, RuneRoomRigidBody::FSum& Work, EFailure& Failure)
{
    RuneRoomRigidBody::FState Next;
    RuneRoomRigidBody::EFailure RF;
    double Delta = 0;
    if (!RuneRoomRigidBody::ApplyImpulse(Mass, State, Point, J, Next, Delta, RF))
    { return Fail(Failure, RigidFailure(RF)); }
    if (!Work.Add(Delta)) { return Fail(Failure, EFailure::Accuracy); }
    State = Next;
    return true;
}
}

bool StageImpactCandidate(const FInput& Input, const FVector3d& ReferenceM, FImpactScratch& Scratch,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FImpactResult& Out, EFailure& Failure)
{
    if (!ImpactCharge(ImpactFixedUnits, IntegrationUsed, Failure)) { return false; }
    struct FRange { UPTRINT Begin; SIZE_T Size; };
    const FRange Ranges[] = {
        { reinterpret_cast<UPTRINT>(&Input), sizeof(Input) },
        { reinterpret_cast<UPTRINT>(&ReferenceM), sizeof(ReferenceM) },
        { reinterpret_cast<UPTRINT>(&Scratch), sizeof(Scratch) },
        { reinterpret_cast<UPTRINT>(&GeometryWork), sizeof(GeometryWork) },
        { reinterpret_cast<UPTRINT>(&IntegrationUsed), sizeof(IntegrationUsed) },
        { reinterpret_cast<UPTRINT>(&Out), sizeof(Out) },
        { reinterpret_cast<UPTRINT>(&Failure), sizeof(Failure) }
    };
    for (int32 A = 0; A < 7; ++A)
    {
        if (Ranges[A].Begin > MAX_uint64 - Ranges[A].Size) { return Fail(Failure, EFailure::InvalidInput); }
        for (int32 B = 0; B < A; ++B)
        {
            if (Ranges[A].Begin < Ranges[B].Begin + Ranges[B].Size &&
                Ranges[B].Begin < Ranges[A].Begin + Ranges[A].Size) { return Fail(Failure, EFailure::InvalidInput); }
        }
    }
    if (Input.BodyCount != 1 || Input.Branch == EBranch::Pair) { return Fail(Failure, EFailure::PairNotImplemented); }
    if (Input.Branch != EBranch::Impact || !Input.Boundary || !Finite(ReferenceM) ||
        !Finite(Input.Initial.COMWorldM) || !Finite(Input.Initial.VelocityMs) ||
        !Finite(Input.Initial.AngularMomentumWorld)) { return Fail(Failure, EFailure::InvalidInput); }
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
    return Fail(Failure, EFailure::Accuracy);
#else
    if (!IntervalEnvironment() || !ImpactConstructionAdmission(Input)) { return Fail(Failure, EFailure::Accuracy); }
    RuneRoomOccupiedContact::FShellPatchBuffer Patches;
    Patches.Blocks = Scratch.Patches;
    Patches.Capacity = RuneRoomOccupiedContact::MaxShellBlocks;
    RuneRoomOccupiedContact::EFailure GF;
    const uint64 GeometryBefore = GeometryWork.Consumed();
    if (!Input.Boundary->QueryNonpenetratingShell(Input.Initial, Input.Planes, Scratch.Query, Patches, GeometryWork, GF))
    {
        if (GF == RuneRoomOccupiedContact::EFailure::WorkLimit) { return Fail(Failure, EFailure::WorkLimit); }
        if (GF == RuneRoomOccupiedContact::EFailure::Capacity) { return Fail(Failure, EFailure::Capacity); }
        if (GF == RuneRoomOccupiedContact::EFailure::Accuracy) { return Fail(Failure, EFailure::Accuracy); }
        return Fail(Failure, EFailure::Geometry);
    }
    if (Patches.Count <= 0 || Patches.PointCount <= 0) { return Fail(Failure, EFailure::ContactRequired); }
    if (Patches.Count > RuneRoomOccupiedContact::MaxShellBlocks ||
        Patches.PointCount > RuneRoomOccupiedContact::MaxShellPointSlots) { return Fail(Failure, EFailure::Capacity); }
    if (Patches.PointCount > MaxFixedImpulsePoints) { return Fail(Failure, EFailure::WorkLimit); }
    const uint64 ResponseUnits = uint64(Patches.PointCount) * ImpactPointUnits;
    constexpr uint64 CertificateFixedUnits = 262144, CertificatePointUnits = 262144;
    const uint64 CertificateUnits = CertificateFixedUnits + uint64(Patches.PointCount) * CertificatePointUnits;
    if (!ImpactCharge(ResponseUnits, IntegrationUsed, Failure) ||
        !ImpactCharge(CertificateUnits, IntegrationUsed, Failure)) { return false; }
    bool Touching = false;
    for (int32 P = 0; P < 6; ++P)
    {
        const auto Status = Patches.Binding.Planes[P].Status;
        Touching |= Status == RuneRoomOccupiedContact::EGapStatus::Touching;
        if (Status != RuneRoomOccupiedContact::EGapStatus::Touching &&
            Status != RuneRoomOccupiedContact::EGapStatus::Separated) { return Fail(Failure, EFailure::Geometry); }
    }
    if (!Touching) { return Fail(Failure, EFailure::ContactRequired); }
    for (int32 B = 0; B < Patches.Count; ++B)
    {
        auto& Block = Scratch.Patches[B];
        if (Block.Plane >= 6 || Block.Normal != -Input.Planes[Block.Plane].Inward)
        { return Fail(Failure, EFailure::Geometry); }
        Block.Normal = -Block.Normal;
    }
    FImpactResult Candidate;
    Candidate.End = Input.Initial;
    Candidate.ReferenceM = ReferenceM;
    const auto& Mass = Input.Boundary->Mass();
    RuneRoomRigidBody::EFailure RF;
    RuneRoomRigidBody::FEnergy Before, After;
    RuneRoomRigidBody::FTensor Tensor;
    if (!RuneRoomRigidBody::Energy(Mass, Input.Initial, FVector3d::ZeroVector, Before, RF) ||
        !RuneRoomRigidBody::RotateTensor(Mass.BodyInertia, Input.Initial.QBodyToWorld, Tensor, RF))
    { return Fail(Failure, RigidFailure(RF)); }
    int32 Index = 0;
    for (int32 B = 0; B < Patches.Count; ++B)
    {
        const auto& Block = Patches.Blocks[B];
        const auto& Profile = Block.Material.Profile;
        if (Block.Count < 1 || Block.Count > 4 || Block.Plane >= 6 || Block.Normal != Input.Planes[Block.Plane].Inward ||
            Block.PlaneOffsetM != Input.Planes[Block.Plane].Offset || !FMath::IsFinite(Profile.Friction) || Profile.Friction < 0 ||
            !FMath::IsFinite(Profile.Restitution) || Profile.Restitution < 0 || Profile.Restitution > 1 ||
            !FMath::IsFinite(Profile.SpecificHeat) || Profile.SpecificHeat <= 0) { return Fail(Failure, EFailure::InvalidInput); }
        for (int32 P = 0; P < Block.Count; ++P)
        {
            if (Index >= Patches.PointCount) { return Fail(Failure, EFailure::Capacity); }
            const auto& Point = Block.Points[P];
            const auto& Lattice = Input.Boundary->Lattice();
            const FIntVector D = Lattice.Dimensions();
            for (int32 A = 0; A < 3; ++A)
            {
                if (Point.LatticeCorner[A] < 0 || Point.LatticeCorner[A] > D[A]) { return Fail(Failure, EFailure::Accuracy); }
                const double Local = (Lattice.OriginMeters()[A] + double(Point.LatticeCorner[A]) * Lattice.CellSizeMeters()[A]) - Mass.COMLocalM[A];
                const double Rounded = Input.Initial.COMWorldM[A] + Local;
                if (!FMath::IsFinite(Point.LowerM[A]) || !FMath::IsFinite(Point.UpperM[A]) ||
                    !FMath::IsFinite(Rounded) || Point.PositionM[A] != Rounded ||
                    Point.LowerM[A] > Rounded || Point.UpperM[A] < Rounded)
                { return Fail(Failure, EFailure::Accuracy); }
            }
            if (Point.SignedGapM != 0)
            { return Fail(Failure, EFailure::Accuracy); }
            FVector3d Velocity;
            if (!ImpactVelocity(Mass, Input.Initial, Point.PositionM, Velocity, Failure)) { return false; }
            Scratch.Points[Index] = FImpactPoint{};
            const double VN = FVector3d::DotProduct(Velocity, Block.Normal);
            Scratch.Points[Index++].TargetMs = VN < -0.2 ? -Profile.Restitution * VN : 0;
        }
    }
    if (Index != Patches.PointCount) { return Fail(Failure, EFailure::Capacity); }
    RuneRoomRigidBody::FSum AppliedWork;
    for (int32 Pass = 0; Pass < RuneRoomContact::SolverIterations; ++Pass)
    {
        Index = 0;
        for (int32 B = 0; B < Patches.Count; ++B)
        {
            const auto& Block = Patches.Blocks[B];
            FVector3d U, V;
            ImpactBasis(Block.Normal, U, V);
            for (int32 P = 0; P < Block.Count; ++P, ++Index)
            {
                auto& Acc = Scratch.Points[Index];
                const FVector3d Point = Block.Points[P].PositionM, R = Point - Input.Initial.COMWorldM;
                FVector3d Velocity, RN, RU, RV;
                if (!ImpactVelocity(Mass, Candidate.End, Point, Velocity, Failure) ||
                    !ImpactResponse(Mass, Tensor, R, Block.Normal, RN, Failure)) { return false; }
                const double KN = FVector3d::DotProduct(Block.Normal, RN);
                if (!FMath::IsFinite(KN) || KN <= 0) { return Fail(Failure, EFailure::Conditioning); }
                const double NewN = FMath::Max(0.0, Acc.NormalNs + (Acc.TargetMs - FVector3d::DotProduct(Velocity, Block.Normal)) / KN);
                if (!FMath::IsFinite(NewN)) { return Fail(Failure, EFailure::Accuracy); }
                if (!ImpactApply(Mass, Point, Block.Normal * (NewN - Acc.NormalNs), Candidate.End, AppliedWork, Failure)) { return false; }
                Acc.NormalNs = NewN;
                if (!ImpactVelocity(Mass, Candidate.End, Point, Velocity, Failure) ||
                    !ImpactResponse(Mass, Tensor, R, U, RU, Failure) || !ImpactResponse(Mass, Tensor, R, V, RV, Failure)) { return false; }
                const double A = FVector3d::DotProduct(U, RU), D = FVector3d::DotProduct(V, RV);
                const double C = 0.5 * (FVector3d::DotProduct(U, RV) + FVector3d::DotProduct(V, RU)), Det = A * D - C * C;
                if (!FMath::IsFinite(Det) || A <= 0 || D <= 0 || Det <= A * D / RuneRoomRigidBody::MaxCondition)
                { return Fail(Failure, EFailure::Conditioning); }
                double TU = Acc.TangentUNs + (-D * FVector3d::DotProduct(Velocity, U) + C * FVector3d::DotProduct(Velocity, V)) / Det;
                double TV = Acc.TangentVNs + (C * FVector3d::DotProduct(Velocity, U) - A * FVector3d::DotProduct(Velocity, V)) / Det;
                const double Norm = FMath::Sqrt(TU * TU + TV * TV), Limit = Block.Material.Profile.Friction * NewN;
                if (!FMath::IsFinite(Norm) || !FMath::IsFinite(Limit)) { return Fail(Failure, EFailure::Accuracy); }
                if (Norm > Limit && Norm > 0) { TU *= Limit / Norm; TV *= Limit / Norm; }
                if (!ImpactApply(Mass, Point, U * (TU - Acc.TangentUNs) + V * (TV - Acc.TangentVNs), Candidate.End, AppliedWork, Failure)) { return false; }
                Acc.TangentUNs = TU;
                Acc.TangentVNs = TV;
            }
        }
    }
    FVector3d WA, WB;
    if (!RuneRoomRigidBody::Energy(Mass, Candidate.End, FVector3d::ZeroVector, After, RF) ||
        !RuneRoomRigidBody::Omega(Mass, Input.Initial, WA, RF) || !RuneRoomRigidBody::Omega(Mass, Candidate.End, WB, RF))
    { return Fail(Failure, RigidFailure(RF)); }
    RuneRoomRigidBody::FSum JSum[3], LSum[3], NetWork, FrictionWork, ActivityP, ActivityL;
    Index = 0;
    for (int32 B = 0; B < Patches.Count; ++B)
    {
        const auto& Block = Patches.Blocks[B];
        FVector3d U, V;
        ImpactBasis(Block.Normal, U, V);
        for (int32 P = 0; P < Block.Count; ++P, ++Index)
        {
            const auto& Acc = Scratch.Points[Index];
            const FVector3d Point = Block.Points[P].PositionM, R = Point - Input.Initial.COMWorldM;
            const FVector3d Velocity = Candidate.End.VelocityMs + FVector3d::CrossProduct(WB, R);
            const double VN = FVector3d::DotProduct(Velocity, Block.Normal);
            const FVector3d VT = Velocity - Block.Normal * VN;
            const FVector3d JT = U * Acc.TangentUNs + V * Acc.TangentVNs;
            const double Norm = JT.Size(), Speed = VT.Size(), Limit = Block.Material.Profile.Friction * Acc.NormalNs;
            if (!Finite(Velocity) || !FMath::IsFinite(Norm) || !FMath::IsFinite(Speed) || !FMath::IsFinite(Limit) ||
                Acc.NormalNs < 0 || Norm - Limit > 1.e-12 || VN < Acc.TargetMs - 1.e-8 ||
                (Acc.NormalNs > 1.e-8 && FMath::Abs(VN - Acc.TargetMs) > 1.e-8))
            { return Fail(Failure, EFailure::Convergence); }
            if (Speed > 1.e-8 && (JT + VT * (Limit / Speed)).Size() > 1.e-12)
            { return Fail(Failure, EFailure::Convergence); }
            const FVector3d J = Block.Normal * Acc.NormalNs + JT;
            Scratch.FixedPoints[Index].PositionM = { Block.Points[P].LowerM, Block.Points[P].UpperM };
            Scratch.FixedPoints[Index].ImpulseNs = J;
            Scratch.FixedPoints[Index].TangentImpulseNs = JT;
            const FVector3d Torque = FVector3d::CrossProduct(Point - ReferenceM, J);
            const FVector3d MidVelocity = (Input.Initial.VelocityMs + Candidate.End.VelocityMs + FVector3d::CrossProduct(WA + WB, R)) * 0.5;
            if (!Finite(J) || !Finite(Torque) || !Finite(MidVelocity) || !NetWork.Add(FVector3d::DotProduct(J, MidVelocity)) ||
                !FrictionWork.Add(FVector3d::DotProduct(JT, MidVelocity)) || !ActivityP.Add(J.Size()) || !ActivityL.Add(Torque.Size()))
            { return Fail(Failure, EFailure::Accuracy); }
            for (int32 A = 0; A < 3; ++A)
            {
                if (!JSum[A].Add(-J[A]) || !LSum[A].Add(-Torque[A])) { return Fail(Failure, EFailure::Accuracy); }
            }
        }
    }
    Candidate.ShellImpulseNs = FVector3d(JSum[0].Total(), JSum[1].Total(), JSum[2].Total());
    Candidate.ShellAngularImpulseNms = FVector3d(LSum[0].Total(), LSum[1].Total(), LSum[2].Total());
    const FVector3d DP = (Candidate.End.VelocityMs - Input.Initial.VelocityMs) * Mass.MassKg;
    const FVector3d DL = Candidate.End.AngularMomentumWorld - Input.Initial.AngularMomentumWorld +
        FVector3d::CrossProduct(Input.Initial.COMWorldM - ReferenceM, DP);
    const double Translation = 0.5 * Mass.MassKg * FVector3d::DotProduct(Candidate.End.VelocityMs - Input.Initial.VelocityMs,
        Candidate.End.VelocityMs + Input.Initial.VelocityMs);
    const double Spin = 0.5 * FVector3d::DotProduct(Candidate.End.AngularMomentumWorld - Input.Initial.AngularMomentumWorld, WA + WB);
    const double DeltaK = Translation + Spin;
    const double EnergyGate = 0.01 + 1.e-8 * FMath::Max(1.0, FMath::Abs(Translation) + FMath::Abs(Spin));
    Candidate.KineticBeforeJ = Before.MechanicalJ();
    Candidate.KineticAfterJ = After.MechanicalJ();
    Candidate.ImpulseWorkJ = AppliedWork.Total();
    Candidate.EnergyResidualJ = Candidate.KineticAfterJ - Candidate.KineticBeforeJ - DeltaK;
    if (!Finite(DP) || !Finite(DL) || !Finite(Candidate.ShellImpulseNs) || !Finite(Candidate.ShellAngularImpulseNms) ||
        !FMath::IsFinite(DeltaK) || !FMath::IsFinite(EnergyGate) || !FMath::IsFinite(Candidate.EnergyResidualJ) ||
        !FMath::IsFinite(AppliedWork.Total()) || !FMath::IsFinite(NetWork.Total()) || !FMath::IsFinite(FrictionWork.Total()) ||
        !FMath::IsFinite(ActivityP.Total()) || !FMath::IsFinite(ActivityL.Total()) || DeltaK > 0 ||
        FrictionWork.Total() > 0 || Candidate.KineticAfterJ > Candidate.KineticBeforeJ ||
        FMath::Abs(Candidate.EnergyResidualJ) > EnergyGate ||
        FMath::Abs(AppliedWork.Total() - DeltaK) > EnergyGate || FMath::Abs(NetWork.Total() - DeltaK) > EnergyGate ||
        (DP + Candidate.ShellImpulseNs).Size() > 1.e-8 + 1.e-6 * ActivityP.Total() ||
        (DL + Candidate.ShellAngularImpulseNms).Size() > 1.e-8 + 1.e-6 * ActivityL.Total() ||
        Candidate.End.COMWorldM != Input.Initial.COMWorldM || Candidate.End.QBodyToWorld != Input.Initial.QBodyToWorld)
    { return Fail(Failure, EFailure::Conservation); }
    if (!EncloseFixedImpulseConstruction(Mass, Input.Initial, Candidate.End, WB, ReferenceM,
        Scratch.FixedPoints, Patches.PointCount, Scratch.FixedPointBounds, IntegrationUsed,
        Scratch.FixedBounds, Failure)) { return false; }
    FInverseEnclosure RoundedInverse;
    const FVectorEnclosure RoundedL = { Candidate.End.AngularMomentumWorld, Candidate.End.AngularMomentumWorld };
    if (!EncloseTensorInverse(Mass.BodyInertia, &RoundedL, IntegrationUsed, RoundedInverse, Failure)) { return false; }
    const auto Scalar = [](const FScalarEnclosure& X) { return FInterval(X.Lower, X.Upper); };
    const auto Component = [](const FVectorEnclosure& X, int32 A) { return FInterval(X.Lower[A], X.Upper[A]); };
    const auto AbsUpper = [](FInterval X) { return FMath::Max(FMath::Abs(X.Lo), FMath::Abs(X.Hi)); };
    const auto Norm = [&](const FInterval* X)
    {
        FInterval Squares(0);
        for (int32 A = 0; A < 3; ++A)
        {
            if (!X[A].Valid()) { return Invalid(); }
            const double Lower = X[A].Lo <= 0 && X[A].Hi >= 0 ? 0 :
                FMath::Min(FMath::Abs(X[A].Lo), FMath::Abs(X[A].Hi));
            const double Upper = AbsUpper(X[A]);
            Squares = Add(Squares, FInterval(FMath::Max(0.0, Mul(FInterval(Lower), FInterval(Lower)).Lo),
                Mul(FInterval(Upper), FInterval(Upper)).Hi));
        }
        if (!Squares.Valid()) { return Invalid(); }
        const double Lower = Squares.Lo <= 0 ? 0 : Down(FMath::Sqrt(Squares.Lo));
        const double Upper = Up(FMath::Sqrt(FMath::Max(0.0, Squares.Hi)));
        if (!FMath::IsFinite(Lower) || !FMath::IsFinite(Upper) || Lower < 0 ||
            (Lower > 0 && Mul(FInterval(Lower), FInterval(Lower)).Hi > Squares.Lo) ||
            Mul(FInterval(Upper), FInterval(Upper)).Lo < Squares.Hi) { return Invalid(); }
        return FInterval(Lower, Upper);
    };
    FInterval CertifiedActivityP(0), CertifiedActivityL(0), RoundedFrictionWork(0);
    Index = 0;
    for (int32 B = 0; B < Patches.Count; ++B)
    {
        const auto& Block = Patches.Blocks[B];
        const int32 Axis = Block.Plane / 2;
        const double Sign = Block.Normal[Axis];
        const double Mu = Block.Material.Profile.Friction, Restitution = Block.Material.Profile.Restitution;
        for (int32 P = 0; P < Block.Count; ++P, ++Index)
        {
            const auto& Bounds = Scratch.FixedPointBounds[Index];
            const auto& Acc = Scratch.Points[Index];
            const auto& Fixed = Scratch.FixedPoints[Index];
            const FInterval InitialVN = Mul(FInterval(Sign), Component(Bounds.InitialVelocityMs, Axis));
            FInterval FinalV[3], R[3], DeltaW[3];
            for (int32 A = 0; A < 3; ++A)
            {
                R[A] = Sub(Component(Fixed.PositionM, A), FInterval(Input.Initial.COMWorldM[A]));
                DeltaW[A] = Sub(Component(RoundedInverse.Solution, A), Component(Scratch.FixedBounds.FinalOmegaRadS, A));
            }
            for (int32 A = 0; A < 3; ++A)
            {
                const int32 C = (A + 1) % 3, D = (A + 2) % 3;
                const FInterval ExactV = Component(Bounds.FinalVelocityMs, A);
                const FInterval RoundedV = Add(Add(ExactV, Component(Scratch.FixedBounds.VelocityResidualMs, A)),
                    Sub(Mul(DeltaW[C], R[D]), Mul(DeltaW[D], R[C])));
                if (!RoundedV.Valid()) { return Fail(Failure, EFailure::Accuracy); }
                FinalV[A] = FInterval(FMath::Min(ExactV.Lo, RoundedV.Lo), FMath::Max(ExactV.Hi, RoundedV.Hi));
            }
            const FInterval FinalVN = Mul(FInterval(Sign), FinalV[Axis]);
            FInterval Target(0);
            if (InitialVN.Lo < -0.2)
            {
                Target = Mul(FInterval(-Restitution), FInterval(InitialVN.Lo, FMath::Min(InitialVN.Hi, -0.2)));
                if (InitialVN.Hi >= -0.2) { Target.Lo = FMath::Min(0.0, Target.Lo); Target.Hi = FMath::Max(0.0, Target.Hi); }
            }
            const FInterval NormalResidual = Sub(FinalVN, Target);
            const FInterval Limit = Mul(FInterval(Mu), FInterval(Acc.NormalNs));
            FInterval VT[3], JT[3];
            for (int32 A = 0; A < 3; ++A)
            {
                VT[A] = A == Axis ? FInterval(0) : FinalV[A];
                JT[A] = FInterval(Fixed.TangentImpulseNs[A]);
                RoundedFrictionWork = Add(RoundedFrictionWork, Mul(JT[A],
                    Mul(FInterval(0.5), Add(Component(Bounds.InitialVelocityMs, A), FinalV[A]))));
            }
            FInterval J[3], S[3], Torque[3];
            for (int32 A = 0; A < 3; ++A)
            {
                J[A] = FInterval(Fixed.ImpulseNs[A]);
                S[A] = Sub(Component(Fixed.PositionM, A), FInterval(ReferenceM[A]));
            }
            for (int32 A = 0; A < 3; ++A)
            {
                const int32 C = (A + 1) % 3, D = (A + 2) % 3;
                Torque[A] = Sub(Mul(S[C], J[D]), Mul(S[D], J[C]));
            }
            CertifiedActivityP = Add(CertifiedActivityP, Norm(J));
            CertifiedActivityL = Add(CertifiedActivityL, Norm(Torque));
            const FInterval Speed = Norm(VT), ImpulseNorm = Norm(JT);
            if (!InitialVN.Valid() || !Target.Valid() || !NormalResidual.Valid() || !Limit.Valid() ||
                !Speed.Valid() || !ImpulseNorm.Valid() || NormalResidual.Lo < -1.e-8 ||
                (Acc.NormalNs > 1.e-8 && AbsUpper(NormalResidual) > 1.e-8) ||
                Sub(ImpulseNorm, Limit).Hi > 1.e-12) { return Fail(Failure, EFailure::Accuracy); }
            if (Speed.Hi > 1.e-8)
            {
                if (Speed.Lo <= 1.e-8) { return Fail(Failure, EFailure::Accuracy); }
                const FInterval Scale = DividePositive(Limit, Speed);
                FInterval Slip[3];
                for (int32 A = 0; A < 3; ++A) { Slip[A] = Add(JT[A], Mul(VT[A], Scale)); }
                const FInterval SlipNorm = Norm(Slip);
                if (!SlipNorm.Valid() || SlipNorm.Hi > 1.e-12) { return Fail(Failure, EFailure::Accuracy); }
            }
        }
    }
    const auto& Bounds = Scratch.FixedBounds;
    FInterval MomentumResidual[3], AngularResidual[3], OmegaResidual[3];
    FInterval RoundedKinetic(0), OmegaEnergyError(0);
    for (int32 A = 0; A < 3; ++A)
    {
        MomentumResidual[A] = Mul(FInterval(Mass.MassKg), Component(Bounds.VelocityResidualMs, A));
        AngularResidual[A] = Component(Bounds.AngularMomentumResidualNms, A);
        const FInterval RoundedW = Component(RoundedInverse.Solution, A);
        OmegaResidual[A] = Sub(RoundedW, Component(Bounds.FinalOmegaRadS, A));
        RoundedKinetic = Add(RoundedKinetic, Add(Mul(FInterval(Mass.MassKg),
            Mul(FInterval(Candidate.End.VelocityMs[A]), FInterval(Candidate.End.VelocityMs[A]))),
            Mul(FInterval(Candidate.End.AngularMomentumWorld[A]), RoundedW)));
        OmegaEnergyError = Add(OmegaEnergyError, Mul(FInterval(Candidate.End.AngularMomentumWorld[A]),
            Component(Bounds.OmegaResidualRadS, A)));
    }
    FInterval ReferenceTorque[3];
    for (int32 A = 0; A < 3; ++A)
    {
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        ReferenceTorque[A] = Sub(Mul(Sub(FInterval(Input.Initial.COMWorldM[B]), FInterval(ReferenceM[B])), MomentumResidual[C]),
            Mul(Sub(FInterval(Input.Initial.COMWorldM[C]), FInterval(ReferenceM[C])), MomentumResidual[B]));
        AngularResidual[A] = Add(AngularResidual[A], ReferenceTorque[A]);
    }
    const FInterval PError = Norm(MomentumResidual), LError = Norm(AngularResidual), WError = Norm(OmegaResidual);
    const FInterval PGate = Add(FInterval(1.e-8), Mul(FInterval(1.e-6),
        FInterval(FMath::Min(ActivityP.Total(), FMath::Max(0.0, CertifiedActivityP.Lo)))));
    const FInterval LGate = Add(FInterval(1.e-8), Mul(FInterval(1.e-6),
        FInterval(FMath::Min(ActivityL.Total(), FMath::Max(0.0, CertifiedActivityL.Lo)))));
    FInterval ShellPError[3], ShellLError[3];
    for (int32 A = 0; A < 3; ++A)
    {
        ShellPError[A] = Add(Mul(FInterval(Mass.MassKg),
            Sub(FInterval(Candidate.End.VelocityMs[A]), FInterval(Input.Initial.VelocityMs[A]))),
            Component(Bounds.ShellImpulseNs, A));
        ShellLError[A] = Add(Sub(FInterval(Candidate.End.AngularMomentumWorld[A]),
            FInterval(Input.Initial.AngularMomentumWorld[A])), Component(Bounds.ShellAngularImpulseNms, A));
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        const FInterval DPB = Mul(FInterval(Mass.MassKg), Sub(FInterval(Candidate.End.VelocityMs[B]), FInterval(Input.Initial.VelocityMs[B])));
        const FInterval DPC = Mul(FInterval(Mass.MassKg), Sub(FInterval(Candidate.End.VelocityMs[C]), FInterval(Input.Initial.VelocityMs[C])));
        ShellLError[A] = Add(ShellLError[A],
            Sub(Mul(Sub(FInterval(Input.Initial.COMWorldM[B]), FInterval(ReferenceM[B])), DPC),
                Mul(Sub(FInterval(Input.Initial.COMWorldM[C]), FInterval(ReferenceM[C])), DPB)));
    }
    const FInterval ShellPResidual = Norm(ShellPError), ShellLResidual = Norm(ShellLError);
    for (int32 A = 0; A < 3; ++A)
    {
        ShellPError[A] = Sub(FInterval(Candidate.ShellImpulseNs[A]), Component(Bounds.ShellImpulseNs, A));
        ShellLError[A] = Sub(FInterval(Candidate.ShellAngularImpulseNms[A]), Component(Bounds.ShellAngularImpulseNms, A));
    }
    const FInterval PublishedPError = Norm(ShellPError), PublishedLError = Norm(ShellLError);
    const FInterval ExactDelta = Scalar(Bounds.KineticChangeJ), ExactWork = Scalar(Bounds.MidpointWorkJ);
    const FInterval ExactFriction = Scalar(Bounds.TangentMidpointWorkJ);
    RoundedKinetic = Mul(FInterval(0.5), RoundedKinetic);
    OmegaEnergyError = Mul(FInterval(0.5), OmegaEnergyError);
    const FInterval RoundedDelta = Sub(RoundedKinetic, Scalar(Bounds.KineticBeforeJ));
    const FInterval ConstructionEnergyError = Sub(RoundedKinetic, Scalar(Bounds.KineticAfterJ));
    const FInterval CandidateEnergyError = Sub(FInterval(Candidate.KineticAfterJ), RoundedKinetic);
    const FInterval InitialEnergyError = Sub(FInterval(Candidate.KineticBeforeJ), Scalar(Bounds.KineticBeforeJ));
    const FInterval WorkError = Sub(FInterval(AppliedWork.Total()), ExactWork);
    const FInterval NetWorkError = Sub(FInterval(NetWork.Total()), ExactWork);
    const double CertifiedEnergyGate = FMath::Min(EnergyGate, Down(0.01));
    if (!CertifiedActivityP.Valid() || !CertifiedActivityL.Valid() || !RoundedFrictionWork.Valid() || RoundedFrictionWork.Hi > 0 ||
        !PError.Valid() || !LError.Valid() || !WError.Valid() || !PGate.Valid() || !LGate.Valid() ||
        !PublishedPError.Valid() || !PublishedLError.Valid() || PublishedPError.Hi > PGate.Lo || PublishedLError.Hi > LGate.Lo ||
        !ShellPResidual.Valid() || !ShellLResidual.Valid() || PError.Hi > PGate.Lo || LError.Hi > LGate.Lo ||
        ShellPResidual.Hi > PGate.Lo || ShellLResidual.Hi > LGate.Lo ||
        !ExactDelta.Valid() || !ExactWork.Valid() || !ExactFriction.Valid() || ExactDelta.Hi > 0 || ExactFriction.Hi > 0 ||
        !RoundedDelta.Valid() || RoundedDelta.Hi > 0 || !ConstructionEnergyError.Valid() || !OmegaEnergyError.Valid() ||
        AbsUpper(ConstructionEnergyError) > CertifiedEnergyGate || AbsUpper(OmegaEnergyError) > CertifiedEnergyGate ||
        AbsUpper(Sub(RoundedDelta, ExactWork)) > CertifiedEnergyGate ||
        AbsUpper(Sub(FInterval(AppliedWork.Total()), RoundedDelta)) > CertifiedEnergyGate ||
        !CandidateEnergyError.Valid() || !InitialEnergyError.Valid() || !WorkError.Valid() || !NetWorkError.Valid() ||
        AbsUpper(CandidateEnergyError) > CertifiedEnergyGate || AbsUpper(InitialEnergyError) > CertifiedEnergyGate ||
        AbsUpper(WorkError) > CertifiedEnergyGate || AbsUpper(NetWorkError) > CertifiedEnergyGate ||
        AbsUpper(Scalar(Bounds.WorkKineticResidualJ)) > CertifiedEnergyGate ||
        AbsUpper(Sub(FInterval(FrictionWork.Total()), ExactFriction)) > CertifiedEnergyGate ||
        AbsUpper(Sub(FInterval(DeltaK), ExactDelta)) > CertifiedEnergyGate)
    { return Fail(Failure, EFailure::Accuracy); }
    Candidate.DissipationJ = FMath::Min(FMath::Min(-DeltaK, Candidate.KineticBeforeJ - Candidate.KineticAfterJ),
        FMath::Min(-ExactDelta.Hi, -RoundedDelta.Hi));
    Candidate.UnroutedHeatJ = Candidate.DissipationJ;
    const FInterval HeatResidual = Add(ExactDelta, FInterval(Candidate.UnroutedHeatJ));
    const FInterval RoundedHeatResidual = Add(RoundedDelta, FInterval(Candidate.UnroutedHeatJ));
    if (!HeatResidual.Valid() || !RoundedHeatResidual.Valid() || Candidate.UnroutedHeatJ < 0 ||
        AbsUpper(HeatResidual) > CertifiedEnergyGate || AbsUpper(RoundedHeatResidual) > CertifiedEnergyGate)
    { return Fail(Failure, EFailure::Accuracy); }
    Candidate.ExactKineticChangeJ = Bounds.KineticChangeJ;
    Candidate.ExactImpulseWorkJ = Bounds.MidpointWorkJ;
    Candidate.ExactFrictionWorkJ = Bounds.TangentMidpointWorkJ;
    Candidate.UnassignedHeatJ = { FMath::Max(0.0, FMath::Min(-HeatResidual.Hi, -RoundedHeatResidual.Hi)),
        FMath::Max(0.0, FMath::Max(-HeatResidual.Lo, -RoundedHeatResidual.Lo)) };
    Candidate.MomentumErrorUpperNs = FMath::Max(PError.Hi, ShellPResidual.Hi);
    Candidate.AngularErrorUpperNms = FMath::Max(LError.Hi, ShellLResidual.Hi);
    Candidate.OmegaErrorUpperRadS = WError.Hi;
    Candidate.FrictionWorkJ = FrictionWork.Total();
    Candidate.Binding = Patches.Binding;
    Candidate.Blocks = Patches.Count;
    Candidate.Points = Patches.PointCount;
    Candidate.Passes = RuneRoomContact::SolverIterations;
    Candidate.GeometryUnits = GeometryWork.Consumed() - GeometryBefore;
    Candidate.IntegrationUnits = ImpactFixedUnits + ResponseUnits + CertificateUnits +
        Bounds.IntegrationUnits + RoundedInverse.IntegrationUnits;
    Candidate.bExactConstructionAdmitted = true;
    Candidate.bEnergyAudited = true;
    Out = Candidate;
    Failure = EFailure::None;
    return true;
#endif
}

bool SolveImpact(const FInput& Input, const FVector3d& ReferenceM, FImpactScratch& Scratch,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FImpactResult& Out, EFailure& Failure)
{
    return StageImpactCandidate(Input, ReferenceM, Scratch, GeometryWork, IntegrationUsed, Out, Failure);
}

bool StageStep(const FInput& Input, const FSettings& Settings,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FResult& Out, EFailure& Failure)
{
    constexpr uint64 Reservation = AdmissionAndMotionUnits + AdvanceFreeUnits + EnergyAuditUnits + PublicationUnits;
    static_assert(Reservation <= IntegrationWorkLimit, "I59 integration tariff must fit the frozen ledger");
    if (IntegrationUsed > IntegrationWorkLimit || Reservation > IntegrationWorkLimit - IntegrationUsed)
    { return Fail(Failure, EFailure::WorkLimit); }
    IntegrationUsed += Reservation;
    if (Input.BodyCount != 1 || Input.Branch == EBranch::Pair)
    { return Fail(Failure, EFailure::PairNotImplemented); }
    if (Input.Branch == EBranch::Impact) { return Fail(Failure, EFailure::ImpactNotImplemented); }
    if (Input.Branch == EBranch::Sustained) { return Fail(Failure, EFailure::SustainedNotImplemented); }
    if (Input.Branch != EBranch::SeparatedFlight || !Input.Boundary ||
        !FMath::IsFinite(Settings.H) || Settings.H <= 0 || Settings.H > RuneRoomSI::Step ||
        !Finite(Settings.GravityMs2) || !Finite(Input.Initial.COMWorldM) ||
        !Finite(Input.Initial.VelocityMs) || !Finite(Input.Initial.AngularMomentumWorld))
    { return Fail(Failure, EFailure::InvalidInput); }
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
    return Fail(Failure, EFailure::Geometry);
#else
    if (!IntervalEnvironment()) { return Fail(Failure, EFailure::Geometry); }
    const bool TightIdentity = NoSpinIdentity(Input.Initial);
    double Travel = 0;
    if (!TranslationBound(Input.Initial, Settings, Travel))
    { return Fail(Failure, EFailure::TemporalResolution); }
    RuneRoomOccupiedContact::FShellSeparation Separation;
    RuneRoomOccupiedContact::EFailure GeometryFailure = RuneRoomOccupiedContact::EFailure::None;
    const uint64 GeometryBefore = GeometryWork.Consumed();
    if (!Input.Boundary->ShellSeparationBounds(Input.Initial, Input.Planes, GeometryWork, Separation, GeometryFailure))
    {
        if (GeometryFailure == RuneRoomOccupiedContact::EFailure::WorkLimit)
        { return Fail(Failure, EFailure::WorkLimit); }
        if (GeometryFailure == RuneRoomOccupiedContact::EFailure::Accuracy ||
            GeometryFailure == RuneRoomOccupiedContact::EFailure::UnsupportedOverlap)
        { return Fail(Failure, EFailure::ContactRequired); }
        return Fail(Failure, EFailure::Geometry);
    }
    double OrientationTravel = 0, FutureGap[6] = {};
    if (!TightIdentity && !UniversalRotationBounds(Input, Settings, OrientationTravel, FutureGap))
    { return Fail(Failure, EFailure::TemporalResolution); }
    const FInterval TotalTravel = TightIdentity ? FInterval(Travel) : Add(FInterval(Travel), FInterval(OrientationTravel));
    if (!TotalTravel.Valid()) { return Fail(Failure, EFailure::TemporalResolution); }
    FResult Candidate;
    for (int32 Plane = 0; Plane < 6; ++Plane)
    {
        if (Separation.Planes[Plane].Status != RuneRoomOccupiedContact::EGapStatus::Separated ||
            !FMath::IsFinite(Separation.Planes[Plane].LowerM) || Separation.Planes[Plane].LowerM <= 0)
        { return Fail(Failure, EFailure::ContactRequired); }
        FInterval NormalLength(0);
        for (int32 Axis = 0; Axis < 3; ++Axis)
        {
            NormalLength = Add(NormalLength, FInterval(FMath::Abs(Input.Planes[Plane].Inward[Axis])));
        }
        const FInterval Loss = Mul(NormalLength, TotalTravel);
        const FInterval Gap = Sub(FInterval(Separation.Planes[Plane].LowerM), Loss);
        if (!Gap.Valid() || Gap.Lo <= 0 || (!TightIdentity && FutureGap[Plane] <= 0))
        { return Fail(Failure, EFailure::TemporalResolution); }
        Candidate.WholeIntervalLowerGap[Plane] = TightIdentity ? Gap.Lo : FMath::Min(Gap.Lo, FutureGap[Plane]);
    }
    RuneRoomRigidBody::EFailure KernelFailure = RuneRoomRigidBody::EFailure::None;
    const RuneRoomRigidBody::FMassProperties& Mass = Input.Boundary->Mass();
    if (!RuneRoomRigidBody::AdvanceFree(Mass, Input.Initial, Settings.GravityMs2, Settings.H,
        Candidate.End, KernelFailure)) { return Fail(Failure, RigidFailure(KernelFailure)); }
    if (TightIdentity && !NoSpinIdentity(Candidate.End)) { return Fail(Failure, EFailure::UnsupportedMotion); }
    RuneRoomRigidBody::FEnergy Before, After;
    if (!RuneRoomRigidBody::Energy(Mass, Input.Initial, Settings.GravityMs2, Before, KernelFailure) ||
        !RuneRoomRigidBody::Energy(Mass, Candidate.End, Settings.GravityMs2, After, KernelFailure))
    { return Fail(Failure, RigidFailure(KernelFailure)); }
    Candidate.FreeFlightResidualJ = After.MechanicalJ() - Before.MechanicalJ();
    const double AffectedJ = FMath::Max(FMath::Abs(Before.MechanicalJ()), FMath::Abs(After.MechanicalJ()));
    if (!RuneRoomSI::IncrementalEnergyValid(Candidate.FreeFlightResidualJ, AffectedJ))
    { return Fail(Failure, EFailure::Conservation); }
    Candidate.AdvancedSeconds = Settings.H;
    Candidate.TranslationTravelUpperM = Travel;
    Candidate.OrientationTravelUpperM = OrientationTravel;
    Candidate.GeometryUnits = GeometryWork.Consumed() - GeometryBefore;
    Candidate.IntegrationUnits = Reservation;
    Candidate.bWholeIntervalSeparated = true;
    Candidate.bFullStep = true;
    Candidate.bNoSpinIdentityRegime = TightIdentity;
    Candidate.bUniversalRotationRegime = !TightIdentity;
    Candidate.bEnergyAudited = true;
    Out = Candidate;
    Failure = EFailure::None;
    return true;
#endif
}
}
