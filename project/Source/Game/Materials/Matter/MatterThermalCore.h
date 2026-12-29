// MATTER-INTERACTION-NATIVE-1: thermal control-volume kernel.
// SI: K, J, J/(kg K), W/(m K), W/K, m, m^2, s. Pure math, no UObject/Chaos.
#pragma once

#include "CoreMinimal.h"
#include "Materials/Matter/MatterTypes.h"

namespace MatterNative
{
enum class EMatterPhase : uint8
{
    Solid = 0,
    Liquid = 1,
    Gas = 2
};

inline const TCHAR* MatterNativePhaseName(EMatterPhase Phase)
{
    switch (Phase)
    {
    case EMatterPhase::Solid: return TEXT("Solid");
    case EMatterPhase::Liquid: return TEXT("Liquid");
    case EMatterPhase::Gas: return TEXT("Gas");
    default: return TEXT("Unknown");
    }
}

// Piecewise enthalpy material (RD E3 fixture model). h = 0 reference at 0 K solid.
// Table parameters are passed explicitly; no production water profile is selected here.
struct FMatterEnthalpyMaterial
{
    double CpSolid = 0.0;     // J/(kg K)
    double CpLiquid = 0.0;    // J/(kg K)
    double CpGas = 0.0;       // J/(kg K)
    double Tm = 0.0;          // K
    double Tb = 0.0;          // K
    double Lf = 0.0;          // J/kg
    double Lv = 0.0;          // J/kg

    double HMeltStart() const { return CpSolid * Tm; }
    double HMeltEnd() const { return HMeltStart() + Lf; }
    double HBoilStart() const { return HMeltEnd() + CpLiquid * (Tb - Tm); }
    double HBoilEnd() const { return HBoilStart() + Lv; }

    FMatterResult Validate() const;
};

struct FMatterPhaseState
{
    double TemperatureK = 0.0;
    EMatterPhase Phase = EMatterPhase::Solid;
    double SolidFraction = 1.0;
};

FMatterResult MatterNativeStateFromEnthalpy(const FMatterEnthalpyMaterial& Material, double HPerKg, FMatterPhaseState& OutState);
FMatterResult MatterNativeLatentMoved(const FMatterEnthalpyMaterial& Material, double H0PerKg, double H1PerKg, double& OutFusionKg, double& OutVaporKg);

// Single material control volume: owns mass + specific enthalpy, never a second T.
class FMatterPhaseCV
{
public:
    double MassKg = 0.0;
    FMatterEnthalpyMaterial Material;
    double H_J = 0.0;
    double HeatInJ = 0.0;
    double LatentFusionJ = 0.0; // cumulative |latent energy| moved across fusion plateau
    double LatentVaporJ = 0.0;  // cumulative |latent energy| moved across vaporization plateau

    FMatterResult Validate() const;
    FMatterResult State(FMatterPhaseState& OutState) const;
    FMatterResult AddHeat(double DqJ, FMatterPhaseState& OutState);
    uint64 StateHash() const;
};

// Independent 1D insulated finite-volume Crank-Nicolson slab (RD E1).
// InitialT_K holds cell-center initial temperatures, Num == N.
FMatterResult MatterNativeConduction1DCN(
    int32 N, double LengthM, double AreaM2, double RhoKgPerM3, double CpJPerKgK, double KWPerMK,
    const TArray<double>& InitialT_K, double TEndS, int32 Steps, TArray<double>& OutT_K);

double MatterNativeAnalyticCosine(double Xm, double LengthM, double TS, double AlphaM2PerS, double T0K, double AmpK);

// Conservative thermal control-volume graph: pairwise archived fluxes in J,
// explicit dt stability with deterministic substeps, fixed-node open boundary ledger,
// transactional field-source events. Not a second owner of production T: a future
// adapter commits dQ via UMaterialStateComponent::ApplyHeatEnergy.
struct FMatterThermalNode
{
    double HeatCapacityJK = 0.0;
    double TemperatureK = 300.0;
    bool bFixed = false;
};

struct FMatterThermalEdge
{
    int32 NodeA = 0;
    int32 NodeB = 0;
    double ConductanceWK = 0.0; // W/K
    uint64 StableId = 0;
};

struct FMatterThermalLedger
{
    double BoundaryEnergyJ = 0.0;   // + energy entering free nodes from fixed reservoirs
    double FieldSourceEnergyJ = 0.0; // + committed external field deposit (signed)
    int32 Substeps = 0;
    int32 EventsApplied = 0;
};

class FMatterThermalGraph
{
public:
    TArray<FMatterThermalNode> Nodes;
    TArray<FMatterThermalEdge> Edges;
    uint32 Generation = 1;
    TArray<FString> AppliedEvents;
    FMatterThermalLedger Ledger;

    FMatterResult Validate() const;
    FMatterResult Step(double DtS, double StabilityBound, int32& OutSubsteps);
    FMatterResult AddFieldSource(int32 NodeIdx, double QJ, const FString& EventId, uint32 InGeneration);
    double FreeThermalEnergyJ() const;
    uint64 StateHash() const;
};
} // namespace MatterNative
