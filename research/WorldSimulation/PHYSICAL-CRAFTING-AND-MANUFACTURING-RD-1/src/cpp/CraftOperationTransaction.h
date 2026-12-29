// Experimental operation transaction store (source-only; CPU prototype logic).
// Port target: no WMS structural provider exists in R3; this is NOT production
// persistence. DEFAULT OFF.
#pragma once

#include "CoreMinimal.h"
#include "CraftProcessTypes.h"
#include "CraftMaterialStateView.h"

namespace CraftRD1
{
	struct FStoredEntity
	{
		FMaterialStateView State;
		TMap<FName, double> Resources;
	};

	// Deterministic, single-threaded experimental store. Snapshot copies the map.
	class FOperationTransactionStore
	{
	public:
		TMap<FName, FStoredEntity> Entities;
		TSet<FName> AppliedTransactionIds;

		void PutEntity(const FStoredEntity& Entity)
		{
			Entities.Add(Entity.State.Entity.Value, Entity);
		}

		bool HasEntity(FName Id) const { return Entities.Contains(Id); }

		TMap<FName, FStoredEntity> Snapshot() const { return Entities; }

		void Rollback(const TMap<FName, FStoredEntity>& Snap)
		{
			Entities = Snap;
		}

		// Validation of an operation against stored state; fails closed.
		EStatus ValidateOperation(FName Id, const FProcessOperation& Op, int64 ExpectedGeneration) const
		{
			if (Op.OperationId.IsNone() || Op.Kind.IsNone() || !HasEntity(Id))
			{
				return EStatus::InvalidInput;
			}
			const FStoredEntity* E = Entities.Find(Id);
			if (!E || E->State.Generation != ExpectedGeneration)
			{
				return EStatus::StaleGeneration;
			}
			for (const FEntityId& Out : Op.OutputEntities)
			{
				if (!Out.IsValid() || Entities.Contains(Out.Value))
				{
					return EStatus::Conflict; // duplicate output id / double ownership
				}
			}
			if (!IsFiniteNonNegative(Op.WorkJ) || !FMath::IsFinite(Op.HeatJ))
			{
				return EStatus::InvalidInput;
			}
			if (Op.Kind == FName(TEXT("sph_cast")))
			{
				return EStatus::Unsupported; // SPH stepping is OFF in R3 baseline
			}
			return EStatus::Ok;
		}

		// Snapshot -> validate -> reserve -> commit/rollback. Single-threaded.
		FTransactionReceipt Commit(FName Id, const FProcessOperation& Op,
			int64 ExpectedGeneration, FName ResourceKey, double ResourceAmount)
		{
			FTransactionReceipt Receipt;
			Receipt.TransactionId = Op.OperationId;
			if (Op.OperationId.IsNone())
			{
				Receipt.Status = EStatus::InvalidInput;
				return Receipt;
			}
			if (AppliedTransactionIds.Contains(Op.OperationId))
			{
				// Repeated event id is idempotent: no second spend, no generation bump.
				Receipt.Status = EStatus::Ok;
				Receipt.CommittedGeneration = Entities.Contains(Id) ? Entities.FindChecked(Id).State.Generation : 0;
				return Receipt;
			}
			const EStatus Valid = ValidateOperation(Id, Op, ExpectedGeneration);
			if (Valid != EStatus::Ok)
			{
				Receipt.Status = Valid;
				return Receipt;
			}
			if (Entities.FindChecked(Id).State.Generation >= (MAX_int64 - 1))
			{
				Receipt.Status = EStatus::InvalidInput; // generation overflow
				return Receipt;
			}
			const TMap<FName, FStoredEntity> Snap = Snapshot();
			if (!ResourceKey.IsNone())
			{
				const double Available = Entities.FindChecked(Id).Resources.FindRef(ResourceKey);
				if (!IsFiniteNonNegative(ResourceAmount) || ResourceAmount <= 0.0
					|| !FMath::IsFinite(Available) || Available < ResourceAmount)
				{
					Rollback(Snap);
					Receipt.Status = EStatus::InsufficientResource;
					return Receipt;
				}
				Entities.FindChecked(Id).Resources.FindOrAdd(ResourceKey) -= ResourceAmount;
			}
			// Commit phase: apply state changes atomically inside the snapshot scope.
			FStoredEntity& E = Entities.FindChecked(Id);
			const double MassBefore = E.State.MassKg;
			const double EnthalpyBefore = E.State.EnthalpyJ;
			E.State.Generation += 1;
			E.State.EnthalpyJ += Op.HeatJ;
			if (ValidateStateView(E.State) != EStatus::Ok)
			{
				Rollback(Snap);
				Receipt.Status = EStatus::InvalidInput;
				return Receipt;
			}
			// Ledger closure: mass unchanged by a heat-only operation.
			Receipt.LedgerResidualKg = E.State.MassKg - MassBefore;
			Receipt.LedgerResidualJ = (E.State.EnthalpyJ - EnthalpyBefore) - Op.HeatJ;
			if (FMath::Abs(Receipt.LedgerResidualKg) > 1.0e-12 || FMath::Abs(Receipt.LedgerResidualJ) > 1.0e-9 * FMath::Max(1.0, FMath::Abs(Op.HeatJ)))
			{
				Rollback(Snap);
				Receipt.Status = EStatus::RolledBack;
				return Receipt;
			}
			Receipt.Status = EStatus::Ok;
			Receipt.CommittedGeneration = E.State.Generation;
			AppliedTransactionIds.Add(Op.OperationId);
			return Receipt;
		}
	};
}
