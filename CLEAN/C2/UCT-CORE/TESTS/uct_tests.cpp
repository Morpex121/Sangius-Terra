// UCT-CORE · independent test suite (C++20)
// Build:  g++ -std=c++20 -O2 -I../SOURCE uct_tests.cpp -o uct_tests
// Run:    ./uct_tests results.json
#include "uct.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace uct;

static int g_fail = 0;
static int g_pass = 0;
static std::ostringstream g_json;

static std::vector<std::string> g_records;

static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL: " << name << " " << detail << "\n"; }
    std::ostringstream r;
    r << "    {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false")
      << ",\"detail\":\"" << detail << "\"}";
    g_records.push_back(r.str());
}

static std::string num(double v) {
    std::ostringstream o; o.precision(17); o << v; return o.str();
}

// ---------------------------------------------------------------- builders

static std::vector<MassPoint> lattice_points(int n, const Vec3& origin, double spacing, double total_mass) {
    std::vector<MassPoint> pts;
    const double m = total_mass / double(n * n * n);
    for (int ix = 0; ix < n; ++ix)
        for (int iy = 0; iy < n; ++iy)
            for (int iz = 0; iz < n; ++iz)
                pts.push_back({m, Vec3(origin.x + spacing * ix, origin.y + spacing * iy, origin.z + spacing * iz)});
    return pts;
}

static State demo_body() {
    auto pts = lattice_points(4, Vec3(1.0, 2.0, 3.0), 0.1, 2.0);
    State s = from_mass_points(pts, Vec3(0.3, -0.2, 0.1), Vec3(0.4, 0.1, -0.3), 5.0, 1200.0, 0.004);
    s.composition = {{1, 1.2}, {2, 0.8}};
    return s;
}

static std::vector<ChildSpec> half_specs(const State& parent, const std::vector<MassPoint>& pts) {
    std::vector<MassPoint> left, right;
    const double cut = parent.com_m.x;
    for (const auto& p : pts) (p.pos.x < cut ? left : right).push_back(p);
    std::vector<ChildSpec> specs;
    specs.push_back(spec_from_points(left, parent.mass_kg));
    specs.push_back(spec_from_points(right, parent.mass_kg));
    return specs;
}

// naive operator: each extensive quantity scaled by weight (the D-001 pattern)
static std::vector<State> naive_split(const State& parent, const std::vector<ChildSpec>& specs) {
    Derived d; std::string e; derive(parent, d, e);
    std::vector<State> out;
    for (const auto& c : specs) {
        State s;
        s.mass_kg = c.weight * parent.mass_kg;
        s.com_m = c.com_m;
        s.momentum_kgms = parent.momentum_kgms * c.weight;
        s.angular_momentum_kgm2s = parent.angular_momentum_kgm2s * c.weight;
        s.inertia_kgm2 = c.inertia_kgm2;
        s.internal_energy_J = c.weight * parent.internal_energy_J;
        s.charge_C = c.weight * parent.charge_C;
        s.temperature_K = parent.temperature_K;
        s.volume_m3 = c.weight * parent.volume_m3;
        for (const auto& sp : parent.composition) s.composition.push_back({sp.species, sp.mass_kg * c.weight});
        out.push_back(std::move(s));
    }
    return out;
}

// ---------------------------------------------------------------- tests

