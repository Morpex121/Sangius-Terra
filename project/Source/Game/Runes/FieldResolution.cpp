#include "FieldResolution.h"

namespace FieldResolution
{
ECoverage ClassifyCoverage(FVector BodyCenterCm, float BodyRadiusCm,
    FVector FieldCenterCm, float FieldRadiusCm)
{
    const double D = (BodyCenterCm - FieldCenterCm).Size();
    if (D + BodyRadiusCm <= FieldRadiusCm)
    {
        return ECoverage::Full;
    }
    if (D - BodyRadiusCm >= FieldRadiusCm)
    {
        return ECoverage::Outside;
    }
    return ECoverage::Partial;
}

FSplitPlan PlanBoundarySplit(FVector BodyCenterCm, float BodyRadiusCm,
    FVector FieldCenterCm, float FieldRadiusCm, bool bPhaseCrossing, float DeltaQOverQ)
{
    FSplitPlan Plan;
    if (BodyRadiusCm <= 0.f || FieldRadiusCm <= 0.f
        || ClassifyCoverage(BodyCenterCm, BodyRadiusCm, FieldCenterCm, FieldRadiusCm) != ECoverage::Partial)
    {
        return Plan;
    }
    const FVector Delta = BodyCenterCm - FieldCenterCm;
    const double D = Delta.Size();
    if (D <= 1e-6)
    {
        // Концентрические сферы: плоской границы нет (поле целиком внутри тела).
        return Plan;
    }
    const double Rb = BodyRadiusCm;
    const double Rf = FieldRadiusCm;
    Plan.SagittaCm = static_cast<float>(Rb * Rb / (2.0 * Rf));
    Plan.Planes = FMath::Clamp(FMath::CeilToInt(Plan.SagittaCm / BoundaryResolutionCm), 1, 4);
    Plan.bSplit = bPhaseCrossing || DeltaQOverQ > SplitEnergyVariationEps;
    Plan.PlaneNormal = Delta / D;
    // Касательная к сфере поля в полюсе, обращённом к телу: сфера отстоит от
    // плоскости не более чем на сагитту s = r_b^2/(2R_f) в пределах тела.
    Plan.PlanePointCm = FieldCenterCm + Plan.PlaneNormal * static_cast<double>(FieldRadiusCm);
    return Plan;
}

bool CrossesPhaseTransition(const FMaterialProfile& Profile, double MassKg, double QJ)
{
    if (MassKg <= 0.0)
    {
        return false;
    }
    const double H0 = Profile.InternalEnergy_J > 0.f
        ? static_cast<double>(Profile.InternalEnergy_J) / MassKg
        : static_cast<double>(Profile.EnthalpyJPerKgAtTemperature(Profile.Temperature_K));
    const double H1 = FMath::Max(0.0, H0 + QJ / MassKg);
    const double Lo = FMath::Min(H0, H1);
    const double Hi = FMath::Max(H0, H1);
    if (Profile.MeltingPoint_K > SMALL_NUMBER)
    {
        // EnthalpyJPerKgAtTemperature(Tm) = cp_solid*Tm = начало плато плавления.
        const double MeltStart = Profile.EnthalpyJPerKgAtTemperature(Profile.MeltingPoint_K);
        const double MeltEnd = MeltStart + FMath::Max(Profile.LatentHeatFusion_JPerKg, 0.f);
        if (Lo < MeltEnd && Hi > MeltStart)
        {
            return true;
        }
    }
    if (!Profile.bDecomposesInsteadOfMelting && Profile.BoilingPoint_K > SMALL_NUMBER
        && Profile.BoilingPoint_K > Profile.MeltingPoint_K + SMALL_NUMBER)
    {
        const double BoilStart = Profile.EnthalpyJPerKgAtTemperature(Profile.BoilingPoint_K);
        const double BoilEnd = BoilStart + FMath::Max(Profile.LatentHeatVaporization_JPerKg, 0.f);
        if (Lo < BoilEnd && Hi > BoilStart)
        {
            return true;
        }
    }
    return false;
}

bool SplitByFieldBoundary(const SliceGeometry::FConvexPoly& BodyPoly,
    const FSplitPlan& Plan, double RhoKgm3, double ESrcJ, double QFieldJ,
    TArray<FFieldPiece>& OutPieces, FFieldSplitLedger& OutLedger)
{
    OutPieces.Reset();
    OutLedger = FFieldSplitLedger();
    const double VSrc = SliceGeometry::Volume(BodyPoly);
    if (VSrc <= 0.0 || RhoKgm3 <= 0.0)
    {
        return false;
    }
    OutLedger.MSrcKg = RhoKgm3 * VSrc * 1.e-6;
    OutLedger.QFieldJ = QFieldJ;
    OutLedger.KerfCm = 0.0;

    TArray<SliceGeometry::FConvexPoly> Parts;
    if (Plan.bSplit && Plan.Planes >= 1)
    {
        SliceGeometry::FConvexPoly InField, Rest;
        TArray<FVector> Cap;
        if (SliceGeometry::ClipByPlane(BodyPoly, Plan.PlanePointCm, Plan.PlaneNormal, 0.f,
            InField, Rest, Cap))
        {
            Parts.Add(InField);
            for (int32 i = 1; i < Plan.Planes; ++i)
            {
                SliceGeometry::FConvexPoly Slab, Next;
                TArray<FVector> SlabCap;
                const FVector P = Plan.PlanePointCm + Plan.PlaneNormal * (i * BoundaryResolutionCm);
                if (!SliceGeometry::ClipByPlane(Rest, P, Plan.PlaneNormal, 0.f, Slab, Next, SlabCap))
                {
                    break;
                }
                Parts.Add(Slab);
                Rest = Next;
            }
            Parts.Add(Rest);
        }
    }
    if (Parts.IsEmpty())
    {
        Parts.Add(BodyPoly);
    }

    for (int32 i = 0; i < Parts.Num(); ++i)
    {
        const double V = SliceGeometry::Volume(Parts[i]);
        if (V <= 1e-6)
        {
            continue;
        }
        FFieldPiece Piece;
        Piece.Poly = Parts[i];
        Piece.VolumeCm3 = V;
        Piece.MassKg = RhoKgm3 * V * 1.e-6;
        Piece.bInField = (i == 0);
        Piece.QJ = Piece.bInField ? QFieldJ : 0.0;
        Piece.EnergyJ = ESrcJ * (Piece.MassKg / OutLedger.MSrcKg) + Piece.QJ;
        const FVector Extent = FBox(Piece.Poly.V).GetSize();
        Piece.bVfxTier = FMath::Min3(Extent.X, Extent.Y, Extent.Z) < VfxTierMaxSizeCm;
        OutLedger.MPiecesKg += Piece.MassKg;
        if (Piece.bInField)
        {
            OutLedger.QInJ += Piece.QJ;
        }
        else
        {
            OutLedger.QOutJ += Piece.QJ;
        }
        OutPieces.Add(Piece);
    }
    OutLedger.PieceCount = OutPieces.Num();
    return OutPieces.Num() > 0;
}
}