#include "CharacterPhysicsTransition.h"

namespace CharacterPhysicsNative
{
	double ClipPositionM(double T, double Amplitude, double FrequencyHz)
	{
		return Amplitude * FMath::Sin(2.0 * Pi * FrequencyHz * T);
	}

	double ClipVelocityMs(double T, double Amplitude, double FrequencyHz)
	{
		return Amplitude * 2.0 * Pi * FrequencyHz * FMath::Cos(2.0 * Pi * FrequencyHz * T);
	}

	FForwardHandoffResult TransitionHandoff(double MassKg, double Ts, double Dt,
		double Horizon, bool bNaiveZero, double PoseCaptureOffset)
	{
		FForwardHandoffResult Out;
		if (!IsPositiveFinite(MassKg) || !FMath::IsFinite(Ts) || !IsPositiveFinite(Dt)
			|| !IsPositiveFinite(Horizon) || !FMath::IsFinite(PoseCaptureOffset))
		{
			Out.bFinite = false;
			return Out;
		}
		const double ClipPx = ClipPositionM(Ts);
		const double ClipPv = ClipVelocityMs(Ts);
		const double X0 = ClipPx + PoseCaptureOffset;
		const double V0 = bNaiveZero ? 0.0 : ClipPv;
		const double PInitial = MassKg * V0;
		const double PExpected = MassKg * ClipPv;
		const int32 Steps = FMath::RoundToInt(Horizon / Dt);
		double X = X0;
		for (int32 I = 0; I < Steps; ++I)
		{
			X += V0 * Dt;
		}
		Out.VelocityJumpMs = FMath::Abs(V0 - ClipPv);
		Out.PositionJumpM = FMath::Abs(X0 - ClipPx);
		Out.InitialMomentumErrorKgMs = FMath::Abs(PInitial - PExpected);
		Out.NaiveVelocityJumpMs = FMath::Abs(0.0 - ClipPv);
		Out.FinalX = X;
		Out.bMutationPositionJumpDetected = FMath::Abs(X0 - ClipPx) > 1.e-6;
		Out.bFinite = FMath::IsFinite(Out.VelocityJumpMs) && FMath::IsFinite(Out.PositionJumpM)
			&& FMath::IsFinite(Out.InitialMomentumErrorKgMs);
		return Out;
	}

	FReverseHandoffResult ReverseTransitionHandoff(double MassKg, double XPhys, double VPhys,
		double ClipStartX, double ClipEndX, double BlendTime, double Dt,
		double InjectVisualImpulse, bool bMissingPoseCapture)
	{
		FReverseHandoffResult Out;
		if (!IsPositiveFinite(MassKg) || !FMath::IsFinite(XPhys) || !FMath::IsFinite(VPhys)
			|| !FMath::IsFinite(ClipStartX) || !FMath::IsFinite(ClipEndX)
			|| !IsPositiveFinite(BlendTime) || !IsPositiveFinite(Dt) || !FMath::IsFinite(InjectVisualImpulse))
		{
			Out.bFinite = false;
			return Out;
		}
		double Px = XPhys;
		double Vx = VPhys;
		const double PBefore = MassKg * Vx;
		const int32 Steps = FMath::Max(1, static_cast<int32>(FMath::RoundToInt(BlendTime / Dt)));
		double Visual = bMissingPoseCapture ? ClipStartX : Px;
		const double VisualStartJump = FMath::Abs(Visual - Px);
		double MaxBlendStep = 0.0;
		double PrevVisual = Visual;
		double VisualEnd = Visual;
		for (int32 I = 0; I <= Steps; ++I)
		{
			const double U = static_cast<double>(I) / static_cast<double>(Steps);
			const double S = U * U * (3.0 - 2.0 * U);
			const double ClipXi = ClipStartX + (ClipEndX - ClipStartX) * S;
			Visual = (1.0 - S) * Px + S * ClipXi;
			if (I > 0)
			{
				MaxBlendStep = FMath::Max(MaxBlendStep, FMath::Abs(Visual - PrevVisual));
			}
			PrevVisual = Visual;
			VisualEnd = Visual;
			if (InjectVisualImpulse != 0.0)
			{
				Vx += InjectVisualImpulse / MassKg;
			}
			Px += Vx * Dt;
		}
		const double PAfter = MassKg * Vx;
		Out.VisualPositionJumpM = VisualStartJump;
		Out.AuthoritativeMomentumChangeKgMs = FMath::Abs(PAfter - PBefore);
		Out.BlendEndpointErrorM = FMath::Abs(VisualEnd - ClipEndX);
		Out.MaxVisualStepM = MaxBlendStep;
		Out.bMutationJumpDetected = VisualStartJump > 1.e-6;
		Out.bMutationImpulseDetected = FMath::Abs(PAfter - PBefore) > 1.e-6;
		Out.bFinite = FMath::IsFinite(Out.VisualPositionJumpM)
			&& FMath::IsFinite(Out.AuthoritativeMomentumChangeKgMs)
			&& FMath::IsFinite(Out.BlendEndpointErrorM);
		return Out;
	}