static void test_analytic_split() {
    auto pts = lattice_points(4, Vec3(1.0, 2.0, 3.0), 0.1, 2.0);
    State parent = from_mass_points(pts, Vec3(0.3, -0.2, 0.1), Vec3(0.4, 0.1, -0.3), 5.0, 1200.0, 0.004);
    parent.composition = {{1, 1.2}, {2, 0.8}};
    auto specs = half_specs(parent, pts);
    SplitResult r = split(parent, specs, Policy::Strict);
    check(r.ok, "analytic/split_by_points_ok", r.code);
    if (!r.ok) return;
    Defects d = audit(parent, r.children);
    check(d.max() < 1e-12, "analytic/split_defects_below_1e-12",
          "max=" + num(d.max()) + " mass=" + num(d.mass) + " mom=" + num(d.momentum) +
          " ang=" + num(d.angular) + " en=" + num(d.energy) + " charge=" + num(d.charge));
    check(d.angular < 1e-12 && d.kinetic < 1e-12 && d.energy < 1e-12,
          "analytic/split_conserves_L_and_KE", "ang=" + num(d.angular) + " ke=" + num(d.kinetic));
    // merge back
    MergeResult m = merge(r.children, Policy::Strict);
    check(m.ok, "analytic/merge_ok", m.code);
    if (m.ok) {
        Defects d2 = audit(parent, {m.merged});
        check(d2.max() < 1e-12, "analytic/roundtrip_state_restored", "max=" + num(d2.max()));
        check((m.merged.inertia_kgm2 - parent.inertia_kgm2).max_abs() < 1e-12 * std::max(1.0, parent.inertia_kgm2.max_abs()),
              "analytic/roundtrip_inertia_restored", num((m.merged.inertia_kgm2 - parent.inertia_kgm2).max_abs()));
    }
    // naive operator is detected as non-conservative
    auto naive = naive_split(parent, specs);
    Defects dn = audit(parent, naive);
    RigidDefect rd = rigid_field_defect(parent, naive);
    check(rd.momentum > 1e-3 && rd.angular > 1e-3,
          "analytic/naive_weight_split_violates_rigid_field",
          "rigid_momentum=" + num(rd.momentum) + " rigid_angular=" + num(rd.angular) + " totals_angular=" + num(dn.angular));
    RigidDefect rd_exact = rigid_field_defect(parent, r.children);
    check(rd_exact.momentum < 1e-12 && rd_exact.angular < 1e-12, "analytic/exact_split_matches_rigid_field",
          "mom=" + num(rd_exact.momentum) + " ang=" + num(rd_exact.angular));
    // double-charge operator (FractureGC pattern) is detected
    auto doubled = r.children;
    for (auto& c : doubled) c.charge_C = parent.charge_C;
    Defects dq = audit(parent, doubled);
    check(dq.charge > 0.4, "analytic/double_charge_detected", "charge=" + num(dq.charge));
}

