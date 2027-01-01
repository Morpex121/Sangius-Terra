// TL-DS stage 03: UCT boundary / deterministic merge / charge-transfer contracts.
// uct.hpp is consumed by AM/Convergence/ConservativeTransfer.cpp, which in turn is
// called from ZoneBodyPersistence (AuditCharge), FractureGC (SplitCharge),
// EMNetworkSubsystem (JouleHeat) and TerraSteam (SteamPressure).
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AM/Convergence/ConservativeTransfer.h"
#pragma push_macro("PI")
#undef PI
#include "AM/Convergence/uct.hpp"
#pragma pop_macro("PI")

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace UctLawTest
{
bool UctLawNear(double A, double B, double Tol = 1e-10)
{
    return std::isfinite(A) && std::isfinite(B) &&
        std::abs(A - B) <= Tol * std::max(1.0, std::max(std::abs(A), std::abs(B)));
}

bool UctLawSameState(const uct::State& A, const uct::State& B)
{
    if (A.mass_kg != B.mass_kg || A.internal_energy_J != B.internal_energy_J ||
        A.charge_C != B.charge_C || A.temperature_K != B.temperature_K ||
        A.volume_m3 != B.volume_m3) return false;
    const double av[] = { A.com_m.x, A.com_m.y, A.com_m.z,
        A.momentum_kgms.x, A.momentum_kgms.y, A.momentum_kgms.z,
        A.angular_momentum_kgm2s.x, A.angular_momentum_kgm2s.y, A.angular_momentum_kgm2s.z };
    const double bv[] = { B.com_m.x, B.com_m.y, B.com_m.z,
        B.momentum_kgms.x, B.momentum_kgms.y, B.momentum_kgms.z,
        B.angular_momentum_kgm2s.x, B.angular_momentum_kgm2s.y, B.angular_momentum_kgm2s.z };
    for (int I = 0; I < 9; ++I) if (av[I] != bv[I]) return false;
    for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J)
        if (A.inertia_kgm2.m[I][J] != B.inertia_kgm2.m[I][J]) return false;
    if (A.composition.size() != B.composition.size()) return false;
    for (size_t I = 0; I < A.composition.size(); ++I)
        if (A.composition[I].species != B.composition[I].species ||
            A.composition[I].mass_kg != B.composition[I].mass_kg) return false;
    return true;
}

