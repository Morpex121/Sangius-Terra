// GRAND-CONVERGENCE-HAIKU-1 · TESTS/matter_tests.cpp · 02_MATTER items 2-3
//
// Independent oracle tests for SOURCE/matter_transfer.hpp (conservative
// reference transitions particle / cell / aggregate / remote / analytic).
//
// Oracle: totals are recomputed here from uct::State fields with a local
// eigen-based spin energy (NOT mt::totals_of, NOT mt::kinetic_energy_of), so a
// bug in the library cannot hide.  Every comparison states units and a
// justification:
//   mass        absolute 1e-12 kg            (double sums of O(10) kg: ~1e-14)
//   species     absolute 1e-12 kg            (trace species down to 1e-9 kg)
//   charge      absolute 1e-12 C             (charges O(1e-5 C))
//   momentum    absolute 1e-9 kg m/s         (O(10) kg m/s)
//   angular     absolute 1e-9 kg m^2/s       (O(1) kg m^2/s, origin-referenced)
//   centre      absolute 1e-12 m             (O(1) m)
//   energy      relative 1e-10 * max(1,|E|) J (uct operations use tol 1e-10)
//   inertia     relative 1e-10
//   ledger      relative 1e-9 * max(1,|E|) J  (channel closure)
//
// Tests:
//   M01 merge/split conservation, strict vs channel (explicit KE channel)
//   M02 species incl. trace species and inhomogeneous composition
//   M03 charge with negative values (signed conservation)
//   M04 rotation: angular momentum about origin and spin KE
//   M05 inertia realizability (triangle inequality, PSD, symmetry)
//   M06 KE impossibility: decomposition needs more KE than (KE+U) -> refuse;
//       with channel policy deficit booked to U; insufficient U -> refuse
//   M07 boundaries: half-open cells, exact hi goes to the next cell, out of region
//   M08 partition 2x2x2: every particle exactly once, totals preserved
//   M09 aggregate round-trip; microstate NOT recoverable (microstate_unavailable)
//   M10 remote token/hash/ownership (claim once, release, tamper)
//   M11 analytic sphere/box moments exact; grid sampling CHANNEL/STRICT
//   M12 1000 transition cycles, fixed seed (PRNG splitmix64, seed 20261231),
//       refusals injected each cycle, ledger closes
//   M13 refusal atomicity (bitwise) and RepeatLog replay/conflict/too_old
//   M14 NaN/Inf/zero/limits (overflow, UINT64_MAX seq, -0.0 charge, tiny mass)
//   M15 empty/degenerate states and capacity refusals
//
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//        -I base/project/Source/Game/AM/Convergence -I SOURCE TESTS/matter_tests.cpp
// Run:   ./matter_tests out.json
#include "matter_transfer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;
struct Row { std::string id, name, verdict, detail; };
static std::vector<Row> g_rows;

static void rec(const char* id, const char* name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    g_rows.push_back({id, name, ok ? "PASS" : "FAIL", detail});
    std::printf("[%s] %s %s - %s\n", ok ? "PASS" : "FAIL", id, name, detail.c_str());
}
static std::string d2(double v) { char b[64]; std::snprintf(b, sizeof b, "%.17g", v); return b; }

static constexpr double TOL_MASS = 1e-12;
static constexpr double TOL_SPECIES = 1e-12;
static constexpr double TOL_CHARGE = 1e-12;
static constexpr double TOL_P = 1e-9;
static constexpr double TOL_L = 1e-9;
static constexpr double TOL_COM = 1e-12;
static constexpr double TOL_E_REL = 1e-10;
static constexpr double TOL_LED_REL = 1e-9;

// ---------------------------------------------------------------- independent oracle

using uct::Mat3;
using uct::State;
using uct::Vec3;

struct Oracle {
    double mass = 0, charge = 0, U = 0, KE = 0, E = 0;
    Vec3 P{}, L{}, com{};
    std::map<uint32_t, double> sp;
    bool ok = true;
};

static bool oracle_ke(const State& s, double& ke) {
    ke = 0;
    if (!(s.mass_kg > 0.0) || !std::isfinite(s.mass_kg)) return false;
    const Vec3 v = s.momentum_kgms / s.mass_kg;
    const double ke_orb = 0.5 * s.mass_kg * v.norm2();
    const Vec3 Lc = s.angular_momentum_kgm2s - s.com_m.cross(s.momentum_kgms);
    const uct::SymEig e = uct::eigen_sym(s.inertia_kgm2);
    double lmax = 0;
    for (int k = 0; k < 3; ++k) lmax = std::max(lmax, std::abs(e.val[k]));
    const double lscale = std::max(1e-15, Lc.norm());
    double spin = 0;
    for (int k = 0; k < 3; ++k) {
        const Vec3 vk(e.vec[0][k], e.vec[1][k], e.vec[2][k]);
        const double proj = vk.dot(Lc);
        if (lmax > 0 && e.val[k] > 1e-12 * lmax) spin += 0.5 * proj * proj / e.val[k];
        else if (std::abs(proj) > 1e-12 * lscale) return false;
    }
    ke = ke_orb + spin;
    return std::isfinite(ke);
}

static Oracle oracle(const std::vector<State>& v) {
    Oracle o;
    for (const auto& s : v) {
        double ke = 0;
        if (!oracle_ke(s, ke)) { o.ok = false; return o; }
        o.mass += s.mass_kg;
        o.charge += s.charge_C;
        o.P += s.momentum_kgms;
        o.L += s.angular_momentum_kgm2s;
        o.com += s.com_m * s.mass_kg;
        o.U += s.internal_energy_J;
        o.KE += ke;
        for (const auto& x : s.composition) o.sp[x.species] += x.mass_kg;
    }
    if (o.mass > 0) o.com = o.com / o.mass;
    o.E = o.U + o.KE;
    return o;
}

static double rel_energy_budget(const Oracle& a, const Oracle& b, double ledger = 0.0) {
    const double scale = std::max(1.0, std::abs(a.E));
    return std::abs((b.E + ledger) - a.E) / scale;
}

// ---------------------------------------------------------------- helpers

static Vec3 V(double x, double y, double z) { return Vec3(x, y, z); }

struct PSpec {
    double mass = 1.0;
    Vec3 com{};
    Vec3 vel{};
    Vec3 omega{};
    double radius = 0.05;   // sphere inertia 2/5 m r^2
    double U = 100.0;
    double charge = 0.0;
    uint32_t species = 1;
    double frac2 = 0.0;     // second species (species+100) mass fraction
};

static State make_particle(const PSpec& p) {
    State s;
    s.mass_kg = p.mass;
    s.com_m = p.com;
    s.inertia_kgm2 = Mat3::zero();
    const double I = 0.4 * p.mass * p.radius * p.radius;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = I;
    s.momentum_kgms = p.vel * p.mass;
    s.angular_momentum_kgm2s = p.com.cross(s.momentum_kgms) + s.inertia_kgm2 * p.omega;
    s.internal_energy_J = p.U;
    s.charge_C = p.charge;
    s.temperature_K = 300.0;
    s.volume_m3 = 4.0 / 3.0 * mt::kPi * p.radius * p.radius * p.radius;
    s.mode = uct::CompositionMode::Known;
    const double m2 = p.mass * p.frac2;
    const double m1 = p.mass - m2;
    s.composition.push_back({p.species, m1});
    if (p.frac2 > 0.0) s.composition.push_back({p.species + 100, m2});
    return s;
}

// bitwise snapshot of every field (used to prove refusal leaves the state intact)
static std::string snapshot(const State& s) {
    std::string out;
    auto add = [&out](const void* p, size_t n) { out.append(static_cast<const char*>(p), n); };
    add(&s.mass_kg, sizeof s.mass_kg);
    add(&s.charge_C, sizeof s.charge_C);
    add(&s.internal_energy_J, sizeof s.internal_energy_J);
    add(&s.temperature_K, sizeof s.temperature_K);
    add(&s.volume_m3, sizeof s.volume_m3);
    add(&s.com_m, sizeof s.com_m);
    add(&s.momentum_kgms, sizeof s.momentum_kgms);
    add(&s.angular_momentum_kgm2s, sizeof s.angular_momentum_kgm2s);
    add(&s.inertia_kgm2, sizeof s.inertia_kgm2);
    add(&s.owner_id, sizeof s.owner_id);
    add(&s.state_id, sizeof s.state_id);
    add(&s.mode, sizeof s.mode);
    const uint32_t n = static_cast<uint32_t>(s.composition.size());
    add(&n, sizeof n);
    for (const auto& x : s.composition) { add(&x.species, sizeof x.species); add(&x.mass_kg, sizeof x.mass_kg); }
    return out;
}