static void test_negative() {
    State good = demo_body();
    const std::string base = validate(good);
    check(base.empty(), "negative/parent_valid", base);

    auto expect_invalid = [&](const std::string& name, const State& s) {
        const std::string e = validate(s);
        check(!e.empty(), "negative/" + name, "code=" + (e.empty() ? std::string("ACCEPTED") : e));
    };
    { State s = good; s.mass_kg = -1.0; expect_invalid("negative_mass", s); }
    { State s = good; s.mass_kg = std::numeric_limits<double>::quiet_NaN(); expect_invalid("nan_mass", s); }
    { State s = good; s.com_m.x = std::numeric_limits<double>::infinity(); expect_invalid("inf_com", s); }
    { State s = good; s.internal_energy_J = -1.0; expect_invalid("negative_internal_energy", s); }
    { State s = good; s.temperature_K = 0.0; expect_invalid("zero_temperature", s); }
    { State s = good; s.volume_m3 = -0.1; expect_invalid("negative_volume", s); }
    { State s = good; s.inertia_kgm2.m[0][1] = 0.5; expect_invalid("asymmetric_inertia", s); }
    { State s = good; s.inertia_kgm2 = Mat3::identity() * -1.0; expect_invalid("negative_inertia", s); }
    { State s = good; s.inertia_kgm2.m[0][0] = 100.0; expect_invalid("inertia_triangle_violated", s); }
    { State s = good; s.composition[0].mass_kg += 1.0; expect_invalid("composition_mass_mismatch", s); }
    { State s = good; s.charge_C = std::numeric_limits<double>::quiet_NaN(); expect_invalid("nan_charge", s); }
    { State s = good; s.inertia_kgm2 = Mat3::zero(); expect_invalid("spin_without_inertia", s); }

    // split-level rejections
    auto pts = lattice_points(4, Vec3(1.0, 2.0, 3.0), 0.1, 2.0);
    auto specs = half_specs(good, pts);
    {
        auto bad = specs; bad[0].weight = 0.7; bad[1].weight = 0.7;
        SplitResult r = split(good, bad, Policy::Strict);
        check(!r.ok && r.code == "weights_not_normalized", "negative/weights_not_normalized", r.code);
    }
    {
        auto bad = specs; bad[0].weight = 0.0;
        SplitResult r = split(good, bad, Policy::Strict);
        check(!r.ok && r.code == "child_spec_invalid", "negative/zero_weight_child", r.code);
    }
    {
        auto bad = specs; bad[0].weight = -0.5; bad[1].weight = 1.5;
        SplitResult r = split(good, bad, Policy::Strict);
        check(!r.ok && r.code == "child_spec_invalid", "negative/negative_weight_child", r.code);
    }
    {
        std::vector<ChildSpec> empty;
        SplitResult r = split(good, empty, Policy::Strict);
        check(!r.ok && r.code == "no_children", "negative/no_children", r.code);
    }
    {
        // centres that do not reproduce the parent centre of mass
        auto bad = specs; bad[0].com_m.x += 0.3; bad[1].com_m.x += 0.3;
        SplitResult r = split(good, bad, Policy::Strict);
        check(!r.ok && r.code == "center_mismatch", "negative/center_mismatch_strict", r.code);
        SplitResult r2 = split(good, bad, Policy::AllowCenterRelax | Policy::AllowEnergyChannel);
        check(r2.ok, "negative/center_mismatch_relaxed_accepted", r2.code);
    }
    {
        // point-like children: zero inertia, angular momentum cannot be carried rigidly
        auto bad = specs;
        for (auto& c : bad) c.inertia_kgm2 = Mat3::zero();
        SplitResult r = split(good, bad, Policy::Strict);
        check(!r.ok && r.code == "angular_momentum_incompatible", "negative/point_children_strict", r.code);
        SplitResult r2 = split(good, bad, Policy::AllowEnergyChannel);
        // if accepted: angular momentum must be conserved and the energy channel accounted
        if (r2.ok) {
            Defects d = audit(good, r2.children);
            const double ch = r2.energy_channel_J;
            check(d.angular < 1e-9, "negative/point_children_energy_channel_L_conserved", "ang=" + num(d.angular));
            check(std::abs((totals(r2.children).energy_J) - (good.internal_energy_J + totals({good}).kinetic_J)) < 1e-9,
                  "negative/point_children_energy_channel_energy_conserved",
                  "E_kids=" + num(totals(r2.children).energy_J) + " E_parent=" +
                  num(good.internal_energy_J + totals({good}).kinetic_J) + " channel=" + num(ch));
        } else {
            check(r2.code == "insufficient_internal_energy" || r2.code == "inertia_singular",
                  "negative/point_children_channel_or_reject", r2.code);
        }
    }
    {
        // atomicity: a rejected split must not modify the parent
        State copy = good;
        auto bad = specs; bad[0].weight = 0.7;
        SplitResult r = split(good, bad, Policy::Strict);
        check(!r.ok && hash_state(good) == hash_state(copy) && good.mass_kg == copy.mass_kg,
              "negative/rejection_leaves_parent_untouched", r.code);
    }
    {
        // insufficient internal energy: children need kinetic energy that the parent does not have
        State p = good; p.internal_energy_J = 0.0;
        auto bad = specs; for (auto& c : bad) c.inertia_kgm2 = Mat3::zero();
        SplitResult r = split(p, bad, Policy::AllowEnergyChannel);
        check(!r.ok && (r.code == "insufficient_internal_energy" || r.code == "kinetic_energy_incompatible" ||
                        r.code == "inertia_singular"),
              "negative/insufficient_internal_energy", r.code);
    }
}

