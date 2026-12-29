#include "spf/Magnetostatics.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;
int GPassed = 0;
int GFailed = 0;

bool Near(double A, double B, double Tol) { return std::abs(A - B) <= Tol; }

void Check(bool bCondition, const char* Name)
{
    if (bCondition)
    {
        ++GPassed;
        std::cout << "PASS " << Name << "\n";
    }
    else
    {
        ++GFailed;
        std::cout << "FAIL " << Name << "\n";
    }
}

Mat3 RotZ(double Angle)
{
    Mat3 R;
    const double C = std::cos(Angle);
    const double S = std::sin(Angle);
    R.M[0][0] = C; R.M[0][1] = -S; R.M[0][2] = 0.0;
    R.M[1][0] = S; R.M[1][1] = C; R.M[1][2] = 0.0;
    R.M[2][0] = 0.0; R.M[2][1] = 0.0; R.M[2][2] = 1.0;
    return R;
}

MagneticDipole Dipole(const std::string& Id, const Vec3& Pos, const Vec3& Moment)
{
    MagneticDipole D;
    D.Id = Id;
    D.PositionM = Pos;
    D.MomentBodyAm2 = Moment;
    D.Orientation = IdentityMat3();
    D.CharacteristicSizeM = 0.0;
    return D;
}

MagneticLoop RegularLoop(int N, double Radius, double Current)
{
    MagneticLoop L;
    L.Id = "loop";
    L.CurrentA = Current;
    for (int I = 0; I < N; ++I)
    {
        const double A = 2.0 * kPi * double(I) / double(N);
        L.VerticesM.push_back(Vec3{Radius * std::cos(A), Radius * std::sin(A), 0.0});
    }
    return L;
}
} // namespace

