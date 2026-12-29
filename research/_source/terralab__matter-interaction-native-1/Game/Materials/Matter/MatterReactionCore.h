// MATTER-INTERACTION-NATIVE-1: local species/element DTO, stoichiometric reaction
// ledger and GAMEPLAY_ABSTRACT fire/heat cascade. No central production tables changed.
#pragma once

#include "CoreMinimal.h"
#include "Materials/Matter/MatterTypes.h"

namespace MatterNative
{
struct FMatterElementCount
{
    FName Element;
    int32 Count = 0;
};

struct FMatterSpeciesDef
{
    FName Name;
    TArray<FMatterElementCount> Atoms;
    double MolarMassKgPerMol = 0.0;
    double MolarCpJPerMolK = 0.0;
};

// Local fixture data only: CH4, O2, CO2, H2O, N2. Elements C/H/O/N, CL-03 derived
// molar masses, RD E4/E5 fixture constant-pressure molar cp. Not a production schema.
class FMatterChemistryData
{
public:
    TArray<FName> SpeciesOrder;
    TArray<FName> Elements;
    TArray<FMatterSpeciesDef> SpeciesDefs;
    double QMethanePerMolJ = 802300.0;

    const FMatterSpeciesDef* FindSpecies(FName Name) const;
    const FMatterSpeciesDef* FindSpeciesByIndex(int32 Index) const;
    int32 SpeciesIndex(FName Name) const;
    TArray<FMatterNamedAmount> ElementTotals(const TArray<FMatterNamedAmount>& Moles) const;
    double MassKg(const TArray<FMatterNamedAmount>& Moles) const;
    double HeatCapacityJK(const TArray<FMatterNamedAmount>& Moles) const;
};

FMatterChemistryData MatterNativeMakeMethaneChemistryData();

class FMatterReactionReactor
{
public:
    FMatterChemistryData Chemistry;
    TArray<FMatterNamedAmount> Moles;
    uint32 Generation = 1;
    TArray<FString> AppliedEvents;
    double HeatTotalJ = 0.0;
    double TotalExtentMol = 0.0;
    EMatterMutantMode Mutant = EMatterMutantMode::None;

    FMatterResult Init(const TArray<FMatterNamedAmount>& InitialMoles);
    FMatterResult Validate() const;
    uint64 StateHash() const;
    FMatterResult ApplyMethane(double MaxExtent, const FString& EventId, uint32 InGeneration, double& OutExtent);
    FMatterResult AddHeatDirect(double QJ, const FString& EventId, uint32 InGeneration);
};

struct FMatterGasCell
{
    double VolumeM3 = 0.001;
    TArray<FMatterNamedAmount> Moles;
    double U_J = 0.0;
    double TemperatureK = 300.0;
};

struct FMatterFireCascadeResult
{
    TArray<FMatterNamedAmount> ElementsRel; // C, H, O relative residuals
    double MassRel = 0.0;
    double EnergyRel = 0.0;
    TArray<double> FinalFuelConsumed;
    TArray<double> FinalTemperatureK;
    double TotalEnergyJ = 0.0;
};

class FMatterFireCascade
{
public:
    FMatterChemistryData Chemistry;
    TArray<FMatterGasCell> Cells;
    double EdgeG_W_K = 10.0;
    double DtS = 0.02;
    double TIgnK = 600.0;
    double RateCapPerS = 5.0;
    double FuelReferenceMol = 0.15;
    EMatterMutantMode Mutant = EMatterMutantMode::None;
    TArray<FMatterNamedAmount> InitialElements;
    double InitialMassKg = 0.0;
    double InitialTotalEnergyJ = 0.0;

    FMatterResult Init(const FMatterChemistryData& InChemistry, const TArray<FMatterGasCell>& InCells,
        double InEdgeG_W_K, double InDtS, double InTIgnK, double InRateCapPerS);
    FMatterResult Validate() const;
    double CellHeatCapacityJK(const FMatterGasCell& Cell) const;
    double CellChemicalEnergyJ(const FMatterGasCell& Cell) const;
    double CellTotalEnergyJ(const FMatterGasCell& Cell) const;
    void RecomputeCellTemperature(FMatterGasCell& Cell) const;
    FMatterResult Step();
    FMatterResult Run(int32 Steps, FMatterFireCascadeResult& OutResult);
};

// RD E5 fixture builder: 12 cells, V=0.001 m^3, CH4=0.15, N2=5, CO2/H2O=0,
// O2=O2Mol, T0=300 K (cell 0 = 900 K when bHot), G=10 W/K, dt=0.02 s,
// ignition 600 K, rate cap 5 s^-1. GAMEPLAY_ABSTRACT only.
void MatterNativeMakeMethaneCascade(double O2Mol, bool bHot, FMatterFireCascade& OutCascade);
} // namespace MatterNative