static void test_random_splits() {
    std::mt19937_64 rng(0xC0FFEE123456789ULL);
    std::uniform_real_distribution<double> U(0.0, 1.0);
    double max_defect = 0.0, max_rt = 0.0;
    int accepted = 0, rejected = 0;
    const int N = 1000;
    double worst_mass = 0, worst_mom = 0, worst_ang = 0, worst_en = 0, worst_q = 0, worst_comp = 0, worst_com = 0;
    for (int t = 0; t < N; ++t) {
        const int np = 4 + int(U(rng) * 30);
        std::vector<MassPoint> pts;
        const double total = 0.1 + U(rng) * 20.0;
        std::vector<double> raw(np);
        double s = 0.0;
        for (auto& w : raw) { w = 0.05 + U(rng); s += w; }
        for (int i = 0; i < np; ++i)
            pts.push_back({total * raw[i] / s, Vec3((U(rng) - 0.5) * 4.0, (U(rng) - 0.5) * 4.0, (U(rng) - 0.5) * 4.0)});
        const Vec3 vel(U(rng) - 0.5, U(rng) - 0.5, U(rng) - 0.5);
        const Vec3 om(U(rng) - 0.5, U(rng) - 0.5, U(rng) - 0.5);
        State parent = from_mass_points(pts, vel, om, (U(rng) - 0.5) * 10.0, U(rng) * 1000.0, U(rng));
        const double f1 = U(rng), f2 = 1.0 - f1;
        parent.composition = {{0, parent.mass_kg * f1}, {3, parent.mass_kg * f2}};
        // random partition into k groups (labels assigned by random permutation of the point order)
        const int kmax = std::min(6, np);
        const int k = 2 + int(U(rng) * (kmax - 1));
        std::vector<int> perm(np);
        for (int i = 0; i < np; ++i) perm[i] = i;
        std::shuffle(perm.begin(), perm.end(), rng);
        std::vector<int> group(np, 0);
        for (int i = 0; i < np; ++i) group[perm[i]] = i % k;
        SplitResult r = split_by_mass_points(parent, pts, group, k, Policy::Strict);
        if (!r.ok) { ++rejected; continue; }
        ++accepted;
        Defects d = audit(parent, r.children);
        worst_mass = std::max(worst_mass, d.mass);
        worst_mom = std::max(worst_mom, d.momentum);
        worst_ang = std::max(worst_ang, d.angular);
        worst_en = std::max(worst_en, d.energy);
        worst_q = std::max(worst_q, d.charge);
        worst_comp = std::max(worst_comp, d.composition);
        worst_com = std::max(worst_com, d.com);
        max_defect = std::max(max_defect, d.max());
        MergeResult m = merge(r.children, Policy::Strict);
        if (m.ok) {
            Defects d2 = audit(parent, {m.merged});
            max_rt = std::max(max_rt, d2.max());
            const double di = (m.merged.inertia_kgm2 - parent.inertia_kgm2).max_abs() /
                              std::max(1.0, parent.inertia_kgm2.max_abs());
            max_rt = std::max(max_rt, di);
        } else {
            ++rejected;
        }
    }
    check(accepted >= 990, "random/1000_splits_accepted", "accepted=" + std::to_string(accepted) + " rejected=" + std::to_string(rejected));
    check(max_defect < 1e-11, "random/split_defects_below_1e-11", "max=" + num(max_defect));
    check(worst_mass < 1e-12 && worst_mom < 1e-12 && worst_ang < 1e-12 && worst_en < 1e-12 &&
          worst_q < 1e-12 && worst_comp < 1e-12 && worst_com < 1e-12,
          "random/per_quantity_defects_below_1e-12",
          "mass=" + num(worst_mass) + " mom=" + num(worst_mom) + " ang=" + num(worst_ang) +
          " en=" + num(worst_en) + " q=" + num(worst_q) + " comp=" + num(worst_comp) + " com=" + num(worst_com));
    check(max_rt < 1e-11, "random/roundtrip_error_below_1e-11", "max=" + num(max_rt));
    { std::ostringstream r; r << "    {\"name\":\"random/raw_summary\",\"ok\":true,\"detail\":\"accepted=" << accepted
           << " max_defect=" << max_defect << " max_roundtrip=" << max_rt << "\"}"; g_records.push_back(r.str()); }
}

