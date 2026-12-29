// SPF-EM-RLC-DYNAMICS-REFERENCE-1 typed C++17 numeric kernel.
// Bounded single-source lumped series RC/RL/RLC transients: prescribed
// piecewise-constant voltage source with exact event splits, analytic RC/RL
// segments, exact 2x2 matrix-transition RLC stepping, independent source-work
// and Joule-heat integrals, zero-loss R=0 branch, typed atomic refusals.
#pragma once

#include "spf/Electrostatics.h"

#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr double kRlcDtMinS = 1.0e-9;
inline constexpr double kRlcDtMaxS = 1.0e6;
inline constexpr int kRlcStepsMax = 10000;
inline constexpr int kRlcEventsMax = 1000;
inline constexpr double kRlcRMaxOhm = 1.0e12;
inline constexpr double kRlcLMinH = 1.0e-12;
inline constexpr double kRlcLMaxH = 1.0e6;
inline constexpr double kRlcCMinF = 1.0e-12;
inline constexpr double kRlcCMaxF = 1.0e6;
inline constexpr double kRlcVMax = 1.0e9;
inline constexpr double kRlcQMax = 1.0e6;
inline constexpr double kRlcIMax = 1.0e9;
inline constexpr double kRlcEnergyMaxJ = 1.0e12;
inline constexpr int kRlcExpmTerms = 32;
inline constexpr int kRlcExpmMaxSquarings = 80;
inline constexpr double kRlcResidualAbsTolJ = 1.0e-8;
inline constexpr double kRlcResidualScaleRelTol = 1.0e-7;

enum class ERlcTopology { RC, RL, RLC, Unsupported, Bad };

struct RlcEvent
{
    double TimeS = 0.0;
    double VoltageV = 0.0;
};

struct RlcProtocol
{
    ERlcTopology Topology = ERlcTopology::Bad;
    int Steps = 1;
    double DtS = 0.0;
    double RCoilOhm = 0.0;
    double RLoadOhm = 0.0;
    double LH = 0.0;
    double CF = 0.0;
    double Q0C = 0.0;
    double I0A = 0.0;
    double VoltageInitialV = 0.0;
    std::vector<RlcEvent> Events;
    bool bTopologyEvent = false;
};

struct RlcStepView
{
    int Step = 0;
    double TStartS = 0.0;
    double TEndS = 0.0;
    double WSourceJ = 0.0;
    double QTotalJ = 0.0;
    double QCoilJ = 0.0;
    double QLoadJ = 0.0;
    double StoredEnergyBeforeJ = 0.0;
    double StoredEnergyAfterJ = 0.0;
    double DeltaStoredEnergyJ = 0.0;
    double EnergyResidualJ = 0.0;
    double QEndC = 0.0;
    double IEndA = 0.0;
    double VCEndV = 0.0;
    double FluxLinkageEndWb = 0.0;
};

struct RlcResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    std::string Topology;
    int Steps = 0;
    double DtS = 0.0;
    double TotalDurationS = 0.0;
    double RCoilOhm = 0.0;
    double RLoadOhm = 0.0;
    double RTotalOhm = 0.0;
    double LH = 0.0;
    double CF = 0.0;
    double FinalSourceVoltageV = 0.0;
    double FinalQC = 0.0;
    double FinalIA = 0.0;
    double FinalVCV = 0.0;
    double FinalFluxLinkageWb = 0.0;
    double FinalStoredEnergyJ = 0.0;
    double InitialStoredEnergyJ = 0.0;
    double DeltaStoredEnergyJ = 0.0;
    double WSourceTotalJ = 0.0;
    double QTotalJ = 0.0;
    double QCoilTotalJ = 0.0;
    double QLoadTotalJ = 0.0;
    double EnergyResidualJ = 0.0;
    double MaxStepEnergyResidualJ = 0.0;
    double CompensationJ = 0.0;
    double MaxAbsCurrentA = 0.0;
    int Substeps = 0;
    int StateTransitionCalls = 0;
    std::vector<RlcStepView> StepsDetail;
};

bool SimulateRlc(const RlcProtocol& Protocol, RlcResult& OutResult, EmStatus& OutStatus);

} // namespace em
} // namespace spf
