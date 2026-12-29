// MATTER-INTERACTION-NATIVE-1: active-chunk diffusion and coarse transfer implementation.
#include "Materials/Matter/MatterActiveCoarseCore.h"

namespace MatterNative
{
static int32 MatterNativeChunkX(int32 Index, int32 Nx, int32 Chunk)
{
    return (Index % Nx) / Chunk;
}

static int32 MatterNativeChunkY(int32 Index, int32 Nx, int32 Chunk)
{
    return (Index / Nx) / Chunk;
}

static void MatterNativeAddDelta(TArray<double>& Delta, TArray<uint8>& TouchedFlag, TArray<int32>& Touched, int32 Node, double Value)
{
    if (!TouchedFlag[Node])
    {
        TouchedFlag[Node] = 1;
        Touched.Add(Node);
    }
    Delta[Node] += Value;
}

FMatterResult FMatterDiffusionGrid::Init(int32 InNx, int32 InNy, double InAmbient, double InCoeff)
{
    if (InNx < 1 || InNy < 1)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("grid size"));
    }
    if (!MatterNativeFinite(InAmbient) || !MatterNativeFinite(InCoeff))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("grid parameters"));
    }
    if (InCoeff < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("negative diffusion coefficient"));
    }
    Nx = InNx;
    Ny = InNy;
    Ambient = InAmbient;
    Coeff = InCoeff;
    Temps.Init(Ambient, Nx * Ny);
    Edges.Reset();
    for (int32 y = 0; y < Ny; ++y)
    {
        const int32 Row = y * Nx;
        for (int32 x = 0; x + 1 < Nx; ++x)
        {
            FMatterGridEdge Edge;
            Edge.A = Row + x;
            Edge.B = Row + x + 1;
            Edges.Add(Edge);
        }
    }
    for (int32 y = 0; y + 1 < Ny; ++y)
    {
        const int32 Row = y * Nx;
        for (int32 x = 0; x < Nx; ++x)
        {
            FMatterGridEdge Edge;
            Edge.A = Row + x;
            Edge.B = Row + x + Nx;
            Edges.Add(Edge);
        }
    }
    Adj.Reset();
    Adj.SetNum(Nx * Ny);
    for (int32 e = 0; e < Edges.Num(); ++e)
    {
        Adj[Edges[e].A].Add(e);
        Adj[Edges[e].B].Add(e);
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterDiffusionGrid::Validate() const
{
    if (Nx < 1 || Ny < 1 || Temps.Num() != Nx * Ny || Adj.Num() != Nx * Ny)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("grid not initialized"));
    }
    if (!MatterNativeFinite(Ambient) || !MatterNativeFinite(Coeff) || Coeff < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("grid parameters"));
    }
    return FMatterResult::Ok();
}

void FMatterDiffusionGrid::MakeHotCenter4x4(double HotDelta)
{
    const int32 Cx0 = Nx / 2 - 2;
    const int32 Cy0 = Ny / 2 - 2;
    for (int32 y = Cy0; y < Cy0 + 4; ++y)
    {
        for (int32 x = Cx0; x < Cx0 + 4; ++x)
        {
            if (x >= 0 && x < Nx && y >= 0 && y < Ny)
            {
                Temps[y * Nx + x] = Ambient + HotDelta;
            }
        }
    }
}

FMatterResult FMatterDiffusionGrid::StepFull(int32& OutEdgesEvaluated)
{
    OutEdgesEvaluated = 0;
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    const TArray<double> Old = Temps;
    TArray<double> Delta;
    Delta.Init(0.0, Old.Num());
    for (const FMatterGridEdge& Edge : Edges)
    {
        const double Q = Coeff * (Old[Edge.A] - Old[Edge.B]);
        Delta[Edge.A] -= Q;
        Delta[Edge.B] += Q;
    }
    for (int32 i = 0; i < Old.Num(); ++i)
    {
        const double Value = Old[i] + Delta[i];
        if (!MatterNativeFinite(Value))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("diffusion state"));
        }
        Temps[i] = Value;
    }
    OutEdgesEvaluated = Edges.Num();
    return FMatterResult::Ok();
}

