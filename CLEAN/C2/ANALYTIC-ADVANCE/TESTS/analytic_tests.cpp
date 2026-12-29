// ANALYTIC-ADVANCE · tests (C++20)
// g++ -std=c++20 -O2 -I../SOURCE analytic_tests.cpp -o analytic_tests
#include "analytic_advance.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace aa;

static int g_pass = 0, g_fail = 0;
static std::vector<std::string> g_rec;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream o;
    o << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false") << ",\"detail\":\"" << detail << "\"}";
    g_rec.push_back(o.str());
}
static std::string N(double v) { std::ostringstream o; o.precision(6); o << v; return o.str(); }

static void test_viscous() {
    FilmState s; s.vx = 0.8; s.vy = -0.3; s.mass_kg = 2.0; s.internal_energy_J = 0.0;
    ViscousFilm op; op.gamma = 0.7; op.v_cutoff = 1.0;
    FilmState ref = s;
    const double T = 3.0;
    // RK4 needs operator+ and operator* for FilmState: do it by hand with a tiny helper
    struct V { double vx, vy, x, y, U, m; };
    auto rk = [&](V q) {
        const int n = 200000; const double h = T / n;
        auto d = [&](const V& a) { V r; r.vx = -op.gamma * a.vx; r.vy = -op.gamma * a.vy; r.x = a.vx; r.y = a.vy;
            r.U = a.m * op.gamma * (a.vx * a.vx + a.vy * a.vy); r.m = 0; return r; };
        for (int i = 0; i < n; ++i) {
            V k1 = d(q);
            V q2{q.vx + 0.5 * h * k1.vx, q.vy + 0.5 * h * k1.vy, q.x + 0.5 * h * k1.x, q.y + 0.5 * h * k1.y, q.U + 0.5 * h * k1.U, q.m};
            V k2 = d(q2);
            V q3{q.vx + 0.5 * h * k2.vx, q.vy + 0.5 * h * k2.vy, q.x + 0.5 * h * k2.x, q.y + 0.5 * h * k2.y, q.U + 0.5 * h * k2.U, q.m};
            V k3 = d(q3);
            V q4{q.vx + h * k3.vx, q.vy + h * k3.vy, q.x + h * k3.x, q.y + h * k3.y, q.U + h * k3.U, q.m};
            V k4 = d(q4);
            q.vx += h / 6 * (k1.vx + 2 * k2.vx + 2 * k3.vx + k4.vx);
            q.vy += h / 6 * (k1.vy + 2 * k2.vy + 2 * k3.vy + k4.vy);
            q.x += h / 6 * (k1.x + 2 * k2.x + 2 * k3.x + k4.x);
            q.y += h / 6 * (k1.y + 2 * k2.y + 2 * k3.y + k4.y);
            q.U += h / 6 * (k1.U + 2 * k2.U + 2 * k3.U + k4.U);
        }
        return q;
    };
    V q{s.vx, s.vy, s.x, s.y, s.internal_energy_J, s.mass_kg};
    V r = rk(q);
    StepReport rep = advance(op, s, T, 1e-12);
    check(rep.applied && std::abs(rep.dt_advanced - T) < 1e-15, "viscous/applied_full_world_time", N(rep.dt_advanced));
    check(std::abs(s.vx - r.vx) < 1e-9 && std::abs(s.vy - r.vy) < 1e-9, "viscous/velocity_matches_rk4",
          "dv=" + N(std::abs(s.vx - r.vx)) + " " + N(std::abs(s.vy - r.vy)));
    check(std::abs(s.x - r.x) < 1e-9 && std::abs(s.y - r.y) < 1e-9, "viscous/displacement_matches_rk4",
          "dx=" + N(std::abs(s.x - r.x)) + " " + N(std::abs(s.y - r.y)));
    check(std::abs(s.internal_energy_J - r.U) < 1e-8, "viscous/dissipation_matches_rk4", N(std::abs(s.internal_energy_J - r.U)));
    check(rep.conserved_drift < 1e-12, "viscous/energy_conserved_with_internal", N(rep.conserved_drift));
    // admissibility
    FilmState fast; fast.vx = 5.0;
    StepReport bad = advance(op, fast, 1.0, 1e-9);
    check(!bad.applied && bad.reason.find("not_admissible") != std::string::npos, "viscous/refuses_above_cutoff", bad.reason);
    check(fast.vx == 5.0, "viscous/refusal_leaves_state_untouched", "");
    // horizon respects the tolerance
    FilmState hs; hs.vx = 0.5;
    StepReport big = advance(op, hs, 1e9, 1e-6);
    check(big.applied && big.dt_advanced < 1e9 && big.dt_advanced > 10.0, "viscous/horizon_limits_step", N(big.dt_advanced));
}

