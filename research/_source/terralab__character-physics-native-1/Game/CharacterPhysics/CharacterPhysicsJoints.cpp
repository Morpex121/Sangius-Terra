#include "CharacterPhysicsJoints.h"

namespace CharacterPhysicsNative
{
	FImpedanceGains ComputeImpedanceGains(double InertiaKgM2, double OmegaN, double Zeta)
	{
		FImpedanceGains Out;
		Out.KpNmPerRad = InertiaKgM2 * OmegaN * OmegaN;
		Out.KdNmSPerRad = 2.0 * Zeta * InertiaKgM2 * OmegaN;
		return Out;
	}

	FPDJointResult SimulatePDJoint(double Theta0, double ThetaTarget, double InertiaKgM2,
		double Kp, double Kd, double Dt, double Duration, bool bTorqueLimited,
		double TorqueMaxNm, bool bClampLimit, double ClampLimitRad)
	{
		FPDJointResult Out;
		if (!IsFiniteNumber(Theta0) || !IsFiniteNumber(ThetaTarget) || !IsPositiveFinite(InertiaKgM2)
			|| !FMath::IsFinite(Kp) || !FMath::IsFinite(Kd) || !IsPositiveFinite(Dt) || !IsPositiveFinite(Duration))
		{
			Out.bFinite = false;
			return Out;
		}
		double Theta = Theta0;
		double Omega = 0.0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		double MaxAbsTheta = FMath::Abs(Theta);
		double LimitImpulse = 0.0;
		double WorkProxy = 0.0;
		bool bDiverged = false;
		for (int32 I = 0; I < Steps; ++I)
		{
			double Tau = Kp * (ThetaTarget - Theta) - Kd * Omega;
			if (bTorqueLimited)
			{
				Tau = ClampAbsFinite(Tau, TorqueMaxNm);
			}
			const double Alpha = Tau / InertiaKgM2;
			Omega += Alpha * Dt;
			Theta += Omega * Dt;
			if (bClampLimit && Theta > ClampLimitRad)
			{
				Theta = ClampLimitRad;
				if (Omega > 0.0)
				{
					LimitImpulse += InertiaKgM2 * FMath::Abs(Omega);
					Omega = 0.0;
				}
			}
			if (!FMath::IsFinite(Theta) || !FMath::IsFinite(Omega)
				|| FMath::Abs(Theta) > 1.e6 || FMath::Abs(Omega) > 1.e6)
			{
				bDiverged = true;
				break;
			}
			MaxAbsTheta = FMath::Max(MaxAbsTheta, FMath::Abs(Theta));
			WorkProxy += FMath::Abs(Tau * Omega * Dt);
		}
		Out.Theta = Theta; Out.Omega = Omega;
		Out.MaxAbsTheta = MaxAbsTheta;
		Out.FinalAbsTheta = FMath::Abs(Theta);
		Out.LimitImpulse = LimitImpulse;
		Out.ActuatorWorkProxyJ = WorkProxy;
		Out.bDiverged = bDiverged;
		Out.bFinite = FMath::IsFinite(Theta) && FMath::IsFinite(Omega);
		return Out;
	}