FMatterResult FMatterDiffusionGrid::StepActive(int32 Chunk, bool bDropBoundaryMutation, int32& OutEdgesEvaluated,
    int32& OutActiveChunks, int32& OutActiveNodes)
{
    OutEdgesEvaluated = 0;
    OutActiveChunks = 0;
    OutActiveNodes = 0;
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (Chunk <= 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("chunk size"));
    }
    TArray<int32> ActiveNodes;
    for (int32 i = 0; i < Temps.Num(); ++i)
    {
        if (Temps[i] != Ambient)
        {
            ActiveNodes.Add(i);
        }
    }
    if (ActiveNodes.Num() == 0)
    {
        return FMatterResult::Ok();
    }
    const int32 ChunksX = (Nx + Chunk - 1) / Chunk;
    const int32 ChunksY = (Ny + Chunk - 1) / Chunk;
    const int32 TotalChunks = ChunksX * ChunksY;
    TArray<uint8> ChunkActive;
    ChunkActive.Init(0, TotalChunks);
    for (int32 Node : ActiveNodes)
    {
        const int32 Key = MatterNativeChunkY(Node, Nx, Chunk) * ChunksX + MatterNativeChunkX(Node, Nx, Chunk);
        ChunkActive[Key] = 1;
    }
    int32 ActiveChunkCount = 0;
    for (int32 Key = 0; Key < TotalChunks; ++Key)
    {
        ActiveChunkCount += ChunkActive[Key] ? 1 : 0;
    }

    TArray<uint8> UseEdge;
    UseEdge.Init(0, Edges.Num());
    if (bDropBoundaryMutation)
    {
        for (int32 e = 0; e < Edges.Num(); ++e)
        {
            const FMatterGridEdge& Edge = Edges[e];
            const int32 KeyA = MatterNativeChunkY(Edge.A, Nx, Chunk) * ChunksX + MatterNativeChunkX(Edge.A, Nx, Chunk);
            const int32 KeyB = MatterNativeChunkY(Edge.B, Nx, Chunk) * ChunksX + MatterNativeChunkX(Edge.B, Nx, Chunk);
            if (ChunkActive[KeyA] && ChunkActive[KeyB])
            {
                UseEdge[e] = 1;
            }
        }
    }
    else
    {
        for (int32 Node : ActiveNodes)
        {
            for (int32 EdgeIndex : Adj[Node])
            {
                UseEdge[EdgeIndex] = 1;
            }
        }
    }

    const TArray<double> Old = Temps;
    TArray<double> Delta;
    Delta.Init(0.0, Old.Num());
    int32 Evaluated = 0;
    for (int32 e = 0; e < Edges.Num(); ++e)
    {
        if (!UseEdge[e])
        {
            continue;
        }
        ++Evaluated;
        const FMatterGridEdge& Edge = Edges[e];
        const double Q = Coeff * (Old[Edge.A] - Old[Edge.B]);
        Delta[Edge.A] -= Q;
        Delta[Edge.B] += Q;
    }
    for (int32 i = 0; i < Old.Num(); ++i)
    {
        const double Value = Old[i] + Delta[i];
        if (!MatterNativeFinite(Value))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("active diffusion state"));
        }
        Temps[i] = Value;
    }
    OutEdgesEvaluated = Evaluated;
    OutActiveChunks = ActiveChunkCount;
    OutActiveNodes = ActiveNodes.Num();
    return FMatterResult::Ok();
}