	bool FImpulseLedger::Record(EImpulseKind Kind, double MassKg, const FVector3d& ImpulseNs,
		const FVector3d& VelocityBefore, double RecoilMassKg, EFailure& Failure,
		int32 SourceFieldId, bool bExplicitSource)
	{
		Failure = EFailure::None;
		if (!IsPositiveFinite(MassKg) || !IsFiniteVector(ImpulseNs) || !IsFiniteVector(VelocityBefore)
			|| !FMath::IsFinite(RecoilMassKg))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		if (Kind == EImpulseKind::MagicField && (!bExplicitSource || SourceFieldId == 0))
		{
			Failure = EFailure::Unfunded;
			return false;
		}
		const FVector3d DeltaV = ImpulseNs / MassKg;
		const FVector3d VelocityAfter = VelocityBefore + DeltaV;
		const double KEBefore = 0.5 * MassKg * VelocityBefore.SizeSquared();
		const double KEAfter = 0.5 * MassKg * VelocityAfter.SizeSquared();
		const double DkeMeasured = KEAfter - KEBefore;
		const double DkeAnalytic = FVector3d::DotProduct(ImpulseNs, VelocityBefore)
			+ 0.5 * FVector3d::DotProduct(ImpulseNs, ImpulseNs) / MassKg;
		FImpulseEventData Ev;
		Ev.Kind = Kind;
		Ev.MassKg = MassKg;
		Ev.ImpulseNs = ImpulseNs;
		Ev.DeltaVMs = DeltaV;
		Ev.VelocityBeforeMs = VelocityBefore;
		Ev.VelocityAfterMs = VelocityAfter;
		Ev.MomentumErrorKgMs = ((VelocityAfter - VelocityBefore) * MassKg - ImpulseNs).Size();
		Ev.EnergyDeltaMeasuredJ = DkeMeasured;
		Ev.EnergyLedgerErrorJ = FMath::Abs(DkeMeasured - DkeAnalytic);
		Ev.SourceFieldId = SourceFieldId;
		Ev.bExplicitSourceEvent = bExplicitSource;
		if (RecoilMassKg > 0.0)
		{
			const FVector3d RecoilV = -ImpulseNs / RecoilMassKg;
			const FVector3d TotalP = VelocityAfter * MassKg + RecoilV * RecoilMassKg;
			const FVector3d BeforeP = VelocityBefore * MassKg;
			Ev.bHasRecoil = true;
			Ev.RecoilMassKg = RecoilMassKg;
			Ev.RecoilVelocityMs = RecoilV;
			Ev.RecoilTotalMomentumErrorKgMs = (TotalP - BeforeP).Size();
		}
		if (!FMath::IsFinite(Ev.MomentumErrorKgMs) || !FMath::IsFinite(Ev.EnergyLedgerErrorJ))
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		Events.Add(Ev);
		return true;
	}

