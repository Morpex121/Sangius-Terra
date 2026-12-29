// MATTER-INTERACTION-NATIVE-1: thermal control-volume kernel implementation.
#include "Materials/Matter/MatterThermalCore.h"

namespace MatterNative
{
static double MatterNativeLatentOverlap(double Lo, double Hi, double PlateauLo, double PlateauHi)
{
    const double X = FMath::Max(Lo, PlateauLo);
    const double Y = FMath::Min(Hi, PlateauHi);
    return FMath::Max(0.0, Y - X);
}

static bool MatterNativeEdgeLess(const FMatterThermalEdge& A, int32 AIndex, const FMatterThermalEdge& B, int32 BIndex)
{
    if (A.StableId != B.StableId)
    {
        return A.StableId < B.StableId;
    }
    if (A.NodeA != B.NodeA)
    {
        return A.NodeA < B.NodeA;
    }
    if (A.NodeB != B.NodeB)
    {
        return A.NodeB < B.NodeB;
    }
    return AIndex < BIndex;
}

FMatterResult FMatterEnthalpyMaterial::Validate() const
{
    if (!MatterNativeFinite(CpSolid) || !MatterNativeFinite(CpLiquid) || !MatterNativeFinite(CpGas)
        || !MatterNativeFinite(Tm) || !MatterNativeFinite(Tb) || !MatterNativeFinite(Lf) || !MatterNativeFinite(Lv))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("enthalpy material"));
    }
    if (CpSolid <= 0.0 || CpLiquid <= 0.0 || CpGas <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidMaterial, TEXT("cp must be positive"));
    }
    if (Tm <= 0.0 || Tb <= Tm)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidMaterial, TEXT("need 0 < Tm < Tb"));
    }
    if (Lf < 0.0 || Lv < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidMaterial, TEXT("latent heat must be non-negative"));
    }
    return FMatterResult::Ok();
}

FMatterResult MatterNativeStateFromEnthalpy(const FMatterEnthalpyMaterial& Material, double HPerKg, FMatterPhaseState& OutState)
{
    FMatterResult MaterialCheck = Material.Validate();
    if (!MaterialCheck.IsOk())
    {
        return MaterialCheck;
    }
    if (!MatterNativeFinite(HPerKg))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("enthalpy_per_kg"));
    }
    if (HPerKg < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeEnthalpy, TEXT("enthalpy_per_kg"));
    }
    const double HMeltStart = Material.HMeltStart();
    const double HMeltEnd = Material.HMeltEnd();
    const double HBoilStart = Material.HBoilStart();
    const double HBoilEnd = Material.HBoilEnd();
    if (HPerKg < HMeltStart)
    {
        OutState.TemperatureK = HPerKg / Material.CpSolid;
        OutState.Phase = EMatterPhase::Solid;
        OutState.SolidFraction = 1.0;
        return FMatterResult::Ok();
    }
    if (HPerKg < HMeltEnd)
    {
        const double Fraction = Material.Lf > 0.0 ? (HMeltEnd - HPerKg) / Material.Lf : 0.0;
        OutState.TemperatureK = Material.Tm;
        OutState.Phase = EMatterPhase::Solid;
        OutState.SolidFraction = FMath::Clamp(Fraction, 0.0, 1.0);
        return FMatterResult::Ok();
    }
    if (HPerKg < HBoilStart)
    {
        OutState.TemperatureK = Material.Tm + (HPerKg - HMeltEnd) / Material.CpLiquid;
        OutState.Phase = EMatterPhase::Liquid;
        OutState.SolidFraction = 0.0;
        return FMatterResult::Ok();
    }
    if (HPerKg < HBoilEnd)
    {
        OutState.TemperatureK = Material.Tb;
        OutState.Phase = EMatterPhase::Liquid;
        OutState.SolidFraction = 0.0;
        return FMatterResult::Ok();
    }
    OutState.TemperatureK = Material.Tb + (HPerKg - HBoilEnd) / Material.CpGas;
    OutState.Phase = EMatterPhase::Gas;
    OutState.SolidFraction = 0.0;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeLatentMoved(const FMatterEnthalpyMaterial& Material, double H0PerKg, double H1PerKg, double& OutFusionKg, double& OutVaporKg)
{
    FMatterResult MaterialCheck = Material.Validate();
    if (!MaterialCheck.IsOk())
    {
        return MaterialCheck;
    }
    if (!MatterNativeFinite(H0PerKg) || !MatterNativeFinite(H1PerKg))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("latent enthalpy"));
    }
    const double Lo = FMath::Min(H0PerKg, H1PerKg);
    const double Hi = FMath::Max(H0PerKg, H1PerKg);
    OutFusionKg = MatterNativeLatentOverlap(Lo, Hi, Material.HMeltStart(), Material.HMeltEnd());
    OutVaporKg = MatterNativeLatentOverlap(Lo, Hi, Material.HBoilStart(), Material.HBoilEnd());
    return FMatterResult::Ok();
}