FMatterResult FMatterDiffusionGrid::RunFull(int32 Steps, int64& OutEdgesTotal)
{
    OutEdgesTotal = 0;
    if (Steps < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("steps"));
    }
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
    {
        int32 Evaluated = 0;
        FMatterResult StepResult = StepFull(Evaluated);
        if (!StepResult.IsOk())
        {
            return StepResult;
        }
        OutEdgesTotal += static_cast<int64>(Evaluated);
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterDiffusionGrid::RunActive(int32 Steps, int32 Chunk, bool bDropBoundaryMutation,
    int64& OutEdgesTotal, double& OutAvgActiveChunkFraction)
{
    OutEdgesTotal = 0;
    OutAvgActiveChunkFraction = 0.0;
    if (Steps < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("steps"));
    }
    if (Chunk <= 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("chunk size"));
    }
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    const int32 ChunksX = (Nx + Chunk - 1) / Chunk;
    const int32 ChunksY = (Ny + Chunk - 1) / Chunk;
    const int32 TotalChunks = ChunksX * ChunksY;
    if (bDropBoundaryMutation)
    {
        double FractionSum = 0.0;
        for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
        {
            int32 Evaluated = 0;
            int32 ActiveChunks = 0;
            int32 ActiveNodes = 0;
            FMatterResult StepResult = StepActive(Chunk, true, Evaluated, ActiveChunks, ActiveNodes);
            if (!StepResult.IsOk())
            {
                return StepResult;
            }
            OutEdgesTotal += static_cast<int64>(Evaluated);
            FractionSum += TotalChunks > 0 ? static_cast<double>(ActiveChunks) / static_cast<double>(TotalChunks) : 0.0;
        }
        OutAvgActiveChunkFraction = FractionSum / static_cast<double>(FMath::Max(Steps, 1));
        return FMatterResult::Ok();
    }

    // Incremental dirty-frontier loop (RD Gate C E7 correction): only active nodes
    // and edges incident to them are visited; deltas accumulate on touched nodes.
    TArray<uint8> ActiveFlag;
    ActiveFlag.Init(0, Temps.Num());
    int32 ActiveCount = 0;
    for (int32 i = 0; i < Temps.Num(); ++i)
    {
        if (Temps[i] != Ambient)
        {
            ActiveFlag[i] = 1;
            ++ActiveCount;
        }
    }
    TArray<double> Delta;
    Delta.Init(0.0, Temps.Num());
    TArray<uint8> TouchedFlag;
    TouchedFlag.Init(0, Temps.Num());
    TArray<int32> Touched;
    TArray<uint8> ChunkFlag;
    ChunkFlag.Init(0, TotalChunks);
    double FractionSum = 0.0;
    for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
    {
        if (ActiveCount == 0)
        {
            break;
        }
        Touched.Reset();
        int32 Evaluated = 0;
        for (int32 i = 0; i < Temps.Num(); ++i)
        {
            if (!ActiveFlag[i])
            {
                continue;
            }
            for (int32 EdgeIndex : Adj[i])
            {
                const FMatterGridEdge& Edge = Edges[EdgeIndex];
                if (i == Edge.B && ActiveFlag[Edge.A])
                {
                    continue;
                }
                ++Evaluated;
                const double Q = Coeff * (Temps[Edge.A] - Temps[Edge.B]);
                MatterNativeAddDelta(Delta, TouchedFlag, Touched, Edge.A, -Q);
                MatterNativeAddDelta(Delta, TouchedFlag, Touched, Edge.B, Q);
            }
        }
        for (int32 Node : Touched)
        {
            const double Value = Temps[Node] + Delta[Node];
            if (!MatterNativeFinite(Value))
            {
                return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("active diffusion state"));
            }
            Temps[Node] = Value;
            Delta[Node] = 0.0;
            TouchedFlag[Node] = 0;
            if (Value != Ambient && !ActiveFlag[Node])
            {
                ActiveFlag[Node] = 1;
                ++ActiveCount;
            }
            else if (Value == Ambient && ActiveFlag[Node])
            {
                ActiveFlag[Node] = 0;
                --ActiveCount;
            }
        }
        for (int32 i = 0; i < Temps.Num(); ++i)
        {
            if (ActiveFlag[i])
            {
                const int32 Key = MatterNativeChunkY(i, Nx, Chunk) * ChunksX + MatterNativeChunkX(i, Nx, Chunk);
                ChunkFlag[Key] = 1;
            }
        }
        int32 ActiveChunks = 0;
        for (int32 Key = 0; Key < TotalChunks; ++Key)
        {
            ActiveChunks += ChunkFlag[Key] ? 1 : 0;
            ChunkFlag[Key] = 0;
        }
        OutEdgesTotal += static_cast<int64>(Evaluated);
        FractionSum += TotalChunks > 0 ? static_cast<double>(ActiveChunks) / static_cast<double>(TotalChunks) : 0.0;
    }
    OutAvgActiveChunkFraction = FractionSum / static_cast<double>(FMath::Max(Steps, 1));
    return FMatterResult::Ok();
}