static void test_random_inconsistent() {
    // random child specifications that do NOT come from a real sub-geometry
    std::mt19937_64 rng(0xABCDEF0123456789ULL);
    std::uniform_real_distribution<double> U(0.0, 1.0);
    int strict_rejected = 0, channel_accepted = 0, channel_rejected = 0, total = 0;
    double max_L_err = 0.0, max_E_err = 0.0;
    for (int t = 0; t < 1000; ++t) {
        State parent = demo_body();
        const int k = 2 + int(U(rng) * 4);
        std::vector<ChildSpec> specs(k);
        double wsum = 0.0;
        for (auto& c : specs) { c.weight = 0.05 + U(rng); wsum += c.weight; }
        Vec3 wc;
        for (auto& c : specs) {
            c.weight /= wsum;
            // random offset around the parent com
            const Vec3 off((U(rng) - 0.5) * 0.2, (U(rng) - 0.5) * 0.2, (U(rng) - 0.5) * 0.2);
            c.com_m = parent.com_m + off;
            // random SPD inertia
            const double a = 0.01 + U(rng) * 0.05, b = 0.01 + U(rng) * 0.05, d = 0.01 + U(rng) * 0.05;
            c.inertia_kgm2.m[0][0] = a; c.inertia_kgm2.m[1][1] = b; c.inertia_kgm2.m[2][2] = d;
            wc += c.com_m * c.weight;
        }
        // recentre the child centres so that the mass-weighted mean equals the parent com
        const Vec3 shift = parent.com_m - wc;
        for (auto& c : specs) c.com_m += shift;
        total++;
        SplitResult strict = split(parent, specs, Policy::Strict);
        if (!strict.ok) ++strict_rejected;
        SplitResult ch = split(parent, specs, Policy::AllowEnergyChannel);
        if (ch.ok) {
            ++channel_accepted;
            Defects d = audit(parent, ch.children);
            max_L_err = std::max(max_L_err, d.angular);
            // total energy incl. internal channel equals the parent's mechanical + internal energy
            const double Ep = parent.internal_energy_J + totals({parent}).kinetic_J;
            const double Ek = totals(ch.children).energy_J;
            max_E_err = std::max(max_E_err, std::abs(Ek - Ep) / std::max(1.0, Ep));
        } else {
            ++channel_rejected;
        }
    }
    check(total == 1000 && strict_rejected == 1000, "inconsistent/strict_rejects_all_arbitrary_geometries",
          "rejected=" + std::to_string(strict_rejected) + "/1000");
    check(channel_accepted + channel_rejected == 1000, "inconsistent/energy_channel_total_accounted",
          "accepted=" + std::to_string(channel_accepted) + " rejected=" + std::to_string(channel_rejected));
    check(max_L_err < 1e-9, "inconsistent/energy_channel_conserves_angular_momentum", "max_L_err=" + num(max_L_err));
    check(max_E_err < 1e-9, "inconsistent/energy_channel_conserves_total_energy", "max_E_err=" + num(max_E_err));
    { std::ostringstream r; r << "    {\"name\":\"inconsistent/raw_summary\",\"ok\":true,\"detail\":\"channel_accepted=" << channel_accepted
           << " channel_rejected=" << channel_rejected << "\"}"; g_records.push_back(r.str()); }
}

static void test_cycles() {
    auto pts = lattice_points(4, Vec3(1.0, 2.0, 3.0), 0.1, 2.0);
    State parent = from_mass_points(pts, Vec3(0.3, -0.2, 0.1), Vec3(0.4, 0.1, -0.3), 5.0, 1200.0, 0.004);
    parent.composition = {{1, 1.2}, {2, 0.8}};
    State cur = parent;
    double max_drift = 0.0;
    const int cycles = 200;
    for (int i = 0; i < cycles; ++i) {
        auto specs = half_specs(cur, [&] {
            // regenerate points from the current state's bounding box: use the demo lattice
            return pts;
        }());
        // rebuild specs from the current com so the split stays centred
        if (i > 0) {
            for (auto& s : specs) { s.com_m = s.com_m + (cur.com_m - parent.com_m); }
        }
        SplitResult r = split(cur, specs, Policy::Strict);
        if (!r.ok) { check(false, "cycles/split_ok", r.code); return; }
        MergeResult m = merge(r.children, Policy::Strict);
        if (!m.ok) { check(false, "cycles/merge_ok", m.code); return; }
        cur = m.merged;
        Defects d = audit(parent, {cur});
        max_drift = std::max(max_drift, d.max());
    }
    check(max_drift < 1e-10, "cycles/200_split_merge_cycles_drift", "max_drift=" + num(max_drift));
}