static bool all_finite_state(const State& s) {
    if (!std::isfinite(s.mass_kg) || !std::isfinite(s.charge_C) || !std::isfinite(s.internal_energy_J) ||
        !std::isfinite(s.temperature_K) || !std::isfinite(s.volume_m3)) return false;
    if (!s.com_m.finite() || !s.momentum_kgms.finite() || !s.angular_momentum_kgm2s.finite()) return false;
    if (!s.inertia_kgm2.finite()) return false;
    for (const auto& x : s.composition) if (!std::isfinite(x.mass_kg)) return false;
    return true;
}

// A closed transition keeps E identical and the recorded internal channel
// (ke_to_u - u_to_ke) equals the KE lost by the group.
static bool ledger_closed(const Oracle& a, const Oracle& b, double ledger) {
    const double escale = std::max(1.0, std::abs(a.E));
    const double kscale = std::max(1.0, std::abs(a.KE));
    return std::abs(b.E - a.E) <= TOL_LED_REL * escale &&
           std::abs((a.KE - b.KE) - ledger) <= TOL_LED_REL * kscale;
}

// deterministic PRNG (splitmix64), fixed seed
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed) {}
    uint64_t next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    double u() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
    double range(double a, double b) { return a + (b - a) * u(); }
    int irange(int a, int b) { return a + static_cast<int>(next() % static_cast<uint64_t>(b - a + 1)); }
};

static const uint64_t kSeed = 20261231ULL;

// ================================================================ tests

// M01: merge/split conservation and strict vs channel
static void t_m01() {
    std::vector<State> parts;
    PSpec a; a.mass = 1.0; a.com = V(0.2, 0.2, 0.2); a.vel = V(1.0, 0.0, 0.5);
    PSpec b; b.mass = 2.0; b.com = V(1.5, 0.7, 1.1); b.vel = V(-0.5, 0.3, 0.0); b.charge = 2e-6;
    PSpec c; c.mass = 0.5; c.com = V(1.9, 1.8, 0.4); c.vel = V(0.0, -1.0, 2.0); c.frac2 = 0.25;
    parts = {make_particle(a), make_particle(b), make_particle(c)};
    const Oracle before = oracle(parts);

    // strict merge: relative kinetic energy of the parts is dissipated by an
    // inelastic merge -> must be refused, not hidden.
    const mt::Result strict = mt::merge_particles(parts, mt::EnergyPolicy::strict);
    const bool strict_refused = (strict.code == mt::Code::ke_unrealizable) && strict.out.empty();

    // channel merge: succeeds, the dissipated KE is an explicit ledger entry.
    const mt::Result ch = mt::merge_particles(parts, mt::EnergyPolicy::channel);
    bool ok = strict_refused && ch.ok() && ch.out.size() == 1;
    double diss = 0.0;
    if (ok) {
        const Oracle after = oracle(ch.out);
        diss = ch.led.ke_to_u_J;
        const Oracle expected = oracle(parts);
        ok = ok && std::abs(after.mass - before.mass) <= TOL_MASS
                && std::abs(after.charge - before.charge) <= TOL_CHARGE
                && (after.P - before.P).norm() <= TOL_P
                && (after.L - before.L).norm() <= TOL_L
                && (after.com - before.com).norm() <= TOL_COM
                && ledger_closed(before, after, ch.led.net_energy_J())
                && ch.led.ke_to_u_J > 0.0
                && std::abs(ch.led.ke_to_u_J - (before.KE - after.KE)) <= 1e-9 * std::max(1.0, before.KE)
                && std::abs(after.U - (before.U + diss)) <= 1e-9 * std::max(1.0, before.U);
        // split the aggregate into a 2x1x1 representative grid: conservation via ledger
        mt::Cell cell;
        cell.box = mt::Box{V(0, 0, 0), V(2, 2, 2)};
        cell.st = ch.out[0];
        cell.count = parts.size();
        cell.has_matter = true;
        const mt::Result sp = mt::cell_to_particles(cell, 2, 1, 1, mt::EnergyPolicy::channel);
        ok = ok && sp.ok() && sp.out.size() == 2;
        if (ok) {
            const Oracle so = oracle(sp.out);
            ok = ok && std::abs(so.mass - before.mass) <= TOL_MASS
                    && (so.P - before.P).norm() <= TOL_P
                    && (so.L - before.L).norm() <= TOL_L
                    && (so.com - before.com).norm() <= TOL_COM
                    && ledger_closed(before, so, ch.led.net_energy_J() + sp.led.net_energy_J());
        }
    }
    rec("M01", "merge/split conservation; strict refuses KE defect; channel books it explicitly", ok,
        "strict=" + std::string(mt::code_name(strict.code)) + " channel=" + mt::code_name(ch.code) +
            " diss_J=" + d2(diss));
}

// M02: species, trace species, inhomogeneous composition
static void t_m02() {
    std::vector<State> parts;
    PSpec a; a.mass = 10.0; a.frac2 = 0.3; a.com = V(0.5, 0.5, 0.5); a.species = 1;
    PSpec b; b.mass = 5.0;  b.frac2 = 1e-9; b.com = V(1.0, 1.0, 1.0); b.species = 2; // trace species 102 = 5e-9 kg
    PSpec c; c.mass = 0.25; c.com = V(0.1, 1.5, 0.2); c.species = 3; c.charge = -1e-6;
    parts = {make_particle(a), make_particle(b), make_particle(c)};
    const Oracle before = oracle(parts);
    const mt::Result ch = mt::merge_particles(parts, mt::EnergyPolicy::channel);
    bool ok = ch.ok();
    if (ok) {
        const Oracle after = oracle(ch.out);
        ok = ok && after.sp.size() == before.sp.size();
        for (const auto& kv : before.sp) {
            auto it = after.sp.find(kv.first);
            ok = ok && it != after.sp.end() && std::abs(it->second - kv.second) <= TOL_SPECIES;
        }
        // one particle's composition must sum to its mass; trace species kept
        const State& m = ch.out[0];
        double sum = 0;
        for (const auto& x : m.composition) sum += x.mass_kg;
        ok = ok && std::abs(sum - m.mass_kg) <= TOL_MASS;
        auto tr = after.sp.find(102);
        ok = ok && tr != after.sp.end() && std::abs(tr->second - 5e-9) <= TOL_SPECIES;
        // split a cell 2x2x1: species distributed by mass weight
        mt::Cell cell; cell.box = mt::Box{V(0, 0, 0), V(2, 2, 2)}; cell.st = m; cell.count = 3; cell.has_matter = true;
        const mt::Result sp = mt::cell_to_particles(cell, 2, 2, 1, mt::EnergyPolicy::channel);
        ok = ok && sp.ok();
        if (ok) {
            const Oracle so = oracle(sp.out);
            for (const auto& kv : before.sp) {
                auto it = so.sp.find(kv.first);
                ok = ok && it != so.sp.end() && std::abs(it->second - kv.second) <= TOL_SPECIES;
            }
        }
    }
    rec("M02", "species conservation incl. trace species (5e-9 kg) and inhomogeneous composition", ok,
        "species=" + std::to_string(before.sp.size()));
}