FMatterResult FMatterDiffusionGrid::StepActiveBudgeted(int32 Chunk, int32 MaxActiveChunks, int32& OutEdgesEvaluated,
    int32& OutChunksProcessed, int32& OutBacklogChunks, bool& bOutContinuation)
{
    OutEdgesEvaluated = 0;
    OutChunksProcessed = 0;
    OutBacklogChunks = 0;
    bOutContinuation = false;
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (Chunk <= 0 || MaxActiveChunks < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("budget parameters"));
    }
    const int32 ChunksX = (Nx + Chunk - 1) / Chunk;
    const int32 ChunksY = (Ny + Chunk - 1) / Chunk;
    const int32 TotalChunks = ChunksX * ChunksY;
    TArray<uint8> ChunkActive;
    ChunkActive.Init(0, TotalChunks);
    for (int32 i = 0; i < Temps.Num(); ++i)
    {
        if (Temps[i] != Ambient)
        {
            const int32 Key = MatterNativeChunkY(i, Nx, Chunk) * ChunksX + MatterNativeChunkX(i, Nx, Chunk);
            ChunkActive[Key] = 1;
        }
    }
    int32 ActiveChunks = 0;
    for (int32 Key = 0; Key < TotalChunks; ++Key)
    {
        ActiveChunks += ChunkActive[Key] ? 1 : 0;
    }
    if (ActiveChunks == 0)
    {
        return FMatterResult::Ok();
    }
    TArray<uint8> Selected;
    Selected.Init(0, TotalChunks);
    int32 SelectedCount = 0;
    for (int32 Key = 0; Key < TotalChunks && SelectedCount < MaxActiveChunks; ++Key)
    {
        if (ChunkActive[Key])
        {
            Selected[Key] = 1;
            ++SelectedCount;
        }
    }
    if (SelectedCount == 0)
    {
        OutBacklogChunks = ActiveChunks;
        bOutContinuation = true;
        return FMatterResult::Ok();
    }
    TArray<uint8> UseEdge;
    UseEdge.Init(0, Edges.Num());
    for (int32 i = 0; i < Temps.Num(); ++i)
    {
        if (Temps[i] == Ambient)
        {
            continue;
        }
        const int32 Key = MatterNativeChunkY(i, Nx, Chunk) * ChunksX + MatterNativeChunkX(i, Nx, Chunk);
        if (!Selected[Key])
        {
            continue;
        }
        for (int32 EdgeIndex : Adj[i])
        {
            UseEdge[EdgeIndex] = 1;
        }
    }
    TArray<double> Delta;
    Delta.Init(0.0, Temps.Num());
    int32 Evaluated = 0;
    for (int32 e = 0; e < Edges.Num(); ++e)
    {
        if (!UseEdge[e])
        {
            continue;
        }
        ++Evaluated;
        const FMatterGridEdge& Edge = Edges[e];
        const double Q = Coeff * (Temps[Edge.A] - Temps[Edge.B]);
        Delta[Edge.A] -= Q;
        Delta[Edge.B] += Q;
    }
    for (int32 i = 0; i < Temps.Num(); ++i)
    {
        const double Value = Temps[i] + Delta[i];
        if (!MatterNativeFinite(Value))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("budgeted diffusion state"));
        }
        Temps[i] = Value;
    }
    OutEdgesEvaluated = Evaluated;
    OutChunksProcessed = SelectedCount;
    OutBacklogChunks = ActiveChunks - SelectedCount;
    bOutContinuation = OutBacklogChunks > 0;
    return FMatterResult::Ok();
}

uint64 FMatterDiffusionGrid::StateHash() const
{
    FMatterStateHash Hash;
    Hash.MixInt64(static_cast<int64>(Nx));
    Hash.MixInt64(static_cast<int64>(Ny));
    Hash.MixDouble(Ambient);
    Hash.MixDouble(Coeff);
    for (double Value : Temps)
    {
        Hash.MixDouble(Value);
    }
    return Hash.Finish();
}

double FMatterFineVolume::TemperatureK() const
{
    return HeatCapacityJK > 0.0 ? H_J / HeatCapacityJK : 0.0;
}

