#include "RuneRoomPairImpact.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
using namespace RuneRoomRigidBody;
using RuneRoomPairImpact::FResult;

FBody PairBody(const FVector3d& Position, const FVector3d& Velocity)
{
	FBody Body;
	Body.Mass.MassKg = 1;
	Body.Mass.VolumeM3 = 1;
	Body.Mass.BodyInertia = {1, 1, 1, 0, 0, 0};
	Body.State.COMWorldM = Position;
	Body.State.VelocityMs = Velocity;
	return Body;
}

bool SameState(const RuneRoomRigidBody::FState& A, const RuneRoomRigidBody::FState& B)
{
	return A.COMWorldM == B.COMWorldM && A.QBodyToWorld == B.QBodyToWorld
		&& A.VelocityMs == B.VelocityMs && A.AngularMomentumWorld == B.AngularMomentumWorld;
}

bool SameResult(const RuneRoomPairImpact::FResult& A, const RuneRoomPairImpact::FResult& B)
{
	return SameState(A.StateA, B.StateA) && SameState(A.StateB, B.StateB)
		&& A.NormalImpulseNs == B.NormalImpulseNs && A.TangentImpulseNs == B.TangentImpulseNs
		&& A.DissipationJ == B.DissipationJ;
}

bool EnergyAccounted(const FBody& A, const FBody& B, const RuneRoomPairImpact::FResult& Result)
{
	using RuneRoomRigidBody::EFailure;
	FEnergy BeforeA, BeforeB, AfterA, AfterB;
	EFailure Failure;
	if (!Energy(A.Mass, A.State, FVector3d::ZeroVector, BeforeA, Failure)
		|| !Energy(B.Mass, B.State, FVector3d::ZeroVector, BeforeB, Failure)
		|| !Energy(A.Mass, Result.StateA, FVector3d::ZeroVector, AfterA, Failure)
		|| !Energy(B.Mass, Result.StateB, FVector3d::ZeroVector, AfterB, Failure))
	{
		return false;
	}
	const double Before = BeforeA.MechanicalJ() + BeforeB.MechanicalJ();
	const double After = AfterA.MechanicalJ() + AfterB.MechanicalJ();
	return After <= Before + 1.e-10 && FMath::Abs(Before - After - Result.DissipationJ) < 1.e-10;
}

