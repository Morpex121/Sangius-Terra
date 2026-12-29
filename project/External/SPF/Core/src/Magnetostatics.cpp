#include "spf/Magnetostatics.h"

#include <algorithm>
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

double MuFactor()
{
    return kMu0HPerM / (4.0 * kPi);
}

double DistancePointSegment(const Vec3& P, const Vec3& A, const Vec3& B)
{
    const Vec3 D = Sub(B, A);
    const double D2 = Dot(D, D);
    if (D2 <= 0.0) return Norm(Sub(P, A));
    const double T = std::max(0.0, std::min(1.0, Dot(Sub(P, A), D) / D2));
    return Norm(Sub(P, Add(A, Scale(D, T))));
}
} // namespace

Mat3 IdentityMat3() { return Mat3{}; }

Mat3 Multiply(const Mat3& A, const Mat3& B)
{
    Mat3 R;
    for (int I = 0; I < 3; ++I)
        for (int J = 0; J < 3; ++J)
        {
            R.M[I][J] = 0.0;
            for (int K = 0; K < 3; ++K) R.M[I][J] += A.M[I][K] * B.M[K][J];
        }
    return R;
}

Vec3 Apply(const Mat3& R, const Vec3& V)
{
    return Vec3{
        R.M[0][0] * V.X + R.M[0][1] * V.Y + R.M[0][2] * V.Z,
        R.M[1][0] * V.X + R.M[1][1] * V.Y + R.M[1][2] * V.Z,
        R.M[2][0] * V.X + R.M[2][1] * V.Y + R.M[2][2] * V.Z};
}

Mat3 Transpose(const Mat3& R)
{
    Mat3 T;
    for (int I = 0; I < 3; ++I)
        for (int J = 0; J < 3; ++J) T.M[I][J] = R.M[J][I];
    return T;
}

bool ValidateRotation(const Mat3& R, EmStatus& OutStatus)
{
    for (int I = 0; I < 3; ++I)
    {
        for (int J = 0; J < 3; ++J)
        {
            if (!IsFiniteNumber(R.M[I][J]))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "rotation matrix must be finite");
        }
    }
    for (int I = 0; I < 3; ++I)
    {
        for (int J = 0; J < 3; ++J)
        {
            double S = 0.0;
            for (int K = 0; K < 3; ++K) S += R.M[K][I] * R.M[K][J];
            const double Expected = (I == J) ? 1.0 : 0.0;
            if (std::abs(S - Expected) > 1.0e-9)
                return Refuse(OutStatus, "REFUSED_INVALID_ROTATION", "rotation matrix is not orthonormal within 1e-9");
        }
    }
    const double Det = R.M[0][0] * (R.M[1][1] * R.M[2][2] - R.M[1][2] * R.M[2][1])
        - R.M[0][1] * (R.M[1][0] * R.M[2][2] - R.M[1][2] * R.M[2][0])
        + R.M[0][2] * (R.M[1][0] * R.M[2][1] - R.M[1][1] * R.M[2][0]);
    if (std::abs(Det - 1.0) > 1.0e-9)
        return Refuse(OutStatus, "REFUSED_INVALID_ROTATION", "rotation matrix determinant must be +1 within 1e-9");
    return true;
}

Vec3 DipoleWorldMoment(const MagneticDipole& Dipole)
{
    return Apply(Dipole.Orientation, Dipole.MomentBodyAm2);
}

bool ValidateDipole(const MagneticDipole& Dipole, double NearFieldRadiusM, EmStatus& OutStatus)
{
    if (!IsFiniteNumber(NearFieldRadiusM) || NearFieldRadiusM < 1.0e-12)
        return Refuse(OutStatus, "REFUSED_INVALID_NEAR_FIELD_RADIUS", "near_field_radius_m must be finite and >= 1e-12");
    if (Dipole.Id.empty())
        return Refuse(OutStatus, "REFUSED_INVALID_SOURCE_ID", "dipole id must be nonempty");
    if (!IsFiniteVec(Dipole.MomentBodyAm2) || !IsFiniteVec(Dipole.PositionM) ||
        !IsFiniteNumber(Dipole.CharacteristicSizeM) || Dipole.CharacteristicSizeM < 0.0)
        return Refuse(OutStatus, "REFUSED_NONFINITE", "dipole moment/position/size must be finite and size >= 0");
    return ValidateRotation(Dipole.Orientation, OutStatus);
}