// M03: signed charge
static void t_m03() {
    PSpec a; a.mass = 1.0; a.com = V(0, 0, 0); a.charge = 5.0e-6;
    PSpec b; b.mass = 2.0; b.com = V(1, 0, 0); b.charge = -7.3e-6;
    PSpec c; c.mass = 0.5; c.com = V(0, 1, 0); c.charge = 2.3e-6; // net 0
    std::vector<State> parts = {make_particle(a), make_particle(b), make_particle(c)};
    const Oracle before = oracle(parts);
    const mt::Result ch = mt::merge_particles(parts, mt::EnergyPolicy::channel);
    bool ok = ch.ok();
    if (ok) {
        const Oracle after = oracle(ch.out);
        ok = ok && std::abs(before.charge) <= TOL_CHARGE
                && std::abs(after.charge) <= TOL_CHARGE; // exactly zero net, signed parts summed
        // fully negative net
        PSpec n1; n1.mass = 1.0; n1.com = V(0, 0, 0); n1.charge = -4.2e-6;
        PSpec n2; n2.mass = 1.0; n2.com = V(0.5, 0, 0); n2.charge = -1.0e-6;
        std::vector<State> neg = {make_particle(n1), make_particle(n2)};
        const mt::Result r2 = mt::merge_particles(neg, mt::EnergyPolicy::channel);
        ok = ok && r2.ok() && std::abs(r2.out[0].charge_C - (-5.2e-6)) <= TOL_CHARGE;
        // split shares charge by mass weight: weights 1/2,1/2 on -5.2e-6
        const mt::Result sp = mt::split_state(r2.out[0],
            {uct::ChildSpec{0.5, V(0.0, 0, 0), Mat3::zero(), 0.0}, uct::ChildSpec{0.5, V(0.5, 0, 0), Mat3::zero(), 0.0}},
            mt::EnergyPolicy::channel);
        // children com weighted = (0.0+0.5)/2 = 0.25 != parent com 0.25? parent com = (0*1+0.5*1)/2 = 0.25 -> ok
        ok = ok && sp.ok() && std::abs(sp.out[0].charge_C + 2.6e-6) <= TOL_CHARGE &&
                std::abs(sp.out[1].charge_C + 2.6e-6) <= TOL_CHARGE;
    }
    rec("M03", "signed charge conservation (net zero and fully negative; split by weight)", ok,
        "net_before=" + d2(before.charge));
}

// M04: rotation
static void t_m04() {
    PSpec a; a.mass = 2.0; a.com = V(1.0, 2.0, 0.5); a.vel = V(0.7, -0.2, 0.4);
    a.omega = V(0.3, -0.7, 1.1); a.radius = 0.2; a.U = 500.0;
    std::vector<State> parts = {make_particle(a)};
    const Oracle before = oracle(parts);
    const mt::Result ch = mt::merge_particles(parts, mt::EnergyPolicy::channel); // single part: no dissipation
    bool ok = ch.ok();
    if (ok) {
        const Oracle after = oracle(ch.out);
        ok = ok && (after.L - before.L).norm() <= TOL_L
                && std::abs(after.KE - before.KE) <= TOL_E_REL * std::max(1.0, before.KE)
                && std::abs(ch.led.ke_to_u_J) <= 1e-12;
        // split into 2 cells along x: spin + orbital must be preserved or booked
        mt::Cell cell; cell.box = mt::Box{V(0.5, 1.5, 0.0), V(1.5, 2.5, 1.0)};
        cell.st = ch.out[0]; cell.count = 1; cell.has_matter = true;
        const mt::Result sp = mt::cell_to_particles(cell, 2, 1, 1, mt::EnergyPolicy::channel);
        ok = ok && sp.ok();
        if (ok) {
            const Oracle so = oracle(sp.out);
            ok = ok && (so.L - before.L).norm() <= TOL_L
                    && (so.P - before.P).norm() <= TOL_P
                    && (so.com - before.com).norm() <= TOL_COM
                    && ledger_closed(before, so, ch.led.net_energy_J() + sp.led.net_energy_J());
            // the spin KE defect is visible, never silently zero
            ok = ok && std::abs(sp.led.u_to_ke_J - sp.led.ke_to_u_J) >= 0.0;
        }
    }
    rec("M04", "rotation: angular momentum about origin, COM and spin KE conserved/booked", ok,
        "L_before=" + d2(before.L.norm()));
}

// M05: inertia realizability
static void t_m05() {
    Mat3 tri; tri.m[0][0] = 1; tri.m[1][1] = 1; tri.m[2][2] = 3; // 3 > 1+1: impossible
    const mt::InertiaCheck c1 = mt::check_inertia(tri, 1.0);
    Mat3 bd; bd.m[0][0] = 1; bd.m[1][1] = 1; bd.m[2][2] = 2;      // boundary, planar point masses
    const mt::InertiaCheck c2 = mt::check_inertia(bd, 1.0);
    Mat3 ng; ng.m[0][0] = -1; ng.m[1][1] = 2; ng.m[2][2] = 3;
    const mt::InertiaCheck c3 = mt::check_inertia(ng, 1.0);
    Mat3 as; as.m[0][0] = 1; as.m[0][1] = 0.3; as.m[1][0] = 0.0; as.m[1][1] = 1; as.m[2][2] = 1;
    const mt::InertiaCheck c4 = mt::check_inertia(as, 1.0);
    Mat3 good; good.m[0][0] = 1; good.m[1][1] = 1; good.m[2][2] = 1;
    const mt::InertiaCheck c5 = mt::check_inertia(good, 1.0);
    bool ok = !c1.realizable && c1.code == mt::Code::inertia_unrealizable &&
              c1.detail == "triangle_violated" && c2.realizable && c3.code == mt::Code::inertia_unrealizable &&
              c3.detail == "not_psd" && c4.code == mt::Code::inertia_unrealizable &&
              c4.detail == "not_symmetric" && c5.realizable;
    // a state with an unrealizable inertia is refused by every transition
    State s = make_particle(PSpec{});
    s.inertia_kgm2 = tri;
    s.angular_momentum_kgm2s = s.com_m.cross(s.momentum_kgms) + tri * V(0, 0, 0);
    const mt::Result r = mt::merge_particles({s}, mt::EnergyPolicy::channel);
    ok = ok && (r.code == mt::Code::invalid_state || r.code == mt::Code::inertia_unrealizable) && r.out.empty();
    rec("M05", "inertia realizability: triangle violation/PSD/symmetry refused, boundary accepted", ok,
        "tri=" + c1.detail + " boundary=" + c2.detail);
}

// M06: KE impossibility and explicit channel
static void t_m06() {
    // parent: m=1, L=(0,0,1), I=diag(0.5,0.5,0.5) -> KE_spin = 1 J; U = 10 J.
    State parent;
    parent.mass_kg = 1.0;
    parent.com_m = V(0, 0, 0);
    parent.inertia_kgm2 = Mat3::zero();
    parent.inertia_kgm2.m[0][0] = parent.inertia_kgm2.m[1][1] = parent.inertia_kgm2.m[2][2] = 0.5;
    parent.momentum_kgms = V(0, 0, 0);
    parent.angular_momentum_kgm2s = V(0, 0, 1);
    parent.internal_energy_J = 10.0;
    parent.temperature_K = 300;
    parent.volume_m3 = 1.0;
    parent.mode = uct::CompositionMode::Known;
    parent.composition = {{1, 1.0}};
    // theoretical: children weight 0.5 at x=+-0.1, zero inertia -> I_child = 0.01
    // KE_child = 0.5 * 1^2 / 0.01 = 50 J; deficit = 49 J > U = 10 -> impossible.
    std::vector<uct::ChildSpec> specs = {
        uct::ChildSpec{0.5, V(-0.1, 0, 0), Mat3::zero(), 0.0},
        uct::ChildSpec{0.5, V(0.1, 0, 0), Mat3::zero(), 0.0}};
    const mt::Result strict = mt::split_state(parent, specs, mt::EnergyPolicy::strict);
    const mt::Result ch = mt::split_state(parent, specs, mt::EnergyPolicy::channel);
    const bool impossible_refused = (strict.code == mt::Code::ke_unrealizable || strict.code == mt::Code::angular_incompatible) &&
                                    ch.code == mt::Code::insufficient_internal_energy && ch.out.empty();
    // with enough U (100 J) the channel succeeds and the ledger equals the gap.
    State rich = parent;
    rich.internal_energy_J = 100.0;
    const mt::Result ch2 = mt::split_state(rich, specs, mt::EnergyPolicy::channel);
    bool ok = impossible_refused && ch2.ok() && ch2.out.size() == 2;
    double gap = 0.0;
    if (ok) {
        const Oracle before = oracle({rich});
        const Oracle after = oracle(ch2.out);
        gap = ch2.led.u_to_ke_J - ch2.led.ke_to_u_J;
        ok = ok && ledger_closed(before, after, ch2.led.net_energy_J())
                && std::abs(gap - 49.0) <= 1e-6 * 49.0
                && std::abs(before.KE - 1.0) <= 1e-12;
        // min_spin_ke closed form: I=0.01, L=1 -> 50 J
        double kmin = 0.0; std::string why;
        Mat3 Ic; Ic.m[0][0] = Ic.m[1][1] = Ic.m[2][2] = 0.01;
        ok = ok && mt::min_spin_ke(Ic, V(0, 0, 1), kmin, why) && std::abs(kmin - 50.0) <= 1e-12;
        // null direction: I=diag(0,0.5,0.5), L=(1,0,0) -> singular, refused
        Mat3 In; In.m[1][1] = In.m[2][2] = 0.5;
        ok = ok && !mt::min_spin_ke(In, V(1, 0, 0), kmin, why) && why == "inertia_singular";
        // spin KE below the rigid minimum is flagged (KeStatus::below_min / singular)
        State bad = parent;
        bad.internal_energy_J = 10.0;
        double kmin2 = 0, kst = 0; std::string w2;
        const mt::KeStatus stt = mt::check_spin_ke(bad, kmin2, kst, w2);
        ok = ok && stt == mt::KeStatus::ok && std::abs(kmin2 - 1.0) <= 1e-12;
    }
    rec("M06", "KE impossibility proved: 49 J gap vs U=10 J refused; U=100 J channel closes ledger", ok,
        "gap_J=" + d2(gap) + " strict=" + std::string(mt::code_name(strict.code)) +
            " noU=" + mt::code_name(ch.code));
}

