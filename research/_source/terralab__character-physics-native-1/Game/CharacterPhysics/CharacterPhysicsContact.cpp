#include "CharacterPhysicsContact.h"

namespace CharPhysContactDetail
{
	using CharacterPhysicsNative::FContactBodyState;
	using CharacterPhysicsNative::FVector3d;

	FVector3d MulComp(const FVector3d& A, const FVector3d& B)
	{
		return FVector3d(A.X * B.X, A.Y * B.Y, A.Z * B.Z);
	}

	FVector3d PointVelocity(const FContactBodyState& Body, const FVector3d& Point)
	{
		const FVector3d R = Point - Body.COMWorldM;
		return Body.VelocityMs + FVector3d::CrossProduct(Body.AngularVelocityRadS, R);
	}

	void ApplyImpulse(FContactBodyState& Body, const FVector3d& Point, const FVector3d& Impulse)
	{
		const FVector3d R = Point - Body.COMWorldM;
		Body.VelocityMs += Impulse / Body.MassKg;
		const FVector3d AngularImpulse = FVector3d::CrossProduct(R, Impulse);
		Body.AngularVelocityRadS += MulComp(AngularImpulse, Body.InverseInertiaDiag);
	}

	double BodyKineticEnergyJ(const FContactBodyState& Body)
	{
		const double Linear = 0.5 * Body.MassKg * Body.VelocityMs.SizeSquared();
		const double WX = Body.AngularVelocityRadS.X, WY = Body.AngularVelocityRadS.Y, WZ = Body.AngularVelocityRadS.Z;
		const double Spin = 0.5 * (WX * WX / Body.InverseInertiaDiag.X
			+ WY * WY / Body.InverseInertiaDiag.Y
			+ WZ * WZ / Body.InverseInertiaDiag.Z);
		return Linear + Spin;
	}

	double EffectiveMass(const FContactBodyState& A, const FContactBodyState& B,
		const FVector3d& Point, const FVector3d& UnitDir)
	{
		double Denom = 1.0 / A.MassKg + 1.0 / B.MassKg;
		const FVector3d RA = Point - A.COMWorldM;
		const FVector3d RB = Point - B.COMWorldM;
		const FVector3d CrossA = FVector3d::CrossProduct(RA, UnitDir);
		const FVector3d CrossB = FVector3d::CrossProduct(RB, UnitDir);
		Denom += FVector3d::DotProduct(CrossA, MulComp(CrossA, A.InverseInertiaDiag));
		Denom += FVector3d::DotProduct(CrossB, MulComp(CrossB, B.InverseInertiaDiag));
		if (!FMath::IsFinite(Denom) || Denom <= 1.e-15)
		{
			return 0.0;
		}
		return 1.0 / Denom;
	}
}

namespace CharacterPhysicsNative
{
	FCollision1DResult SolveCollision1D(double M1, double M2, double V1, double V2, double Restitution)
	{
		FCollision1DResult Out;
		if (!IsPositiveFinite(M1) || !IsPositiveFinite(M2) || !IsFiniteNumber(V1) || !IsFiniteNumber(V2)
			|| !FMath::IsFinite(Restitution) || Restitution < 0.0 || Restitution > 1.0)
		{
			Out.bFinite = false;
			return Out;
		}
		const double PBefore = M1 * V1 + M2 * V2;
		const double KEBefore = 0.5 * M1 * V1 * V1 + 0.5 * M2 * V2 * V2;
		const double Mu = M1 * M2 / (M1 + M2);
		const double VRel = V1 - V2;
		const double J = -(1.0 + Restitution) * Mu * VRel;
		const double V1After = V1 + J / M1;
		const double V2After = V2 - J / M2;
		const double PAfter = M1 * V1After + M2 * V2After;
		const double KEAfter = 0.5 * M1 * V1After * V1After + 0.5 * M2 * V2After * V2After;
		const double KELossAnalytic = 0.5 * Mu * (1.0 - Restitution * Restitution) * VRel * VRel;
		Out.V1After = V1After; Out.V2After = V2After; Out.ImpulseNs = J;
		Out.MomentumErrorKgMs = FMath::Abs(PAfter - PBefore);
		Out.EnergyChangeJ = KEAfter - KEBefore;
		Out.EnergyChangeErrorJ = FMath::Abs((KEAfter - KEBefore) + KELossAnalytic);
		Out.KELossAnalyticJ = KELossAnalytic;
		Out.KELossMeasuredJ = KEBefore - KEAfter;
		Out.bFinite = FMath::IsFinite(Out.MomentumErrorKgMs) && FMath::IsFinite(Out.EnergyChangeErrorJ);
		return Out;
	}