int main()
{
    const double C = kMu0HPerM / (4.0 * kPi);
    EmStatus St;
    const Vec3 Z{0, 0, 1};

    std::vector<MagneticDipole> One = {Dipole("a", Vec3{0, 0, 0}, Z)};
    Vec3 B{};
    Check(DipoleFieldAt(One, Vec3{0, 0, 2}, kDefaultNearFieldRadiusM, kFarFieldFactorDefault, B, St) &&
        Near(B.X, 0.0, 1e-20) && Near(B.Y, 0.0, 1e-20) && Near(B.Z, C * 2.0 / 8.0, 1e-20),
        "B1_axial_dipole_analytic");
    Check(DipoleFieldAt(One, Vec3{2, 0, 0}, kDefaultNearFieldRadiusM, kFarFieldFactorDefault, B, St) &&
        Near(B.X, 0.0, 1e-20) && Near(B.Z, -C / 8.0, 1e-20), "B1_equatorial_dipole_analytic");
    Check(DipoleFieldAt(One, Vec3{0, 0, 2}, kDefaultNearFieldRadiusM, kFarFieldFactorDefault, B, St) &&
        Near(B.Z, -2.0 * (-C / 8.0), 1e-20), "B1_axial_equatorial_ratio");

    // Body-frame moment and rotation transform: moment body +x rotated 90 deg about z -> +y.
    MagneticDipole Rx = Dipole("r", Vec3{0, 0, 0}, Vec3{1, 0, 0});
    Rx.Orientation = RotZ(kPi / 2.0);
    const Vec3 Mw = DipoleWorldMoment(Rx);
    Check(Near(Mw.X, 0.0, 1e-12) && Near(Mw.Y, 1.0, 1e-12) && Near(Mw.Z, 0.0, 1e-12),
        "B4_body_to_world_rotation");
    Mat3 BadR = Rx.Orientation;
    BadR.M[0][0] = 2.0;
    Check(!ValidateRotation(BadR, St) && St.Code == "REFUSED_INVALID_ROTATION", "B4_invalid_rotation_refused");
    // Field rotated with geometry.
    MagneticDipole RotSource = Dipole("s", Vec3{0, 0, 0}, Vec3{1, 0, 0});
    RotSource.Orientation = RotZ(kPi / 2.0);
    Vec3 Brot{};
    Check(DipoleFieldAt({RotSource}, Vec3{0, 2, 0}, kDefaultNearFieldRadiusM, kFarFieldFactorDefault, Brot, St) &&
        Near(Brot.Y, C * 2.0 / 8.0, 1e-20) && Near(Brot.X, 0.0, 1e-20), "B4_rotated_field_covariance");

    // Pair attraction/repulsion.
    std::vector<MagneticDipole> Parallel = {
        Dipole("a", Vec3{0, 0, 0}, Z), Dipole("b", Vec3{0, 0, 1}, Z)};
    double Energy = 0;
    std::vector<Vec3> Forces, Tau;
    Vec3 Orb{}, TotT{}, TotF{};
    Check(DipolePairEnergyForces(Parallel, kDefaultNearFieldRadiusM, kFarFieldFactorDefault,
        Energy, Forces, Tau, Orb, TotT, TotF, St) &&
        Near(Energy, -2.0 * C, 1e-18) && Near(Forces[1].Z, -6.0 * C, 1e-18) &&
        Near(Forces[0].Z, 6.0 * C, 1e-18) && Near(Norm(TotF), 0.0, 1e-18),
        "B3_parallel_coaxial_attract_action_reaction");
    std::vector<MagneticDipole> Anti = {
        Dipole("a", Vec3{0, 0, 0}, Z), Dipole("b", Vec3{0, 0, 1}, Vec3{0, 0, -1})};
    Check(DipolePairEnergyForces(Anti, kDefaultNearFieldRadiusM, kFarFieldFactorDefault,
        Energy, Forces, Tau, Orb, TotT, TotF, St) &&
        Near(Energy, 2.0 * C, 1e-18) && Forces[1].Z > 0.0 && Forces[0].Z < 0.0,
        "B3_antiparallel_coaxial_repel");

    // Generic closed pair force/torque balance about origin.
    MagneticDipole Da = Dipole("a", Vec3{0.2, -0.3, 0.1}, Vec3{1.0, 0.0, 0.0});
    Da.Orientation = RotZ(0.4);
    MagneticDipole Db = Dipole("b", Vec3{-0.5, 0.4, 0.7}, Vec3{0.0, 1.0, 0.0});
    Db.Orientation = RotZ(0.9);
    std::vector<MagneticDipole> Gen = {Da, Db};
    Check(DipolePairEnergyForces(Gen, kDefaultNearFieldRadiusM, kFarFieldFactorDefault,
        Energy, Forces, Tau, Orb, TotT, TotF, St) &&
        Norm(TotF) <= 1e-15 && Norm(TotT) <= 1e-12,
        "B7_closed_pair_total_force_and_torque_balance");
    // Torque orientation derivative: uniform field tau = m x B and U=-m.B.
    Vec3 Torque{};
    double U = 0;
    Check(UniformFieldTorqueEnergy(Vec3{1, 0, 0}, Vec3{0, 0, 1}, Torque, U) &&
        Near(Torque.X, 0.0, 1e-20) && Near(Torque.Y, -1.0, 1e-20) &&
        Near(Torque.Z, 0.0, 1e-20) && Near(U, 0.0, 1e-20), "B5_uniform_field_torque_sign_and_energy");

    // Loop on-axis vs exact circular loop and moment.
    MagneticLoop L = RegularLoop(128, 1.0, 2.0);
    Vec3 Bl{};
    const double Zq = 2.0;
    const double Exact = kMu0HPerM * L.CurrentA * 1.0 / (2.0 * std::pow(1.0 + Zq * Zq, 1.5));
    Check(LoopFieldAt({L}, Vec3{0, 0, Zq}, kWireRadiusDefaultM, kDefaultMaxLoopSegments, Bl, St) &&
        Near(Bl.Z, Exact, 2e-3 * Exact) && Near(Bl.X, 0.0, 1e-12),
        "B2_loop_on_axis_vs_circular_formula");
    Vec3 Mloop{};
    Check(LoopMagneticMoment(L, Mloop, St) &&
        Near(Mloop.Z, 2.0 * 0.5 * 128.0 * std::sin(2.0 * kPi / 128.0), 1e-6), "B2_loop_moment_vector_area");
    Check(!LoopFieldAt({L}, Vec3{1.0, 0.0, 0.0}, kWireRadiusDefaultM, kDefaultMaxLoopSegments, Bl, St) &&
        St.Code == "REFUSED_INSIDE_WIRE_OR_SINGULAR", "B8_loop_wire_singularity_refused");
    MagneticLoop BadLoop;
    BadLoop.Id = "bad";
    BadLoop.CurrentA = 1.0;
    BadLoop.VerticesM = {Vec3{0, 0, 0}, Vec3{1, 0, 0}};
    Check(!ValidateLoop(BadLoop, kWireRadiusDefaultM, kDefaultMaxLoopSegments, St) &&
        St.Code == "REFUSED_INVALID_LOOP_GEOMETRY", "B8_invalid_loop_geometry_refused");

    // Near-field / far-field dipole validity refusal.
    MagneticDipole Finite = Dipole("f", Vec3{0, 0, 0}, Z);
    Finite.CharacteristicSizeM = 0.1;
    Check(!DipoleFieldAt({Finite}, Vec3{0, 0, 0.3}, kDefaultNearFieldRadiusM, 5.0, B, St) &&
        St.Code == "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY", "B8_far_field_dipole_validity_refused");
    Check(DipoleFieldAt({Finite}, Vec3{0, 0, 0.6}, kDefaultNearFieldRadiusM, 5.0, B, St) && St.bOk,
        "B8_far_field_dipole_outside_5x_size_ok");
    Check(!DipoleFieldAt(One, Vec3{0, 0, 0}, kDefaultNearFieldRadiusM, kFarFieldFactorDefault, B, St) &&
        St.Code == "REFUSED_NEAR_FIELD_OR_COINCIDENT", "B8_dipole_coincident_refused");

    // Induced weak linear response in gradient field of source dipole.
    Vec3 Mind{}, Find{};
    double Uind = 0;
    const double Alpha = 1.0e-4;
    Vec3 Bsrc{};
    DipoleFieldAt(One, Vec3{0, 0, 3}, kDefaultNearFieldRadiusM, kFarFieldFactorDefault, Bsrc, St);
    Check(InducedDipoleInSourceField(Alpha, One[0], Vec3{0, 0, 3}, kDefaultNearFieldRadiusM,
        kFarFieldFactorDefault, 1.0e6, Mind, Uind, Find, St) &&
        Mind.Z > 0.0 && Find.Z < 0.0 && Uind < 0.0 && Near(Uind, -0.5 * Mind.Z * Bsrc.Z, 1e-12),
        "B9_induced_paramagnetic_attraction_and_energy");
    Check(InducedDipoleInSourceField(0.0, One[0], Vec3{0, 0, 3}, kDefaultNearFieldRadiusM,
        kFarFieldFactorDefault, 1.0e6, Mind, Uind, Find, St) &&
        Norm(Mind) == 0.0 && Norm(Find) == 0.0 && Uind == 0.0, "B10_nonmagnetic_zero_response");
    Check(!InducedDipoleInSourceField(Alpha, One[0], Vec3{0, 0, 3}, kDefaultNearFieldRadiusM,
        kFarFieldFactorDefault, 1.0e-3, Mind, Uind, Find, St) &&
        St.Code == "REFUSED_OUT_OF_WEAK_LINEAR_REGIME", "B10_linear_regime_limit_refused");

    // Inductance held-current vs held-flux convention.
    InductanceConventionResult Ind{};
    Check(InductanceConvention(2.0, 3.0, 0.5, Ind, St) &&
        Near(Ind.FieldEnergyJ, 9.0, 1e-12) && Near(Ind.CoenergyJ, 9.0, 1e-12) &&
        Near(Ind.ForceHeldCurrentN, 2.25, 1e-12) && Near(Ind.ForceHeldFluxN, 2.25, 1e-12) &&
        Near(Ind.SuppliedElectricalPerDxHeldCurrentJPerM, 4.5, 1e-12) &&
        Near(Ind.SuppliedElectricalPerDxHeldFluxJPerM, 0.0, 1e-12) &&
        Ind.bHeldCurrentBalance && Ind.bHeldFluxBalance,
        "B13_inductance_held_current_flux_convention");

    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
