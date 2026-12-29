// SPF-EM-EDDY-CURRENT-1 typed C++17 reference/fast path.
// Single lumped magnetoquasistatic shorted passive loop with exact exponential
// piecewise-constant-EMF stepping, explicit external flux/motion excitation,
// Joule heating separation, and energy/impulse ledger.  No spatial eddy solver.
#pragma once

#include "spf/Electrostatics.h"

#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr int kEddyMaxSteps = 10000;
inline constexpr double kEddyDtMinS = 1.0e-9;
inline constexpr double kEddyDtMaxS = 0.05;
inline constexpr double kEddyMinInductanceH = 1.0e-12;
inline constexpr double kEddyMaxAbsInductanceH = 1.0e6;
inline constexpr double kEddyMaxAbsResistanceOhm = 1.0e12;
inline constexpr double kEddyMaxAbsFluxWb = 1.0e9;
inline constexpr double kEddyMaxAbsCurrentA = 1.0e9;
inline constexpr double kEddyMaxAbsEnergyJ = 1.0e12;
inline constexpr double kEddyMaxAbsOmegaRadS = 1.0e9;
inline constexpr double kEddyCoordinateStepMax = 0.05;
inline constexpr double kEddyVMaxDefault = 1000.0;
inline constexpr double kEddySinusoidOmegaDtMax = 0.5;
inline constexpr double kEddyEnergyResidualAbsTolJ = 1.0e-5;
inline constexpr double kEddyEnergyResidualScaleRelTol = 1.0e-6;

enum class EEddyMode { TimeFlux, PrescribedMotion };
enum class EEddyFluxMode { Constant, Ramp, Sinusoid };
enum class EEddyMotionKind { Translation, Rotation };

struct EddyProtocol
{
    bool bUnsupportedSpatial = false;
    int Steps = 1;
    EEddyMode Mode = EEddyMode::TimeFlux;
    EEddyFluxMode FluxMode = EEddyFluxMode::Constant;
    EEddyMotionKind MotionKind = EEddyMotionKind::Translation;
    double DtS = 0.0;
    double T0S = 0.0;
    double LH = 0.0;
    double RCoilOhm = 0.0;
    double RLoadOhm = 0.0;
    double I0 = 0.0;
    double Lambda0Wb = 0.0;
    double LambdaRateWbPerS = 0.0;
    double LambdaAmpWb = 0.0;
    double LambdaOmegaRadS = 0.0;
    double LambdaPhaseRad = 0.0;
    double Q0 = 0.0;
    double VPrescribed = 0.0;
    double QMin = -1000.0;
    double QMax = 1000.0;
    double VMax = 1000.0;
    double KFluxWbPerUnit = 0.0;
    double LambdaPmWb = 0.0;
};

struct EddyStepView
{
    int Step = 0;
    double TStartS = 0.0;
    double TEndS = 0.0;
    double EmfUsedV = 0.0;
    double AverageCurrentA = 0.0;
    double IBeforeA = 0.0;
    double IAfterA = 0.0;
    double LambdaExtBeforeWb = 0.0;
    double LambdaExtAfterWb = 0.0;
    double QBefore = 0.0;
    double QAfter = 0.0;
    double WmagBeforeJ = 0.0;
    double WmagAfterJ = 0.0;
    double DeltaWmagJ = 0.0;
    double QCoilJ = 0.0;
    double QLoadJ = 0.0;
    double QTotalJ = 0.0;
    double WSourceJ = 0.0;
    double ExternalMechanicalWorkInputJ = 0.0;
    double ExternalMechanicalWorkOutputJ = 0.0;
    double ForceEm = 0.0;
    double ImpulseEm = 0.0;
    double EnergyResidualJ = 0.0;
    double FluxLinkageTotalWb = 0.0;
    double XOverTau = 0.0;
    bool bActiveEvent = false;
};

struct EddyResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    int StepsCompleted = 0;
    double TFinalS = 0.0;
    double FinalCurrentA = 0.0;
    double FinalQ = 0.0;
    double FinalVelocity = 0.0;
    double FinalLambdaExtWb = 0.0;
    double FinalFluxLinkageTotalWb = 0.0;
    double FinalWmagJ = 0.0;
    double DeltaWmagJ = 0.0;
    double QCoilTotalJ = 0.0;
    double QLoadTotalJ = 0.0;
    double QTotalLossJ = 0.0;
    double WSourceTotalJ = 0.0;
    double WFieldSourceTotalJ = 0.0;
    double ExternalMechanicalWorkInputJ = 0.0;
    double ExternalMechanicalWorkOutputJ = 0.0;
    double WMechOutByFieldTotalJ = 0.0;
    double EnergyResidualJ = 0.0;
    double MaxStepEnergyResidualJ = 0.0;
    double CompensationJ = 0.0;
    double ImpulseEmTotal = 0.0;
    double ExternalActuatorConstraintImpulse = 0.0;
    double AnchoredFieldHolderReactionImpulse = 0.0;
    bool bLosslessR0 = false;
    bool bQCoilExactZeroR0 = false;
    bool bQLoadExactZeroR0 = false;
    bool bClosedIsolatedSystem = false;
    bool bClosedIsolatedAngularMomentumClaimed = false;
    int ActiveSteps = 0;
    int IdleSteps = 0;
    std::vector<EddyStepView> Steps;
};

struct EddyExactStep
{
    double IAfterA = 0.0;
    double AverageIA = 0.0;
    double IntegralIDtAs = 0.0;
    double QTotalJ = 0.0;
    double XOverTau = 0.0;
    double Phi = 1.0;
    double CAvg = 0.5;
};

bool EddyExactConstantEmfStep(double L, double RTotal, double I0, double E, double Dt,
    EddyExactStep& OutStep, EmStatus& OutStatus);

bool SimulateEddyCurrent(const EddyProtocol& ProtocolIn, EddyResult& OutResult, EmStatus& OutStatus);
} // namespace em
} // namespace spf
