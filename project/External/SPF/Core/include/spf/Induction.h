// SPF-EM-INDUCTION-REFERENCE-1 typed C++17 reference/fast path.
// Lumped linear quasistatic coupled inductive loops, SPD L(t), diagonal R>=0,
// prescribed external flux linkage, implicit flux-linkage trapezoidal stepping.
#pragma once

#include "spf/Electrostatics.h"

#include <cstddef>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr int kInductionMaxCoils = 16;
inline constexpr int kInductionMaxSteps = 10000;
inline constexpr double kInductionDtMinS = 1.0e-9;
inline constexpr double kInductionDtMaxS = 1.0e6;
inline constexpr double kInductionMinInductanceH = 1.0e-12;
inline constexpr double kInductionMaxAbsInductanceH = 1.0e6;
inline constexpr double kInductionMaxAbsResistanceOhm = 1.0e12;
inline constexpr double kInductionMaxAbsVoltageV = 1.0e9;
inline constexpr double kInductionMaxAbsFluxWb = 1.0e9;
inline constexpr double kInductionMaxAbsCurrentA = 1.0e9;
inline constexpr double kInductionMaxAbsEnergyJ = 1.0e12;
inline constexpr double kInductionSymmetryTolRel = 1.0e-12;
inline constexpr double kInductionIndefiniteEigRelTol = 1.0e-12;
inline constexpr double kInductionSingularEigRelTol = 1.0e-12;
inline constexpr double kInductionNearSingularRelMin = 1.0e-10;
inline constexpr double kInductionMaxConditionNumber = 1.0e9;
inline constexpr double kInductionStepPivotRelTol = 1.0e-12;
inline constexpr double kInductionSolverResidualRelTol = 1.0e-9;
inline constexpr double kInductionEnergyResidualAbsTolJ = 1.0e-9;
inline constexpr double kInductionEnergyResidualScaleRelTol = 1.0e-9;

struct InductionMatrixInfo
{
    int N = 0;
    std::vector<double> Eigenvalues;
    double MinEigenvalue = 0.0;
    double MaxEigenvalue = 0.0;
    double ConditionNumber = 0.0;
    double SymmetryTol = 0.0;
};

bool ValidateInductanceMatrix(const std::vector<std::vector<double>>& L,
    InductionMatrixInfo& OutInfo, EmStatus& OutStatus);

enum class EInductionLambdaMode { Constant, Ramp, Sinusoid };
enum class EInductionLambdaOrigin { ExternalTimeField, PrescribedMotion };

struct InductionProtocol
{
    int Steps = 1;
    double DtS = 0.0;
    double T0S = 0.0;
    std::vector<std::vector<double>> L0;
    std::vector<std::vector<double>> DLdt;
    std::vector<double> Rdiag;
    std::vector<double> I0;
    std::vector<double> Vconst;
    std::vector<double> Lambda0;
    EInductionLambdaMode LambdaMode = EInductionLambdaMode::Constant;
    std::vector<double> LambdaRate;
    std::vector<double> LambdaAmp;
    double LambdaOmegaRadS = 0.0;
    std::vector<double> LambdaPhase;
    EInductionLambdaOrigin LambdaOrigin = EInductionLambdaOrigin::ExternalTimeField;
};

struct InductionStepView
{
    int Step = 0;
    double TStartS = 0.0;
    double TEndS = 0.0;
    std::vector<double> IBeforeA;
    std::vector<double> IAfterA;
    std::vector<double> LambdaAfterWb;
    double WmagBeforeJ = 0.0;
    double WmagAfterJ = 0.0;
    double DeltaWmagJ = 0.0;
    double QJouleJ = 0.0;
    double WPortJ = 0.0;
    double WExtFieldSourceIntoJ = 0.0;
    double WMechOutByFieldJ = 0.0;
    double ExternalMechanicalInputJ = 0.0;
    double EnergyResidualJ = 0.0;
    double SolverResidual = 0.0;
};

struct InductionResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    int StepsCompleted = 0;
    double TFinalS = 0.0;
    std::vector<double> FinalCurrentA;
    std::vector<double> FinalFluxLinkageWb;
    double FinalWmagJ = 0.0;
    double DeltaWmagJ = 0.0;
    double QJouleTotalJ = 0.0;
    double WPortSourceTotalJ = 0.0;
    double WExtFieldSourceIntoTotalJ = 0.0;
    double WMechOutByFieldTotalJ = 0.0;
    double ExternalMechanicalInputTotalJ = 0.0;
    double EnergyResidualJ = 0.0;
    double MaxStepEnergyResidualJ = 0.0;
    double MaxSolverResidual = 0.0;
    double CompensationJ = 0.0;
    bool bLosslessR0 = false;
    std::vector<InductionStepView> Steps;
    InductionMatrixInfo L0Info;
};

bool SimulateInduction(const InductionProtocol& ProtocolIn, InductionResult& OutResult, EmStatus& OutStatus);

bool OpenCircuitEmf(double DLambdaExtDt, double& OutEmfV, double& OutTerminalVoltageOpenV, EmStatus& OutStatus);

std::vector<double> SymmetricEigenvaluesJacobi(const std::vector<std::vector<double>>& A);
} // namespace em
} // namespace spf
