// MATTER-INTERACTION-NATIVE-1: sparse active-chunk 2D diffusion (dirty frontier and
// one-cell halo across chunk borders, budgeted continuation) and conservative
// fine<->coarse transfer. SI doubles.
#pragma once

#include "CoreMinimal.h"
#include "Materials/Matter/MatterTypes.h"

namespace MatterNative
{
struct FMatterGridEdge
{
    int32 A = 0;
    int32 B = 0;
};

class FMatterDiffusionGrid
{
public:
    int32 Nx = 0;
    int32 Ny = 0;
    double Ambient = 300.0;
    double Coeff = 0.1;
    TArray<double> Temps;
    TArray<FMatterGridEdge> Edges;
    TArray<TArray<int32>> Adj; // edge indices adjacent to each node

    FMatterResult Init(int32 InNx, int32 InNy, double InAmbient = 300.0, double InCoeff = 0.1);
    FMatterResult Validate() const;
    void MakeHotCenter4x4(double HotDelta = 100.0);

    FMatterResult StepFull(int32& OutEdgesEvaluated);
    FMatterResult StepActive(int32 Chunk, bool bDropBoundaryMutation, int32& OutEdgesEvaluated,
        int32& OutActiveChunks, int32& OutActiveNodes);
    FMatterResult RunFull(int32 Steps, int64& OutEdgesTotal);
    FMatterResult RunActive(int32 Steps, int32 Chunk, bool bDropBoundaryMutation,
        int64& OutEdgesTotal, double& OutAvgActiveChunkFraction);
    // Bounded work mode: process at most MaxActiveChunks active chunks this call;
    // the rest stays in an observable backlog (continuation = true) with all
    // evaluated edge fluxes still applied symmetrically (no lost heat).
    FMatterResult StepActiveBudgeted(int32 Chunk, int32 MaxActiveChunks, int32& OutEdgesEvaluated,
        int32& OutChunksProcessed, int32& OutBacklogChunks, bool& bOutContinuation);
    uint64 StateHash() const;
};

struct FMatterFineVolume
{
    double VolumeM3 = 0.0;
    double MassKg = 0.0;
    double HeatCapacityJK = 0.0;
    double H_J = 0.0;
    TArray<FMatterNamedAmount> SpeciesMoles;

    double TemperatureK() const;
};

FMatterFineVolume MatterNativeMakeFineVolume(double VolumeM3, double MassKg, double HeatCapacityJK, double H_J,
    const TArray<FMatterNamedAmount>& Species);
TArray<FMatterFineVolume> MatterNativeMakeFineChain(int32 N, double VolumeM3 = 0.01, double MassKg = 10.0, double CpJPerKgK = 1000.0);

void MatterNativeAccumulateVolume(FMatterFineVolume& Merged,const FMatterFineVolume& V);
FMatterResult MatterNativeCoarsen(const TArray<FMatterFineVolume>& In, int32 Factor, bool bDropRemainder, TArray<FMatterFineVolume>& Out);
FMatterResult MatterNativeRefine(const TArray<FMatterFineVolume>& In, int32 Factor, const TArray<FMatterFineVolume>* TemplateVolumes, TArray<FMatterFineVolume>& Out);

struct FMatterFineTotals
{
    double MassKg = 0.0;
    double VolumeM3 = 0.0;
    double EnthalpyJ = 0.0;
    double HeatCapacityJK = 0.0;
    TArray<FMatterNamedAmount> Species;
};

FMatterFineTotals MatterNativeTotals(const TArray<FMatterFineVolume>& Volumes);

struct FMatterClosureRel
{
    double Mass = 0.0;
    double Volume = 0.0;
    double Enthalpy = 0.0;
    TArray<FMatterNamedAmount> Species;
};

FMatterClosureRel MatterNativeClosureRel(const FMatterFineTotals& Before, const FMatterFineTotals& After);
double MatterNativeMaxCoarseTempError(const TArray<FMatterFineVolume>& Coarse, const TArray<FMatterFineVolume>& Fine, int32 Factor);
double MatterNativeRefinedGradientLoss(const TArray<FMatterFineVolume>& Fine, const TArray<FMatterFineVolume>& Refined);
} // namespace MatterNative
