// OPUS independent audit · UCT adversarial probes (C++20)
// Deliberately independent arithmetic: every conservation check recomputes totals from
// raw State fields instead of calling uct::totals()/audit().
#include "uct.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>
using namespace uct;

static int g_pass = 0, g_fail = 0;
static std::vector<std::string> g_rec;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream o; o.precision(6);
    o << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false") << ",\"detail\":\"" << detail << "\"}";
    g_rec.push_back(o.str());
}
static std::string N(double v) { std::ostringstream o; o.precision(6); o << v; return o.str(); }

// ---- independent totals (NOT uct::totals)
struct MyTotals { double m=0; Vec3 p; Vec3 l; double u=0; double q=0; Vec3 com; double vol=0; };
static MyTotals my_totals(const std::vector<State>& v) {
    MyTotals t;
    for (const auto& s : v) {
        t.m += s.mass_kg; t.p += s.momentum_kgms; t.l += s.angular_momentum_kgm2s;
        t.u += s.internal_energy_J; t.q += s.charge_C; t.vol += s.volume_m3;
        t.com += s.com_m * s.mass_kg;
    }
    if (t.m > 0) t.com = t.com / t.m;
    return t;
}
// independent kinetic energy: |P|^2/(2m) + 1/2 w.I.w  with w from I^-1 (L - r x P)
// independent spin KE via a self-written symmetric pseudo-inverse (eigen-decomposition of I)
static double my_ke(const State& s) {
    const double m = s.mass_kg;
    if (!(m > 0)) return 0;
    const Vec3 v = s.momentum_kgms / m;
    const Vec3 Lc = s.angular_momentum_kgm2s - s.com_m.cross(s.momentum_kgms);
    double ke = 0.5 * m * v.norm2();
    // Jacobi eigen-decomposition of the symmetric 3x3 inertia
    double a[3][3]; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) a[i][j] = s.inertia_kgm2.m[i][j];
    double V[3][3] = {{1,0,0},{0,1,0},{0,0,1}};
    for (int sweep = 0; sweep < 100; ++sweep) {
        int p = 0, q = 1; double mx = 0;
        for (int i = 0; i < 3; ++i) for (int j = i + 1; j < 3; ++j)
            if (std::abs(a[i][j]) > mx) { mx = std::abs(a[i][j]); p = i; q = j; }
        if (mx < 1e-300) break;
        const double th = 0.5 * std::atan2(2 * a[p][q], a[q][q] - a[p][p]);
        const double c = std::cos(th), sn = std::sin(th);
        for (int i = 0; i < 3; ++i) {
            const double ap = a[i][p], aq = a[i][q];
            a[i][p] = c * ap - sn * aq; a[i][q] = sn * ap + c * aq;
        }
        for (int i = 0; i < 3; ++i) {
            const double ap = a[p][i], aq = a[q][i];
            a[p][i] = c * ap - sn * aq; a[q][i] = sn * ap + c * aq;
        }
        for (int i = 0; i < 3; ++i) {
            const double vp = V[i][p], vq = V[i][q];
            V[i][p] = c * vp - sn * vq; V[i][q] = sn * vp + c * vq;
        }
    }
    double lmax = 0; for (int k = 0; k < 3; ++k) lmax = std::max(lmax, std::abs(a[k][k]));
    for (int k = 0; k < 3; ++k) {
        const double lam = a[k][k];
        if (!(lam > 1e-12 * std::max(1.0, lmax))) continue;         // zero-inertia direction: no spin
        const Vec3 vk(V[0][k], V[1][k], V[2][k]);
        const double proj = vk.dot(Lc);
        ke += 0.5 * proj * proj / lam;
    }
    return ke;
}

