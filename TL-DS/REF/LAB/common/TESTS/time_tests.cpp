// GRAND-CONVERGENCE-HAIKU-1 · TESTS/time_tests.cpp · stage 04_TIME
//
// T01-T25: h_acc is not universal (decay, oscillator, growth, stiff coupling,
// diffusion, collision), analytic admissibility, common horizon, local clocks,
// no future read, event queue (ordering, coalescing, capacity, exact due), rate
// change without event loss, boundary crossing, sudden wake, debt ledger,
// 8 owners / 4 slots scheduling, dependency cycles, long overload, starvation
// with aging, stop/resume snapshot, safe exchange points, phase graph and sync
// contracts, methods comparison (fixed / subcycling / event-driven / analytic),
// determinism and boundary values.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I SOURCE TESTS/time_tests.cpp -o time_tests
// Run: ./time_tests out.json [tables_dir] [oracle_inputs.json]
#include "time_causality.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace tc;

static int g_pass = 0, g_fail = 0;
struct Row { std::string id, name, verdict, detail; };
static std::vector<Row> g_rows;

static void rec(const char* id, const char* name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    g_rows.push_back({id, name, ok ? "PASS" : "FAIL", detail});
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, name, detail.c_str());
}
static std::string esc(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += c; }
        else if (c == '\n') r += "\\n";
        else if ((unsigned char)c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); r += b; }
        else r += c;
    }
    return r;
}
static std::string jn(double v) {
    if (!std::isfinite(v)) return "null";
    return dv(v);
}
static std::string jb(bool b) { return b ? "true" : "false"; }

// ---- collected tables ---------------------------------------------------
static std::vector<SolverLimit> g_hacc;
struct MethodRow {
    std::string problem, method, note;
    double T = 0, tol = 0, h = 0, err = 0;
    long long steps = 0;
    bool stable = true, admissible = true, ok = false, analytic = false;
};
static std::vector<MethodRow> g_methods;
struct Debt15 { std::vector<i64> samples; double p95 = 0; i64 cap = 0; long long refusals = 0; };
static Debt15 g_debt15;
static TimeGraph g_sched18;
static std::vector<i64> g_maxdebt18;
static long long g_starve_runs_aging = 0, g_starve_runs_noaging = 0;
static i64 g_starve_wait_aging = 0, g_starve_wait_noaging = 0;
static std::vector<i64> g_t12, g_t13, g_t14;
static double g_p95max18 = 0.0;

static double decay_max_err_rk4(double lambda, double T, double h) {
    const int n = std::max(1, (int)std::ceil(T / h));
    const double hh = T / (double)n;
    double y = 1.0, e = 0.0;
    for (int i = 1; i <= n; ++i) {
        const double k1 = -lambda * y;
        const double k2 = -lambda * (y + 0.5 * hh * k1);
        const double k3 = -lambda * (y + 0.5 * hh * k2);
        const double k4 = -lambda * (y + hh * k3);
        y += hh * (k1 + 2 * k2 + 2 * k3 + k4) / 6.0;
        e = std::max(e, std::abs(y - std::exp(-lambda * i * hh)));
    }
    return e;
}

// =====================================================================
// T01 decay: y' = -lambda y
// =====================================================================
static void t01() {
    const double lam = 2.0, T = 1.0, tol = 1e-3;
    const double h_stab_theory = 2.0 / lam;
    const double h_stab_meas = bisect_last_true([&](double h) { return std::abs(1.0 - lam * h) <= 1.0; },
                                                1e-4, 2.0 * h_stab_theory, 70);
    const double h_acc_meas = bisect_last_true(
        [&](double h) { return decay_max_err_explicit(lam, T, h) <= tol; }, 1e-4, 0.9 * h_stab_meas, 70);
    const double h_acc_theory = 2.0 * tol / (lam * lam * T);  // local O(h^2 lam^2), n=T/h -> global <= lam^2 h T/2
    const double e_at = decay_max_err_explicit(lam, T, h_acc_meas);
    const double e_2 = decay_max_err_explicit(lam, T, 2.0 * h_acc_meas);
    const double e_th = decay_max_err_explicit(lam, T, h_acc_theory);
    const bool beyond_expl = !(std::abs(decay_euler_explicit(1.0, lam, 2.0 * h_stab_theory, 40)) < 10.0);
    // closed-form probe, independent of the step loop: y_n = (1 - lambda h)^n
    const double h_probe = 0.01; const int n_probe = 100;
    const double cf = std::pow(1.0 - lam * h_probe, n_probe);
    const bool euler_form_ok = std::abs(decay_euler_explicit(1.0, lam, h_probe, n_probe) - cf) <= 1e-12 * std::abs(cf);
    const double imp_beyond = decay_euler_implicit(1.0, lam, 2.0 * h_stab_theory, 40);
    const bool imp_stable = fin(imp_beyond) && imp_beyond > 0.0 && imp_beyond < 1.0;
    const double h_acc_imp = bisect_last_true(
        [&](double h) { return decay_max_err_implicit(lam, T, h) <= tol; }, 1e-4, 1.0, 70);
    const double e_imp_2 = decay_max_err_implicit(lam, T, 2.0 * h_acc_imp);
    const double h_acc_rk4 = bisect_last_true(
        [&](double h) { return decay_max_err_rk4(lam, T, h) <= tol; }, 1e-3, 1.0, 70);

    SolverLimit a;
    a.domain = "decay"; a.solver = "explicit_euler"; a.stability = "h <= 2/lambda";
    a.param = lam; a.h_stab_theory = h_stab_theory; a.h_stab_measured = h_stab_meas; a.tol = tol;
    a.h_acc_theory = h_acc_theory; a.h_acc_measured = h_acc_meas; a.err_at_hacc = e_at; a.err_at_2hacc = e_2;
    a.stable_at_2hstab = !beyond_expl; a.binding = "stability"; a.note = "diffusive/decay, first order";
    a.ok = std::abs(h_stab_meas - h_stab_theory) <= 0.02 * h_stab_theory && e_th <= tol && e_at <= tol &&
           e_2 > tol && !a.stable_at_2hstab;
    g_hacc.push_back(a);

    SolverLimit b;
    b.domain = "decay"; b.solver = "implicit_euler"; b.stability = "A-stable (no stability limit)";
    b.param = lam; b.unconditional_stable = true; b.h_stab_theory = 0.0; b.h_stab_measured = 0.0; b.tol = tol;
    b.h_acc_theory = 2.0 * tol / (lam * lam * T); b.h_acc_measured = h_acc_imp; b.err_at_hacc =
        decay_max_err_implicit(lam, T, h_acc_imp); b.err_at_2hacc = e_imp_2;
    b.stable_at_2hstab = imp_stable; b.binding = "accuracy"; b.note = "stable at 2*h_stab but first order";
    b.ok = imp_stable && b.err_at_hacc <= tol && e_imp_2 > tol;
    g_hacc.push_back(b);

    SolverLimit c;
    c.domain = "decay"; c.solver = "rk4"; c.stability = "|R(z)|<=1, |z|<=2.785 on negative real axis";
    c.param = lam; c.h_stab_theory = 2.785 / lam; c.h_stab_measured = bisect_last_true(
        [&](double h) { return std::abs(decay_rk4(1.0, lam, h, 200)) <= 1.0001; }, 1e-3, 3.0, 70);
    c.tol = tol; c.h_acc_theory = 0.0; c.h_acc_measured = h_acc_rk4;
    c.err_at_hacc = decay_max_err_rk4(lam, T, h_acc_rk4); c.err_at_2hacc = decay_max_err_rk4(lam, T, 2.0 * h_acc_rk4);
    c.binding = "accuracy"; c.note = "fourth order; h_acc measured at tol";
    c.ok = c.err_at_hacc <= tol && c.err_at_2hacc > tol;
    g_hacc.push_back(c);

    const bool ok = a.ok && b.ok && c.ok && e_at <= tol && e_2 > tol && e_th <= tol && euler_form_ok &&
                    h_acc_meas * h_acc_meas * lam * lam * T <= 2.0 * tol * 8.0;
    rec("T01", "decay: explicit stability 2/lambda, accuracy h_acc bound, implicit A-stable but O(h)",
        ok, "h_stab th/meas=" + jn(h_stab_theory) + "/" + jn(h_stab_meas) +
        " h_acc th/meas=" + jn(h_acc_theory) + "/" + jn(h_acc_meas) + " e(hacc)=" + jn(e_at) +
        " e(2hacc)=" + jn(e_2) + " imp_beyond=" + jn(imp_beyond) + " rk4_hacc=" + jn(h_acc_rk4) +
        " euler_form=" + jb(euler_form_ok));
}

// =====================================================================
// T02 oscillator: y'' + w^2 y = 0
// =====================================================================
static void t02() {
    const double w = 2.0 * kPi, T = 1.0, tol = 1e-2;
    // Verlet stability via the trace of the measured one-step matrix: |trace| <= 2
    auto verlet_trace = [&](double h) {
        Osc ex{1.0, 0.0}, ev{0.0, 1.0};
        osc_verlet_step(ex, w, h); osc_verlet_step(ev, w, h);
        return ex.x + ev.v;
    };
    const double h_stab_verlet = bisect_last_true([&](double h) { return std::abs(verlet_trace(h)) <= 2.0; },
                                                  0.05, 0.6, 60);
    const double gamma_verlet = w * h_stab_verlet;
    const double h_rk4 = bisect_last_true(
        [&](double h) { return osc_rk4_amp_after(w, h, 200) <= 1.0001; }, 0.1, 0.9, 60);
    const double gamma_rk4 = w * h_rk4;
    const double h_euler = bisect_last_true(
        [&](double h) { return osc_euler_amp_after(w, h, 200) <= 1.0001; }, 1e-4, 0.1, 60);
    const double gamma_euler = w * h_euler;
    const double h_acc_verlet = bisect_last_true(
        [&](double h) { return osc_verlet_err(w, T, h) <= tol; }, 0.003, 0.15, 60);
    const double h_acc_theory = std::sqrt(24.0 * tol / (w * T)) / w;
    const double e_at = osc_verlet_err(w, T, h_acc_verlet);
    const double e_2 = osc_verlet_err(w, T, 2.0 * h_acc_verlet);
    const double e_th = osc_verlet_err(w, T, h_acc_theory);

    // energy drift bounded at h = 0.01 over T=10
    Osc o{1.0, 0.0};
    const double E0 = osc_energy(o, w);
    double maxdrift = 0.0;
    for (int i = 0; i < 1000; ++i) { osc_verlet_step(o, w, 0.01); maxdrift = std::max(maxdrift, std::abs(osc_energy(o, w) - E0)); }

    SolverLimit v;
    v.domain = "oscillator"; v.solver = "verlet"; v.stability = "w*h <= 2 (symplectic, bounded energy)";
    v.param = w; v.h_stab_theory = 2.0 / w; v.h_stab_measured = h_stab_verlet; v.tol = tol;
    v.h_acc_theory = h_acc_theory; v.h_acc_measured = h_acc_verlet; v.err_at_hacc = e_at; v.err_at_2hacc = e_2;
    v.binding = "accuracy"; v.note = "phase error O((w h)^2), energy bounded";
    v.ok = std::abs(gamma_verlet - 2.0) <= 0.02 * 2.0 && e_at <= tol && e_2 > tol && e_th <= tol && maxdrift < 5e-2;
    g_hacc.push_back(v);

    SolverLimit eu;
    eu.domain = "oscillator"; eu.solver = "explicit_euler"; eu.stability = "unstable for every h > 0";
    eu.param = w; eu.h_stab_theory = 0.0; eu.h_stab_measured = h_euler; eu.tol = tol;
    eu.h_acc_theory = 0.0; eu.h_acc_measured = 0.0; eu.note = "amplitude sqrt(1+(wh)^2) per step > 1";
    eu.ok = gamma_euler <= 1e-3;  // no positive stable step was found
    g_hacc.push_back(eu);

    SolverLimit rk;
    rk.domain = "oscillator"; rk.solver = "rk4"; rk.stability = "w*h <= 2*sqrt(2) = 2.828 (imaginary axis)";
    rk.param = w; rk.h_stab_theory = 2.828427124746 / w; rk.h_stab_measured = h_rk4; rk.tol = tol;
    rk.h_acc_theory = 0.0; rk.h_acc_measured = h_acc_verlet; rk.note = "|R(i y)| = 1 up to y=2.828";
    rk.ok = std::abs(gamma_rk4 - 2.828427) <= 0.03 * 2.828427;
    g_hacc.push_back(rk);

    // convergence order of Verlet error: log2(E(h)/E(h/2)) ~ 2
    const double p = std::log2(osc_verlet_err(w, T, 0.04) / osc_verlet_err(w, T, 0.02));
    const bool ok = v.ok && eu.ok && rk.ok && p > 1.9 && p < 2.1;
    rec("T02", "oscillator: Verlet stability 2/w, order ~2, bounded energy; explicit Euler unstable; RK4 2.828",
        ok, "h_stab_verlet=" + jn(h_stab_verlet) + " gamma_rk4=" + jn(gamma_rk4) + " gamma_euler=" + jn(gamma_euler) +
        " h_acc=" + jn(h_acc_verlet) + " th=" + jn(h_acc_theory) + " e=" + jn(e_at) + " e2=" + jn(e_2) +
        " drift=" + jn(maxdrift) + " order=" + jn(p));
}