	bool RunPDStabilityScenario(FPDStabilitySummary& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		const double Masses[4] = {0.2, 1.0, 5.0, 20.0};
		const double Dts[4] = {1.0 / 240.0, 1.0 / 120.0, 1.0 / 60.0, 1.0 / 30.0};
		const double L = 0.3, Wn = 20.0, Zeta = 0.7, Theta0 = 0.5, Duration = 4.0;
		bool bAllBounded = true;
		double MaxFinal = 0.0;
		double MaxMassDiff = 0.0;
		for (int32 D = 0; D < 4; ++D)
		{
			FPDJointResult PerMass[4];
			for (int32 MI = 0; MI < 4; ++MI)
			{
				const double J = Masses[MI] * L * L;
				const FImpedanceGains Gains = ComputeImpedanceGains(J, Wn, Zeta);
				PerMass[MI] = SimulatePDJoint(Theta0, 0.0, J, Gains.KpNmPerRad, Gains.KdNmSPerRad, Dts[D], Duration);
				if (PerMass[MI].MaxAbsTheta > Theta0 + 1.e-12 || PerMass[MI].bDiverged)
				{
					bAllBounded = false;
				}
				MaxFinal = FMath::Max(MaxFinal, PerMass[MI].FinalAbsTheta);
			}
			const FPDJointResult& Base = PerMass[0];
			for (int32 MI = 1; MI < 4; ++MI)
			{
				MaxMassDiff = FMath::Max(MaxMassDiff, FMath::Abs(PerMass[MI].Theta - Base.Theta));
				MaxMassDiff = FMath::Max(MaxMassDiff, FMath::Abs(PerMass[MI].Omega - Base.Omega));
			}
		}
		const double J = 1.0 * L * L;
		const FPDJointResult Big = SimulatePDJoint(Theta0, 0.0, J, J * Wn * Wn,
			2.0 * Zeta * J * Wn, 0.25, Duration);
		const double KpFix = 400.0, KdFix = 28.0;
		const FPDJointResult J20 = SimulatePDJoint(Theta0, 0.0, 20.0, KpFix, KdFix, 1.0 / 60.0, 1.0);
		const FPDJointResult J1 = SimulatePDJoint(Theta0, 0.0, 1.0, KpFix, KdFix, 1.0 / 60.0, 1.0);
		double Spread = FMath::Abs(J20.MaxAbsTheta - J1.MaxAbsTheta);
		Spread = FMath::Max(Spread, FMath::Abs(J20.Theta - J1.Theta));
		const FPDJointResult Low = SimulatePDJoint(Theta0, 0.0, 0.2, KpFix, KdFix, 1.0 / 60.0, 1.0);
		const FPDJointResult ZeroDamp = SimulatePDJoint(Theta0, 0.0, J, J * Wn * Wn, 0.0, 1.0 / 60.0, Duration);

		Out.bNominalGridMaxAbsThetaNeverExceedsInitial = bAllBounded;
		Out.NominalGridFinalAbsThetaRad = MaxFinal;
		Out.NominalGridMaxMassResponseDifferenceRad = MaxMassDiff;
		Out.bDt025NominalDiverges = Big.bDiverged;
		Out.FixedGainMassResponseSpreadRad = Spread;
		Out.bFixedGainLowMassDt160Unstable = Low.bDiverged;
		Out.ZeroDampingFinalThetaAbsRad = ZeroDamp.FinalAbsTheta;
		Out.bFinite = FMath::IsFinite(MaxFinal) && FMath::IsFinite(MaxMassDiff) && FMath::IsFinite(Spread)
			&& FMath::IsFinite(Out.ZeroDampingFinalThetaAbsRad);
		if (!Out.bFinite)
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		return true;
	}