FMatterResult FMatterPhaseCV::Validate() const
{
    if (!MatterNativeFinite(MassKg))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("mass_kg"));
    }
    if (MassKg <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidMaterial, TEXT("mass must be positive"));
    }
    FMatterResult MaterialCheck = Material.Validate();
    if (!MaterialCheck.IsOk())
    {
        return MaterialCheck;
    }
    if (!MatterNativeFinite(H_J) || !MatterNativeFinite(HeatInJ) || !MatterNativeFinite(LatentFusionJ) || !MatterNativeFinite(LatentVaporJ))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("phase cv energy"));
    }
    if (H_J < 0.0 || LatentFusionJ < 0.0 || LatentVaporJ < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeEnthalpy, TEXT("phase cv energy"));
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterPhaseCV::State(FMatterPhaseState& OutState) const
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    return MatterNativeStateFromEnthalpy(Material, H_J / MassKg, OutState);
}

FMatterResult FMatterPhaseCV::AddHeat(double DqJ, FMatterPhaseState& OutState)
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (!MatterNativeFinite(DqJ))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("heat_j"));
    }
    const double H0PerKg = H_J / MassKg;
    const double H1PerKg = (H_J + DqJ) / MassKg;
    if (!MatterNativeFinite(H1PerKg))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("heat_j overflow"));
    }
    if (H1PerKg < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeEnthalpy, TEXT("heat removal below 0 K reference"));
    }
    double FusionPerKg = 0.0;
    double VaporPerKg = 0.0;
    FMatterResult LatentCheck = MatterNativeLatentMoved(Material, H0PerKg, H1PerKg, FusionPerKg, VaporPerKg);
    if (!LatentCheck.IsOk())
    {
        return LatentCheck;
    }
    FMatterPhaseState NewState;
    FMatterResult StateCheck = MatterNativeStateFromEnthalpy(Material, H1PerKg, NewState);
    if (!StateCheck.IsOk())
    {
        return StateCheck;
    }
    // Transactional commit: all validation succeeded before mutation.
    H_J += DqJ;
    if (DqJ > 0.0)
    {
        HeatInJ += DqJ;
    }
    LatentFusionJ += FusionPerKg * MassKg;
    LatentVaporJ += VaporPerKg * MassKg;
    OutState = NewState;
    return FMatterResult::Ok();
}

uint64 FMatterPhaseCV::StateHash() const
{
    FMatterStateHash Hash;
    Hash.MixDouble(MassKg);
    Hash.MixDouble(H_J);
    Hash.MixDouble(HeatInJ);
    Hash.MixDouble(LatentFusionJ);
    Hash.MixDouble(LatentVaporJ);
    return Hash.Finish();
}

