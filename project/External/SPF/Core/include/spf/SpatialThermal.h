// SPF-SPATIAL-THERMAL-CONDUCTION-1 Pack 5-7 Gate A C++17 typed kernel.
#pragma once

#include "spf/Electrostatics.h"

#include <limits>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr int kThermalGraphMaxCells = 100000;
inline constexpr int kThermalGraphMaxEdges = 500000;
inline constexpr int kThermalGraphMaxBcs = 100000;
inline constexpr int kThermalGraphMaxSteps = 1000;
inline constexpr int kThermalGraphMaxTotalSubsteps = 1000000;
inline constexpr double kThermalGraphSafetyFactor = 0.5;
inline constexpr double kThermalGraphLedgerAbsTolJ = 1.0e-3;
inline constexpr double kThermalGraphLedgerRelTol = 1.0e-4;

enum class EThermalGraphType { Slab1D, Orthogonal2D, Declared, Unsupported, Bad };
enum class EThermalBcType { Flux, PrescribedTemperature, Dirichlet, Bad };

struct ThermalCellSpec
{
    bool bConstantCapacity = true;
    std::string MaterialId;
    bool bHasK = false;
    double MassKg = 0.0;
    double VolumeM3 = 0.0;
    double CFixtureJPerK = 0.0;
    double T0K = 0.0;
    double TminK = 0.0;
    double TmaxK = 1.0e7;
    double K_WPerMK = 0.0;
};

struct ThermalEdgeSpec
{
    int I = 0, J = 0;
    bool bExplicitG = false;
    double G_WPerK = 0.0;
    double AreaM2 = 0.0;
    double LengthIM = 0.0, LengthJM = 0.0;
    double ContactM2KPerW = 0.0;
};

struct ThermalBcSpec
{
    EThermalBcType Type = EThermalBcType::Bad;
    int Cell = 0;
    double Value = 0.0; // flux W/m2 or temperature K
    double Extra = 0.0; // h W/m2K for prescribed_temperature
    double AreaM2 = 0.0;
};

struct ThermalGraphProtocol
{
    EThermalGraphType GraphType = EThermalGraphType::Bad;
    int Steps = 1;
    double DtS = 0.0;
    int SubstepBudget = 100000;
    long long EdgeEvalBudget = 500000000LL;
    std::vector<ThermalCellSpec> Cells;
    std::vector<ThermalEdgeSpec> Edges;
    std::vector<ThermalBcSpec> Bcs;
};

struct ThermalGraphStepView
{
    int Step = 0;
    double TStartS = 0.0, TEndS = 0.0;
    int Substeps = 0, NoopSubsteps = 0;
    double TotalInternalEnergyJ = 0.0;
    double ExternalReservoirEnergyChangeJ = 0.0;
    double EnergyResidualJ = 0.0;
};

struct ThermalGraphResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    std::string GraphType;
    int Cells = 0, Edges = 0, BoundaryConditions = 0, Steps = 0;
    double DtS = 0.0, TotalDurationS = 0.0;
    int SubstepsPerStep = 0, SubstepsTotal = 0, NoopSubsteps = 0;
    double StableDtEstimateS = std::numeric_limits<double>::infinity(), StabilitySafetyFactor = kThermalGraphSafetyFactor;
    long long EdgeCountEvaluated = 0, ThermalApiCalls = 0, CellUpdateCount = 0;
    double InitialTotalInternalEnergyJ = 0.0, TotalInternalEnergyJ = 0.0, DeltaTotalInternalEnergyJ = 0.0;
    double ExternalReservoirEnergyChangeJ = 0.0;
    double ExternalFluxIntoCellsJ = 0.0, ExternalPrescribedTemperatureIntoCellsJ = 0.0;
    double ExternalDirichletReservoirChangeJ = 0.0;
    double EdgeExchangeResidualJ = 0.0, MaxStepEnergyResidualJ = 0.0, EnergyResidualJ = 0.0;
    double CompensationJ = 0.0;
    std::vector<double> FinalTemperatureK, FinalInternalEnergyJ, FinalSolidFraction;
    std::vector<std::string> FinalPhase;
    std::vector<ThermalGraphStepView> StepsDetail;
};

bool SimulateThermalGraph(const ThermalGraphProtocol& Protocol, ThermalGraphResult& OutResult, EmStatus& OutStatus);

} // namespace em
} // namespace spf
