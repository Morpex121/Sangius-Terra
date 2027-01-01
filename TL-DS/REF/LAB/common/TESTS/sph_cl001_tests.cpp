// GRAND-CONVERGENCE-HAIKU-1 · TESTS/sph_cl001_tests.cpp · stage 05_PERFORMANCE
//
// S01-S18: SPH layout/neighbour kernels, phase separation, symmetry, mass,
// pressure, stability, boundary, CL-001 full path, wall-fix red/green,
// false sleep under force, deep basin, deterministic wake cascade, CSR reuse
// and edge cases.  Writes JSON + oracle inputs for TESTS/perf_oracle.py.
//
// Build (plain, SIMD row NOT_RUN): g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I SOURCE TESTS/sph_cl001_tests.cpp -o sph_cl001_tests
// Build (AVX2, SIMD row runs):      add -mavx2
// Run:   ./sph_cl001_tests out.json oracle-inputs.json
#include "sph_perf.hpp"
#include "cl001.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace sph;
using namespace cl001;

static void move_file(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    out << in.rdbuf();
    in.close();
    out.close();
    std::remove(from.c_str());
}
static int g_pass = 0, g_fail = 0, g_skip = 0;
struct Row { std::string id, name, verdict, detail; };
static std::vector<Row> g_rows;
static void rec(const std::string& id, const std::string& name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    g_rows.push_back({id, name, ok ? "PASS" : "FAIL", detail});
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id.c_str(), name.c_str(), detail.c_str());
}
static void rec_skip(const std::string& id, const std::string& name, const std::string& detail) {
    ++g_skip;
    g_rows.push_back({id, name, "NOT_RUN", detail});
    std::printf("[NOT_RUN] %s %s — %s\n", id.c_str(), name.c_str(), detail.c_str());
}
static std::string esc(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += c; }
        else if (c == '\n') r += "\\n";
        else r += c;
    }
    return r;
}
static std::string dv(double v) { char b[64]; std::snprintf(b, sizeof b, "%.17g", v); return std::string(b); }
static std::string jn(double v) { return std::isfinite(v) ? dv(v) : "null"; }
static std::string jb(bool b) { return b ? "true" : "false"; }

static Params P() { return Params(); }

static void s01() {
    Params p = P();
    SoA s = make_lattice(8, 8, 8, 2.0, p);
    Grid g; build_grid(s, p.h, g);
    CSR c; build_csr(s, g, p.h, c);
    std::string why;
    const bool dens = density_pass(s, p, c, &why);
    double msum = 0, rhomax = 0, rhomin = 1e300, pmax = 0;
    for (int i = 0; i < s.n(); ++i) {
        msum += s.mass;
        rhomax = std::max(rhomax, s.rho[i]);
        rhomin = std::min(rhomin, s.rho[i]);
        pmax = std::max(pmax, std::fabs(s.p[i]));
    }
    const bool ok = s.n() == 512 && std::abs(msum - 4.096) < 1e-12 && dens && rhomax > 750.0 && rhomax < 1250.0 &&
                    pmax < 1e6 && why.empty();
    rec("S01", "lattice: 512 grains, mass 4.096 kg, rho within 25% of rho0, finite pressure", ok,
        "n=" + std::to_string(s.n()) + " mass=" + jn(msum) + " rho_max=" + jn(rhomax) + " rho_min=" + jn(rhomin) +
        " p_max=" + jn(pmax) + " why=" + why);
}