static void test_cooling() {
    ThermalState s; s.T = 360.0; s.mass_kg = 1.0; s.c_J_per_kgK = 4180.0;
    NewtonCooling op; op.k = 0.05; op.T_env = 293.15;
    const double T = 5.0;
    ThermalState r = s;
    for (int i = 0; i < 100000; ++i) {
        const double h = T / 100000.0;
        const double f = -op.k * (r.T - op.T_env);
        const double f2 = -op.k * (r.T + 0.5 * h * f - op.T_env);
        r.T += h * f2;
    }
    StepReport rep = advance(op, s, T, 1e-12);
    check(rep.applied && std::abs(s.T - r.T) < 1e-7, "cooling/temperature_matches_numeric", "dT=" + N(std::abs(s.T - r.T)));
    check(rep.conserved_drift < 1e-12, "cooling/heat_ledger_conserved", N(rep.conserved_drift));
    check(s.internal_energy_J < 0.0, "cooling/internal_energy_drops", N(s.internal_energy_J));
    // wake at the phase boundary
    ThermalState c; c.T = 360.0; c.mass_kg = 1.0; c.c_J_per_kgK = 4180.0;
    NewtonCooling cold; cold.k = 1.0; cold.T_env = 273.15; cold.T_min = 273.15;
    StepReport w = advance(cold, c, 1000.0, 1e-12);
    check(w.applied && w.woke && std::abs(c.T - 273.15) < 1e-6, "cooling/wakes_at_phase_boundary", "T=" + N(c.T));
    // refused outside the window
    ThermalState out; out.T = 380.0;
    StepReport ro = advance(op, out, 1.0, 1e-9);
    check(!ro.applied && ro.reason.find("temperature_outside_window") != std::string::npos, "cooling/refuses_outside_window", ro.reason);
}

static void test_two_body() {
    TwoBodyThermal s; s.T1 = 400.0; s.T2 = 300.0; s.C1 = 1000.0; s.C2 = 500.0;
    TwoBodyHeat op; op.k12 = 0.5;
    const double E0 = s.C1 * s.T1 + s.C2 * s.T2;
    StepReport r = advance(op, s, 20000.0, 1e-12);
    check(r.applied && std::abs(s.T1 - s.T2) < 1e-6, "two_body/converges_to_equilibrium", N(s.T1 - s.T2));
    check(std::abs(s.C1 * s.T1 + s.C2 * s.T2 - E0) < 1e-6, "two_body/energy_conserved", N(s.C1 * s.T1 + s.C2 * s.T2 - E0));
    check(std::abs(s.T1 - E0 / (s.C1 + s.C2)) < 1e-6, "two_body/equilibrium_value", N(s.T1));
    check(r.conserved_drift < 1e-9, "two_body/drift_reported", N(r.conserved_drift));
}