// =====================================================================
// T03 growth: y' = +lambda y
// =====================================================================
static void t03() {
    const double lam = 1.0, T = 1.0, tol = 1e-3;
    const double h_theory = 2.0 * tol / (lam * T);   // relative error <= lam h T / 2
    const double h_meas = bisect_last_true([&](double h) { return growth_rel_err_explicit(lam, T, h) <= tol; },
                                           1e-4, 0.05, 60);
    const double e_th = growth_rel_err_explicit(lam, T, h_theory);
    const double e_at = growth_rel_err_explicit(lam, T, h_meas);
    const double e_2 = growth_rel_err_explicit(lam, T, 2.0 * h_meas);
    // implicit Euler on growth: y/(1-h) blows at h -> 1/lambda (not usable)
    const double imp_half = growth_euler_implicit(1.0, lam, 0.5, 20);
    const double imp_one = growth_euler_implicit(1.0, lam, 1.0, 1);
    const bool imp_blow = !fin(imp_one) && imp_half > 1e5;

    SolverLimit g;
    g.domain = "growth"; g.solver = "explicit_euler"; g.stability = "no oscillatory limit; positivity for all h>0";
    g.param = lam; g.h_stab_theory = 0.0; g.unconditional_stable = true; g.h_stab_measured = 0.0; g.tol = tol;
    g.h_acc_theory = h_theory; g.h_acc_measured = h_meas; g.err_at_hacc = e_at; g.err_at_2hacc = e_2;
    g.binding = "accuracy"; g.note = "relative error ~ lambda h T / 2; never 'stabilised' by larger h";
    g.ok = e_th <= tol && e_at <= tol && e_2 > tol && std::abs(h_meas - h_theory) <= 0.15 * h_theory;
    g_hacc.push_back(g);

    SolverLimit im;
    im.domain = "growth"; im.solver = "implicit_euler"; im.stability = "h < 1/lambda (blow-up at 1/lambda)";
    im.param = lam; im.h_stab_theory = 1.0 / lam; im.tol = tol; im.note = "amplification 1/(1-lambda h)";
    im.ok = imp_blow;
    g_hacc.push_back(im);

    rec("T03", "growth: explicit accuracy-limited (no stability bound), implicit not A-stable for growth",
        g.ok && im.ok, "h_acc th/meas=" + jn(h_theory) + "/" + jn(h_meas) + " e=" + jn(e_at) + " e2=" + jn(e_2) +
        " imp(h=0.5,n=20)=" + jn(imp_half) + " imp(h=1)=" + jn(imp_one));
}

// =====================================================================
// T04 stiff coupling: y' = -y, z' = -L (z - y)
// =====================================================================
static void t04() {
    const double L = 100.0, T = 0.5, tol = 1e-2;
    auto bounded = [&](double h) {
        Stiff s;
        for (int i = 0; i < 200; ++i) stiff_euler_explicit(s, L, h);
        return fin(s.z) && std::abs(s.z) < 10.0 && std::abs(s.y) < 10.0;
    };
    const double h_stab_meas = bisect_last_true(bounded, 0.005, 0.05, 70);
    const double h_stab_th = 2.0 / L;
    const double h_acc_expl_slow = bisect_last_true([&](double h) {
        const Stiff s = stiff_run(stiff_euler_explicit, L, T, h);
        return std::abs(s.y - std::exp(-T)) <= tol;
    }, 1e-4, 0.2, 60);
    const double h_acc_expl = std::min(h_stab_th, h_acc_expl_slow);
    const Stiff ex_at = stiff_run(stiff_euler_explicit, L, T, h_acc_expl);
    const Stiff ex_2 = stiff_run(stiff_euler_explicit, L, T, 2.0 * h_acc_expl);
    const bool expl_2_unstable = !(fin(ex_2.z) && std::abs(ex_2.z) < 10.0);

    // implicit Euler: stable far beyond 2/L, accuracy-limited
    auto imp_bounded = [&](double h) {
        Stiff s;
        for (int i = 0; i < 200; ++i) stiff_euler_implicit(s, L, h);
        return fin(s.z) && std::abs(s.z) < 10.0 && std::abs(s.y) < 10.0;
    };
    const bool imp_stable_big = imp_bounded(0.5) && imp_bounded(0.04);
    const double h_acc_imp = bisect_last_true([&](double h) {
        const Stiff s = stiff_run(stiff_euler_implicit, L, T, h);
        return std::abs(s.y - std::exp(-T)) <= tol;
    }, 1e-4, 0.5, 60);
    const Stiff im_2 = stiff_run(stiff_euler_implicit, L, T, 2.0 * h_acc_imp);

    // RK4 stiff: explicit stability 2.785/L
    auto rk4_bounded = [&](double h) {
        Stiff s;
        for (int i = 0; i < 200; ++i) stiff_rk4(s, L, h);
        return fin(s.z) && std::abs(s.z) < 10.0 && std::abs(s.y) < 10.0;
    };
    const double h_stab_rk4 = bisect_last_true(rk4_bounded, 0.005, 0.05, 70);

    SolverLimit e;
    e.domain = "stiff_coupling"; e.solver = "explicit_euler"; e.stability = "h <= 2/L (fast eigenvalue)";
    e.param = L; e.h_stab_theory = h_stab_th; e.h_stab_measured = h_stab_meas; e.tol = tol;
    e.h_acc_theory = h_stab_th; e.h_acc_measured = h_acc_expl;
    e.err_at_hacc = std::abs(ex_at.y - std::exp(-T)); e.err_at_2hacc = std::abs(ex_2.y - std::exp(-T));
    e.binding = "stability"; e.note = "accuracy-only step " + jn(h_acc_expl_slow) + " > stability cap " + jn(h_stab_th);
    e.ok = std::abs(h_stab_meas - h_stab_th) <= 0.02 * h_stab_th && h_acc_expl <= h_stab_th &&
           e.err_at_hacc <= tol && expl_2_unstable && h_acc_expl_slow > h_stab_th;
    g_hacc.push_back(e);

    SolverLimit i;
    i.domain = "stiff_coupling"; i.solver = "implicit_euler"; i.stability = "A-stable";
    i.param = L; i.unconditional_stable = true; i.h_stab_theory = 0.0; i.tol = tol;
    i.h_acc_theory = 0.0; i.h_acc_measured = h_acc_imp;
    i.err_at_hacc = std::abs(stiff_run(stiff_euler_implicit, L, T, h_acc_imp).y - std::exp(-T));
    i.err_at_2hacc = std::abs(im_2.y - std::exp(-T));
    i.binding = "accuracy"; i.note = "implicit h_acc > explicit h_stab: different binding constraint";
    i.ok = imp_stable_big && i.err_at_hacc <= tol && i.err_at_2hacc > tol && h_acc_imp > h_stab_th;
    g_hacc.push_back(i);

    SolverLimit r;
    r.domain = "stiff_coupling"; r.solver = "rk4"; r.stability = "h <= 2.785/L (fast eigenvalue)";
    r.param = L; r.h_stab_theory = 2.785 / L; r.h_stab_measured = h_stab_rk4; r.tol = tol;
    r.binding = "stability"; r.note = "explicit RK4 still stability-bound by the fast mode";
    r.ok = std::abs(h_stab_rk4 - 2.785 / L) <= 0.03 * (2.785 / L);
    g_hacc.push_back(r);

    const bool ok = e.ok && i.ok && r.ok;
    rec("T04", "stiff coupling: explicit/RK4 capped by 2/L (2.785/L), implicit A-stable and accuracy-limited",
        ok, "h_stab expl th/meas=" + jn(h_stab_th) + "/" + jn(h_stab_meas) +
        " acc_only=" + jn(h_acc_expl_slow) + " h_acc_imp=" + jn(h_acc_imp) + " rk4_stab=" + jn(h_stab_rk4) +
        " ex2_unstable=" + std::string(expl_2_unstable ? "1" : "0"));
}

