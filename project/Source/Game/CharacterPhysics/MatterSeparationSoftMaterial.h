// MatterSeparationSoftMaterial.h — synthetic layered soft material (Neo-Hookean + HGO fiber).
// Large deformation, near-incompressibility, anisotropy and functional layer weights.
// Synthetic game fixtures only; no real human injury thresholds.
#pragma once
#include "MatterSeparationTypes.h"

namespace MatterSeparationRd
{
	double GripForceN(double Strain);
    double GripStrain(double ForceN);

	struct FMat3
	{
		double M[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	};

	struct FSoftResponse
	{
		double EnergyDensityJPerM3 = 0.0;
		FMat3 FirstPiolaPa;
		double DetF = 0.0;
		double FiberI4 = 1.0;
		EFailure Failure = EFailure::None;
	};

	bool MrDeterminant(const double M[3][3], double& OutDet);
	bool MrInverseTranspose(const double M[3][3], double OutInvT[3][3]);
	double MrNeoHookeanEnergy(const double F[3][3], double MuPa, double LambdaPa);
	bool MrNeoHookeanPK1(const double F[3][3], double MuPa, double LambdaPa, double OutP[3][3]);
	double MrFiberEnergy(const double F[3][3], const FVec3& FiberDir, double K1Pa, double K2);
	bool MrFiberPK1(const double F[3][3], const FVec3& FiberDir, double K1Pa, double K2, double OutP[3][3]);
	// Evaluate one synthetic layer and accumulate weighted energy/PK1 into response.
	bool MrAccumulateLayer(const FLayer& Layer, const double F[3][3], double& InOutEnergy,
		double InOutP[3][3], FSoftResponse& Out);
	// Layered composite: weights are volumetric fractions (sum must be 1 within 1e-9).
	bool MrEvaluateLayered(const FLayer* Layers, int32_t LayerCount, const double F[3][3], FSoftResponse& Out);
}