static void test_diffusion() {
    DiffusionState s; s.m1 = 1.0; s.m2 = 0.0;
    TwoCompartmentDiffusion op; op.k = 0.3;
    StepReport r = advance(op, s, 50.0, 1e-12);
    check(r.applied && std::abs(s.m1 - 0.5) < 1e-6 && std::abs(s.m2 - 0.5) < 1e-6, "diffusion/equilibrium", N(s.m1) + " " + N(s.m2));
    check(std::abs(s.m1 + s.m2 - 1.0) < 1e-12, "diffusion/mass_conserved", "");
    // partial horizon: half the time -> compare with the exact formula
    DiffusionState a; a.m1 = 1.0; a.m2 = 0.0;
    advance(op, a, 1.0, 1e-12);
    const double expected = 0.5 + 0.5 * std::exp(-2.0 * 0.3 * 1.0);
    check(std::abs(a.m1 - expected) < 1e-12, "diffusion/partial_step_exact", N(std::abs(a.m1 - expected)));
}

static void test_stress_rc_osc() {
    StressState ss; ss.sigma = 2.0;
    MaxwellRelaxation m; m.tau = 1.5;
    advance(m, ss, 1.5, 1e-12);
    check(std::abs(ss.sigma - 2.0 * std::exp(-1.0)) < 1e-12, "stress/maxwell_exact", N(ss.sigma));

    RCState rc; rc.V = 5.0; rc.C = 1e-4; rc.R = 100.0;
    RCDischarge rcd;
    const double E0 = 0.5 * rc.C * rc.V * rc.V;
    StepReport r = advance(rcd, rc, 0.01, 1e-12);   // tau = 0.01 s
    check(std::abs(rc.V - 5.0 * std::exp(-1.0)) < 1e-12, "rc/voltage_exact", N(rc.V));
    check(std::abs(0.5 * rc.C * rc.V * rc.V + rc.dissipated_J - E0) < 1e-15, "rc/energy_accounted", N(r.conserved_drift));

    OscState os; os.x = 1.0; os.v = 0.0;
    DampedOscillator o; o.omega0 = 3.0; o.zeta = 0.05;
    OscState ref = os;
    const double T = 2.0;
    const int n = 200000; const double h = T / n;
    for (int i = 0; i < n; ++i) {
        auto f = [&](double x, double v) { return std::pair<double, double>{v, -2 * o.zeta * o.omega0 * v - o.omega0 * o.omega0 * x}; };
        auto k1 = f(ref.x, ref.v);
        auto k2 = f(ref.x + 0.5 * h * k1.first, ref.v + 0.5 * h * k1.second);
        auto k3 = f(ref.x + 0.5 * h * k2.first, ref.v + 0.5 * h * k2.second);
        auto k4 = f(ref.x + h * k3.first, ref.v + h * k3.second);
        ref.x += h / 6 * (k1.first + 2 * k2.first + 2 * k3.first + k4.first);
        ref.v += h / 6 * (k1.second + 2 * k2.second + 2 * k3.second + k4.second);
    }
    StepReport ro = advance(o, os, T, 1e-12);
    check(ro.applied && std::abs(os.x - ref.x) < 1e-8 && std::abs(os.v - ref.v) < 1e-8, "oscillator/matches_rk4",
          "dx=" + N(std::abs(os.x - ref.x)) + " dv=" + N(std::abs(os.v - ref.v)));
    OscState crit; crit.x = 1.0;
    DampedOscillator oc; oc.omega0 = 1.0; oc.zeta = 1.5;
    StepReport rc2 = advance(oc, crit, 1.0, 1e-9);
    check(!rc2.applied && rc2.reason.find("not_underdamped") != std::string::npos, "oscillator/refuses_overdamped", rc2.reason);
}