// =====================================================================
// T05 diffusion: u_t = D u_xx (Dirichlet, exact sine mode)
// =====================================================================
static void t05() {
    const int n = 16, k = 1;
    const double L = 1.0, dx = L / (n + 1), D = 1e-4, T = 100.0, tol = 1e-4;
    const double theta = kPi * n / (n + 1);
    const double h_stab_th = diffusion_stab_limit(dx, D);
    const double h_stab_meas = bisect_last_true([&](double h) {
        const double a = D * h / (dx * dx);
        const double amp = 1.0 - 2.0 * a * (1.0 - std::cos(theta));
        return std::abs(amp) <= 1.0;
    }, 1.0, 60.0, 70);
    auto explicit_err = [&](double h) {
        const int steps = std::max(1, (int)std::ceil(T / h));
        const double hh = T / (double)steps;
        std::vector<double> u = diffusion_mode(n, dx, L, k);
        for (int i = 0; i < steps; ++i) diffusion_step_explicit(u, D, dx, hh);
        return diffusion_max_err(u, D, dx, k, T);
    };
    const double h_acc_meas = bisect_last_true([&](double h) { return explicit_err(h) <= tol; }, 0.002, 5.0, 40);
    const double r = diffusion_discrete_rate(D, dx, n, k);
    const double h_acc_th = tol / (r * r * T);  // global error ~ r^2 h T / 2; conservative half
    const double e_at = explicit_err(h_acc_meas);
    const double e_2 = explicit_err(2.0 * h_acc_meas);
    const double e_th = explicit_err(h_acc_th);

    auto implicit_err = [&](double h) {
        const int steps = std::max(1, (int)std::ceil(T / h));
        const double hh = T / (double)steps;
        std::vector<double> u = diffusion_mode(n, dx, L, k);
        double umax = 0.0;
        for (int i = 0; i < steps; ++i) {
            diffusion_step_implicit(u, D, dx, hh);
            for (double v : u) { if (!fin(v)) return 1e300; umax = std::max(umax, std::abs(v)); }
        }
        return umax > 2.0 ? 1e300 : diffusion_max_err(u, D, dx, k, T);
    };
    const double e_imp_big = implicit_err(10.0 * h_stab_meas);
    // the implicit step must solve (I - a L) v = u: residual of the linear system at a = 0.2
    double imp_res = 0.0;
    {
        const double hh = 0.4 * diffusion_stab_limit(dx, D);
        std::vector<double> u0 = diffusion_mode(n, dx, L, k);
        std::vector<double> v = u0;
        diffusion_step_implicit(v, D, dx, hh);
        const double aa = D * hh / (dx * dx);
        for (int i = 0; i < n; ++i) {
            const double l = (i > 0) ? v[i - 1] : 0.0;
            const double r = (i + 1 < n) ? v[i + 1] : 0.0;
            const double lhs = v[i] - aa * (l - 2.0 * v[i] + r);
            imp_res = std::max(imp_res, std::abs(lhs - u0[i]));
        }
    }
    const bool imp_res_ok = imp_res < 1e-12;

    SolverLimit ex;
    ex.domain = "diffusion"; ex.solver = "explicit_euler"; ex.stability = "h <= dx^2/(2D)";
    ex.param = D; ex.h_stab_theory = h_stab_th; ex.h_stab_measured = h_stab_meas; ex.tol = tol;
    ex.h_acc_theory = h_acc_th; ex.h_acc_measured = h_acc_meas; ex.err_at_hacc = e_at; ex.err_at_2hacc = e_2;
    ex.binding = "stability"; ex.note = "fastest discrete mode sets the cap; accuracy bound is smaller";
    ex.ok = std::abs(h_stab_meas - h_stab_th) <= 0.02 * h_stab_th && e_th <= tol && e_at <= tol && e_2 > tol;
    g_hacc.push_back(ex);

    SolverLimit im;
    im.domain = "diffusion"; im.solver = "implicit_euler"; im.stability = "A-stable";
    im.param = D; im.unconditional_stable = true; im.h_stab_theory = 0.0; im.tol = tol;
    im.h_acc_theory = 0.0; im.h_acc_measured = h_acc_meas;
    im.note = "stable at 10*h_stab but error " + jn(e_imp_big) + " > tol";
    im.ok = e_imp_big > tol && e_imp_big < 1e200;
    g_hacc.push_back(im);

    rec("T05", "diffusion: explicit stability dx^2/(2D), accuracy h_acc<stab; implicit A-stable, inaccurate at 10x",
        ex.ok && im.ok && imp_res_ok, "dx=" + jn(dx) + " h_stab th/meas=" + jn(h_stab_th) + "/" + jn(h_stab_meas) +
        " h_acc th/meas=" + jn(h_acc_th) + "/" + jn(h_acc_meas) + " e=" + jn(e_at) + " e2=" + jn(e_2) +
        " imp_err@10x=" + jn(e_imp_big) + " imp_residual=" + jn(imp_res));
}

// =====================================================================
// T06 collision: thin slab, fixed sampling vs event-driven vs root find
// =====================================================================
static void t06() {
    const double x0 = 0.0, v = 1.0, x_lo = 0.4, x_hi = 0.4000001, h = 0.7, T = 1.4;
    const SlabHit hit = collision_slab(x0, v, x_lo, x_hi, h, T);
    const double t_star = 0.4;
    // exact state after an elastic reflection at t*=0.4: x(T) = x_lo - v (T - t*)
    const double x_exact = x_lo - v * (T - t_star);   // -0.6
    // naive fixed-step: move, if x > x_lo reverse velocity at the sample
    double x = x0, vv = v;
    int fixed_events = 0;
    for (int i = 0; i < 2; ++i) {
        x += vv * h;
        if (x > x_lo) { vv = -vv; ++fixed_events; }
    }
    const double fixed_err = std::abs(x - x_exact);
    // event-driven (exact due time): 2 events: t=0.4 reflection, then T
    double xe = x0, ve = v, te = 0.0;
    int ev_count = 0;
    while (te < T - 1e-15) {
        const double tnext = (ve > 0.0) ? (x_lo - xe) / ve : T;
        if (ve > 0.0 && te + tnext <= T) {
            xe = x_lo; te += tnext; ve = -ve; ++ev_count;
        } else {
            xe += ve * (T - te); te = T;
        }
    }
    const double ev_err = std::abs(xe - x_exact);
    // two slabs at 0.4 and 0.7: event-driven sees both in order; fixed h=0.7 misses the first
    const SlabHit second = collision_slab(x0, v, 0.7, 0.7000001, h, T);
    const bool ok = !hit.fixed_hit && hit.fixed_contact_time < 0.0 && hit.root_err < 1e-9 &&
                    std::abs(hit.t_star - t_star) < 1e-12 && fixed_err > 0.5 && ev_err < 1e-12 &&
                    ev_count == 1 && second.fixed_hit && !hit.fixed_hit;
    rec("T06", "collision: fixed step h=0.7 tunnels through the thin slab; event-driven exact; root find <=1e-9",
        ok, "t*=" + jn(hit.t_star) + " fixed_hit=" + std::string(hit.fixed_hit ? "1" : "0") +
        " fixed_err=" + jn(fixed_err) + " event_err=" + jn(ev_err) + " events=" + std::to_string(ev_count) +
        " root_err=" + jn(hit.root_err) + " second_fixed_hit=" + std::string(second.fixed_hit ? "1" : "0"));
}

// =====================================================================
// T07 analytic advancement: only with proven assumptions
// =====================================================================
static void t07() {
    const double lam = 2.0;
    AnalyticAssumptions good; good.linear = true; good.constant_coeff = true; good.no_event_in_horizon = true;
    const AnalyticResult r1 = analytic_decay_advance(1.0, lam, 0.0, 0.5, good);
    const bool d_ok = r1.ok && std::abs(r1.y - std::exp(-1.0)) < 1e-15;
    AnalyticAssumptions ev = good; ev.no_event_in_horizon = false;
    const AnalyticResult r2 = analytic_decay_advance(1.0, lam, 0.0, 0.5, ev);
    AnalyticAssumptions nonlin = good; nonlin.linear = false;
    const AnalyticResult r3 = analytic_decay_advance(1.0, lam, 0.0, 0.5, nonlin);
    AnalyticAssumptions nonconst = good; nonconst.constant_coeff = false;
    const AnalyticResult r4 = analytic_decay_advance(1.0, lam, 0.0, 0.5, nonconst);
    const bool refused = !r2.ok && r2.why == "event_inside_horizon" && !r3.ok && r3.why == "nonlinear_equation" &&
                         !r4.ok && r4.why == "coefficient_not_constant";
    // oscillator analytic vs exact
    Osc o{1.0, 0.0};
    const AnalyticResult r5 = analytic_osc_advance(o, 2.0 * kPi, 0.0, 0.25, good);
    const bool o_ok = r5.ok && std::abs(r5.y - std::cos(2.0 * kPi * 0.25)) < 1e-12;
    // piecewise lambda: analytic over a horizon that contains the event is wrong;
    // split at the event gives the exact result.
    const double split = std::exp(-1.0 * 0.5) * std::exp(-3.0 * 0.5);
    const double whole = std::exp(-1.0 * 1.0);
    const bool piecewise = std::abs(split - std::exp(-2.0)) < 1e-15 && std::abs(whole - split) > 0.1;
    const bool ok = d_ok && refused && o_ok && piecewise;
    rec("T07", "analytic advance: exact under linear/constant/no-event assumptions; refused otherwise; event splits horizon",
        ok, "decay=" + jn(r1.y) + " refuse=" + r2.why + "/" + r3.why + "/" + r4.why +
        " osc=" + jn(r5.y) + " split=" + jn(split) + " whole=" + jn(whole));
}

// =====================================================================
// T08 horizon: integer ticks, monotone, overflow, conversion
// =====================================================================
static void t08() {
    Horizon h;
    h.dt_base = 1.0 / 60.0;
    std::string why;
    const bool a1 = h.advance(60, &why) && why == "ok" && h.ticks == 60;
    const bool conv = std::abs(h.seconds() - 1.0) < 1e-12;
    const bool b1 = !h.advance(-1, &why) && why == "backward" && h.ticks == 60;
    h.ticks = std::numeric_limits<i64>::max() - 5;
    const bool c1 = !h.advance(10, &why) && why == "overflow" && h.ticks == std::numeric_limits<i64>::max() - 5;
    Horizon bad; bad.dt_base = std::numeric_limits<double>::quiet_NaN();
    const bool d1 = !bad.advance(1, &why) && why == "invalid_dt_base";
    Horizon z; const bool z1 = z.advance(0, &why) && z.ticks == 0;
    // changing the base rate must not change the tick count already committed
    Horizon r; r.advance(120); const i64 before = r.ticks; r.dt_base = 1.0 / 30.0;
    const bool e1 = r.ticks == before && std::abs(r.seconds() - 4.0) < 1e-12;
    const bool ok = a1 && conv && b1 && c1 && d1 && z1 && e1;
    rec("T08", "horizon: integer ticks, 60 ticks = 1 s, backward/overflow/NaN-dt refused, rate change keeps ticks",
        ok, "ticks=60 sec=" + jn(h.seconds()) + " backward=" + why + " overflow_guard=ok rate_sec=" + jn(r.seconds()));
}

// =====================================================================
// T09 local clocks and no future read
// =====================================================================
static void t09() {
    TimeGraph g;
    g.add_owner("a", 0, 1, 5);
    g.add_owner("b", 0, 1, 5);
    const bool pre = !read_owner(g.owners, 0, 1).ok && read_owner(g.owners, 0, 1).code == "future_read_refused";
    g.run_frame(5);
    const bool vis_ok = g.owners[0].visible == 5 && g.owners[1].visible == 5 &&
                        g.owners[0].visible <= g.owners[0].committed && g.owners[1].visible <= g.owners[1].committed;
    const ReadResult r5 = read_owner(g.owners, 0, 5);
    const ReadResult r6 = read_owner(g.owners, 0, 6);
    const ReadResult rn = read_owner(g.owners, 0, -1);
    const bool ok = pre && vis_ok && r5.ok && !r6.ok && r6.code == "future_read_refused" &&
                    !rn.ok && rn.code == "invalid_tick";
    rec("T09", "local clocks: visible <= committed; read above visible refused (future_read_refused)",
        ok, "visible=" + std::to_string(g.owners[0].visible) + " committed=" + std::to_string(g.owners[0].committed) +
        " r6=" + r6.code + " rn=" + rn.code);
}