FMatterFineVolume MatterNativeMakeFineVolume(double VolumeM3, double MassKg, double HeatCapacityJK, double H_J,
    const TArray<FMatterNamedAmount>& Species)
{
    FMatterFineVolume Out;
    Out.VolumeM3 = VolumeM3;
    Out.MassKg = MassKg;
    Out.HeatCapacityJK = HeatCapacityJK;
    Out.H_J = H_J;
    Out.SpeciesMoles = Species;
    return Out;
}

TArray<FMatterFineVolume> MatterNativeMakeFineChain(int32 N, double VolumeM3, double MassKg, double CpJPerKgK)
{
    static const FName N2(TEXT("N2"));
    static const FName O2(TEXT("O2"));
    TArray<FMatterFineVolume> Out;
    Out.SetNum(N);
    for (int32 i = 0; i < N; ++i)
    {
        const double T = 300.0 + 50.0 * FMath::Sin(MatterNativePi * (static_cast<double>(i) + 0.5) / static_cast<double>(FMath::Max(N, 1)));
        const double C = MassKg * CpJPerKgK;
        TArray<FMatterNamedAmount> Species;
        Species.Add(MatterNativeNamedAmount(N2, 2.0 * VolumeM3));
        Species.Add(MatterNativeNamedAmount(O2, 0.5 * VolumeM3));
        Out[i] = MatterNativeMakeFineVolume(VolumeM3, MassKg, C, C * T, Species);
    }
    return Out;
}

void MatterNativeAccumulateVolume(FMatterFineVolume& Merged,const FMatterFineVolume& V)
{
    Merged.VolumeM3 += V.VolumeM3;
            Merged.MassKg += V.MassKg;
            Merged.HeatCapacityJK += V.HeatCapacityJK;
            Merged.H_J += V.H_J;
            for (const FMatterNamedAmount& Entry : V.SpeciesMoles)
            {
                double* Existing = MatterNativeFindAmount(Merged.SpeciesMoles, Entry.Name);
                if (Existing)
                {
                    *Existing += Entry.Amount;
                }
                else
                {
                    Merged.SpeciesMoles.Add(MatterNativeNamedAmount(Entry.Name, Entry.Amount));
                }
            }
}

FMatterResult MatterNativeCoarsen(const TArray<FMatterFineVolume>& In, int32 Factor, bool bDropRemainder, TArray<FMatterFineVolume>& Out)
{
    Out.Reset();
    if (Factor < 2)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("factor >= 2"));
    }
    for (int32 Start = 0; Start < In.Num(); Start += Factor)
    {
        const int32 GroupCount = FMath::Min(Factor, In.Num() - Start);
        if (GroupCount < Factor && bDropRemainder)
        {
            continue;
        }
        FMatterFineVolume Merged;
        for (int32 k = 0; k < GroupCount; ++k)
        {
            const FMatterFineVolume& V = In[Start + k];
            MatterNativeAccumulateVolume(Merged,V);
        }
        Out.Add(Merged);
    }
    return FMatterResult::Ok();
}

FMatterResult MatterNativeRefine(const TArray<FMatterFineVolume>& In, int32 Factor, const TArray<FMatterFineVolume>* TemplateVolumes, TArray<FMatterFineVolume>& Out)
{
    Out.Reset();
    if (Factor < 2)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("factor >= 2"));
    }
    for (int32 CoarseIndex = 0; CoarseIndex < In.Num(); ++CoarseIndex)
    {
        const FMatterFineVolume& C = In[CoarseIndex];
        for (int32 Sub = 0; Sub < Factor; ++Sub)
        {
            double Fraction = 1.0 / static_cast<double>(Factor);
            double OutVolume = C.VolumeM3 * Fraction;
            if (TemplateVolumes)
            {
                const int32 Start = CoarseIndex * Factor;
                if (Start + Sub < TemplateVolumes->Num())
                {
                    const double V = (*TemplateVolumes)[Start + Sub].VolumeM3;
                    double RefVolume = 0.0;
                    for (int32 k = 0; k < Factor && Start + k < TemplateVolumes->Num(); ++k)
                    {
                        RefVolume += (*TemplateVolumes)[Start + k].VolumeM3;
                    }
                    Fraction = RefVolume > 0.0 ? V / RefVolume : (1.0 / static_cast<double>(Factor));
                    OutVolume = V;
                }
            }
            FMatterFineVolume Fine;
            Fine.VolumeM3 = OutVolume;
            Fine.MassKg = C.MassKg * Fraction;
            Fine.HeatCapacityJK = C.HeatCapacityJK * Fraction;
            Fine.H_J = C.H_J * Fraction;
            Fine.SpeciesMoles.Reset();
            for (const FMatterNamedAmount& Entry : C.SpeciesMoles)
            {
                Fine.SpeciesMoles.Add(MatterNativeNamedAmount(Entry.Name, Entry.Amount * Fraction));
            }
            Out.Add(Fine);
        }
    }
    return FMatterResult::Ok();
}