static void test_permutation_determinism() {
    auto pts = lattice_points(4, Vec3(1.0, 2.0, 3.0), 0.1, 2.0);
    State parent = from_mass_points(pts, Vec3(0.3, -0.2, 0.1), Vec3(0.4, 0.1, -0.3), 5.0, 1200.0, 0.004);
    parent.composition = {{1, 1.2}, {2, 0.8}};
    auto specs = half_specs(parent, pts);
    SplitResult a = split(parent, specs, Policy::Strict);
    SplitResult b = split(parent, specs, Policy::Strict);
    check(a.ok && b.ok && hash_state(a.children[0]) == hash_state(b.children[0]) &&
          hash_state(a.children[1]) == hash_state(b.children[1]), "determinism/identical_inputs_identical_bits", "");
    auto rev = specs; std::reverse(rev.begin(), rev.end());
    SplitResult c = split(parent, rev, Policy::Strict);
    check(c.ok && hash_state(c.children[0]) == hash_state(a.children[1]) &&
          hash_state(c.children[1]) == hash_state(a.children[0]),
          "determinism/child_order_permutation_is_exact", c.code);
    // order of the merge input does not change the merged state
    auto kids = a.children;
    MergeResult m1 = merge(kids, Policy::Strict);
    std::reverse(kids.begin(), kids.end());
    MergeResult m2 = merge(kids, Policy::Strict);
    check(m1.ok && m2.ok && hash_state(m1.merged) == hash_state(m2.merged), "determinism/merge_order_independent", "");
}

static void test_ownership_exchange() {
    State s = demo_body();
    s.owner_id = 7; s.state_id = 42;
    Holder a{true, 7, s}, b{false, 9, {}};
    std::string code;
    check(transfer_ownership(a, b, code), "ownership/transfer_ok", code);
    check(!a.valid && b.valid && b.owner == 9, "ownership/source_emptied_target_owns", code);
    Holder c{true, 11, demo_body()};
    check(!transfer_ownership(b, c, code) && code == "target_occupied", "ownership/double_ownership_refused", code);
    Holder empty{false, 12, {}};
    check(!transfer_ownership(empty, c, code) && code == "source_empty", "ownership/empty_source_refused", code);

    // exchange with explicit ledger
    State st = demo_body();
    Ledger led;
    Exchange ex;
    ex.mass_kg = 0.5; ex.charge_C = 1.0; ex.internal_energy_J = 10.0;
    ex.momentum_kgms = Vec3(1.0, 0.0, 0.0); ex.point_m = Vec3(0, 0, 1.0); ex.has_point = true;
    ex.composition = {{1, 0.3}, {2, 0.2}};
    const State before = st;
    check(apply_exchange(st, ex, led, code), "exchange/apply_ok", code);
    check(std::abs(st.mass_kg - (before.mass_kg + 0.5)) < 1e-12, "exchange/mass_accounted", "");
    check(std::abs(led.mass_in_kg - 0.5) < 1e-12 && led.events == 1, "exchange/ledger_mass_in", "");
    check((st.angular_momentum_kgm2s - before.angular_momentum_kgm2s - Vec3(0, 1.0, 0)).norm() < 1e-12,
          "exchange/impulse_at_point_angular_momentum", "");
    // rejected exchange leaves the state untouched
    Exchange bad;
    bad.mass_kg = -100.0; bad.composition = {{1, -100.0}};
    const State snap = st;
    check(!apply_exchange(st, bad, led, code) && hash_state(st) == hash_state(snap),
          "exchange/negative_mass_rejected_atomically", code);
    // mass that does not carry its species is rejected
    Exchange bad2; bad2.mass_kg = 1.0;
    check(!apply_exchange(st, bad2, led, code) && code == "exchange_composition_mismatch",
          "exchange/composition_must_track_mass", code);
    // negative internal energy rejected
    Exchange bad3; bad3.internal_energy_J = -1e9;
    check(!apply_exchange(st, bad3, led, code) && hash_state(st) == hash_state(snap),
          "exchange/negative_internal_energy_rejected", code);
}

