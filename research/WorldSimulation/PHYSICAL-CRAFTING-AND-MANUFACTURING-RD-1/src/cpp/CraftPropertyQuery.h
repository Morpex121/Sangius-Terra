// Composite product property queries computed from component state (source-only).
// No hardcoded item stats, no hidden combat damage multipliers.
#pragma once

#include "CoreMinimal.h"
#include "CraftProcessTypes.h"
#include "CraftProcessHistory.h"

namespace CraftRD1
{
	struct FBoxComponent
	{
		FEntityId Entity;
		double SizeM[3] = {0.0, 0.0, 0.0};
		double CenterM[3] = {0.0, 0.0, 0.0};
		double DensityKgM3 = 0.0;
		double YoungModulusPa = 0.0;
		double Yield0Pa = 0.0;
		double HardeningPa = 0.0;
		double AlphaPlastic = 0.0;
	};

	// Exact box inertia about its own COM:
	// Ixx = m/12*(sy^2+sz^2), etc. Returns false on degenerate input.
	inline bool BoxOwnProperties(const FBoxComponent& Box, double& OutMass,
		double& OutIxx, double& OutIyy, double& OutIzz)
	{
		if (!IsFinitePositive(Box.SizeM[0]) || !IsFinitePositive(Box.SizeM[1])
			|| !IsFinitePositive(Box.SizeM[2]) || !IsFinitePositive(Box.DensityKgM3))
		{
			return false;
		}
		const double V = Box.SizeM[0] * Box.SizeM[1] * Box.SizeM[2];
		OutMass = V * Box.DensityKgM3;
		OutIxx = OutMass / 12.0 * (Box.SizeM[1] * Box.SizeM[1] + Box.SizeM[2] * Box.SizeM[2]);
		OutIyy = OutMass / 12.0 * (Box.SizeM[0] * Box.SizeM[0] + Box.SizeM[2] * Box.SizeM[2]);
		OutIzz = OutMass / 12.0 * (Box.SizeM[0] * Box.SizeM[0] + Box.SizeM[1] * Box.SizeM[1]);
		return true;
	}

	// Assembly mass/COM/3x3 inertia (kg m^2) from component state.
	inline EStatus QueryAssembly(const TArray<FBoxComponent>& Parts, FMassProperties& Out)
	{
		Out = FMassProperties();
		if (Parts.Num() == 0)
		{
			return EStatus::InvalidInput;
		}
		double First[3] = {0.0, 0.0, 0.0};
		double IOrigin[3][3] = {{0.0}};
		double TotalMass = 0.0;
		for (const FBoxComponent& B : Parts)
		{
			double M = 0.0, Ixx = 0.0, Iyy = 0.0, Izz = 0.0;
			if (!BoxOwnProperties(B, M, Ixx, Iyy, Izz)
				|| !FMath::IsFinite(B.CenterM[0]) || !FMath::IsFinite(B.CenterM[1]) || !FMath::IsFinite(B.CenterM[2]))
			{
				return EStatus::InvalidInput;
			}
			const double Cx = B.CenterM[0];
			const double Cy = B.CenterM[1];
			const double Cz = B.CenterM[2];
			TotalMass += M;
			First[0] += M * Cx;
			First[1] += M * Cy;
			First[2] += M * Cz;
			// Parallel axis: I_origin = I_own + M*(|c|^2 E - c c^T)
			IOrigin[0][0] += Ixx + M * (Cy * Cy + Cz * Cz);
			IOrigin[1][1] += Iyy + M * (Cx * Cx + Cz * Cz);
			IOrigin[2][2] += Izz + M * (Cx * Cx + Cy * Cy);
			IOrigin[0][1] -= M * Cx * Cy;
			IOrigin[1][0] = IOrigin[0][1];
			IOrigin[0][2] -= M * Cx * Cz;
			IOrigin[2][0] = IOrigin[0][2];
			IOrigin[1][2] -= M * Cy * Cz;
			IOrigin[2][1] = IOrigin[1][2];
		}
		Out.MassKg = TotalMass;
		for (int32 a = 0; a < 3; ++a)
		{
			Out.CenterOfMassM[a] = First[a] / TotalMass;
		}
		const double Cx = Out.CenterOfMassM[0];
		const double Cy = Out.CenterOfMassM[1];
		const double Cz = Out.CenterOfMassM[2];
		const double C2 = Cx * Cx + Cy * Cy + Cz * Cz;
		for (int32 a = 0; a < 3; ++a)
		{
			for (int32 b = 0; b < 3; ++b)
			{
				const double Shift = TotalMass * ((a == b ? C2 : 0.0) - Out.CenterOfMassM[a] * Out.CenterOfMassM[b]);
				Out.InertiaKgM2[a][b] = IOrigin[a][b] - Shift;
			}
		}
		return EStatus::Ok;
	}

	inline double YieldStressPa(const FBoxComponent& B)
	{
		return YieldStressEstimatePa(B.Yield0Pa, B.HardeningPa, B.AlphaPlastic);
	}

	inline double BeamAxialStiffnessNm(double YoungModulusPa, double AreaM2, double LengthM)
	{
		if (!IsFinitePositive(YoungModulusPa) || !IsFinitePositive(AreaM2) || !IsFinitePositive(LengthM))
		{
			return -1.0;
		}
		return YoungModulusPa * AreaM2 / LengthM;
	}
}