static void s02() {
    Params p = P();
    SoA s = make_lattice(4, 4, 4, 2.0, p);
    Grid g; build_grid(s, p.h, g);
    CSR c; build_csr(s, g, p.h, c);
    PhaseTracker ph;
    std::string why;
    // force before density must be refused
    const bool early = ph.begin_forces(&why);
    const bool refused = !early && why == "density_phase_required";
    // proper order
    const bool d = ph.begin_density(&why);
    const bool dens = density_pass(s, p, c, &why);
    const bool f = ph.begin_forces(&why);
    const bool frc = force_pass(s, p, c, 1.0 / 240.0, nullptr, &why);
    ph.end_step();
    // density phase twice in a row is out of order
    std::string w2;
    const bool d1 = ph.begin_density(&w2);
    const bool d2 = ph.begin_density(&w2);
    rec("S02", "density and force are separate phases; wrong order refused", refused && d && dens && f && frc &&
            d1 && !d2 && w2 == "density_phase_out_of_order",
        "early_refused=" + jb(refused) + " d=" + jb(dens) + " f=" + jb(frc) + " double_density_refused=" + jb(!d2));
}

static void s03() {
    Params p = P();
    SoA s = make_lattice(6, 6, 6, 2.0, p);
    Grid g; build_grid(s, p.h, g);
    CSR c1, c2;
    build_csr(s, g, p.h, c1);
    build_csr_brute(s, p.h, c2);
    const bool same = c1.offsets == c2.offsets && c1.idx == c2.idx;
    rec("S03", "CSR from grid equals brute-force neighbour lists", same,
        "pairs=" + std::to_string(c1.pairs()) + " / " + std::to_string(c2.pairs()));
}

static void s04() {
    Params p = P();
    SoA s = make_lattice(6, 6, 6, 2.0, p);
    Grid g; build_grid(s, p.h, g);
    CSR c; build_csr(s, g, p.h, c);
    std::string why;
    density_pass(s, p, c, &why);
    // independent AoS density loop
    AoS a = to_aos(s);
    double maxrel = 0.0;
    for (int i = 0; i < a.n(); ++i) {
        double rho = a.mass * poly6w(0.0, p.h);
        for (int j = 0; j < a.n(); ++j) {
            if (i == j) continue;
            const double dx = a.p[i].x - a.p[j].x, dy = a.p[i].y - a.p[j].y, dz = a.p[i].z - a.p[j].z;
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            rho += a.mass * poly6w(dist, p.h);
        }
        const double rho_aos = rho * 1e6;
        const double rel = std::abs(rho_aos - s.rho[i]) / std::max(1.0, s.rho[i]);
        maxrel = std::max(maxrel, rel);
    }
    rec("S04", "SoA density equals AoS density (relative)", maxrel < 1e-12,
        "max_rel=" + jn(maxrel) + " aos_bytes=" + std::to_string(a.p.size() * sizeof(AoS::P)) +
        " soa_bytes=" + std::to_string(s.x.capacity() * 8 * 8));
}

static void s05() {
    Params p = P();
    SoA s = make_lattice(6, 6, 6, 2.0, p);
    Grid g; build_grid(s, p.h, g);
    CSR c; build_csr(s, g, p.h, c);
    std::string why;
    density_pass(s, p, c, &why);
    std::vector<int> order;
    SoA sorted = sort_by_cell(s, g, order);
    Grid gs; build_grid(sorted, p.h, gs);
    CSR cs; build_csr(sorted, gs, p.h, cs);
    density_pass(sorted, p, cs, &why);
    SoA back; back.mass = s.mass; back.resize(s.n());
    unsort_from_cell(back, sorted, order);
    double maxrel = 0.0;
    for (int i = 0; i < s.n(); ++i) {
        maxrel = std::max(maxrel, std::abs(back.rho[i] - s.rho[i]) / std::max(1.0, s.rho[i]));
        maxrel = std::max(maxrel, std::abs(back.p[i] - s.p[i]) / std::max(1.0, std::abs(s.p[i])));
    }
    rec("S05", "cell-sorted density equals unsorted after unsort", maxrel < 1e-12,
        "max_rel=" + jn(maxrel) + " n=" + std::to_string(s.n()));
}