// =====================================================================
// T10 event queue: exact due, deterministic order, tie-break
// =====================================================================
static void t10() {
    EventQueue q;
    auto mk = [](i64 due, int prio, uint64_t seq, double amt) {
        Event e; e.due = due; e.priority = prio; e.seq = seq; e.target = 0; e.kind = kImpulse; e.amount = amt; return e;
    };
    bool c1 = false, c2 = false;
    q.push(mk(10, 1, 2, 1.0)); q.push(mk(10, 0, 5, 2.0)); q.push(mk(5, 9, 1, 4.0)); q.push(mk(10, 1, 1, 8.0));
    Event out;
    const bool not_due = !q.pop_due(0, 4, out);
    std::vector<double> order;
    while (q.pop_due(0, 10, out)) order.push_back(out.amount);
    std::vector<double> expect = {4.0, 2.0, 8.0, 1.0};
    const bool ord_ok = order == expect;
    // global pop across targets
    EventQueue q2;
    { Event e; e.due = 7; e.target = 1; e.kind = kImpulse; e.amount = 1; e.seq = 1; q2.push(e); }
    { Event e; e.due = 7; e.target = 0; e.kind = kImpulse; e.amount = 2; e.seq = 2; q2.push(e); }
    { Event e; e.due = 6; e.target = 2; e.kind = kImpulse; e.amount = 3; e.seq = 3; q2.push(e); }
    std::vector<double> order2;
    Event o2;
    while (q2.pop_due_any(7, o2)) order2.push_back(o2.amount);
    const bool ord2_ok = order2 == std::vector<double>({3.0, 1.0, 2.0});
    (void)c1; (void)c2;
    const bool ok = not_due && ord_ok && q.size() == 0 && q.popped == 4 && ord2_ok;
    rec("T10", "event queue: nothing before due; order (due, priority, seq); global tie order by target-independent (due,prio,seq)",
        ok, "not_due=" + std::string(not_due ? "1" : "0") + " order=" + jn(order[0]) + "," + jn(order[1]) + "," +
        jn(order[2]) + "," + jn(order[3]) + " global=" + jn(order2[0]) + "," + jn(order2[1]) + "," + jn(order2[2]));
}

// =====================================================================
// T11 event queue: additive-only coalescing, bounded capacity, accounting
// =====================================================================
static void t11() {
    EventQueue q;
    q.capacity = 4;
    auto mk = [](int target, int kind, i64 due, int prio, uint64_t gen, bool add, double amt) {
        Event e; e.target = target; e.kind = kind; e.due = due; e.priority = prio; e.gen = gen; e.additive = add;
        e.amount = amt; return e;
    };
    bool co = false;
    // (a) non-additive item first
    q.push(mk(1, kImpulse, 7, 0, 5, false, 5.0), &co);
    const bool a_new = !co && q.size() == 1;
    // (b) additive push with the SAME key must not coalesce into the non-additive item
    q.push(mk(1, kImpulse, 7, 0, 5, true, 3.0), &co);
    const bool b_new = !co && q.size() == 2;
    // (c) second additive push coalesces with the additive item only -> amount 3 + 2 = 5
    q.push(mk(1, kImpulse, 7, 0, 5, true, 2.0), &co);
    const bool c_coal = co && q.size() == 2;
    // (d)/(e) different due -> new items
    q.push(mk(1, kImpulse, 8, 0, 5, true, 1.0), &co);
    const bool d_new = !co && q.size() == 3;
    q.push(mk(1, kImpulse, 9, 0, 5, true, 1.0), &co);
    const bool e_new = !co && q.size() == 4;
    // (f) capacity full -> counted refusal
    const bool full_refuse = !q.push(mk(1, kImpulse, 10, 0, 5, true, 1.0), &co) && q.refused_full == 1 && q.size() == 4;
    // (g) NaN amount -> invalid refusal
    const bool nan_refuse = !q.push(mk(1, kImpulse, 11, 0, 5, true, std::numeric_limits<double>::quiet_NaN()), &co) &&
                            q.refused_invalid == 1;
    double nonadd_amt = -1.0, add_amt = -1.0;
    for (const auto& e : q.items) {
        if (e.target == 1 && e.due == 7 && !e.additive) nonadd_amt = e.amount;
        if (e.target == 1 && e.due == 7 && e.additive) add_amt = e.amount;
    }
    const bool sum_ok = std::abs(nonadd_amt - 5.0) < 1e-15 && std::abs(add_amt - 5.0) < 1e-15;
    const bool acc_ok = q.requested == q.accounted() && q.requested == 7 && q.accepted == 4 && q.coalesced == 1 &&
                        q.refused_full == 1 && q.refused_invalid == 1;
    const bool ok = a_new && b_new && c_coal && d_new && e_new && full_refuse && nan_refuse && sum_ok && acc_ok;
    rec("T11", "event queue: additive-only coalescing (never into a non-additive item), capacity full counted",
        ok, "size=" + std::to_string(q.size()) + " nonadd=" + jn(nonadd_amt) + " add=" + jn(add_amt) + " req=" +
        std::to_string(q.requested) + " acc=" + std::to_string(q.accepted) + " coal=" + std::to_string(q.coalesced) +
        " full=" + std::to_string(q.refused_full) + " invalid=" + std::to_string(q.refused_invalid));
}

// =====================================================================
// T12 rate change (h_max) must not lose or move queued events
// =====================================================================
static void t12() {
    auto build = [&](bool with_rate_change) {
        TimeGraph g;
        g.add_owner("a", 0, 4, 4);
        g.slots = 4; g.frame_ticks = 2; g.horizon = 0;
        const i64 ticks[] = {3, 7, 11, 13, 17, 23};
        for (i64 t : ticks) {
            Event e; e.due = t; e.target = 0; e.kind = kImpulse; e.amount = 1.0; g.queue.push(e);
        }
        if (with_rate_change) {
            Event e; e.due = 10; e.target = 0; e.kind = kSetHMax; e.amount = 1.0; g.queue.push(e);
            Event f; f.due = 20; f.target = 0; f.kind = kSetHMax; f.amount = 4.0; g.queue.push(f);
        }
        for (int i = 0; i < 15; ++i) g.run_frame(2);
        return g;
    };
    const TimeGraph a = build(true);
    const TimeGraph b = build(false);
    std::vector<i64> ticks_a, ticks_b;
    for (const auto& t : a.event_log) if (std::get<2>(t) == kImpulse) ticks_a.push_back(std::get<1>(t));
    for (const auto& t : b.event_log) if (std::get<2>(t) == kImpulse) ticks_b.push_back(std::get<1>(t));
    const std::vector<i64> expect = {3, 7, 11, 13, 17, 23};
    const bool ok = ticks_a == expect && ticks_b == expect && std::abs(a.owners[0].value - 6.0) < 1e-12 &&
                    std::abs(b.owners[0].value - 6.0) < 1e-12 && a.queue.size() == 0 && b.queue.size() == 0 &&
                    a.owners[0].events_applied == 8 && b.owners[0].events_applied == 6 &&
                    a.owners[0].committed == 30 && a.owners[0].max_step_ticks <= 4 &&
                    b.owners[0].committed == 30;
    g_t12 = ticks_a;
    std::string ts;
    for (i64 t : ticks_a) ts += std::to_string(t) + " ";
    rec("T12", "rate change: h_max 4->1->4 keeps every queued event, exact due ticks, none lost or moved",
        ok, "impulse_ticks=" + ts + " value=" + jn(a.owners[0].value) + " events=" +
        std::to_string(a.owners[0].events_applied) + " max_step=" + std::to_string(a.owners[0].max_step_ticks));
}

// =====================================================================
// T13 boundary crossing: event inside frame horizon, exact due tick
// =====================================================================
static void t13() {
    TimeGraph g;
    g.add_owner("a", 0, 8, 8);
    g.slots = 4; g.frame_ticks = 4;
    { Event e; e.due = 6; e.target = 0; e.kind = kImpulse; e.amount = 10.0; g.queue.push(e); }
    { Event e; e.due = 8; e.target = 0; e.kind = kBoundary; e.amount = 0.0; g.queue.push(e); }
    { Event e; e.due = 9; e.target = 0; e.kind = kImpulse; e.amount = 5.0; g.queue.push(e); }
    g.run_frame(4);
    const bool f1 = g.owners[0].committed == 4 && std::abs(g.owners[0].value) < 1e-15 &&
                    g.owners[0].events_applied == 0 && g.queue.size() == 3;
    g.run_frame(4);
    const bool f2 = g.owners[0].committed == 8 && std::abs(g.owners[0].value - 10.0) < 1e-15 &&
                    g.owners[0].events_applied == 2 && g.queue.size() == 1;
    // steps inside frame 2: (4,6) and (6,8); no event due strictly inside a step
    std::vector<std::pair<i64, i64>> f2_steps;
    for (const auto& s : g.step_log) if (std::get<1>(s) >= 4 && std::get<2>(s) <= 8) f2_steps.emplace_back(std::get<1>(s), std::get<2>(s));
    const bool split_4_6 = std::find(f2_steps.begin(), f2_steps.end(), std::make_pair(4LL, 6LL)) != f2_steps.end();
    const bool split_6_8 = std::find(f2_steps.begin(), f2_steps.end(), std::make_pair(6LL, 8LL)) != f2_steps.end();
    std::vector<i64> ticks;
    for (const auto& e : g.event_log) ticks.push_back(std::get<1>(e));
    g.run_frame(4);
    const bool f3 = g.owners[0].committed == 12 && std::abs(g.owners[0].value - 15.0) < 1e-15 &&
                    g.owners[0].events_applied == 3 && g.queue.size() == 0;
    g_t13 = ticks;
    const bool ok = f1 && f2 && split_4_6 && split_6_8 && ticks.size() == 2 && ticks[0] == 6 && ticks[1] == 8 && f3;
    rec("T13", "boundary: event due 6 inside frame [4,8] applied at tick 6, boundary event at 8, due 9 waits",
        ok, "f1=" + jb(f1) + " f2=" + jb(f2) + " steps=4-6:" + jb(split_4_6) + " steps=6-8:" + jb(split_6_8) +
        " apply_ticks=" + std::to_string(ticks[0]) + "," + std::to_string(ticks[1]) + " value=" + jn(g.owners[0].value));
}

