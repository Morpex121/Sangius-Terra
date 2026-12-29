// Minimal internal-variable process history (source-only experimental).
// Current state + provenance + aggregated stats; not an unbounded micro-event log.
#pragma once

#include "CoreMinimal.h"
#include "CraftProcessTypes.h"

namespace CraftRD1
{
	struct FProcessHistory
	{
		double AlphaPlastic = 0.0;          // equivalent plastic strain accumulator
		double Damage = 0.0;                // [0,1] scalar damage
		double SolidFraction = 1.0;         // current phase fraction
		double PeakTemperatureK = 293.15;
		double ThermalCycleCount = 0.0;
		double CumulativeMechanicalWorkJ = 0.0;
		double CumulativeHeatExchangeJ = 0.0;
		TArray<FName> ProvenanceTags;
	};

	inline EStatus ApplyPlasticStrain(FProcessHistory& H, double DEqPlasticStrain,
		double PlasticWorkJ)
	{
		if (!IsFiniteNonNegative(DEqPlasticStrain) || !IsFiniteNonNegative(PlasticWorkJ))
		{
			return EStatus::InvalidInput;
		}
		H.AlphaPlastic += DEqPlasticStrain;
		H.CumulativeMechanicalWorkJ += PlasticWorkJ;
		return EStatus::Ok;
	}

	inline EStatus ApplyThermalStep(FProcessHistory& H, double TemperatureK, double HeatExchangeJ)
	{
		if (!FMath::IsFinite(TemperatureK) || TemperatureK < 0.0 || !FMath::IsFinite(HeatExchangeJ))
		{
			return EStatus::InvalidInput;
		}
		H.PeakTemperatureK = FMath::Max(H.PeakTemperatureK, TemperatureK);
		H.CumulativeHeatExchangeJ += HeatExchangeJ;
		return EStatus::Ok;
	}

	inline EStatus ApplyPhaseFraction(FProcessHistory& H, double InSolidFraction)
	{
		if (!FMath::IsFinite(InSolidFraction) || InSolidFraction < 0.0 || InSolidFraction > 1.0)
		{
			return EStatus::InvalidInput;
		}
		if (H.SolidFraction > InSolidFraction + 1.0e-12)
		{
			H.ThermalCycleCount += 1.0;
		}
		H.SolidFraction = InSolidFraction;
		return EStatus::Ok;
	}

	// Linear isotropic hardening estimate: sy(alpha) = sy0 + H * alpha.
	// Valid only inside the declared small-strain J2 model; not real hardness.
	inline double YieldStressEstimatePa(double Sy0Pa, double HPa, double AlphaPlastic)
	{
		if (!IsFiniteNonNegative(Sy0Pa) || !IsFiniteNonNegative(HPa) || !IsFiniteNonNegative(AlphaPlastic))
		{
			return -1.0;
		}
		return Sy0Pa + HPa * AlphaPlastic;
	}
}