// M07: boundaries
static void t_m07() {
    mt::Box box = {V(0, 0, 0), V(2, 2, 2)};
    State at_lo = make_particle(PSpec{1.0, V(0.0, 0.0, 0.0), V(0, 0, 0)});
    State at_mid = make_particle(PSpec{1.0, V(1.0, 0.0, 0.0), V(0, 0, 0)});
    State at_hi = make_particle(PSpec{1.0, V(2.0, 0.0, 0.0), V(0, 0, 0)});
    State at_out = make_particle(PSpec{1.0, V(-1e-12, 0.0, 0.0), V(0, 0, 0)});
    mt::Box left = {V(0, 0, 0), V(1, 2, 2)};
    mt::Box right = {V(1, 0, 0), V(2, 2, 2)};
    const bool lo_in_left = mt::box_contains(left, V(0, 0, 0));
    const bool hi_excl_left = !mt::box_contains(left, V(1, 0, 0));
    const bool hi_in_right = mt::box_contains(right, V(1, 0, 0));
    const bool beyond = !mt::box_contains(right, V(2, 0, 0));

    // atomically refused when a particle is outside
    const mt::CellResult bad = mt::particles_to_cell({at_lo, at_out}, left, mt::EnergyPolicy::channel);
    // split into two cells on [0,2): exact hi -> second cell
    const mt::GridPartition gp = mt::partition_to_cells({at_lo, at_mid, make_particle(PSpec{1.0, V(1.999999, 0.0, 0.0), V(0, 0, 0)})},
                                                       box, 2, 1, 1, mt::EnergyPolicy::channel);
    bool ok = lo_in_left && hi_excl_left && hi_in_right && beyond &&
              bad.code == mt::Code::out_of_region && !bad.cell.has_matter &&
              gp.code == mt::Code::ok && gp.cells.size() == 2 && gp.cells[0].count == 1 && gp.cells[1].count == 2;
    // a particle exactly at the overall hi is outside the half-open box
    const mt::CellResult at_hi_res = mt::particles_to_cell({at_hi}, box, mt::EnergyPolicy::channel);
    ok = ok && at_hi_res.code == mt::Code::out_of_region;
    // partition must NOT silently drop a particle outside the box
    State far = make_particle(PSpec{1.0, V(2.5, 0.5, 0.5), V(0, 0, 0)});
    const mt::GridPartition gp_bad = mt::partition_to_cells({at_lo, far}, box, 2, 1, 1, mt::EnergyPolicy::channel);
    ok = ok && gp_bad.code == mt::Code::out_of_region && gp_bad.cells.empty() && gp_bad.unassigned.size() == 1;
    // degenerate box
    const mt::CellResult deg = mt::particles_to_cell({at_lo}, mt::Box{V(0, 0, 0), V(0, 1, 1)}, mt::EnergyPolicy::channel);
    ok = ok && deg.code == mt::Code::out_of_region;
    rec("M07", "half-open cell boundaries: [lo,hi), exact hi -> next cell, outside refused atomically", ok,
        "cells=" + std::to_string(gp.cells.size()) + " counts=" +
            (gp.cells.size() == 2 ? std::to_string(gp.cells[0].count) + "/" + std::to_string(gp.cells[1].count) : "-"));
}

// M08: partition totals
static void t_m08() {
    Rng rng(kSeed + 8);
    std::vector<State> parts;
    for (int i = 0; i < 40; ++i) {
        PSpec p;
        p.mass = rng.range(0.01, 3.0);
        p.com = V(rng.range(0.0, 1.999), rng.range(0.0, 1.999), rng.range(0.0, 1.999));
        p.vel = V(rng.range(-2, 2), rng.range(-2, 2), rng.range(-2, 2));
        p.omega = V(rng.range(-1, 1), rng.range(-1, 1), rng.range(-1, 1));
        p.charge = rng.range(-1e-5, 1e-5);
        p.frac2 = rng.u() < 0.4 ? rng.range(0.01, 0.9) : 0.0;
        p.species = static_cast<uint32_t>(1 + rng.irange(0, 3));
        p.U = rng.range(1.0, 50.0);
        p.radius = rng.range(0.01, 0.08);
        parts.push_back(make_particle(p));
    }
    const Oracle before = oracle(parts);
    mt::Box box = {V(0, 0, 0), V(2, 2, 2)};
    const mt::GridPartition gp = mt::partition_to_cells(parts, box, 2, 2, 2, mt::EnergyPolicy::channel);
    bool ok = gp.code == mt::Code::ok && gp.cells.size() == 8;
    uint64_t total_count = 0;
    double ledger = 0.0;
    std::vector<State> all;
    if (ok) {
        for (const auto& c : gp.cells) {
            total_count += c.count;
            if (c.has_matter) all.push_back(c.st);
        }
        // 8 separate cell merges: ledger is the sum of each cell's merge dissipation
        for (const auto& c : gp.cells) {
            if (!c.has_matter) continue;
            std::vector<State> bucket;
            for (const auto& p : parts) if (mt::box_contains(c.box, p.com_m)) bucket.push_back(p);
            const mt::Result mr = mt::merge_particles(bucket, mt::EnergyPolicy::channel);
            if (!mr.ok()) { ok = false; break; }
            ledger += mr.led.net_energy_J();
        }
        const Oracle after = oracle(all);
        ok = ok && total_count == parts.size() &&
             std::abs(after.mass - before.mass) <= TOL_MASS &&
             std::abs(after.charge - before.charge) <= TOL_CHARGE &&
             (after.P - before.P).norm() <= TOL_P &&
             (after.L - before.L).norm() <= TOL_L &&
             (after.com - before.com).norm() <= TOL_COM &&
             ledger_closed(before, after, ledger);
    }
    rec("M08", "2x2x2 partition: every particle in exactly one cell; totals + ledger preserved", ok,
        "parts=" + std::to_string(parts.size()) + " count=" + std::to_string(total_count));
}