static void test_timing() {
    auto pts = lattice_points(4, Vec3(1.0, 2.0, 3.0), 0.1, 2.0);
    State parent = from_mass_points(pts, Vec3(0.3, -0.2, 0.1), Vec3(0.4, 0.1, -0.3), 5.0, 1200.0, 0.004);
    parent.composition = {{1, 1.2}, {2, 0.8}};
    auto specs = half_specs(parent, pts);
    const int iters = 20000;
    SplitResult r;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < iters; ++i) r = split(parent, specs, Policy::Strict);
    auto t1 = std::chrono::steady_clock::now();
    MergeResult m;
    for (int i = 0; i < iters; ++i) m = merge(r.children, Policy::Strict);
    auto t2 = std::chrono::steady_clock::now();
    const double split_ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / iters;
    const double merge_ns = std::chrono::duration<double, std::nano>(t2 - t1).count() / iters;
    check(r.ok && m.ok, "timing/ops_ok", r.code + m.code);
    { std::ostringstream r; r << "    {\"name\":\"timing/perf\",\"ok\":true,\"detail\":\"split_ns=" << split_ns
           << " merge_ns=" << merge_ns << " sizeof_state=" << sizeof(State)
           << " sizeof_childspec=" << sizeof(ChildSpec) << "\"}"; g_records.push_back(r.str()); }
    std::cout << "timing: split " << split_ns << " ns, merge " << merge_ns << " ns, sizeof(State)=" << sizeof(State) << "\n";
}


static void test_merge_dissipation() {
    // two bodies with opposite momenta: an inelastic merge dissipates kinetic energy
    State a = demo_body();
    State b = a;
    a.momentum_kgms = Vec3(+5.0, 0.0, 0.0);
    b.momentum_kgms = Vec3(-5.0, 0.0, 0.0);
    b.com_m = a.com_m + Vec3(1.0, 0.0, 0.0);
    a.angular_momentum_kgm2s = a.com_m.cross(a.momentum_kgms);
    b.angular_momentum_kgm2s = b.com_m.cross(b.momentum_kgms);
    MergeResult strict = merge({a, b}, Policy::Strict);
    check(!strict.ok && strict.code == "merge_energy_defect", "merge/strict_rejects_inelastic_merge", strict.code);
    MergeResult ch = merge({a, b}, Policy::AllowEnergyChannel);
    check(ch.ok, "merge/energy_channel_accepts_inelastic_merge", ch.code);
    if (ch.ok) {
        const double Eparts = totals({a, b}).energy_J;
        const double Emerged = ch.merged.internal_energy_J + totals({ch.merged}).kinetic_J;
        check(std::abs(Eparts - Emerged) < 1e-9 * std::max(1.0, Eparts), "merge/dissipated_energy_booked_to_internal",
              "parts=" + num(Eparts) + " merged=" + num(Emerged) + " dissipated=" + num(ch.energy_dissipated_J));
        check(ch.merged.internal_energy_J > a.internal_energy_J + b.internal_energy_J + 1.0 &&
              ch.energy_dissipated_J > 1.0, "merge/dissipation_positive_and_booked",
              "U=" + num(ch.merged.internal_energy_J) + " diss=" + num(ch.energy_dissipated_J));
    }
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "uct_results.json";
    test_analytic_split();
    test_negative();
    test_random_splits();
    test_random_inconsistent();
    test_cycles();
    test_permutation_determinism();
    test_ownership_exchange();
    test_merge_dissipation();
    test_timing();
    g_json << "{\n  \"tests\": [\n";
    for (size_t i = 0; i < g_records.size(); ++i) g_json << g_records[i] << (i + 1 < g_records.size() ? ",\n" : "\n");
    g_json << "  ],\n  \"pass\": " << g_pass << ",\n  \"fail\": " << g_fail << "\n}\n";
    std::ofstream f(out); f << g_json.str();
    std::cout << "pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