static std::vector<MassPoint> blob(int n, double mass, double scale, unsigned seed) {
    std::mt19937 g(seed);
    std::uniform_real_distribution<double> d(-scale, scale);
    std::vector<MassPoint> pts;
    for (int i = 0; i < n; ++i) pts.push_back({mass / n, Vec3(d(g), d(g), d(g))});
    return pts;
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "uct_audit.json";

    // ---------- 1. mutant equivalence: negative-definite inertia is rejected even without the PSD check
    {
        State s = from_mass_points(blob(8, 2.0, 0.1, 1), Vec3(0.3, 0, 0), Vec3(0, 0, 0.5), 1e-3, 100.0, 0.01);
        // hand-made non-PSD inertia: diag(-1, 1, 1) (also violates the triangle inequality)
        State bad = s;
        bad.inertia_kgm2 = Mat3{};
        bad.inertia_kgm2.m[0][0] = -1.0; bad.inertia_kgm2.m[1][1] = 1.0; bad.inertia_kgm2.m[2][2] = 1.0;
        const std::string e = validate(bad);
        check(!e.empty(), "uct/non_psd_inertia_rejected", e);
        check(e == "inertia_not_psd" || e == "inertia_triangle_violated" || e == "kinetic_energy_negative",
              "uct/non_psd_rejection_reason", e);
        // child spec with non-PSD inertia
        ChildSpec c; c.weight = 1.0; c.com_m = s.com_m;
        c.inertia_kgm2 = bad.inertia_kgm2;
        SplitResult r = split(s, {c}, Policy::Strict);
        check(!r.ok, "uct/non_psd_child_spec_rejected", r.code);
        // a state whose inertia is negative but triangle-consistent: diag(-1, -1, -1) + big offset?
        // diag(-1,1,1) already violates triangle; use a genuine PSD-failure that keeps the triangle:
        // e = (-0.001, 2, 2): triangle 2 <= -0.001+2 + tol -> violated by 0.001 > 1e-9 -> caught too.
        State bad2 = s; bad2.inertia_kgm2 = Mat3{};
        bad2.inertia_kgm2.m[0][0] = -1e-12; bad2.inertia_kgm2.m[1][1] = 1.0; bad2.inertia_kgm2.m[2][2] = 1.0;
        const std::string e2 = validate(bad2);
        // NOTE: -1e-12 is within the absolute floor tol*max(1,|I|) = 1e-9 -> accepted by design
        // the state carries spin, so derive() also flags the zero-inertia direction; either
        // rejection is acceptable.  What matters is that a -1e-12 eigen value is NOT flagged as
        // non-PSD (it is inside the absolute floor tol*max(1,|I|) = 1e-9).
        check(e2.find("inertia_not_psd") == std::string::npos, "uct/tiny_negative_inertia_not_psd_flag", e2);
    }

    // ---------- 2. randomized split/merge conservation (own arithmetic), 500 cases
    {
        int bad = 0; double worstE = 0, worstL = 0, worstP = 0, worstM = 0, worstC = 0;
        std::mt19937 g(7);
        for (int it = 0; it < 500; ++it) {
            const int n = 4 + (it % 20);
            const double mass = 0.05 + 5.0 * std::uniform_real_distribution<double>(0, 1)(g);
            const double scale = 0.01 + 1.0 * std::uniform_real_distribution<double>(0, 1)(g);
            auto pts = blob(n, mass, scale, 1000 + it);
            Vec3 vel(std::uniform_real_distribution<double>(-5, 5)(g),
                     std::uniform_real_distribution<double>(-5, 5)(g),
                     std::uniform_real_distribution<double>(-5, 5)(g));
            Vec3 om(std::uniform_real_distribution<double>(-3, 3)(g),
                    std::uniform_real_distribution<double>(-3, 3)(g),
                    std::uniform_real_distribution<double>(-3, 3)(g));
            State parent = from_mass_points(pts, vel, om, 1e-6 * (it % 7), 50.0 + it, 0.01);
            parent.composition = {{1u, mass * 0.4}, {2u, mass * 0.6}};
            // random grouping into 2..4 groups by position along a random axis
            const int ng = 2 + (it % 3);
            Vec3 ax(std::cos(0.7 * it), std::sin(0.7 * it), 0.3 * std::cos(1.3 * it));
            std::vector<std::pair<double, int>> order;
            for (size_t i = 0; i < pts.size(); ++i) order.push_back({pts[i].pos.dot(ax), int(i)});
            std::sort(order.begin(), order.end());
            std::vector<int> group_of(pts.size(), 0);
            for (size_t i = 0; i < order.size(); ++i) group_of[order[i].second] = int(i * ng / order.size());
            SplitResult sp = split_by_mass_points(parent, pts, group_of, ng, Policy::AllowEnergyChannel);
            if (!sp.ok) { ++bad; continue; }
            const MyTotals tp = my_totals({parent});
            const MyTotals tc = my_totals(sp.children);
            const double sc = std::max(1.0, tp.m);
            worstM = std::max(worstM, std::abs(tp.m - tc.m) / sc);
            worstP = std::max(worstP, (tp.p - tc.p).norm() / std::max(1.0, tp.p.norm()));
            worstL = std::max(worstL, (tp.l - tc.l).norm() / std::max(1.0, tp.l.norm()));
            worstC = std::max(worstC, std::abs(tp.q - tc.q) / std::max(1.0, std::abs(tp.q)));
            double E0 = 0, E1 = 0;
            E0 = tp.u + my_ke(parent);
            for (const auto& c : sp.children) E1 += c.internal_energy_J + my_ke(c);
            worstE = std::max(worstE, std::abs(E1 - E0) / std::max(1.0, std::abs(E0)));
            // merge back
            MergeResult mg = merge(sp.children, Policy::AllowEnergyChannel);
            if (!mg.ok) { ++bad; continue; }
            const MyTotals tm = my_totals({mg.merged});
            worstM = std::max(worstM, std::abs(tm.m - tp.m) / sc);
            worstP = std::max(worstP, (tm.p - tp.p).norm() / std::max(1.0, tp.p.norm()));
            worstL = std::max(worstL, (tm.l - tp.l).norm() / std::max(1.0, tp.l.norm()));
            const double Em = tm.u + my_ke(mg.merged);
            worstE = std::max(worstE, std::abs(Em - E0) / std::max(1.0, std::abs(E0)));
        }
        check(bad == 0, "uct/random_split_merge_500_all_ok", N(bad));
        check(worstM < 1e-9, "uct/random_mass", N(worstM));
        check(worstP < 1e-8, "uct/random_momentum", N(worstP));
        check(worstL < 1e-8, "uct/random_angular", N(worstL));
        check(worstE < 1e-8, "uct/random_energy", N(worstE));
        check(worstC < 1e-8, "uct/random_charge", N(worstC));
    }

    // ---------- 3. rigid velocity field of children (independent check)
    {
        auto pts = blob(16, 2.0, 0.2, 42);
        State parent = from_mass_points(pts, Vec3(0.4, -0.1, 0.2), Vec3(0.3, 0.7, -0.2), 0, 10.0, 0.02);
        Derived pd; std::string err; derive(parent, pd, err);
        std::vector<int> group_of(pts.size());
        for (size_t i = 0; i < pts.size(); ++i) group_of[i] = int(i % 2);
        SplitResult sp = split_by_mass_points(parent, pts, group_of, 2, Policy::AllowEnergyChannel);
        check(sp.ok, "uct/rigid_split_ok", sp.code);
        double worst = 0;
        for (const auto& c : sp.children) {
            const Vec3 d = c.com_m - parent.com_m;
            const Vec3 vpred = pd.velocity_m_s + pd.omega_rad_s.cross(d);
            const Vec3 ppred = vpred * c.mass_kg;
            worst = std::max(worst, (c.momentum_kgms - ppred).norm() / std::max(1.0, ppred.norm()));
        }
        check(worst < 1e-12, "uct/rigid_field_momentum", N(worst));
        const RigidDefect rd = rigid_field_defect(parent, sp.children);
        check(rd.momentum < 1e-12 && rd.angular < 1e-12, "uct/rigid_field_defect_zero",
              N(rd.momentum) + "/" + N(rd.angular));
    }

    // ---------- 4. degenerate inertia: rod (I = diag(I1, I2, 0)) with spin about the zero axis
    {
        // A rod along x has zero moment of inertia about x.  A spin about x carries no angular
        // momentum in this model (L = I w = 0) and is therefore admissible; an angular momentum
        // WITH a component along the zero-inertia axis is not representable and must be rejected.
        State rod = from_mass_points({{0.5, Vec3(0, 0, 0)}, {0.5, Vec3(0.2, 0, 0)}}, Vec3(0, 0, 0), Vec3(1.0, 0, 0),
                                     0.0, 0.0, 0.001);
        check(validate(rod) == "", "uct/rod_spin_about_zero_axis_admissible", validate(rod));
        State rod_bad = rod;
        rod_bad.angular_momentum_kgm2s += Vec3(1e-3, 0, 0);
        const std::string eb = validate(rod_bad);
        check(eb == "spin_angular_momentum_without_inertia", "uct/rod_L_along_zero_axis_rejected", eb);
        // spin about y (non-zero axis) is admissible
        State rod2 = from_mass_points({{0.5, Vec3(0, 0, 0)}, {0.5, Vec3(0.2, 0, 0)}}, Vec3(0, 0, 0), Vec3(0, 1.0, 0),
                                      0.0, 0.0, 0.001);
        check(validate(rod2) == "", "uct/rod_spin_about_axis_accepted", validate(rod2));
        // splitting the rod by mass points keeps I consistent
        std::vector<MassPoint> pts = {{0.5, Vec3(0, 0, 0)}, {0.5, Vec3(0.2, 0, 0)}};
        SplitResult sp = split_by_mass_points(rod2, pts, {0, 1}, 2, Policy::AllowEnergyChannel);
        check(sp.ok, "uct/rod_split_by_points", sp.code);
        if (sp.ok) {
            const double E0 = rod2.internal_energy_J + my_ke(rod2);
            double E1 = 0;
            for (const auto& c : sp.children) E1 += c.internal_energy_J + my_ke(c);
            check(std::abs(E1 - E0) < 1e-12, "uct/rod_split_energy", N(E1 - E0));
        }
    }

    // ---------- 5. degenerate / hostile inputs
    {
        State good = from_mass_points(blob(4, 1.0, 0.1, 5), Vec3(1, 0, 0), Vec3(0, 1, 0), 1e-3, 5.0, 0.01);
        // NaN weight
        ChildSpec c; c.weight = std::nan(""); c.com_m = good.com_m;
        SplitResult r = split(good, {c}, Policy::Strict);
        check(!r.ok, "uct/nan_weight_rejected", r.code);
        // negative weight
        c.weight = -1.0;
        r = split(good, {c}, Policy::Strict);
        check(!r.ok, "uct/negative_weight_rejected", r.code);
        // weights sum != 1
        ChildSpec a, b; a.weight = 0.6; b.weight = 0.6; a.com_m = b.com_m = good.com_m;
        r = split(good, {a, b}, Policy::Strict);
        check(!r.ok && r.code == "weights_not_normalized", "uct/weights_sum_rejected", r.code);
        // NaN com
        ChildSpec d; d.weight = 1.0; d.com_m = Vec3(std::nan(""), 0, 0);
        r = split(good, {d}, Policy::Strict);
        check(!r.ok, "uct/nan_com_rejected", r.code);
        // huge number of children
        std::vector<ChildSpec> many(2048);
        for (auto& x : many) { x.weight = 1.0 / 2048.0; x.com_m = good.com_m; }
        r = split(good, many, Policy::Strict);
        check(!r.ok && r.code == "too_many_children", "uct/too_many_children_rejected", r.code);
        // single child with weight 1 reproduces the parent
        ChildSpec one; one.weight = 1.0; one.com_m = good.com_m; one.inertia_kgm2 = good.inertia_kgm2;
        one.volume_m3 = good.volume_m3;
        SplitResult s1 = split(good, {one}, Policy::Strict);
        check(s1.ok, "uct/single_child_identity_ok", s1.code);
        if (s1.ok) {
            const auto& k = s1.children[0];
            check(std::abs(k.mass_kg - good.mass_kg) < 1e-12 &&
                  (k.momentum_kgms - good.momentum_kgms).norm() < 1e-12 &&
                  std::abs(k.internal_energy_J - good.internal_energy_J) < 1e-12,
                  "uct/single_child_identity_values", "");
        }
        // negative internal energy state rejected
        State neg = good; neg.internal_energy_J = -1e-9;
        check(validate(neg) == "internal_energy_negative", "uct/negative_internal_rejected", validate(neg));
        // zero mass state rejected
        State zm; zm.mass_kg = 0.0;
        check(validate(zm) == "mass_nonpositive", "uct/zero_mass_rejected", validate(zm));
        // NaN in momentum
        State nv = good; nv.momentum_kgms = Vec3(std::nan(""), 0, 0);
        check(validate(nv) == "nonfinite_vector", "uct/nan_momentum_rejected", validate(nv));
        // zero temperature rejected
        State zt = good; zt.temperature_K = 0.0;
        check(validate(zt) == "temperature_nonpositive", "uct/zero_temperature_rejected", validate(zt));
    }

    // ---------- 6. ownership: double transfer is impossible
    {
        State s = from_mass_points(blob(3, 1.0, 0.1, 9), Vec3(0, 0, 0), Vec3(0, 0, 0), 0, 1.0, 0.01);
        Holder h1, h2, h3;
        h1.valid = true; h1.owner = 7; h1.state = s;
        std::string code;
        const bool t1 = transfer_ownership(h1, h2, code);
        check(t1 && !h1.valid && h2.valid && h2.state.mass_kg == s.mass_kg, "uct/transfer_ok", code);
        const bool t2 = transfer_ownership(h1, h2, code);
        check(!t2 && code == "source_empty", "uct/transfer_from_empty_rejected", code);
        const bool t3 = transfer_ownership(h2, h2, code);
        check(!t3, "uct/transfer_to_self_rejected", code);
        h3.valid = true; h3.state = s;
        const bool t4 = transfer_ownership(h3, h2, code);
        check(!t4 && code == "target_occupied" && h3.valid, "uct/transfer_to_occupied_rejected", code);
    }

    // ---------- 7. exchange: impulse at a point adds angular momentum; energy channels signed
    {
        State s = from_mass_points(blob(4, 1.0, 0.1, 11), Vec3(0, 0, 0), Vec3(0, 0, 0), 0, 10.0, 0.01);
        s.composition = {{1u, 1.0}};            // tracked composition (see defect UCT-X1 below)
        Exchange ex;
        ex.internal_energy_J = 5.0;
        ex.momentum_kgms = Vec3(1.0, 0, 0);
        ex.point_m = Vec3(0, 0.5, 0);
        ex.has_point = true;
        ex.kind = ExchangeKind::Source;
        Ledger led;
        std::string code;
        const bool ok = apply_exchange(s, ex, led, code);
        check(ok && std::abs(led.energy_in_J - 5.0) < 1e-12, "uct/exchange_ok", code);
        // angular momentum of the impulse about the origin = r x p
        const Vec3 expected = ex.point_m.cross(ex.momentum_kgms);
        check((s.angular_momentum_kgm2s - expected).norm() < 1e-12, "uct/exchange_angular_at_point",
              N((s.angular_momentum_kgm2s - expected).norm()));
        // DEFECT UCT-X1 (found by this audit): a body whose composition is "not tracked"
        // (empty, as produced by the AM/SMS/WMS/SPH adapters) cannot receive ANY exchange.
        {
            State untracked = from_mass_points(blob(4, 1.0, 0.1, 12), Vec3(0, 0, 0), Vec3(0, 0, 0), 0, 10.0, 0.01);
            Exchange e2; e2.mass_kg = 0.1;
            Ledger l2; std::string c2;
            const bool ok_untracked = apply_exchange(untracked, e2, l2, c2);
            check(!ok_untracked && c2 == "exchange_composition_mismatch",
                  "uct/DEFECT_X1_untracked_composition_blocks_exchange", c2);
        }
        // negative internal energy that would go below zero is rejected
        Exchange out; out.internal_energy_J = -1e9;
        State before = s;
        const bool ok2 = apply_exchange(s, out, led, code);
        check(!ok2 && s.internal_energy_J == before.internal_energy_J, "uct/exchange_negative_energy_rejected", code);
        // exchange that breaks composition mass is rejected
        Exchange bad; bad.mass_kg = 1.0; bad.composition = {{3u, 0.5}};
        State before2 = s;
        check(!apply_exchange(s, bad, led, code) && s.mass_kg == before2.mass_kg,
              "uct/exchange_composition_mismatch_rejected", code);
    }

    // ---------- 8. 200 split/merge cycles: drift
    {
        auto pts = blob(12, 2.0, 0.2, 77);
        State cur = from_mass_points(pts, Vec3(0.2, 0.1, 0), Vec3(0.1, 0, 0.4), 0.0, 20.0, 0.02);
        const double m0 = cur.mass_kg, e0 = cur.internal_energy_J + my_ke(cur);
        double worst = 0;
        for (int c = 0; c < 200; ++c) {
            std::vector<int> g(pts.size());
            for (size_t i = 0; i < pts.size(); ++i) g[i] = int(i % 3);
            SplitResult sp = split_by_mass_points(cur, pts, g, 3, Policy::AllowEnergyChannel);
            if (!sp.ok) { worst = 1.0; break; }
            MergeResult mg = merge(sp.children, Policy::AllowEnergyChannel);
            if (!mg.ok) { worst = 1.0; break; }
            cur = mg.merged;
            worst = std::max(worst, std::abs(cur.mass_kg - m0) / m0);
        }
        const double e1 = cur.internal_energy_J + my_ke(cur);
        check(worst < 1e-9, "uct/200_cycles_mass_drift", N(worst));
        check(std::abs(e1 - e0) / std::max(1.0, e0) < 1e-9, "uct/200_cycles_energy_drift",
              N((e1 - e0) / std::max(1.0, e0)));
    }

    // ---------- 9. tolerance floor semantics (documented behaviour, quantified)
    {
        // a sub-gram body: mass 1e-6 kg, error of 1e-9 kg is 0.1 % of its mass but passes the
        // absolute floor tol*max(1, m) = 1e-9
        State a = from_mass_points(blob(3, 1e-6, 1e-3, 3), Vec3(0, 0, 0), Vec3(0, 0, 0), 0, 0.0, 1e-6);
        a.mass_kg += 1e-9;
        // composition empty -> no mass check; validate passes
        check(validate(a) == "", "uct/tiny_body_absolute_floor_passes", validate(a));
    }

    // ---------- 10. determinism
    {
        auto pts = blob(10, 1.0, 0.1, 13);
        State p = from_mass_points(pts, Vec3(0.1, 0.2, 0.3), Vec3(0.4, 0.5, 0.6), 0.0, 1.0, 0.01);
        std::vector<int> g(pts.size()); for (size_t i = 0; i < pts.size(); ++i) g[i] = int(i % 2);
        SplitResult a = split_by_mass_points(p, pts, g, 2, Policy::AllowEnergyChannel);
        SplitResult b = split_by_mass_points(p, pts, g, 2, Policy::AllowEnergyChannel);
        bool same = a.ok && b.ok && a.children.size() == b.children.size();
        for (size_t i = 0; same && i < a.children.size(); ++i)
            same = a.children[i].mass_kg == b.children[i].mass_kg &&
                   (a.children[i].momentum_kgms - b.children[i].momentum_kgms).norm() == 0.0 &&
                   a.children[i].internal_energy_J == b.children[i].internal_energy_J;
        check(same, "uct/determinism", "");
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ]\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "uct_audit pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