bool ValidateDipoles(const std::vector<MagneticDipole>& Dipoles, double NearFieldRadiusM,
    std::size_t MaxDipoles, EmStatus& OutStatus)
{
    if (!IsFiniteNumber(NearFieldRadiusM) || NearFieldRadiusM < 1.0e-12)
        return Refuse(OutStatus, "REFUSED_INVALID_NEAR_FIELD_RADIUS", "near_field_radius_m must be finite and >= 1e-12");
    if (Dipoles.size() > MaxDipoles)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "dipole count exceeds budget");
    std::set<std::string> Ids;
    for (const MagneticDipole& D : Dipoles)
    {
        if (!Ids.insert(D.Id).second)
            return Refuse(OutStatus, "REFUSED_INVALID_SOURCE_ID", "dipole IDs must be unique");
        if (!ValidateDipole(D, NearFieldRadiusM, OutStatus)) return false;
    }
    for (std::size_t I = 0; I < Dipoles.size(); ++I)
    {
        for (std::size_t J = I + 1; J < Dipoles.size(); ++J)
        {
            const double R = Norm(Sub(Dipoles[I].PositionM, Dipoles[J].PositionM));
            if (R <= NearFieldRadiusM)
                return Refuse(OutStatus, "REFUSED_NEAR_FIELD_OR_COINCIDENT",
                    "dipole-dipole separation is within near_field_radius_m");
        }
    }
    return Ok(OutStatus);
}

bool DipoleFieldAndGradientFromMoment(const Vec3& MomentAm2, const Vec3& Rvec,
    double NearFieldRadiusM, double CharacteristicSizeM, double FarFieldFactor,
    Vec3& OutFieldT, Mat3& OutGradientTPerM, EmStatus& OutStatus)
{
    OutFieldT = Vec3{};
    OutGradientTPerM = Mat3{};
    if (!IsFiniteVec(MomentAm2) || !IsFiniteVec(Rvec) || !IsFiniteNumber(NearFieldRadiusM) ||
        !IsFiniteNumber(CharacteristicSizeM) || !IsFiniteNumber(FarFieldFactor))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "dipole field arguments must be finite");
    if (NearFieldRadiusM < 1.0e-12)
        return Refuse(OutStatus, "REFUSED_INVALID_NEAR_FIELD_RADIUS", "near_field_radius_m must be >= 1e-12");
    if (CharacteristicSizeM < 0.0 || FarFieldFactor <= 0.0)
        return Refuse(OutStatus, "REFUSED_INVALID_NEAR_FIELD_RADIUS", "size/far-field factor invalid");
    const double R = Norm(Rvec);
    if (R <= NearFieldRadiusM)
        return Refuse(OutStatus, "REFUSED_NEAR_FIELD_OR_COINCIDENT",
            "query/source separation is within near_field_radius_m");
    if (CharacteristicSizeM > 0.0 && R <= FarFieldFactor * CharacteristicSizeM)
        return Refuse(OutStatus, "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY",
            "point-dipole field outside declared far-field radius");
    const double R2 = R * R;
    const double R3 = R2 * R;
    const double R5 = R3 * R2;
    const double R7 = R5 * R2;
    const double MdotR = Dot(MomentAm2, Rvec);
    const Vec3 Term = Sub(Scale(Rvec, 3.0 * MdotR / R5), Scale(MomentAm2, 1.0 / R3));
    OutFieldT = Scale(Term, MuFactor());
    const double Rv[3] = {Rvec.X, Rvec.Y, Rvec.Z};
    const double Mv[3] = {MomentAm2.X, MomentAm2.Y, MomentAm2.Z};
    for (int I = 0; I < 3; ++I)
    {
        for (int J = 0; J < 3; ++J)
        {
            const double Delta = (I == J) ? 1.0 : 0.0;
            const double Orig = 3.0 * (Mv[J] * Rv[I] + Mv[I] * Rv[J]) / R5
                + 3.0 * MdotR * Delta / R5
                - 15.0 * MdotR * Rv[I] * Rv[J] / R7;
            OutGradientTPerM.M[I][J] = MuFactor() * Orig;
        }
    }
    if (!IsFiniteVec(OutFieldT))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "dipole field overflowed finite range");
    return Ok(OutStatus);
}