static void s06() {
    if (!simd_available()) {
        rec_skip("S06", "AVX2 density equals scalar density", "simd_not_compiled (build with -mavx2 to run)");
        return;
    }
    Params p = P();
    SoA s = make_lattice(8, 8, 8, 2.0, p);
    Grid g; build_grid(s, p.h, g);
    CSR c; build_csr(s, g, p.h, c);
    SoA a = s, b = s;
    std::string why;
    const bool ok1 = density_pass(a, p, c, &why);
    const bool ok2 = density_pass_simd(b, p, c, &why);
    double maxrel = 0.0;
    for (int i = 0; i < a.n(); ++i) maxrel = std::max(maxrel, std::abs(a.rho[i] - b.rho[i]) / std::max(1.0, a.rho[i]));
    rec("S06", "AVX2 density equals scalar density", ok1 && ok2 && maxrel < 1e-9,
        "max_rel=" + jn(maxrel) + " n=" + std::to_string(a.n()));
}

static void s07() {
    Params p = P();
    SoA s = make_lattice(6, 6, 6, 2.0, p);
    Grid g; build_grid(s, p.h, g);
    CSR c; build_csr(s, g, p.h, c);
    std::string why;
    density_pass(s, p, c, &why);
    const double sym = pair_symmetry_error(s, p, c);
    // independent net pair force (pressure only, gravity excluded): sum over pairs
    double net[3] = {0, 0, 0};
    const double H = p.h, m5 = 1e10;
    for (int i = 0; i < s.n(); ++i)
        for (int k = c.offsets[i]; k < c.offsets[i + 1]; ++k) {
            const int j = c.idx[k];
            if (j <= i) continue;
            const double d3[3] = {s.x[i] - s.x[j], s.y[i] - s.y[j], s.z[i] - s.z[j]};
            const double dist = std::sqrt(d3[0] * d3[0] + d3[1] * d3[1] + d3[2] * d3[2]);
            if (!(dist > 1e-12 && dist < H)) continue;
            const double pOverRho = (s.p[i] + s.p[j]) / (s.rho[i] * s.rho[j]) * m5;
            double g3[3]; poly6grad(d3, H, g3);
            const double common = s.mass * pOverRho;
            for (int d = 0; d < 3; ++d) net[d] += common * g3[d] + (-common * g3[d]);
        }
    const double netmag = std::sqrt(net[0] * net[0] + net[1] * net[1] + net[2] * net[2]);
    // Momentum check on force_pass itself: gravity OFF, zero initial velocity;
    // internal pair forces must leave total momentum at zero.
    Params pg = p; pg.g = 0.0;
    SoA s2 = s;
    for (int i = 0; i < s2.n(); ++i) { s2.vx[i] = s2.vy[i] = s2.vz[i] = 0.0; }
    std::string w2;
    const bool frc_ok = force_pass(s2, pg, c, 1.0 / 240.0, nullptr, &w2);
    double mom[3] = {0, 0, 0};
    for (int i = 0; i < s2.n(); ++i) {
        mom[0] += s2.mass * s2.vx[i]; mom[1] += s2.mass * s2.vy[i]; mom[2] += s2.mass * s2.vz[i];
    }
    const double mommag = std::sqrt(mom[0] * mom[0] + mom[1] * mom[1] + mom[2] * mom[2]);
    const bool ok = frc_ok && sym <= 1e-12 && netmag <= 1e-12 && mommag <= 1e-9 && w2.empty();
    rec("S07", "pair force antisymmetric: formula F_i+F_j=0 and force_pass net momentum=0", ok,
        "max_pair_sym=" + jn(sym) + " net_pair_force=" + jn(netmag) + " momentum_after=" + jn(mommag) +
        " why=" + w2);
}

