// Joining / interface models (source-only experimental, SI).
#pragma once

#include "CoreMinimal.h"
#include "CraftProcessTypes.h"

namespace CraftRD1
{
	struct FSpringPair
	{
		double K1_Nm = 0.0;
		double K2_Nm = 0.0;
	};

	inline double SpringsSeriesNm(double K1, double K2)
	{
		if (!IsFinitePositive(K1) || !IsFinitePositive(K2))
		{
			return -1.0;
		}
		return 1.0 / (1.0 / K1 + 1.0 / K2);
	}

	inline double SpringsParallelNm(double K1, double K2)
	{
		if (!IsFinitePositive(K1) || !IsFinitePositive(K2))
		{
			return -1.0;
		}
		return K1 + K2;
	}

	struct FCohesiveResult
	{
		double Gc_Jm2 = 0.0;
		double TractionPa = 0.0;
		double WorkLoaded_Jm2 = 0.0;
		bool bValid = false;
	};

	// Bilinear traction-separation with linear unloading; Gc = 0.5*sigma_max*delta_c.
	inline FCohesiveResult EvaluateCohesive(double PeakTractionPa, double DeltaCM,
		double DeltaOpenM, double Damage)
	{
		FCohesiveResult R;
		if (!IsFinitePositive(PeakTractionPa) || !IsFinitePositive(DeltaCM)
			|| !IsFinitePositive(DeltaOpenM) || !FMath::IsFinite(Damage)
			|| Damage < 0.0 || Damage > 1.0)
		{
			return R;
		}
		R.bValid = true;
		R.Gc_Jm2 = 0.5 * PeakTractionPa * DeltaCM;
		if (DeltaOpenM <= DeltaCM)
		{
			R.TractionPa = PeakTractionPa * (DeltaOpenM / DeltaCM) * (1.0 - Damage);
			R.WorkLoaded_Jm2 = 0.5 * R.TractionPa * DeltaOpenM;
		}
		else
		{
			R.TractionPa = 0.0;
			R.WorkLoaded_Jm2 = R.Gc_Jm2;
		}
		return R;
	}

	// Rigid assembly via parallel-axis theorem. Parts carry own COM inertia.
	struct FRigidPart2D
	{
		double MassKg = 0.0;
		double X = 0.0;
		double Y = 0.0;
		double IzzAboutOwnCom_Kgm2 = 0.0;
	};

	inline EStatus RigidAssembly2D(const TArray<FRigidPart2D>& Parts,
		double& OutMass, double& OutCx, double& OutCy, double& OutIzz)
	{
		OutMass = OutCx = OutCy = OutIzz = 0.0;
		if (Parts.Num() == 0)
		{
			return EStatus::InvalidInput;
		}
		double FirstX = 0.0;
		double FirstY = 0.0;
		for (const FRigidPart2D& P : Parts)
		{
			if (!IsFinitePositive(P.MassKg) || !FMath::IsFinite(P.X) || !FMath::IsFinite(P.Y)
				|| !IsFiniteNonNegative(P.IzzAboutOwnCom_Kgm2))
			{
				return EStatus::InvalidInput;
			}
			OutMass += P.MassKg;
			FirstX += P.MassKg * P.X;
			FirstY += P.MassKg * P.Y;
		}
		OutCx = FirstX / OutMass;
		OutCy = FirstY / OutMass;
		for (const FRigidPart2D& P : Parts)
		{
			const double Dx = P.X - OutCx;
			const double Dy = P.Y - OutCy;
			OutIzz += P.IzzAboutOwnCom_Kgm2 + P.MassKg * (Dx * Dx + Dy * Dy);
		}
		return EStatus::Ok;
	}

	// E3-linked mesh objectivity is NOT claimed. Callers must keep fracture
	// energy calibration and smeared-crack objectivity OPEN.
	inline EStatus EvaluateInterfaceFractureEnergy_BlockedE3()
	{
		return EStatus::BlockedPhysics;
	}
}
