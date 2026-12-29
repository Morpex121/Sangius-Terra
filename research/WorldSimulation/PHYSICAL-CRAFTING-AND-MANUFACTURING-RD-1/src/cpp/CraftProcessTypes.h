// PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1 — experimental source-only types.
// NOT compiled, NOT wired into Build.cs, NOT production. DEFAULT OFF.
// Units: SI double (m, kg, s, K, J, Pa). UE boundary conversions live in
// Physics/PhysicalUnits.h; no new global MaterialId is introduced.
#pragma once

#include "CoreMinimal.h"

namespace CraftRD1
{
	// Proposed transaction outcome. Unsupported operations must fail closed.
	enum class EStatus : uint8
	{
		Ok = 0,
		InvalidInput,
		Unsupported,
		StaleGeneration,
		Conflict,
		InsufficientResource,
		RolledBack,
		BlockedPhysics
	};

	// Mass vs mole fraction are distinct; provenance is mandatory for estimates.
	enum class ECompositionBasis : uint8
	{
		MassFraction = 0,
		MoleFraction = 1
	};

	enum class EDataProvenance : uint8
	{
		Real = 0,
		Estimate = 1,
		Proxy = 2,
		Unsupported = 3
	};

	// Identity of an entity is opaque; authority stays with the owning system.
	struct FEntityId
	{
		FName Value;
		bool IsValid() const { return !Value.IsNone(); }
		bool operator==(const FEntityId& Other) const { return Value == Other.Value; }
	};

	// Species entry: mass fraction in [0,1] plus provenance.
	struct FSpeciesFraction
	{
		FName Species;
		double Fraction = 0.0;
		ECompositionBasis Basis = ECompositionBasis::MassFraction;
		EDataProvenance Provenance = EDataProvenance::Real;
	};

	// Material state view does not own authority; it is a validated snapshot.
	struct FMaterialStateView
	{
		FEntityId Entity;
		int64 Generation = 0;
		double MassKg = 0.0;
		double VolumeM3 = 0.0;
		double EnthalpyJ = 0.0;
		double TemperatureK = 293.15;
		double SolidFraction = 1.0;
		double AlphaPlastic = 0.0;
		double Damage = 0.0;
		TArray<FSpeciesFraction> Composition;
		TArray<FName> HistoryTags;
	};

	struct FMassProperties
	{
		double VolumeM3 = 0.0;
		double MassKg = 0.0;
		double CenterOfMassM[3] = {0.0, 0.0, 0.0};
		double InertiaKgM2[3][3] = {{0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}};
	};

	// Process operation descriptor. Snapshot->validate->propose->reserve->commit/rollback.
	struct FProcessOperation
	{
		FName OperationId;
		FName Kind;
		TArray<FEntityId> InputEntities;
		TArray<FEntityId> OutputEntities;
		double WorkJ = 0.0;
		double HeatJ = 0.0;
		TArray<FName> ParameterKeys;
		TArray<double> ParameterValues;
		EDataProvenance Provenance = EDataProvenance::Real;
	};

	struct FTransactionReceipt
	{
		FName TransactionId;
		EStatus Status = EStatus::InvalidInput;
		int64 CommittedGeneration = 0;
		double LedgerResidualKg = 0.0;
		double LedgerResidualJ = 0.0;
	};

	inline bool IsFinitePositive(double V)
	{
		return FMath::IsFinite(V) && V > 0.0;
	}

	inline bool IsFiniteNonNegative(double V)
	{
		return FMath::IsFinite(V) && V >= 0.0;
	}
}