FMatterResult MatterNativeConduction1DCN(
    int32 N, double LengthM, double AreaM2, double RhoKgPerM3, double CpJPerKgK, double KWPerMK,
    const TArray<double>& InitialT_K, double TEndS, int32 Steps, TArray<double>& OutT_K)
{
    if (N < 2 || Steps < 1)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidThermalGraph, TEXT("N>=2, steps>=1"));
    }
    if (!MatterNativeFinite(LengthM) || !MatterNativeFinite(AreaM2) || !MatterNativeFinite(RhoKgPerM3)
        || !MatterNativeFinite(CpJPerKgK) || !MatterNativeFinite(KWPerMK) || !MatterNativeFinite(TEndS))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("conduction params"));
    }
    if (LengthM <= 0.0 || AreaM2 <= 0.0 || RhoKgPerM3 <= 0.0 || CpJPerKgK <= 0.0 || KWPerMK < 0.0 || TEndS <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidThermalGraph, TEXT("positive geometry/capacity, k>=0, t_end>0"));
    }
    if (InitialT_K.Num() != N)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("initial temperature length"));
    }
    TArray<double> T;
    T.SetNum(N);
    for (int32 i = 0; i < N; ++i)
    {
        if (!MatterNativeFinite(InitialT_K[i]))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("T0"));
        }
        T[i] = InitialT_K[i];
    }

    const double Dx = LengthM / static_cast<double>(N);
    const double Cap = RhoKgPerM3 * CpJPerKgK * AreaM2 * Dx;
    const double G = KWPerMK * AreaM2 / Dx;
    const double Dt = TEndS / static_cast<double>(Steps);
    const double InvDtC = Cap / Dt;

    TArray<double> Lower;
    TArray<double> Diag;
    TArray<double> Upper;
    Lower.SetNum(N);
    Diag.SetNum(N);
    Upper.SetNum(N);
    for (int32 i = 0; i < N; ++i)
    {
        Lower[i] = -0.5 * G;
        Upper[i] = -0.5 * G;
        Diag[i] = InvDtC + G;
    }
    Lower[0] = 0.0;
    Upper[N - 1] = 0.0;
    Diag[0] = InvDtC + 0.5 * G;
    Diag[N - 1] = InvDtC + 0.5 * G;

    TArray<double> Rhs;
    TArray<double> Cp;
    TArray<double> Dp;
    TArray<double> X;
    Rhs.SetNum(N);
    Cp.SetNum(N);
    Dp.SetNum(N);
    X.SetNum(N);

    for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
    {
        for (int32 i = 0; i < N; ++i)
        {
            const bool bBoundary = (i == 0 || i == N - 1);
            double Sum = (InvDtC - (bBoundary ? 0.5 * G : G)) * T[i];
            if (i > 0)
            {
                Sum += 0.5 * G * T[i - 1];
            }
            if (i < N - 1)
            {
                Sum += 0.5 * G * T[i + 1];
            }
            Rhs[i] = Sum;
        }

        // Thomas algorithm for the tridiagonal Crank-Nicolson system.
        Cp[0] = Upper[0] / Diag[0];
        Dp[0] = Rhs[0] / Diag[0];
        for (int32 i = 1; i < N; ++i)
        {
            const double Denom = Diag[i] - Lower[i] * Cp[i - 1];
            if (Denom == 0.0 || !MatterNativeFinite(Denom))
            {
                return FMatterResult::Refuse(EMatterRefusal::InvalidThermalGraph, TEXT("singular conduction system"));
            }
            Cp[i] = (i < N - 1) ? Upper[i] / Denom : 0.0;
            Dp[i] = (Rhs[i] - Lower[i] * Dp[i - 1]) / Denom;
        }
        X[N - 1] = Dp[N - 1];
        for (int32 i = N - 2; i >= 0; --i)
        {
            X[i] = Dp[i] - Cp[i] * X[i + 1];
        }
        for (int32 i = 0; i < N; ++i)
        {
            if (!MatterNativeFinite(X[i]))
            {
                return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("conduction output"));
            }
            T[i] = X[i];
        }
    }
    OutT_K = MoveTemp(T);
    return FMatterResult::Ok();
}

double MatterNativeAnalyticCosine(double Xm, double LengthM, double TS, double AlphaM2PerS, double T0K, double AmpK)
{
    const double K = MatterNativePi / LengthM;
    return T0K + AmpK * FMath::Cos(K * Xm) * FMath::Exp(-AlphaM2PerS * K * K * TS);
}