	FOffcenterImpulseResult OffcenterImpulseLedger(double M, double I, double Rx, double Ry,
		double Jx, double Jy, double Vx, double Vy, double Omega)
	{
		FOffcenterImpulseResult Out;
		if (!IsPositiveFinite(M) || !IsPositiveFinite(I))
		{
			Out.bFinite = false;
			return Out;
		}
		const double Px0 = M * Vx, Py0 = M * Vy;
		const double L0 = I * Omega;
		const double KE0 = 0.5 * M * (Vx * Vx + Vy * Vy) + 0.5 * I * Omega * Omega;
		const double Vx1 = Vx + Jx / M;
		const double Vy1 = Vy + Jy / M;
		const double Omega1 = Omega + (Rx * Jy - Ry * Jx) / I;
		const double Px1 = M * Vx1, Py1 = M * Vy1;
		const double L1 = I * Omega1;
		const double KE1 = 0.5 * M * (Vx1 * Vx1 + Vy1 * Vy1) + 0.5 * I * Omega1 * Omega1;
		const double Vpx = Vx - Omega * Ry, Vpy = Vy + Omega * Rx;
		const double RxJ = Rx * Jy - Ry * Jx;
		const double DkeAnalytic = Vpx * Jx + Vpy * Jy + 0.5 * (Jx * Jx + Jy * Jy) / M
			+ 0.5 * (RxJ * RxJ) / I;
		Out.LinearMomentumErrorKgMs = FMath::Sqrt(FMath::Square((Px1 - Px0) - Jx) + FMath::Square((Py1 - Py0) - Jy));
		Out.AngularMomentumErrorKgM2S = FMath::Abs((L1 - L0) - RxJ);
		Out.EnergyLedgerErrorJ = FMath::Abs((KE1 - KE0) - DkeAnalytic);
		Out.DkeMeasuredJ = KE1 - KE0;
		Out.DkeAnalyticJ = DkeAnalytic;
		Out.bFinite = FMath::IsFinite(Out.LinearMomentumErrorKgMs)
			&& FMath::IsFinite(Out.AngularMomentumErrorKgM2S) && FMath::IsFinite(Out.EnergyLedgerErrorJ);
		return Out;
	}

	FContact1DResult SimulateContact1D(double MassKg, double G, double Z0, double Dt, double Duration)
	{
		FContact1DResult Out;
		if (!IsPositiveFinite(MassKg) || !FMath::IsFinite(G) || !FMath::IsFinite(Z0)
			|| !IsPositiveFinite(Dt) || !IsPositiveFinite(Duration))
		{
			Out.bFinite = false;
			return Out;
		}
		double Z = Z0;
		double V = 0.0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		double MaxPen = 0.0;
		double SumForce = 0.0;
		double SumSpeedSq = 0.0;
		int32 RestCount = 0;
		for (int32 I = 0; I < Steps; ++I)
		{
			const double VTrial = V - G * Dt;
			const double ZTrial = Z + VTrial * Dt;
			double NormalImpulse = 0.0;
			if (ZTrial < 0.0)
			{
				const double VNew = -Z / Dt;
				NormalImpulse = MassKg * (VNew - VTrial);
				V = VNew;
				Z = 0.0;
			}
			else
			{
				V = VTrial;
				Z = ZTrial;
			}
			MaxPen = FMath::Max(MaxPen, FMath::Max(0.0, -Z));
			const double T = (I + 1) * Dt;
			if (T >= 1.5)
			{
				SumForce += NormalImpulse / Dt;
				SumSpeedSq += V * V;
				++RestCount;
			}
		}
		const double MeanF = RestCount > 0 ? SumForce / RestCount : 0.0;
		Out.MaxPenetrationM = MaxPen;
		Out.RestingNormalForceN = MeanF;
		Out.RestingNormalRelativeError = FMath::Abs(MeanF - MassKg * G) / (MassKg * G);
		Out.RestingSpeedRmsMs = RestCount > 0 ? FMath::Sqrt(SumSpeedSq / RestCount) : 0.0;
		Out.FinalZ = Z; Out.FinalV = V;
		Out.bFinite = FMath::IsFinite(MaxPen) && FMath::IsFinite(MeanF)
			&& FMath::IsFinite(Out.RestingNormalRelativeError) && FMath::IsFinite(Out.RestingSpeedRmsMs);
		return Out;
	}