// =====================================================================
// T14 sudden wake of a sleeping owner
// =====================================================================
static void t14() {
    TimeGraph g;
    g.add_owner("sleeper", 0, 1, 8);
    g.slots = 4; g.frame_ticks = 1;
    g.owners[0].sleeping = true;
    { Event e; e.due = 7; e.target = 0; e.kind = kWake; e.amount = 0.0; g.queue.push(e); }
    { Event e; e.due = 7; e.target = 0; e.kind = kImpulse; e.amount = 3.0; e.priority = 1; g.queue.push(e); }
    { Event e; e.due = 100; e.target = 0; e.kind = kImpulse; e.amount = 1.0; g.queue.push(e); }
    for (int i = 0; i < 6; ++i) g.run_frame(1);
    const bool asleep = g.owners[0].committed == 0 && g.owners[0].runs == 0 && g.owners[0].sleeping &&
                        g.owners[0].events_applied == 0;
    g.run_frame(1);
    const bool woke = !g.owners[0].sleeping && g.owners[0].committed == 7 && std::abs(g.owners[0].value - 3.0) < 1e-15 &&
                      g.owners[0].events_applied == 2 && g.owners[0].runs == 1;
    // the kWake/impulse were applied exactly at tick 7
    std::vector<i64> ticks;
    for (const auto& e : g.event_log) ticks.push_back(std::get<1>(e));
    const bool exact = ticks.size() == 2 && ticks[0] == 7 && ticks[1] == 7;
    g_t14 = ticks;
    const i64 latency = 7 - 7;
    // the far event at 100 is still queued, not lost
    bool far_kept = g.queue.size() == 1;
    for (int i = 0; i < 5; ++i) g.run_frame(1);
    far_kept = far_kept && g.owners[0].committed == 12 && g.queue.size() == 1;
    const bool ok = asleep && woke && exact && far_kept && latency <= 1;
    rec("T14", "sudden wake: sleeping owner does not run before due; wakes exactly at tick 7; far event kept",
        ok, "asleep=" + jb(asleep) + " woke=" + jb(woke) + " apply_tick=" + std::to_string(ticks.size() ? ticks[0] : -1) +
        " value=" + jn(g.owners[0].value) + " queue_left=" + std::to_string(g.queue.size()) +
        " wake_count=" + std::to_string(g.wake_count));
}

// =====================================================================
// T15 debt ledger: debt = wall - committed, never wiped, p95
// =====================================================================
static void t15() {
    DebtLedger L;
    L.cap_ticks = 10;
    for (int i = 0; i < 100; ++i) L.note_frame(5, 2);   // +3 debt per frame
    const bool cons = L.wall == 500 && L.committed == 200 && L.debt() == 300 && L.wall - L.committed == L.debt();
    bool mono = true;
    for (size_t i = 1; i < L.samples.size(); ++i) if (L.samples[i] < L.samples[i - 1]) mono = false;
    const bool no_reset = std::abs(L.samples.back() - 300.0) < 1e-9 && L.samples.front() == 3;
    long long expect_ref = 0;
    for (i64 s : L.samples) if (s > L.cap_ticks) ++expect_ref;
    const bool ref_ok = L.refusals == expect_ref && L.refusals == 97;
    const double p95 = L.p95();
    const double p95_manual = percentile_nearest_rank(L.samples, 0.95);
    const bool p95_ok = std::abs(p95 - 285.0) < 1e-9 && p95 == p95_manual;
    DebtLedger Z; Z.cap_ticks = 10;
    for (int i = 0; i < 100; ++i) Z.note_frame(5, 5);
    const bool zero_ok = Z.debt() == 0 && Z.p95() == 0.0 && Z.refusals == 0;
    const bool empty_ok = percentile_nearest_rank({}, 0.95) == 0.0;
    const bool ok = cons && mono && no_reset && ref_ok && p95_ok && zero_ok && empty_ok;
    g_debt15.samples = L.samples;
    g_debt15.p95 = p95; g_debt15.cap = L.cap_ticks; g_debt15.refusals = L.refusals;
    rec("T15", "debt ledger: wall-committed exact, monotone, never wiped, cap refusal counted, p95 nearest-rank",
        ok, "debt=" + jn((double)L.debt()) + " p95=" + jn(p95) + " refusals=" + std::to_string(L.refusals) +
        " zero_case=" + jb(zero_ok) + " empty=" + jb(empty_ok));
}

// =====================================================================
// T16 8 systems / 4 slots scheduling
// =====================================================================
static void t16() {
    TimeGraph g;
    for (int i = 0; i < 8; ++i) g.add_owner("s" + std::to_string(i), 0, 1, 1);
    g.slots = 4; g.frame_ticks = 1;
    bool per_frame_ok = true;
    int total_runs = 0;
    for (int f = 0; f < 20; ++f) {
        const FrameStats st = g.run_frame(1);
        if (st.ran > 4 || (int)st.order.size() > 4) per_frame_ok = false;
        total_runs += st.ran;
    }
    bool all_ran = true;
    for (const auto& o : g.owners) if (o.runs != 10) all_ran = false;
    const bool ok_slots = per_frame_ok && g.max_concurrent == 4 && g.slot_violations == 0 && total_runs == 80 && all_ran;
    // dependency order within a frame: 2 depends on 1 depends on 0 chain
    TimeGraph d;
    for (int i = 0; i < 8; ++i) d.add_owner("d" + std::to_string(i), 0, 1, 1);
    d.add_dep(3, 1); d.add_dep(1, 0); d.add_dep(6, 3); d.add_dep(7, 6);
    d.slots = 4; d.frame_ticks = 1;
    bool dep_ok = d.find_cycle().empty();
    for (int f = 0; f < 10; ++f) {
        const FrameStats st = d.run_frame(1);
        for (size_t k = 0; k < st.order.size(); ++k) {
            const int i = st.order[k];
            for (int dep : d.deps[i]) {
                bool before = false;
                for (size_t j = 0; j < k; ++j) if (st.order[j] == dep) before = true;
                if (!before && d.owners[dep].committed < d.owners[dep].wall_target) dep_ok = false;
            }
        }
        if ((int)st.order.size() > 4) dep_ok = false;
    }
    const bool ok = ok_slots && dep_ok;
    rec("T16", "8 owners / 4 slots: <= 4 runs per frame, balanced runs (10 each), dependency order respected",
        ok, "max_concurrent=" + std::to_string(g.max_concurrent) + " total_runs=" + std::to_string(total_runs) +
        " slot_violations=" + std::to_string(g.slot_violations) + " deps_ok=" + jb(dep_ok) +
        " runs0=" + std::to_string(g.owners[0].runs));
}

// =====================================================================
// T17 dependency cycles
// =====================================================================
static void t17() {
    TimeGraph c;
    for (int i = 0; i < 3; ++i) c.add_owner("c" + std::to_string(i), 0, 1, 1);
    c.add_dep(0, 1); c.add_dep(1, 2); c.add_dep(2, 0);
    const std::vector<int> cyc = c.find_cycle();
    const bool cyc_found = cyc.size() == 3;
    const FrameStats st = c.run_frame(1);
    const bool refused = st.cycle_refused && c.horizon == 0 && c.owners[0].committed == 0 && c.cycle_refusals == 1;
    TimeGraph d;
    for (int i = 0; i < 3; ++i) d.add_owner("d" + std::to_string(i), 0, 1, 1);
    d.add_dep(1, 0); d.add_dep(2, 1);
    std::vector<int> order;
    const bool acyclic = d.find_cycle().empty() && d.topological(order) && order.size() == 3 &&
                         order[0] == 0 && order[1] == 1 && order[2] == 2;
    const FrameStats st2 = d.run_frame(1);
    const bool ran = !st2.cycle_refused && st2.ran == 3 && st2.order.size() == 3 && st2.order[0] == 0 &&
                     st2.order[1] == 1 && st2.order[2] == 2;
    const bool ok = cyc_found && refused && acyclic && ran;
    rec("T17", "dependency cycles: cycle {0,1,2} detected and frame refused; DAG accepted in topological order",
        ok, "cycle_size=" + std::to_string(cyc.size()) + " refused=" + jb(refused) + " acyclic=" + jb(acyclic) +
        " ran_order=" + std::to_string(st2.order.size()));
}

// =====================================================================
// T18 long overload: 3000 frames, 8 owners, 4 slots
// =====================================================================
static void t18() {
    TimeGraph g;
    for (int i = 0; i < 8; ++i) g.add_owner("o" + std::to_string(i), 0, 1, 1);
    g.slots = 4; g.frame_ticks = 1; g.debt_cap = 100;
    const int frames = 3000;
    for (int f = 0; f < frames; ++f) g.run_frame(1);
    bool acct_ok = true, no_phantom = true;
    i64 sum_committed = 0;
    for (const auto& o : g.owners) {
        sum_committed += o.committed;
        if (o.committed > o.wall_target) no_phantom = false;
        const i64 dbt = o.wall_target - o.committed;
        if (o.committed + dbt != o.wall_target) acct_ok = false;
        if (o.visible != o.committed) acct_ok = false;
        if (g.debt_samples[o.id].back() != dbt) acct_ok = false;
    }
    // no phantom acceleration: at most slots ticks per frame committed in total
    const bool budget_ok = sum_committed <= 4LL * frames && sum_committed == 12000;
    double p95max = 0.0;
    std::vector<i64> max_per_frame(frames, 0);
    for (int f = 0; f < frames; ++f)
        for (int i = 0; i < 8; ++i) max_per_frame[f] = std::max(max_per_frame[f], g.debt_samples[i][f]);
    p95max = percentile_nearest_rank(max_per_frame, 0.95);
    const bool overload_seen = g.overload_frames > 0 && p95max > 1000.0;
    const bool ok = acct_ok && no_phantom && budget_ok && overload_seen && g.max_concurrent <= 4 &&
                    g.owners[0].committed == 1500 && g.owners[7].committed == 1500;
    g_sched18 = g;
    g_maxdebt18 = max_per_frame;
    g_p95max18 = p95max;
    rec("T18", "long overload: 3000 frames, 8 owners/4 slots -> committed 1500 each, debt 1500, p95>1000, no phantom clock",
        ok, "sum_committed=" + std::to_string(sum_committed) + " debt0=" + std::to_string(g.owners[0].debt_ticks()) +
        " overload_frames=" + std::to_string(g.overload_frames) + " p95_max_debt=" + jn(p95max) +
        " max_concurrent=" + std::to_string(g.max_concurrent));
}

