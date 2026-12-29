// MatterSeparationTypes.h — isolated research DTOs (SI, double). NOT compiled in this task.
// No production call sites; no Build.cs/Config/Content changes. BUILD=NOT_RUN.
#pragma once
#include <math.h>
#include <stdint.h>

namespace MatterSeparationRd
{
	enum class EFailure : uint8_t
	{
		None = 0, InvalidInput, NonFinite, NoSplit, NoSplitDegenerate, OpenOutput,
		MassMismatch, MomentumMismatch, AngularMismatch, EnthalpyMismatch,
		CompositionMismatch, InertiaMismatch, EnergyCreation, StaleGeneration,
		VolumeMismatch, Capacity
	};

	struct FVec3
	{
		double X = 0.0, Y = 0.0, Z = 0.0;
	};

	inline FVec3 MrVecAdd(const FVec3& A, const FVec3& B) { return FVec3{ A.X + B.X, A.Y + B.Y, A.Z + B.Z }; }
	inline FVec3 MrVecSub(const FVec3& A, const FVec3& B) { return FVec3{ A.X - B.X, A.Y - B.Y, A.Z - B.Z }; }
	inline FVec3 MrVecMul(const FVec3& A, double S) { return FVec3{ A.X * S, A.Y * S, A.Z * S }; }
	inline double MrDot(const FVec3& A, const FVec3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
	inline FVec3 MrCross(const FVec3& A, const FVec3& B)
	{
		return FVec3{ A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X };
	}
	inline bool MrFinite(double V) { return isfinite(V) != 0; }
	inline bool MrFinite3(const FVec3& V) { return MrFinite(V.X) && MrFinite(V.Y) && MrFinite(V.Z); }

	// Stable identity: parent + generation + child ordinal (deterministic, no pointers).
	struct FStableId
	{
		uint64_t Parent = 0;
		uint32_t Generation = 0;
		uint32_t Ordinal = 0;
		bool operator==(const FStableId& O) const
		{
			return Parent == O.Parent && Generation == O.Generation && Ordinal == O.Ordinal;
		}
	};

	// Synthetic layered soft material descriptor (game fixture only; no medical thresholds).
	enum class ELayerKind : uint8_t { ElasticShell = 0, SoftMatrix = 1, ActiveFiber = 2, RigidElement = 3, FluidReservoir = 4 };

	struct FLayer
	{
		ELayerKind Kind = ELayerKind::SoftMatrix;
		double Fraction = 0.0;      // volumetric fraction, sum = 1
		double MuPa = 0.0;          // shear modulus, Pa
		double LambdaPa = 0.0;      // first Lame parameter, Pa
		double FiberK1Pa = 0.0;     // HGO fiber stiffness, Pa
		double FiberK2 = 0.0;       // dimensionless HGO exponent
		FVec3 FiberDir = FVec3{ 1.0, 0.0, 0.0 };
		double DensityKgM3 = 1000.0;
		double SpecificHeatJPerKgK = 3500.0;
	};

	// Explicit conserved ledger. No implicit "loss" scalar.
	struct FLedger
	{
		double MassKg = 0.0;
		FVec3 MomentumKgMS = FVec3{};
		FVec3 AngularMomentumKgM2S = FVec3{};
		double EnthalpyJ = 0.0;
		double FractureJ = 0.0;
		double ThermalJ = 0.0;
		double LossJ = 0.0;
		double ExternalJ = 0.0;
		double ResidualJ = 0.0; // measured residual, never hidden
	};

	struct FBodyState
	{
		FStableId Id;
		double DensityKgM3 = 2500.0;
		double CpJPerKgK = 840.0;
		double TemperatureK = 300.0;
		FVec3 VelocityMS = FVec3{};
		FVec3 OmegaRadS = FVec3{};
		bool bRetired = false;
	};
}
