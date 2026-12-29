// SPF-MAGNETOSTATIC-REFERENCE-1 typed C++17 reference/fast path.
// Scope: prescribed point dipoles (far-field ideal dipole), closed finite polyline
// current loops via analytic segment Biot-Savart, weak linear induced dipole in
// prescribed external field, linear inductance convention. No magnetic monopoles,
// finite-magnet near field, nonlinear/hysteresis material model, or mutual induced solve.
#pragma once

#include "spf/Electrostatics.h"

#include <cstddef>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr double kMu0HPerM = 4.0 * kPi * 1.0e-7;
inline constexpr double kFarFieldFactorDefault = 5.0;
inline constexpr double kWireRadiusDefaultM = 1.0e-6;
inline constexpr double kMaxAbsChiWeakLinear = 0.1;
inline constexpr std::size_t kDefaultMaxDipoles = 512;
inline constexpr std::size_t kDefaultMaxLoopSegments = 4096;

struct Mat3
{
    double M[3][3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
};

Mat3 IdentityMat3();
Mat3 Multiply(const Mat3& A, const Mat3& B);
Vec3 Apply(const Mat3& R, const Vec3& V);
Mat3 Transpose(const Mat3& R);
bool ValidateRotation(const Mat3& R, EmStatus& OutStatus);

struct MagneticDipole
{
    std::string Id;
    Vec3 MomentBodyAm2;
    Vec3 PositionM;
    Mat3 Orientation;
    double CharacteristicSizeM = 0.0; // 0 means ideal point dipole (far-field validity governed by near_field_radius_m)
};

Vec3 DipoleWorldMoment(const MagneticDipole& Dipole);

bool ValidateDipole(const MagneticDipole& Dipole, double NearFieldRadiusM, EmStatus& OutStatus);
bool ValidateDipoles(const std::vector<MagneticDipole>& Dipoles, double NearFieldRadiusM,
    std::size_t MaxDipoles, EmStatus& OutStatus);

bool DipoleFieldAt(const std::vector<MagneticDipole>& Dipoles, const Vec3& QueryM,
    double NearFieldRadiusM, double FarFieldFactor, Vec3& OutFieldT, EmStatus& OutStatus);
bool DipoleFieldAndGradientFromMoment(const Vec3& MomentAm2, const Vec3& Rvec,
    double NearFieldRadiusM, double CharacteristicSizeM, double FarFieldFactor,
    Vec3& OutFieldT, Mat3& OutGradientTPerM, EmStatus& OutStatus);

bool DipolePairEnergyForces(const std::vector<MagneticDipole>& Dipoles,
    double NearFieldRadiusM, double FarFieldFactor,
    double& OutEnergyJ, std::vector<Vec3>& OutForcesN,
    std::vector<Vec3>& OutIntrinsicTorquesNm, Vec3& OutOrbitalTorqueNm,
    Vec3& OutTotalTorqueAboutOriginNm, Vec3& OutTotalForceN, EmStatus& OutStatus);

bool UniformFieldTorqueEnergy(const Vec3& MomentWorldAm2, const Vec3& FieldT,
    Vec3& OutTorqueNm, double& OutEnergyJ);

struct MagneticLoop
{
    std::string Id;
    double CurrentA = 0.0;
    std::vector<Vec3> VerticesM; // cyclic polyline, implicit closing edge; repeated last==first normalized
};

bool ValidateLoop(const MagneticLoop& Loop, double WireRadiusM, std::size_t MaxSegments,
    EmStatus& OutStatus);
bool LoopFieldAt(const std::vector<MagneticLoop>& Loops, const Vec3& QueryM,
    double WireRadiusM, std::size_t MaxSegments, Vec3& OutFieldT, EmStatus& OutStatus);
bool LoopMagneticMoment(const MagneticLoop& Loop, Vec3& OutMomentAm2, EmStatus& OutStatus);

bool InducedDipoleInSourceField(double AlphaM3, const MagneticDipole& Source,
    const Vec3& QueryM, double NearFieldRadiusM, double FarFieldFactor, double MaxAbsHAm,
    Vec3& OutInducedMomentAm2, double& OutEnergyJ, Vec3& OutForceN, EmStatus& OutStatus);

struct InductanceConventionResult
{
    double L_H = 0.0;
    double CurrentA = 0.0;
    double FluxLinkageWb = 0.0;
    double FieldEnergyJ = 0.0;
    double CoenergyJ = 0.0;
    double ForceHeldCurrentN = 0.0;
    double ForceHeldFluxN = 0.0;
    double SuppliedElectricalPerDxHeldCurrentJPerM = 0.0;
    double SuppliedElectricalPerDxHeldFluxJPerM = 0.0;
    double FieldEnergyChangePerDxHeldCurrentJPerM = 0.0;
    double FieldEnergyChangePerDxHeldFluxJPerM = 0.0;
    double MechanicalWorkPerDxHeldCurrentJPerM = 0.0;
    double MechanicalWorkPerDxHeldFluxJPerM = 0.0;
    bool bHeldCurrentBalance = false;
    bool bHeldFluxBalance = false;
};

bool InductanceConvention(double L_H, double CurrentA, double DLDx_HPerM,
    InductanceConventionResult& Out, EmStatus& OutStatus);
} // namespace em
} // namespace spf
