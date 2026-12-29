// MATTER-INTERACTION-NATIVE-1: automation tests for local matter kernels (E1..E9,
// 8 mutant controls). SOURCE-ONLY candidate: these tests are NOT RUN in this session.
// Test names: Game.Materials.Matter.*. Thresholds copied from frozen RD SPEC.json.
#include "Materials/Matter/MatterThermalCore.h"
#include "Materials/Matter/MatterGasCore.h"
#include "Materials/Matter/MatterReactionCore.h"
#include "Materials/Matter/MatterActiveCoarseCore.h"
#include "Materials/Matter/MatterOrderCore.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MatterNativeTest
{
static double MatterNativeTestMaxAbsDiff(const TArray<double>& A, const TArray<double>& B)
{
    if (A.Num() != B.Num())
    {
        return 1e30;
    }
    double MaxDiff = 0.0;
    for (int32 i = 0; i < A.Num(); ++i)
    {
        MaxDiff = FMath::Max(MaxDiff, FMath::Abs(A[i] - B[i]));
    }
    return MaxDiff;
}

static MatterNative::FMatterEnthalpyMaterial MatterNativeTestWaterMaterial()
{
    using namespace MatterNative;
    FMatterEnthalpyMaterial Mat;
    Mat.CpSolid = 2217.0;
    Mat.CpLiquid = 4217.0;
    Mat.CpGas = 2067.0;
    Mat.Tm = 273.15;
    Mat.Tb = 373.15;
    Mat.Lf = 350016.0;
    Mat.Lv = 2350080.0;
    return Mat;
}

static void MatterNativeTestMakeGasChain(int32 N, double Conductance, MatterNative::FMatterGasChain& OutChain)
{
    using namespace MatterNative;
    static const FName N2(TEXT("N2"));
    static const FName O2(TEXT("O2"));
    TArray<FName> Species;
    Species.Add(N2);
    Species.Add(O2);
    TArray<FMatterGasVolume> Volumes;
    Volumes.SetNum(N);
    for (int32 i = 0; i < N; ++i)
    {
        double N2Moles = 0.0;
        if (i == 0)
        {
            N2Moles = 5.0;
        }
        else if (i == FMath::Min(3, N - 1))
        {
            N2Moles = 2.0;
        }
        else if (i == N - 1 && N > 1)
        {
            N2Moles = 1.0;
        }
        double O2Moles = 0.0;
        if (i == 0)
        {
            O2Moles = 1.0;
        }
        else if (i == FMath::Min(2, N - 1))
        {
            O2Moles = 0.5;
        }
        else if (i == FMath::Min(5, N - 1))
        {
            O2Moles = 0.25;
        }
        FMatterGasVolume Volume;
        Volume.VolumeM3 = 1.0;
        Volume.TemperatureK = 300.0;
        Volume.Moles.Add(MatterNativeNamedAmount(N2, N2Moles));
        Volume.Moles.Add(MatterNativeNamedAmount(O2, O2Moles));
        Volumes[i] = Volume;
    }
    OutChain = FMatterGasChain();
    OutChain.Configure(Species, Volumes, Conductance);
}

static int32 MatterNativeTestPhaseRank(MatterNative::EMatterPhase Phase)
{
    switch (Phase)
    {
    case MatterNative::EMatterPhase::Solid: return 0;
    case MatterNative::EMatterPhase::Liquid: return 1;
    case MatterNative::EMatterPhase::Gas: return 2;
    default: return 0;
    }
}

struct FMatterTestPhaseSummary
{
    bool bPlateauFusionOk = true;
    bool bPlateauBoilOk = true;
    bool bNoPhaseSkipHeat = true;
    bool bNoPhaseSkipCool = true;
    int32 FusionSteps = 0;
    int32 BoilSteps = 0;
    int32 MaxRankJump = 0;
    bool bVisitedSolid = false;
    bool bVisitedLiquid = false;
    bool bVisitedGas = false;
    double LatentFusionRatio = 0.0;
    double LatentVaporRatio = 0.0;
    double ReleasedFusionRatio = 0.0;
    double ReleasedVaporRatio = 0.0;
    double CycleTRel = 0.0;
    double CycleHRel = 0.0;
    bool bCyclePhaseOk = false;
    double PeakT = 0.0;
    double EndT = 0.0;
    bool bEndSolid = false;
};

static FMatterTestPhaseSummary MatterNativeTestRunPhaseCycle(const MatterNative::FMatterEnthalpyMaterial& Mat, bool& bOutOk)
{
    using namespace MatterNative;
    FMatterTestPhaseSummary Out;
    bOutOk = true;
    const double Mass = 1.0;
    const double InitialHPerKg = Mat.CpSolid * 250.0;
    FMatterPhaseCV CV;
    CV.MassKg = Mass;
    CV.Material = Mat;
    CV.H_J = Mass * InitialHPerKg;
    FMatterPhaseState State;
    FMatterResult StateResult = CV.State(State);
    if (!StateResult.IsOk())
    {
        bOutOk = false;
        return Out;
    }
    auto MarkPhase = [&Out](MatterNative::EMatterPhase Phase)
    {
        Out.bVisitedSolid = Out.bVisitedSolid || Phase == EMatterPhase::Solid;
        Out.bVisitedLiquid = Out.bVisitedLiquid || Phase == EMatterPhase::Liquid;
        Out.bVisitedGas = Out.bVisitedGas || Phase == EMatterPhase::Gas;
    };
    MarkPhase(State.Phase);
    int32 LastRank = MatterNativeTestPhaseRank(State.Phase);
    for (int32 StepIndex = 0; StepIndex < 3000; ++StepIndex)
    {
        FMatterResult AddResult = CV.AddHeat(1200.0, State);
        if (!AddResult.IsOk())
        {
            bOutOk = false;
            return Out;
        }
        MarkPhase(State.Phase);
        const int32 Rank = MatterNativeTestPhaseRank(State.Phase);
        Out.MaxRankJump = FMath::Max(Out.MaxRankJump, FMath::Abs(Rank - LastRank));
        if (Rank < LastRank || FMath::Abs(Rank - LastRank) > 1)
        {
            Out.bNoPhaseSkipHeat = false;
        }
        LastRank = Rank;
        const double HPerKg = CV.H_J / Mass;
        if (HPerKg > Mat.HMeltStart() && HPerKg < Mat.HMeltEnd())
        {
            ++Out.FusionSteps;
            if (FMath::Abs(State.TemperatureK - Mat.Tm) > 1e-9 || State.SolidFraction <= 0.0 || State.SolidFraction >= 1.0 || State.Phase != EMatterPhase::Solid)
            {
                Out.bPlateauFusionOk = false;
            }
        }
        if (HPerKg > Mat.HBoilStart() && HPerKg < Mat.HBoilEnd())
        {
            ++Out.BoilSteps;
            if (FMath::Abs(State.TemperatureK - Mat.Tb) > 1e-9 || State.Phase != EMatterPhase::Liquid)
            {
                Out.bPlateauBoilOk = false;
            }
        }
    }
    const double AbsorbedFusion = CV.LatentFusionJ;
    const double AbsorbedVapor = CV.LatentVaporJ;
    Out.PeakT = State.TemperatureK;
    for (int32 StepIndex = 0; StepIndex < 3000; ++StepIndex)
    {
        FMatterResult AddResult = CV.AddHeat(-1200.0, State);
        if (!AddResult.IsOk())
        {
            bOutOk = false;
            return Out;
        }
        MarkPhase(State.Phase);
        const int32 Rank = MatterNativeTestPhaseRank(State.Phase);
        Out.MaxRankJump = FMath::Max(Out.MaxRankJump, FMath::Abs(Rank - LastRank));
        if (Rank > LastRank || FMath::Abs(Rank - LastRank) > 1)
        {
            Out.bNoPhaseSkipCool = false;
        }
        LastRank = Rank;
    }
    const double ReleasedFusion = CV.LatentFusionJ - AbsorbedFusion;
    const double ReleasedVapor = CV.LatentVaporJ - AbsorbedVapor;
    Out.EndT = State.TemperatureK;
    Out.bEndSolid = State.Phase == EMatterPhase::Solid;
    Out.LatentFusionRatio = Mat.Lf > 0.0 ? AbsorbedFusion / (Mass * Mat.Lf) : 0.0;
    Out.LatentVaporRatio = Mat.Lv > 0.0 ? AbsorbedVapor / (Mass * Mat.Lv) : 0.0;
    Out.ReleasedFusionRatio = Mat.Lf > 0.0 ? ReleasedFusion / (Mass * Mat.Lf) : 0.0;
    Out.ReleasedVaporRatio = Mat.Lv > 0.0 ? ReleasedVapor / (Mass * Mat.Lv) : 0.0;
    Out.CycleTRel = FMath::Abs(Out.EndT - 250.0) / 250.0;
    const double InitialH = Mass * InitialHPerKg;
    Out.CycleHRel = FMath::Abs(CV.H_J - InitialH) / FMath::Max(FMath::Abs(InitialH), 1e-30);
    Out.bCyclePhaseOk = Out.bEndSolid;
    Out.bNoPhaseSkipHeat = Out.bNoPhaseSkipHeat && Out.bVisitedSolid && Out.bVisitedLiquid && Out.bVisitedGas && Out.MaxRankJump <= 1;
    return Out;
}
} // namespace MatterNativeTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE1ConductionTest, "Game.Materials.Matter.ThermalConductionCosine",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE1ConductionTest::RunTest(const FString&)
{
    using namespace MatterNative;
    const double Alpha = 1.0 / (1000.0 * 1000.0);
    const int32 NValues[4] = { 64, 128, 256, 1024 };
    double Errors[4] = { 0.0, 0.0, 0.0, 0.0 };
    double MaxDrift = 0.0;
    bool bAllFinite = true;
    bool bAllOk = true;
    for (int32 CaseIndex = 0; CaseIndex < 4; ++CaseIndex)
    {
        const int32 N = NValues[CaseIndex];
        const double Dx = 1.0 / static_cast<double>(N);
        TArray<double> Initial;
        Initial.SetNum(N);
        for (int32 i = 0; i < N; ++i)
        {
            Initial[i] = 300.0 + 50.0 * FMath::Cos(MatterNativePi * (static_cast<double>(i) + 0.5) * Dx);
        }
        TArray<double> ResultT;
        FMatterResult Result = MatterNativeConduction1DCN(N, 1.0, 1.0, 1000.0, 1000.0, 1.0, Initial, 10000.0, 400, ResultT);
        if (!Result.IsOk() || ResultT.Num() != N)
        {
            bAllOk = false;
            continue;
        }
        double SumSq = 0.0;
        for (int32 i = 0; i < N; ++i)
        {
            const double X = (static_cast<double>(i) + 0.5) * Dx;
            const double Oracle = MatterNativeAnalyticCosine(X, 1.0, 10000.0, Alpha, 300.0, 50.0);
            const double Diff = ResultT[i] - Oracle;
            SumSq += Diff * Diff;
            bAllFinite = bAllFinite && FMath::IsFinite(ResultT[i]);
        }
        Errors[CaseIndex] = FMath::Sqrt(SumSq / static_cast<double>(N)) / 50.0;
        const double Cap = 1000.0 * 1000.0 * Dx;
        double SumOut = 0.0;
        double SumInit = 0.0;
        for (int32 i = 0; i < N; ++i)
        {
            SumOut += Cap * ResultT[i];
            SumInit += Cap * Initial[i];
        }
        const double Drift = FMath::Abs(SumOut - SumInit) / SumInit;
        MaxDrift = FMath::Max(MaxDrift, Drift);
    }
    TestTrue(TEXT("E1 CN solve succeeded for all N"), bAllOk);
    TestTrue(TEXT("E1 rel_l2 N=256 <= 1e-4"), Errors[2] <= 1e-4);
    const double Ratio = Errors[0] / FMath::Max(Errors[2], 1e-300);
    TestTrue(TEXT("E1 convergence order N=64->256 >= 1.8 (ratio >= 4^1.8)"), Ratio >= FMath::Pow(4.0, 1.8));
    TestTrue(TEXT("E1 total heat capacity-weighted drift <= 1e-10"), MaxDrift <= 1e-10);
    TestTrue(TEXT("E1 all outputs finite"), bAllFinite);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeThermalGraphTest, "Game.Materials.Matter.ThermalGraphConservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeThermalGraphTest::RunTest(const FString&)
{
    using namespace MatterNative;
    // Closed two-node exchange: symmetric archived flux conserves total thermal energy.
    FMatterThermalGraph Closed;
    FMatterThermalNode NodeA;
    NodeA.HeatCapacityJK = 1000.0;
    NodeA.TemperatureK = 300.0;
    FMatterThermalNode NodeB;
    NodeB.HeatCapacityJK = 1000.0;
    NodeB.TemperatureK = 400.0;
    Closed.Nodes.Add(NodeA);
    Closed.Nodes.Add(NodeB);
    FMatterThermalEdge Edge;
    Edge.NodeA = 0;
    Edge.NodeB = 1;
    Edge.ConductanceWK = 20.0;
    Edge.StableId = 1;
    Closed.Edges.Add(Edge);
    const double Energy0 = Closed.FreeThermalEnergyJ();
    int32 Substeps = 0;
    FMatterResult StepResult = Closed.Step(10.0, 0.5, Substeps);
    TestTrue(TEXT("closed graph step ok"), StepResult.IsOk());
    const double Energy1 = Closed.FreeThermalEnergyJ();
    TestTrue(TEXT("closed graph conserves energy within 1e-9 rel"),
        MatterNativeRelError(Energy1, Energy0) <= 1e-9);
    TestTrue(TEXT("closed graph boundary ledger unchanged"), Closed.Ledger.BoundaryEnergyJ == 0.0);
    TestTrue(TEXT("closed graph nodes exchanged toward equilibrium"),
        Closed.Nodes[0].TemperatureK > 300.0 && Closed.Nodes[1].TemperatureK < 400.0);

    // Open boundary against a fixed reservoir: exact ledger residual <= 1e-10.
    FMatterThermalGraph Open;
    FMatterThermalNode FreeNode;
    FreeNode.HeatCapacityJK = 10000.0;
    FreeNode.TemperatureK = 300.0;
    FMatterThermalNode Reservoir;
    Reservoir.HeatCapacityJK = 0.0;
    Reservoir.TemperatureK = 400.0;
    Reservoir.bFixed = true;
    Open.Nodes.Add(FreeNode);
    Open.Nodes.Add(Reservoir);
    FMatterThermalEdge BoundaryEdge;
    BoundaryEdge.NodeA = 0;
    BoundaryEdge.NodeB = 1;
    BoundaryEdge.ConductanceWK = 5.0;
    Open.Edges.Add(BoundaryEdge);
    const double OpenT0 = Open.Nodes[0].TemperatureK;
    for (int32 i = 0; i < 1000; ++i)
    {
        FMatterResult R = Open.Step(0.5, 0.5, Substeps);
        if (!R.IsOk())
        {
            TestTrue(TEXT("open boundary step ok"), false);
            break;
        }
    }
    const double InteriorChange = 10000.0 * (Open.Nodes[0].TemperatureK - OpenT0);
    TestTrue(TEXT("open boundary ledger residual <= 1e-10"),
        MatterNativeRelError(InteriorChange, Open.Ledger.BoundaryEnergyJ) <= 1e-10);
    TestTrue(TEXT("open boundary ledger non-zero"), FMath::Abs(Open.Ledger.BoundaryEnergyJ) > 0.0);

    // Closed boundary: zero conductance changes nothing.
    FMatterThermalGraph ZeroConductance;
    ZeroConductance.Nodes.Add(FreeNode);
    ZeroConductance.Nodes.Add(Reservoir);
    FMatterThermalEdge ZeroEdge = BoundaryEdge;
    ZeroEdge.ConductanceWK = 0.0;
    ZeroConductance.Edges.Add(ZeroEdge);
    for (int32 i = 0; i < 100; ++i)
    {
        ZeroConductance.Step(0.5, 0.5, Substeps);
    }
    TestTrue(TEXT("closed boundary stays at initial state"),
        ZeroConductance.Ledger.BoundaryEnergyJ == 0.0 && ZeroConductance.Nodes[0].TemperatureK == 300.0);

    // dt stability: large dt is split into substeps and remains bounded.
    FMatterThermalGraph Stable;
    Stable.Nodes.Add(FreeNode);
    Stable.Nodes.Add(Reservoir);
    Stable.Edges.Add(BoundaryEdge);
    FMatterResult BigStep = Stable.Step(1500.0, 0.5, Substeps);
    TestTrue(TEXT("large dt step ok with substeps"), BigStep.IsOk() && Substeps >= 2);
    TestTrue(TEXT("explicit stability keeps temperature bounded"),
        Stable.Nodes[0].TemperatureK >= 300.0 && Stable.Nodes[0].TemperatureK <= 400.0);

    // Field-source event idempotency/stale/negative/nonfinite, rejection leaves hash intact.
    FMatterThermalGraph EventGraph;
    FMatterThermalNode EventNode;
    EventNode.HeatCapacityJK = 1000.0;
    EventNode.TemperatureK = 300.0;
    EventGraph.Nodes.Add(EventNode);
    FMatterResult AddOk = EventGraph.AddFieldSource(0, 1000.0, TEXT("ev0"), EventGraph.Generation);
    TestTrue(TEXT("field source accepted"), AddOk.IsOk() && FMath::Abs(EventGraph.Nodes[0].TemperatureK - 301.0) < 1e-12);
    TestTrue(TEXT("field source ledger records committed J"), EventGraph.Ledger.FieldSourceEnergyJ == 1000.0);
    const uint64 HashAfterOk = EventGraph.StateHash();
    FMatterResult Dup = EventGraph.AddFieldSource(0, 1000.0, TEXT("ev0"), EventGraph.Generation);
    TestTrue(TEXT("duplicate field source rejected"), Dup.Code == EMatterRefusal::DuplicateEvent);
    TestTrue(TEXT("duplicate field source hash unchanged"), EventGraph.StateHash() == HashAfterOk);
    FMatterResult Stale = EventGraph.AddFieldSource(0, 1000.0, TEXT("ev1"), EventGraph.Generation + 1);
    TestTrue(TEXT("stale field source rejected"), Stale.Code == EMatterRefusal::StaleEvent);
    TestTrue(TEXT("stale field source hash unchanged"), EventGraph.StateHash() == HashAfterOk);
    FMatterResult NonFinite = EventGraph.AddFieldSource(0, FMath::Sqrt(-1.0), TEXT("ev2"), EventGraph.Generation);
    TestTrue(TEXT("nonfinite field source rejected"), NonFinite.Code == EMatterRefusal::NonFiniteInput);
    TestTrue(TEXT("nonfinite field source hash unchanged"), EventGraph.StateHash() == HashAfterOk);
    FMatterResult TooCold = EventGraph.AddFieldSource(0, -400000.0, TEXT("ev3"), EventGraph.Generation);
    TestTrue(TEXT("field source below 0 K rejected"), TooCold.Code == EMatterRefusal::NegativeTemperature);
    TestTrue(TEXT("below-0K field source hash unchanged"), EventGraph.StateHash() == HashAfterOk);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE2GasTest, "Game.Materials.Matter.GasExchangeConservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE2GasTest::RunTest(const FString&)
{
    using namespace MatterNative;
    static const FName N2(TEXT("N2"));
    static const FName O2(TEXT("O2"));
    const int32 SweepNs[3] = { 4, 8, 16 };
    for (int32 CaseIndex = 0; CaseIndex < 3; ++CaseIndex)
    {
        const int32 N = SweepNs[CaseIndex];
        FMatterGasChain Chain;
        MatterNativeTest::MatterNativeTestMakeGasChain(N, 1e-4, Chain);
        const double N2Init = Chain.TotalMoles(N2);
        const double O2Init = Chain.TotalMoles(O2);
        int32 Substeps = 0;
        FMatterResult R = Chain.StepChain(1200.0, 0.25, Substeps);
        TestTrue(FString::Printf(TEXT("E2 N=%d step ok"), N), R.IsOk());
        TestTrue(FString::Printf(TEXT("E2 N=%d species closure N2 <= 1e-10"), N),
            MatterNativeRelError(Chain.TotalMoles(N2), N2Init) <= 1e-10);
        TestTrue(FString::Printf(TEXT("E2 N=%d species closure O2 <= 1e-10"), N),
            MatterNativeRelError(Chain.TotalMoles(O2), O2Init) <= 1e-10);
        bool bNonNegative = true;
        for (const FMatterGasVolume& Volume : Chain.Volumes)
        {
            for (const FName& SpeciesName : Chain.Species)
            {
                bNonNegative = bNonNegative && MatterNativeGetAmount(Volume.Moles, SpeciesName) >= 0.0;
            }
        }
        TestTrue(FString::Printf(TEXT("E2 N=%d nonnegative"), N), bNonNegative);
        if (N == 8)
        {
            double MinP = 1e300;
            double MaxP = -1e300;
            double SumP = 0.0;
            for (int32 i = 0; i < N; ++i)
            {
                const double P = Chain.Pressure(i);
                MinP = FMath::Min(MinP, P);
                MaxP = FMath::Max(MaxP, P);
                SumP += P;
            }
            const double Spread = (MaxP - MinP) / (SumP / static_cast<double>(N));
            TestTrue(TEXT("E2 main N=8 final pressure spread <= 1e-9"), Spread <= 1e-9);
        }
    }

    // Open boundary ledger: fixed reservoir at index 0.
    FMatterGasChain OpenChain;
    TArray<FName> Species;
    Species.Add(N2);
    Species.Add(O2);
    TArray<FMatterGasVolume> Volumes;
    FMatterGasVolume Reservoir;
    Reservoir.VolumeM3 = 1.0;
    Reservoir.TemperatureK = 300.0;
    Reservoir.bFixed = true;
    Reservoir.Moles.Add(MatterNativeNamedAmount(N2, 10.0));
    Reservoir.Moles.Add(MatterNativeNamedAmount(O2, 2.0));
    Volumes.Add(Reservoir);
    for (int32 i = 0; i < 2; ++i)
    {
        FMatterGasVolume Empty;
        Empty.VolumeM3 = 1.0;
        Empty.TemperatureK = 300.0;
        Empty.Moles.Add(MatterNativeNamedAmount(N2, 0.0));
        Empty.Moles.Add(MatterNativeNamedAmount(O2, 0.0));
        Volumes.Add(Empty);
    }
    FMatterResult Config = OpenChain.Configure(Species, Volumes, 1e-4);
    TestTrue(TEXT("E2 open chain configured"), Config.IsOk());
    const double N2SysInit = OpenChain.TotalMoles(N2);
    const double O2SysInit = OpenChain.TotalMoles(O2);
    int32 Substeps = 0;
    FMatterResult OpenStep = OpenChain.StepChain(1200.0, 0.25, Substeps);
    TestTrue(TEXT("E2 open chain step ok"), OpenStep.IsOk());
    const double N2BoundRel = MatterNativeRelError(OpenChain.TotalMoles(N2) - N2SysInit, OpenChain.BoundaryNet(N2));
    const double O2BoundRel = MatterNativeRelError(OpenChain.TotalMoles(O2) - O2SysInit, OpenChain.BoundaryNet(O2));
    TestTrue(TEXT("E2 open boundary ledger N2 <= 1e-10"), N2BoundRel <= 1e-10);
    TestTrue(TEXT("E2 open boundary ledger O2 <= 1e-10"), O2BoundRel <= 1e-10);
    TestTrue(TEXT("E2 open boundary flux nonzero"), FMath::Abs(OpenChain.BoundaryNet(N2)) > 0.0);

    // Negative/stale/duplicate/nonfinite injection rejections with unchanged state hash.
    FMatterGasChain Guard;
    MatterNativeTest::MatterNativeTestMakeGasChain(4, 1e-4, Guard);
    const uint64 Hash0 = Guard.StateHash();
    FMatterResult Neg = Guard.Inject(0, N2, -1.0, TEXT("neg1"), Guard.Generation);
    TestTrue(TEXT("E2 negative injection rejected"), Neg.Code == EMatterRefusal::NegativeMass);
    TestTrue(TEXT("E2 negative injection hash unchanged"), Guard.StateHash() == Hash0);
    Guard.Generation = 2;
    const uint64 Hash1 = Guard.StateHash();
    FMatterResult Stale = Guard.Inject(0, N2, 1.0, TEXT("stale1"), 1);
    TestTrue(TEXT("E2 stale injection rejected"), Stale.Code == EMatterRefusal::StaleEvent);
    TestTrue(TEXT("E2 stale injection hash unchanged"), Guard.StateHash() == Hash1);
    FMatterResult Good = Guard.Inject(0, N2, 0.5, TEXT("ok1"), 2);
    TestTrue(TEXT("E2 valid injection accepted"), Good.IsOk());
    const uint64 Hash2 = Guard.StateHash();
    FMatterResult Dup = Guard.Inject(0, N2, 0.5, TEXT("ok1"), 2);
    TestTrue(TEXT("E2 duplicate injection rejected"), Dup.Code == EMatterRefusal::DuplicateEvent);
    TestTrue(TEXT("E2 duplicate injection hash unchanged"), Guard.StateHash() == Hash2);
    FMatterResult NonFinite = Guard.Inject(0, N2, FMath::Sqrt(-1.0), TEXT("nf1"), 2);
    TestTrue(TEXT("E2 nonfinite injection rejected"), NonFinite.Code == EMatterRefusal::NonFiniteInput);
    TestTrue(TEXT("E2 nonfinite injection hash unchanged"), Guard.StateHash() == Hash2);

    // Zone-average comparison model (information only): pressure equalized, totals kept.
    FMatterGasChain Zone;
    MatterNativeTest::MatterNativeTestMakeGasChain(8, 1e-4, Zone);
    const double ZoneN2 = Zone.TotalMoles(N2);
    const double ZoneO2 = Zone.TotalMoles(O2);
    FMatterResult ZoneResult = Zone.ZoneAverageEqualize();
    TestTrue(TEXT("E2 zone average ok"), ZoneResult.IsOk());
    TestTrue(TEXT("E2 zone average conserves totals"),
        FMath::Abs(Zone.TotalMoles(N2) - ZoneN2) <= 1e-12 && FMath::Abs(Zone.TotalMoles(O2) - ZoneO2) <= 1e-12);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE3PhaseTest, "Game.Materials.Matter.PhaseCycleLatentHeat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE3PhaseTest::RunTest(const FString&)
{
    using namespace MatterNative;
    const FMatterEnthalpyMaterial Mat = MatterNativeTest::MatterNativeTestWaterMaterial();
    bool bOk = false;
    const MatterNativeTest::FMatterTestPhaseSummary Sum = MatterNativeTest::MatterNativeTestRunPhaseCycle(Mat, bOk);
    TestTrue(TEXT("E3 cycle run ok"), bOk);
    TestTrue(TEXT("E3 fusion plateau pinned, solid fraction interior"), Sum.bPlateauFusionOk && Sum.FusionSteps > 0);
    TestTrue(TEXT("E3 vapor plateau pinned, liquid phase"), Sum.bPlateauBoilOk && Sum.BoilSteps > 0);
    TestTrue(TEXT("E3 latent ratios within 1e-9"),
        FMath::Abs(Sum.LatentFusionRatio - 1.0) <= 1e-9 && FMath::Abs(Sum.LatentVaporRatio - 1.0) <= 1e-9
        && FMath::Abs(Sum.ReleasedFusionRatio - 1.0) <= 1e-9 && FMath::Abs(Sum.ReleasedVaporRatio - 1.0) <= 1e-9);
    TestTrue(TEXT("E3 cycle T/H residual <= 1e-9"), Sum.CycleTRel <= 1e-9 && Sum.CycleHRel <= 1e-9);
    TestTrue(TEXT("E3 cycle ends solid"), Sum.bCyclePhaseOk);
    TestTrue(TEXT("E3 no phase skip (Solid/Liquid/Gas visited, rank jump <= 1)"), Sum.bNoPhaseSkipHeat);

    // Negative enthalpy removal is rejected without mutating the CV.
    FMatterPhaseCV Guard;
    Guard.MassKg = 1.0;
    Guard.Material = Mat;
    Guard.H_J = Mat.CpSolid * 250.0;
    const uint64 Hash0 = Guard.StateHash();
    FMatterPhaseState State;
    FMatterResult TooCold = Guard.AddHeat(-Mat.CpSolid * 260.0, State);
    TestTrue(TEXT("E3 below-0K enthalpy rejected"), TooCold.Code == EMatterRefusal::NegativeEnthalpy);
    TestTrue(TEXT("E3 below-0K rejection hash unchanged"), Guard.StateHash() == Hash0);
    FMatterResult NonFinite = Guard.AddHeat(FMath::Sqrt(-1.0), State);
    TestTrue(TEXT("E3 nonfinite heat rejected"), NonFinite.Code == EMatterRefusal::NonFiniteInput);
    TestTrue(TEXT("E3 nonfinite heat hash unchanged"), Guard.StateHash() == Hash0);

    // Mutation without latent fails plateau/energy predicate.
    FMatterEnthalpyMaterial NoLatent = Mat;
    NoLatent.Lf = 0.0;
    NoLatent.Lv = 0.0;
    bool bMutOk = false;
    const MatterNativeTest::FMatterTestPhaseSummary Mut = MatterNativeTest::MatterNativeTestRunPhaseCycle(NoLatent, bMutOk);
    const bool bMutDetected = !(Mut.bPlateauFusionOk && Mut.bPlateauBoilOk && FMath::Abs(Mut.LatentFusionRatio - 1.0) <= 1e-9) || Mut.FusionSteps == 0;
    TestTrue(TEXT("E3 phase_without_latent mutation fails plateau/latent predicate"), bMutOk && bMutDetected);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE4ReactionTest, "Game.Materials.Matter.ReactionElementConservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE4ReactionTest::RunTest(const FString&)
{
    using namespace MatterNative;
    static const FName CH4(TEXT("CH4"));
    static const FName O2(TEXT("O2"));
    static const FName CO2(TEXT("CO2"));
    static const FName H2O(TEXT("H2O"));
    static const FName N2(TEXT("N2"));
    static const FName C(TEXT("C"));
    static const FName H(TEXT("H"));
    static const FName O(TEXT("O"));
    const FMatterChemistryData Chemistry = MatterNativeMakeMethaneChemistryData();
    TestTrue(TEXT("E4 CL-03 fixture molar masses"),
        FMath::Abs(Chemistry.FindSpecies(CH4)->MolarMassKgPerMol * 1000.0 - 16.043) <= 1e-9
        && FMath::Abs(Chemistry.FindSpecies(O2)->MolarMassKgPerMol * 1000.0 - 31.998) <= 1e-9
        && FMath::Abs(Chemistry.FindSpecies(CO2)->MolarMassKgPerMol * 1000.0 - 44.009) <= 1e-9
        && FMath::Abs(Chemistry.FindSpecies(H2O)->MolarMassKgPerMol * 1000.0 - 18.015) <= 1e-9
        && FMath::Abs(Chemistry.FindSpecies(N2)->MolarMassKgPerMol * 1000.0 - 28.014) <= 1e-9);

    TArray<FMatterNamedAmount> Initial;
    Initial.Add(MatterNativeNamedAmount(CH4, 1.0));
    Initial.Add(MatterNativeNamedAmount(O2, 1.5));
    Initial.Add(MatterNativeNamedAmount(CO2, 0.1));
    Initial.Add(MatterNativeNamedAmount(H2O, 0.2));
    Initial.Add(MatterNativeNamedAmount(N2, 5.0));
    FMatterReactionReactor Reactor;
    FMatterResult InitResult = Reactor.Init(Initial);
    TestTrue(TEXT("E4 reactor init ok"), InitResult.IsOk());
    const TArray<FMatterNamedAmount> Elements0 = Reactor.Chemistry.ElementTotals(Reactor.Moles);
    const double Mass0 = Reactor.Chemistry.MassKg(Reactor.Moles);
    double TotalExtent = 0.0;
    for (int32 i = 0; i < 10; ++i)
    {
        double Extent = 0.0;
        const FString EventId = FString::Printf(TEXT("ev%d"), i);
        FMatterResult R = Reactor.ApplyMethane(0.2, EventId, Reactor.Generation, Extent);
        TestTrue(FString::Printf(TEXT("E4 event %d ok"), i), R.IsOk());
        TotalExtent += Extent;
    }
    const TArray<FMatterNamedAmount> Elements1 = Reactor.Chemistry.ElementTotals(Reactor.Moles);
    const double Mass1 = Reactor.Chemistry.MassKg(Reactor.Moles);
    double MaxElementRel = 0.0;
    const FName CheckElements[3] = { C, H, O };
    for (int32 e = 0; e < 3; ++e)
    {
        const double E0 = MatterNativeGetAmount(Elements0, CheckElements[e]);
        const double E1 = MatterNativeGetAmount(Elements1, CheckElements[e]);
        MaxElementRel = FMath::Max(MaxElementRel, MatterNativeRelError(E1, E0));
    }
    TestTrue(TEXT("E4 limiting extent exactly 0.75 mol"), FMath::Abs(TotalExtent - 0.75) <= 1e-12);
    TestTrue(TEXT("E4 element conservation <= 1e-12"), MaxElementRel <= 1e-12);
    TestTrue(TEXT("E4 mass conservation <= 1e-12"), MatterNativeRelError(Mass1, Mass0) <= 1e-12);
    const double ExpectedHeat = Chemistry.QMethanePerMolJ * 0.75;
    TestTrue(TEXT("E4 heat equals Q*extent within 1e-12"), MatterNativeRelError(Reactor.HeatTotalJ, ExpectedHeat) <= 1e-12);

    double PostExtent = -1.0;
    FMatterResult Post = Reactor.ApplyMethane(0.2, TEXT("ev10"), Reactor.Generation, PostExtent);
    TestTrue(TEXT("E4 post-exhaustion extent zero"), Post.IsOk() && PostExtent == 0.0);
    const uint64 HashAfter = Reactor.StateHash();
    double DummyExtent = 0.0;
    FMatterResult Dup = Reactor.ApplyMethane(0.2, TEXT("ev0"), Reactor.Generation, DummyExtent);
    TestTrue(TEXT("E4 duplicate rejected"), Dup.Code == EMatterRefusal::DuplicateEvent);
    TestTrue(TEXT("E4 duplicate hash unchanged"), Reactor.StateHash() == HashAfter);
    FMatterResult Stale = Reactor.ApplyMethane(0.2, TEXT("ev11"), Reactor.Generation + 1, DummyExtent);
    TestTrue(TEXT("E4 stale rejected"), Stale.Code == EMatterRefusal::StaleEvent);
    TestTrue(TEXT("E4 stale hash unchanged"), Reactor.StateHash() == HashAfter);
    FMatterResult NegExtent = Reactor.ApplyMethane(-0.1, TEXT("ev12"), Reactor.Generation, DummyExtent);
    TestTrue(TEXT("E4 negative extent rejected"), NegExtent.Code == EMatterRefusal::NegativeInput);
    TestTrue(TEXT("E4 negative extent hash unchanged"), Reactor.StateHash() == HashAfter);
    FMatterResult NegHeat = Reactor.AddHeatDirect(-1.0, TEXT("ev13"), Reactor.Generation);
    TestTrue(TEXT("E4 negative heat rejected"), NegHeat.Code == EMatterRefusal::NegativeInput);
    TestTrue(TEXT("E4 negative heat hash unchanged"), Reactor.StateHash() == HashAfter);
    FMatterResult NonFiniteHeat = Reactor.AddHeatDirect(FMath::Sqrt(-1.0), TEXT("ev14"), Reactor.Generation);
    TestTrue(TEXT("E4 nonfinite heat rejected"), NonFiniteHeat.Code == EMatterRefusal::NonFiniteInput);
    TestTrue(TEXT("E4 nonfinite heat hash unchanged"), Reactor.StateHash() == HashAfter);

    // Mutant: reaction_without_elements breaks element ledger.
    TArray<FMatterNamedAmount> MutInitial;
    MutInitial.Add(MatterNativeNamedAmount(CH4, 1.0));
    MutInitial.Add(MatterNativeNamedAmount(O2, 2.0));
    FMatterReactionReactor MutElements;
    MutElements.Init(MutInitial);
    MutElements.Mutant = EMatterMutantMode::ReactionWithoutElements;
    const TArray<FMatterNamedAmount> MutEl0 = MutElements.Chemistry.ElementTotals(MutElements.Moles);
    double MutExtent = 0.0;
    MutElements.ApplyMethane(0.1, TEXT("m1"), MutElements.Generation, MutExtent);
    const TArray<FMatterNamedAmount> MutEl1 = MutElements.Chemistry.ElementTotals(MutElements.Moles);
    double MutElRel = 0.0;
    for (int32 e = 0; e < 3; ++e)
    {
        MutElRel = FMath::Max(MutElRel, MatterNativeRelError(
            MatterNativeGetAmount(MutEl1, CheckElements[e]), MatterNativeGetAmount(MutEl0, CheckElements[e])));
    }
    TestTrue(TEXT("E4 reaction_without_elements mutation detected"), MutElRel > 1e-12);

    // Mutant: double heat breaks heat closure.
    FMatterReactionReactor MutHeat;
    MutHeat.Init(MutInitial);
    MutHeat.Mutant = EMatterMutantMode::DoubleHeat;
    double HeatExtent = 0.0;
    MutHeat.ApplyMethane(0.1, TEXT("m2"), MutHeat.Generation, HeatExtent);
    const double HeatMutRel = MatterNativeRelError(MutHeat.HeatTotalJ, Chemistry.QMethanePerMolJ * HeatExtent);
    TestTrue(TEXT("E4 double_heat mutation detected"), HeatMutRel > 1e-12);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE5FireCascadeTest, "Game.Materials.Matter.FireCascadeAbstract",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE5FireCascadeTest::RunTest(const FString&)
{
    using namespace MatterNative;
    FMatterFireCascade Cascade;
    MatterNativeMakeMethaneCascade(0.30, true, Cascade);
    FMatterFireCascadeResult Result;
    FMatterResult RunResult = Cascade.Run(20000, Result);
    TestTrue(TEXT("E5 abstract cascade run ok"), RunResult.IsOk());
    double MaxElementRel = 0.0;
    for (const FMatterNamedAmount& Entry : Result.ElementsRel)
    {
        MaxElementRel = FMath::Max(MaxElementRel, Entry.Amount);
    }
    TestTrue(TEXT("E5 closed energy residual <= 1e-10"), Result.EnergyRel <= 1e-10);
    TestTrue(TEXT("E5 element residual <= 1e-10"), MaxElementRel <= 1e-10);
    TestTrue(TEXT("E5 mass residual <= 1e-10"), Result.MassRel <= 1e-10);
    TestTrue(TEXT("E5 cell 11 consumes >= 0.5 of initial CH4"), Result.FinalFuelConsumed.Num() == 12 && Result.FinalFuelConsumed[11] >= 0.5);

    FMatterFireCascade O2Control;
    MatterNativeMakeMethaneCascade(0.0, true, O2Control);
    FMatterFireCascadeResult O2Result;
    O2Control.Run(20000, O2Result);
    double MaxBurnO2 = 0.0;
    for (double Burn : O2Result.FinalFuelConsumed)
    {
        MaxBurnO2 = FMath::Max(MaxBurnO2, Burn);
    }
    TestTrue(TEXT("E5 O2=0 control does not burn"), MaxBurnO2 == 0.0);

    FMatterFireCascade ColdControl;
    MatterNativeMakeMethaneCascade(0.30, false, ColdControl);
    FMatterFireCascadeResult ColdResult;
    ColdControl.Run(20000, ColdResult);
    double MaxBurnCold = 0.0;
    for (double Burn : ColdResult.FinalFuelConsumed)
    {
        MaxBurnCold = FMath::Max(MaxBurnCold, Burn);
    }
    TestTrue(TEXT("E5 all-300K control does not burn"), MaxBurnCold == 0.0);

    FMatterFireCascade Mutant;
    MatterNativeMakeMethaneCascade(0.30, true, Mutant);
    Mutant.Mutant = EMatterMutantMode::DoubleHeat;
    FMatterFireCascadeResult MutResult;
    Mutant.Run(2000, MutResult);
    TestTrue(TEXT("E5 double_apply_heat mutation fails energy closure"), MutResult.EnergyRel > 1e-10);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE6OrderTest, "Game.Materials.Matter.UpdateOrderPermutation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE6OrderTest::RunTest(const FString&)
{
    using namespace MatterNative;
    TArray<TArray<int32>> Orders;
    MatterNativeBuildFixtureOrders(Orders);
    TestTrue(TEXT("E6 fixture orders count 7"), Orders.Num() == 7);
    const TArray<double> Base = MatterNativeInitialChainTemps(32, 300.0, 400.0, 15, 16);
    TArray<TArray<double>> ArchivedResults;
    TArray<TArray<double>> NaiveResults;
    for (int32 OrderIndex = 0; OrderIndex < Orders.Num(); ++OrderIndex)
    {
        FMatterArchivedChain Archived;
        Archived.Temps = Base;
        Archived.Fraction = 0.1;
        TArray<double> ArchivedOut;
        FMatterResult R1 = Archived.Run(Orders[OrderIndex], 20, ArchivedOut);
        TestTrue(TEXT("E6 archived run ok"), R1.IsOk());
        ArchivedResults.Add(ArchivedOut);

        FMatterNaiveInplaceChain Naive;
        Naive.Temps = Base;
        Naive.Fraction = 0.1;
        TArray<double> NaiveOut;
        FMatterResult R2 = Naive.Run(Orders[OrderIndex], 20, NaiveOut);
        TestTrue(TEXT("E6 naive run ok"), R2.IsOk());
        NaiveResults.Add(NaiveOut);
    }
    double CvgDiff = 0.0;
    double NaiveDiff = 0.0;
    for (int32 OrderIndex = 1; OrderIndex < Orders.Num(); ++OrderIndex)
    {
        CvgDiff = FMath::Max(CvgDiff, MatterNativeTest::MatterNativeTestMaxAbsDiff(ArchivedResults[OrderIndex], ArchivedResults[0]));
        NaiveDiff = FMath::Max(NaiveDiff, MatterNativeTest::MatterNativeTestMaxAbsDiff(NaiveResults[OrderIndex], NaiveResults[0]));
    }
    TestTrue(TEXT("E6 archived CVG order difference <= 1e-12 K"), CvgDiff <= 1e-12);
    TestTrue(TEXT("E6 naive in-place order difference >= 1e-3 K"), NaiveDiff >= 1e-3);

    FMatterArchivedChain ReplayA;
    ReplayA.Temps = Base;
    ReplayA.Fraction = 0.1;
    TArray<double> OutA;
    ReplayA.Run(Orders[2], 20, OutA);
    FMatterArchivedChain ReplayB;
    ReplayB.Temps = Base;
    ReplayB.Fraction = 0.1;
    TArray<double> OutB;
    ReplayB.Run(Orders[2], 20, OutB);
    TestTrue(TEXT("E6 replay hash identical"), ReplayA.StateHash() == ReplayB.StateHash());

    // Invalid order index refuses without mutating state.
    FMatterArchivedChain Guard;
    Guard.Temps = Base;
    Guard.Fraction = 0.1;
    const uint64 Hash0 = Guard.StateHash();
    TArray<int32> BadOrder;
    BadOrder.Add(0);
    BadOrder.Add(32);
    TArray<double> Unused;
    FMatterResult Bad = Guard.Run(BadOrder, 1, Unused);
    TestTrue(TEXT("E6 invalid order index rejected"), Bad.Code == EMatterRefusal::InvalidArgument);
    TestTrue(TEXT("E6 invalid order hash unchanged"), Guard.StateHash() == Hash0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE7ActiveTest, "Game.Materials.Matter.ActiveChunksExact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE7ActiveTest::RunTest(const FString&)
{
    using namespace MatterNative;
    FMatterDiffusionGrid FullGrid;
    FMatterResult InitFull = FullGrid.Init(64, 64, 300.0, 0.1);
    FullGrid.MakeHotCenter4x4(100.0);
    int64 FullEdges = 0;
    FMatterResult FullRun = FullGrid.RunFull(10, FullEdges);

    FMatterDiffusionGrid ActiveGrid;
    FMatterResult InitActive = ActiveGrid.Init(64, 64, 300.0, 0.1);
    ActiveGrid.MakeHotCenter4x4(100.0);
    int64 ActiveEdges = 0;
    double AvgActiveChunkFraction = 0.0;
    FMatterResult ActiveRun = ActiveGrid.RunActive(10, 8, false, ActiveEdges, AvgActiveChunkFraction);
    TestTrue(TEXT("E7 init/run ok"), InitFull.IsOk() && InitActive.IsOk() && FullRun.IsOk() && ActiveRun.IsOk());
    const double StateDiff = MatterNativeTest::MatterNativeTestMaxAbsDiff(FullGrid.Temps, ActiveGrid.Temps);
    TestTrue(TEXT("E7 full vs active max difference <= 1e-12 K"), StateDiff <= 1e-12);
    const double WorkReduction = static_cast<double>(FullEdges) / static_cast<double>(FMath::Max(ActiveEdges, static_cast<int64>(1)));
    TestTrue(TEXT("E7 cumulative edge evaluation reduction >= 5x"), WorkReduction >= 5.0);
    TestTrue(TEXT("E7 average active chunk fraction <= 0.25"), AvgActiveChunkFraction <= 0.25);

    FMatterDiffusionGrid MutGrid;
    MutGrid.Init(64, 64, 300.0, 0.1);
    MutGrid.MakeHotCenter4x4(100.0);
    int64 MutEdges = 0;
    double MutFraction = 0.0;
    FMatterResult MutRun = MutGrid.RunActive(10, 8, true, MutEdges, MutFraction);
    const double MutDiff = MatterNativeTest::MatterNativeTestMaxAbsDiff(FullGrid.Temps, MutGrid.Temps);
    TestTrue(TEXT("E7 active_drop_boundary mutation detected"), MutRun.IsOk() && MutDiff > 1e-12);

    // Deterministic replay of active path.
    FMatterDiffusionGrid ReplayGrid;
    ReplayGrid.Init(64, 64, 300.0, 0.1);
    ReplayGrid.MakeHotCenter4x4(100.0);
    int64 ReplayEdges = 0;
    double ReplayFraction = 0.0;
    ReplayGrid.RunActive(10, 8, false, ReplayEdges, ReplayFraction);
    TestTrue(TEXT("E7 active replay state hash identical"), ReplayGrid.StateHash() == ActiveGrid.StateHash());

    // Budgeted dirty-frontier continuation: bounded chunks per call, backlog visible,
    // symmetric edge fluxes keep total temperature conserved.
    FMatterDiffusionGrid BudgetGrid;
    BudgetGrid.Init(64, 64, 300.0, 0.1);
    BudgetGrid.MakeHotCenter4x4(100.0);
    double SumBefore = 0.0;
    for (double T : BudgetGrid.Temps)
    {
        SumBefore += T;
    }
    int32 Evaluated = 0;
    int32 Processed = 0;
    int32 Backlog = 0;
    bool bContinuation = false;
    FMatterResult BudgetRun = BudgetGrid.StepActiveBudgeted(8, 1, Evaluated, Processed, Backlog, bContinuation);
    TestTrue(TEXT("E7 budgeted step ok with continuation"), BudgetRun.IsOk() && Processed == 1 && Backlog > 0 && bContinuation);
    double SumAfter = 0.0;
    for (double T : BudgetGrid.Temps)
    {
        SumAfter += T;
    }
    TestTrue(TEXT("E7 budgeted partial step conserves total temperature"), MatterNativeRelError(SumAfter, SumBefore) <= 1e-9);
    TestTrue(TEXT("E7 budgeted step evaluated edges > 0"), Evaluated > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE8CoarseTest, "Game.Materials.Matter.CoarseTransferClosure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE8CoarseTest::RunTest(const FString&)
{
    using namespace MatterNative;
    const int32 Sizes[3] = { 64, 256, 1024 };
    const double ExpectedGradientLoss[3] = { 1.2255833769189053, 0.3067711314162693, 0.07669864835412454 };
    for (int32 CaseIndex = 0; CaseIndex < 3; ++CaseIndex)
    {
        const int32 N = Sizes[CaseIndex];
        const TArray<FMatterFineVolume> Fine = MatterNativeMakeFineChain(N);
        const FMatterFineTotals Before = MatterNativeTotals(Fine);
        TArray<FMatterFineVolume> Coarse;
        FMatterResult CoarsenResult = MatterNativeCoarsen(Fine, 2, false, Coarse);
        TestTrue(TEXT("E8 coarsen ok"), CoarsenResult.IsOk());
        const FMatterClosureRel CoarseClosure = MatterNativeClosureRel(Before, MatterNativeTotals(Coarse));
        TArray<FMatterFineVolume> Refined;
        FMatterResult RefineResult = MatterNativeRefine(Coarse, 2, nullptr, Refined);
        TestTrue(TEXT("E8 refine ok"), RefineResult.IsOk());
        const FMatterClosureRel RefineClosure = MatterNativeClosureRel(Before, MatterNativeTotals(Refined));
        double MaxSpeciesCoarse = 0.0;
        double MaxSpeciesRefine = 0.0;
        for (const FMatterNamedAmount& Entry : CoarseClosure.Species) MaxSpeciesCoarse = FMath::Max(MaxSpeciesCoarse, Entry.Amount);
        for (const FMatterNamedAmount& Entry : RefineClosure.Species) MaxSpeciesRefine = FMath::Max(MaxSpeciesRefine, Entry.Amount);
        TestTrue(FString::Printf(TEXT("E8 N=%d mass closure <= 1e-12"), N),
            CoarseClosure.Mass <= 1e-12 && RefineClosure.Mass <= 1e-12);
        TestTrue(FString::Printf(TEXT("E8 N=%d volume closure <= 1e-15"), N),
            CoarseClosure.Volume <= 1e-15 && RefineClosure.Volume <= 1e-15);
        TestTrue(FString::Printf(TEXT("E8 N=%d species closure <= 1e-12"), N),
            MaxSpeciesCoarse <= 1e-12 && MaxSpeciesRefine <= 1e-12);
        TestTrue(FString::Printf(TEXT("E8 N=%d enthalpy closure <= 1e-12"), N),
            CoarseClosure.Enthalpy <= 1e-12 && RefineClosure.Enthalpy <= 1e-12);
        const double GradientLoss = MatterNativeRefinedGradientLoss(Fine, Refined);
        TestTrue(FString::Printf(TEXT("E8 N=%d gradient loss matches RD oracle (gradient loss allowed, reported)"), N),
            FMath::IsFinite(GradientLoss) && FMath::Abs(GradientLoss - ExpectedGradientLoss[CaseIndex]) <= 1e-6);
        const double CoarseTempError = MatterNativeMaxCoarseTempError(Coarse, Fine, 2);
        TestTrue(FString::Printf(TEXT("E8 N=%d coarse temp error is H/C identity"), N), CoarseTempError <= 1e-12);
    }

    // Homogeneous roundtrip is exact within 1e-12 relative.
    TArray<FMatterFineVolume> Homogeneous = MatterNativeMakeFineChain(64);
    for (FMatterFineVolume& Volume : Homogeneous)
    {
        Volume.H_J = Volume.HeatCapacityJK * 350.0;
    }
    TArray<FMatterFineVolume> HomCoarse;
    TArray<FMatterFineVolume> HomRefined;
    FMatterResult HomCoarsen = MatterNativeCoarsen(Homogeneous, 2, false, HomCoarse);
    FMatterResult HomRefine = MatterNativeRefine(HomCoarse, 2, nullptr, HomRefined);
    double MaxTempError = 0.0;
    for (int32 i = 0; i < Homogeneous.Num() && i < HomRefined.Num(); ++i)
    {
        MaxTempError = FMath::Max(MaxTempError, FMath::Abs(Homogeneous[i].TemperatureK() - HomRefined[i].TemperatureK()));
    }
    TestTrue(TEXT("E8 homogeneous roundtrip relative <= 1e-12"),
        HomCoarsen.IsOk() && HomRefine.IsOk() && MaxTempError / 350.0 <= 1e-12);

    // Remainder mutation: dropping the odd tail must fail closure (expected 0.0153846 rel).
    const TArray<FMatterFineVolume> Odd = MatterNativeMakeFineChain(65);
    const FMatterFineTotals OddBefore = MatterNativeTotals(Odd);
    TArray<FMatterFineVolume> MutCoarse;
    MatterNativeCoarsen(Odd, 2, true, MutCoarse);
    const double MutRel = MatterNativeRelError(MatterNativeTotals(MutCoarse).MassKg, OddBefore.MassKg);
    TestTrue(TEXT("E8 coarse_drop_remainder mutation detected with expected fraction"),
        MutRel > 1e-12 && FMath::Abs(MutRel - 0.015384615384615385) <= 1e-12);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeE9GuardsTest, "Game.Materials.Matter.GuardsRejectUnchanged",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeE9GuardsTest::RunTest(const FString&)
{
    using namespace MatterNative;
    static const FName N2(TEXT("N2"));
    bool bAllCasesTrue = true;
    bool bAllHashesUnchanged = true;

    // Negative mass gas inject.
    TArray<FName> Species;
    Species.Add(N2);
    TArray<FMatterGasVolume> Volumes;
    FMatterGasVolume Volume;
    Volume.VolumeM3 = 1.0;
    Volume.TemperatureK = 300.0;
    Volume.Moles.Add(MatterNativeNamedAmount(N2, 1.0));
    Volumes.Add(Volume);
    FMatterGasChain Gas;
    Gas.Configure(Species, Volumes, 1e-4);
    uint64 Hash = Gas.StateHash();
    FMatterResult Neg = Gas.Inject(0, N2, -0.1, TEXT("neg"), Gas.Generation);
    const bool bNegOk = Neg.Code == EMatterRefusal::NegativeMass && Gas.StateHash() == Hash;
    bAllHashesUnchanged = bAllHashesUnchanged && (Gas.StateHash() == Hash);
    bAllCasesTrue = bAllCasesTrue && bNegOk;

    // Gas nonfinite injection.
    Hash = Gas.StateHash();
    FMatterResult GasNonFinite = Gas.Inject(0, N2, FMath::Sqrt(-1.0), TEXT("gnf"), Gas.Generation);
    bAllCasesTrue = bAllCasesTrue && (GasNonFinite.Code == EMatterRefusal::NonFiniteInput);
    bAllHashesUnchanged = bAllHashesUnchanged && (Gas.StateHash() == Hash);

    // Duplicate event: no double heat.
    TArray<FMatterNamedAmount> Initial;
    Initial.Add(MatterNativeNamedAmount(FName(TEXT("CH4")), 1.0));
    Initial.Add(MatterNativeNamedAmount(FName(TEXT("O2")), 2.0));
    FMatterReactionReactor Reactor;
    Reactor.Init(Initial);
    FMatterResult FirstHeat = Reactor.AddHeatDirect(100.0, TEXT("h1"), Reactor.Generation);
    bAllCasesTrue = bAllCasesTrue && FirstHeat.IsOk();
    Hash = Reactor.StateHash();
    FMatterResult Dup = Reactor.AddHeatDirect(100.0, TEXT("h1"), Reactor.Generation);
    bAllCasesTrue = bAllCasesTrue && Dup.Code == EMatterRefusal::DuplicateEvent && Reactor.HeatTotalJ == 100.0;
    bAllHashesUnchanged = bAllHashesUnchanged && (Reactor.StateHash() == Hash);

    // Stale generation.
    Hash = Reactor.StateHash();
    FMatterResult Stale = Reactor.AddHeatDirect(1.0, TEXT("h2"), Reactor.Generation + 1);
    bAllCasesTrue = bAllCasesTrue && Stale.Code == EMatterRefusal::StaleEvent;
    bAllHashesUnchanged = bAllHashesUnchanged && (Reactor.StateHash() == Hash);

    // Nonfinite heat.
    Hash = Reactor.StateHash();
    FMatterResult HeatNonFinite = Reactor.AddHeatDirect(FMath::Sqrt(-1.0), TEXT("nf"), Reactor.Generation);
    bAllCasesTrue = bAllCasesTrue && HeatNonFinite.Code == EMatterRefusal::NonFiniteInput;
    bAllHashesUnchanged = bAllHashesUnchanged && (Reactor.StateHash() == Hash);

    // Closed boundary: zero conductance and no flux.
    FMatterThermalGraph Closed;
    FMatterThermalNode FreeNode;
    FreeNode.HeatCapacityJK = 10000.0;
    FreeNode.TemperatureK = 300.0;
    FMatterThermalNode Reservoir;
    Reservoir.HeatCapacityJK = 0.0;
    Reservoir.TemperatureK = 400.0;
    Reservoir.bFixed = true;
    Closed.Nodes.Add(FreeNode);
    Closed.Nodes.Add(Reservoir);
    FMatterThermalEdge ZeroEdge;
    ZeroEdge.NodeA = 0;
    ZeroEdge.NodeB = 1;
    ZeroEdge.ConductanceWK = 0.0;
    Closed.Edges.Add(ZeroEdge);
    int32 Substeps = 0;
    for (int32 i = 0; i < 100; ++i)
    {
        Closed.Step(0.5, 0.5, Substeps);
    }
    const bool bClosedOk = Closed.Ledger.BoundaryEnergyJ == 0.0 && Closed.Nodes[0].TemperatureK == 300.0;
    bAllCasesTrue = bAllCasesTrue && bClosedOk;

    // Open boundary exact ledger.
    FMatterThermalGraph Open;
    Open.Nodes.Add(FreeNode);
    Open.Nodes.Add(Reservoir);
    FMatterThermalEdge Edge;
    Edge.NodeA = 0;
    Edge.NodeB = 1;
    Edge.ConductanceWK = 5.0;
    Open.Edges.Add(Edge);
    const double T0 = Open.Nodes[0].TemperatureK;
    for (int32 i = 0; i < 1000; ++i)
    {
        Open.Step(0.5, 0.5, Substeps);
    }
    const double Interior = 10000.0 * (Open.Nodes[0].TemperatureK - T0);
    const double OpenRel = MatterNativeRelError(Interior, Open.Ledger.BoundaryEnergyJ);
    const bool bOpenOk = OpenRel <= 1e-10 && FMath::Abs(Open.Ledger.BoundaryEnergyJ) > 0.0;
    bAllCasesTrue = bAllCasesTrue && bOpenOk;

    // Field source below absolute zero reference rejected with unchanged hash.
    FMatterThermalGraph ColdGuard;
    FMatterThermalNode ColdNode;
    ColdNode.HeatCapacityJK = 100.0;
    ColdNode.TemperatureK = 300.0;
    ColdGuard.Nodes.Add(ColdNode);
    Hash = ColdGuard.StateHash();
    FMatterResult ColdEvent = ColdGuard.AddFieldSource(0, -40000.0, TEXT("cold"), ColdGuard.Generation);
    bAllCasesTrue = bAllCasesTrue && ColdEvent.Code == EMatterRefusal::NegativeTemperature;
    bAllHashesUnchanged = bAllHashesUnchanged && (ColdGuard.StateHash() == Hash);

    TestTrue(TEXT("E9 all guard cases true"), bAllCasesTrue);
    TestTrue(TEXT("E9 rejection state hash unchanged"), bAllHashesUnchanged);
    TestTrue(TEXT("E9 open boundary ledger residual <= 1e-10"), OpenRel <= 1e-10);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeMutantTest, "Game.Materials.Matter.MutantControls",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeMutantTest::RunTest(const FString&)
{
    using namespace MatterNative;
    static const FName CH4(TEXT("CH4"));
    static const FName O2(TEXT("O2"));
    static const FName N2(TEXT("N2"));
    static const FName CO2(TEXT("CO2"));
    static const FName H2O(TEXT("H2O"));
    static const FName C(TEXT("C"));
    static const FName H(TEXT("H"));
    static const FName O(TEXT("O"));

    // 1) double_apply_heat.
    FMatterFireCascade HeatCascade;
    MatterNativeMakeMethaneCascade(0.30, true, HeatCascade);
    HeatCascade.Mutant = EMatterMutantMode::DoubleHeat;
    FMatterFireCascadeResult HeatResult;
    HeatCascade.Run(2000, HeatResult);
    TestTrue(TEXT("mutant double_apply_heat detected"), HeatResult.EnergyRel > 1e-10);

    // 2) negative_mass_accept (actual mutant path in GasChain::Inject).
    FMatterGasChain NegChain;
    TArray<FName> Species;
    Species.Add(N2);
    TArray<FMatterGasVolume> Volumes;
    FMatterGasVolume Volume;
    Volume.VolumeM3 = 1.0;
    Volume.TemperatureK = 300.0;
    Volume.Moles.Add(MatterNativeNamedAmount(N2, 0.05));
    Volumes.Add(Volume);
    NegChain.Configure(Species, Volumes, 1e-4);
    NegChain.Mutant = EMatterMutantMode::NegativeMassAccept;
    const uint64 NegHash0 = NegChain.StateHash();
    FMatterResult MutInject = NegChain.Inject(0, N2, -0.10, TEXT("mut_neg"), NegChain.Generation);
    const double MutMoles = MatterNativeGetAmount(NegChain.Volumes[0].Moles, N2);
    const bool bMutNonNegative = MutMoles >= 0.0;
    TestTrue(TEXT("mutant negative_mass_accept detected"), MutInject.IsOk() && !bMutNonNegative && NegChain.StateHash() != NegHash0);

    // 3) stale_event_apply (actual mutant path in Reactor::AddHeatDirect).
    TArray<FMatterNamedAmount> ReactorInit;
    ReactorInit.Add(MatterNativeNamedAmount(CH4, 1.0));
    ReactorInit.Add(MatterNativeNamedAmount(O2, 2.0));
    FMatterReactionReactor StaleReactor;
    StaleReactor.Init(ReactorInit);
    StaleReactor.Generation = 2;
    StaleReactor.Mutant = EMatterMutantMode::StaleEventApply;
    const uint64 StaleHash0 = StaleReactor.StateHash();
    FMatterResult MutStale = StaleReactor.AddHeatDirect(10.0, TEXT("mut_stale"), 1);
    const bool bStaleUnchanged = StaleReactor.StateHash() == StaleHash0;
    TestTrue(TEXT("mutant stale_event_apply detected"), MutStale.IsOk() && !bStaleUnchanged && StaleReactor.HeatTotalJ == 10.0);

    // 4) phase_without_latent.
    FMatterEnthalpyMaterial NoLatent = MatterNativeTest::MatterNativeTestWaterMaterial();
    NoLatent.Lf = 0.0;
    NoLatent.Lv = 0.0;
    bool bMutPhaseOk = false;
    const MatterNativeTest::FMatterTestPhaseSummary PhaseMut = MatterNativeTest::MatterNativeTestRunPhaseCycle(NoLatent, bMutPhaseOk);
    const bool bPhaseDetected = !(PhaseMut.bPlateauFusionOk && PhaseMut.bPlateauBoilOk && FMath::Abs(PhaseMut.LatentFusionRatio - 1.0) <= 1e-9) || PhaseMut.FusionSteps == 0;
    TestTrue(TEXT("mutant phase_without_latent detected"), bMutPhaseOk && bPhaseDetected);

    // 5) reaction_without_elements.
    FMatterReactionReactor ElementReactor;
    ElementReactor.Init(ReactorInit);
    ElementReactor.Mutant = EMatterMutantMode::ReactionWithoutElements;
    const TArray<FMatterNamedAmount> El0 = ElementReactor.Chemistry.ElementTotals(ElementReactor.Moles);
    double MutExtent = 0.0;
    ElementReactor.ApplyMethane(0.1, TEXT("m1"), ElementReactor.Generation, MutExtent);
    const TArray<FMatterNamedAmount> El1 = ElementReactor.Chemistry.ElementTotals(ElementReactor.Moles);
    const FName CheckEl[3] = { C, H, O };
    double MutElRel = 0.0;
    for (int32 e = 0; e < 3; ++e)
    {
        MutElRel = FMath::Max(MutElRel, MatterNativeRelError(MatterNativeGetAmount(El1, CheckEl[e]), MatterNativeGetAmount(El0, CheckEl[e])));
    }
    TestTrue(TEXT("mutant reaction_without_elements detected"), MutElRel > 1e-12);

    // 6) coarse_drop_remainder.
    const TArray<FMatterFineVolume> Odd = MatterNativeMakeFineChain(65);
    const FMatterFineTotals OddBefore = MatterNativeTotals(Odd);
    TArray<FMatterFineVolume> MutCoarse;
    MatterNativeCoarsen(Odd, 2, true, MutCoarse);
    const double MutMassRel = MatterNativeRelError(MatterNativeTotals(MutCoarse).MassKg, OddBefore.MassKg);
    TestTrue(TEXT("mutant coarse_drop_remainder detected"), MutMassRel > 1e-12);

    // 7) order_inplace: naive in-place sweep differs across permutations.
    TArray<TArray<int32>> Orders;
    MatterNativeBuildFixtureOrders(Orders);
    const TArray<double> Base = MatterNativeInitialChainTemps(32, 300.0, 400.0, 15, 16);
    FMatterNaiveInplaceChain NaiveForward;
    NaiveForward.Temps = Base;
    NaiveForward.Fraction = 0.1;
    TArray<double> ForwardOut;
    NaiveForward.Run(Orders[0], 20, ForwardOut);
    FMatterNaiveInplaceChain NaiveReverse;
    NaiveReverse.Temps = Base;
    NaiveReverse.Fraction = 0.1;
    TArray<double> ReverseOut;
    NaiveReverse.Run(Orders[1], 20, ReverseOut);
    const double NaiveDiff = MatterNativeTest::MatterNativeTestMaxAbsDiff(ForwardOut, ReverseOut);
    TestTrue(TEXT("mutant order_inplace detected"), NaiveDiff >= 1e-3);

    // 8) active_drop_boundary.
    FMatterDiffusionGrid FullGrid;
    FullGrid.Init(64, 64, 300.0, 0.1);
    FullGrid.MakeHotCenter4x4(100.0);
    int64 FullEdges = 0;
    FullGrid.RunFull(10, FullEdges);
    FMatterDiffusionGrid MutGrid;
    MutGrid.Init(64, 64, 300.0, 0.1);
    MutGrid.MakeHotCenter4x4(100.0);
    int64 MutEdges = 0;
    double MutFraction = 0.0;
    MutGrid.RunActive(10, 8, true, MutEdges, MutFraction);
    const double ActiveMutDiff = MatterNativeTest::MatterNativeTestMaxAbsDiff(FullGrid.Temps, MutGrid.Temps);
    TestTrue(TEXT("mutant active_drop_boundary detected"), ActiveMutDiff > 1e-12);
    return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