	FDashLedgerResult DashDoubleJumpLedger(double MassKg, double DashDvMs, double JumpDvMs, double RecoilMassKg)
	{
		FDashLedgerResult Out;
		FImpulseLedger Ledger;
		EFailure Failure = EFailure::None;
		int32 DashesAllowed = 0;
		int32 JumpsAllowed = 0;
		int32 Refused = 0;
		for (int32 I = 0; I < 3; ++I)
		{
			if (DashesAllowed < 2)
			{
				++DashesAllowed;
				Ledger.Record(EImpulseKind::Dash, MassKg, FVector3d(MassKg * DashDvMs, 0.0, 0.0),
					FVector3d::ZeroVector, RecoilMassKg, Failure);
			}
			else { ++Refused; }
		}
		for (int32 I = 0; I < 3; ++I)
		{
			if (JumpsAllowed < 2)
			{
				++JumpsAllowed;
				Ledger.Record(EImpulseKind::DoubleJump, MassKg, FVector3d(0.0, 0.0, MassKg * JumpDvMs),
					FVector3d::ZeroVector, RecoilMassKg, Failure);
			}
			else { ++Refused; }
		}
		double DashMom = 0.0, DashEnergy = 0.0, Recoil = 0.0, JumpMom = 0.0;
		for (const FImpulseEventData& Ev : Ledger.Events)
		{
			if (Ev.Kind == EImpulseKind::Dash)
			{
				DashMom = FMath::Max(DashMom, Ev.MomentumErrorKgMs);
				DashEnergy = FMath::Max(DashEnergy, Ev.EnergyLedgerErrorJ);
			}
			if (Ev.Kind == EImpulseKind::DoubleJump) { JumpMom = FMath::Max(JumpMom, Ev.MomentumErrorKgMs); }
			if (Ev.bHasRecoil) { Recoil = FMath::Max(Recoil, Ev.RecoilTotalMomentumErrorKgMs); }
		}
		Out.DashesAllowed = DashesAllowed;
		Out.AirJumpsAllowed = JumpsAllowed;
		Out.ThirdRefusedCount = Refused;
		Out.DashMomentumErrorKgMs = DashMom;
		Out.DashEnergyLedgerErrorJ = DashEnergy;
		Out.RecoilTotalMomentumErrorKgMs = Recoil;
		Out.JumpMomentumErrorKgMs = JumpMom;
		Out.bStaminaResourcePresent = false;
		Out.Events = Ledger.Events;
		Out.bFinite = FMath::IsFinite(DashMom) && FMath::IsFinite(DashEnergy) && FMath::IsFinite(Recoil);
		return Out;
	}

	FDashWithoutSourceResult DashWithoutSourceLedger(double MassKg, double DashDvMs)
	{
		FDashWithoutSourceResult Out;
		Out.ActualDeltaP = MassKg * DashDvMs;
		Out.LedgerDeltaP = 0.0;
		Out.MomentumLedgerError = FMath::Abs(Out.ActualDeltaP - Out.LedgerDeltaP);
		return Out;
	}

	FUniformGravityResult VerletUniformGravity(double MassKg, double G, double Dt,
		double Duration, double V0, double Y0)
	{
		FUniformGravityResult Out;
		double Y = Y0, V = V0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		const double E0 = 0.5 * MassKg * V * V + MassKg * G * Y;
		for (int32 I = 0; I < Steps; ++I)
		{
			const double YNew = Y + V * Dt + 0.5 * (-G) * Dt * Dt;
			const double VNew = V + 0.5 * ((-G) + (-G)) * Dt;
			Y = YNew; V = VNew;
		}
		const double E1 = 0.5 * MassKg * V * V + MassKg * G * Y;
		const double PChange = MassKg * V - MassKg * V0;
		const double PExpected = -MassKg * G * Duration;
		Out.MomentumErrorKgMs = FMath::Abs(PChange - PExpected);
		Out.EnergyRelativeError = FMath::Abs(E1 - E0) / FMath::Max(1.e-12, FMath::Abs(E0));
		Out.FinalY = Y; Out.FinalV = V;
		Out.bFinite = FMath::IsFinite(Out.MomentumErrorKgMs) && FMath::IsFinite(Out.EnergyRelativeError);
		return Out;
	}

