// MATTER-INTERACTION-NATIVE-1: isothermal multi-species gas control-volume chain.
// SI: m^3, K, mol, Pa, mol/(Pa s), s. Ideal gas P = sum(n_s R T / V).
#pragma once

#include "CoreMinimal.h"
#include "Math/IntPoint.h"
#include "Physics/PhysicalUnits.h"
#include "Materials/Matter/MatterTypes.h"

namespace MatterNative
{
inline constexpr double MatterNativeGasConstant = PhysicalUnits::MolarGasConstant; // J/(mol K)

// Equivalent free gas volume, not pressure on an open container.
inline double GasVolumeM3(double Mol, double TemperatureK, double PressurePa)
{
    if (!(Mol > 0. && TemperatureK > 0. && PressurePa > 0.)) return 0.;
    const double V = Mol * MatterNativeGasConstant * TemperatureK / PressurePa;
    return FMath::IsFinite(V) ? V : 0.;
}

struct FMatterGasVolume
{
    double VolumeM3 = 1.0;
    double TemperatureK = 300.0;
    bool bFixed = false;
    TArray<FMatterNamedAmount> Moles;
};

struct FMatterGasLedgerEntry
{
    FString EventId;
    int32 Node = 0;
    FName Species;
    double DeltaMol = 0.0;
};

class FMatterGasChain
{
public:
    TArray<FName> Species;
    TArray<FMatterGasVolume> Volumes;
    double ConductanceMolPerPaS = 0.0;
    uint32 Generation = 1;
    TArray<FString> AppliedEvents;
    TArray<FMatterNamedAmount> BoundaryNetMol; // + net moles entering free volumes
    TArray<FMatterGasLedgerEntry> Ledger;
    EMatterMutantMode Mutant = EMatterMutantMode::None;

    FMatterResult Configure(const TArray<FName>& InSpecies, const TArray<FMatterGasVolume>& InVolumes, double InConductanceMolPerPaS);
    FMatterResult Validate() const;

    double PartialPressure(int32 Index, FName SpeciesName) const;
    double Pressure(int32 Index) const;
    double TotalMoles(FName SpeciesName, bool bIncludeFixed = false) const;
    double BoundaryNet(FName SpeciesName) const;
    uint64 StateHash() const;

    // Transactional event: stale/duplicate/non-finite/negative/overdraft target refuses
    // without any mutation (applied set and ledger unchanged).
    FMatterResult Inject(int32 Index, FName SpeciesName, double DeltaMol, const FString& EventId, uint32 InGeneration);

    FMatterResult StepChain(double DtS, double StabilityBound, int32& OutSubsteps);
    FMatterResult StepEdges(const TArray<FIntPoint>& Edges, double DtS, double StabilityBound, int32& OutSubsteps);
    FMatterResult ZoneAverageEqualize();

private:
    FMatterResult StepInternal(const TArray<FIntPoint>& Edges, double DtS, double StabilityBound, int32& OutSubsteps);
    bool StableSubstepLimit(const TArray<FIntPoint>& Edges, double StabilityBound, double& OutLimit) const;
};
} // namespace MatterNative