bool DipoleFieldAt(const std::vector<MagneticDipole>& Dipoles, const Vec3& QueryM,
    double NearFieldRadiusM, double FarFieldFactor, Vec3& OutFieldT, EmStatus& OutStatus)
{
    OutFieldT = Vec3{};
    if (!IsFiniteVec(QueryM)) return Refuse(OutStatus, "REFUSED_NONFINITE", "query point must be finite");
    if (!ValidateDipoles(Dipoles, NearFieldRadiusM, kDefaultMaxDipoles, OutStatus)) return false;
    if (!IsFiniteNumber(FarFieldFactor) || FarFieldFactor <= 0.0)
        return Refuse(OutStatus, "REFUSED_INVALID_NEAR_FIELD_RADIUS", "far_field_factor must be finite and > 0");
    Vec3 Sum{};
    for (const MagneticDipole& D : Dipoles)
    {
        const Vec3 M = DipoleWorldMoment(D);
        Vec3 B{};
        Mat3 J;
        if (!DipoleFieldAndGradientFromMoment(M, Sub(QueryM, D.PositionM), NearFieldRadiusM,
            D.CharacteristicSizeM, FarFieldFactor, B, J, OutStatus)) return false;
        Sum = Add(Sum, B);
        if (!IsFiniteVec(Sum)) return Refuse(OutStatus, "REFUSED_NONFINITE", "field overflowed finite range");
    }
    OutFieldT = Sum;
    return Ok(OutStatus);
}

bool UniformFieldTorqueEnergy(const Vec3& MomentWorldAm2, const Vec3& FieldT,
    Vec3& OutTorqueNm, double& OutEnergyJ)
{
    OutTorqueNm = Cross(MomentWorldAm2, FieldT);
    OutEnergyJ = -Dot(MomentWorldAm2, FieldT);
    return IsFiniteVec(OutTorqueNm) && IsFiniteNumber(OutEnergyJ);
}