FMatterResult FMatterThermalGraph::Validate() const
{
    if (Nodes.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidThermalGraph, TEXT("empty graph"));
    }
    for (int32 i = 0; i < Nodes.Num(); ++i)
    {
        const FMatterThermalNode& Node = Nodes[i];
        if (!MatterNativeFinite(Node.HeatCapacityJK) || !MatterNativeFinite(Node.TemperatureK))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("thermal node"));
        }
        if (Node.TemperatureK < 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::NegativeTemperature, TEXT("thermal node"));
        }
        if (!Node.bFixed && Node.HeatCapacityJK <= 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidCapacity, TEXT("free node capacity <= 0"));
        }
        if (Node.HeatCapacityJK < 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidCapacity, TEXT("negative capacity"));
        }
    }
    for (int32 i = 0; i < Edges.Num(); ++i)
    {
        const FMatterThermalEdge& Edge = Edges[i];
        if (Edge.NodeA < 0 || Edge.NodeA >= Nodes.Num() || Edge.NodeB < 0 || Edge.NodeB >= Nodes.Num() || Edge.NodeA == Edge.NodeB)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidThermalGraph, TEXT("thermal edge index"));
        }
        if (!MatterNativeFinite(Edge.ConductanceWK))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("conductance"));
        }
        if (Edge.ConductanceWK < 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("negative conductance"));
        }
    }
    if (!MatterNativeFinite(Ledger.BoundaryEnergyJ) || !MatterNativeFinite(Ledger.FieldSourceEnergyJ))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("thermal ledger"));
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterThermalGraph::Step(double DtS, double StabilityBound, int32& OutSubsteps)
{
    OutSubsteps = 0;
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (!MatterNativeFinite(DtS))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("dt"));
    }
    if (DtS < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("dt"));
    }
    if (!MatterNativeFinite(StabilityBound) || StabilityBound <= 0.0 || StabilityBound > 1.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("stability bound in (0,1]"));
    }
    if (DtS == 0.0)
    {
        return FMatterResult::Ok();
    }

    TArray<double> SumG;
    SumG.Init(0.0, Nodes.Num());
    bool bHasConductingFreeEdge = false;
    for (const FMatterThermalEdge& Edge : Edges)
    {
        if (Edge.ConductanceWK <= 0.0)
        {
            continue;
        }
        if (!Nodes[Edge.NodeA].bFixed)
        {
            SumG[Edge.NodeA] += Edge.ConductanceWK;
            bHasConductingFreeEdge = true;
        }
        if (!Nodes[Edge.NodeB].bFixed)
        {
            SumG[Edge.NodeB] += Edge.ConductanceWK;
            bHasConductingFreeEdge = true;
        }
    }
    if (!bHasConductingFreeEdge)
    {
        return FMatterResult::Ok();
    }

    double Lim = -1.0;
    for (int32 i = 0; i < Nodes.Num(); ++i)
    {
        if (Nodes[i].bFixed || SumG[i] <= 0.0)
        {
            continue;
        }
        const double Candidate = StabilityBound * Nodes[i].HeatCapacityJK / SumG[i];
        if (Candidate <= 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidCapacity, TEXT("non-positive stability limit"));
        }
        Lim = (Lim < 0.0) ? Candidate : FMath::Min(Lim, Candidate);
    }
    if (Lim <= 0.0)
    {
        return FMatterResult::Ok();
    }
    const double Ratio = DtS / Lim;
    if (!MatterNativeFinite(Ratio) || Ratio > 1000000.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("substep limit"));
    }
    const double Adjusted = Ratio - 1e-12;
    const int32 SubstepCount = FMath::Max(1, MatterNativeCeilToInt(Adjusted));
    const double H = DtS / static_cast<double>(SubstepCount);

    // Deterministic stable edge order independent of container traversal.
    TArray<int32> EdgeOrder;
    EdgeOrder.SetNum(Edges.Num());
    for (int32 i = 0; i < Edges.Num(); ++i)
    {
        EdgeOrder[i] = i;
    }
    for (int32 i = 1; i < EdgeOrder.Num(); ++i)
    {
        const int32 KeyIndex = EdgeOrder[i];
        const FMatterThermalEdge& KeyEdge = Edges[KeyIndex];
        int32 j = i - 1;
        while (j >= 0 && MatterNativeEdgeLess(KeyEdge, KeyIndex, Edges[EdgeOrder[j]], EdgeOrder[j]))
        {
            EdgeOrder[j + 1] = EdgeOrder[j];
            --j;
        }
        EdgeOrder[j + 1] = KeyIndex;
    }

    TArray<double> WorkT;
    WorkT.SetNum(Nodes.Num());
    for (int32 i = 0; i < Nodes.Num(); ++i)
    {
        WorkT[i] = Nodes[i].TemperatureK;
    }
    TArray<double> Delta;
    TArray<double> NewT;
    Delta.SetNum(Nodes.Num());
    NewT.SetNum(Nodes.Num());
    double BoundaryDelta = 0.0;

    for (int32 Substep = 0; Substep < SubstepCount; ++Substep)
    {
        for (int32 i = 0; i < Nodes.Num(); ++i)
        {
            Delta[i] = 0.0;
        }
        for (int32 OrderIndex = 0; OrderIndex < EdgeOrder.Num(); ++OrderIndex)
        {
            const FMatterThermalEdge& Edge = Edges[EdgeOrder[OrderIndex]];
            if (Edge.ConductanceWK <= 0.0)
            {
                continue;
            }
            const double Q = Edge.ConductanceWK * (WorkT[Edge.NodeA] - WorkT[Edge.NodeB]) * H;
            Delta[Edge.NodeA] -= Q;
            Delta[Edge.NodeB] += Q;
            const bool bAFixed = Nodes[Edge.NodeA].bFixed;
            const bool bBFixed = Nodes[Edge.NodeB].bFixed;
            if (bAFixed != bBFixed)
            {
                // Q leaves A and enters B; boundary ledger is energy INTO free nodes.
                BoundaryDelta += bAFixed ? Q : -Q;
            }
        }
        for (int32 i = 0; i < Nodes.Num(); ++i)
        {
            if (Nodes[i].bFixed)
            {
                NewT[i] = WorkT[i];
                continue;
            }
            const double CandidateT = WorkT[i] + Delta[i] / Nodes[i].HeatCapacityJK;
            if (!MatterNativeFinite(CandidateT))
            {
                return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("thermal step"));
            }
            if (CandidateT < 0.0)
            {
                if (CandidateT > -1e-12)
                {
                    NewT[i] = 0.0;
                }
                else
                {
                    return FMatterResult::Refuse(EMatterRefusal::NegativeTemperature, TEXT("thermal step"));
                }
            }
            else
            {
                NewT[i] = CandidateT;
            }
        }
        for (int32 i = 0; i < Nodes.Num(); ++i)
        {
            WorkT[i] = NewT[i];
        }
    }

    if (!MatterNativeFinite(BoundaryDelta))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("boundary ledger"));
    }
    for (int32 i = 0; i < Nodes.Num(); ++i)
    {
        Nodes[i].TemperatureK = WorkT[i];
    }
    Ledger.BoundaryEnergyJ += BoundaryDelta;
    Ledger.Substeps += SubstepCount;
    OutSubsteps = SubstepCount;
    return FMatterResult::Ok();
}