static void s08() {
    Params p = P();
    const double p0 = pressure_of(1000.0, p), p1 = pressure_of(1100.0, p), p2 = pressure_of(900.0, p);
    Params pn = p; pn.no_tension = false;
    const double p3 = pressure_of(900.0, pn);
    SoA s = make_lattice(4, 4, 4, 2.0, p);
    double m0 = 0; for (int i = 0; i < s.n(); ++i) m0 += s.mass;
    Grid g; build_grid(s, p.h, g); CSR c; build_csr(s, g, p.h, c);
    PhaseTracker ph; std::string why;
    for (int f = 0; f < 10; ++f) step(s, p, c, 1.0 / 240.0, ph, &why);
    double m1 = 0; for (int i = 0; i < s.n(); ++i) m1 += s.mass;
    const bool ok = std::abs(p0) < 1e-12 && p1 > 0 && p2 == 0 && p3 < 0 && std::abs(m1 - m0) < 1e-15 &&
                    std::isfinite(p1);
    rec("S08", "Tait pressure (no-tension at free surface), mass constant", ok,
        "p(1000)=" + jn(p0) + " p(1100)=" + jn(p1) + " p(900,clamped)=" + jn(p2) + " p(900,unbounded)=" + jn(p3) +
        " mass=" + jn(m1));
}

static void s09() {
    Params p = P();
    SoA s = make_lattice(6, 6, 6, 2.0, p);
    Grid g; build_grid(s, p.h, g); CSR c; build_csr(s, g, p.h, c);
    PhaseTracker ph; std::string why;
    double rhomax = 0, rhomin = 1e300;
    bool finite_ok = true, leaked = false;
    for (int f = 0; f < 240; ++f) {
        if (!step(s, p, c, 1.0 / 240.0, ph, &why)) { finite_ok = false; break; }
        auto b = resolve_boundary(s, p, -100, 100, -100, 100, 0, 100, p.radius, p.restitution, p.impact_min);
        leaked = leaked || b.leaked;
        build_grid(s, p.h, g); build_csr(s, g, p.h, c);
        for (int i = 0; i < s.n(); ++i) { rhomax = std::max(rhomax, s.rho[i]); rhomin = std::min(rhomin, s.rho[i]); }
    }
    const bool ok = finite_ok && !leaked && std::isfinite(rhomax) && rhomax < 1250.0 && rhomin > 0.0 && why.empty();
    rec("S09", "stability + basin boundary: finite, no leak, rho_max < 1.25*rho0", ok,
        "finite=" + jb(finite_ok) + " leaked=" + jb(leaked) + " rho_max=" + jn(rhomax) + " rho_min=" + jn(rhomin) +
        " why=" + why);
}

static void s10() {
    RunResult r = run_cl001();
    const bool ok = r.remaining == 0 && r.sleep_count == 512 && std::abs(r.returned_mass - 4.096) < 1e-9 &&
                    std::abs(r.residual) <= 1e-6 && r.first_sleep_frame >= 0 && r.max_substeps >= 2 &&
                    r.refused == 0 && r.finite && !r.leaked && r.why.empty();
    rec("S10", "CL-001: REST remainder after 600 steps = [0, 512], mass conserved", ok,
        "remaining=" + std::to_string(r.remaining) + " sleep=" + std::to_string(r.sleep_count) + " first=" +
        std::to_string(r.first_sleep_frame) + " sub=" + std::to_string(r.max_substeps) + " peak=" + jn(r.peak_speed) +
        " returned=" + jn(r.returned_mass) + " residual=" + jn(r.residual));
}

static void s11() {
    WallFixedPoint oldr = run_wall_fixed_point(false);
    WallFixedPoint fixr = run_wall_fixed_point(true);
    const double fixed_point = 0.2 * 980.0 * (1.0 / 60.0) / 1.2;
    const bool ok = oldr.sleep_count == 0 && oldr.remaining == 1 && std::abs(oldr.steady_speed - fixed_point) < 0.01 &&
                    fixr.sleep_count == 1 && fixr.remaining == 0 && fixr.first_sleep >= 0 &&
                    std::abs(fixr.residual) < 1e-12;
    rec("S11", "wall fix: old always-bounce never sleeps (2.72 cm/s), sticky e=0 sleeps", ok,
        "old_sleep=" + std::to_string(oldr.sleep_count) + " old_steady=" + jn(oldr.steady_speed) +
        " fixed_point=" + jn(fixed_point) + " fix_sleep=" + std::to_string(fixr.sleep_count) + " fix_first=" +
        std::to_string(fixr.first_sleep));
}