bool DipolePairEnergyForces(const std::vector<MagneticDipole>& Dipoles,
    double NearFieldRadiusM, double FarFieldFactor,
    double& OutEnergyJ, std::vector<Vec3>& OutForcesN,
    std::vector<Vec3>& OutIntrinsicTorquesNm, Vec3& OutOrbitalTorqueNm,
    Vec3& OutTotalTorqueAboutOriginNm, Vec3& OutTotalForceN, EmStatus& OutStatus)
{
    OutEnergyJ = 0.0;
    OutForcesN.assign(Dipoles.size(), Vec3{});
    OutIntrinsicTorquesNm.assign(Dipoles.size(), Vec3{});
    OutOrbitalTorqueNm = Vec3{};
    OutTotalTorqueAboutOriginNm = Vec3{};
    OutTotalForceN = Vec3{};
    if (!ValidateDipoles(Dipoles, NearFieldRadiusM, kDefaultMaxDipoles, OutStatus)) return false;
    if (!IsFiniteNumber(FarFieldFactor) || FarFieldFactor <= 0.0)
        return Refuse(OutStatus, "REFUSED_INVALID_NEAR_FIELD_RADIUS", "far_field_factor must be finite and > 0");
    double Energy = 0.0;
    for (std::size_t I = 0; I < Dipoles.size(); ++I)
    {
        const Vec3 Mi = DipoleWorldMoment(Dipoles[I]);
        for (std::size_t J = I + 1; J < Dipoles.size(); ++J)
        {
            const Vec3 Mj = DipoleWorldMoment(Dipoles[J]);
            const Vec3 Rij = Sub(Dipoles[I].PositionM, Dipoles[J].PositionM);
            const double R = Norm(Rij);
            const double Rlimit = NearFieldRadiusM;
            const double Farlimit = FarFieldFactor * std::max(Dipoles[I].CharacteristicSizeM, Dipoles[J].CharacteristicSizeM);
            if (R <= Rlimit)
                return Refuse(OutStatus, "REFUSED_NEAR_FIELD_OR_COINCIDENT", "dipole pair separation within near_field_radius_m");
            if (Farlimit > 0.0 && R <= Farlimit)
                return Refuse(OutStatus, "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY", "dipole pair outside declared far-field radius");
            Vec3 BjAtI{};
            Mat3 Jj;
            if (!DipoleFieldAndGradientFromMoment(Mj, Rij, NearFieldRadiusM,
                Dipoles[I].CharacteristicSizeM, FarFieldFactor, BjAtI, Jj, OutStatus)) return false;
            Vec3 BiAtJ{};
            Mat3 Ji;
            if (!DipoleFieldAndGradientFromMoment(Mi, Scale(Rij, -1.0), NearFieldRadiusM,
                Dipoles[J].CharacteristicSizeM, FarFieldFactor, BiAtJ, Ji, OutStatus)) return false;
            // Force on I = grad_{r_i}(m_i . B_j), F_axis J = sum_k m_i[k] J[k][axis].
            const double Miv[3] = {Mi.X, Mi.Y, Mi.Z};
            Vec3 F{};
            double Fv[3] = {0.0, 0.0, 0.0};
            for (int Axis = 0; Axis < 3; ++Axis)
                for (int K = 0; K < 3; ++K) Fv[Axis] += Miv[K] * Jj.M[K][Axis];
            F = Vec3{Fv[0], Fv[1], Fv[2]};
            OutForcesN[I] = Add(OutForcesN[I], F);
            OutForcesN[J] = Sub(OutForcesN[J], F);
            const double Uij = -Dot(Mi, BjAtI);
            Energy += Uij;
            const Vec3 TauI = Cross(Mi, BjAtI);
            const Vec3 TauJ = Cross(Mj, BiAtJ);
            OutIntrinsicTorquesNm[I] = Add(OutIntrinsicTorquesNm[I], TauI);
            OutIntrinsicTorquesNm[J] = Add(OutIntrinsicTorquesNm[J], TauJ);
            OutOrbitalTorqueNm = Add(OutOrbitalTorqueNm,
                Add(Cross(Dipoles[I].PositionM, F), Cross(Dipoles[J].PositionM, Scale(F, -1.0))));
            OutTotalForceN = Add(OutTotalForceN, F);
            OutTotalForceN = Sub(OutTotalForceN, F);
        }
    }
    Vec3 SumIntrinsic{};
    for (const Vec3& T : OutIntrinsicTorquesNm) SumIntrinsic = Add(SumIntrinsic, T);
    OutTotalTorqueAboutOriginNm = Add(SumIntrinsic, OutOrbitalTorqueNm);
    if (!IsFiniteNumber(Energy) || !IsFiniteVec(OutTotalTorqueAboutOriginNm) ||
        !IsFiniteVec(OutTotalForceN) || !IsFiniteVec(OutOrbitalTorqueNm))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "dipole pair result overflowed finite range");
    for (const Vec3& V : OutForcesN) if (!IsFiniteVec(V)) return Refuse(OutStatus, "REFUSED_NONFINITE", "force overflowed");
    OutEnergyJ = Energy;
    return Ok(OutStatus);
}

bool ValidateLoop(const MagneticLoop& Loop, double WireRadiusM, std::size_t MaxSegments, EmStatus& OutStatus)
{
    if (!IsFiniteNumber(WireRadiusM) || WireRadiusM < 1.0e-12)
        return Refuse(OutStatus, "REFUSED_INVALID_WIRE_RADIUS", "wire_radius_m must be finite and >= 1e-12");
    if (Loop.Id.empty()) return Refuse(OutStatus, "REFUSED_INVALID_SOURCE_ID", "loop id must be nonempty");
    if (!IsFiniteNumber(Loop.CurrentA))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "loop current must be finite");
    std::vector<Vec3> V = Loop.VerticesM;
    if (V.size() >= 2 && Norm(Sub(V.front(), V.back())) == 0.0) V.pop_back();
    if (V.size() < 3)
        return Refuse(OutStatus, "REFUSED_INVALID_LOOP_GEOMETRY", "closed loop requires at least 3 distinct vertices");
    if (V.size() > MaxSegments)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "loop segment count exceeds budget");
    for (const Vec3& P : V)
        if (!IsFiniteVec(P)) return Refuse(OutStatus, "REFUSED_NONFINITE", "loop vertex must be finite");
    for (std::size_t I = 0; I < V.size(); ++I)
    {
        const Vec3& A = V[I];
        const Vec3& B = V[(I + 1) % V.size()];
        if (Norm(Sub(B, A)) <= 0.0)
            return Refuse(OutStatus, "REFUSED_INVALID_LOOP_GEOMETRY", "loop has zero-length segment");
    }
    return Ok(OutStatus);
}

