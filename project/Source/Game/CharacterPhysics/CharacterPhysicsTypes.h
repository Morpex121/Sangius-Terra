#pragma once

#include "CoreMinimal.h"
#include "Physics/PhysicalUnits.h"

// CHARACTER-PHYSICS-NATIVE-1: original reduced-order character physics kernels.
// SI internally (m, kg, s, rad, N, N*s, J, kg*m^2); cm conversion only at the
// UE boundary through PhysicalUnits. All symbols are in one namespace and
// never opened with a file-scope using directive (unity-build safety).
namespace CharacterPhysicsNative
{
	constexpr double G0 = PhysicalUnits::StandardGravity;       // m/s^2
	constexpr double GravitationalConstant = PhysicalUnits::GravitationalConstant;
	constexpr int32 Seed = 20261224;
	constexpr int32 MaxLinks = 8;
	constexpr double Pi = 3.14159265358979323846;

	enum class EFailure : uint8
	{
		None,
		NonFinite,
		InvalidInput,
		OutOfRange,
		Conditioning,
		Conservation,
		Unfunded,
		Capacity,
		Unsupported,
		Diverged
	};

	inline bool IsFiniteNumber(double Value)
	{
		return FMath::IsFinite(Value);
	}

	inline bool IsFiniteVector(const FVector3d& Value)
	{
		return FMath::IsFinite(Value.X) && FMath::IsFinite(Value.Y) && FMath::IsFinite(Value.Z);
	}

	inline bool IsPositiveFinite(double Value)
	{
		return FMath::IsFinite(Value) && Value > 0.0;
	}

	inline bool IsNonNegativeFinite(double Value)
	{
		return FMath::IsFinite(Value) && Value >= 0.0;
	}

	inline double ClampAbsFinite(double Value, double Limit)
	{
		if (!FMath::IsFinite(Value) || !FMath::IsFinite(Limit) || Limit < 0.0)
		{
			return 0.0;
		}
		return FMath::Clamp(Value, -Limit, Limit);
	}

	inline FVector3d SafeNormal(const FVector3d& Value)
	{
		const double SizeSq = Value.X * Value.X + Value.Y * Value.Y + Value.Z * Value.Z;
		if (!FMath::IsFinite(SizeSq) || SizeSq <= 1.e-30)
		{
			return FVector3d::ZeroVector;
		}
		return Value / FMath::Sqrt(SizeSq);
	}

	struct FPlanarPoint
	{
		double X = 0.0;
		double Y = 0.0;
	};

	/** Authoritative gameplay pose shared by handoff and read-only visual snapshot.
	 *  SI units; Generation invalidates stale snapshots/events after respawn. */
	struct FAuthoritativeBodyPose
	{
		FVector3d COMWorldM = FVector3d::ZeroVector;
		FVector3d VelocityMs = FVector3d::ZeroVector;
		FQuat4d Orientation = FQuat4d::Identity;
		FVector3d AngularMomentumWorld = FVector3d::ZeroVector;
		uint64 Generation = 0;
		bool bValid = false;
	};

	struct FSphereBodyInertia
	{
		double MassKg = 0.0;
		FVector3d InverseInertiaDiag = FVector3d::ZeroVector;
		bool IsValid() const
		{
			return IsPositiveFinite(MassKg)
				&& IsPositiveFinite(InverseInertiaDiag.X)
				&& IsPositiveFinite(InverseInertiaDiag.Y)
				&& IsPositiveFinite(InverseInertiaDiag.Z);
		}
	};

	/** dK = work of a point impulse: v_p . J + 0.5 * (J^2/m + (r x J) . I^-1 (r x J)). */
	inline double PointImpulseEnergyDeltaJ(const FVector3d& LinearVelocityMs,
		const FVector3d& AngularVelocityRadS, const FVector3d& R, const FVector3d& ImpulseNs,
		double MassKg, const FVector3d& InverseInertiaDiag)
	{
		const FVector3d PointVelocity = LinearVelocityMs + FVector3d::CrossProduct(AngularVelocityRadS, R);
		const FVector3d AngularImpulse = FVector3d::CrossProduct(R, ImpulseNs);
		const double Linear = FVector3d::DotProduct(PointVelocity, ImpulseNs);
		const FVector3d AngularDelta = FVector3d(AngularImpulse.X * InverseInertiaDiag.X,
			AngularImpulse.Y * InverseInertiaDiag.Y, AngularImpulse.Z * InverseInertiaDiag.Z);
		const double Quadratic = 0.5 * (FVector3d::DotProduct(ImpulseNs, ImpulseNs) / MassKg
			+ FVector3d::DotProduct(AngularImpulse, AngularDelta));
		return Linear + Quadratic;
	}
}