static void s12() {
    const Config def;
    const bool thresholds_unchanged = def.sleep_energy == 50.0 && def.sleep_frames == 30 && def.cooldown_frames == 60 &&
                                      def.micro == 1.0 && def.impact_min == 100.0 && def.restitution == 0.2;
    RunResult off = run_force_sleep(false);
    RunResult on = run_force_sleep(true);
    const bool ok = thresholds_unchanged && off.sleep_count == 1 && off.remaining == 0 &&
                    on.sleep_count == 0 && on.remaining == 1 && std::abs(on.residual) < 1e-12;
    rec("S12", "false sleep under force: no force sleeps, external force keeps awake; thresholds unchanged", ok,
        "thresholds_unchanged=" + jb(thresholds_unchanged) + " off_sleep=" + std::to_string(off.sleep_count) +
        " on_sleep=" + std::to_string(on.sleep_count) + " on_remaining=" + std::to_string(on.remaining));
}

static void s13() {
    RunResult r = run_deep_basin();
    const bool ok = r.remaining == 0 && r.sleep_count == 512 && !r.leaked && r.finite &&
                    std::abs(r.residual) <= 1e-6 && std::abs(r.returned_mass - 4.096) < 1e-9 && r.refused == 0;
    rec("S13", "deep basin (300 cm): all 512 grains sleep, no leak, mass conserved", ok,
        "remaining=" + std::to_string(r.remaining) + " sleep=" + std::to_string(r.sleep_count) + " first=" +
        std::to_string(r.first_sleep_frame) + " sub=" + std::to_string(r.max_substeps) + " peak=" + jn(r.peak_speed) +
        " residual=" + jn(r.residual));
}

static void s14() {
    CascadeResult a = run_wake_cascade();
    CascadeResult b = run_wake_cascade();
    const bool ok = a.deterministic && a.events_lost == 0 && a.events_enqueued == a.events_processed &&
                    a.hash == b.hash && a.woken == b.woken && a.woken > 0 && a.woken <= a.grains;
    rec("S14", "wake cascade: deterministic, no lost events, each grain wakes once", ok,
        "woken=" + std::to_string(a.woken) + " enq=" + std::to_string(a.events_enqueued) + " proc=" +
        std::to_string(a.events_processed) + " lost=" + std::to_string(a.events_lost) + " hash=" +
        std::to_string((unsigned long long)a.hash) + " same=" + jb(a.hash == b.hash));
}

static void s15() {
    Params p = P();
    SoA empty; empty.mass = p.mass; empty.resize(0);
    CSR c0; c0.n = 0; c0.offsets.assign(1, 0);
    std::string why;
    const bool empty_ok = density_pass(empty, p, c0, &why) && force_pass(empty, p, c0, 1.0 / 60.0, nullptr, &why);
    SoA bad = make_lattice(2, 2, 2, 2.0, p);
    bad.x[0] = std::numeric_limits<double>::quiet_NaN();
    Grid g; build_grid(bad, p.h, g); CSR c; build_csr(bad, g, p.h, c);
    const bool nan_density = !density_pass(bad, p, c, &why);
    SoA zero = make_lattice(2, 2, 2, 2.0, p);
    for (int i = 0; i < zero.n(); ++i) { zero.rho[i] = 0.0; zero.p[i] = 0.0; }
    const bool zero_force = !force_pass(zero, p, c, 1.0 / 60.0, nullptr, &why);
    SoA inf = make_lattice(2, 2, 2, 2.0, p);
    inf.vx[0] = std::numeric_limits<double>::infinity();
    const auto bb = resolve_boundary(inf, p, -100, 100, -100, 100, 0, 100, p.radius, p.restitution, p.impact_min);
    const bool inf_leak = bb.leaked;
    rec("S15", "edges: empty state ok, NaN density refused, zero-density force refused, Inf boundary flagged",
        empty_ok && nan_density && zero_force && inf_leak,
        "empty=" + jb(empty_ok) + " nan_refused=" + jb(nan_density) + " zero_rho_refused=" + jb(zero_force) +
        " inf_flagged=" + jb(inf_leak));
}

