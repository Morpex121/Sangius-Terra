#include "RuneRoomPairImpact.h"

namespace RuneRoomPairImpact
{
using RuneRoomRigidBody::EFailure;
namespace
{
using namespace RuneRoomRigidBody;

bool Finite(const FVector3d& V)
{
	return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
}

bool Fail(EFailure& Failure, EFailure Reason)
{
	Failure = Reason;
	return false;
}

double Dot(const FVector3d& A, const FVector3d& B)
{
	return FVector3d::DotProduct(A, B);
}

FVector3d Cross(const FVector3d& A, const FVector3d& B)
{
	return FVector3d::CrossProduct(A, B);
}

struct FPrepared
{
	FTensor WorldInertia;
	FVector3d Arm;
	FVector3d Omega;
};

bool Prepare(const FBody& Body, const FVector3d& Point, FPrepared& Out, EFailure& Failure)
{
	FEnergy Energy;
	if (!RuneRoomRigidBody::Energy(Body.Mass, Body.State, FVector3d::ZeroVector, Energy, Failure)
		|| !RotateTensor(Body.Mass.BodyInertia, Body.State.QBodyToWorld, Out.WorldInertia, Failure)
		|| !RuneRoomRigidBody::Omega(Body.Mass, Body.State, Out.Omega, Failure))
	{
		return false;
	}
	Out.Arm = Point - Body.State.COMWorldM;
	return Finite(Out.Arm) ? true : Fail(Failure, EFailure::NonFinite);
}

bool Response(const FBody& A, const FBody& B, const FPrepared& PA, const FPrepared& PB,
	const FVector3d& Impulse, FVector3d& Out, EFailure& Failure)
{
	FVector3d WA, WB;
	if (!SolveSPD(PA.WorldInertia, Cross(PA.Arm, Impulse), WA, Failure)
		|| !SolveSPD(PB.WorldInertia, Cross(PB.Arm, Impulse), WB, Failure))
	{
		return false;
	}
	Out = Impulse / A.Mass.MassKg + Impulse / B.Mass.MassKg
		+ Cross(WA, PA.Arm) + Cross(WB, PB.Arm);
	return Finite(Out) ? true : Fail(Failure, EFailure::NonFinite);
}

bool AuditBody(const FBody& Before, const RuneRoomRigidBody::FState& After, const FPrepared& Prepared,
	FVector3d& DeltaP, FVector3d& DeltaL, double& DeltaEnergy, EFailure& Failure)
{
	FVector3d AfterOmega;
	if (!Omega(Before.Mass, After, AfterOmega, Failure))
	{
		return false;
	}
	DeltaP = (After.VelocityMs - Before.State.VelocityMs) * Before.Mass.MassKg;
	const FVector3d SpinDelta = After.AngularMomentumWorld - Before.State.AngularMomentumWorld;
	DeltaL = SpinDelta - Cross(Prepared.Arm, DeltaP);
	DeltaEnergy = Dot(DeltaP, Before.State.VelocityMs + (After.VelocityMs - Before.State.VelocityMs) * 0.5)
		+ Dot(SpinDelta, Prepared.Omega + (AfterOmega - Prepared.Omega) * 0.5);
	return Finite(DeltaP) && Finite(DeltaL) && FMath::IsFinite(DeltaEnergy)
		? true : Fail(Failure, EFailure::NonFinite);
}
}

bool Solve(const RuneRoomRigidBody::FBody& A, const RuneRoomRigidBody::FBody& B,
	const FVector3d& PointWorldM, const FVector3d& NormalAToB, double Restitution, double Friction,
	FResult& Out, RuneRoomRigidBody::EFailure& Failure)
{
	if (!Finite(PointWorldM) || !Finite(NormalAToB) || !FMath::IsFinite(Restitution)
		|| !FMath::IsFinite(Friction))
	{
		return Fail(Failure, EFailure::NonFinite);
	}
	const double NormalSquared = NormalAToB.SizeSquared();
	if (!FMath::IsFinite(NormalSquared) || FMath::Abs(NormalSquared - 1) > UnitNormalTolerance
		|| Restitution < 0 || Restitution > 1 || Friction < 0)
	{
		return Fail(Failure, EFailure::InvalidInput);
	}
	const FVector3d Normal = NormalAToB / FMath::Sqrt(NormalSquared);
	FPrepared PA, PB;
	if (!Prepare(A, PointWorldM, PA, Failure) || !Prepare(B, PointWorldM, PB, Failure))
	{
		return false;
	}
	const FVector3d Relative = (B.State.VelocityMs - A.State.VelocityMs)
		+ Cross(PB.Omega, PB.Arm) - Cross(PA.Omega, PA.Arm);
	const double NormalSpeed = Dot(Relative, Normal);
	if (!Finite(Relative) || !FMath::IsFinite(NormalSpeed))
	{
		return Fail(Failure, EFailure::NonFinite);
	}
	FResult Candidate;
	Candidate.StateA = A.State;
	Candidate.StateB = B.State;
	if (NormalSpeed >= 0)
	{
		Out = Candidate;
		Failure = EFailure::None;
		return true;
	}
	FVector3d NormalResponse;
	if (!Response(A, B, PA, PB, Normal, NormalResponse, Failure))
	{
		return false;
	}
	const double NormalK = Dot(Normal, NormalResponse);
	if (!FMath::IsFinite(NormalK) || NormalK <= 0)
	{
		return Fail(Failure, EFailure::Conditioning);
	}
	Candidate.NormalImpulseNs = -(1 + Restitution) * NormalSpeed / NormalK;
	const FVector3d AfterNormal = Relative + NormalResponse * Candidate.NormalImpulseNs;
	const FVector3d Slip = AfterNormal - Normal * Dot(AfterNormal, Normal);
	const double SlipSpeed = Slip.Size();
	if (!FMath::IsFinite(Candidate.NormalImpulseNs) || !Finite(AfterNormal)
		|| !Finite(Slip) || !FMath::IsFinite(SlipSpeed))
	{
		return Fail(Failure, EFailure::NonFinite);
	}
	if (Friction > 0 && SlipSpeed > 0)
	{
		const FVector3d Tangent = -Slip / SlipSpeed;
		FVector3d TangentResponse;
		if (!Response(A, B, PA, PB, Tangent, TangentResponse, Failure))
		{
			return false;
		}
		const double TangentK = Dot(Tangent, TangentResponse);
		const double Cap = Friction * Candidate.NormalImpulseNs;
		if (!FMath::IsFinite(TangentK) || TangentK <= 0 || !FMath::IsFinite(Cap))
		{
			return Fail(Failure, EFailure::Conditioning);
		}
		const double Stop = SlipSpeed / TangentK;
		if (!FMath::IsFinite(Stop))
		{
			return Fail(Failure, EFailure::NonFinite);
		}
		Candidate.TangentImpulseNs = Tangent * FMath::Min(Cap, Stop);
	}
	const FVector3d Impulse = Normal * Candidate.NormalImpulseNs + Candidate.TangentImpulseNs;
	FVector3d TotalResponse;
	if (!Response(A, B, PA, PB, Impulse, TotalResponse, Failure))
	{
		return false;
	}
	const double LinearWork = Dot(Impulse, Relative);
	const double QuadraticWork = 0.5 * Dot(Impulse, TotalResponse);
	const double Delta = LinearWork + QuadraticWork;
	const double EnergyGate = AuditTolerance * FMath::Max(1.0, FMath::Abs(LinearWork) + FMath::Abs(QuadraticWork));
	if (!FMath::IsFinite(Delta) || !FMath::IsFinite(EnergyGate))
	{
		return Fail(Failure, EFailure::NonFinite);
	}
	if (Delta > EnergyGate)
	{
		return Fail(Failure, EFailure::Conservation);
	}
	double WorkA, WorkB;
	if (!ApplyImpulse(A.Mass, A.State, PointWorldM, -Impulse, Candidate.StateA, WorkA, Failure)
		|| !ApplyImpulse(B.Mass, B.State, PointWorldM, Impulse, Candidate.StateB, WorkB, Failure))
	{
		return false;
	}
	FVector3d DPA, DPB, DLA, DLB;
	double EnergyA, EnergyB;
	if (!AuditBody(A, Candidate.StateA, PA, DPA, DLA, EnergyA, Failure)
		|| !AuditBody(B, Candidate.StateB, PB, DPB, DLB, EnergyB, Failure))
	{
		return false;
	}
	const double MomentumGate = AuditTolerance * FMath::Max(1.0, Impulse.Size());
	const double AngularGate = AuditTolerance * FMath::Max(1.0,
		Cross(PA.Arm, Impulse).Size() + Cross(PB.Arm, Impulse).Size());
	const double MomentumResidual = (DPA + DPB).Size();
	const double AngularResidual = (DLA + DLB).Size();
	const double ActualDelta = EnergyA + EnergyB;
	if (!FMath::IsFinite(MomentumGate) || !FMath::IsFinite(AngularGate)
		|| !FMath::IsFinite(MomentumResidual) || !FMath::IsFinite(AngularResidual)
		|| !FMath::IsFinite(ActualDelta))
	{
		return Fail(Failure, EFailure::NonFinite);
	}
	if (MomentumResidual > MomentumGate || AngularResidual > AngularGate
		|| ActualDelta > EnergyGate || FMath::Abs(ActualDelta - Delta) > EnergyGate
		|| (DPA + Impulse).Size() > MomentumGate || (DPB - Impulse).Size() > MomentumGate)
	{
		return Fail(Failure, EFailure::Conservation);
	}
	Candidate.DissipationJ = FMath::Max(0.0, -ActualDelta);
	Out = Candidate;
	Failure = EFailure::None;
	return true;
}
}
