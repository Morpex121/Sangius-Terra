// SPF-EM-FINITE-MAGNET-REFERENCE-1 typed C++17 reference/fast path.
// Bounded finite uniformly prescribed permanent magnets (cylinder/cuboid),
// deterministic Gauss-Legendre surface-charge field quadrature, and fixed-M
// pair interaction energy/force/torque in conservative separated domain.
#pragma once

#include "spf/Electrostatics.h"

#include <array>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr double kFiniteMagnetMu0 = 4.0e-7 * 3.141592653589793238462643383279502884;
inline constexpr double kFiniteMagnetInv4Pi = 1.0 / (4.0 * 3.141592653589793238462643383279502884);
inline constexpr double kFiniteMagnetMinDimM = 1.0e-9;
inline constexpr double kFiniteMagnetMaxDimM = 1.0e4;
inline constexpr double kFiniteMagnetMaxAbsM = 1.0e9;
inline constexpr double kFiniteMagnetMaxAbsCoordM = 1.0e9;
inline constexpr int kFiniteMagnetMaxBodies = 16;
inline constexpr double kFiniteMagnetNearBoundaryRel = 0.02;
inline constexpr double kFiniteMagnetNearGapRel = 0.05;
inline constexpr double kFiniteMagnetRotOrthoTol = 1.0e-6;
inline constexpr double kFiniteMagnetRotDetTol = 1.0e-6;
inline constexpr double kFiniteMagnetMaxB_T = 1.0e9;
inline constexpr double kFiniteMagnetMaxEnergyJ = 1.0e12;
inline constexpr double kFiniteMagnetMaxForceN = 1.0e12;
inline constexpr double kFiniteMagnetMaxTorqueNm = 1.0e12;
inline constexpr int kFiniteMagnetFieldCuboidOrder = 16;
inline constexpr int kFiniteMagnetFieldCylRadialOrder = 16;
inline constexpr int kFiniteMagnetFieldCylAngularOrder = 32;
inline constexpr int kFiniteMagnetPairCuboidOrder = 8;
inline constexpr int kFiniteMagnetPairCylRadialOrder = 8;
inline constexpr int kFiniteMagnetPairCylAngularOrder = 16;

enum class EFiniteMagnetShape { Cylinder, Cuboid, Unsupported };
enum class EFiniteMagnetOp { Field, Pair };

struct FiniteMagnetBodyIn
{
    EFiniteMagnetShape Shape = EFiniteMagnetShape::Cylinder;
    // Cylinder uses D1=R_m, D2=L_m (D3 ignored); cuboid uses D1=Lx,D2=Ly,D3=Lz.
    double D1 = 0.0, D2 = 0.0, D3 = 0.0;
    double M_A_per_m = 0.0;
    std::array<double, 3> Center = {0.0, 0.0, 0.0};
    // Row-major 3x3 rotation; default identity if bHasRotation false.
    bool bHasRotation = false;
    std::array<double, 9> Rotation = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    bool bCutOrStateTransfer = false;
    bool bMissingField = false;
};

struct FiniteMagnetBody
{
    EFiniteMagnetShape Shape = EFiniteMagnetShape::Cylinder;
    std::array<double, 3> Dims = {0, 0, 0};
    double M = 0.0;
    std::array<double, 3> Center = {0, 0, 0};
    std::array<std::array<double, 3>, 3> R = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    double VolumeM3 = 0.0;
    double CharLengthM = 0.0;
    double BoundingRadiusM = 0.0;
    double NearBandM = 0.0;
    double MagneticMomentAm2 = 0.0;
    double PolarizationT = 0.0;
};

struct FiniteMagnetProtocol
{
    bool bCutOrStateTransfer = false;
    bool bInvalidProtocol = false;
    bool bUnsupportedOperation = false;
    int Operation = 0; // 0 field, 1 pair
    std::vector<FiniteMagnetBodyIn> Bodies;
    std::array<double, 3> Point = {0, 0, 0};
    bool bHasPoint = true;
};

struct FiniteMagnetNode
{
    double X = 0.0, Y = 0.0, Z = 0.0;
    double UnitChargeAreaWeight = 0.0;
};

struct FiniteMagnetFieldResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    std::string Operation = "field";
    std::array<double, 3> H_A_per_m = {0, 0, 0};
    std::array<double, 3> B_T = {0, 0, 0};
    std::vector<std::string> Regions;
    std::vector<double> ClearancesM;
    int BodiesCount = 0;
    int CuboidOrder = kFiniteMagnetFieldCuboidOrder;
    int CylRadialOrder = kFiniteMagnetFieldCylRadialOrder;
    int CylAngularOrder = kFiniteMagnetFieldCylAngularOrder;
};

struct FiniteMagnetPairResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    std::string Operation = "pair";
    double InteractionEnergyJ = 0.0;
    std::array<double, 3> ForceOnA_N = {0, 0, 0};
    std::array<double, 3> ForceOnB_N = {0, 0, 0};
    std::array<double, 3> TorqueOnA_Nm = {0, 0, 0};
    std::array<double, 3> TorqueOnB_Nm = {0, 0, 0};
    std::array<double, 3> TotalTorqueAboutOriginNm = {0, 0, 0};
    std::array<double, 3> ActionReactionForceResidualN = {0, 0, 0};
    std::array<double, 3> TorqueBalanceResidualNm = {0, 0, 0};
    std::array<std::array<double, 3>, 2> CentersM = {{{0, 0, 0}, {0, 0, 0}}};
    std::array<double, 2> BoundingRadiiM = {0, 0};
    double BoundingGapM = 0.0;
    std::array<int, 2> QuadratureNodes = {0, 0};
};

bool EvaluateFiniteMagnetField(const FiniteMagnetProtocol& Protocol, FiniteMagnetFieldResult& OutResult, EmStatus& OutStatus);
bool EvaluateFiniteMagnetPair(const FiniteMagnetProtocol& Protocol, FiniteMagnetPairResult& OutResult, EmStatus& OutStatus);
std::vector<FiniteMagnetNode> BuildFiniteMagnetNodes(const FiniteMagnetBody& Body, int CubOrder, int RadOrder, int AngOrder);
} // namespace em
} // namespace spf