static void test_causality_and_interrupt() {
    // world time: analytic advance over T equals many small numerical steps over the same T
    FilmState a; a.vx = 0.5; a.vy = 0.2; a.mass_kg = 1.0;
    FilmState b = a;
    ViscousFilm op; op.gamma = 0.5; op.v_cutoff = 1.0;
    advance(op, a, 10.0, 1e-12);
    for (int i = 0; i < 600; ++i) op.apply(b, 1.0 / 60.0);
    check(std::abs(a.vx - b.vx) < 1e-12 && std::abs(a.x - b.x) < 1e-12 && std::abs(a.y - b.y) < 1e-12,
          "causality/analytic_equals_600_numeric_steps_same_world_time",
          "dvx=" + N(std::abs(a.vx - b.vx)) + " dx=" + N(std::abs(a.x - b.x)));
    // an interrupt stops the step before it starts
    FilmState c; c.vx = 0.5;
    StepReport r = advance(op, c, 10.0, 1e-12, [] { return true; });
    check(!r.applied && r.interrupted && c.vx == 0.5, "causality/interrupt_refuses_step", r.reason);
    // no artificial time acceleration: dt_advanced never exceeds dt_world
    FilmState d; d.vx = 0.5;
    StepReport rd = advance(op, d, 1e-6, 1e-12);
    check(rd.applied && rd.dt_advanced <= 1e-6 + 1e-30, "causality/dt_advanced_never_exceeds_world_dt", N(rd.dt_advanced));
}

static void test_composition_order() {
    // Non-commuting operators sharing the internal energy:
    //   A = viscous decay (moves KE -> U), B = Newton cooling (moves U -> environment).
    // After A the temperature is higher, so B removes more heat than in the reverse order.
    struct Shared { FilmState film; ThermalState th; };
    auto run = [&](bool first_viscous) {
        Shared s;
        s.film.vx = 1.0; s.film.vy = 0.0; s.film.mass_kg = 1.0; s.film.internal_energy_J = 0.0;
        s.th.T = 300.0; s.th.mass_kg = 1.0; s.th.c_J_per_kgK = 4180.0;
        ViscousFilm A; A.gamma = 2.0; A.v_cutoff = 2.0;
        NewtonCooling B; B.k = 0.1; B.T_env = 290.0;
        // coupling: internal energy of the film IS the thermal energy of the body
        auto sync = [&] { s.th.T = 290.0 + s.film.internal_energy_J / (s.th.mass_kg * s.th.c_J_per_kgK); };
        if (first_viscous) { advance(A, s.film, 1.0, 1e-12); sync(); advance(B, s.th, 1.0, 1e-12); }
        else { advance(B, s.th, 1.0, 1e-12); s.film.internal_energy_J = (s.th.T - 290.0) * s.th.mass_kg * s.th.c_J_per_kgK; advance(A, s.film, 1.0, 1e-12); }
        return s;
    };
    const Shared ab = run(true), ba = run(false);
    const double dT = std::abs(ab.th.T - ba.th.T);
    const double dU = std::abs(ab.film.internal_energy_J - ba.film.internal_energy_J);
    check(dT > 1e-6 || dU > 1e-6, "composition/order_matters_for_coupled_operators", "dT=" + N(dT) + " dU=" + N(dU));
    // Independent operators commute exactly
    ThermalState t1; t1.T = 350.0; t1.mass_kg = 1.0; t1.c_J_per_kgK = 1000.0;
    DiffusionState d1; d1.m1 = 1.0; d1.m2 = 0.0;
    ThermalState t2 = t1; DiffusionState d2 = d1;
    NewtonCooling B; B.k = 0.1; B.T_env = 293.0;
    TwoCompartmentDiffusion D; D.k = 0.2;
    advance(B, t1, 2.0, 1e-12); advance(D, d1, 2.0, 1e-12);
    advance(D, d2, 2.0, 1e-12); advance(B, t2, 2.0, 1e-12);
    check(std::abs(t1.T - t2.T) < 1e-15 && std::abs(d1.m1 - d2.m1) < 1e-15, "composition/independent_operators_commute", "");
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "analytic_results.json";
    test_viscous();
    test_cooling();
    test_two_body();
    test_diffusion();
    test_stress_rc_osc();
    test_causality_and_interrupt();
    test_composition_order();
    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ]\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "analytic pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
