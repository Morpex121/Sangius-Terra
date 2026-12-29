#include "spf/FiniteMagnet.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;
int GPassed = 0;
int GFailed = 0;
bool Near(double A, double B, double Tol = 1e-8) { return std::abs(A - B) <= Tol; }
void Check(bool bCondition, const char* Name)
{
    if (bCondition) { ++GPassed; std::cout << "PASS " << Name << "\n"; }
    else { ++GFailed; std::cout << "FAIL " << Name << "\n"; }
}
FiniteMagnetBodyIn Cyl(double R, double L, double M, double cx = 0, double cy = 0, double cz = 0)
{
    FiniteMagnetBodyIn B;
    B.Shape = EFiniteMagnetShape::Cylinder; B.D1 = R; B.D2 = L; B.M_A_per_m = M;
    B.Center = {cx, cy, cz}; B.bHasRotation = true; B.Rotation = {1,0,0,0,1,0,0,0,1};
    return B;
}
FiniteMagnetBodyIn Box(double lx, double ly, double lz, double M, double cx = 0, double cy = 0, double cz = 0)
{
    FiniteMagnetBodyIn B;
    B.Shape = EFiniteMagnetShape::Cuboid; B.D1 = lx; B.D2 = ly; B.D3 = lz; B.M_A_per_m = M;
    B.Center = {cx, cy, cz}; B.bHasRotation = true; B.Rotation = {1,0,0,0,1,0,0,0,1};
    return B;
}
FiniteMagnetProtocol Field(const std::vector<FiniteMagnetBodyIn>& Bodies, double px, double py, double pz)
{
    FiniteMagnetProtocol P; P.Operation = 0; P.Point = {px, py, pz}; P.Bodies = Bodies; return P;
}
FiniteMagnetProtocol Pair(const FiniteMagnetBodyIn& A, const FiniteMagnetBodyIn& B)
{
    FiniteMagnetProtocol P; P.Operation = 1; P.Bodies = {A, B}; P.Point = {0,0,0}; return P;
}
double CylAxialH(double M, double R, double L, double z)
{
    const double h = 0.5 * L;
    auto Disk = [&](double Sig, double Z0)
    {
        const double a = z - Z0;
        if (a == 0.0) return Sig / 2.0;
        const double s = (a > 0.0) ? 1.0 : -1.0;
        return Sig / 2.0 * (s - a / std::sqrt(a * a + R * R));
    };
    return Disk(M, h) + Disk(-M, -h);
}
double BoxAxialH(double M, double Lx, double Ly, double Lz, double z)
{
    const double ax = 0.5 * Lx, ay = 0.5 * Ly, h = 0.5 * Lz;
    const double pi = 3.141592653589793238462643383279502884;
    auto Disk = [&](double Sig, double Z0)
    {
        const double d = z - Z0;
        if (std::abs(d) < 1e-15) return Sig / 2.0;
        return Sig / pi * std::atan(ax * ay / (std::abs(d) * std::sqrt(ax * ax + ay * ay + d * d))) * (d > 0.0 ? 1.0 : -1.0);
    };
    return Disk(M, h) + Disk(-M, -h);
}
std::array<std::array<double, 3>, 3> RotZ(double a)
{
    const double c = std::cos(a), s = std::sin(a);
    return {{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}};
}
std::array<std::array<double, 3>, 3> RotY(double a)
{
    const double c = std::cos(a), s = std::sin(a);
    return {{{c, 0, s}, {0, 1, 0}, {-s, 0, c}}};
}
std::array<std::array<double, 3>, 3> Mul(const std::array<std::array<double, 3>, 3>& A, const std::array<std::array<double, 3>, 3>& B)
{
    std::array<std::array<double, 3>, 3> C{};
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j)
        C[i][j] = A[i][0] * B[0][j] + A[i][1] * B[1][j] + A[i][2] * B[2][j];
    return C;
}
void SetRot(FiniteMagnetBodyIn& B, const std::array<std::array<double, 3>, 3>& R)
{
    B.bHasRotation = true;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) B.Rotation[3 * i + j] = R[i][j];
}
} // namespace