	FTwoBodyGravityResult VerletTwoBodyGravity(double M1, double M2, double R0,
		double Dt, double Duration, double G)
	{
		FTwoBodyGravityResult Out;
		const double Total = M1 + M2;
		FVector3d R1(-M2 / Total * R0, 0.0, 0.0);
		FVector3d R2(M1 / Total * R0, 0.0, 0.0);
		const double VRel = FMath::Sqrt(G * Total / R0);
		FVector3d V1(0.0, -M2 / Total * VRel, 0.0);
		FVector3d V2(0.0, M1 / Total * VRel, 0.0);
		auto Accel = [M1, M2, G](const FVector3d& A1, const FVector3d& A2, FVector3d& OutA1, FVector3d& OutA2)
		{
			const double DX = A2.X - A1.X, DY = A2.Y - A1.Y;
			const double D = FMath::Sqrt(DX * DX + DY * DY);
			const double F = G / (D * D * D);
			OutA1 = FVector3d(F * M2 * DX, F * M2 * DY, 0.0);
			OutA2 = FVector3d(-F * M1 * DX, -F * M1 * DY, 0.0);
		};
		FVector3d A1, A2;
		Accel(R1, R2, A1, A2);
		const double RelAccel = (A2 - A1).Size();
		const double RelAccelExpected = VRel * VRel / R0;
		const double E0 = 0.5 * M1 * V1.SizeSquared() + 0.5 * M2 * V2.SizeSquared()
			- G * M1 * M2 / (R2 - R1).Size();
		const FVector3d P0 = V1 * M1 + V2 * M2;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		for (int32 I = 0; I < Steps; ++I)
		{
			const FVector3d R1N = R1 + V1 * Dt + A1 * (0.5 * Dt * Dt);
			const FVector3d R2N = R2 + V2 * Dt + A2 * (0.5 * Dt * Dt);
			FVector3d A1N, A2N;
			Accel(R1N, R2N, A1N, A2N);
			V1 = V1 + (A1 + A1N) * (0.5 * Dt);
			V2 = V2 + (A2 + A2N) * (0.5 * Dt);
			R1 = R1N; R2 = R2N; A1 = A1N; A2 = A2N;
		}
		const FVector3d P1 = V1 * M1 + V2 * M2;
		const double E1 = 0.5 * M1 * V1.SizeSquared() + 0.5 * M2 * V2.SizeSquared()
			- G * M1 * M2 / (R2 - R1).Size();
		Out.ComMomentumDriftKgMs = (P1 - P0).Size();
		Out.EnergyRelativeDrift = FMath::Abs(E1 - E0) / FMath::Max(1.e-30, FMath::Abs(E0));
		Out.FinalSeparationM = (R2 - R1).Size();
		Out.RelativeAccelError = FMath::Abs(RelAccel - RelAccelExpected) / FMath::Max(1.e-30, RelAccelExpected);
		Out.bFinite = FMath::IsFinite(Out.ComMomentumDriftKgMs) && FMath::IsFinite(Out.EnergyRelativeDrift);
		return Out;
	}

	FLocalFieldLedgerResult LocalFieldLedger(double MassKg, double GLocal, double Dt, double Duration)
	{
		FLocalFieldLedgerResult Out;
		double V = 0.0, Impulse = 0.0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		for (int32 I = 0; I < Steps; ++I)
		{
			const double F = MassKg * GLocal;
			V += (F / MassKg) * Dt;
			Impulse += F * Dt;
		}
		Out.MomentumChangeErrorKgMs = FMath::Abs(MassKg * V - Impulse);
		Out.LedgerImpulseNs = Impulse;
		return Out;
	}

