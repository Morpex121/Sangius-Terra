#include "spf/Electrostatics.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;
int GPassed = 0;
int GFailed = 0;

bool Near(double A, double B, double Tol)
{
    return std::abs(A - B) <= Tol;
}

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

PointCharge Charge(const char* Id, double Q, double X, double Y, double Z)
{
    return PointCharge{Id, Q, Vec3{X, Y, Z}};
}
} // namespace

int main()
{
    const double K = CoulombConstant(1.0);
    const double Eps = 1.0e-9;

    std::vector<PointCharge> Pair = {Charge("a", 1.0, 0, 0, 0), Charge("b", -1.0, 1, 0, 0)};
    EmStatus St;
    double U = 0;
    Check(PairEnergyAll(Pair, 1.0, kDefaultNearFieldRadiusM, U, St) && Near(U, -K, Eps), "A_pair_energy_opposite_equals_minus_k");
    std::vector<Vec3> F;
    Check(NetForceAll(Pair, 1.0, kDefaultNearFieldRadiusM, F, St) && Near(F[0].X, K, 1e-3) && Near(F[1].X, -K, 1e-3),
        "A_opposite_charges_attract_action_reaction");
    Vec3 QForce{};
    Check(ForceOnCharge(Pair, 0, 1.0, kDefaultNearFieldRadiusM, QForce, St) && Near(QForce.X, K, 1e-3),
        "A_force_on_charge");
    Check(!ForceOnCharge(Pair, 5, 1.0, kDefaultNearFieldRadiusM, QForce, St) && St.Code == "REFUSED_UNKNOWN_SOURCE_ID",
        "A_unknown_source_refused");

    std::vector<PointCharge> Same = {Charge("a", 1.0, 0, 0, 0), Charge("b", 1.0, 1, 0, 0)};
    double Energy = 0;
    Check(PairEnergyAll(Same, 1.0, kDefaultNearFieldRadiusM, Energy, St) && Near(Energy, K, 1e-3),
        "A_same_charges_repel_positive_energy");
    Vec3 E1{}, E2{};
    std::vector<PointCharge> One = {Charge("a", 1.0, 0, 0, 0)};
    ElectricFieldAt(One, 1.0, kDefaultNearFieldRadiusM, Vec3{2, 0, 0}, E1, St);
    ElectricFieldAt(One, 1.0, kDefaultNearFieldRadiusM, Vec3{4, 0, 0}, E2, St);
    Check(Near(E1.X / E2.X, 4.0, 1e-10), "A_inverse_square_scaling");

    double Phi = 0;
    Check(PotentialAt(Same, 1.0, kDefaultNearFieldRadiusM, Vec3{3, 4, 0}, Phi, St) &&
        Near(Phi, K * (1.0 / 5.0 + 1.0 / std::sqrt(20.0)), 1e-3), "A_potential_superposition_gauge");
    Vec3 E{};
    Check(ElectricFieldAt(Same, 1.0, kDefaultNearFieldRadiusM, Vec3{3, 4, 0}, E, St), "A_electric_field_at_query");
    // Potential gradient vs field at generic query.
    const Vec3 Query{0.3, 1.4, -0.7};
    const double Step = 1.0e-5;
    double PPlus = 0, PMinus = 0;
    PotentialAt(Same, 1.0, kDefaultNearFieldRadiusM, Vec3{Query.X + Step, Query.Y, Query.Z}, PPlus, St);
    PotentialAt(Same, 1.0, kDefaultNearFieldRadiusM, Vec3{Query.X - Step, Query.Y, Query.Z}, PMinus, St);
    const double FdX = -(PPlus - PMinus) / (2 * Step);
    Check(ElectricFieldAt(Same, 1.0, kDefaultNearFieldRadiusM, Query, E, St) &&
        std::abs(E.X - FdX) <= 1e-4 * std::max(1.0, std::abs(E.X)), "A_field_is_minus_gradient_potential");

    // Near-field / coincidence refusal.
    std::vector<PointCharge> Coincident = {Charge("a", 1.0, 0, 0, 0), Charge("b", 1.0, 0, 0, 0)};
    Check(!PairEnergyAll(Coincident, 1.0, kDefaultNearFieldRadiusM, Energy, St) &&
        St.Code == "REFUSED_NEAR_FIELD_OR_COINCIDENT", "A_coincident_sources_refused");
    Check(!PotentialAt(Same, 1.0, kDefaultNearFieldRadiusM, Vec3{0, 0, 0}, Phi, St) &&
        St.Code == "REFUSED_NEAR_FIELD_OR_COINCIDENT", "A_query_at_source_refused");
    Check(!PotentialAt(Same, 1.0, kDefaultNearFieldRadiusM, Vec3{5e-7, 0, 0}, Phi, St) &&
        St.Code == "REFUSED_NEAR_FIELD_OR_COINCIDENT", "A_near_field_refused_not_clipped");

    // Dielectric scaling.
    double UVac = 0, UDie = 0;
    PairEnergyAll(Same, 1.0, kDefaultNearFieldRadiusM, UVac, St);
    PairEnergyAll(Same, 2.5, kDefaultNearFieldRadiusM, UDie, St);
    Check(Near(UDie * 2.5, UVac, 1e-3), "A_dielectric_scaling_energy");
    Check(!PairEnergyAll(Same, 0.0, kDefaultNearFieldRadiusM, UDie, St) && St.Code == "REFUSED_INVALID_EPSILON_R",
        "A_nonpositive_epsilon_refused");

    // Cancellation / symmetry: symmetric triangle of equal charges at centroid E=0.
    std::vector<PointCharge> Tri = {
        Charge("a", 1.0, 1, 0, 0), Charge("b", 1.0, -0.5, std::sqrt(3.0) / 2.0, 0),
        Charge("c", 1.0, -0.5, -std::sqrt(3.0) / 2.0, 0)};
    Vec3 Center{};
    Check(ElectricFieldAt(Tri, 1.0, kDefaultNearFieldRadiusM, Center, E, St) && Norm(E) < 1e-4,
        "A_symmetric_cancellation_centroid_field_zero");
    Check(NetForceAll(Tri, 1.0, kDefaultNearFieldRadiusM, F, St) &&
        Norm(Add(Add(F[0], F[1]), F[2])) < 1e-3 &&
        Near(Norm(F[0]), Norm(F[1]), 1e-3) && Near(Norm(F[1]), Norm(F[2]), 1e-3),
        "A_symmetric_cancellation_net_force_zero");

    // Work vs external agent for fixed external source: same-sign sources push positive test charge
    // outward (+x) along +x, so field work is positive and external-agent work is negative.
    double WField = 0, WExt = 0;
    Check(WorkByFieldOnTestCharge(Same, 1.0, kDefaultNearFieldRadiusM, 0.5, Vec3{2, 0, 0}, Vec3{4, 0, 0},
        WField, WExt, St) && WField > 0 && Near(WField, -WExt, 1e-12), "A_work_bookkeeping_sign");

    // Nonfinite refusal.
    std::vector<PointCharge> Bad = {Charge("a", std::nan(""), 0, 0, 0)};
    Check(!PairEnergyAll(Bad, 1.0, kDefaultNearFieldRadiusM, Energy, St) && St.Code == "REFUSED_NONFINITE",
        "A_nonfinite_charge_refused");
    Check(!PairEnergyAll(Same, std::numeric_limits<double>::infinity(), kDefaultNearFieldRadiusM, Energy, St) &&
        St.Code == "REFUSED_INVALID_EPSILON_R", "A_nonfinite_epsilon_refused");

    // Budget refusal.
    std::vector<PointCharge> Many;
    for (int I = 0; I < 4; ++I)
    {
        const std::string Id = "x" + std::to_string(I);
        Many.push_back(Charge(Id.c_str(), 1.0, double(I), 0, 0));
    }
    Check(PairEnergyAll(Many, 1.0, kDefaultNearFieldRadiusM, Energy, St), "A_four_charges_ok");
    // Duplicate ID refusal via ValidateCharges explicit max.
    std::vector<PointCharge> Dup = {Charge("a", 1.0, 0, 0, 0), Charge("a", 1.0, 2, 0, 0)};
    Check(!ValidateCharges(Dup, kDefaultNearFieldRadiusM, 2048, St) && St.Code == "REFUSED_INVALID_SOURCE_ID",
        "A_duplicate_source_id_refused");
    Check(!ValidateCharges(Many, kDefaultNearFieldRadiusM, 2, St) && St.Code == "REFUSED_BUDGET_EXCEEDED",
        "A_budget_exceeded_refused");

    std::cout << (GFailed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return GFailed == 0 ? 0 : 1;
}
