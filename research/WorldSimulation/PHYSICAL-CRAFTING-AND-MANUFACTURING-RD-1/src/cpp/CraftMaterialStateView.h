// Experimental material state validation and enthalpy segments (source-only).
// Mirrors the frozen SPEC GATE C/D contract; calls no SMS/Matter API.
#pragma once

#include "CoreMinimal.h"
#include "CraftProcessTypes.h"

namespace CraftRD1
{
	struct FThermalSegmentModel
	{
		double CpSolid_JkgK = 0.0;
		double CpLiquid_JkgK = 0.0;
		double TmeltK = 0.0;
		double LatentFusion_Jkg = 0.0;
		double TrefK = 0.0;

		bool IsValid() const
		{
			return IsFinitePositive(CpSolid_JkgK) && IsFinitePositive(CpLiquid_JkgK)
				&& FMath::IsFinite(TmeltK) && IsFiniteNonNegative(LatentFusion_Jkg);
		}

		double EnthalpyJPerKg(double TemperatureK, double SolidFraction) const
		{
			if (!IsValid() || !FMath::IsFinite(TemperatureK) || TemperatureK < TrefK)
			{
				return -1.0;
			}
			if (TemperatureK < TmeltK - 1.0e-9)
			{
				return CpSolid_JkgK * (TemperatureK - TrefK);
			}
			if (TemperatureK > TmeltK + 1.0e-9)
			{
				return CpSolid_JkgK * (TmeltK - TrefK) + LatentFusion_Jkg
					+ CpLiquid_JkgK * (TemperatureK - TmeltK);
			}
			const double Fs = FMath::Clamp(SolidFraction, 0.0, 1.0);
			return CpSolid_JkgK * (TmeltK - TrefK) + (1.0 - Fs) * LatentFusion_Jkg;
		}

		// Explicit segments only; never falls through to a gas branch.
		bool StateFromEnthalpy(double EnthalpyJPerKg, double& OutTemperatureK, double& OutSolidFraction) const
		{
			OutTemperatureK = TrefK;
			OutSolidFraction = 1.0;
			if (!IsValid() || !IsFiniteNonNegative(EnthalpyJPerKg))
			{
				return false;
			}
			const double HSolid = CpSolid_JkgK * (TmeltK - TrefK);
			const double HLiquid = HSolid + LatentFusion_Jkg;
			if (EnthalpyJPerKg < HSolid)
			{
				OutTemperatureK = TrefK + EnthalpyJPerKg / CpSolid_JkgK;
				OutSolidFraction = 1.0;
				return true;
			}
			if (EnthalpyJPerKg <= HLiquid)
			{
				OutTemperatureK = TmeltK;
				OutSolidFraction = LatentFusion_Jkg > 0.0
					? FMath::Clamp(1.0 - (EnthalpyJPerKg - HSolid) / LatentFusion_Jkg, 0.0, 1.0)
					: 0.0;
				return true;
			}
			OutTemperatureK = TmeltK + (EnthalpyJPerKg - HLiquid) / CpLiquid_JkgK;
			OutSolidFraction = 0.0;
			return true;
		}
	};

	// Validates a mass-fraction composition: non-empty, finite, sums to 1.
	inline EStatus ValidateComposition(const TArray<FSpeciesFraction>& In)
	{
		if (In.Num() == 0)
		{
			return EStatus::InvalidInput;
		}
		double Sum = 0.0;
		for (const FSpeciesFraction& S : In)
		{
			if (S.Species.IsNone() || !FMath::IsFinite(S.Fraction) || S.Fraction < 0.0
				|| S.Basis != ECompositionBasis::MassFraction)
			{
				return EStatus::InvalidInput;
			}
			Sum += S.Fraction;
		}
		return FMath::Abs(Sum - 1.0) <= 1.0e-9 ? EStatus::Ok : EStatus::InvalidInput;
	}

	inline EStatus ValidateStateView(const FMaterialStateView& V)
	{
		if (!V.Entity.IsValid() || V.Generation < 0)
		{
			return EStatus::InvalidInput;
		}
		if (!IsFinitePositive(V.MassKg) || !IsFiniteNonNegative(V.VolumeM3)
			|| !FMath::IsFinite(V.EnthalpyJ) || !FMath::IsFinite(V.TemperatureK)
			|| !FMath::IsFinite(V.SolidFraction) || V.SolidFraction < 0.0 || V.SolidFraction > 1.0
			|| !IsFiniteNonNegative(V.AlphaPlastic) || !IsFiniteNonNegative(V.Damage))
		{
			return EStatus::InvalidInput;
		}
		return ValidateComposition(V.Composition);
	}

	// Mixture of extensive enthalpy is the only unconditional rule used here.
	// Strength linear interpolation is deliberately absent: marked ESTIMATE only
	// in the Python prototype and never used as metallurgy.
	inline bool MixEnthalpy(double MassA, double EnthalpyA, double MassB, double EnthalpyB,
		double& OutMass, double& OutEnthalpy)
	{
		if (!IsFinitePositive(MassA) || !IsFinitePositive(MassB)
			|| !FMath::IsFinite(EnthalpyA) || !FMath::IsFinite(EnthalpyB))
		{
			return false;
		}
		OutMass = MassA + MassB;
		OutEnthalpy = EnthalpyA + EnthalpyB;
		return FMath::IsFinite(OutMass) && FMath::IsFinite(OutEnthalpy);
	}
}