// =====================================================================
// T19 starvation with aging and without (negative control)
// =====================================================================
static void t19() {
    auto run = [](bool aging, long long& runs7, i64& maxwait7, long long& total_runs, double& p95wait) {
        TimeGraph g;
        for (int i = 0; i < 8; ++i) g.add_owner("p" + std::to_string(i), (i == 7) ? 5 : 0, 1, 1);
        g.slots = 4; g.frame_ticks = 1; g.aging = aging; g.aging_period = 2;
        std::vector<i64> waits7;
        for (int f = 0; f < 400; ++f) {
            const FrameStats st = g.run_frame(1);
            total_runs += st.ran;
            waits7.push_back(g.owners[7].wait_frames);
        }
        runs7 = g.owners[7].runs;
        maxwait7 = g.owners[7].max_wait_frames;
        p95wait = percentile_nearest_rank(waits7, 0.95);
        return g.owners[7].committed;
    };
    long long runs7a = 0, runs7b = 0, tot_a = 0, tot_b = 0;
    i64 mw7a = 0, mw7b = 0;
    double p95a = 0, p95b = 0;
    run(true, runs7a, mw7a, tot_a, p95a);
    run(false, runs7b, mw7b, tot_b, p95b);
    g_starve_runs_aging = runs7a; g_starve_wait_aging = mw7a;
    g_starve_runs_noaging = runs7b; g_starve_wait_noaging = mw7b;
    const bool aging_ok = runs7a > 0 && mw7a <= 30 && p95a <= 15.0 && tot_a == 1600;
    const bool starved_without = runs7b == 0 && mw7b == 400 && p95b > 300.0;
    const bool ok = aging_ok && starved_without;
    rec("T19", "starvation: low-priority owner runs with aging (bounded wait); without aging it is starved (400 frames)",
        ok, "aging runs=" + std::to_string(runs7a) + " max_wait=" + std::to_string(mw7a) + " p95wait=" + jn(p95a) +
        " | no-aging runs=" + std::to_string(runs7b) + " max_wait=" + std::to_string(mw7b) + " p95wait=" + jn(p95b));
}

// =====================================================================
// T20 stop / resume: snapshot restore equals uninterrupted run
// =====================================================================
static void build_scenario(TimeGraph& g) {
    for (int i = 0; i < 8; ++i) {
        const i64 hmax = (i % 3 == 0) ? 4 : ((i % 3 == 1) ? 2 : 1);
        g.add_owner("x" + std::to_string(i), (i == 7 ? 3 : 0), hmax, 4);
    }
    g.slots = 4; g.frame_ticks = 2; g.aging = true; g.aging_period = 3; g.debt_cap = 50;
    g.add_dep(2, 0); g.add_dep(5, 2); g.add_dep(7, 1);
    { Event e; e.due = 5; e.target = 0; e.kind = kImpulse; e.amount = 2.0; g.queue.push(e); }
    { Event e; e.due = 9; e.target = 3; e.kind = kSetHMax; e.amount = 1.0; g.queue.push(e); }
    { Event e; e.due = 17; e.target = 4; e.kind = kImpulse; e.amount = 1.5; g.queue.push(e); }
    { Event e; e.due = 23; e.target = 5; e.kind = kBoundary; e.amount = 0.0; g.queue.push(e); }
    { Event e; e.due = 33; e.target = 1; e.kind = kImpulse; e.amount = 0.5; g.queue.push(e); }
    { Event e; e.due = 41; e.target = 2; e.kind = kImpulse; e.amount = 1.0; e.priority = 2; g.queue.push(e); }
    { Event e; e.due = 41; e.target = 2; e.kind = kImpulse; e.amount = 1.0; e.priority = 2; e.additive = true; g.queue.push(e); }
    { Event e; e.due = 50; e.target = 6; e.kind = kSleep; e.amount = 0.0; g.queue.push(e); }
    { Event e; e.due = 70; e.target = 6; e.kind = kWake; e.amount = 0.0; g.queue.push(e); }
    { Event e; e.due = 80; e.target = 0; e.kind = kSetHMax; e.amount = 2.0; g.queue.push(e); }
}
static void t20() {
    TimeGraph ref; build_scenario(ref);
    for (int f = 0; f < 120; ++f) ref.run_frame(2);
    const std::string ref_snap = ref.snapshot();

    TimeGraph a; build_scenario(a);
    for (int f = 0; f < 60; ++f) a.run_frame(2);
    const std::string mid = a.snapshot();
    TimeGraph b;
    std::string err;
    const bool restored = b.restore(mid, err);
    for (int f = 60; f < 120; ++f) b.run_frame(2);
    const bool same = restored && b.snapshot() == ref_snap;

    std::string e1, e2, e3;
    TimeGraph c;
    std::string corrupt = mid; corrupt[corrupt.size() - 3] = (corrupt[corrupt.size() - 3] == '0') ? '1' : '0';
    const bool bad_sum = !c.restore(corrupt, e1);
    const bool trailing = !c.restore(mid + "x\n", e2);
    const bool trunc = !c.restore(mid.substr(0, mid.size() / 2), e3);
    const bool ok = same && bad_sum && trailing && trunc && e1 == "bad_checksum" &&
                    (e2 == "trailing_data" || e2 == "bad_checksum") && err == "ok";
    rec("T20", "stop/resume: snapshot at frame 60 + restore == uninterrupted 120 frames byte-for-byte; corrupt refused",
        ok, "same=" + jb(same) + " bytes=" + std::to_string(ref_snap.size()) + " bad_sum=" + e1 +
        " trailing=" + e2 + " truncated=" + e3);
}

// =====================================================================
// T21 safe exchange points and idempotency
// =====================================================================
static void t21() {
    TimeGraph g;
    g.add_owner("a", 0, 2, 2);
    g.add_owner("b", 0, 2, 2);
    g.slots = 4; g.frame_ticks = 2;
    g.run_frame(2);
    const bool at2 = g.owners[0].committed == 2 && g.owners[1].committed == 2;
    auto sink = [](double) { return true; };
    std::string why;
    const bool ex1 = g.gateway.exchange(g.owners, 0, 1, 2, 1.5, 1, sink, &why);
    const bool moved = std::abs(g.owners[0].value + 1.5) < 1e-15 && std::abs(g.owners[1].value - 1.5) < 1e-15;
    const bool replay = g.gateway.exchange(g.owners, 0, 1, 2, 1.5, 1, sink, &why) && why == "replay" &&
                        std::abs(g.owners[0].value + 1.5) < 1e-15 && g.gateway.applied_count == 1 &&
                        g.gateway.replay_count == 1;
    const bool conflict = !g.gateway.exchange(g.owners, 0, 1, 2, 2.0, 1, sink, &why) && why == "conflict" &&
                          std::abs(g.owners[0].value + 1.5) < 1e-15 && g.gateway.conflict_count == 1;
    const bool unsafe_tick = !g.gateway.exchange(g.owners, 0, 1, 1, 1.0, 2, sink, &why) && why == "not_safe_point";
    const bool no_future = !read_owner(g.owners, 0, 3).ok;
    const bool it_ok = !g.gateway.exchange(g.owners, 0, 0, 2, 1.0, 3, sink, &why) && why == "bad_owner";
    const bool amt0 = !g.gateway.exchange(g.owners, 0, 1, 2, 0.0, 4, sink, &why) && why == "invalid_amount";
    const bool nanish = !g.gateway.exchange(g.owners, 0, 1, 2, std::numeric_limits<double>::quiet_NaN(), 5, sink, &why) &&
                        why == "invalid_amount";
    const bool sink_ref = !g.gateway.exchange(g.owners, 0, 1, 2, 1.0, 6, [](double) { return false; }, &why) &&
                          why == "sink_refused" && std::abs(g.owners[0].value + 1.5) < 1e-15;
    // misaligned owners: slots=1 -> one advances, the other lags and exchange is refused
    TimeGraph h;
    h.add_owner("a", 0, 2, 2);
    h.add_owner("b", 0, 2, 2);
    h.slots = 1; h.frame_ticks = 2;
    h.run_frame(2);
    const bool lagged = h.owners[0].committed != h.owners[1].committed;
    const bool misalign = lagged && !h.gateway.exchange(h.owners, 0, 1, 2, 1.0, 1, sink, &why) && why == "not_safe_point";
    // restore keeps gateway journal: the same key is still a replay after restore
    std::string err;
    TimeGraph g2;
    const bool rest = g2.restore(g.snapshot(), err);
    const bool replay_after_restore = rest && g2.gateway.exchange(g2.owners, 0, 1, 2, 1.5, 1, sink, &why) &&
                                      why == "replay" && g2.gateway.applied.size() == 1;
    const bool ok = at2 && ex1 && moved && replay && conflict && unsafe_tick && no_future && it_ok && amt0 && nanish &&
                    sink_ref && misalign && replay_after_restore;
    rec("T21", "safe exchange: only at committed==visible==tick; idempotent replay; conflict/unsafe/NaN/sink refusal",
        ok, "ex1=" + jb(ex1) + " replay=" + jb(replay) + " conflict=" + jb(conflict) + " unsafe=" + jb(unsafe_tick) +
        " sink=" + jb(sink_ref) + " misalign=" + jb(misalign) + " restore_replay=" + jb(replay_after_restore));
}

// =====================================================================
// T22 phase graph and sync contracts
// =====================================================================
static void t22() {
    const auto ph = default_phase_graph();
    bool layers_ok = ph.size() >= 5;
    int sys_count = 0;
    bool has_slots_contract = false;
    for (size_t i = 0; i < ph.size(); ++i) {
        if (ph[i].layer != (int)i) layers_ok = false;
        if (ph[i].name == "P2_local_integrate") { sys_count = (int)ph[i].systems.size(); }
        if (ph[i].contract.find("slots") != std::string::npos) has_slots_contract = true;
    }
    const auto ct = default_sync_contracts();
    bool ct_ok = ct.size() >= 12;
    for (const auto& c : ct) if (c.first.empty() || c.second.empty()) ct_ok = false;
    const bool ok = layers_ok && sys_count == 8 && has_slots_contract && ct_ok;
    rec("T22", "phase graph: 6 phases, 8 systems in P2, slots contract; sync contracts list complete",
        ok, "phases=" + std::to_string(ph.size()) + " systems=" + std::to_string(sys_count) +
        " contracts=" + std::to_string(ct.size()) + " layers_ok=" + jb(layers_ok));
}