bool LoopFieldAt(const std::vector<MagneticLoop>& Loops, const Vec3& QueryM,
    double WireRadiusM, std::size_t MaxSegments, Vec3& OutFieldT, EmStatus& OutStatus)
{
    OutFieldT = Vec3{};
    if (!IsFiniteVec(QueryM)) return Refuse(OutStatus, "REFUSED_NONFINITE", "query point must be finite");
    Vec3 Sum{};
    for (const MagneticLoop& Loop : Loops)
    {
        if (!ValidateLoop(Loop, WireRadiusM, MaxSegments, OutStatus)) return false;
        std::vector<Vec3> V = Loop.VerticesM;
        if (V.size() >= 2 && Norm(Sub(V.front(), V.back())) == 0.0) V.pop_back();
        const double C = MuFactor() * Loop.CurrentA;
        for (std::size_t I = 0; I < V.size(); ++I)
        {
            const Vec3& A = V[I];
            const Vec3& B = V[(I + 1) % V.size()];
            if (DistancePointSegment(QueryM, A, B) <= WireRadiusM)
                return Refuse(OutStatus, "REFUSED_INSIDE_WIRE_OR_SINGULAR",
                    "query point is within wire_radius_m of a loop segment");
            const Vec3 D = Sub(B, A);
            const Vec3 Av = Sub(QueryM, A);
            const Vec3 Bv = Sub(QueryM, B);
            const Vec3 Cr = Cross(D, Av);
            const double Cr2 = Dot(Cr, Cr);
            const double D2 = Dot(D, D);
            const double A2 = Dot(Av, Av);
            if (Cr2 <= 1.0e-24 * D2 * A2)
                continue; // collinear outside segment (distance already > wire radius): segment cross product zero
            const double La = Norm(Av);
            const double Lb = Norm(Bv);
            if (La <= 0.0 || Lb <= 0.0)
                return Refuse(OutStatus, "REFUSED_INSIDE_WIRE_OR_SINGULAR", "query coincides with wire vertex");
            const double Bracket = Dot(Av, D) / La - Dot(Bv, D) / Lb;
            Sum = Add(Sum, Scale(Cr, C * Bracket / Cr2));
            if (!IsFiniteVec(Sum))
                return Refuse(OutStatus, "REFUSED_NONFINITE", "loop field overflowed finite range");
        }
    }
    OutFieldT = Sum;
    return Ok(OutStatus);
}

bool LoopMagneticMoment(const MagneticLoop& Loop, Vec3& OutMomentAm2, EmStatus& OutStatus)
{
    OutMomentAm2 = Vec3{};
    if (!ValidateLoop(Loop, kWireRadiusDefaultM, kDefaultMaxLoopSegments, OutStatus)) return false;
    std::vector<Vec3> V = Loop.VerticesM;
    if (V.size() >= 2 && Norm(Sub(V.front(), V.back())) == 0.0) V.pop_back();
    Vec3 Sum{};
    for (std::size_t I = 0; I < V.size(); ++I)
        Sum = Add(Sum, Cross(V[I], V[(I + 1) % V.size()]));
    OutMomentAm2 = Scale(Sum, 0.5 * Loop.CurrentA);
    if (!IsFiniteVec(OutMomentAm2))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "loop moment overflowed finite range");
    return Ok(OutStatus);
}