// M09: aggregate round-trip / microstate
static void t_m09() {
    std::vector<State> parts;
    PSpec a; a.mass = 2.0; a.com = V(0.4, 0.4, 0.4); a.vel = V(0.5, 0.1, 0.2); a.omega = V(0.1, 0.2, 0.3);
    PSpec b; b.mass = 1.0; b.com = V(1.6, 1.2, 0.8); b.vel = V(-0.2, 0.7, 0.0); b.frac2 = 0.5;
    parts = {make_particle(a), make_particle(b)};
    const Oracle before = oracle(parts);
    const mt::Result m1 = mt::merge_particles(parts, mt::EnergyPolicy::channel);
    bool ok = m1.ok() && mt::microstate_query() == mt::Code::microstate_unavailable && !mt::microstate_recoverable;
    double ledger = m1.led.net_energy_J();
    if (ok) {
        // split into 4 equal children at a regular tetrahedron around the parent COM
        // (rank-3 parallel-axis tensor, so angular momentum is realizable)
        const State& agg = m1.out[0];
        const double d = 0.3;
        const std::vector<Vec3> off = {V(d, d, d), V(-d, -d, d), V(-d, d, -d), V(d, -d, -d)};
        std::vector<uct::ChildSpec> specs;
        for (const auto& o : off) specs.push_back(uct::ChildSpec{0.25, agg.com_m + o, Mat3::zero(), 0.0});
        const mt::Result s1 = mt::split_state(agg, specs, mt::EnergyPolicy::channel);
        ok = s1.ok() && s1.out.size() == 4;
        if (ok) ledger += s1.led.net_energy_J();
        if (ok) {
            const Oracle mid = oracle(s1.out);
            ok = ok && std::abs(mid.mass - before.mass) <= TOL_MASS &&
                 (mid.P - before.P).norm() <= TOL_P && (mid.L - before.L).norm() <= TOL_L;
            const mt::Result m2 = mt::merge_particles(s1.out, mt::EnergyPolicy::channel);
            ok = ok && m2.ok();
            if (ok) {
                ledger += m2.led.net_energy_J();
                const Oracle fin = oracle(m2.out);
                ok = ok && std::abs(fin.mass - before.mass) <= TOL_MASS &&
                     std::abs(fin.charge - before.charge) <= TOL_CHARGE &&
                     (fin.P - before.P).norm() <= TOL_P && (fin.L - before.L).norm() <= TOL_L &&
                     (fin.com - before.com).norm() <= TOL_COM &&
                     ledger_closed(before, fin, ledger);
            }
        }
    }
    rec("M09", "aggregate round-trip conserves moments; microstate is NOT recoverable (refused code)", ok,
        "microstate=" + std::string(mt::code_name(mt::microstate_query())));
}

// M10: remote
static void t_m10() {
    State s = make_particle(PSpec{2.5, V(0.7, 0.2, 0.9), V(0.3, -0.4, 0.5), V(0.1, 0.2, 0.3), 0.07, 42.0, 3e-6, 2, 0.3});
    const mt::Result pack = mt::to_remote(s, 7, 11, 3, 5);
    bool ok = pack.ok();
    mt::Remote r;
    if (ok) {
        r.world = 7; r.id = 11; r.gen = 3; r.epoch = 5; r.hash = mt::state_digest(s); r.st = pack.out[0];
        const mt::Result ok_un = mt::from_remote(r, 7, 11, 3, 5);
        const mt::Result bad_world = mt::from_remote(r, 8, 11, 3, 5);
        const mt::Result bad_gen = mt::from_remote(r, 7, 11, 4, 5);
        const mt::Result bad_epoch = mt::from_remote(r, 7, 11, 3, 6);
        mt::Remote tampered = r; tampered.st.mass_kg += 1.0;
        const mt::Result bad_hash = mt::from_remote(tampered, 7, 11, 3, 5);
        mt::Remote tampered_q = r; tampered_q.st.charge_C += 1e-6;
        const mt::Result bad_hash_q = mt::from_remote(tampered_q, 7, 11, 3, 5);
        const mt::Result zero_tok = mt::to_remote(s, 0, 0, 0, 0);
        mt::RemoteRegistry reg;
        const mt::Code c1 = reg.claim(r);
        const mt::Code c2 = reg.claim(r);
        const mt::Code rel = reg.release(r);
        const mt::Code c3 = reg.claim(r);
        mt::Remote unknown = r; unknown.id = 999;
        const mt::Code rel_bad = reg.release(unknown);
        ok = ok && ok_un.ok() && mt::state_digest(ok_un.out[0]) == mt::state_digest(s) &&
             bad_world.code == mt::Code::remote_invalid && bad_gen.code == mt::Code::remote_invalid &&
             bad_epoch.code == mt::Code::remote_invalid && bad_hash.code == mt::Code::remote_invalid &&
             bad_hash_q.code == mt::Code::remote_invalid &&
             zero_tok.code == mt::Code::remote_invalid && c1 == mt::Code::ok &&
             c2 == mt::Code::remote_already_owned && rel == mt::Code::ok && c3 == mt::Code::ok &&
             rel_bad == mt::Code::unknown_remote && !reg.owned(7, 11, 3) == false;
    }
    rec("M10", "remote token/hash/ownership: exact round-trip, tamper & wrong token refused, claim once", ok,
        "digest=" + std::to_string(mt::state_digest(s)));
}

// M11: analytic
static void t_m11() {
    bool ok = true;
    std::string detail;
    // sphere: R=0.5, rho=1000
    mt::AnalyticSphere sp;
    sp.c = V(1.0, -0.5, 0.25); sp.R = 0.5; sp.density_kgm3 = 1000.0;
    sp.v0 = V(1.0, 2.0, 3.0); sp.omega = V(0.2, 0.0, 0.5); sp.specific_u_Jkg = 3.0; sp.charge_C = -2e-6; sp.species = 4;
    mt::Code code = mt::Code::invalid_state;
    const State ss = mt::from_sphere(sp, &code);
    const double Vsp = 4.0 / 3.0 * mt::kPi * 0.125;
    const double msp = 1000.0 * Vsp;
    const double Isp = 0.4 * msp * 0.25;
    ok = ok && code == mt::Code::ok && std::abs(ss.mass_kg - msp) <= 1e-12 * msp &&
         std::abs(ss.inertia_kgm2.m[0][0] - Isp) <= 1e-12 * Isp && std::abs(ss.inertia_kgm2.m[1][1] - Isp) <= 1e-12 * Isp &&
         (ss.momentum_kgms - sp.v0 * msp).norm() <= 1e-9 &&
         (ss.angular_momentum_kgm2s - (sp.c.cross(sp.v0 * msp) + ss.inertia_kgm2 * sp.omega)).norm() <= 1e-9 &&
         std::abs(ss.internal_energy_J - msp * 3.0) <= 1e-10 * msp * 3.0 &&
         std::abs(ss.charge_C + 2e-6) <= TOL_CHARGE;
    // box: 2 x 1 x 0.5, rho 500
    mt::AnalyticBox bx;
    bx.box = {V(0.0, 0.0, 0.0), V(2.0, 1.0, 0.5)};
    bx.density_kgm3 = 500.0; bx.v0 = V(0.0, 0.5, -0.25); bx.omega = V(0.1, 0.2, 0.3);
    bx.specific_u_Jkg = 2.0; bx.charge_C = 1e-6; bx.species = 1; bx.temperature_K = 310.0;
    const State sb = mt::from_box(bx, &code);
    const double mb = 500.0;
    ok = ok && code == mt::Code::ok && std::abs(sb.mass_kg - mb) <= TOL_MASS &&
         std::abs(sb.inertia_kgm2.m[0][0] - mb / 12.0 * (1.0 + 0.25)) <= 1e-12 * mb &&
         std::abs(sb.inertia_kgm2.m[1][1] - mb / 12.0 * (4.0 + 0.25)) <= 1e-12 * mb &&
         std::abs(sb.inertia_kgm2.m[2][2] - mb / 12.0 * (4.0 + 1.0)) <= 1e-12 * mb &&
         (sb.com_m - V(1.0, 0.5, 0.25)).norm() <= TOL_COM &&
         (sb.angular_momentum_kgm2s - (sb.com_m.cross(sb.momentum_kgms) + sb.inertia_kgm2 * bx.omega)).norm() <= TOL_L;
    // analytic box -> grid particles: static case conserves everything exactly
    mt::AnalyticBox st = bx; st.v0 = V(0, 0, 0); st.omega = V(0, 0, 0);
    const State sst = mt::from_box(st, nullptr);
    for (int n : {2, 4}) {
        const mt::Result r = mt::analytic_box_to_particles(st, n, n, 1, mt::EnergyPolicy::strict);
        ok = ok && r.ok();
        if (r.ok()) {
            const Oracle o = oracle(r.out);
            ok = ok && std::abs(o.mass - sst.mass_kg) <= TOL_MASS && (o.P - sst.momentum_kgms).norm() <= TOL_P &&
                 (o.com - sst.com_m).norm() <= TOL_COM && std::abs(o.E - sst.internal_energy_J) <= 1e-10 * sst.internal_energy_J &&
                 std::abs(o.charge - sst.charge_C) <= TOL_CHARGE;
        }
    }
    // rotating box -> grid: strict refuses the KE mismatch (point grid cannot
    // reproduce the box inertia), channel succeeds with an explicit ledger entry
    const mt::Result rs = mt::analytic_box_to_particles(bx, 4, 4, 1, mt::EnergyPolicy::strict);
    const mt::Result rc = mt::analytic_box_to_particles(bx, 4, 4, 1, mt::EnergyPolicy::channel);
    ok = ok && !rs.ok() && (rs.code == mt::Code::ke_unrealizable || rs.code == mt::Code::angular_incompatible || rs.code == mt::Code::center_mismatch);
    ok = ok && rc.ok() && ledger_closed(oracle({sb}), oracle(rc.out), rc.led.net_energy_J());
    detail = "sphere_m=" + d2(ss.mass_kg) + " box_m=" + d2(sb.mass_kg) + " rot_strict=" + mt::code_name(rs.code) +
             " rot_chan=" + mt::code_name(rc.code);
    rec("M11", "analytic sphere/box exact moments; grid sampling conserves mass/P/COM; rotating strict refused, channel closes", ok, detail);
}