FMatterResult FMatterThermalGraph::AddFieldSource(int32 NodeIdx, double QJ, const FString& EventId, uint32 InGeneration)
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (EventId.IsEmpty())
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("empty event id"));
    }
    if (InGeneration != Generation)
    {
        return FMatterResult::Refuse(EMatterRefusal::StaleEvent, TEXT("field source generation"));
    }
    if (AppliedEvents.Contains(EventId))
    {
        return FMatterResult::Refuse(EMatterRefusal::DuplicateEvent, TEXT("field source event"));
    }
    if (NodeIdx < 0 || NodeIdx >= Nodes.Num() || Nodes[NodeIdx].bFixed)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidTarget, TEXT("field source node"));
    }
    if (!MatterNativeFinite(QJ))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("field source J"));
    }
    const double NewTemperature = Nodes[NodeIdx].TemperatureK + QJ / Nodes[NodeIdx].HeatCapacityJK;
    if (!MatterNativeFinite(NewTemperature))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("field source state"));
    }
    if (NewTemperature < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeTemperature, TEXT("field source below 0 K"));
    }
    Nodes[NodeIdx].TemperatureK = NewTemperature;
    Ledger.FieldSourceEnergyJ += QJ;
    Ledger.EventsApplied += 1;
    AppliedEvents.Add(EventId);
    return FMatterResult::Ok();
}

double FMatterThermalGraph::FreeThermalEnergyJ() const
{
    double Total = 0.0;
    for (const FMatterThermalNode& Node : Nodes)
    {
        if (!Node.bFixed)
        {
            Total += Node.HeatCapacityJK * Node.TemperatureK;
        }
    }
    return Total;
}

uint64 FMatterThermalGraph::StateHash() const
{
    FMatterStateHash Hash;
    Hash.MixInt64(static_cast<int64>(Generation));
    Hash.MixInt64(static_cast<int64>(Nodes.Num()));
    for (const FMatterThermalNode& Node : Nodes)
    {
        Hash.MixDouble(Node.HeatCapacityJK);
        Hash.MixDouble(Node.TemperatureK);
        Hash.MixBool(Node.bFixed);
    }
    Hash.MixInt64(static_cast<int64>(Edges.Num()));
    for (const FMatterThermalEdge& Edge : Edges)
    {
        Hash.MixInt64(static_cast<int64>(Edge.NodeA));
        Hash.MixInt64(static_cast<int64>(Edge.NodeB));
        Hash.MixDouble(Edge.ConductanceWK);
        Hash.MixUInt64(Edge.StableId);
    }
    Hash.MixDouble(Ledger.BoundaryEnergyJ);
    Hash.MixDouble(Ledger.FieldSourceEnergyJ);
    Hash.MixInt64(static_cast<int64>(Ledger.Substeps));
    Hash.MixInt64(static_cast<int64>(Ledger.EventsApplied));
    return Hash.Finish();
}
} // namespace MatterNative