bool InducedDipoleInSourceField(double AlphaM3, const MagneticDipole& Source,
    const Vec3& QueryM, double NearFieldRadiusM, double FarFieldFactor, double MaxAbsHAm,
    Vec3& OutInducedMomentAm2, double& OutEnergyJ, Vec3& OutForceN, EmStatus& OutStatus)
{
    OutInducedMomentAm2 = Vec3{};
    OutEnergyJ = 0.0;
    OutForceN = Vec3{};
    if (!IsFiniteNumber(AlphaM3) || !IsFiniteNumber(MaxAbsHAm) || MaxAbsHAm <= 0.0)
        return Refuse(OutStatus, "REFUSED_OUT_OF_WEAK_LINEAR_REGIME", "alpha_m3 finite and max_abs_H_Am > 0 required");
    if (!ValidateDipole(Source, NearFieldRadiusM, OutStatus)) return false;
    const Vec3 M = DipoleWorldMoment(Source);
    Vec3 B{};
    Mat3 J;
    if (!DipoleFieldAndGradientFromMoment(M, Sub(QueryM, Source.PositionM), NearFieldRadiusM,
        Source.CharacteristicSizeM, FarFieldFactor, B, J, OutStatus)) return false;
    const double Hnorm = Norm(B) / kMu0HPerM;
    if (Hnorm > MaxAbsHAm)
        return Refuse(OutStatus, "REFUSED_OUT_OF_WEAK_LINEAR_REGIME",
            "external |H| exceeds declared weak linear regime limit");
    const Vec3 Mind = Scale(B, AlphaM3 / kMu0HPerM);
    const double U = -0.5 * Dot(Mind, B);
    const double Bv[3] = {B.X, B.Y, B.Z};
    double Fv[3] = {0.0, 0.0, 0.0};
    for (int Axis = 0; Axis < 3; ++Axis)
        for (int K = 0; K < 3; ++K) Fv[Axis] += (AlphaM3 / kMu0HPerM) * Bv[K] * J.M[K][Axis];
    if (!IsFiniteVec(Mind) || !IsFiniteNumber(U) || !IsFiniteNumber(Fv[0]) ||
        !IsFiniteNumber(Fv[1]) || !IsFiniteNumber(Fv[2]))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "induced dipole result overflowed finite range");
    OutInducedMomentAm2 = Mind;
    OutEnergyJ = U;
    OutForceN = Vec3{Fv[0], Fv[1], Fv[2]};
    return Ok(OutStatus);
}

bool InductanceConvention(double L_H, double CurrentA, double DLDx_HPerM,
    InductanceConventionResult& Out, EmStatus& OutStatus)
{
    Out = InductanceConventionResult{};
    if (!IsFiniteNumber(L_H) || !IsFiniteNumber(CurrentA) || !IsFiniteNumber(DLDx_HPerM) || L_H <= 0.0)
        return Refuse(OutStatus, "REFUSED_NONFINITE", "L_H must be finite > 0 and other quantities finite");
    Out.L_H = L_H;
    Out.CurrentA = CurrentA;
    Out.FluxLinkageWb = L_H * CurrentA;
    Out.FieldEnergyJ = 0.5 * L_H * CurrentA * CurrentA;
    Out.CoenergyJ = Out.FieldEnergyJ;
    const double F = 0.5 * CurrentA * CurrentA * DLDx_HPerM;
    Out.ForceHeldCurrentN = F;
    Out.ForceHeldFluxN = 0.5 * (Out.FluxLinkageWb * Out.FluxLinkageWb / (L_H * L_H)) * DLDx_HPerM;
    Out.SuppliedElectricalPerDxHeldCurrentJPerM = CurrentA * CurrentA * DLDx_HPerM;
    Out.SuppliedElectricalPerDxHeldFluxJPerM = 0.0;
    Out.FieldEnergyChangePerDxHeldCurrentJPerM = 0.5 * CurrentA * CurrentA * DLDx_HPerM;
    Out.FieldEnergyChangePerDxHeldFluxJPerM = -0.5 * CurrentA * CurrentA * DLDx_HPerM;
    Out.MechanicalWorkPerDxHeldCurrentJPerM = F;
    Out.MechanicalWorkPerDxHeldFluxJPerM = Out.ForceHeldFluxN;
    const double Tol = 1.0e-9 * std::max(1.0, std::abs(F));
    Out.bHeldCurrentBalance = std::abs(Out.SuppliedElectricalPerDxHeldCurrentJPerM
        - (Out.FieldEnergyChangePerDxHeldCurrentJPerM + Out.MechanicalWorkPerDxHeldCurrentJPerM)) <= Tol;
    Out.bHeldFluxBalance = std::abs(Out.SuppliedElectricalPerDxHeldFluxJPerM
        - (Out.FieldEnergyChangePerDxHeldFluxJPerM + Out.MechanicalWorkPerDxHeldFluxJPerM)) <= Tol;
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