bool PairConserved(const FBody& A, const FBody& B, const FVector3d& Point, const RuneRoomPairImpact::FResult& Result)
{
	const FVector3d DPA = (Result.StateA.VelocityMs - A.State.VelocityMs) * A.Mass.MassKg;
	const FVector3d DPB = (Result.StateB.VelocityMs - B.State.VelocityMs) * B.Mass.MassKg;
	const FVector3d DLA = Result.StateA.AngularMomentumWorld - A.State.AngularMomentumWorld
		+ FVector3d::CrossProduct(A.State.COMWorldM - Point, DPA);
	const FVector3d DLB = Result.StateB.AngularMomentumWorld - B.State.AngularMomentumWorld
		+ FVector3d::CrossProduct(B.State.COMWorldM - Point, DPB);
	return (DPA + DPB).Size() < 1.e-10 && (DLA + DLB).Size() < 1.e-10
		&& EnergyAccounted(A, B, Result);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePairElastic, "Game.Runes.Physics.PairImpact.Elastic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRunePairElastic::RunTest(const FString&)
{
	using RuneRoomPairImpact::FResult;
	using RuneRoomRigidBody::EFailure;
	const FBody A = PairBody(FVector3d(-1, 0, 0), FVector3d(1, 0, 0));
	const FBody B = PairBody(FVector3d(1, 0, 0), FVector3d(-1, 0, 0));
	FResult Result;
	EFailure Failure;
	if (!TestTrue(TEXT("elastic solve"), RuneRoomPairImpact::Solve(A, B, FVector3d::ZeroVector,
		FVector3d(1, 0, 0), 1, 0, Result, Failure)))
	{
		return false;
	}
	TestTrue(TEXT("A exchanged velocity"), Result.StateA.VelocityMs.Equals(B.State.VelocityMs, 1.e-12));
	TestTrue(TEXT("B exchanged velocity"), Result.StateB.VelocityMs.Equals(A.State.VelocityMs, 1.e-12));
	TestEqual(TEXT("normal impulse"), Result.NormalImpulseNs, 2.0);
	TestTrue(TEXT("no elastic loss"), Result.DissipationJ < 1.e-12);
	TestTrue(TEXT("pair momentum"), PairConserved(A, B, FVector3d::ZeroVector, Result));
	TestTrue(TEXT("inputs unchanged"), A.State.VelocityMs == FVector3d(1, 0, 0)
		&& B.State.VelocityMs == FVector3d(-1, 0, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePairInelastic, "Game.Runes.Physics.PairImpact.Inelastic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRunePairInelastic::RunTest(const FString&)
{
	using RuneRoomPairImpact::FResult;
	using RuneRoomRigidBody::EFailure;
	const FBody A = PairBody(FVector3d(-1, 0, 0), FVector3d(1, 0, 0));
	const FBody B = PairBody(FVector3d(1, 0, 0), FVector3d(-1, 0, 0));
	FResult Result;
	EFailure Failure;
	if (!TestTrue(TEXT("inelastic solve"), RuneRoomPairImpact::Solve(A, B, FVector3d::ZeroVector,
		FVector3d(1, 0, 0), 0, 0, Result, Failure)))
	{
		return false;
	}
	TestTrue(TEXT("both stop"), Result.StateA.VelocityMs.IsNearlyZero(1.e-12)
		&& Result.StateB.VelocityMs.IsNearlyZero(1.e-12));
	TestTrue(TEXT("one joule dissipated"), FMath::Abs(Result.DissipationJ - 1) < 1.e-12);
	TestTrue(TEXT("pair momentum"), PairConserved(A, B, FVector3d::ZeroVector, Result));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePairSeparating, "Game.Runes.Physics.PairImpact.Separating",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRunePairSeparating::RunTest(const FString&)
{
	using RuneRoomPairImpact::FResult;
	using RuneRoomRigidBody::EFailure;
	FBody A = PairBody(FVector3d(-1, 0, 0), FVector3d(-1, 2, 0));
	const FBody B = PairBody(FVector3d(1, 0, 0), FVector3d(1, 0, 0));
	FResult Result;
	EFailure Failure;
	for (int32 I = 0; I < 2; ++I)
	{
		if (I == 1)
		{
			A.State.VelocityMs.X = 1;
		}
		if (!TestTrue(TEXT("separating or resting succeeds"), RuneRoomPairImpact::Solve(A, B,
			FVector3d::ZeroVector, FVector3d(1, 0, 0), 1, 10, Result, Failure)))
		{
			return false;
		}
		TestTrue(TEXT("states unchanged"), SameState(Result.StateA, A.State) && SameState(Result.StateB, B.State));
		TestEqual(TEXT("no normal impulse"), Result.NormalImpulseNs, 0.0);
		TestTrue(TEXT("no friction without normal impulse"), Result.TangentImpulseNs.IsZero());
		TestEqual(TEXT("no dissipation"), Result.DissipationJ, 0.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePairOffCenter, "Game.Runes.Physics.PairImpact.OffCenterTensor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRunePairOffCenter::RunTest(const FString&)
{
	using RuneRoomPairImpact::FResult;
	using RuneRoomRigidBody::EFailure;
	FBody A = PairBody(FVector3d(-1, 0, 0), FVector3d(1, 0, 0));
	FBody B = PairBody(FVector3d(1, 0, 0), FVector3d(-1, 0, 0));
	A.Mass.BodyInertia = {2, 3, 4, 0.2, 0.3, 0.4};
	B.Mass.BodyInertia = A.Mass.BodyInertia;
	A.State.QBodyToWorld = FQuat4d(FVector3d(0, 1, 0), 0.6);
	B.State.QBodyToWorld = A.State.QBodyToWorld;
	const FVector3d Point(0, 1, 0);
	FTensor World;
	FVector3d Response;
	EFailure Failure;
	if (!TestTrue(TEXT("world tensor prerequisite"), RotateTensor(A.Mass.BodyInertia,
		A.State.QBodyToWorld, World, Failure))
		|| !TestTrue(TEXT("inverse tensor prerequisite"), SolveSPD(World, FVector3d(0, 0, 1), Response, Failure)))
	{
		return false;
	}
	const double ExpectedImpulse = 4.0 / (2.0 + 2.0 * Response.Z);
	FResult Result;
	if (!TestTrue(TEXT("off-center solve"), RuneRoomPairImpact::Solve(A, B, Point,
		FVector3d(1, 0, 0), 1, 0, Result, Failure)))
	{
		return false;
	}
	TestTrue(TEXT("rotated full tensor effective mass"), FMath::Abs(Result.NormalImpulseNs - ExpectedImpulse) < 1.e-10);
	TestTrue(TEXT("A gains positive spin"), Result.StateA.AngularMomentumWorld.Equals(
		FVector3d(0, 0, ExpectedImpulse), 1.e-10));
	TestTrue(TEXT("B gains negative spin"), Result.StateB.AngularMomentumWorld.Equals(
		FVector3d(0, 0, -ExpectedImpulse), 1.e-10));
	TestTrue(TEXT("angular and linear momentum about shared point"), PairConserved(A, B, Point, Result));
	TestTrue(TEXT("elastic off-center energy"), Result.DissipationJ < 1.e-10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePairFriction, "Game.Runes.Physics.PairImpact.Friction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRunePairFriction::RunTest(const FString&)
{
	using RuneRoomPairImpact::FResult;
	using RuneRoomRigidBody::EFailure;
	const FBody A = PairBody(FVector3d::ZeroVector, FVector3d(1, 1, 0));
	const FBody B = PairBody(FVector3d::ZeroVector, FVector3d(-1, -1, 0));
	EFailure Failure;
	for (int32 I = 0; I < 2; ++I)
	{
		const double Friction = I == 0 ? 0.25 : 2.0;
		const double ExpectedTangent = I == 0 ? 0.25 : 1.0;
		FResult Result;
		if (!TestTrue(TEXT("friction solve"), RuneRoomPairImpact::Solve(A, B, FVector3d::ZeroVector,
			FVector3d(1, 0, 0), 0, Friction, Result, Failure)))
		{
			return false;
		}
		TestTrue(TEXT("Coulomb cap or directional sticking"), Result.TangentImpulseNs.Equals(
			FVector3d(0, ExpectedTangent, 0), 1.e-12));
		TestTrue(TEXT("friction disk"), Result.TangentImpulseNs.Size() <= Friction * Result.NormalImpulseNs);
		TestTrue(TEXT("dissipation includes friction"), FMath::Abs(Result.DissipationJ
			- (1 + 2 * ExpectedTangent - ExpectedTangent * ExpectedTangent)) < 1.e-12);
		TestTrue(TEXT("pair momentum"), PairConserved(A, B, FVector3d::ZeroVector, Result));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePairInvalid, "Game.Runes.Physics.PairImpact.InvalidRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRunePairInvalid::RunTest(const FString&)
{
	using RuneRoomPairImpact::FResult;
	using RuneRoomRigidBody::EFailure;
	const FBody OriginalA = PairBody(FVector3d(-1, 0, 0), FVector3d(1, 0, 0));
	const FBody B = PairBody(FVector3d(1, 0, 0), FVector3d(-1, 0, 0));
	FResult Sentinel;
	Sentinel.StateA = OriginalA.State;
	Sentinel.StateB = B.State;
	Sentinel.NormalImpulseNs = 123;
	Sentinel.TangentImpulseNs = FVector3d(4, 5, 6);
	Sentinel.DissipationJ = 789;
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	for (int32 Case = 0; Case < 13; ++Case)
	{
		FBody A = OriginalA;
		FVector3d Point = FVector3d::ZeroVector;
		FVector3d Normal(1, 0, 0);
		double Restitution = 1;
		double Friction = 0;
		switch (Case)
		{
		case 0: Point.X = NaN; break;
		case 1: Normal.X = 2; break;
		case 2: Normal.X = NaN; break;
		case 3: Restitution = -0.1; break;
		case 4: Restitution = 1.1; break;
		case 5: Friction = -1; break;
		case 6: Friction = NaN; break;
		case 7: A.Mass.MassKg = 0; break;
		case 8: A.Mass.BodyInertia.ZZ = -1; break;
		case 9: A.State.QBodyToWorld.W = 2; break;
		case 10: A.State.VelocityMs.X = NaN; break;
		case 11: Restitution = std::numeric_limits<double>::infinity(); break;
		case 12:
			A.State.VelocityMs.Y = 1;
			Friction = std::numeric_limits<double>::max();
			break;
		}
		FResult Result = Sentinel;
		EFailure Failure = EFailure::None;
		TestFalse(TEXT("invalid request rejected"), RuneRoomPairImpact::Solve(A, B, Point, Normal,
			Restitution, Friction, Result, Failure));
		TestTrue(TEXT("entire result unchanged"), SameResult(Result, Sentinel));
		TestTrue(TEXT("failure reported"), Failure != EFailure::None);
	}
	return true;
}
#endif
