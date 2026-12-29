#include "spf/Electrostatics.h"

#include <cmath>
#include <set>

namespace spf
{
namespace em
{
namespace
{
bool Refuse(EmStatus& OutStatus, const char* Code, const std::string& Message)
{
    OutStatus.bOk = false;
    OutStatus.Code = Code;
    OutStatus.Message = Message;
    return false;
}

bool Ok(EmStatus& OutStatus)
{
    OutStatus.bOk = true;
    OutStatus.Code = "OK";
    OutStatus.Message.clear();
    return true;
}

bool ValidateEpsilon(double RelativePermittivity, EmStatus& OutStatus)
{
    if (!IsFiniteNumber(RelativePermittivity) || RelativePermittivity <= 0.0)
        return Refuse(OutStatus, "REFUSED_INVALID_EPSILON_R", "relative permittivity must be finite and > 0");
    return true;
}

bool ValidateRadius(double NearFieldRadiusM, EmStatus& OutStatus)
{
    if (!IsFiniteNumber(NearFieldRadiusM) || NearFieldRadiusM < 1.0e-12)
        return Refuse(OutStatus, "REFUSED_INVALID_NEAR_FIELD_RADIUS", "near_field_radius_m must be finite and >= 1e-12");
    return true;
}
} // namespace

Vec3 Add(const Vec3& A, const Vec3& B) { return Vec3{A.X + B.X, A.Y + B.Y, A.Z + B.Z}; }
Vec3 Sub(const Vec3& A, const Vec3& B) { return Vec3{A.X - B.X, A.Y - B.Y, A.Z - B.Z}; }
Vec3 Scale(const Vec3& A, double S) { return Vec3{A.X * S, A.Y * S, A.Z * S}; }
double Dot(const Vec3& A, const Vec3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
Vec3 Cross(const Vec3& A, const Vec3& B)
{
    return Vec3{A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
}
double Norm(const Vec3& A) { return std::sqrt(Dot(A, A)); }
bool IsFiniteNumber(double V) { return std::isfinite(V); }
bool IsFiniteVec(const Vec3& A) { return IsFiniteNumber(A.X) && IsFiniteNumber(A.Y) && IsFiniteNumber(A.Z); }

double CoulombConstant(double RelativePermittivity)
{
    return 1.0 / (4.0 * kPi * kEpsilon0FPerM * RelativePermittivity);
}

bool ValidateCharges(const std::vector<PointCharge>& Charges, double NearFieldRadiusM,
    std::size_t MaxSources, EmStatus& OutStatus)
{
    if (!ValidateRadius(NearFieldRadiusM, OutStatus)) return false;
    if (Charges.size() > MaxSources)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "source count exceeds max_sources");
    std::set<std::string> Ids;
    for (const PointCharge& C : Charges)
    {
        if (C.Id.empty() || !Ids.insert(C.Id).second)
            return Refuse(OutStatus, "REFUSED_INVALID_SOURCE_ID", "source IDs must be nonempty and unique");
        if (!IsFiniteNumber(C.ChargeC) || !IsFiniteVec(C.PositionM))
            return Refuse(OutStatus, "REFUSED_NONFINITE", "charge and position must be finite");
    }
    for (std::size_t I = 0; I < Charges.size(); ++I)
    {
        for (std::size_t J = I + 1; J < Charges.size(); ++J)
        {
            if (Norm(Sub(Charges[I].PositionM, Charges[J].PositionM)) <= NearFieldRadiusM)
                return Refuse(OutStatus, "REFUSED_NEAR_FIELD_OR_COINCIDENT",
                    "source-source separation is within near_field_radius_m");
        }
    }
    return true;
}

bool ValidateQueryPoint(const std::vector<PointCharge>& Charges, double NearFieldRadiusM,
    double RelativePermittivity, const Vec3& QueryM, EmStatus& OutStatus)
{
    if (!ValidateEpsilon(RelativePermittivity, OutStatus)) return false;
    if (!ValidateRadius(NearFieldRadiusM, OutStatus)) return false;
    if (!IsFiniteVec(QueryM)) return Refuse(OutStatus, "REFUSED_NONFINITE", "query point must be finite");
    for (const PointCharge& C : Charges)
    {
        if (Norm(Sub(QueryM, C.PositionM)) <= NearFieldRadiusM)
            return Refuse(OutStatus, "REFUSED_NEAR_FIELD_OR_COINCIDENT",
                "query point is within near_field_radius_m of a source");
    }
    return true;
}

bool PotentialAt(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, const Vec3& QueryM, double& OutPotentialV, EmStatus& OutStatus)
{
    OutPotentialV = 0.0;
    if (!ValidateEpsilon(RelativePermittivity, OutStatus)) return false;
    if (!ValidateRadius(NearFieldRadiusM, OutStatus)) return false;
    if (!IsFiniteVec(QueryM)) return Refuse(OutStatus, "REFUSED_NONFINITE", "query point must be finite");
    if (!ValidateCharges(Charges, NearFieldRadiusM, kDefaultMaxSources, OutStatus)) return false;
    const double K = CoulombConstant(RelativePermittivity);
    double Sum = 0.0;
    for (const PointCharge& C : Charges)
    {
        const double R = Norm(Sub(QueryM, C.PositionM));
        if (R <= NearFieldRadiusM)
            return Refuse(OutStatus, "REFUSED_NEAR_FIELD_OR_COINCIDENT",
                "query point is within near_field_radius_m of a source");
        Sum += K * C.ChargeC / R;
        if (!IsFiniteNumber(Sum))
            return Refuse(OutStatus, "REFUSED_NONFINITE", "potential overflowed finite range");
    }
    OutPotentialV = Sum;
    return Ok(OutStatus);
}

bool ElectricFieldAt(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, const Vec3& QueryM, Vec3& OutFieldVPerM, EmStatus& OutStatus)
{
    OutFieldVPerM = Vec3{};
    if (!ValidateEpsilon(RelativePermittivity, OutStatus)) return false;
    if (!ValidateRadius(NearFieldRadiusM, OutStatus)) return false;
    if (!IsFiniteVec(QueryM)) return Refuse(OutStatus, "REFUSED_NONFINITE", "query point must be finite");
    if (!ValidateCharges(Charges, NearFieldRadiusM, kDefaultMaxSources, OutStatus)) return false;
    const double K = CoulombConstant(RelativePermittivity);
    Vec3 Sum{};
    for (const PointCharge& C : Charges)
    {
        const Vec3 Rv = Sub(QueryM, C.PositionM);
        const double R = Norm(Rv);
        if (R <= NearFieldRadiusM)
            return Refuse(OutStatus, "REFUSED_NEAR_FIELD_OR_COINCIDENT",
                "query point is within near_field_radius_m of a source");
        const double Factor = K * C.ChargeC / (R * R * R);
        Sum = Add(Sum, Scale(Rv, Factor));
        if (!IsFiniteVec(Sum))
            return Refuse(OutStatus, "REFUSED_NONFINITE", "field overflowed finite range");
    }
    OutFieldVPerM = Sum;
    return Ok(OutStatus);
}

bool NetForceAll(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, std::vector<Vec3>& OutForcesN, EmStatus& OutStatus)
{
    OutForcesN.assign(Charges.size(), Vec3{});
    if (!ValidateCharges(Charges, NearFieldRadiusM, kDefaultMaxSources, OutStatus)) return false;
    if (!ValidateEpsilon(RelativePermittivity, OutStatus)) return false;
    const double K = CoulombConstant(RelativePermittivity);
    for (std::size_t I = 0; I < Charges.size(); ++I)
    {
        for (std::size_t J = I + 1; J < Charges.size(); ++J)
        {
            const Vec3 Ri = Sub(Charges[I].PositionM, Charges[J].PositionM);
            const double R = Norm(Ri);
            const double Factor = K * Charges[I].ChargeC * Charges[J].ChargeC / (R * R * R);
            const Vec3 F = Scale(Ri, Factor);
            OutForcesN[I] = Add(OutForcesN[I], F);
            OutForcesN[J] = Sub(OutForcesN[J], F);
            if (!IsFiniteVec(OutForcesN[I]) || !IsFiniteVec(OutForcesN[J]))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "force overflowed finite range");
        }
    }
    return Ok(OutStatus);
}

bool ForceOnCharge(const std::vector<PointCharge>& Charges, std::size_t TargetIndex,
    double RelativePermittivity, double NearFieldRadiusM, Vec3& OutForceN, EmStatus& OutStatus)
{
    OutForceN = Vec3{};
    if (!ValidateCharges(Charges, NearFieldRadiusM, kDefaultMaxSources, OutStatus)) return false;
    if (!ValidateEpsilon(RelativePermittivity, OutStatus)) return false;
    if (TargetIndex >= Charges.size())
        return Refuse(OutStatus, "REFUSED_UNKNOWN_SOURCE_ID", "target source index out of range");
    std::vector<Vec3> Forces;
    if (!NetForceAll(Charges, RelativePermittivity, NearFieldRadiusM, Forces, OutStatus)) return false;
    OutForceN = Forces[TargetIndex];
    return Ok(OutStatus);
}

bool PairEnergyAll(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, double& OutEnergyJ, EmStatus& OutStatus)
{
    OutEnergyJ = 0.0;
    if (!ValidateCharges(Charges, NearFieldRadiusM, kDefaultMaxSources, OutStatus)) return false;
    if (!ValidateEpsilon(RelativePermittivity, OutStatus)) return false;
    const double K = CoulombConstant(RelativePermittivity);
    double Sum = 0.0;
    for (std::size_t I = 0; I < Charges.size(); ++I)
    {
        for (std::size_t J = I + 1; J < Charges.size(); ++J)
        {
            const double R = Norm(Sub(Charges[I].PositionM, Charges[J].PositionM));
            Sum += K * Charges[I].ChargeC * Charges[J].ChargeC / R;
            if (!IsFiniteNumber(Sum))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "pair energy overflowed finite range");
        }
    }
    OutEnergyJ = Sum;
    return Ok(OutStatus);
}

bool WorkByFieldOnTestCharge(const std::vector<PointCharge>& Charges, double RelativePermittivity,
    double NearFieldRadiusM, double TestChargeC, const Vec3& StartM, const Vec3& EndM,
    double& OutWorkByFieldJ, double& OutWorkByExternalAgentJ, EmStatus& OutStatus)
{
    OutWorkByFieldJ = 0.0;
    OutWorkByExternalAgentJ = 0.0;
    if (!IsFiniteNumber(TestChargeC))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "test charge must be finite");
    double PhiStart = 0.0;
    double PhiEnd = 0.0;
    if (!ValidateCharges(Charges, NearFieldRadiusM, kDefaultMaxSources, OutStatus)) return false;
    if (!PotentialAt(Charges, RelativePermittivity, NearFieldRadiusM, StartM, PhiStart, OutStatus)) return false;
    if (!PotentialAt(Charges, RelativePermittivity, NearFieldRadiusM, EndM, PhiEnd, OutStatus)) return false;
    const double Work = TestChargeC * (PhiStart - PhiEnd);
    if (!IsFiniteNumber(Work))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "work overflowed finite range");
    OutWorkByFieldJ = Work;
    OutWorkByExternalAgentJ = -Work;
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