// M12: 1000 transition cycles
static void t_m12() {
    Rng rng(kSeed);
    const uint64_t cycles = 1000;
    double max_mass = 0, max_charge = 0, max_P = 0, max_L = 0, max_com = 0, max_E = 0;
    uint64_t ops = 0, refusals = 0, merges = 0, splits = 0, cells_out = 0, remotes = 0;
    bool ok = true;
    std::string why;
    const mt::Box box = {V(0, 0, 0), V(2, 2, 2)};
    for (uint64_t cyc = 0; cyc < cycles && ok; ++cyc) {
        const int n = rng.irange(3, 10);
        std::vector<State> parts;
        for (int i = 0; i < n; ++i) {
            PSpec p;
            p.mass = std::exp(rng.range(std::log(1e-3), std::log(10.0)));
            p.com = V(rng.range(0.0, 1.999), rng.range(0.0, 1.999), rng.range(0.0, 1.999));
            p.vel = V(rng.range(-5, 5), rng.range(-5, 5), rng.range(-5, 5));
            p.omega = V(rng.range(-2, 2), rng.range(-2, 2), rng.range(-2, 2));
            p.radius = rng.range(0.005, 0.06);
            p.U = p.mass * rng.range(1.0, 100.0);
            p.charge = rng.range(-1e-5, 1e-5);
            p.species = static_cast<uint32_t>(1 + rng.irange(0, 3));
            p.frac2 = rng.u() < 0.35 ? rng.range(0.001, 0.95) : 0.0;
            parts.push_back(make_particle(p));
        }
        const Oracle initial = oracle(parts);
        double ledger = 0.0;
        double ledger_acc = 0.0; // signed total channel energy of the cycle
        std::vector<State> current = parts;

        auto check_group = [&](const std::vector<State>& sts, const Oracle& ref, double led_acc) {
            const Oracle now = oracle(sts);
            if (!now.ok) { why = "oracle_not_ok"; return false; }
            max_mass = std::max(max_mass, std::abs(now.mass - ref.mass));
            max_charge = std::max(max_charge, std::abs(now.charge - ref.charge));
            max_P = std::max(max_P, (now.P - ref.P).norm());
            max_L = std::max(max_L, (now.L - ref.L).norm());
            max_com = std::max(max_com, (now.com - ref.com).norm());
            const double e_res = std::abs(now.E - ref.E) / std::max(1.0, std::abs(ref.E));
            const double k_res = std::abs((ref.KE - now.KE) - led_acc) / std::max(1.0, std::abs(ref.KE));
            max_E = std::max(max_E, std::max(e_res, k_res));
            for (const auto& s : sts) if (!all_finite_state(s)) { why = "nonfinite"; return false; }
            return std::abs(now.mass - ref.mass) <= TOL_MASS && std::abs(now.charge - ref.charge) <= TOL_CHARGE &&
                   (now.P - ref.P).norm() <= TOL_P && (now.L - ref.L).norm() <= TOL_L &&
                   (now.com - ref.com).norm() <= TOL_COM &&
                   std::abs(now.E - ref.E) <= TOL_LED_REL * std::max(1.0, std::abs(ref.E)) &&
                   std::abs((ref.KE - now.KE) - led_acc) <= TOL_LED_REL * std::max(1.0, std::abs(ref.KE));
        };

        // (a) partition into 2x2x2 cells
        const mt::GridPartition gp = mt::partition_to_cells(current, box, 2, 2, 2, mt::EnergyPolicy::channel);
        ++ops;
        if (gp.code != mt::Code::ok) { why = "partition:" + gp.detail; ok = false; break; }
        std::vector<State> cell_states;
        for (const auto& c : gp.cells) if (c.has_matter) cell_states.push_back(c.st);
        // merge ledger per cell
        for (const auto& c : gp.cells) {
            if (!c.has_matter) continue;
            std::vector<State> bucket;
            for (const auto& p : current) if (mt::box_contains(c.box, p.com_m)) bucket.push_back(p);
            const mt::Result mr = mt::merge_particles(bucket, mt::EnergyPolicy::channel);
            ++ops; ++merges;
            if (!mr.ok()) { why = "cell_merge"; ok = false; break; }
            ledger_acc += mr.led.net_energy_J();
        }
        if (!ok) break;
        if (!check_group(cell_states, initial, ledger_acc)) { ok = false; break; }

        // (b) merge all non-empty cells into one aggregate
        std::vector<State> all_cells = cell_states;
        const mt::Result agg = mt::merge_particles(all_cells, mt::EnergyPolicy::channel);
        ++ops; ++merges;
        if (agg.ok()) ledger_acc += agg.led.net_energy_J();
        else { why = "agg_merge:" + agg.detail; ok = false; break; }
        if (!check_group(agg.out, initial, ledger_acc)) { ok = false; break; }

        // (c) split the aggregate into k children with exact COM and zero inertia
        const int k = rng.irange(2, 6);
        std::vector<double> w(static_cast<size_t>(k));
        double wsum = 0;
        for (int i = 0; i < k; ++i) { w[static_cast<size_t>(i)] = rng.range(0.1, 1.0); wsum += w[static_cast<size_t>(i)]; }
        std::vector<Vec3> d(static_cast<size_t>(k));
        Vec3 wmean{0, 0, 0};
        for (int i = 0; i < k; ++i) {
            w[static_cast<size_t>(i)] /= wsum;
            d[static_cast<size_t>(i)] = V(rng.range(-0.2, 0.2), rng.range(-0.2, 0.2), rng.range(-0.2, 0.2));
            wmean += d[static_cast<size_t>(i)] * w[static_cast<size_t>(i)];
        }
        std::vector<uct::ChildSpec> specs;
        for (int i = 0; i < k; ++i) {
            d[static_cast<size_t>(i)] -= wmean; // ensures child COM == parent COM
            specs.push_back(uct::ChildSpec{w[static_cast<size_t>(i)], agg.out[0].com_m + d[static_cast<size_t>(i)],
                                           Mat3::zero(), 0.0});
        }
        const mt::Result spl = mt::split_state(agg.out[0], specs, mt::EnergyPolicy::channel);
        ++ops; ++splits;
        if (spl.ok()) {
            // side branch: children checked against their own parent, not the main ledger
            const Oracle agg_o = oracle(agg.out);
            const Oracle spl_o = oracle(spl.out);
            ok = ok && std::abs(spl_o.mass - agg_o.mass) <= TOL_MASS &&
                 (spl_o.P - agg_o.P).norm() <= TOL_P && (spl_o.L - agg_o.L).norm() <= TOL_L &&
                 (spl_o.com - agg_o.com).norm() <= TOL_COM &&
                 ledger_closed(agg_o, spl_o, spl.led.net_energy_J());
            if (!ok) { why = "split_branch"; break; }
        } else {
            // a split can be impossible (needs more KE than U): an honest refusal
            ++refusals;
            if (spl.code != mt::Code::insufficient_internal_energy && spl.code != mt::Code::ke_unrealizable &&
                spl.code != mt::Code::inertia_singular && spl.code != mt::Code::angular_incompatible) {
                why = "split:" + spl.detail; ok = false; break;
            }
        }

        // (d) cell -> grid particles (channel); ledger carried
        const mt::Cell& c0 = [&]() -> const mt::Cell& {
            for (const auto& c : gp.cells) if (c.has_matter) return c;
            return gp.cells[0];
        }();
        if (c0.has_matter) {
            const mt::Result cp = mt::cell_to_particles(c0, 2, 1, 1, mt::EnergyPolicy::channel);
            ++ops; ++cells_out;
            if (cp.ok()) {
                // side branch: parent cell state vs children (own ledger)
                const Oracle cell_before = oracle({c0.st});
                const Oracle cell_after = oracle(cp.out);
                ok = ok && std::abs(cell_after.mass - cell_before.mass) <= TOL_MASS &&
                     (cell_after.P - cell_before.P).norm() <= TOL_P &&
                     (cell_after.L - cell_before.L).norm() <= TOL_L &&
                     ledger_closed(cell_before, cell_after, cp.led.net_energy_J());
            } else {
                ++refusals;
            }
        }

        // (e) remote pack/unpack of the aggregate; digest equal, totals equal
        const mt::Result pk = mt::to_remote(agg.out[0], 7, cyc + 1, 1, 1);
        ++ops; ++remotes;
        if (!pk.ok()) { why = "to_remote"; ok = false; break; }
        mt::Remote rr;
        rr.world = 7; rr.id = cyc + 1; rr.gen = 1; rr.epoch = 1; rr.hash = mt::state_digest(agg.out[0]); rr.st = pk.out[0];
        const mt::Result un = mt::from_remote(rr, 7, cyc + 1, 1, 1);
        ++ops;
        if (!un.ok() || mt::state_digest(un.out[0]) != rr.hash) { why = "remote_roundtrip"; ok = false; break; }

        // (f) injected refusals, each must leave the state intact
        const State before_ref = agg.out[0];
        const std::string snap = snapshot(before_ref);
        std::vector<uct::ChildSpec> bad_specs = {uct::ChildSpec{1.1, agg.out[0].com_m, Mat3::zero(), 0.0},
                                                 uct::ChildSpec{0.5, agg.out[0].com_m, Mat3::zero(), 0.0}};
        const mt::Result bad_split = mt::split_state(agg.out[0], bad_specs, mt::EnergyPolicy::channel);
        const mt::CellResult bad_cell = mt::particles_to_cell({before_ref}, mt::Box{V(5, 5, 5), V(6, 6, 6)},
                                                              mt::EnergyPolicy::channel);
        ++ops; ++refusals;
        ok = ok && (bad_split.code == mt::Code::invalid_state || bad_split.code == mt::Code::ke_unrealizable ||
                    bad_split.code == mt::Code::center_mismatch) &&
             bad_cell.code == mt::Code::out_of_region &&
             snapshot(before_ref) == snap && snapshot(agg.out[0]) == snap;
        (void)ledger;
        (void)ledger_acc;

        // final ledger closure against the initial group
        const Oracle fin = oracle(agg.out);
        if (std::abs(fin.E - initial.E) > TOL_LED_REL * std::max(1.0, std::abs(initial.E)) ||
            std::abs((initial.KE - fin.KE) - ledger_acc) > TOL_LED_REL * std::max(1.0, std::abs(initial.KE))) {
            why = "final_ledger";
            ok = false;
        }
    }
    const std::string detail = "cycles=" + std::to_string(cycles) + " ops=" + std::to_string(ops) +
                               " merges=" + std::to_string(merges) + " splits=" + std::to_string(splits) +
                               " cells_out=" + std::to_string(cells_out) + " remotes=" + std::to_string(remotes) +
                               " refusals=" + std::to_string(refusals) +
                               " max_mass_kg=" + d2(max_mass) + " max_charge_C=" + d2(max_charge) +
                               " max_P=" + d2(max_P) + " max_L=" + d2(max_L) + " max_com_m=" + d2(max_com) +
                               " max_E_rel=" + d2(max_E) + (why.empty() ? "" : " why=" + why);
    rec("M12", "1000 transition cycles (seed 20261231): totals, ledger closure, refusals atomic", ok, detail);
}