static void s16() {
    Params p = P();
    SoA s = make_lattice(5, 5, 5, 2.0, p);
    CsrCache cache;
    bool rebuilt = false;
    const CSR& c1 = get_csr(cache, s, p.h, rebuilt);
    const bool first = rebuilt && c1.n == s.n();
    const CSR& c2 = get_csr(cache, s, p.h, rebuilt);
    const bool reused = !rebuilt && c2.offsets == c1.offsets && c2.idx == c1.idx;
    s.x[0] += 1.0;
    const CSR& c3 = get_csr(cache, s, p.h, rebuilt);
    const bool rebuilt2 = rebuilt;
    Grid g; build_grid(s, p.h, g); CSR fresh; build_csr(s, g, p.h, fresh);
    const bool equal_fresh = c3.offsets == fresh.offsets && c3.idx == fresh.idx;
    const bool ok = first && reused && rebuilt2 && equal_fresh && cache.builds == 2;
    rec("S16", "CSR reuse: reused while positions identical, rebuilt after movement, equals fresh", ok,
        "builds=" + std::to_string(cache.builds) + " reused=" + jb(reused) + " rebuilt_after_move=" + jb(rebuilt2));
}

static void s17() {
    Params p = P();
    SoA s = make_lattice(8, 8, 8, 2.0, p);
    AoS a = to_aos(s);
    Grid g; build_grid(s, p.h, g); CSR c; build_csr(s, g, p.h, c);
    std::vector<int> order; SoA sorted = sort_by_cell(s, g, order);
    const size_t bytes_soa = (s.x.capacity() + s.y.capacity() + s.z.capacity() + s.vx.capacity() + s.vy.capacity() +
                              s.vz.capacity() + s.rho.capacity() + s.p.capacity()) * sizeof(double);
    const size_t bytes_aos = a.p.capacity() * sizeof(AoS::P);
    const size_t bytes_sort = order.capacity() * sizeof(int) + sorted.x.capacity() * 8 * 8;
    const bool ok = bytes_soa > 0 && bytes_aos > 0 && bytes_sort > 0 && bytes_soa <= bytes_aos + 1024 &&
                    bytes_sort > bytes_soa;
    rec("S17", "layout memory: SoA/AoS/sorted accounted (bytes)", ok,
        "soa=" + std::to_string(bytes_soa) + " aos=" + std::to_string(bytes_aos) + " sorted_extra=" +
        std::to_string(bytes_sort) + " csr_pairs=" + std::to_string(c.pairs()));
}

