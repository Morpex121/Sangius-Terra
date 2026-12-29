#include "CharacterPhysicsBalance.h"

namespace CharacterPhysicsNative
{
	FBalanceResult SimulateBalance(double MassKg, double ComHeightM, double G,
		double Kp, double Kd, double TauMaxNm, double PushImpulseNs, double Dt,
		double Duration, bool bPassive)
	{
		FBalanceResult Out;
		if (!IsPositiveFinite(MassKg) || !IsPositiveFinite(ComHeightM) || !FMath::IsFinite(G)
			|| !FMath::IsFinite(Kp) || !FMath::IsFinite(Kd) || !IsNonNegativeFinite(TauMaxNm)
			|| !FMath::IsFinite(PushImpulseNs) || !IsPositiveFinite(Dt) || !IsPositiveFinite(Duration))
		{
			Out.bFinite = false;
			return Out;
		}
		const double I = MassKg * ComHeightM * ComHeightM;
		double Theta = 0.0;
		double Omega = 0.0;
		Omega += (ComHeightM * PushImpulseNs) / I;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		double MaxAbsTheta = 0.0;
		double MaxExcursion = 0.0;
		double MinN = 1.e300;
		double MaxFrictionRatio = 0.0;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			double Tau = bPassive ? 0.0 : FMath::Clamp(-Kp * Theta - Kd * Omega, -TauMaxNm, TauMaxNm);
			const double Alpha = (MassKg * G * ComHeightM * FMath::Sin(Theta) + Tau) / I;
			const double AX = ComHeightM * (Alpha * FMath::Cos(Theta) - Omega * Omega * FMath::Sin(Theta));
			const double AY = ComHeightM * (-Alpha * FMath::Sin(Theta) - Omega * Omega * FMath::Cos(Theta));
			const double N = MassKg * (G + AY);
			const double Fx = MassKg * AX;
			MinN = FMath::Min(MinN, N);
			if (N > 1.e-9)
			{
				MaxFrictionRatio = FMath::Max(MaxFrictionRatio, FMath::Abs(Fx) / N);
			}
			else
			{
				MaxFrictionRatio = 1.e300;
			}
			Omega += Alpha * Dt;
			Theta += Omega * Dt;
			if (!FMath::IsFinite(Theta) || !FMath::IsFinite(Omega))
			{
				break;
			}
			MaxAbsTheta = FMath::Max(MaxAbsTheta, FMath::Abs(Theta));
			MaxExcursion = FMath::Max(MaxExcursion, FMath::Abs(ComHeightM * FMath::Sin(Theta)));
		}
		Out.Theta = Theta; Out.Omega = Omega;
		Out.MaxAbsTheta = MaxAbsTheta;
		Out.ComExcursionM = MaxExcursion;
		Out.MinNormalForceN = MinN;
		Out.MaxFrictionRatio = MaxFrictionRatio;
		Out.FinalAbsTheta = FMath::Abs(Theta);
		Out.bFinite = FMath::IsFinite(Theta) && FMath::IsFinite(Omega)
			&& FMath::IsFinite(MaxAbsTheta) && FMath::IsFinite(MaxExcursion)
			&& FMath::IsFinite(MinN) && FMath::IsFinite(MaxFrictionRatio);
		return Out;
	}

	FKinematicPushResult SimulateKinematicPush(double PushImpulse, double MassKg, double Dt, double Duration)
	{
		FKinematicPushResult Out;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		// Prescribed pose does not respond to the external push: the trajectory is
		// constant zero, and its finite-difference momentum change is measured.
		const double MeasuredVelocity = Steps > 0 ? (0.0 - 0.0) / Dt : 0.0;
		const double DeltaP = MassKg * (MeasuredVelocity - 0.0);
		Out.PrescribedDeltaP = DeltaP;
		Out.ExpectedImpulse = PushImpulse;
		Out.MomentumLedgerError = FMath::Abs(PushImpulse - DeltaP);
		return Out;
	}

	FWallRunResult WallRun(double Dt)
	{
		FWallRunResult Out;
		if (!IsPositiveFinite(Dt))
		{
			Out.bFinite = false;
			return Out;
		}
		const double M = 75.0, G = G0, Mu = 0.9, FIn = 1200.0, AUpTarget = 2.0;
		const double Ft = M * (G + AUpTarget);
		double X = 0.0, Vx = 0.0, Y = 0.0, Vy = 0.0;
		double MaxPenPost = 0.0, MaxPreViolation = 0.0, MaxRatio = 0.0;
		double MinN = 1.e300;
		const double PressDuration = 0.5, DetachDuration = 0.3;
		const int32 StepsPress = FMath::RoundToInt(PressDuration / Dt);
		for (int32 Step = 0; Step < StepsPress; ++Step)
		{
			const double VxTrial = Vx + (FIn / M) * Dt;
			const double XTrial = X + VxTrial * Dt;
			double N = 0.0;
			if (XTrial > 0.0)
			{
				const double VxNew = -X / Dt;
				const double NormalImpulse = M * (VxTrial - VxNew);
				N = NormalImpulse / Dt;
				Vx = VxNew;
				X = 0.0;
				MaxPreViolation = FMath::Max(MaxPreViolation, XTrial);
			}
			else
			{
				Vx = VxTrial;
				X = XTrial;
				N = 0.0;
			}
			MaxPenPost = FMath::Max(MaxPenPost, FMath::Max(0.0, X));
			MinN = FMath::Min(MinN, N);
			double FtEff = 0.0;
			if (N > 1.e-9)
			{
				MaxRatio = FMath::Max(MaxRatio, FMath::Abs(Ft) / N);
				if (FMath::Abs(Ft) > Mu * N)
				{
					FtEff = Ft >= 0.0 ? Mu * N : -Mu * N;
				}
				else
				{
					FtEff = Ft;
				}
			}
			else
			{
				FtEff = 0.0;
			}
			Vy += (FtEff / M - G) * Dt;
			Y += Vy * Dt;
		}
		const double HeightGain = Y;
		const int32 StepsDetach = FMath::RoundToInt(DetachDuration / Dt);
		double DetachPen = 0.0;
		for (int32 Step = 0; Step < StepsDetach; ++Step)
		{
			X += Vx * Dt;
			if (X > 0.0)
			{
				DetachPen = FMath::Max(DetachPen, X);
				X = 0.0;
				Vx = 0.0;
			}
			Vy -= G * Dt;
			Y += Vy * Dt;
		}
		Out.MaxPenetrationM = MaxPenPost;
		Out.PreProjectionViolationM = MaxPreViolation;
		Out.bContactNormalPositive = MinN > 0.0;
		Out.bContactThresholdOk = MinN > 1.e-6 * FIn;
		Out.FrictionRatioMax = MaxRatio;
		Out.HeightGainM = HeightGain;
		Out.ContactNormalMinN = MinN;
		Out.FinalY = Y;
		Out.DetachPenetrationM = DetachPen;
		Out.FrictionForceNeededN = Ft;
		Out.bFinite = FMath::IsFinite(MaxPenPost) && FMath::IsFinite(MaxPreViolation)
			&& FMath::IsFinite(MinN) && FMath::IsFinite(MaxRatio) && FMath::IsFinite(HeightGain);
		return Out;
	}

	FKinematicWallResult WallKinematicLedgerCheck(double MassKg, double UpAccelMs2, double G,
		double Dt, double Duration)
	{
		FKinematicWallResult Out;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		if (Steps < 3)
		{
			return Out;
		}
		const double YLast = 0.5 * UpAccelMs2 * FMath::Square(Steps * Dt);
		const double YPrev = 0.5 * UpAccelMs2 * FMath::Square((Steps - 1) * Dt);
		const double YPrev2 = 0.5 * UpAccelMs2 * FMath::Square((Steps - 2) * Dt);
		const double AccMeas = (YLast - 2.0 * YPrev + YPrev2) / (Dt * Dt);
		const double Required = MassKg * (G + AccMeas);
		const double ContactForce = 0.0;
		Out.RequiredForceN = Required;
		Out.ContactForceN = ContactForce;
		Out.MeasuredAccelerationMs2 = AccMeas;
		Out.LedgerErrorN = FMath::Abs(Required - ContactForce);
		return Out;
	}

	FRecoveryResult RecoveryRun(double Theta0, double Omega0, double Dt, double Duration, bool bPassive)
	{
		FRecoveryResult Out;
		if (!FMath::IsFinite(Theta0) || !FMath::IsFinite(Omega0) || !IsPositiveFinite(Dt) || !IsPositiveFinite(Duration))
		{
			Out.bFinite = false;
			return Out;
		}
		const double M = 75.0, G = G0, I = 20.0, H = 0.95, R = 0.25;
		const double T = 2.5, TauMax = 1200.0;
		auto ZMin = [R, H](double Theta) { return R + (H - R) * FMath::Abs(FMath::Cos(Theta)); };
		double Z = ZMin(Theta0);
		double Vz = 0.0;
		double Theta = Theta0;
		double Omega = Omega0;
		double MaxPen = 0.0;
		double ActuatorWork = 0.0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const double Time = (Step + 1) * Dt;
			double AzCmd = 0.0;
			double AlphaCmd = 0.0;
			double Tau = 0.0;
			if (bPassive)
			{
				AzCmd = -G;
				AlphaCmd = 0.0;
				Tau = 0.0;
			}
			else
			{
				const double U = FMath::Clamp(Time / T, 0.0, 1.0);
				const double S = U * U * (3.0 - 2.0 * U);
				const double ZDes = R + (H - R) * S;
				const double ThetaDes = (Pi / 2.0) * (1.0 - S);
				const double D2SDu2 = 6.0 - 12.0 * U;
				const double ZDesDD = (H - R) * D2SDu2 / (T * T);
				const double ThetaDesDD = -(Pi / 2.0) * D2SDu2 / (T * T);
				const double Wn = 10.0;
				AzCmd = ZDesDD + 2.0 * Wn * (0.0 - Vz) + Wn * Wn * (ZDes - Z);
				AlphaCmd = ThetaDesDD + 2.0 * Wn * (0.0 - Omega) + Wn * Wn * (ThetaDes - Theta);
				Tau = FMath::Clamp(I * AlphaCmd, -TauMax, TauMax);
			}
			Vz += AzCmd * Dt;
			Z += Vz * Dt;
			const double Alpha = Tau / I;
			Omega += Alpha * Dt;
			Theta += Omega * Dt;
			const double ZM = ZMin(Theta);
			if (Z < ZM)
			{
				MaxPen = FMath::Max(MaxPen, ZM - Z);
				Z = ZM;
				if (Vz < 0.0) { Vz = 0.0; }
			}
			ActuatorWork += FMath::Abs(Tau * Omega * Dt);
			if (!FMath::IsFinite(Z) || !FMath::IsFinite(Vz) || !FMath::IsFinite(Theta) || !FMath::IsFinite(Omega))
			{
				break;
			}
		}
		const double PostProjectionPen = FMath::Max(0.0, ZMin(Theta) - Z);
		Out.FinalZ = Z;
		Out.FinalAbsTheta = FMath::Abs(Theta);
		Out.FinalVz = Vz;
		Out.FinalOmega = Omega;
		Out.MaxPenetrationM = PostProjectionPen;
		Out.SolverPreprojectionViolationM = MaxPen;
		Out.ActuatorWorkProxyJ = ActuatorWork;
		Out.bReachedStanding = (Z >= 0.90) && (FMath::Abs(Theta) <= 0.05);
		Out.bStaysLying = (Z < 0.90) && !((Z >= 0.90) && (FMath::Abs(Theta) <= 0.05));
		Out.bFinite = FMath::IsFinite(Z) && FMath::IsFinite(Vz) && FMath::IsFinite(Theta) && FMath::IsFinite(Omega);
		return Out;
	}

	bool ResolveUpDirection(const FVector3d& LocalGravityMs2, const FVector3d& FallbackUp,
		FVector3d& OutUp, bool& bOutHasGravity, EFailure& Failure)
	{
		Failure = EFailure::None;
		bOutHasGravity = false;
		if (!IsFiniteVector(LocalGravityMs2) || !IsFiniteVector(FallbackUp))
		{
			Failure = EFailure::NonFinite;
			OutUp = FVector3d::ZeroVector;
			return false;
		}
		const double GMag = LocalGravityMs2.Size();
		if (FMath::IsFinite(GMag) && GMag > 1.e-12)
		{
			OutUp = -LocalGravityMs2 / GMag;
			bOutHasGravity = true;
			return true;
		}
		const FVector3d NormalizedFallback = SafeNormal(FallbackUp);
		if (NormalizedFallback.IsNearlyZero())
		{
			Failure = EFailure::InvalidInput;
			OutUp = FVector3d::ZeroVector;
			return false;
		}
		OutUp = NormalizedFallback;
		bOutHasGravity = false;
		return true;
	}

	bool ProjectGroundContact(double ZMin, double MassKg, double Dt, double MaxCorrectionM,
		double& InOutZ, double& InOutVz, FRecoveryProjectionResult& InOutDiag, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!FMath::IsFinite(ZMin) || !IsPositiveFinite(MassKg) || !IsPositiveFinite(Dt)
			|| !IsNonNegativeFinite(MaxCorrectionM) || !FMath::IsFinite(InOutZ) || !FMath::IsFinite(InOutVz))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		if (InOutZ >= ZMin)
		{
			return true;
		}
		const double Penetration = ZMin - InOutZ;
		if (Penetration > MaxCorrectionM || !FMath::IsFinite(Penetration))
		{
			Failure = EFailure::Unfunded;
			return false;
		}
		FRecoveryProjectionResult Local = InOutDiag;
		Local.MaxPenetrationM = FMath::Max(Local.MaxPenetrationM, Penetration);
		Local.LastCorrectionM = Penetration;
		Local.LastNormalImpulseNs = InOutVz < 0.0 ? -MassKg * InOutVz : 0.0;
		++Local.ProjectionCount;
		InOutZ = ZMin;
		if (InOutVz < 0.0) { InOutVz = 0.0; }
		InOutDiag = Local;
		return true;
	}
}
