#include "RuneRoomStaticSupport.h"

#include "RunePhysicsRoomSI.h"
#include <limits>

namespace RuneRoomStaticSupport
{
namespace
{
bool Finite(const FVector3d& V)
{
    return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
}
bool Fail(EFailure& Failure, EFailure Why)
{
    Failure = Why;
    return false;
}
bool SameIdentity(const FQuat4d& Q)
{
    return Q.X == 0.0 && Q.Y == 0.0 && Q.Z == 0.0 && (Q.W == 1.0 || Q.W == -1.0);
}
}

bool SupportsIdentityStaticState(const RuneRoomRigidBody::FState& State, EFailure& Failure)
{
    if (!Finite(State.COMWorldM) || !Finite(State.VelocityMs) || !Finite(State.AngularMomentumWorld) ||
        !FMath::IsFinite(State.QBodyToWorld.X) || !FMath::IsFinite(State.QBodyToWorld.Y) ||
        !FMath::IsFinite(State.QBodyToWorld.Z) || !FMath::IsFinite(State.QBodyToWorld.W))
        return Fail(Failure, EFailure::NonFinite);
    if (!SameIdentity(State.QBodyToWorld)) return Fail(Failure, EFailure::UnsupportedPose);
    if (State.VelocityMs != FVector3d::ZeroVector || State.AngularMomentumWorld != FVector3d::ZeroVector)
        return Fail(Failure, EFailure::UnsupportedMotion);
    Failure = EFailure::None; return true;
}

bool ValidateRoomPlanes(const RuneRoomContact::FPlane* SixPlanes, const FVector3d& GravityMs2,
    int32& OutFloor, EFailure& Failure)
{
    if (!SixPlanes) return Fail(Failure, EFailure::InvalidInput);
    if (!Finite(GravityMs2)) return Fail(Failure, EFailure::NonFinite);
    if (GravityMs2.X != 0.0 || GravityMs2.Y != 0.0 || GravityMs2.Z >= 0.0)
        return Fail(Failure, EFailure::InvalidInput);

    for (int32 I = 0; I < 6; ++I)
    {
        const auto& P = SixPlanes[I];
        if (!Finite(P.Inward) || !FMath::IsFinite(P.Offset))
            return Fail(Failure, EFailure::NonFinite);
        if (FMath::Abs(P.Inward.SizeSquared() - 1.0) > 1.e-8)
            return Fail(Failure, EFailure::InvalidInput);
    }

    int32 Floor = INDEX_NONE;
    for (int32 I = 0; I < 6; I += 2)
    {
        const auto& A = SixPlanes[I]; const auto& B = SixPlanes[I + 1];
        const FVector3d Expected = I == 0 ? FVector3d(1,0,0) : I == 2 ? FVector3d(0,1,0) : FVector3d(0,0,1);
        const double Extent = -(A.Offset + B.Offset);
        if ((A.Inward - Expected).Size() > 1.e-12 || (B.Inward + Expected).Size() > 1.e-12 ||
            (A.Inward + B.Inward).Size() > 1.e-8 || !FMath::IsFinite(Extent) || Extent <= 0.0)
            return Fail(Failure, EFailure::InvalidInput);
        if (I == 4) Floor = I;
    }

    OutFloor = Floor;
    Failure = EFailure::None;
    return true;
}

bool SolveNormalLoads(const FVector3d* ContactPointsM, int32 Count,
    const FVector3d& COMWorldM, double RequiredNormalN, FLoadSet& Out, EFailure& Failure)
{
    if (!ContactPointsM || Count <= 0 || Count > MaxPatches || !Finite(COMWorldM) ||
        !FMath::IsFinite(RequiredNormalN))
    { return Fail(Failure, EFailure::InvalidInput); }
    if (Count > MaxLoadPoints) { return Fail(Failure, EFailure::Capacity); }
    if (RequiredNormalN <= 0) { return Fail(Failure, EFailure::Loads); }
    double X[MaxPatches], Y[MaxPatches], Load[MaxPatches];
    double MaxR2 = 0;
    for (int32 I = 0; I < Count; ++I)
    {
        if (!Finite(ContactPointsM[I])) { return Fail(Failure, EFailure::NonFinite); }
        X[I] = ContactPointsM[I].X - COMWorldM.X;
        Y[I] = ContactPointsM[I].Y - COMWorldM.Y;
        MaxR2 = FMath::Max(MaxR2, X[I]*X[I] + Y[I]*Y[I]);
        Load[I] = RequiredNormalN / double(Count);
    }
    if (!FMath::IsFinite(MaxR2)) { return Fail(Failure, EFailure::NonFinite); }
    const double Lipschitz = FMath::Max(1.0, double(Count) * (1.0 + MaxR2));
    for (int32 Iter = 0; Iter < SolverPasses; ++Iter)
    {
        double R0 = -RequiredNormalN, R1 = 0, R2 = 0;
        for (int32 I = 0; I < Count; ++I) { R0 += Load[I]; R1 -= Y[I]*Load[I]; R2 += X[I]*Load[I]; }
        for (int32 I = 0; I < Count; ++I)
        {
            Load[I] = FMath::Max(0.0, Load[I] - (R0 - Y[I]*R1 + X[I]*R2) / Lipschitz);
            if (!FMath::IsFinite(Load[I])) { return Fail(Failure, EFailure::NonFinite); }
        }
    }
    FLoadSet Candidate; Candidate.Count = Count;
    double Sum = 0, Mx = 0, My = 0;
    for (int32 I = 0; I < Count; ++I)
    {
        Candidate.PointsM[I] = ContactPointsM[I]; Candidate.LoadsN[I] = Load[I];
        Sum += Load[I]; Mx -= Y[I]*Load[I]; My += X[I]*Load[I];
    }
    Candidate.ResidualForceN = Sum - RequiredNormalN;
    Candidate.ResidualMomentNm = FMath::Sqrt(Mx*Mx + My*My);
    Candidate.WorkUnits = uint64(Count) * SolverPasses;
    const double Tol = 1.e-8 * FMath::Max(1.0, RequiredNormalN);
    if (!FMath::IsFinite(Candidate.ResidualForceN) || !FMath::IsFinite(Candidate.ResidualMomentNm) ||
        FMath::Abs(Candidate.ResidualForceN) > Tol || Candidate.ResidualMomentNm > Tol)
    { return Fail(Failure, EFailure::Loads); }
    Out = Candidate; Failure = EFailure::None; return true;
}

bool Stage(const RuneRoomOccupiedContact::FBoundary& Boundary,
    const RuneRoomRigidBody::FMassProperties& Mass,
    const RuneRoomRigidBody::FState& Initial,
    const RuneRoomContact::FPlane* SixPlanes, const FSettings& Settings,
    RuneRoomOccupiedContact::FShellQueryScratch& Scratch,
    RuneRoomOccupiedContact::FShellPatchBlock* PatchStorage, int32 PatchCapacity,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork,
    FResult& Out, EFailure& Failure)
{
    using namespace RuneRoomOccupiedContact;
    if (!SixPlanes || !PatchStorage || PatchCapacity < 0 || PatchCapacity > MaxShellBlocks ||
        PatchCapacity > MaxPatches)
    { return Fail(Failure, EFailure::InvalidInput); }
    if (!FMath::IsFinite(Settings.Dt) || !Finite(Settings.GravityMs2) ||
        !FMath::IsFinite(Mass.MassKg) || !FMath::IsFinite(Mass.VolumeM3) ||
        !Finite(Mass.COMLocalM) || !FMath::IsFinite(Mass.BodyInertia.XX) ||
        !FMath::IsFinite(Mass.BodyInertia.YY) || !FMath::IsFinite(Mass.BodyInertia.ZZ) ||
        !FMath::IsFinite(Mass.BodyInertia.XY) || !FMath::IsFinite(Mass.BodyInertia.XZ) ||
        !FMath::IsFinite(Mass.BodyInertia.YZ) || !Finite(Initial.COMWorldM) || !Finite(Initial.VelocityMs) ||
        !Finite(Initial.AngularMomentumWorld) || !FMath::IsFinite(Initial.QBodyToWorld.X) ||
        !FMath::IsFinite(Initial.QBodyToWorld.Y) || !FMath::IsFinite(Initial.QBodyToWorld.Z) ||
        !FMath::IsFinite(Initial.QBodyToWorld.W))
    { return Fail(Failure, EFailure::NonFinite); }
    if (Settings.Dt <= 0 || Mass.MassKg <= 0 || Mass.VolumeM3 <= 0)
    { return Fail(Failure, EFailure::InvalidInput); }
    RuneRoomRigidBody::EFailure MassFailure;
    if (!RuneRoomRigidBody::ValidateMass(Mass, MassFailure)) { return Fail(Failure, EFailure::InvalidInput); }
    if (!SameIdentity(Initial.QBodyToWorld)) { return Fail(Failure, EFailure::UnsupportedPose); }
    if (Initial.VelocityMs != FVector3d::ZeroVector ||
        Initial.AngularMomentumWorld != FVector3d::ZeroVector)
    { return Fail(Failure, EFailure::UnsupportedMotion); }

    // Exactly one upward floor, with strictly -Z gravity; opposing room extents are validated by the pure helper.
    int32 Floor = INDEX_NONE;
    EFailure PlaneFailure;
    if (!ValidateRoomPlanes(SixPlanes, Settings.GravityMs2, Floor, PlaneFailure))
        return Fail(Failure, PlaneFailure);
    if (Settings.Dt > RuneRoomSI::Step)
    { return Fail(Failure, EFailure::InvalidInput); }
    FShellSeparation Admission;
    RuneRoomOccupiedContact::EFailure GeometryFailure;
    if (!Boundary.ClassifyNonpenetratingShell(Initial, SixPlanes, GeometryWork, Admission, GeometryFailure))
    {
        const EFailure Mapped = GeometryFailure == RuneRoomOccupiedContact::EFailure::WorkLimit ? EFailure::WorkOverflow :
            (GeometryFailure == RuneRoomOccupiedContact::EFailure::UnsupportedOverlap ? EFailure::Overlap : EFailure::Geometry);
        return Fail(Failure, Mapped);
    }
    for (int32 I = 0; I < 6; ++I)
    {
        if (I == Floor)
        {
            if (Admission.Planes[I].Status != EGapStatus::Touching) return Fail(Failure, EFailure::Geometry);
        }
        else if (Admission.Planes[I].Status != EGapStatus::Separated)
            return Fail(Failure, Admission.Planes[I].Status == EGapStatus::Overlap ? EFailure::Overlap : EFailure::Geometry);
    }
    FShellPatchBuffer Buffer;
    Buffer.Blocks = PatchStorage; Buffer.Capacity = PatchCapacity;
    if (!Boundary.QueryNonpenetratingShell(Initial, SixPlanes, Scratch, Buffer, GeometryWork, GeometryFailure))
    {
        const EFailure Mapped = GeometryFailure == RuneRoomOccupiedContact::EFailure::Capacity ? EFailure::Capacity :
            (GeometryFailure == RuneRoomOccupiedContact::EFailure::WorkLimit ? EFailure::WorkOverflow :
             (GeometryFailure == RuneRoomOccupiedContact::EFailure::UnsupportedOverlap ? EFailure::Overlap : EFailure::Geometry));
        return Fail(Failure, Mapped);
    }
    if (Buffer.Count <= 0 || Buffer.Count > PatchCapacity || Buffer.Count > MaxPatches)
    { return Fail(Failure, EFailure::Capacity); }
    const FVector3d G = Settings.GravityMs2;
    const double Required = -Mass.MassKg * G.Z;
    if (!FMath::IsFinite(Required) || Required <= 0) { return Fail(Failure, EFailure::Loads); }
    FVector3d Points[MaxPatches];
    int32 N = 0;
    for (int32 I = 0; I < Buffer.Count; ++I)
    {
        const auto& Patch = PatchStorage[I];
        if (Patch.Count == 0 || Patch.Count > 4) { return Fail(Failure, EFailure::Geometry); }
        if (Patch.Plane != Floor) continue;
        for (uint8 P = 0; P < Patch.Count; ++P)
        {
            if (N == MaxPatches) { return Fail(Failure, EFailure::Capacity); }
            if (!Finite(Patch.Points[P].PositionM) || Patch.Points[P].SignedGapM != 0)
                return Fail(Failure, EFailure::Geometry);
            Points[N++] = Patch.Points[P].PositionM;
        }
    }
    if (N == 0 || uint64(N) * SolverPasses > MaxSolverUnits) { return Fail(Failure, EFailure::Capacity); }
    FLoadSet Loads; EFailure LoadFailure;
    if (!SolveNormalLoads(Points, N, Initial.COMWorldM, Required, Loads, LoadFailure))
        return Fail(Failure, LoadFailure);

    FResult Candidate;
    Candidate.State = Initial;
    Candidate.AdvancedSeconds = Settings.Dt;
    Candidate.SupportForceN = FVector3d(0.0, 0.0, Required * (SixPlanes[Floor].Inward.Z > 0.0 ? 1.0 : -1.0));
    Candidate.SupportMomentNm = FVector3d::ZeroVector;
    Candidate.KineticBeforeJ = Candidate.KineticAfterJ = 0;
    Candidate.PotentialBeforeJ = Mass.MassKg * FVector3d::DotProduct(-G, Initial.COMWorldM);
    Candidate.PotentialAfterJ = Candidate.PotentialBeforeJ;
    Candidate.SupportWorkJ = 0;
    Candidate.Work.GeometryUnits = GeometryWork.Consumed();
    Candidate.Work.SolverUnits = Loads.WorkUnits;
    Candidate.Work.Patches = Buffer.Count;
    Candidate.Work.LoadIterations = SolverPasses;
    Candidate.bFullStep = Candidate.bAdmissionPassed = Candidate.bGeometryPassed = true;
    Candidate.bLoadsPassed = Candidate.bEnergyPassed = true;
    if (Candidate.Work.SolverUnits > MaxSolverUnits || !FMath::IsFinite(Candidate.PotentialBeforeJ))
        return Fail(Failure, EFailure::WorkOverflow);
    Out = Candidate;
    Failure = EFailure::None;
    return true;
}
}