uct::State UctLawPart(double Mass, double Charge, double Internal, double Temp, double X, double Y,
                      uct::CompositionMode Mode)
{
    uct::State S;
    S.mass_kg = Mass;
    S.charge_C = Charge;
    S.internal_energy_J = Internal;
    S.temperature_K = Temp;
    S.volume_m3 = 0.001 * Mass;
    S.com_m = uct::Vec3(X, Y, 0.5);
    S.momentum_kgms = uct::Vec3(0.0, 0.0, 0.0);
    S.angular_momentum_kgm2s = uct::Vec3(0.0, 0.0, 0.0);
    S.inertia_kgm2.m[0][0] = 0.05 * Mass;
    S.inertia_kgm2.m[1][1] = 0.06 * Mass;
    S.inertia_kgm2.m[2][2] = 0.07 * Mass;
    S.mode = Mode;
    if (Mode == uct::CompositionMode::Known || Mode == uct::CompositionMode::Automatic) {
        S.composition.push_back(uct::SpeciesAmount{1, 0.6 * Mass});
        S.composition.push_back(uct::SpeciesAmount{2, 0.4 * Mass});
    }
    return S;
}
} // namespace UctLawTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUctPseudoInverseLawTest,
    "Game.CrossSystem.Native.Uct.PseudoInverseBoundary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUctPseudoInverseLawTest::RunTest(const FString&)
{
    using namespace UctLawTest;
    uct::Mat3 A = uct::Mat3::zero();
    A.m[0][0] = 2.0; A.m[1][1] = 4.0; A.m[2][2] = 8.0;
    uct::Mat3 Inv; uct::Vec3 Res; int Rank = -1;
    if (!TestTrue(TEXT("diag(2,4,8) inverse"), uct::pseudo_inverse_sym(A, 1e-12, Inv, Res, Rank))) return false;
    TestEqual(TEXT("rank 3"), Rank, 3);
    TestTrue(TEXT("inverse diagonal values"),
        UctLawNear(Inv.m[0][0], 0.5) && UctLawNear(Inv.m[1][1], 0.25) &&
        UctLawNear(Inv.m[2][2], 0.125));
    TestTrue(TEXT("inverse off-diagonal zero"), Inv.m[0][1] == 0.0 && Inv.m[1][0] == 0.0);
    TestTrue(TEXT("no RHS residual is zero"), Res.x == 0.0 && Res.y == 0.0 && Res.z == 0.0);

    // Symmetric non-diagonal PSD rank 2: A * A+ * A == A and rank is 2.
    uct::Mat3 B = uct::Mat3::zero();
    B.m[0][0] = 1.0; B.m[0][1] = 1.0; B.m[1][0] = 1.0; B.m[1][1] = 1.0; B.m[2][2] = 2.0;
    if (!TestTrue(TEXT("symmetric singular rank 2"), uct::pseudo_inverse_sym(B, 1e-12, Inv, Res, Rank))) return false;
    TestEqual(TEXT("rank 2"), Rank, 2);
    bool Finite = true;
    double MaxErr = 0.0;
    for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J)
    {
        double V = 0.0;
        for (int U = 0; U < 3; ++U) for (int K = 0; K < 3; ++K) V += B.m[I][U] * Inv.m[U][K] * B.m[K][J];
        Finite = Finite && std::isfinite(V);
        MaxErr = std::max(MaxErr, std::abs(V - B.m[I][J]));
        Finite = Finite && std::isfinite(Inv.m[I][J]);
    }
    TestTrue(TEXT("finite pseudo-inverse"), Finite);
    TestTrue(TEXT("A A+ A == A"), MaxErr < 1e-12);

    uct::Mat3 Singular = uct::Mat3::zero();
    Singular.m[0][0] = 1.0; Singular.m[1][1] = 1.0;
    if (!TestTrue(TEXT("singular diagonal accepted"), uct::pseudo_inverse_sym(Singular, 1e-12, Inv, Res, Rank))) return false;
    TestTrue(TEXT("singular skipped null direction"), Rank == 2 && Inv.m[2][2] == 0.0 && UctLawNear(Inv.m[0][0], 1.0));

    uct::Mat3 Zero = uct::Mat3::zero();
    if (!TestTrue(TEXT("zero matrix pseudo-inverse"), uct::pseudo_inverse_sym(Zero, 1e-12, Inv, Res, Rank))) return false;
    TestTrue(TEXT("zero matrix rank 0 zero output"), Rank == 0 && Inv.max_abs() == 0.0);

    uct::Mat3 Indef = uct::Mat3::zero();
    Indef.m[0][0] = 1.0; Indef.m[1][1] = -1.0; Indef.m[2][2] = 2.0;
    Rank = 99;
    TestFalse(TEXT("indefinite rejected"), uct::pseudo_inverse_sym(Indef, 1e-12, Inv, Res, Rank));
    TestTrue(TEXT("rejected result leaves zero output/rank"), Rank == 0 && Inv.max_abs() == 0.0);

    TestFalse(TEXT("negative tolerance rejected"), uct::pseudo_inverse_sym(A, -1e-12, Inv, Res, Rank));
    TestFalse(TEXT("NaN tolerance rejected"), uct::pseudo_inverse_sym(A, std::numeric_limits<double>::quiet_NaN(), Inv, Res, Rank));
    uct::Mat3 Nan = A; Nan.m[0][0] = std::numeric_limits<double>::quiet_NaN();
    TestFalse(TEXT("NaN matrix rejected"), uct::pseudo_inverse_sym(Nan, 1e-12, Inv, Res, Rank));
    uct::Mat3 Inf = A; Inf.m[1][1] = std::numeric_limits<double>::infinity();
    TestFalse(TEXT("Inf matrix rejected"), uct::pseudo_inverse_sym(Inf, 1e-12, Inv, Res, Rank));
    TestTrue(TEXT("rejected matrix leaves rank 0 finite output"),
        Rank == 0 && Inv.finite() && Inv.max_abs() == 0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUctMergeDeterminismLawTest,
    "Game.CrossSystem.Native.Uct.MergeDeterminismSplitAndPolicies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUctMergeDeterminismLawTest::RunTest(const FString&)
{
    using namespace UctLawTest;
    using uct::CompositionMode;
    auto Parts = []() {
        return std::vector<uct::State>{
            UctLawPart(2.0, 3.0, 1000.0, 310.0, 0.0, 0.0, CompositionMode::Known),
            UctLawPart(3.0, -1.0, 2500.0, 310.0, 1.0, 0.0, CompositionMode::Known),
            UctLawPart(1.5, 0.5, 700.0, 310.0, 0.0, 2.0, CompositionMode::Known)
        };
    };
    const auto Base = Parts();
    const auto Ref = uct::merge(Base, uct::Policy::Strict);
    if (!TestTrue(TEXT("base merge succeeds"), Ref.ok && Ref.code == "ok")) return false;
    TestTrue(TEXT("merged totals"),
        UctLawNear(Ref.merged.mass_kg, 6.5) && UctLawNear(Ref.merged.charge_C, 2.5) &&
        UctLawNear(Ref.merged.internal_energy_J, 4200.0) && UctLawNear(Ref.merged.volume_m3, 0.0065));
    TestTrue(TEXT("composition totals"),
        Ref.merged.composition.size() == 2 &&
        UctLawNear(Ref.merged.composition[0].mass_kg, 3.9) &&
        UctLawNear(Ref.merged.composition[1].mass_kg, 2.6));
    TestTrue(TEXT("merged com mass-weighted"),
        UctLawNear(Ref.merged.com_m.x, 3.0 / 6.5) && UctLawNear(Ref.merged.com_m.y, 3.0 / 6.5));

    // 6 permutations of 3 parts repeated 50 times: bitwise identical result.
    std::vector<int> Order{0, 1, 2};
    int PermCount = 0;
    do
    {
        for (int Repeat = 0; Repeat < 50; ++Repeat)
        {
            std::vector<uct::State> P;
            for (int I : Order) P.push_back(Base[I]);
            const auto R = uct::merge(P, uct::Policy::Strict);
            if (!R.ok || !UctLawSameState(R.merged, Ref.merged) ||
                uct::hash_state(R.merged) != uct::hash_state(Ref.merged))
            {
                AddError(FString::Printf(TEXT("3-part permutation failed at repeat %d"), Repeat));
                return false;
            }
        }
        ++PermCount;
    } while (std::next_permutation(Order.begin(), Order.end()));
    TestEqual(TEXT("all 6 permutations x50 covered"), PermCount, 6);

    // 24 permutations of 4 parts.
    auto Four = Parts();
    Four.push_back(UctLawPart(2.5, -2.0, 1500.0, 310.0, -1.0, 1.0, CompositionMode::Known));
    const auto Ref4 = uct::merge(Four, uct::Policy::Strict);
    if (!TestTrue(TEXT("4-part merge succeeds"), Ref4.ok)) return false;
    Order = {0, 1, 2, 3};
    int Perm4 = 0;
    do
    {
        std::vector<uct::State> P;
        for (int I : Order) P.push_back(Four[I]);
        const auto R = uct::merge(P, uct::Policy::Strict);
        if (!R.ok || !UctLawSameState(R.merged, Ref4.merged) ||
            uct::hash_state(R.merged) != uct::hash_state(Ref4.merged)) return false;
        ++Perm4;
    } while (std::next_permutation(Order.begin(), Order.end()));
    TestEqual(TEXT("all 24 permutations covered"), Perm4, 24);
    TestTrue(TEXT("merged 4 totals"), UctLawNear(Ref4.merged.mass_kg, 9.0) &&
        UctLawNear(Ref4.merged.charge_C, 0.5) && UctLawNear(Ref4.merged.internal_energy_J, 5700.0));

    // Split back: independent children conserve mass, charge, internal energy, volume and com.
    uct::ChildSpec C0, C1;
    C0.weight = 0.4; C1.weight = 0.6;
    C0.com_m = Ref.merged.com_m; C1.com_m = Ref.merged.com_m;
    C0.inertia_kgm2 = Ref.merged.inertia_kgm2 * 0.4;
    C1.inertia_kgm2 = Ref.merged.inertia_kgm2 * 0.6;
    const auto Split = uct::split(Ref.merged, {C0, C1}, uct::Policy::Strict);
    if (!TestTrue(TEXT("strict split succeeds"), Split.ok && Split.children.size() == 2)) return false;
    TestTrue(TEXT("split conserves mass/charge/internal/volume"),
        UctLawNear(Split.children[0].mass_kg + Split.children[1].mass_kg, Ref.merged.mass_kg) &&
        UctLawNear(Split.children[0].charge_C + Split.children[1].charge_C, Ref.merged.charge_C) &&
        UctLawNear(Split.children[0].internal_energy_J + Split.children[1].internal_energy_J,
            Ref.merged.internal_energy_J) &&
        UctLawNear(Split.children[0].volume_m3 + Split.children[1].volume_m3, Ref.merged.volume_m3));
    TestTrue(TEXT("split back keeps composition"),
        Split.children[0].composition.size() == 2 && Split.children[1].composition.size() == 2 &&
        UctLawNear(Split.children[0].composition[0].mass_kg + Split.children[1].composition[0].mass_kg, 3.9));

    // Strict rejects an unknown energy conversion; AllowEnergyChannel books the defect explicitly.
    auto Moving = Parts();
    Moving[0].momentum_kgms = uct::Vec3(10.0, 0.0, 0.0);
    Moving[1].momentum_kgms = uct::Vec3(-6.0, 0.0, 0.0);
    const auto StrictDenied = uct::merge(Moving, uct::Policy::Strict);
    TestTrue(TEXT("Strict rejects dissipative merge"), !StrictDenied.ok &&
        StrictDenied.code == "merge_energy_defect");
    const auto EnergyAllowed = uct::merge(Moving, uct::Policy::AllowEnergyChannel);
    TestTrue(TEXT("AllowEnergyChannel commits with kinetic_to_internal channel"), EnergyAllowed.ok &&
        EnergyAllowed.energy_dissipated_J > 0.0 && !EnergyAllowed.channels.empty() &&
        EnergyAllowed.merged.internal_energy_J == 4200.0 + EnergyAllowed.energy_dissipated_J);

    // C05: hash_state is not a full identity criterion; mode and state_id must be checked explicitly.
    auto U = UctLawPart(1.0, 0.0, 100.0, 300.0, 0.0, 0.0, CompositionMode::Untracked);
    auto Unknown = U; Unknown.mode = CompositionMode::Unknown;
    auto IdA = U; IdA.state_id = 1;
    auto IdB = U; IdB.state_id = 2;
    TestTrue(TEXT("legacy hash does not distinguish mode"), uct::hash_state(U) == uct::hash_state(Unknown));
    TestTrue(TEXT("legacy hash does not include state_id"), uct::hash_state(IdA) == uct::hash_state(IdB));
    TestTrue(TEXT("both explicit states validate"), uct::validate(U).empty() && uct::validate(Unknown).empty());
    uct::Exchange MassIn; MassIn.mass_kg = 0.5;
    uct::Ledger LU, LK; std::string CodeU, CodeK;
    auto UnknownCopy = Unknown;
    TestFalse(TEXT("Unknown refuses mass exchange"), uct::apply_exchange(UnknownCopy, MassIn, LK, CodeK));
    TestTrue(TEXT("Unknown rejected without side effects"),
        UnknownCopy.mass_kg == Unknown.mass_kg && LK.events == 0);
    TestTrue(TEXT("Untracked accepts explicit mass exchange"),
        uct::apply_exchange(U, MassIn, LU, CodeU) && UctLawNear(U.mass_kg, 1.5) && LU.events == 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUctTransferGuardLawTest,
    "Game.CrossSystem.Native.Uct.ExchangeAndChargeGuards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUctTransferGuardLawTest::RunTest(const FString&)
{
    using namespace UctLawTest;
    using uct::CompositionMode;

    // External exchange validates all new values/ledger before publishing.
    auto S = UctLawPart(1.0, 0.0, 100.0, 300.0, 0.0, 0.0, CompositionMode::Known);
    uct::Ledger L; std::string Code;
    const auto Before = S;
    uct::Exchange Bad;
    Bad.internal_energy_J = -200.0;
    TestFalse(TEXT("overdraw internal energy rejected"), uct::apply_exchange(S, Bad, L, Code));
    TestTrue(TEXT("rejected exchange leaves state/ledger untouched"),
        S.internal_energy_J == Before.internal_energy_J && S.charge_C == Before.charge_C &&
        S.momentum_kgms.x == Before.momentum_kgms.x && L.events == 0 &&
        L.energy_in_J == 0.0 && L.energy_out_J == 0.0);
    Bad = uct::Exchange{};
    Bad.momentum_kgms = uct::Vec3(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0);
    TestFalse(TEXT("NaN momentum rejected"), uct::apply_exchange(S, Bad, L, Code));
    Bad = uct::Exchange{};
    Bad.charge_C = std::numeric_limits<double>::infinity();
    TestFalse(TEXT("Inf charge rejected"), uct::apply_exchange(S, Bad, L, Code));
    Bad = uct::Exchange{};
    Bad.composition.push_back(uct::SpeciesAmount{1, -1.0});
    TestFalse(TEXT("negative composition rejected"), uct::apply_exchange(S, Bad, L, Code));
    TestTrue(TEXT("all rejected exchanges keep state/ledger"), UctLawSameState(S, Before) && L.events == 0);

    Bad = uct::Exchange{};
    Bad.mass_kg = -2.0;
    Bad.composition.push_back(uct::SpeciesAmount{1, -1.2});
    Bad.composition.push_back(uct::SpeciesAmount{2, -0.8});
    TestFalse(TEXT("negative mass overdraw rejected"), uct::apply_exchange(S, Bad, L, Code));
    TestTrue(TEXT("negative mass leaves state/ledger"), UctLawSameState(S, Before) && L.events == 0);

    // Large background energy with tiny undeclared momentum stays visible in the ledger, no fake heat conversion.
    S.internal_energy_J = 5.0e11;
    const double InternalBefore = S.internal_energy_J;
    uct::Exchange Impulse;
    Impulse.momentum_kgms = uct::Vec3(1.e-4, 0.0, 0.0);
    Impulse.kind = uct::ExchangeKind::Source;
    if (!TestTrue(TEXT("finite tiny impulse accepted atomically"),
        uct::apply_exchange(S, Impulse, L, Code))) return false;
    TestTrue(TEXT("impulse ledger recorded once"), L.events == 1 &&
        UctLawNear(L.momentum_in.x, 1.e-4) && UctLawNear(L.momentum_in.y, 0.0));
    TestTrue(TEXT("internal energy untouched by momentum-only exchange"),
        S.internal_energy_J == InternalBefore && S.momentum_kgms.x == 1.e-4);

    // Production charge/transfer helpers used by ZoneBodyPersistence/FractureGC/EMNetwork/Steam.
    TestTrue(TEXT("AuditCharge accepts conserved signed charge"),
        TerraTransfer::AuditCharge(2.0, 300.0, -12.0, -12.0));
    TestFalse(TEXT("AuditCharge rejects missing charge"), TerraTransfer::AuditCharge(2.0, 300.0, 10.0, 9.0));
    TestFalse(TEXT("AuditCharge rejects nonfinite charge"),
        TerraTransfer::AuditCharge(2.0, 300.0, std::numeric_limits<double>::quiet_NaN(), 0.0));
    float A = 0.f, B = 0.f;
    TestTrue(TEXT("SplitCharge signed asymmetric"),
        TerraTransfer::SplitCharge(-12.f, 1.0, 3.0, A, B) && A == -3.f && B == -9.f && A + B == -12.f);
    TestFalse(TEXT("SplitCharge rejects same destination"), TerraTransfer::SplitCharge(1.f, 1.0, 1.0, A, A));
    TestFalse(TEXT("SplitCharge rejects zero volume"), TerraTransfer::SplitCharge(1.f, 0.0, 1.0, A, B));
    TestFalse(TEXT("SplitCharge rejects NaN volume"),
        TerraTransfer::SplitCharge(1.f, std::numeric_limits<double>::quiet_NaN(), 1.0, A, B));
    TestTrue(TEXT("JouleHeat positive finite"), TerraTransfer::JouleHeat(1.0, 2.0, 0.5) > 0.0 &&
        std::isfinite(TerraTransfer::JouleHeat(1.0, 2.0, 0.5)));
    TestTrue(TEXT("JouleHeat invalid returns zero"), TerraTransfer::JouleHeat(-1.0, 2.0, 0.5) == 0.0);
    const double Pa = TerraTransfer::SteamPressure(0.01801528, 373.0, 8.0, 8.314);
    TestTrue(TEXT("SteamPressure positive finite"), Pa > 0.0 && std::isfinite(Pa));
    TestTrue(TEXT("SteamPressure invalid returns zero"), TerraTransfer::SteamPressure(-1.0, 373.0, 8.0, 8.314) == 0.0);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
