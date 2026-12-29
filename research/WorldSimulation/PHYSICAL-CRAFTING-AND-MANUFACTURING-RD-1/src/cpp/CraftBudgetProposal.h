// Adaptive representation budget proposal (source-only experimental).
// Coarse operations are allowed only inside a proven-equivalence envelope;
// otherwise the proposal fails closed and requests refinement. E3 stays OPEN.
#pragma once

#include "CoreMinimal.h"
#include "CraftProcessTypes.h"

namespace CraftRD1
{
	struct FCoarseRegion
	{
		double MassKg = 0.0;
		double VolumeM3 = 0.0;
		double EnthalpyJ = 0.0;
		int32 MergedCells = 0;
		double InternalVarMin = 0.0;
		double InternalVarMax = 0.0;
		bool bHistoryPreserved = false;
	};

	struct FCoarseProposal
	{
		EStatus Status = EStatus::InvalidInput;
		FCoarseRegion Region;
		bool bRequiresRefinement = false;
	};

	// Merge fine cells (already accumulated outside) into a coarse region and
	// verify mass/volume/enthalpy closure against the fine totals.
	inline FCoarseProposal ProposeCoarsen(const TArray<FCoarseRegion>& FineCells,
		double FineMassKg, double FineVolumeM3, double FineEnthalpyJ)
	{
		FCoarseProposal R;
		if (FineCells.Num() == 0 || !IsFinitePositive(FineMassKg) || !IsFiniteNonNegative(FineVolumeM3)
			|| !FMath::IsFinite(FineEnthalpyJ))
		{
			return R;
		}
		double Mass = 0.0;
		double Volume = 0.0;
		double Enthalpy = 0.0;
		double MinV = 1.0e300;
		double MaxV = -1.0e300;
		for (const FCoarseRegion& C : FineCells)
		{
			if (!IsFiniteNonNegative(C.MassKg) || !IsFiniteNonNegative(C.VolumeM3) || !FMath::IsFinite(C.EnthalpyJ))
			{
				return R;
			}
			Mass += C.MassKg;
			Volume += C.VolumeM3;
			Enthalpy += C.EnthalpyJ;
			MinV = FMath::Min(MinV, C.InternalVarMin);
			MaxV = FMath::Max(MaxV, C.InternalVarMax);
		}
		if (FMath::Abs(Mass - FineMassKg) > 1.0e-10 * FMath::Max(1.0, FineMassKg)
			|| FMath::Abs(Volume - FineVolumeM3) > 1.0e-12 * FMath::Max(1.0, FineVolumeM3)
			|| FMath::Abs(Enthalpy - FineEnthalpyJ) > 1.0e-9 * FMath::Max(1.0, FMath::Abs(FineEnthalpyJ)))
		{
			R.Status = EStatus::InvalidInput;
			return R;
		}
		R.Region.MassKg = Mass;
		R.Region.VolumeM3 = Volume;
		R.Region.EnthalpyJ = Enthalpy;
		R.Region.MergedCells = FineCells.Num();
		R.Region.InternalVarMin = MinV;
		R.Region.InternalVarMax = MaxV;
		R.Region.bHistoryPreserved = true;
		R.Status = EStatus::Ok;
		return R;
	}

	// Coarse operation gate: allowed only when equivalence has been proven by
	// an explicit caller decision; otherwise fail closed with refinement request.
	inline EStatus ApproveCoarseOperation(bool bEquivalenceProven, bool bWouldLoseInternalVars)
	{
		if (!bEquivalenceProven || bWouldLoseInternalVars)
		{
			return EStatus::Unsupported;
		}
		return EStatus::Ok;
	}
}
