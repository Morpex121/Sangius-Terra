#pragma once

#include "CharacterPhysicsTypes.h"

namespace CharacterPhysicsNative
{
	struct FCollision1DResult
	{
		double V1After = 0.0;
		double V2After = 0.0;
		double ImpulseNs = 0.0;
		double MomentumErrorKgMs = 0.0;
		double EnergyChangeJ = 0.0;
		double EnergyChangeErrorJ = 0.0;
		double KELossAnalyticJ = 0.0;
		double KELossMeasuredJ = 0.0;
		bool bFinite = true;
	};

	GAME_API FCollision1DResult SolveCollision1D(double M1, double M2, double V1, double V2, double Restitution);

	struct FOffcenterImpulseResult
	{
		double LinearMomentumErrorKgMs = 0.0;
		double AngularMomentumErrorKgM2S = 0.0;
		double EnergyLedgerErrorJ = 0.0;
		double DkeMeasuredJ = 0.0;
		double DkeAnalyticJ = 0.0;
		bool bFinite = true;
	};

	GAME_API FOffcenterImpulseResult OffcenterImpulseLedger(double M, double I, double Rx, double Ry,
		double Jx, double Jy, double Vx = 0.0, double Vy = 0.0, double Omega = 0.0);

	struct FContact1DResult
	{
		double MaxPenetrationM = 0.0;
		double RestingNormalForceN = 0.0;
		double RestingNormalRelativeError = 0.0;
		double RestingSpeedRmsMs = 0.0;
		double FinalZ = 0.0;
		double FinalV = 0.0;
		bool bFinite = true;
	};

	GAME_API FContact1DResult SimulateContact1D(double MassKg = 10.0, double G = G0,
		double Z0 = 0.5, double Dt = 1.0 / 240.0, double Duration = 3.0);

	struct FTunnelingResult
	{
		int32 Total = 0;
		int32 NaiveMissed = 0;
		int32 SweptMissed = 0;
		double MaxSubstepDisplacementM = 0.0;
		bool bFinite = true;
	};

	GAME_API FTunnelingResult TunnelingRun(const TArray<double>& Speeds, double Dt = 1.0 / 60.0,
		double Radius = 0.05, double Thickness = 0.02, double XWall = 5.0);
	GAME_API void GetTunnelingSpeedFixture40(double OutSpeeds[40]);

	// --- 3D point contact with effective mass, equal/opposite impulse, bounded correction ---
	struct FContactBodyState
	{
		double MassKg = 1.0;
		FVector3d InverseInertiaDiag = FVector3d(1.0, 1.0, 1.0);
		FVector3d COMWorldM = FVector3d::ZeroVector;
		FVector3d VelocityMs = FVector3d::ZeroVector;
		FVector3d AngularVelocityRadS = FVector3d::ZeroVector;
		bool IsValid() const
		{
			return IsPositiveFinite(MassKg) && IsFiniteVector(COMWorldM) && IsFiniteVector(VelocityMs)
				&& IsFiniteVector(AngularVelocityRadS) && IsPositiveFinite(InverseInertiaDiag.X)
				&& IsPositiveFinite(InverseInertiaDiag.Y) && IsPositiveFinite(InverseInertiaDiag.Z);
		}
	};

	struct FPointContactInput
	{
		FContactBodyState A;
		FContactBodyState B;
		FVector3d PointWorldM = FVector3d::ZeroVector;
		FVector3d NormalAToB = FVector3d(0.0, 0.0, 1.0);
		double Restitution = 0.0;
		double Friction = 0.0;
		double PenetrationM = 0.0;
		double MaxCorrectionM = 0.0;
		double Dt = 1.0 / 60.0;
		double CorrectionReservationJ = 0.0;
		bool bCorrectPosition = false;
	};

	struct FPointContactResult
	{
		FContactBodyState AAfter;
		FContactBodyState BAfter;
		double NormalImpulseNs = 0.0;
		double TangentImpulseNs = 0.0;
		FVector3d TangentDirectionOnB = FVector3d::ZeroVector;
		double DissipationJ = 0.0;
		double EnergyBeforeJ = 0.0;
		double EnergyAfterJ = 0.0;
		double MomentumResidualKgMs = 0.0;
		double AngularResidualKgM2s = 0.0;
		FVector3d CorrectionA = FVector3d::ZeroVector;
		FVector3d CorrectionB = FVector3d::ZeroVector;
		double CorrectionWorkJ = 0.0;
		bool bPositionCorrected = false;
	};

	GAME_API double EffectiveMassAtPoint(const FContactBodyState& A, const FContactBodyState& B,
		const FVector3d& PointWorldM, const FVector3d& Direction);
	GAME_API bool SolvePointContact(const FPointContactInput& In, FPointContactResult& Out,
		EFailure& Failure);

	// --- Swept/CCD contact interface with explicit fallback (no tunneling promise) ---
	enum class ECcdFallback : uint8 { None, Substepped, Rejected };

	struct FSweptSlabResult
	{
		bool bHit = false;
		double HitTime01 = 0.0;
		double HitXM = 0.0;
		int32 SubstepsUsed = 0;
		ECcdFallback Fallback = ECcdFallback::None;
		// Always false: switching to Substepped/Rejected is an explicit fallback,
		// never a guarantee against every possible tunneling geometry.
		bool bTunnelingGuaranteed = false;
	};

	GAME_API bool SweepSphereThroughThinSlab(double StartXM, double EndXM, double RadiusM,
		double WallXM, double ThicknessM, FSweptSlabResult& Out, EFailure& Failure);
}