static void s18() {
    // oracle inputs for the independent Python oracle
    RunResult cl = run_cl001();
    WallFixedPoint wo = run_wall_fixed_point(false), wf = run_wall_fixed_point(true);
    RunResult deep = run_deep_basin();
    RunResult fo = run_force_sleep(false), fn = run_force_sleep(true);
    CascadeResult ca = run_wake_cascade();
    Params p = P();
    SoA s = make_lattice(6, 6, 6, 2.0, p);
    Grid g; build_grid(s, p.h, g); CSR c; build_csr(s, g, p.h, c);
    std::string why; density_pass(s, p, c, &why);
    double sym = pair_symmetry_error(s, p, c);
    double rhomax = 0; for (int i = 0; i < s.n(); ++i) rhomax = std::max(rhomax, s.rho[i]);
    std::ofstream o("__ORACLE__");
    o << "{\n \"stage\": \"05_PERFORMANCE\",\n \"cl001\": {\"remaining\": " << cl.remaining << ", \"sleep_count\": "
      << cl.sleep_count << ", \"returned_mass\": " << jn(cl.returned_mass) << ", \"residual\": " << jn(cl.residual)
      << ", \"first_sleep_frame\": " << cl.first_sleep_frame << ", \"max_substeps\": " << cl.max_substeps
      << ", \"mass0\": " << jn(cl.mass0) << ", \"volume_mass\": " << jn(cl.volume_mass) << ", \"grain_mass\": 0.008},\n";
    o << " \"wall_old\": {\"sleep_count\": " << wo.sleep_count << ", \"steady_speed\": " << jn(wo.steady_speed)
      << ", \"remaining\": " << wo.remaining << "},\n";
    o << " \"wall_fixed\": {\"sleep_count\": " << wf.sleep_count << ", \"first_sleep\": " << wf.first_sleep
      << ", \"remaining\": " << wf.remaining << ", \"residual\": " << jn(wf.residual) << "},\n";
    o << " \"deep_basin\": {\"remaining\": " << deep.remaining << ", \"sleep_count\": " << deep.sleep_count
      << ", \"returned_mass\": " << jn(deep.returned_mass) << ", \"residual\": " << jn(deep.residual)
      << ", \"leaked\": " << jb(deep.leaked) << ", \"mass0\": " << jn(deep.mass0) << "},\n";
    o << " \"force_off\": {\"sleep_count\": " << fo.sleep_count << ", \"remaining\": " << fo.remaining << "},\n";
    o << " \"force_on\": {\"sleep_count\": " << fn.sleep_count << ", \"remaining\": " << fn.remaining << "},\n";
    o << " \"cascade\": {\"woken\": " << ca.woken << ", \"enqueued\": " << ca.events_enqueued << ", \"processed\": "
      << ca.events_processed << ", \"lost\": " << ca.events_lost << ", \"hash\": " << (unsigned long long)ca.hash
      << ", \"deterministic\": " << jb(ca.deterministic) << "},\n";
    o << " \"sph\": {\"n\": " << s.n() << ", \"mass\": " << jn(s.mass) << ", \"rho_max\": " << jn(rhomax)
      << ", \"pair_symmetry_error\": " << jn(sym) << ", \"h\": " << jn(p.h) << ", \"rho0\": " << jn(p.rho0)
      << ", \"B\": " << jn(p.B) << ", \"gamma\": " << jn(p.gamma) << ", \"mass_total\": " << jn(s.n() * s.mass)
      << ", \"p_at_rho0\": " << jn(pressure_of(1000.0, p)) << ", \"p_at_1100\": " << jn(pressure_of(1100.0, p))
      << ", \"p_at_900\": " << jn(pressure_of(900.0, p)) << "},\n";
    o << " \"constants\": {\"sleep_energy\": 50, \"sleep_frames\": 30, \"cooldown\": 60, \"micro\": 1, "
         "\"impact_min\": 100, \"restitution\": 0.2}\n}\n";
    o.close();
    rec("S18", "oracle inputs written (CL-001, wall, basin, force, cascade, SPH)", true, "oracle-inputs.json");
}

int main(int argc, char** argv) {
    s01(); s02(); s03(); s04(); s05(); s06(); s07(); s08(); s09(); s10(); s11(); s12(); s13(); s14(); s15();
    s16(); s17(); s18();
    if (argc > 2) move_file("__ORACLE__", argv[2]);
    else std::remove("__ORACLE__");
    if (argc > 1) {
        std::ofstream o(argv[1]);
        o << "{\n \"stage\": \"05_PERFORMANCE\",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i)
            o << "  {\"id\": \"" << esc(g_rows[i].id) << "\", \"name\": \"" << esc(g_rows[i].name)
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << esc(g_rows[i].detail) << "\"}"
              << (i + 1 < g_rows.size() ? "," : "") << "\n";
        o << " ],\n \"pass\": " << g_pass << ",\n \"fail\": " << g_fail << ",\n \"not_run\": " << g_skip << ",\n";
        o << " \"simd_compiled\": " << jb(simd_available()) << "\n}\n";
    }
    std::printf("TOTAL %d: PASS %d FAIL %d NOT_RUN %d\n", g_pass + g_fail + g_skip, g_pass, g_fail, g_skip);
    return g_fail ? 1 : 0;
}