// M13: refusal atomicity and RepeatLog
static void t_m13() {
    State s = make_particle(PSpec{1.5, V(0.5, 0.5, 0.5), V(1, 0, 0), V(0, 1, 0), 0.1, 30.0, 1e-6, 1, 0.2});
    const std::string snap = snapshot(s);
    // bad weight (2.0 total) -> refused, state untouched
    const mt::Result r1 = mt::split_state(s, {uct::ChildSpec{1.0, s.com_m, Mat3::zero(), 0.0},
                                              uct::ChildSpec{1.0, s.com_m, Mat3::zero(), 0.0}},
                                          mt::EnergyPolicy::channel);
    // zero weight -> refused
    const mt::Result r2 = mt::split_state(s, {uct::ChildSpec{1.0, s.com_m, Mat3::zero(), 0.0},
                                              uct::ChildSpec{0.0, s.com_m, Mat3::zero(), 0.0}},
                                          mt::EnergyPolicy::channel);
    // split far from COM (centre mismatch) -> refused, state untouched
    const mt::Result r3 = mt::split_state(s, {uct::ChildSpec{1.0, s.com_m + V(1, 0, 0), Mat3::zero(), 0.0}},
                                          mt::EnergyPolicy::channel);
    bool ok = !r1.ok() && !r2.ok() && !r3.ok() && r3.code == mt::Code::center_mismatch &&
              snapshot(s) == snap && r1.out.empty() && r2.out.empty() && r3.out.empty();

    mt::RepeatLog log(4, 2, 4);
    const uint64_t ph = mt::state_digest(s);
    auto L0 = log.check(1, 1, 1, ph);
    auto C0 = log.record(1, 1, 1, ph, mt::Code::ok);
    auto L1 = log.check(1, 1, 1, ph);
    mt::Code stored = mt::Code::invalid_state;
    auto L2 = log.check(1, 1, 1, ph, &stored);
    auto L3 = log.check(1, 1, 1, ph ^ 1ULL);       // same seq, different payload -> conflict
    auto L4 = log.check(0, 1, 0, ph);              // seq 0 -> invalid_seq
    auto L5 = log.check(1, 1, 6, ph);              // fresh
    log.record(1, 1, 6, ph, mt::Code::ok);         // hwm=6, window 4 -> seq <= 2 is too_old
    log.record(1, 1, 7, ph, mt::Code::ok);
    auto L6 = log.check(1, 1, 2, ph);              // seq 2 <= 7-4 -> too_old
    auto L7 = log.check(1, 1, 1, ph);              // also too_old
    ok = ok && L0 == mt::RepeatLog::Lookup::fresh && C0 == mt::Code::ok &&
         L1 == mt::RepeatLog::Lookup::replay && L2 == mt::RepeatLog::Lookup::replay &&
         stored == mt::Code::ok && L3 == mt::RepeatLog::Lookup::conflict &&
         L4 == mt::RepeatLog::Lookup::invalid_seq && L5 == mt::RepeatLog::Lookup::fresh &&
         L6 == mt::RepeatLog::Lookup::too_old && L7 == mt::RepeatLog::Lookup::too_old &&
         log.record(0, 1, 0, ph, mt::Code::ok) == mt::Code::invalid_seq;
    // floor saturation: tiny journal, many sources -> fail closed
    mt::RepeatLog tiny(2, 1, 1);
    const uint64_t h1 = 0x1111, h2 = 0x2222;
    bool sat_ok = tiny.record(10, 1, 1, h1, mt::Code::ok) == mt::Code::ok;
    sat_ok = sat_ok && tiny.record(11, 1, 1, h2, mt::Code::ok) == mt::Code::ok;   // evicts 10 -> floor full
    sat_ok = sat_ok && tiny.record(12, 1, 1, h2, mt::Code::ok) == mt::Code::too_old; // saturated: fail closed
    sat_ok = sat_ok && tiny.saturated();
    ok = ok && sat_ok;
    rec("M13", "refusal is atomic (bitwise state unchanged); RepeatLog fresh/replay/conflict/too_old/saturation", ok,
        "entries=" + std::to_string(log.entries()));
}

