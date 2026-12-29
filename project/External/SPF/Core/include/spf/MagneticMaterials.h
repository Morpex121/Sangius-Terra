// SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1 typed C++17 reference/fast path.
// Bounded scalar/collinear reversible linear/tanh and passive play-stop
// hysteresis with explicit N demag, volume, energy/dissipation ledger.
#pragma once

#include "spf/Electrostatics.h"

#include <array>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr double kMagMatMu0 = 4.0e-7 * 3.141592653589793238462643383279502884;
inline constexpr int kMagMatMaxPlayElements = 32;
inline constexpr int kMagMatMaxHistoryKnots = 10000;
inline constexpr double kMagMatMaxAbsH = 1.0e9;
inline constexpr double kMagMatMaxAbsM = 1.0e9;
inline constexpr double kMagMatMaxAbsB = 1.0e9;
inline constexpr double kMagMatMaxAbsEnergyJ = 1.0e12;
inline constexpr double kMagMatMaxVolumeM3 = 1.0e12;
inline constexpr double kMagMatMaxChi = 1.0e6;
inline constexpr double kMagMatMaxWeight = 1.0e6;
inline constexpr double kMagMatSolverTolRel = 1.0e-12;
inline constexpr int kMagMatSolverMaxIter = 120;
inline constexpr double kMagMatEnergyResidualAbsTolJ = 1.0e-8;
inline constexpr double kMagMatEnergyResidualScaleRelTol = 1.0e-6;

enum class EMagMaterialModel { Linear, Tanh, Play, Bad };
enum class EMagMaterialOp { RevPoint, RevHistory, HystHistory, Cut, Catalog, TempDependence, Couple, Bad };

struct MagMaterialProtocol
{
    EMagMaterialOp Operation = EMagMaterialOp::RevPoint;
    EMagMaterialModel Model = EMagMaterialModel::Linear;
    double NDemag = 0.0;
    double VolumeM3 = 0.0;
    double TemperatureK = 0.0;
    double TempMinK = 0.0;
    double TempMaxK = 0.0;
    double Chi = 0.0;
    double Ms = 0.0;
    double Hs = 0.0;
    std::vector<double> Weights;
    std::vector<double> Thresholds;
    std::vector<double> History;
};

struct MagMaterialStepView
{
    int Step = 0;
    double HApplied = 0.0, HInt = 0.0, M = 0.0, B = 0.0;
    double MomentAm2 = 0.0, PolarizationT = 0.0, HDemag = 0.0;
    double MaterialEnergyJ = 0.0, DemagEnergyJ = 0.0, TotalStoredEnergyJ = 0.0, CoenergyJ = 0.0;
    double DeltaMaterialEnergyJ = 0.0, DeltaDemagEnergyJ = 0.0, DeltaTotalStoredJ = 0.0;
    double WSourceJ = 0.0, QDissJ = 0.0, EnergyResidualJ = 0.0, IntegralHintDBJ = 0.0;
    double MaxPlayDelta = 0.0, SolverResidual = 0.0, DMdHint = 0.0, DiffRelPerm = 0.0;
    std::vector<double> PlayStatesAfter;
    int SolverIterations = 0;
};

struct MagMaterialResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    std::string Operation;
    std::string Model;
    double NDemag = 0.0, VolumeM3 = 0.0, TemperatureK = 0.0;
    double FinalHApplied = 0.0, FinalHInt = 0.0, FinalM = 0.0, FinalB = 0.0;
    double FinalMomentAm2 = 0.0, FinalPolarizationT = 0.0, FinalHDemag = 0.0;
    double FinalMaterialEnergyJ = 0.0, FinalDemagEnergyJ = 0.0, FinalTotalStoredEnergyJ = 0.0, FinalCoenergyJ = 0.0;
    double DeltaMaterialEnergyJ = 0.0, DeltaDemagEnergyJ = 0.0, DeltaTotalStoredEnergyJ = 0.0;
    double WSourceTotalJ = 0.0, QDissTotalJ = 0.0, EnergyResidualJ = 0.0, MaxStepEnergyResidualJ = 0.0;
    double MaxSolverResidual = 0.0, CompensationJ = 0.0, HysteresisLoss = 0.0;
    int MaxSolverIterations = 0;
    std::vector<double> InitialPlayStates;
    std::vector<double> FinalPlayStates;
    std::vector<MagMaterialStepView> Steps;
};

bool SimulateMagneticMaterial(const MagMaterialProtocol& Protocol, MagMaterialResult& OutResult, EmStatus& OutStatus);
} // namespace em
} // namespace spf
