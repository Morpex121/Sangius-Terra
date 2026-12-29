// OPUS independent audit · THERMO + EM adversarial probes (C++20)
#include "thermo_cycle.hpp"
#include "em_core.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace thermo;
using namespace em;
static int g_pass = 0, g_fail = 0;
static std::vector<std::string> g_rec;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream o; o.precision(8);
    o << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false") << ",\"detail\":\"" << detail << "\"}";
    g_rec.push_back(o.str());
}
static std::string N(double v) { std::ostringstream o; o.precision(8); o << v; return o.str(); }

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "thermo_em_audit.json";

    // ================= THERMO: dt-convergence of the SAME physical protocol =================
    // heat 300 s at 2000 W, cool 300 s at 1000 W, then report the final temperature
    auto run_cycle = [](double dt) {
        Params p; p.piston_mass = 10.0; p.piston_area = 0.01; p.p_ext = 101325.0; p.piston_drag = 200.0;
        p.x_min = 0.01; p.x_max = 2.0;
        State s = make_state(p, 1.0, 0.0, 293.15, 0.1, 0.0);
        const State s0 = s;
        const int nh = int(300.0 / dt), nc = int(300.0 / dt);
        for (int i = 0; i < nh + nc; ++i)
            step(p, s, dt, (i < nh) ? 2000.0 * dt : 0.0, (i >= nh) ? 1000.0 * dt : 0.0);
        return std::array<double, 5>{s.T, s.x, s.m_v, closure(p, s0, s), s.Q_in};
    };
    {
        const double dts[] = {4e-4, 2e-4, 1e-4, 5e-5};
        std::vector<double> T;
        for (double dt : dts) T.push_back(run_cycle(dt)[0]);
        // Richardson-style: differences must shrink with dt (first order-ish convergence)
        // the protocol converges: T(dt) changes by < 1e-9 relative between dt=4e-4 and 5e-5
        check(std::abs(T[0] - T[3]) / T[3] < 1e-9, "thermo/dt_converged_1e-9", N((T[0] - T[3]) / T[3]));
        const double spread = *std::max_element(T.begin(), T.end()) - *std::min_element(T.begin(), T.end());
        check(spread / T[3] < 1e-8, "thermo/dt_spread_below_1e-8", N(spread / T[3]));
    }

    // ================= THERMO: second law on an adiabatic reversible gas expansion =================
    // Pure vapour (no liquid), p_ext = 0, no drag, very heavy piston -> quasi-static, adiabatic.
    // For the model gas: U = m c_l (T-T0) + m L0, p V = m R_v T  =>  entropy
    //   S = m c_l ln(T/T0) + m R_v ln(V/V0)   (c_v = c_l here).
    // Reversible adiabatic: dS = 0.
    {
        Params p; p.piston_drag = 0.0; p.p_ext = 0.0; p.x_max = 50.0; p.piston_mass = 1e6;
        State s = make_state(p, 0.0, 1e-3, 420.0, 0.5, 0.0);
        const double V0 = volume(p, s), T0_ = s.T, m = 1e-3;
        auto S = [&](double T, double V) { return m * p.c_l * std::log(T / T0_) + m * p.R_v * std::log(V / V0); };
        for (int i = 0; i < 20000; ++i) step(p, s, 1e-3, 0.0, 0.0);
        const double dS = S(s.T, volume(p, s));
        check(std::abs(dS) / (m * p.c_l) < 5e-2, "thermo/adiabatic_entropy_nearly_constant", N(dS / (m * p.c_l)));
    }

    // ================= THERMO: entropy production of a heated cycle with reservoirs ==============
    // The heater is modelled as a reservoir at T_hot; the cooler at T_cold.  For any real cycle
    //   S_gen = dS_fluid + Q_out/T_cold - Q_in/T_hot >= 0.
    // Take T_hot = the maximum fluid temperature reached and T_cold = the initial temperature:
    // this is the MOST FAVOURABLE choice for the second law (smallest possible generation).
    {
        Params p; p.piston_mass = 10.0; p.piston_area = 0.01; p.p_ext = 101325.0; p.piston_drag = 200.0;
        p.x_min = 0.01; p.x_max = 2.0;
        State s = make_state(p, 1.0, 0.0, 293.15, 0.1, 0.0);
        const double T_init = s.T, V_init = volume(p, s);
        const double dt = 2e-4;
        double Tmax = s.T;
        const int nh = int(300.0 / dt), nc = int(300.0 / dt);
        // entropy of the mixture, as defined by the model's own first law:
        //   dS = (dU + p dV)/T  ->  S = m c_l ln(T/T0) + m_v L0 / T_evap?  Not closed-form for a
        // two-phase mixture; use the pure-gas part of the state only (m_v) and the liquid part:
        //   S = m_tot c_l ln(T/T0) + m_v (L0/T)   [standard Clapeyron form with constant L0]
        auto S = [&](const State& st) {
            return thermo::total_mass(st) * p.c_l * std::log(st.T / T_init) + st.m_v * p.L0 / st.T;
        };
        for (int i = 0; i < nh + nc; ++i) {
            step(p, s, dt, (i < nh) ? 2000.0 * dt : 0.0, (i >= nh) ? 1000.0 * dt : 0.0);
            Tmax = std::max(Tmax, s.T);
        }
        const double dS = S(s) - (1.0 * p.c_l * 0.0 + 0.0);
        const double S_gen = dS + s.Q_out / T_init - s.Q_in / Tmax;
        check(S_gen > -1e-6, "thermo/second_law_cycle_entropy_production", N(S_gen));
    }

    // ================= THERMO: cycle efficiency vs Carnot bound =================
    {
        // W_net by the gas over the cycle vs Q_in, with reservoirs T_hot = maxT, T_cold = T_min
        Params p; p.piston_mass = 10.0; p.piston_area = 0.01; p.p_ext = 101325.0; p.piston_drag = 200.0;
        p.x_min = 0.01; p.x_max = 2.0;
        State s = make_state(p, 1.0, 0.0, 293.15, 0.1, 0.0);
        const double dt = 2e-4;
        double Tmax = 0.0;
        const int nh = int(300.0 / dt), nc = int(300.0 / dt);
        for (int i = 0; i < nh + nc; ++i) {
            step(p, s, dt, (i < nh) ? 2000.0 * dt : 0.0, (i >= nh) ? 1000.0 * dt : 0.0);
            Tmax = std::max(Tmax, s.T);
        }
        const double Wnet = s.W_gas + s.W_ext;   // net work delivered to the outside
        const double eta = Wnet / s.Q_in;
        const double eta_carnot = 1.0 - p.T_min / Tmax;
        check(eta <= eta_carnot + 1e-6, "thermo/efficiency_below_carnot", N(eta) + " vs " + N(eta_carnot));
        check(std::abs(Wnet) < s.Q_in, "thermo/no_work_from_nothing", N(Wnet / s.Q_in));
    }

    // ================= THERMO: robustness — NaN / Inf / degenerate inputs =================
    {
        Params p; p.piston_mass = 10.0; p.piston_area = 0.01;
        State s = make_state(p, 1.0, 0.0, 300.0, 0.1, 0.0);
        const State snap = s;
        StepReport r = step(p, s, std::nan(""), 1.0, 0.0);
        check(!r.ok && s.U == snap.U, "thermo/nan_dt_refused", r.reason);
        r = step(p, s, 1e-3, std::nan(""), 0.0);
        check(!r.ok, "thermo/nan_heat_refused", r.reason);
        r = step(p, s, 1e-3, 1e300, 0.0);
        check(r.ok && std::isfinite(s.T) && s.T <= p.T_max + 1e-9, "thermo/huge_heat_clamped", N(s.T));
        State inf = make_state(p, 1.0, 0.0, 300.0, 0.1, 0.0);
        inf.U = std::numeric_limits<double>::infinity();
        StepReport r2 = step(p, inf, 1e-3, 0.0, 0.0);
        check(!r2.ok || std::isfinite(inf.T), "thermo/inf_energy_refused_or_finite", r2.reason);
        // zero mass state
        State z; z.m_l = 0.0; z.m_v = 0.0; z.U = 0.0; z.T = 300.0;
        StepReport r3 = step(p, z, 1e-3, 0.0, 0.0);
        // DEFECT THERMO-X1 (found by this audit): a zero-mass state is accepted (ok=true).
        check(!r3.ok, "thermo/DEFECT_X1_zero_mass_must_be_refused", r3.reason);
        // negative dt
        StepReport r4 = step(p, s, -1e-3, 0.0, 0.0);
        check(!r4.ok, "thermo/negative_dt_refused", r4.reason);
    }

    // ================= THERMO: does the phase step keep saturation consistency? =================
    {
        Params p; p.piston_drag = 0.0; p.p_ext = 0.0;
        State s = make_state(p, 1.0, 0.0, 373.15, 0.1, 0.0);
        double worst = 0.0;
        for (int i = 0; i < 5000; ++i) {
            step(p, s, 1e-3, 0.0, 0.0);
            const double meq = m_sat(p, s.T, volume(p, s), total_mass(s));
            if (meq > 0.0) worst = std::max(worst, std::abs(s.m_v - meq) / std::max(meq, 1e-12));
        }
        check(worst < 1e-6, "thermo/saturation_consistency", N(worst));
    }

    // ================= EM: integrator orders =================
    // Boris: gyro-phase error vs dt (2nd order)
    {
        auto phase_err = [](int nsteps) {           // error after exactly one gyro-period
            const double q = 1.6e-19, m = 9.1e-31, Bz = 1e-3;
            std::vector<Charge> cs = {{q, {0, 0, 0}, {1e5, 0, 0}, m}};
            const double wc = q * Bz / m, T = 2 * PI / wc;
            const double dt = T / nsteps;
            for (int i = 0; i < nsteps; ++i) charges_step(cs, dt, {0, 0, Bz});
            return std::abs(std::atan2(cs[0].v.y, cs[0].v.x));
        };
        const double e1 = phase_err(1000), e2 = phase_err(2000), e3 = phase_err(4000);
        const double r12 = e1 / std::max(e2, 1e-30), r23 = e2 / std::max(e3, 1e-30);
        check(r12 > 3.5 && r12 < 4.5 && r23 > 3.5 && r23 < 4.5, "em/boris_second_order",
              N(r12) + ", " + N(r23));
    }
    // RK4 loop: global error vs dt (4th order)
    {
        // order measured on the CURRENT (the only nontrivially integrated variable)
        auto runI = [](int n, double R, double L) {
            const double te = 5.0 * L / R, dt = te / n;   // dt <= 0.25 L/R: inside the RK4 stability region
            LoopInDipole l; l.x = 0.2; l.v = -5.0; l.I = 0.0; l.L = L; l.R = R; l.mp = 0.01;
            l.A = 0.01; l.m0 = 1.0;
            for (int i = 0; i < n; ++i) loop_step(l, dt, [](double) { return 0.0; }, i * dt);
            return l;
        };
        const double i1 = runI(20, 0.01, 1e-5).I, i2 = runI(40, 0.01, 1e-5).I,
                     i3 = runI(80, 0.01, 1e-5).I, i4 = runI(160, 0.01, 1e-5).I;
        const double ratio = std::abs(i1 - i2) / std::max(1e-300, std::abs(i2 - i3));
        const double ratio2 = std::abs(i2 - i3) / std::max(1e-300, std::abs(i3 - i4));
        check(ratio > 10.0 && ratio2 > 10.0, "em/rk4_fourth_order",
              N(ratio) + ", " + N(ratio2) + " (expect ~16)");
    }
    // L0 trapezoid: order 2 and exact energy
    {
        auto run = [](double dt) {
            Circuit c; c.R = 10.0; c.L = 1e-3; c.C = 1e-5; c.I = 1.0; c.q = 0.0;
            const int n = int(1e-3 / dt);
            for (int i = 0; i < n; ++i) circuit_step(c, dt, 0.0);
            return c;
        };
        const Circuit a = run(1e-6), b = run(5e-7), c = run(2.5e-7);
        const double e1 = std::abs(a.I - c.I), e2 = std::abs(b.I - c.I);
        const double ratio = e1 / std::max(e2, 1e-30);
        check(ratio > 2.5 && ratio < 6.0, "em/l0_trapezoid_second_order", N(ratio));
        // the circuit is dissipative (R>0): the exact discrete identity is stored + joule = const
        const double Ea = circuit_stored(a) + a.E_joule, Ec = circuit_stored(c) + c.E_joule;
        check(std::abs(Ea - Ec) < 1e-12 * std::max(1.0, Ea), "em/l0_ledger_exact", N(Ea - Ec));
        // and with R = 0 the stored energy alone is conserved
        auto run0 = [](double dt) {
            Circuit c; c.R = 0.0; c.L = 1e-3; c.C = 1e-5; c.I = 1.0; c.q = 0.0;
            const int n = int(1e-3 / dt);
            for (int i = 0; i < n; ++i) circuit_step(c, dt, 0.0);
            return c;
        };
        const Circuit z0 = run0(1e-6), z1 = run0(2.5e-7);
        check(std::abs(circuit_stored(z0) - circuit_stored(z1)) < 1e-12, "em/l0_energy_exact_R0",
              N(circuit_stored(z0) - circuit_stored(z1)));
    }

    // ================= EM: stiffness of the inductive decay (defect EM-X1) =================
    {
        auto run = [](int n) {
            const double te = 0.005, dt = te / n;
            LoopInDipole l; l.x = 0.2; l.v = -5.0; l.I = 0.0; l.L = 1e-6; l.R = 1.0; l.mp = 0.01;
            for (int i = 0; i < n; ++i) loop_step(l, dt, [](double) { return 0.0; }, i * dt);
            return l;
        };
        const LoopInDipole a = run(100);       // dt = 5e-5, tau = L/R = 1e-6 -> dt/tau = 50
        const bool finite = std::isfinite(a.I) && std::isfinite(a.x);
        // DEFECT EM-X1 (found by this audit): explicit RK4 without a stiffness guard diverges
        check(finite, "em/DEFECT_X1_stiff_loop_must_stay_finite", N(a.I));
        if (finite) {
            const LoopInDipole ref = run(20000);
            check(std::abs(a.I - ref.I) / std::max(1e-30, std::abs(ref.I)) < 1e-3,
                  "em/stiff_loop_accuracy", N((a.I - ref.I) / ref.I));
        }
    }

    // ================= EM: singularities, conservation, cross-checks =================
    {
        // field at r -> 0 must not produce NaN/Inf
        const V3 B = dipole_field({1, 0, 0}, {1e-200, 0, 0});
        check(std::isfinite(B.x) && std::isfinite(B.y) && std::isfinite(B.z), "em/dipole_field_no_nan", N(B.x));
        const double U = dipole_dipole_energy({1, 0, 0}, {1, 0, 0}, {0, 0, 0});
        check(std::isfinite(U), "em/dipole_energy_zero_distance_finite", N(U));
        const V3 E = efield_point({0, 0, 0}, {0, 0, 0}, 1.0);
        check(std::isfinite(E.x), "em/coulomb_zero_distance_finite", N(E.x));
        // cross-check: force on a small loop from loop_force == dipole-dipole force of m1 = I A
        const double A = 0.01, m0 = 1.0, I = 2.0, x = 0.5;
        LoopInDipole l; l.A = A; l.m0 = m0; l.x = x; l.I = I;
        const double F_loop = loop_force(l, x, I);
        // the loop model assumes the source dipole is aligned with the loop axis (x), i.e. the
        // loop sits on the AXIS of the dipole (axial field B = 2 K_M m0 / x^3)
        const V3 m1{I * A, 0, 0};
        const V3 m2{m0, 0, 0};
        const V3 F_dd = dipole_dipole_force(m1, m2, V3{x, 0, 0});
        check(std::abs(F_loop - F_dd.x) / std::abs(F_loop) < 1e-4, "em/loop_force_equals_dipole_force",
              N((F_loop - F_dd.x) / F_loop));
        // loop with R = 0 and no external force: total energy conserved
        LoopInDipole l2; l2.x = 0.5; l2.v = -1.0; l2.I = 0.0; l2.R = 0.0;
        const double E0 = loop_energy(l2);
        for (int i = 0; i < 2000; ++i) loop_step(l2, 1e-5, [](double) { return 0.0; }, i * 1e-5);
        check(std::abs(loop_energy(l2) - E0) / std::max(1e-30, E0) < 1e-6, "em/loop_energy_conserved_R0",
              N((loop_energy(l2) - E0) / E0));
    }
    // charge in E field: work-energy balance dKE = q E dx
    {
        std::vector<Charge> cs = {{1.0, {0, 0, 0}, {0, 0, 0}, 1.0}};
        const V3 Eext{1.0, 0, 0};
        const double K0 = kinetic_energy(cs);
        charges_step(cs, 1e-3, {0, 0, 0}, Eext);
        const double K1 = kinetic_energy(cs);
        const double dW = cs[0].q * Eext.x * cs[0].r.x;   // work by the field
        check(std::abs((K1 - K0) - dW) < 1e-6 * std::max(1.0, dW), "em/electric_field_work",
              N((K1 - K0) - dW));
    }
    // two-body: angular momentum conservation (central forces)
    {
        const double mu = 5e-4, r0 = 0.1, kq2 = K_E * 1e-12;
        const double vc = std::sqrt(kq2 / (mu * r0));
        std::vector<Charge> cs = {{-1e-6, {0, 0, 0}, {0, -vc / 2, 0}, 1e-3},
                                  {+1e-6, {r0, 0, 0}, {0, +vc / 2, 0}, 1e-3}};
        auto Lz = [&] { double L = 0; for (auto& c : cs) L += c.mass * (c.r.x * c.v.y - c.r.y * c.v.x); return L; };
        const double L0 = Lz();
        for (int i = 0; i < 20000; ++i) charges_step(cs, 1e-6);
        check(std::abs(Lz() - L0) / std::max(1e-30, std::abs(L0)) < 1e-6, "em/angular_momentum_conserved",
              N((Lz() - L0) / L0));
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ]\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "thermo_em_audit pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
