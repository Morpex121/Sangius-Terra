// SPF-DC-CIRCUIT-ELECTROTHERMAL-1 typed C++17 DC lumped circuit reference/fast path.
// Passive linear resistors + ideal DC voltage/current sources, dense MNA solve,
// deterministic per-component reference nodes, typed atomic refusals.
#pragma once

#include "spf/Electrostatics.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr double kCircuitSingularPivotRelTol = 1.0e-12;
inline constexpr double kCircuitRhsConsistencyTol = 1.0e-9;
inline constexpr double kCircuitKclResidualAbsTolA = 1.0e-9;
inline constexpr double kCircuitKvlResidualAbsTolV = 1.0e-9;
inline constexpr double kCircuitPowerBalanceRelTol = 1.0e-9;
inline constexpr double kCircuitPowerBalanceAbsTolW = 1.0e-12;
inline constexpr std::size_t kCircuitMaxNodes = 512;
inline constexpr std::size_t kCircuitMaxElements = 1024;
inline constexpr double kCircuitResistanceMinOhm = 1.0e-12;
inline constexpr double kCircuitResistanceMaxOhm = 1.0e12;

enum class ECircuitElementType
{
    Resistor,
    VoltageSource,
    CurrentSource
};

struct CircuitElement
{
    std::string Id;
    ECircuitElementType Type = ECircuitElementType::Resistor;
    std::string NodeA;
    std::string NodeB;
    double Value = 0.0; // resistance ohm, voltage V (Va-Vb), or current A injected at NodeA/withdrawn NodeB
};

struct Circuit
{
    int Revision = 1;
    std::vector<std::string> Nodes;
    std::vector<CircuitElement> Elements;
    std::vector<std::string> GroundNodes; // empty => auto lexicographically smallest per component
};

struct CircuitSolution
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    int Revision = 0;
    std::map<std::string, double> NodeVoltagesV;
    std::map<std::string, double> ResistorCurrentsA;
    std::map<std::string, double> ResistorPowersW;
    std::map<std::string, double> VoltageSourceCurrentsA;
    std::map<std::string, double> VoltageSourcePowersW;
    std::map<std::string, double> CurrentSourceCurrentsA;
    std::map<std::string, double> CurrentSourcePowersW;
    double LoadDissipationW = 0.0;
    double SourcePowerTotalDeliveredW = 0.0;
    double PowerBalanceResidualW = 0.0;
    double MaxKclResidualA = 0.0;
    double MaxKvlResidualV = 0.0;
    double SolverResidualMax = 0.0;
    int Rank = 0;
    int UnknownCount = 0;
    std::vector<std::string> GroundNodesUsed;
};

bool ConductorResistance(double ResistivityOhmM, double LengthM, double AreaM2,
    double& OutResistanceOhm, EmStatus& OutStatus);

bool LinearResistanceAtTemperature(double RhoRefOhmM, double LengthM, double AreaM2,
    double AlphaPerK, double TRefK, double TemperatureK, double ValidMinK, double ValidMaxK,
    double& OutResistanceOhm, EmStatus& OutStatus);

bool SolveDcCircuit(const Circuit& CircuitIn, CircuitSolution& OutSolution, EmStatus& OutStatus);
} // namespace em
} // namespace spf