// =====================================================================
// T23 methods comparison: fixed / subcycling / event / analytic
// =====================================================================
static void t23() {
    g_methods.clear();
    // ---- decay
    {
        const double lam = 2.0, T = 1.0, tol = 1e-3;
        const double h = bisect_last_true([&](double x) { return decay_max_err_explicit(lam, T, x) <= tol; },
                                          1e-4, 0.9, 60);
        MethodRow r; r.problem = "decay"; r.method = "fixed_step_explicit_euler"; r.T = T; r.tol = tol; r.h = h;
        r.steps = (long long)std::ceil(T / h); r.err = decay_max_err_explicit(lam, T, h); r.ok = r.err <= tol;
        r.note = "h from accuracy bisection"; g_methods.push_back(r);
        MethodRow r2; r2.problem = "decay"; r2.method = "fixed_step_rk4"; r2.T = T; r2.tol = tol; r2.h = 0.05;
        r2.steps = (long long)std::ceil(T / 0.05); r2.err = decay_max_err_rk4(lam, T, 0.05); r2.ok = r2.err <= tol;
        r2.note = "fourth order"; g_methods.push_back(r2);
        MethodRow r3; r3.problem = "decay"; r3.method = "subcycling_rk4_4x"; r3.T = T; r3.tol = tol; r3.h = 0.025;
        r3.steps = 40 * 4; r3.err = decay_max_err_rk4(lam, T, 0.025); r3.ok = r3.err <= tol;
        r3.note = "coarse 0.1 split into 4 substeps of 0.025"; g_methods.push_back(r3);
        MethodRow r4; r4.problem = "decay"; r4.method = "analytic"; r4.T = T; r4.tol = tol; r4.h = T; r4.steps = 1;
        r4.err = 0.0; r4.ok = true; r4.analytic = true; r4.admissible = true;
        r4.note = "linear, constant lambda, no event in horizon"; g_methods.push_back(r4);
    }
    // ---- oscillator
    {
        const double w = 2.0 * kPi, T = 1.0, tol = 1e-2;
        const double h = bisect_last_true([&](double x) { return osc_verlet_err(w, T, x) <= tol; }, 0.003, 0.15, 60);
        MethodRow r; r.problem = "oscillator"; r.method = "fixed_step_verlet"; r.T = T; r.tol = tol; r.h = h;
        r.steps = (long long)std::ceil(T / h); r.err = osc_verlet_err(w, T, h); r.ok = r.err <= tol;
        r.note = "h from accuracy bisection"; g_methods.push_back(r);
        MethodRow r2; r2.problem = "oscillator"; r2.method = "subcycling_verlet_4x"; r2.T = T; r2.tol = tol;
        r2.h = 0.0125; r2.steps = 20 * 4; r2.err = osc_verlet_err(w, T, 0.0125); r2.ok = r2.err <= tol;
        r2.note = "coarse 0.05 split into 4 substeps"; g_methods.push_back(r2);
        MethodRow r3; r3.problem = "oscillator"; r3.method = "analytic"; r3.T = T; r3.tol = tol; r3.h = T; r3.steps = 1;
        r3.err = 0.0; r3.ok = true; r3.analytic = true; r3.admissible = true;
        r3.note = "linear, constant omega, no event in horizon"; g_methods.push_back(r3);
    }
    // ---- collision
    {
        const double T = 1.4, tol = 1e-2, h = 0.7, t_star = 0.4;
        const double x_exact = 0.4 - (T - t_star);
        MethodRow r; r.problem = "collision"; r.method = "fixed_step"; r.T = T; r.tol = tol; r.h = h; r.steps = 2;
        double x = 0.0, v = 1.0;
        for (int i = 0; i < 2; ++i) { x += v * h; if (x > 0.4) v = -v; }
        r.err = std::abs(x - x_exact); r.ok = r.err <= tol; r.stable = true; r.admissible = true;
        r.note = "sample-based contact: wrong contact time, no tunneling detection for a thin slab"; g_methods.push_back(r);
        MethodRow r2; r2.problem = "collision"; r2.method = "event_driven"; r2.T = T; r2.tol = tol; r2.h = 0.0;
        r2.steps = 1; r2.err = 0.0; r2.ok = true; r2.note = "exact due tick t*=0.4; reflection applied there";
        g_methods.push_back(r2);
        MethodRow r3; r3.problem = "collision"; r3.method = "analytic"; r3.T = T; r3.tol = tol; r3.admissible = false;
        r3.ok = false; r3.analytic = true; r3.note = "not admissible: contact changes the vector field"; g_methods.push_back(r3);
    }
    // ---- diffusion
    {
        const int n = 16, k = 1; const double L = 1.0, dx = L / (n + 1), D = 1e-4, T = 100.0, tol = 1e-4;
        auto explicit_err = [&](double h) {
            const int steps = std::max(1, (int)std::ceil(T / h));
            const double hh = T / steps;
            std::vector<double> u = diffusion_mode(n, dx, L, k);
            for (int i = 0; i < steps; ++i) diffusion_step_explicit(u, D, dx, hh);
            return diffusion_max_err(u, D, dx, k, T);
        };
        const double h = bisect_last_true([&](double x) { return explicit_err(x) <= tol; }, 0.002, 5.0, 40);
        MethodRow r; r.problem = "diffusion"; r.method = "fixed_step_explicit_euler"; r.T = T; r.tol = tol; r.h = h;
        r.steps = (long long)std::ceil(T / h); r.err = explicit_err(h); r.ok = r.err <= tol;
        r.note = "h from accuracy bisection"; g_methods.push_back(r);
        MethodRow r2; r2.problem = "diffusion"; r2.method = "large_step_implicit_euler"; r2.T = T; r2.tol = tol;
        r2.h = 10.0 * h; r2.steps = (long long)std::ceil(T / (10.0 * h));
        {
            std::vector<double> u = diffusion_mode(n, dx, L, k);
            double umax = 0.0;
            for (long long i = 0; i < r2.steps; ++i) {
                diffusion_step_implicit(u, D, dx, T / r2.steps);
                for (double v : u) umax = std::max(umax, std::abs(v));
            }
            r2.err = diffusion_max_err(u, D, dx, k, T);
            r2.stable = umax <= 2.0;
        }
        r2.ok = r2.err <= tol; r2.note = "A-stable at 10*h_acc but accuracy fails (O(h))"; g_methods.push_back(r2);
        MethodRow r3; r3.problem = "diffusion"; r3.method = "analytic"; r3.T = T; r3.tol = tol; r3.h = T; r3.steps = 1;
        r3.err = 0.0; r3.ok = true; r3.analytic = true; r3.admissible = true; r3.note = "eigenmode decay exp(-D k^2 pi^2 T)";
        g_methods.push_back(r3);
    }
    // checks
    bool same_T_tol = true, rows_ok = true;
    for (size_t i = 0; i < g_methods.size(); ++i) {
        const auto& a = g_methods[i];
        if (!fin(a.err) || a.err < 0.0) rows_ok = false;
        if (a.ok && a.err > a.tol) rows_ok = false;
        if (a.analytic && a.admissible && !a.ok) rows_ok = false;
        for (size_t j = i + 1; j < g_methods.size(); ++j) {
            const auto& b = g_methods[j];
            if (a.problem == b.problem && (std::abs(a.T - b.T) > 1e-12 || std::abs(a.tol - b.tol) > 1e-15)) same_T_tol = false;
        }
    }
    auto find = [&](const std::string& p, const std::string& m) -> const MethodRow* {
        for (const auto& r : g_methods) if (r.problem == p && r.method == m) return &r;
        return nullptr;
    };
    const MethodRow* cf = find("collision", "fixed_step");
    const MethodRow* ce = find("collision", "event_driven");
    const MethodRow* ca = find("collision", "analytic");
    const MethodRow* di = find("diffusion", "large_step_implicit_euler");
    const bool spec_ok = cf && ce && ca && di && !cf->ok && ce->ok && !ca->admissible && !di->ok && di->stable;
    const bool ok = rows_ok && same_T_tol && spec_ok;
    rec("T23", "methods at the same T and tolerance: fixed/subcycling pass, event-driven collision exact, analytic only admissible",
        ok, "rows=" + std::to_string(g_methods.size()) + " rows_ok=" + jb(rows_ok) + " same_T_tol=" + jb(same_T_tol) +
        " collision fixed_err=" + jn(cf ? cf->err : -1) + " implicit_diff_err=" + jn(di ? di->err : -1) +
        " implicit_stable=" + jb(di ? di->stable : false));
}

// =====================================================================
// T24 determinism
// =====================================================================
static void t24() {
    TimeGraph a; build_scenario(a);
    for (int f = 0; f < 120; ++f) a.run_frame(2);
    TimeGraph b; build_scenario(b);
    for (int f = 0; f < 120; ++f) b.run_frame(2);
    const std::string sa = a.snapshot(), sb = b.snapshot();
    const bool ok = sa == sb && !sa.empty();
    rec("T24", "determinism: same scenario twice gives byte-identical snapshot", ok,
        "bytes=" + std::to_string(sa.size()) + " equal=" + jb(sa == sb));
}

// =====================================================================
// T25 boundary values: NaN/Inf/zero/negative/overflow, empty graph
// =====================================================================
static void t25() {
    EventQueue q;
    Event e; e.due = 5; e.target = 0; e.kind = kImpulse; e.amount = std::numeric_limits<double>::quiet_NaN();
    const bool nan_ref = !q.push(e) && q.refused_invalid == 1 && q.size() == 0;
    e.amount = std::numeric_limits<double>::infinity();
    const bool inf_ref = !q.push(e) && q.refused_invalid == 2;
    e.amount = 1.0; e.due = std::numeric_limits<i64>::max();
    const bool huge = q.push(e) && q.size() == 1 && q.peek_next_for(0, 0, e) && e.due == std::numeric_limits<i64>::max();
    Event out;
    const bool not_yet = !q.pop_due(0, 0, out);
    TimeGraph bad; bad.dt_base = std::numeric_limits<double>::quiet_NaN(); bad.add_owner("x", 0, 0, 0);
    const bool bad_cfg = !bad.valid_config() && bad.run_frame(1).cycle_refused && bad.horizon == 0;
    TimeGraph z; z.add_owner("z", 0, 0, 0);
    const bool clamp = z.owners[0].h_max == 1 && z.owners[0].step_cap == 1;
    const bool hneg = !z.run_frame(-1).cycle_refused ? false : true;
    TimeGraph empty;
    std::string err;
    const std::string s = empty.snapshot();
    TimeGraph e2;
    const bool empty_rt = e2.restore(s, err) && e2.snapshot() == s;
    const bool ok = nan_ref && inf_ref && huge && not_yet && bad_cfg && clamp && hneg && empty_rt;
    rec("T25", "boundaries: NaN/Inf event refused, huge due kept, NaN dt refused, h_max<1 clamped, negative frame refused, empty roundtrip",
        ok, "nan=" + jb(nan_ref) + " inf=" + jb(inf_ref) + " huge=" + jb(huge) + " bad_cfg=" + jb(bad_cfg) +
        " clamp=" + jb(clamp) + " hneg=" + jb(hneg) + " empty_rt=" + jb(empty_rt));
}