	FTunnelingResult TunnelingRun(const TArray<double>& Speeds, double Dt, double Radius,
		double Thickness, double XWall)
	{
		FTunnelingResult Out;
		if (!IsPositiveFinite(Dt) || !IsPositiveFinite(Radius) || !IsPositiveFinite(Thickness)
			|| !FMath::IsFinite(XWall) || Speeds.Num() == 0)
		{
			Out.bFinite = false;
			return Out;
		}
		const int32 Total = Speeds.Num();
		int32 NaiveMissed = 0;
		int32 SweptMissed = 0;
		const double MaxStep = 0.25 * Thickness;
		for (int32 S = 0; S < Total; ++S)
		{
			const double V = Speeds[S];
			if (!FMath::IsFinite(V) || V <= 0.0)
			{
				Out.bFinite = false;
				return Out;
			}
			const double Lo = XWall - Radius;
			const double Hi = XWall + Thickness + Radius;
			double X = 0.0;
			bool bHitNaive = false;
			int32 Guard = 0;
			while (X <= Hi && Guard < 1000000)
			{
				const double XNext = X + V * Dt;
				if (XNext >= Lo && XNext <= Hi)
				{
					bHitNaive = true;
					break;
				}
				X = XNext;
				++Guard;
			}
			if (!bHitNaive) { ++NaiveMissed; }
			const int32 NSub = FMath::Max(1, static_cast<int32>(FMath::CeilToInt(FMath::Abs(V * Dt) / MaxStep)));
			const double SubDt = Dt / NSub;
			bool bHitSwept = false;
			double XC = 0.0;
			int32 OuterGuard = 0;
			while (XC <= Hi && OuterGuard < 1000000 && !bHitSwept)
			{
				for (int32 Sub = 0; Sub < NSub; ++Sub)
				{
					const double XN = XC + V * SubDt;
					const double A = FMath::Min(XC, XN), B = FMath::Max(XC, XN);
					if (B >= Lo && A <= Hi)
					{
						bHitSwept = true;
						break;
					}
					XC = XN;
				}
				++OuterGuard;
			}
			if (!bHitSwept) { ++SweptMissed; }
		}
		Out.Total = Total;
		Out.NaiveMissed = NaiveMissed;
		Out.SweptMissed = SweptMissed;
		Out.MaxSubstepDisplacementM = MaxStep;
		Out.bFinite = true;
		return Out;
	}

	void GetTunnelingSpeedFixture40(double OutSpeeds[40])
	{
		// Frozen RD raw/results.json S8 speeds (Python random.Random(20261224) uniform).
		static const double Speeds[40] = {
			12.336384468241818, 39.87529671029635, 98.5330416417736, 49.87665647707137,
			52.11146675269456, 4.042752049692604, 85.9575753614877, 74.4170763141554,
			17.80246012935023, 56.64113684603148, 1.0014539756186007, 9.171954640063339,
			97.52603518102977, 72.45249896384641, 70.20898418337188, 90.49236816215345,
			50.806338125171045, 96.87077240770934, 64.23291073278455, 94.85914476502052,
			23.990187855067646, 14.337896729183276, 32.82093625838226, 66.26942103268243,
			46.52734615553937, 52.56938625983278, 4.619343373085923, 32.38850999443876,
			54.1714552745205, 99.50380794272063, 17.08277184451197, 59.97980826934974,
			38.96456849368943, 21.239399794226387, 81.56184011392357, 9.972333663028442,
			4.403895283999281, 83.19306168234198, 82.12329363924154, 96.69460056105832
		};
		for (int32 I = 0; I < 40; ++I) { OutSpeeds[I] = Speeds[I]; }
	}