	bool ComputeSubstepCount(double Dt, const FSubstepPolicy& Policy, int32& OutSubsteps,
		EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!IsPositiveFinite(Dt) || !IsPositiveFinite(Policy.MaxSubstepDt)
			|| Policy.MaxSubsteps <= 0 || !IsPositiveFinite(Policy.MaxGlobalTorqueNm))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const double Needed = FMath::CeilToDouble(Dt / Policy.MaxSubstepDt);
		if (!FMath::IsFinite(Needed) || Needed > static_cast<double>(Policy.MaxSubsteps))
		{
			Failure = EFailure::Capacity;
			return false;
		}
		OutSubsteps = FMath::Max(1, static_cast<int32>(Needed));
		return true;
	}

	bool StepReducedChain(const FReducedChainSpec& Spec, const double* DesiredQ,
		const FReducedChainState& In, const FSubstepPolicy& Policy, FReducedChainState& Out,
		FActuatorLedger& InOutLedger, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (Spec.LinkCount <= 0 || Spec.LinkCount > MaxLinks || !DesiredQ
			|| !FMath::IsFinite(Spec.GravityMs2) || !FMath::IsFinite(Spec.GravityTorqueScale))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		for (int32 I = 0; I < Spec.LinkCount; ++I)
		{
			const FReducedLink& L = Spec.Links[I];
			const FReducedJoint& J = Spec.Joints[I];
			if (!IsPositiveFinite(L.MassKg) || !IsNonNegativeFinite(L.LinkLengthM) || !IsPositiveFinite(L.InertiaKgM2)
				|| !FMath::IsFinite(J.Kp) || !FMath::IsFinite(J.Kd) || J.Kp < 0.0 || J.Kd < 0.0
				|| (J.bTorqueLimited && !IsPositiveFinite(J.TorqueMaxNm))
				|| (J.bLimitEnabled && (!FMath::IsFinite(J.LimitMinRad) || !FMath::IsFinite(J.LimitMaxRad)
					|| J.LimitMinRad > J.LimitMaxRad))
				|| !FMath::IsFinite(DesiredQ[I]) || !FMath::IsFinite(In.Q[I]) || !FMath::IsFinite(In.Omega[I]))
			{
				Failure = EFailure::InvalidInput;
				return false;
			}
		}
		if (!FMath::IsFinite(In.RootZM) || !FMath::IsFinite(In.RootVzMs) || !FMath::IsFinite(In.GroundZM))
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		int32 Substeps = 0;
		if (!ComputeSubstepCount(Policy.FixedDt, Policy, Substeps, Failure))
		{
			return false;
		}
		FReducedChainState Next = In;
		FActuatorLedger Ledger = InOutLedger;
		const double H = Policy.FixedDt / static_cast<double>(Substeps);
		for (int32 Sub = 0; Sub < Substeps; ++Sub)
		{
			for (int32 I = 0; I < Spec.LinkCount; ++I)
			{
				const FReducedLink& L = Spec.Links[I];
				const FReducedJoint& J = Spec.Joints[I];
				double Tau = J.Kp * (DesiredQ[I] - Next.Q[I]) - J.Kd * Next.Omega[I];
				if (Spec.GravityTorqueScale != 0.0)
				{
					Tau += -Spec.GravityTorqueScale * L.MassKg * Spec.GravityMs2 * L.LinkLengthM * FMath::Sin(Next.Q[I]);
				}
				const bool bWasLimited = J.bTorqueLimited && FMath::Abs(Tau) > J.TorqueMaxNm;
				if (J.bTorqueLimited)
				{
					Tau = ClampAbsFinite(Tau, J.TorqueMaxNm);
				}
				const bool bGlobalLimited = FMath::Abs(Tau) > Policy.MaxGlobalTorqueNm;
				if (bGlobalLimited)
				{
					Tau = ClampAbsFinite(Tau, Policy.MaxGlobalTorqueNm);
				}
				if (bWasLimited) { ++Ledger.SaturatedSteps; }
				if (bGlobalLimited) { ++Ledger.LimitedSteps; }
				const double Alpha = Tau / L.InertiaKgM2;
				Next.Omega[I] += Alpha * H;
				Next.Q[I] += Next.Omega[I] * H;
				if (J.bLimitEnabled)
				{
					if (Next.Q[I] > J.LimitMaxRad)
					{
						Next.Q[I] = J.LimitMaxRad;
						if (Next.Omega[I] > 0.0)
						{
							Ledger.LimitImpulseNs += L.InertiaKgM2 * FMath::Abs(Next.Omega[I]);
							Next.Omega[I] = 0.0;
						}
					}
					else if (Next.Q[I] < J.LimitMinRad)
					{
						Next.Q[I] = J.LimitMinRad;
						if (Next.Omega[I] < 0.0)
						{
							Ledger.LimitImpulseNs += L.InertiaKgM2 * FMath::Abs(Next.Omega[I]);
							Next.Omega[I] = 0.0;
						}
					}
				}
				const double Work = Tau * Next.Omega[I] * H;
				Ledger.SignedWorkJ += Work;
				if (Work >= 0.0) { Ledger.PositiveWorkJ += Work; }
				else { Ledger.NegativeWorkJ += -Work; }
				Ledger.MagnitudeWorkProxyJ += FMath::Abs(Work);
				if (!FMath::IsFinite(Next.Q[I]) || !FMath::IsFinite(Next.Omega[I])
					|| FMath::Abs(Next.Q[I]) > 1.e6 || FMath::Abs(Next.Omega[I]) > 1.e6)
				{
					Failure = EFailure::Diverged;
					return false;
				}
			}
			Next.RootVzMs -= Spec.GravityMs2 * H;
			Next.RootZM += Next.RootVzMs * H;
			if (Next.RootZM < Next.GroundZM)
			{
				Next.RootZM = Next.GroundZM;
				if (Next.RootVzMs < 0.0) { Next.RootVzMs = 0.0; }
			}
			if (!FMath::IsFinite(Next.RootZM) || !FMath::IsFinite(Next.RootVzMs))
			{
				Failure = EFailure::NonFinite;
				return false;
			}
			++Ledger.SubstepsExecuted;
		}
		Next.TimeS = In.TimeS + Policy.FixedDt;
		Out = Next;
		Ledger.bFinite = FMath::IsFinite(Ledger.SignedWorkJ) && FMath::IsFinite(Ledger.PositiveWorkJ)
			&& FMath::IsFinite(Ledger.NegativeWorkJ) && FMath::IsFinite(Ledger.MagnitudeWorkProxyJ)
			&& FMath::IsFinite(Ledger.LimitImpulseNs);
		if (!Ledger.bFinite)
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		InOutLedger = Ledger;
		return true;
	}
}