	bool HandoffAnimationToPhysics(const FAuthoritativeBodyPose& ClipPose, double MassKg,
		const FVector3d& InverseInertiaDiag, const FHandoffContract& Contract,
		bool bNaiveZeroVelocity, FHandoff3DResult& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!ClipPose.bValid || !IsPositiveFinite(MassKg) || !IsFiniteVector(ClipPose.COMWorldM)
			|| !IsFiniteVector(ClipPose.VelocityMs) || !IsFiniteVector(ClipPose.AngularMomentumWorld)
			|| !IsPositiveFinite(InverseInertiaDiag.X) || !IsPositiveFinite(InverseInertiaDiag.Y)
			|| !IsPositiveFinite(InverseInertiaDiag.Z) || !IsNonNegativeFinite(Contract.PositionTolM)
			|| !IsNonNegativeFinite(Contract.VelocityTolMs) || !IsNonNegativeFinite(Contract.MomentumTolKgMs)
			|| !IsNonNegativeFinite(Contract.AngularMomentumTolKgM2s))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		FAuthoritativeBodyPose Body = ClipPose;
		if (bNaiveZeroVelocity)
		{
			Body.VelocityMs = FVector3d::ZeroVector;
			Body.AngularMomentumWorld = FVector3d::ZeroVector;
		}
		Body.bValid = true;
		const double PositionJump = (Body.COMWorldM - ClipPose.COMWorldM).Size();
		const double VelocityJump = (Body.VelocityMs - ClipPose.VelocityMs).Size();
		const double MomentumError = (Body.VelocityMs * MassKg - ClipPose.VelocityMs * MassKg).Size();
		const double AngularError = (Body.AngularMomentumWorld - ClipPose.AngularMomentumWorld).Size();
		Out.Body = Body;
		Out.PositionJumpM = PositionJump;
		Out.VelocityJumpMs = VelocityJump;
		Out.MomentumErrorKgMs = MomentumError;
		Out.AngularMomentumErrorKgM2s = AngularError;
		Out.bAccepted = PositionJump <= Contract.PositionTolM && VelocityJump <= Contract.VelocityTolMs
			&& MomentumError <= Contract.MomentumTolKgMs && AngularError <= Contract.AngularMomentumTolKgM2s;
		if (!Out.bAccepted)
		{
			Failure = EFailure::Conservation;
		}
		return true;
	}

	bool BlendPhysicsToVisual(const FAuthoritativeBodyPose& Authoritative,
		const FVector3d& ClipStartWorldM, const FVector3d& ClipEndWorldM, double MassKg,
		double BlendTime, double Dt, const FVector3d& InjectVisualImpulseNs,
		bool bMissingPoseCapture, FVisualBlend3DResult& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Authoritative.bValid || !IsFiniteVector(Authoritative.COMWorldM)
			|| !IsFiniteVector(Authoritative.VelocityMs) || !IsFiniteVector(ClipStartWorldM)
			|| !IsFiniteVector(ClipEndWorldM) || !IsFiniteVector(InjectVisualImpulseNs)
			|| !IsPositiveFinite(MassKg) || !IsPositiveFinite(BlendTime) || !IsPositiveFinite(Dt))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		FVector3d P = Authoritative.COMWorldM;
		FVector3d V = Authoritative.VelocityMs;
		const FVector3d PBefore = V * MassKg;
		const int32 Steps = FMath::Max(1, static_cast<int32>(FMath::RoundToInt(BlendTime / Dt)));
		FVector3d Visual = bMissingPoseCapture ? ClipStartWorldM : P;
		const double VisualStartJump = (Visual - P).Size();
		FVector3d VisualEnd = Visual;
		for (int32 I = 0; I <= Steps; ++I)
		{
			const double U = static_cast<double>(I) / static_cast<double>(Steps);
			const double S = U * U * (3.0 - 2.0 * U);
			const FVector3d ClipI = ClipStartWorldM + (ClipEndWorldM - ClipStartWorldM) * S;
			Visual = P * (1.0 - S) + ClipI * S;
			VisualEnd = Visual;
			if (!InjectVisualImpulseNs.IsNearlyZero())
			{
				V += InjectVisualImpulseNs / MassKg;
			}
			P += V * Dt;
		}
		Out.VisualPositionM = VisualEnd;
		Out.VisualPositionJumpM = VisualStartJump;
		Out.BlendEndpointErrorM = (VisualEnd - ClipEndWorldM).Size();
		Out.AuthoritativeMomentumChangeKgMs = (V * MassKg - PBefore).Size();
		Out.bAuthorityMutated = false;
		return true;
	}

	bool ApplyMagicFieldImpulse(FImpulseLedger& Ledger, double MassKg,
		const FVector3d& VelocityBefore, const FMagicFieldImpulse& Source,
		double RecoilMassKg, FImpulseEventData& OutEvent, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Source.bExplicitSourceChannel || Source.SourceFieldId == 0
			|| !IsFiniteVector(Source.ImpulseNs) || !IsPositiveFinite(MassKg))
		{
			Failure = EFailure::Unfunded;
			return false;
		}
		if (!Ledger.Record(EImpulseKind::MagicField, MassKg, Source.ImpulseNs, VelocityBefore,
			RecoilMassKg, Failure, Source.SourceFieldId, true))
		{
			return false;
		}
		OutEvent = Ledger.Events.Last();
		return true;
	}
}
