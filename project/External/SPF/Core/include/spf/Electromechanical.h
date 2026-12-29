// SPF-EM-ELECTROMECHANICAL-COUPLING-1 typed C++17 reference/fast path.
// One lumped electrical loop coupled reversibly to one mechanical coordinate.
#pragma once

#include "spf/Electrostatics.h"

#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr int kElectroMechMaxSteps = 10000;
inline constexpr double kElectroMechDtMinS = 1.0e-9;
inline constexpr double kElectroMechDtMaxS = 0.05;
inline constexpr double kElectroMechElectricalCflMax = 0.2;
inline constexpr double kElectroMechCoordinateStepMax = 0.05;
inline constexpr double kElectroMechVMaxDefault = 1000.0;
inline constexpr double kElectroMechMinInductanceH = 1.0e-12;
inline constexpr double kElectroMechMaxAbsInductanceH = 1.0e6;
inline constexpr double kElectroMechMaxAbsResistanceOhm = 1.0e12;
inline constexpr double kElectroMechMaxAbsVoltageV = 1.0e9;
inline constexpr double kElectroMechMaxAbsFluxWb = 1.0e9;
inline constexpr double kElectroMechMaxAbsCurrentA = 1.0e9;
inline constexpr double kElectroMechMaxAbsEnergyJ = 1.0e12;
inline constexpr double kElectroMechEnergyResidualAbsTolJ = 1.0e-5;
inline constexpr double kElectroMechEnergyResidualScaleRelTol = 1.0e-6;

enum class EElectroMechCoord { Rotation, Translation };
enum class EElectroMechMode { Free, Prescribed };

struct ElectromechanicalProtocol
{
    int Steps = 1;
    double DtS = 0.0;
    double T0S = 0.0;
    EElectroMechCoord Coord = EElectroMechCoord::Rotation;
    EElectroMechMode Mode = EElectroMechMode::Free;
    double Q0 = 0.0;
    double V0 = 0.0;
    double VPrescribed = 0.0;
    double Mass = 0.0;
    double L0 = 0.0;
    double L1 = 0.0;
    double Lq = 0.0;
    double LambdaPm = 0.0;
    double KFlux = 0.0;
    double RCoil = 0.0;
    double RLoad = 0.0;
    double VApplied = 0.0;
    double FConst = 0.0;
    double Damp = 0.0;
    double QMin = -1000.0;
    double QMax = 1000.0;
    double VMax = 1000.0;
    double I0 = 0.0;
};

struct ElectromechanicalStepView
{
    int Step = 0;
    double TStartS = 0.0;
    double TEndS = 0.0;
    double IBeforeA = 0.0, IAfterA = 0.0;
    double VBefore = 0.0, VAfter = 0.0;
    double QBefore = 0.0, QAfter = 0.0;
    double WmagBeforeJ = 0.0, WmagAfterJ = 0.0;
    double KBeforeJ = 0.0, KAfterJ = 0.0;
    double DeltaWmagJ = 0.0, DeltaKJ = 0.0;
    double QCoilJ = 0.0, QLoadJ = 0.0;
    double WSourceJ = 0.0;
    double ExternalMechanicalWorkInputJ = 0.0;
    double WMechExtFreeJ = 0.0;
    double WEMMechJ = 0.0;
    double ImpulseEM = 0.0;
    double ImpulseExt = 0.0;
    double EnergyResidualJ = 0.0;
    double FluxLinkageAfterWb = 0.0;
};

struct ElectromechanicalResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    int StepsCompleted = 0;
    double TFinalS = 0.0;
    double FinalCurrentA = 0.0;
    double FinalVelocity = 0.0;
    double FinalQ = 0.0;
    double FinalFluxLinkageWb = 0.0;
    double FinalWmagJ = 0.0;
    double FinalKineticEnergyJ = 0.0;
    double DeltaWmagJ = 0.0;
    double DeltaKJ = 0.0;
    double QCoilTotalJ = 0.0;
    double QLoadTotalJ = 0.0;
    double QTotalLossJ = 0.0;
    double WSourceTotalJ = 0.0;
    double WEMMechTotalJ = 0.0;
    double WMechExtFreeTotalJ = 0.0;
    double ExternalMechanicalWorkInputJ = 0.0;
    double ExternalMechanicalWorkOutputJ = 0.0;
    double MechanicalWorkOutToLoadJ = 0.0;
    double EnergyResidualJ = 0.0;
    double MaxStepEnergyResidualJ = 0.0;
    double CompensationJ = 0.0;
    double ImpulseEMTotal = 0.0;
    double ImpulseExtTotal = 0.0;
    double GeneralizedMomentumInitial = 0.0;
    double GeneralizedMomentumFinal = 0.0;
    double GeneralizedMomentumChange = 0.0;
    double MomentumBalanceResidual = 0.0;
    double ExternalAnchoredHolderReactionImpulse = 0.0;
    double ExternalActuatorConstraintImpulse = 0.0;
    bool bLosslessElectR0 = false;
    double LMin = 0.0;
    std::vector<ElectromechanicalStepView> Steps;
};

bool SimulateElectromechanical(const ElectromechanicalProtocol& ProtocolIn,
    ElectromechanicalResult& OutResult, EmStatus& OutStatus);

bool OpenCircuitElectroMechEmf(const ElectromechanicalProtocol& Protocol, double TimeS,
    double& OutEmfV, double& OutTerminalVoltageOpenV, double& OutQ, double& OutFluxWb, EmStatus& OutStatus);
} // namespace em
} // namespace spf
