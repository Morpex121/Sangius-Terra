// SPF-EM-FINITE-ENERGY-STORAGE-1 Pack 4 Gate B typed C++17 numeric kernel.
// Finite discharge-only electrical energy reservoir coupled to supported
// resistive/RC/RL/RLC load from Gate A; no battery chemistry/SoC/recharge.
#pragma once

#include "spf/Electrostatics.h"

#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr double kFiniteStorageDtMinS = 1.0e-9;
inline constexpr double kFiniteStorageDtMaxS = 1.0e6;
inline constexpr int kFiniteStorageStepsMax = 10000;
inline constexpr double kFiniteStorageEnergyMaxJ = 1.0e12;
inline constexpr double kFiniteStorageECapMinJ = 1.0e-12;
inline constexpr double kFiniteStorageVMax = 1.0e9;
inline constexpr double kFiniteStorageRMaxOhm = 1.0e12;
inline constexpr double kFiniteStorageIMax = 1.0e9;
inline constexpr double kFiniteStoragePMaxW = 1.0e12;
inline constexpr double kFiniteStorageLMinH = 1.0e-12;
inline constexpr double kFiniteStorageLMaxH = 1.0e6;
inline constexpr double kFiniteStorageCMinF = 1.0e-12;
inline constexpr double kFiniteStorageCMaxF = 1.0e6;
inline constexpr double kFiniteStorageResidualAbsTolJ = 1.0e-8;
inline constexpr double kFiniteStorageResidualScaleRelTol = 1.0e-7;

enum class EFiniteTopology { Resistor, RC, RL, RLC, Unsupported, Bad };
enum class EFiniteDepletionPolicy { EventSplitResistorOnly, Rollback, Bad };

struct FiniteStorageProtocol
{
    EFiniteTopology Topology = EFiniteTopology::Bad;
    int Steps = 1;
    double DtS = 0.0;
    double ECapacityJ = 0.0;
    double EAvailableJ = 0.0;
    double VocV = 0.0;
    double RintOhm = 0.0;
    double ImaxA = 0.0;
    double PterminalMaxW = 0.0;
    double RcoilOhm = 0.0;
    double RloadOhm = 0.0;
    double LH = 0.0;
    double CF = 0.0;
    double Q0C = 0.0;
    double I0A = 0.0;
    EFiniteDepletionPolicy DepletionPolicy = EFiniteDepletionPolicy::EventSplitResistorOnly;
    bool bRecharge = false;
    bool bBatteryChemistry = false;
    bool bE2Motor = false;
    bool bExternalInput = false;
};

struct FiniteStorageStepView
{
    int Step = 0;
    double TStartS = 0.0;
    double TEndS = 0.0;
    double RequestedDurationS = 0.0;
    double ActiveDurationS = 0.0;
    bool bDepletedEventSplit = false;
    double EBeforeJ = 0.0;
    double EAfterJ = 0.0;
    double DeltaReservoirEnergyJ = 0.0;
    double WSourceOcJ = 0.0;
    double WTerminalJ = 0.0;
    double QInternalJ = 0.0;
    double QCoilJ = 0.0;
    double QLoadJ = 0.0;
    double DeltaCircuitStoredEnergyJ = 0.0;
    double ReservoirBalanceResidualJ = 0.0;
    double FullLedgerResidualJ = 0.0;
    double TerminalCurrentA = 0.0;
    double TerminalVoltageV = 0.0;
    double TerminalPowerW = 0.0;
    double QC = 0.0;
    double IA = 0.0;
};

struct FiniteStorageResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    std::string Topology;
    int Steps = 0;
    double DtS = 0.0;
    double TotalDurationS = 0.0;
    double ECapacityJ = 0.0;
    double InitialReservoirEnergyJ = 0.0;
    double FinalReservoirEnergyJ = 0.0;
    double DeltaReservoirEnergyJ = 0.0;
    double VocV = 0.0;
    double RintOhm = 0.0;
    double RcoilOhm = 0.0;
    double RloadOhm = 0.0;
    double RtotalOhm = 0.0;
    double LH = 0.0;
    double CF = 0.0;
    double FinalQC = 0.0;
    double FinalIA = 0.0;
    double InitialCircuitStoredEnergyJ = 0.0;
    double FinalCircuitStoredEnergyJ = 0.0;
    double DeltaCircuitStoredEnergyJ = 0.0;
    double FinalTerminalCurrentA = 0.0;
    double FinalTerminalVoltageV = 0.0;
    double FinalTerminalPowerW = 0.0;
    double WSourceOcTotalJ = 0.0;
    double WTerminalTotalJ = 0.0;
    double QInternalTotalJ = 0.0;
    double QCoilTotalJ = 0.0;
    double QLoadTotalJ = 0.0;
    double QCircuitResistiveTotalJ = 0.0;
    double ReservoirBalanceResidualJ = 0.0;
    double FullLedgerResidualJ = 0.0;
    double SourceWorkResidualJ = 0.0;
    double CircuitTerminalResidualJ = 0.0;
    double MaxStepLedgerResidualJ = 0.0;
    double CompensationJ = 0.0;
    bool bDepletedEventSplit = false;
    bool bHasDepletedAtTime = false;
    double DepletedAtTimeS = 0.0;
    double ActiveDurationTotalS = 0.0;
    double RequestedDurationTotalS = 0.0;
    bool bHasAdmissibleInterval = false;
    double AdmissibleIntervalS = 0.0;
    std::vector<FiniteStorageStepView> StepsDetail;
};

bool SimulateFiniteStorage(const FiniteStorageProtocol& Protocol, FiniteStorageResult& OutResult, EmStatus& OutStatus);

} // namespace em
} // namespace spf