	double EffectiveMassAtPoint(const FContactBodyState& A, const FContactBodyState& B,
		const FVector3d& PointWorldM, const FVector3d& Direction)
	{
		const FVector3d N = SafeNormal(Direction);
		if (N.IsNearlyZero() || !A.IsValid() || !B.IsValid() || !IsFiniteVector(PointWorldM))
		{
			return 0.0;
		}
		return CharPhysContactDetail::EffectiveMass(A, B, PointWorldM, N);
	}

	bool SolvePointContact(const FPointContactInput& In, FPointContactResult& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!In.A.IsValid() || !In.B.IsValid() || !IsFiniteVector(In.PointWorldM)
			|| !IsFiniteVector(In.NormalAToB) || !FMath::IsFinite(In.Restitution)
			|| !FMath::IsFinite(In.Friction) || !FMath::IsFinite(In.PenetrationM)
			|| !FMath::IsFinite(In.MaxCorrectionM) || In.Restitution < 0.0 || In.Restitution > 1.0
			|| In.Friction < 0.0 || In.PenetrationM < 0.0 || In.MaxCorrectionM < 0.0)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		if (In.bCorrectPosition && (!IsPositiveFinite(In.Dt) || !FMath::IsFinite(In.CorrectionReservationJ)
			|| In.CorrectionReservationJ < 0.0))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const double NormalLength = In.NormalAToB.Size();
		if (!IsPositiveFinite(NormalLength) || NormalLength < 1.e-12)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const FVector3d N = In.NormalAToB / NormalLength;
		const FVector3d Point = In.PointWorldM;
		const double EffNormal = CharPhysContactDetail::EffectiveMass(In.A, In.B, Point, N);
		if (!IsPositiveFinite(EffNormal))
		{
			Failure = EFailure::Conditioning;
			return false;
		}
		FContactBodyState StateA = In.A, StateB = In.B;
		const double EnergyBefore = CharPhysContactDetail::BodyKineticEnergyJ(StateA)
			+ CharPhysContactDetail::BodyKineticEnergyJ(StateB);
		const FVector3d VA0 = CharPhysContactDetail::PointVelocity(StateA, Point);
		const FVector3d VB0 = CharPhysContactDetail::PointVelocity(StateB, Point);
		const FVector3d VRel0 = VB0 - VA0;
		const double Vn0 = FVector3d::DotProduct(VRel0, N);
		double NormalImpulse = 0.0;
		if (Vn0 < 0.0)
		{
			NormalImpulse = -(1.0 + In.Restitution) * Vn0 / EffNormal;
			if (!IsPositiveFinite(NormalImpulse))
			{
				Failure = EFailure::Conditioning;
				return false;
			}
			CharPhysContactDetail::ApplyImpulse(StateB, Point, N * NormalImpulse);
			CharPhysContactDetail::ApplyImpulse(StateA, Point, -N * NormalImpulse);
		}
		double TangentImpulse = 0.0;
		FVector3d TangentImpulseDirOnB = FVector3d::ZeroVector;
		if (NormalImpulse > 0.0 && In.Friction > 0.0)
		{
			const FVector3d VA1 = CharPhysContactDetail::PointVelocity(StateA, Point);
			const FVector3d VB1 = CharPhysContactDetail::PointVelocity(StateB, Point);
			const FVector3d VRel1 = VB1 - VA1;
			const FVector3d VTan = VRel1 - N * FVector3d::DotProduct(VRel1, N);
			const double Slip = VTan.Size();
			if (Slip > 1.e-14)
			{
				const FVector3d SlipDir = VTan / Slip;
				const double EffTan = CharPhysContactDetail::EffectiveMass(In.A, In.B, Point, SlipDir);
				if (!IsPositiveFinite(EffTan))
				{
					Failure = EFailure::Conditioning;
					return false;
				}
				TangentImpulse = FMath::Min(Slip / EffTan, In.Friction * NormalImpulse);
				TangentImpulseDirOnB = -SlipDir;
				CharPhysContactDetail::ApplyImpulse(StateB, Point, TangentImpulseDirOnB * TangentImpulse);
				CharPhysContactDetail::ApplyImpulse(StateA, Point, -TangentImpulseDirOnB * TangentImpulse);
			}
		}
		const double EnergyAfter = CharPhysContactDetail::BodyKineticEnergyJ(StateA)
			+ CharPhysContactDetail::BodyKineticEnergyJ(StateB);
		if (!FMath::IsFinite(EnergyBefore) || !FMath::IsFinite(EnergyAfter)
			|| EnergyAfter > EnergyBefore + 1.e-10 * FMath::Max(1.0, FMath::Abs(EnergyBefore)))
		{
			Failure = EFailure::Conservation;
			return false;
		}
		const double DpaScale = FMath::Abs(In.A.MassKg) + FMath::Abs(In.B.MassKg);
		const FVector3d DPA = (StateA.VelocityMs - In.A.VelocityMs) * In.A.MassKg;
		const FVector3d DPB = (StateB.VelocityMs - In.B.VelocityMs) * In.B.MassKg;
		const double MomentumResidual = (DPA + DPB).Size();
		const FVector3d DWA = StateA.AngularVelocityRadS - In.A.AngularVelocityRadS;
		const FVector3d DWB = StateB.AngularVelocityRadS - In.B.AngularVelocityRadS;
		const FVector3d LChangeA = CharPhysContactDetail::MulComp(DWA, FVector3d(
			1.0 / In.A.InverseInertiaDiag.X, 1.0 / In.A.InverseInertiaDiag.Y, 1.0 / In.A.InverseInertiaDiag.Z))
			+ FVector3d::CrossProduct(In.A.COMWorldM - Point, DPA);
		const FVector3d LChangeB = CharPhysContactDetail::MulComp(DWB, FVector3d(
			1.0 / In.B.InverseInertiaDiag.X, 1.0 / In.B.InverseInertiaDiag.Y, 1.0 / In.B.InverseInertiaDiag.Z))
			+ FVector3d::CrossProduct(In.B.COMWorldM - Point, DPB);
		const double AngularResidual = (LChangeA + LChangeB).Size();
		if (!FMath::IsFinite(MomentumResidual) || !FMath::IsFinite(AngularResidual)
			|| MomentumResidual > 1.e-9 * FMath::Max(1.0, DpaScale)
			|| AngularResidual > 1.e-9 * FMath::Max(1.0, DpaScale))
		{
			Failure = EFailure::Conservation;
			return false;
		}
		FVector3d CorrectionA = FVector3d::ZeroVector;
		FVector3d CorrectionB = FVector3d::ZeroVector;
		double CorrectionWork = 0.0;
		bool bCorrected = false;
		if (In.bCorrectPosition && In.PenetrationM > 0.0)
		{
			if (In.MaxCorrectionM <= 0.0)
			{
				Failure = EFailure::Unfunded;
				return false;
			}
			const double Depth = FMath::Min(In.PenetrationM, In.MaxCorrectionM);
			const double InvA = 1.0 / In.A.MassKg, InvB = 1.0 / In.B.MassKg;
			const double ShareA = InvA / (InvA + InvB);
			const double ShareB = InvB / (InvA + InvB);
			CorrectionA = -N * (Depth * ShareA);
			CorrectionB = N * (Depth * ShareB);
			CorrectionWork = 0.5 * EffNormal * FMath::Square(Depth / In.Dt);
			if (!FMath::IsFinite(CorrectionWork) || CorrectionWork > In.CorrectionReservationJ + 1.e-12)
			{
				Failure = EFailure::Unfunded;
				return false;
			}
			bCorrected = true;
		}
		Out.AAfter = StateA;
		Out.BAfter = StateB;
		Out.NormalImpulseNs = NormalImpulse;
		Out.TangentImpulseNs = TangentImpulse;
		Out.TangentDirectionOnB = TangentImpulseDirOnB;
		Out.DissipationJ = FMath::Max(0.0, EnergyBefore - EnergyAfter);
		Out.EnergyBeforeJ = EnergyBefore;
		Out.EnergyAfterJ = EnergyAfter;
		Out.MomentumResidualKgMs = MomentumResidual;
		Out.AngularResidualKgM2s = AngularResidual;
		Out.CorrectionA = CorrectionA;
		Out.CorrectionB = CorrectionB;
		Out.CorrectionWorkJ = CorrectionWork;
		Out.bPositionCorrected = bCorrected;
		return true;
	}

	bool SweepSphereThroughThinSlab(double StartXM, double EndXM, double RadiusM,
		double WallXM, double ThicknessM, FSweptSlabResult& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!FMath::IsFinite(StartXM) || !FMath::IsFinite(EndXM) || !IsPositiveFinite(RadiusM)
			|| !FMath::IsFinite(WallXM) || !IsPositiveFinite(ThicknessM))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const double Lo = WallXM - RadiusM;
		const double Hi = WallXM + ThicknessM + RadiusM;
		const double MaxStep = 0.25 * ThicknessM;
		FSweptSlabResult Result;
		const double Displacement = EndXM - StartXM;
		const double AbsDisp = FMath::Abs(Displacement);
		if (AbsDisp <= MaxStep)
		{
			const double A = FMath::Min(StartXM, EndXM);
			const double B = FMath::Max(StartXM, EndXM);
			if (B >= Lo && A <= Hi)
			{
				Result.bHit = true;
				Result.Fallback = ECcdFallback::None;
				Result.SubstepsUsed = 1;
				if (StartXM >= Lo && StartXM <= Hi) { Result.HitTime01 = 0.0; Result.HitXM = StartXM; }
				else if (FMath::Abs(Displacement) > 1.e-15)
				{
					Result.HitTime01 = (Displacement > 0.0 ? (Lo - StartXM) : (Hi - StartXM)) / Displacement;
					Result.HitTime01 = FMath::Clamp(Result.HitTime01, 0.0, 1.0);
					Result.HitXM = StartXM + Displacement * Result.HitTime01;
				}
			}
			Out = Result;
			return true;
		}
		const int32 NSub = FMath::Max(1, static_cast<int32>(FMath::CeilToInt(AbsDisp / MaxStep)));
		const int32 MaxSubsteps = 4096;
		if (NSub > MaxSubsteps)
		{
			Result.Fallback = ECcdFallback::Rejected;
			Result.bTunnelingGuaranteed = false;
			Out = Result;
			Failure = EFailure::Capacity;
			return false;
		}
		const double SubDisp = Displacement / static_cast<double>(NSub);
		double Prev = StartXM;
		for (int32 I = 1; I <= NSub; ++I)
		{
			const double Next = StartXM + SubDisp * I;
			const double A = FMath::Min(Prev, Next), B = FMath::Max(Prev, Next);
			if (B >= Lo && A <= Hi)
			{
				Result.bHit = true;
				Result.Fallback = ECcdFallback::Substepped;
				Result.SubstepsUsed = I;
				if (Prev >= Lo && Prev <= Hi) { Result.HitTime01 = static_cast<double>(I - 1) / NSub; Result.HitXM = Prev; }
				else
				{
					const double Entry = Displacement > 0.0 ? Lo : Hi;
					const double T = FMath::Abs(SubDisp) > 1.e-15 ? (Entry - Prev) / SubDisp : 0.0;
					Result.HitTime01 = (static_cast<double>(I - 1) + FMath::Clamp(T, 0.0, 1.0)) / NSub;
					Result.HitXM = Entry;
				}
				Out = Result;
				return true;
			}
			Prev = Next;
		}
		Out = Result;
		return true;
	}
}