FMatterFineTotals MatterNativeTotals(const TArray<FMatterFineVolume>& Volumes)
{
    FMatterFineTotals Totals;
    for (const FMatterFineVolume& V : Volumes)
    {
        Totals.VolumeM3 += V.VolumeM3;
        Totals.MassKg += V.MassKg;
        Totals.HeatCapacityJK += V.HeatCapacityJK;
        Totals.EnthalpyJ += V.H_J;
        for (const FMatterNamedAmount& Entry : V.SpeciesMoles)
        {
            double* Existing = MatterNativeFindAmount(Totals.Species, Entry.Name);
            if (Existing)
            {
                *Existing += Entry.Amount;
            }
            else
            {
                Totals.Species.Add(MatterNativeNamedAmount(Entry.Name, Entry.Amount));
            }
        }
    }
    return Totals;
}

FMatterClosureRel MatterNativeClosureRel(const FMatterFineTotals& Before, const FMatterFineTotals& After)
{
    FMatterClosureRel Rel;
    Rel.Mass = MatterNativeRelError(After.MassKg, Before.MassKg);
    Rel.Volume = MatterNativeRelError(After.VolumeM3, Before.VolumeM3);
    Rel.Enthalpy = MatterNativeRelError(After.EnthalpyJ, Before.EnthalpyJ);
    TArray<FName> Names;
    for (const FMatterNamedAmount& Entry : Before.Species)
    {
        Names.Add(Entry.Name);
    }
    for (const FMatterNamedAmount& Entry : After.Species)
    {
        bool bSeen = false;
        for (const FName& Name : Names)
        {
            if (Name == Entry.Name)
            {
                bSeen = true;
                break;
            }
        }
        if (!bSeen)
        {
            Names.Add(Entry.Name);
        }
    }
    for (const FName& Name : Names)
    {
        const double BeforeAmount = MatterNativeGetAmount(Before.Species, Name);
        const double AfterAmount = MatterNativeGetAmount(After.Species, Name);
        Rel.Species.Add(MatterNativeNamedAmount(Name, MatterNativeRelError(AfterAmount, BeforeAmount)));
    }
    return Rel;
}

double MatterNativeMaxCoarseTempError(const TArray<FMatterFineVolume>& Coarse, const TArray<FMatterFineVolume>& Fine, int32 Factor)
{
    double Error = 0.0;
    for (int32 CoarseIndex = 0; CoarseIndex < Coarse.Num(); ++CoarseIndex)
    {
        const int32 Start = CoarseIndex * Factor;
        if (Start >= Fine.Num())
        {
            continue;
        }
        double SumH = 0.0;
        double SumC = 0.0;
        for (int32 k = 0; k < Factor && Start + k < Fine.Num(); ++k)
        {
            SumH += Fine[Start + k].H_J;
            SumC += Fine[Start + k].HeatCapacityJK;
        }
        if (SumC <= 0.0)
        {
            continue;
        }
        const double FineT = SumH / SumC;
        const double CoarseT = Coarse[CoarseIndex].TemperatureK();
        Error = FMath::Max(Error, FMath::Abs(CoarseT - FineT));
    }
    return Error;
}

double MatterNativeRefinedGradientLoss(const TArray<FMatterFineVolume>& Fine, const TArray<FMatterFineVolume>& Refined)
{
    double Loss = 0.0;
    const int32 Count = FMath::Min(Fine.Num(), Refined.Num());
    for (int32 i = 0; i < Count; ++i)
    {
        Loss = FMath::Max(Loss, FMath::Abs(Fine[i].TemperatureK() - Refined[i].TemperatureK()));
    }
    return Loss;
}
} // namespace MatterNative
