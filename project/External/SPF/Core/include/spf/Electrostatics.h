// SPF-ELECTROSTATIC-REFERENCE-1 typed C++17 reference/fast path.
// Scope: stationary point charges in vacuum or homogeneous linear isotropic dielectric.
// No self-force/self-energy; near-field/singularity explicitly refused.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
struct Vec3
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

Vec3 Add(const Vec3& A, const Vec3& B);
Vec3 Sub(const Vec3& A, const Vec3& B);
Vec3 Scale(const Vec3& A, double S);
double Dot(const Vec3& A, const Vec3& B);
Vec3 Cross(const Vec3& A, const Vec3& B);
double Norm(const Vec3& A);
bool IsFiniteVec(const Vec3& A);
bool IsFiniteNumber(double V);

struct EmStatus
{
    bool bOk = false;
    std::string Code = "OK";
    std::string Message;
};

struct PointCharge
{
    std::string Id;
    double ChargeC = 0.0;
    Vec3 PositionM;
};

inline constexpr double kEpsilon0FPerM = 8.8541878128e-12;
inline constexpr double kPi = 3.141592653589793238462643383279502884;
inline constexpr double kDefaultNearFieldRadiusM = 1.0e-6;
inline constexpr std::size_t kDefaultMaxSources = 2048;

double CoulombConstant(double RelativePermittivity);
bool ValidateCharges(const std::vector<PointCharge>& Charges, double NearFieldRadiusM,
    std::size_t MaxSources, EmStatus& OutStatus);
bool ValidateQueryPoint(const std::vector<PointCharge>& Charges, double NearFieldRadiusM,
    double RelativePermittivity, const Vec3& QueryM, EmStatus& OutStatus);
bool PotentialAt(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, const Vec3& QueryM, double& OutPotentialV, EmStatus& OutStatus);
bool ElectricFieldAt(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, const Vec3& QueryM, Vec3& OutFieldVPerM, EmStatus& OutStatus);
bool ForceOnCharge(const std::vector<PointCharge>& Charges, std::size_t TargetIndex,
    double RelativePermittivity, double NearFieldRadiusM, Vec3& OutForceN, EmStatus& OutStatus);
bool NetForceAll(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, std::vector<Vec3>& OutForcesN, EmStatus& OutStatus);
bool PairEnergyAll(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, double& OutEnergyJ, EmStatus& OutStatus);
bool WorkByFieldOnTestCharge(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, double TestChargeC, const Vec3& StartM, const Vec3& EndM,
    double& OutWorkByFieldJ, double& OutWorkByExternalAgentJ, EmStatus& OutStatus);
} // namespace em
} // namespace spf