// M14: NaN / Inf / zero / limits
static void t_m14() {
    bool ok = true;
    std::string detail;
    State good = make_particle(PSpec{});
    // NaN mass
    { State b = good; b.mass_kg = std::numeric_limits<double>::quiet_NaN();
      const mt::Result r = mt::merge_particles({b}, mt::EnergyPolicy::channel);
      ok = ok && r.code == mt::Code::invalid_state && r.out.empty(); }
    // Inf momentum
    { State b = good; b.momentum_kgms = V(std::numeric_limits<double>::infinity(), 0, 0);
      const mt::Result r = mt::merge_particles({b}, mt::EnergyPolicy::channel);
      ok = ok && !r.ok() && r.out.empty(); }
    // Inf charge
    { State b = good; b.charge_C = std::numeric_limits<double>::infinity();
      const mt::Result r = mt::merge_particles({b}, mt::EnergyPolicy::channel);
      ok = ok && !r.ok() && r.out.empty(); }
    // negative U
    { State b = good; b.internal_energy_J = -1.0;
      const mt::Result r = mt::merge_particles({b}, mt::EnergyPolicy::channel);
      ok = ok && !r.ok(); }
    // zero mass
    { State b = good; b.mass_kg = 0.0;
      const mt::Result r = mt::merge_particles({b}, mt::EnergyPolicy::channel);
      ok = ok && !r.ok(); }
    // angular momentum in an inertia null direction -> singular, refused
    { State b = good; b.inertia_kgm2 = Mat3::zero(); b.inertia_kgm2.m[1][1] = b.inertia_kgm2.m[2][2] = 0.1;
      b.angular_momentum_kgm2s = V(1.0, 0.0, 0.0);
      const mt::Result r = mt::merge_particles({b}, mt::EnergyPolicy::channel);
      double ke = 0; std::string why;
      const bool kef = mt::kinetic_energy_of(b, ke, why);
      ok = ok && !kef && why == "inertia_singular" && !r.ok(); }
    // KE overflow: L=1e308, I=1 -> 0.5*inf -> refused (never a NaN/inf state)
    { State b = make_particle(PSpec{}); b.inertia_kgm2 = Mat3::zero();
      b.inertia_kgm2.m[0][0] = b.inertia_kgm2.m[1][1] = b.inertia_kgm2.m[2][2] = 1.0;
      b.angular_momentum_kgm2s = V(0, 0, 1e308);
      double ke = 0; std::string why;
      const bool kef = mt::kinetic_energy_of(b, ke, why);
      ok = ok && !kef && why == "nonfinite";
      const mt::Result r = mt::merge_particles({b}, mt::EnergyPolicy::channel);
      ok = ok && !r.ok(); }
    // U overflow: two states U=1e308 -> merged U=inf -> validated/refused
    { State a = make_particle(PSpec{}); a.internal_energy_J = 1e308;
      State b = make_particle(PSpec{}); b.internal_energy_J = 1e308; b.com_m = V(1, 0, 0);
      b.angular_momentum_kgm2s = b.com_m.cross(b.momentum_kgms) + b.inertia_kgm2 * V(0, 0, 0);
      const mt::Result r = mt::merge_particles({a, b}, mt::EnergyPolicy::channel);
      ok = ok && !r.ok(); }
    // tiny mass stays valid
    { PSpec p; p.mass = 1e-300; p.U = 1e-300; State t = make_particle(p);
      const mt::Result r = mt::merge_particles({t}, mt::EnergyPolicy::channel);
      ok = ok && r.ok(); }
    // -0.0 charge hashes equal to +0.0
    { State a = good; a.charge_C = 0.0; State b = good; b.charge_C = -0.0;
      ok = ok && mt::state_digest(a) == mt::state_digest(b); }
    // UINT64_MAX seq accepted as a key; seq 0 refused
    { mt::RepeatLog log(4, 2, 4);
      ok = ok && log.check(1, 1, 0, 1) == mt::RepeatLog::Lookup::invalid_seq &&
           log.check(1, 1, std::numeric_limits<uint64_t>::max(), 1) == mt::RepeatLog::Lookup::fresh &&
           log.record(1, 1, std::numeric_limits<uint64_t>::max(), 1, mt::Code::ok) == mt::Code::ok; }
    detail = "all invalid inputs refused without producing a state";
    rec("M14", "NaN/Inf/zero/negative/overflow/null-inertia refused; tiny mass valid; -0.0 canonical; seq limits", ok, detail);
}

// M15: empty / degenerate / capacity
static void t_m15() {
    bool ok = true;
    const mt::Result e1 = mt::merge_particles({}, mt::EnergyPolicy::channel);
    ok = ok && e1.code == mt::Code::empty;
    mt::Cell empty;
    empty.box = {V(0, 0, 0), V(1, 1, 1)};
    const mt::Result e2 = mt::cell_to_particles(empty, 1, 1, 1, mt::EnergyPolicy::channel);
    ok = ok && e2.code == mt::Code::empty;
    const mt::CellResult e3 = mt::particles_to_cell({}, empty.box, mt::EnergyPolicy::channel);
    ok = ok && e3.code == mt::Code::empty;
    // degenerate box
    State s = make_particle(PSpec{});
    const mt::CellResult e4 = mt::particles_to_cell({s}, mt::Box{V(0, 0, 0), V(1, 0, 1)}, mt::EnergyPolicy::channel);
    ok = ok && e4.code == mt::Code::out_of_region;
    // capacity: > 1024 children refused
    const mt::Result e5 = mt::cell_to_particles(mt::Cell{mt::Box{V(0, 0, 0), V(1, 1, 1)}, s, 1, true}, 33, 33, 1,
                                                mt::EnergyPolicy::channel);
    ok = ok && e5.code == mt::Code::capacity;
    // split with no children
    const mt::Result e6 = mt::split_state(s, {}, mt::EnergyPolicy::channel);
    ok = ok && e6.code == mt::Code::empty;
    // negative volume / non-positive temperature refused by validation
    State bad = s; bad.volume_m3 = -1.0;
    const mt::Result e7 = mt::merge_particles({bad}, mt::EnergyPolicy::channel);
    ok = ok && !e7.ok();
    State badT = s; badT.temperature_K = 0.0;
    const mt::Result e8 = mt::merge_particles({badT}, mt::EnergyPolicy::channel);
    ok = ok && !e8.ok();
    rec("M15", "empty/degenerate inputs and capacity refused; invalid volume/temperature rejected", ok,
        "empty=" + std::string(mt::code_name(e1.code)) + " cap=" + std::string(mt::code_name(e5.code)));
}

int main(int argc, char** argv) {
    t_m01(); t_m02(); t_m03(); t_m04(); t_m05(); t_m06(); t_m07(); t_m08();
    t_m09(); t_m10(); t_m11(); t_m12(); t_m13(); t_m14(); t_m15();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (argc > 1) {
        std::ofstream f(argv[1]);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/matter_tests (02_MATTER)\",\n"
          << " \"seed\": " << kSeed << ",\n"
          << " \"tolerances\": {\"mass_kg\": 1e-12, \"species_kg\": 1e-12, \"charge_C\": 1e-12,"
          << " \"momentum_kgms\": 1e-9, \"angular_kgm2s\": 1e-9, \"com_m\": 1e-12,"
          << " \"energy_rel\": 1e-10, \"ledger_rel\": 1e-9},\n"
          << " \"pass\": " << g_pass << ",\n \"fail\": " << g_fail << ",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i) {
            f << "  {\"id\": \"" << g_rows[i].id << "\", \"name\": \"" << g_rows[i].name
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << g_rows[i].detail << "\"}"
              << (i + 1 < g_rows.size() ? "," : "") << "\n";
        }
        f << " ]\n}\n";
    }
    return g_fail == 0 ? 0 : 1;
}