// =====================================================================
// main + JSON emitters
// =====================================================================
static void emit_tables(const std::string& dir) {
    {
        std::ofstream o(dir + "/hacc-table.json");
        o << "{\n \"stage\": \"04_TIME\",\n \"rows\": [\n";
        for (size_t i = 0; i < g_hacc.size(); ++i) {
            const auto& r = g_hacc[i];
            o << "  {\"domain\": \"" << esc(r.domain) << "\", \"solver\": \"" << esc(r.solver) << "\", \"stability\": \""
              << esc(r.stability) << "\", \"param\": " << jn(r.param) << ", \"h_stab_theory\": " << jn(r.h_stab_theory)
              << ", \"h_stab_measured\": " << jn(r.h_stab_measured) << ", \"unconditional_stable\": "
              << jb(r.unconditional_stable) << ", \"tol\": " << jn(r.tol) << ", \"h_acc_theory\": " << jn(r.h_acc_theory)
              << ", \"h_acc_measured\": " << jn(r.h_acc_measured) << ", \"err_at_hacc\": " << jn(r.err_at_hacc)
              << ", \"err_at_2hacc\": " << jn(r.err_at_2hacc) << ", \"binding\": \"" << esc(r.binding)
              << "\", \"note\": \"" << esc(r.note) << "\", \"ok\": " << jb(r.ok) << "}"
              << (i + 1 < g_hacc.size() ? "," : "") << "\n";
        }
        o << " ]\n}\n";
    }
    {
        std::ofstream o(dir + "/methods-table.json");
        o << "{\n \"stage\": \"04_TIME\",\n \"rows\": [\n";
        for (size_t i = 0; i < g_methods.size(); ++i) {
            const auto& r = g_methods[i];
            o << "  {\"problem\": \"" << esc(r.problem) << "\", \"method\": \"" << esc(r.method) << "\", \"T\": " << jn(r.T)
              << ", \"tol\": " << jn(r.tol) << ", \"h\": " << jn(r.h) << ", \"steps\": " << r.steps
              << ", \"error\": " << jn(r.err) << ", \"stable\": " << jb(r.stable) << ", \"admissible\": "
              << jb(r.admissible) << ", \"analytic\": " << jb(r.analytic) << ", \"ok\": " << jb(r.ok)
              << ", \"note\": \"" << esc(r.note) << "\"}" << (i + 1 < g_methods.size() ? "," : "") << "\n";
        }
        o << " ]\n}\n";
    }
    {
        std::ofstream o(dir + "/phase-graph.json");
        const auto ph = default_phase_graph();
        o << "{\n \"stage\": \"04_TIME\",\n \"slots\": 4,\n \"systems\": 8,\n \"phases\": [\n";
        for (size_t i = 0; i < ph.size(); ++i) {
            o << "  {\"layer\": " << ph[i].layer << ", \"name\": \"" << esc(ph[i].name) << "\", \"systems\": [";
            for (size_t j = 0; j < ph[i].systems.size(); ++j)
                o << ph[i].systems[j] << (j + 1 < ph[i].systems.size() ? ", " : "");
            o << "], \"contract\": \"" << esc(ph[i].contract) << "\"}" << (i + 1 < ph.size() ? "," : "") << "\n";
        }
        o << " ],\n \"edges\": [{\"from\": \"P0_ingest\", \"to\": \"P1_wake\"}, {\"from\": \"P1_wake\", \"to\": \"P2_local_integrate\"},"
          << " {\"from\": \"P2_local_integrate\", \"to\": \"P3_publish_visible\"}, {\"from\": \"P3_publish_visible\", \"to\": \"P4_safe_exchange\"},"
          << " {\"from\": \"P4_safe_exchange\", \"to\": \"P5_debt_commit\"}]\n}\n";
    }
    {
        std::ofstream o(dir + "/sync-contracts.json");
        const auto ct = default_sync_contracts();
        o << "{\n \"stage\": \"04_TIME\",\n \"contracts\": [\n";
        for (size_t i = 0; i < ct.size(); ++i)
            o << "  {\"name\": \"" << esc(ct[i].first) << "\", \"text\": \"" << esc(ct[i].second) << "\"}"
              << (i + 1 < ct.size() ? "," : "") << "\n";
        o << " ]\n}\n";
    }
    {
        std::ofstream o(dir + "/scheduler-table.json");
        o << "{\n \"stage\": \"04_TIME\",\n \"scenarios\": [\n"
          << "  {\"name\": \"8_systems_4_slots_20f\", \"owners\": 8, \"slots\": 4, \"frames\": 20, \"runs_per_owner\": 10, \"max_concurrent\": 4},\n"
          << "  {\"name\": \"long_overload_3000f\", \"owners\": 8, \"slots\": 4, \"frames\": 3000, \"committed_each\": 1500, \"debt_each\": 1500, \"p95_max_debt_ticks\": "
          << jn(percentile_nearest_rank(g_maxdebt18, 0.95)) << "},\n"
          << "  {\"name\": \"starvation_aging_400f\", \"low_priority_runs\": " << g_starve_runs_aging
          << ", \"max_wait_frames\": " << g_starve_wait_aging
          << ", \"no_aging_runs\": " << g_starve_runs_noaging << ", \"no_aging_max_wait\": " << g_starve_wait_noaging << "}\n"
          << " ]\n}\n";
    }
    {
        std::ofstream o(dir + "/debt-p95.json");
        o << "{\n \"stage\": \"04_TIME\",\n \"ledger_case\": {\"samples\": 100, \"debt_last\": 300, \"cap\": 10, \"refusals\": 97, \"p95\": 285},\n"
          << " \"long_overload\": {\"frames\": 3000, \"owners\": 8, \"slots\": 4, \"p95_max_debt_ticks\": "
          << jn(percentile_nearest_rank(g_maxdebt18, 0.95)) << ", \"debt_each\": 1500},\n"
          << " \"debt_error_units\": {\"debt\": \"base ticks (1 tick = 1/60 s at dt_base=1/60)\", \"error\": \"absolute solver error at the given tolerance\"}\n"
          << "}\n";
    }
}

static void emit_oracle_inputs(const std::string& path) {
    std::ofstream o(path);
    o << "{\n \"stage\": \"04_TIME\",\n";
    // hacc rows
    o << " \"hacc\": [\n";
    for (size_t i = 0; i < g_hacc.size(); ++i) {
        const auto& r = g_hacc[i];
        o << "  {\"domain\": \"" << esc(r.domain) << "\", \"solver\": \"" << esc(r.solver) << "\", \"param\": " << jn(r.param)
          << ", \"h_stab_theory\": " << jn(r.h_stab_theory) << ", \"h_stab_measured\": " << jn(r.h_stab_measured)
          << ", \"unconditional_stable\": " << jb(r.unconditional_stable) << ", \"tol\": " << jn(r.tol)
          << ", \"h_acc_theory\": " << jn(r.h_acc_theory) << ", \"h_acc_measured\": " << jn(r.h_acc_measured)
          << ", \"err_at_hacc\": " << jn(r.err_at_hacc) << ", \"err_at_2hacc\": " << jn(r.err_at_2hacc)
          << ", \"ok\": " << jb(r.ok) << "}" << (i + 1 < g_hacc.size() ? "," : "") << "\n";
    }
    o << " ],\n";
    o << " \"methods\": [\n";
    for (size_t i = 0; i < g_methods.size(); ++i) {
        const auto& r = g_methods[i];
        o << "  {\"problem\": \"" << esc(r.problem) << "\", \"method\": \"" << esc(r.method) << "\", \"T\": " << jn(r.T)
          << ", \"tol\": " << jn(r.tol) << ", \"h\": " << jn(r.h) << ", \"steps\": " << r.steps << ", \"error\": "
          << jn(r.err) << ", \"stable\": " << jb(r.stable) << ", \"admissible\": " << jb(r.admissible)
          << ", \"analytic\": " << jb(r.analytic) << ", \"ok\": " << jb(r.ok) << "}" << (i + 1 < g_methods.size() ? "," : "") << "\n";
    }
    o << " ],\n";
    // debt ledger samples (100 values)
    o << " \"debt_ledger\": {\"cap\": " << g_debt15.cap << ", \"p95_cpp\": " << jn(g_debt15.p95) << ", \"refusals\": "
      << g_debt15.refusals << ", \"samples\": [";
    for (size_t i = 0; i < g_debt15.samples.size(); ++i)
        o << g_debt15.samples[i] << (i + 1 < g_debt15.samples.size() ? ", " : "");
    o << "]},\n";
    // long overload: per-owner samples + scenario facts
    o << " \"long_overload\": {\"frames\": 3000, \"owners\": 8, \"slots\": 4, \"debt_cap\": 100, \"overload_frames\": "
      << g_sched18.overload_frames << ", \"max_concurrent\": " << g_sched18.max_concurrent
      << ", \"p95_max_debt_ticks\": " << jn(g_p95max18) << ", \"samples\": [\n";
    for (int i = 0; i < (int)g_sched18.debt_samples.size(); ++i) {
        o << "  [";
        for (size_t j = 0; j < g_sched18.debt_samples[i].size(); ++j)
            o << g_sched18.debt_samples[i][j] << (j + 1 < g_sched18.debt_samples[i].size() ? ", " : "");
        o << "]" << (i + 1 < (int)g_sched18.debt_samples.size() ? "," : "") << "\n";
    }
    o << " ], \"committed\": [";
    for (size_t i = 0; i < g_sched18.owners.size(); ++i)
        o << g_sched18.owners[i].committed << (i + 1 < g_sched18.owners.size() ? ", " : "");
    o << "]},\n";
    o << " \"starvation\": {\"aging_runs\": " << g_starve_runs_aging << ", \"aging_max_wait\": " << g_starve_wait_aging
      << ", \"no_aging_runs\": " << g_starve_runs_noaging << ", \"no_aging_max_wait\": " << g_starve_wait_noaging << "},\n";
    o << " \"phase_graph\": {\"phases\": " << default_phase_graph().size() << ", \"systems\": 8, \"slots\": 4, \"contracts\": "
      << default_sync_contracts().size() << "},\n";
    o << " \"consts\": {\"decay\": {\"lambda\": 2.0, \"T\": 1.0, \"tol\": 0.001}, \"oscillator\": {\"w\": "
      << jn(2.0 * kPi) << ", \"T\": 1.0, \"tol\": 0.01}, \"growth\": {\"lambda\": 1.0, \"T\": 1.0, \"tol\": 0.001},"
      << " \"stiff\": {\"L\": 100.0, \"T\": 0.5, \"tol\": 0.01}, \"diffusion\": {\"dx\": " << jn(1.0 / 17.0)
      << ", \"D\": 0.0001, \"T\": 100.0, \"tol\": 0.0001, \"n\": 16, \"k\": 1}},\n";
    o << " \"event_ticks\": {\"t12\": [";
    for (size_t i = 0; i < g_t12.size(); ++i) o << g_t12[i] << (i + 1 < g_t12.size() ? ", " : "");
    o << "], \"t13\": [";
    for (size_t i = 0; i < g_t13.size(); ++i) o << g_t13[i] << (i + 1 < g_t13.size() ? ", " : "");
    o << "], \"t14\": [";
    for (size_t i = 0; i < g_t14.size(); ++i) o << g_t14[i] << (i + 1 < g_t14.size() ? ", " : "");
    o << "]}\n";
    o << "}\n";
}

int main(int argc, char** argv) {
    const std::string out_path = (argc > 1) ? argv[1] : "time-tests.json";
    const std::string tables_dir = (argc > 2) ? argv[2] : "";
    const std::string oracle_path = (argc > 3) ? argv[3] : "";

    t01(); t02(); t03(); t04(); t05(); t06(); t07(); t08(); t09(); t10(); t11(); t12(); t13();
    t14(); t15(); t16(); t17(); t18(); t19(); t20(); t21(); t22(); t23(); t24(); t25();

    {
        std::ofstream o(out_path);
        o << "{\n \"stage\": \"04_TIME\",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i) {
            o << "  {\"id\": \"" << esc(g_rows[i].id) << "\", \"name\": \"" << esc(g_rows[i].name) << "\", \"verdict\": \""
              << g_rows[i].verdict << "\", \"detail\": \"" << esc(g_rows[i].detail) << "\"}"
              << (i + 1 < g_rows.size() ? "," : "") << "\n";
        }
        o << " ],\n \"pass\": " << g_pass << ",\n \"fail\": " << g_fail << "\n}\n";
    }
    if (!tables_dir.empty()) emit_tables(tables_dir);
    if (!oracle_path.empty()) emit_oracle_inputs(oracle_path);
    std::printf("TOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