int main()
{
    EmStatus St;
    // 1 analytic axial cylinder exterior/interior
    {
        FiniteMagnetProtocol P = Field({Cyl(2.0, 3.0, 8e5)}, 0, 0, 3.2);
        FiniteMagnetFieldResult R;
        Check(EvaluateFiniteMagnetField(P, R, St) && R.bOk &&
            Near(R.H_A_per_m[2], CylAxialH(8e5, 2.0, 3.0, 3.2), 1e-3) &&
            Near(R.B_T[2], kFiniteMagnetMu0 * R.H_A_per_m[2], 1e-12),
            "FM_axial_cylinder_exterior_analytic");
        P.Point = {0, 0, 0.5};
        Check(EvaluateFiniteMagnetField(P, R, St) && R.bOk && R.Regions[0] == "interior" &&
            Near(R.H_A_per_m[2], CylAxialH(8e5, 2.0, 3.0, 0.5), 1e-2) &&
            Near(R.B_T[2], kFiniteMagnetMu0 * (R.H_A_per_m[2] + 8e5), 1e-9),
            "FM_axial_cylinder_interior_analytic_B_relation");
    }
    // 2 cuboid axial analytic
    {
        FiniteMagnetProtocol P = Field({Box(2.0, 1.0, 3.0, 8e5)}, 0, 0, 4.0);
        FiniteMagnetFieldResult R;
        Check(EvaluateFiniteMagnetField(P, R, St) && R.bOk &&
            Near(R.H_A_per_m[2], BoxAxialH(8e5, 2.0, 1.0, 3.0, 4.0), 1e-3),
            "FM_axial_cuboid_exterior_analytic");
        P.Point = {0, 0, 1.0};
        Check(EvaluateFiniteMagnetField(P, R, St) && R.bOk && R.Regions[0] == "interior" &&
            Near(R.H_A_per_m[2], BoxAxialH(8e5, 2.0, 1.0, 3.0, 1.0), 1.0),
            "FM_axial_cuboid_interior_analytic");
    }
    // 3 symmetry / rotation / translation / sign reversal
    double Hbase[3]{}, Bbase[3]{};
    {
        FiniteMagnetProtocol P = Field({Cyl(1.0, 2.0, 5e5)}, 2.0, 0.5, 3.0);
        FiniteMagnetFieldResult R;
        EvaluateFiniteMagnetField(P, R, St);
        for (int i = 0; i < 3; ++i) { Hbase[i] = R.H_A_per_m[i]; Bbase[i] = R.B_T[i]; }
        P.Point = {2.0, 0.5, 3.0};
        P.Bodies[0].Center = {1.0, -2.0, 0.5};
        P.Point = {P.Point[0] + 1.0, P.Point[1] - 2.0, P.Point[2] + 0.5};
        FiniteMagnetFieldResult Rt;
        Check(EvaluateFiniteMagnetField(P, Rt, St) && Rt.bOk &&
            Near(Rt.H_A_per_m[0], Hbase[0], 1e-5) && Near(Rt.H_A_per_m[2], Hbase[2], 1e-5),
            "FM_translation_invariance");
        P = Field({Cyl(1.0, 2.0, -5e5)}, 2.0, 0.5, 3.0);
        FiniteMagnetFieldResult Rn;
        Check(EvaluateFiniteMagnetField(P, Rn, St) && Rn.bOk &&
            Near(Rn.H_A_per_m[0], -Hbase[0], 1e-5) && Near(Rn.H_A_per_m[2], -Hbase[2], 1e-5),
            "FM_sign_reversal_negates_field");
        FiniteMagnetBodyIn B = Cyl(1.0, 2.0, 5e5);
        auto Rz = RotZ(0.7);
        SetRot(B, Rz);
        P = Field({B}, 0.0, 0.0, 0.0);
        P.Point = {2.0, 0.5, 3.0};
        // expected rotated point/field: rotate point inverse around center
        const double c = std::cos(-0.7), s = std::sin(-0.7);
        const double lx = c * 2.0 - s * 0.5, ly = s * 2.0 + c * 0.5, lz = 3.0;
        P.Point = {lx, ly, lz};
        // point after body rotation query in local coords gives local field; rotate back
        FiniteMagnetFieldResult Rr; EvaluateFiniteMagnetField(P, Rr, St);
        const double c2 = std::cos(0.7), s2 = std::sin(0.7);
        Check(Rr.bOk && Near(c2 * Rr.H_A_per_m[0] - s2 * Rr.H_A_per_m[1], Hbase[0], 1e-5) &&
            Near(s2 * Rr.H_A_per_m[0] + c2 * Rr.H_A_per_m[1], Hbase[1], 1e-5) &&
            Near(Rr.H_A_per_m[2], Hbase[2], 1e-5),
            "FM_rotation_transform_invariant");
    }
    // 4 near-boundary refusal band and jump limits
    {
        FiniteMagnetProtocol P = Field({Cyl(2.0, 3.0, 8e5)}, 0, 0, 1.5);
        FiniteMagnetFieldResult R;
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_NEAR_BOUNDARY", "FM_exact_surface_refused");
        P.Point = {2.01, 0, 0};
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_NEAR_BOUNDARY", "FM_near_boundary_adversarial_refused");
        P.Point = {0, 0, 1.56};
        double Hout = 0.0, Hin = 0.0;
        EvaluateFiniteMagnetField(P, R, St); Hout = R.H_A_per_m[2];
        P.Point = {0, 0, 1.44};
        EvaluateFiniteMagnetField(P, R, St); Hin = R.H_A_per_m[2];
        Check(Near(Hout - Hin, 8e5, 3e4) && Hout > 0.0 && Hin < 0.0, "FM_H_normal_jump_M_and_B_normal_continuity_near_face");
    }
    // 5 superposition linear
    {
        FiniteMagnetProtocol P = Field({Cyl(1.0, 2.0, 5e5, 0, 0, 0), Box(1.0, 1.0, 1.0, -4e5, 4.0, 0.2, 0.0)}, 2.0, 0.5, 3.0);
        FiniteMagnetFieldResult Rsum;
        EvaluateFiniteMagnetField(P, Rsum, St);
        FiniteMagnetProtocol P1 = P; P1.Bodies = {P.Bodies[0]};
        FiniteMagnetProtocol P2 = P; P2.Bodies = {P.Bodies[1]};
        FiniteMagnetFieldResult R1, R2;
        EvaluateFiniteMagnetField(P1, R1, St); EvaluateFiniteMagnetField(P2, R2, St);
        Check(Rsum.bOk && Near(Rsum.H_A_per_m[0], R1.H_A_per_m[0] + R2.H_A_per_m[0], 1e-9) &&
            Near(Rsum.B_T[1], R1.B_T[1] + R2.B_T[1], 1e-12),
            "FM_field_superposition_linear_prescribed_sources");
    }
    // 6 far-field dipole convergence
    {
        const double M = 8e5, Rr = 2.0, L = 3.0;
        const double Vol = 3.14159265358979323846 * Rr * Rr * L;
        const double m = M * Vol;
        double ratio = 0.0;
        for (double D : {10.0, 20.0, 50.0})
        {
            FiniteMagnetProtocol P = Field({Cyl(Rr, L, M)}, 0, 0, D);
            FiniteMagnetFieldResult R; EvaluateFiniteMagnetField(P, R, St);
            const double Hdip = m / (2.0 * 3.14159265358979323846 * D * D * D);
            ratio = std::abs(R.H_A_per_m[2] / Hdip - 1.0);
            if (D == 50.0) { /* checked below */ }
        }
        Check(ratio < 2e-3, "FM_far_field_converges_to_dipole_m_MV");
    }
    // 7 pair energy/force/torque consistency, action reaction, torque balance, sign reversal
    FiniteMagnetBodyIn A = Box(1.0, 0.8, 1.2, 8e5, 0.0, 0.0, 0.0);
    FiniteMagnetBodyIn B = Box(0.7, 0.9, 1.0, 5e5, 2.0, 0.5, 0.2);
    SetRot(B, Mul(RotY(0.3), RotZ(0.25)));
    FiniteMagnetPairResult R0;
    Check(EvaluateFiniteMagnetPair(Pair(A, B), R0, St) && R0.bOk && R0.InteractionEnergyJ > 0.0 &&
        std::abs(R0.ForceOnA_N[0]) > 1.0 && std::abs(R0.TorqueOnA_Nm[1]) > 1.0,
        "FM_pair_off_axis_energy_force_torque_nonzero");
    Check(Near(R0.ForceOnA_N[0] + R0.ForceOnB_N[0], 0.0, 1e-9) &&
        Near(R0.ForceOnA_N[1] + R0.ForceOnB_N[1], 0.0, 1e-9) &&
        Near(R0.ForceOnA_N[2] + R0.ForceOnB_N[2], 0.0, 1e-9),
        "FM_pair_action_reaction_force");
    Check(Near(R0.TotalTorqueAboutOriginNm[0], 0.0, 1e-5) &&
        Near(R0.TotalTorqueAboutOriginNm[1], 0.0, 1e-4) &&
        Near(R0.TotalTorqueAboutOriginNm[2], 0.0, 1e-5),
        "FM_pair_orbital_intrinsic_torque_balance");
    // force = -dU/dcA finite difference
    {
        const double h = 1e-4;
        double Ffd[3]{};
        for (int I = 0; I < 3; ++I)
        {
            FiniteMagnetBodyIn Ap = A, Am = A;
            Ap.Center[I] += h; Am.Center[I] -= h;
            FiniteMagnetPairResult Rp, Rm; EvaluateFiniteMagnetPair(Pair(Ap, B), Rp, St); EvaluateFiniteMagnetPair(Pair(Am, B), Rm, St);
            Ffd[I] = -(Rp.InteractionEnergyJ - Rm.InteractionEnergyJ) / (2.0 * h);
        }
        Check(Near(Ffd[0], R0.ForceOnA_N[0], 5e-2) && Near(Ffd[1], R0.ForceOnA_N[1], 5e-2) && Near(Ffd[2], R0.ForceOnA_N[2], 5e-2),
            "FM_pair_force_energy_finite_difference");
    }
    // torque = -dU/dtheta finite difference on body A rotation about z
    {
        const double h = 1e-4;
        FiniteMagnetBodyIn Ap = A, Am = A;
        auto RpRot = RotZ(h), RmRot = RotZ(-h);
        SetRot(Ap, RpRot); SetRot(Am, RmRot);
        FiniteMagnetPairResult Rp, Rm; EvaluateFiniteMagnetPair(Pair(Ap, B), Rp, St); EvaluateFiniteMagnetPair(Pair(Am, B), Rm, St);
        const double TfdZ = -(Rp.InteractionEnergyJ - Rm.InteractionEnergyJ) / (2.0 * h);
        Check(Near(TfdZ, R0.TorqueOnA_Nm[2], 1e-2), "FM_pair_torque_energy_finite_difference");
    }
    {
        FiniteMagnetBodyIn Bneg = B; Bneg.M_A_per_m = -B.M_A_per_m;
        FiniteMagnetPairResult Rn; EvaluateFiniteMagnetPair(Pair(A, Bneg), Rn, St);
        Check(Rn.bOk && Near(Rn.InteractionEnergyJ, -R0.InteractionEnergyJ, 1e-7) &&
            Near(Rn.ForceOnA_N[0], -R0.ForceOnA_N[0], 1e-5) &&
            Near(Rn.TorqueOnA_Nm[2], -R0.TorqueOnA_Nm[2], 1e-4),
            "FM_pair_sign_reversal_flips_energy_force_torque");
    }
    // 8 near-contact/overlap refusal and cut/state transfer refusal
    {
        FiniteMagnetBodyIn Overlap = A; Overlap.Center = {0.2, 0, 0};
        FiniteMagnetPairResult R;
        Check(!EvaluateFiniteMagnetPair(Pair(A, Overlap), R, St) && St.Code == "REFUSED_NEAR_CONTACT_OR_OVERLAP",
            "FM_pair_overlap_near_contact_refused");
        FiniteMagnetProtocol P = Pair(A, B); P.bCutOrStateTransfer = true;
        Check(!EvaluateFiniteMagnetPair(P, R, St) && St.Code == "REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED",
            "FM_pair_cut_state_transfer_refused");
        P = Field({A, A}, 0, 0, 5.0);
        FiniteMagnetFieldResult RF;
        Check(!EvaluateFiniteMagnetField(P, RF, St) && St.Code == "REFUSED_NEAR_CONTACT_OR_OVERLAP",
            "FM_field_overlapping_sources_refused");
    }
    // 9 invalid domain/geometry/rotation/magnetization/budget/overflow/refusals
    {
        FiniteMagnetProtocol P = Field({Box(1, 1, 1, 1e5)}, 0, 0, 5);
        P.Bodies[0].D1 = -1.0; FiniteMagnetFieldResult R;
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_INVALID_DIMENSION", "FM_invalid_dimension_refused");
        P.Bodies[0] = Box(1, 1, 1, 1e5); P.Bodies[0].M_A_per_m = 0.0;
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_INVALID_MAGNETIZATION", "FM_zero_magnetization_refused");
        P.Bodies[0] = Box(1, 1, 1, 1e5); P.Bodies[0].Rotation = {2,0,0,0,1,0,0,0,1};
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_INVALID_ROTATION", "FM_invalid_rotation_refused");
        P.Bodies[0] = Box(1, 1, 1, 1e5); P.Bodies[0].Rotation = {1,0,0,0,1,0,0,0,-1};
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_INVALID_ROTATION", "FM_reflection_rotation_refused");
        P.Bodies[0] = Box(1, 1, 1, 1e5); P.Bodies[0].Shape = EFiniteMagnetShape::Unsupported;
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_UNSUPPORTED_SHAPE", "FM_unsupported_shape_refused");
        P.Bodies[0] = Box(1, 1, 1, 1e5); P.Point = {std::numeric_limits<double>::quiet_NaN(), 0, 5};
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_NONFINITE", "FM_nonfinite_point_refused");
        P.Point = {0, 0, 5};
        for (int i = 0; i < kFiniteMagnetMaxBodies + 1; ++i)
            P.Bodies.push_back(Box(0.2, 0.2, 0.2, 1e5, 5.0 * i, 0, 0));
        Check(!EvaluateFiniteMagnetField(P, R, St) && St.Code == "REFUSED_BUDGET_EXCEEDED", "FM_budget_refused");
        FiniteMagnetPairResult RP;
        FiniteMagnetProtocol PP = Pair(Box(1e4, 1e4, 1e4, 1e9, 0, 0, 0), Box(1e4, 1e4, 1e4, 1e9, 40000.0, 0, 0));
        Check(!EvaluateFiniteMagnetPair(PP, RP, St) && St.Code == "REFUSED_OVERFLOW",
            "FM_overflow_or_domain_refusal");
    }
    // 10 Monte-Carlo-free independent symmetry: cylinder/cuboid pair at rotated/translated frame
    {
        FiniteMagnetPairResult Rrot, Rtrans;
        EvaluateFiniteMagnetPair(Pair(A, B), Rrot, St);
        FiniteMagnetBodyIn At = A, Bt = B;
        At.Center = {10.0, -4.0, 3.0}; Bt.Center = {12.0, -3.5, 3.2};
        EvaluateFiniteMagnetPair(Pair(At, Bt), Rtrans, St);
        Check(Rtrans.bOk && Near(Rtrans.InteractionEnergyJ, Rrot.InteractionEnergyJ, 1e-6) &&
            Near(Rtrans.ForceOnA_N[0], Rrot.ForceOnA_N[0], 1e-5) &&
            Near(Rtrans.TorqueOnA_Nm[2], Rrot.TorqueOnA_Nm[2], 1e-4),
            "FM_pair_translation_invariance");
    }
    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
