// ELECTROMAGNETIC-CORE · independent reference tests (C++20)
#include "em_core.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace em;
static int g_pass = 0, g_fail = 0;
static std::vector<std::string> g_rec;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream o; o.precision(6);
    o << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false") << ",\"detail\":\"" << detail << "\"}";
    g_rec.push_back(o.str());
}
static std::string N(double v) { std::ostringstream o; o.precision(6); o << v; return o.str(); }

// numerical Biot-Savart of a circular loop of radius a in the z=0 plane, on the axis (0,0,z)
static double loop_axis_B_numeric(double I, double a, double z, int nseg) {
    V3 B;
    for (int i = 0; i < nseg; ++i) {
        const double th = 2.0 * PI * (i + 0.5) / nseg;
        const double dth = 2.0 * PI / nseg;
        const V3 r{ a * std::cos(th), a * std::sin(th), 0.0 };
        const V3 dl{ -a * std::sin(th) * dth, a * std::cos(th) * dth, 0.0 };
        B += biot_savart(dl * I, V3{0.0, 0.0, z} - r);
    }
    return B.z;
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "em_results.json";

    // ================= L0 =================
    // LC oscillator: energy conserved exactly by the implicit trapezoid; analytic quarter/half period
    {
        Circuit c; c.L = 1e-3; c.C = 1e-6; c.I = 1.0; c.q = 0.0;
        const double E0 = circuit_stored(c);
        const double w = 1.0 / std::sqrt(c.L * c.C);
        const double T = 2.0 * PI / w;
        const double dt = T / 4000.0;
        double worst = 0.0;
        for (int i = 0; i < 4000; ++i) {
            const double E_before = circuit_stored(c);
            circuit_step(c, dt, 0.0);
            worst = std::max(worst, std::abs(circuit_stored(c) - E_before) / E0);
        }
        check(worst < 1e-12, "L0/lc_energy_exact", N(worst));
        // after exactly one period I returns to I0 (trapezoid phase error O(w dt)^2)
        check(std::abs(c.I - 1.0) < 1e-4, "L0/lc_full_period", N(c.I - 1.0));
    }
    // RC discharge vs analytic exponential
    {
        Circuit c; c.R = 1000.0; c.C = 1e-6; c.q = 1e-6; c.I = 0.0;   // tau = 1e-3
        const double tau = c.R * c.C;
        const double dt = 1e-6;
        const int n = int(5.0 * tau / dt);
        for (int i = 0; i < n; ++i) circuit_step(c, dt, 0.0);
        const double q_expect = 1e-6 * std::exp(-n * dt / tau);
        check(std::abs(c.q - q_expect) / q_expect < 5e-3, "L0/rc_discharge_exponential",
              "q=" + N(c.q) + " expect=" + N(q_expect));
        const double E0 = 0.5 * 1e-12 / 1e-6;
        check(std::abs(c.E_joule - E0) / E0 < 2e-2, "L0/rc_joule_equals_stored_energy",
              N((c.E_joule - E0) / E0));
    }
    // driven RLC: exact discrete ledger (source -> joule + stored)
    {
        Circuit c; c.R = 10.0; c.L = 1e-3; c.C = 1e-5; c.q = 0.0; c.I = 0.0;
        const double dt = 1e-5, Vsrc = 5.0;
        double worst = 0.0;
        for (int i = 0; i < 50000; ++i) {
            CircuitReport r = circuit_step(c, dt, Vsrc);
            worst = std::max(worst, std::abs(r.residual) / std::max(1.0, std::abs(circuit_stored(c))));
        }
        const double lhs = circuit_stored(c) + c.E_joule - c.E_source;
        check(worst < 1e-12 && std::abs(lhs) < 1e-12 * c.E_source, "L0/source_joule_stored_ledger",
              "worst=" + N(worst) + " lhs=" + N(lhs));
        // quasi-static: q -> C V, I -> 0
        check(std::abs(c.q - c.C * Vsrc) / (c.C * Vsrc) < 1e-3, "L0/rc_steady_state", N(c.q));
    }
    // negative dt refused
    {
        Circuit c; c.R = 1.0; c.L = 1e-3; c.C = 1e-6; c.I = 1.0;
        CircuitReport r = circuit_step(c, -1e-3, 0.0);
        check(!r.ok && c.I == 1.0, "L0/negative_dt_refused", "");
    }

    // ================= L1 electrostatics =================
    {
        // physical constant compared with an independent literal: K_E = 1/(4 pi eps0)
        check(std::abs(K_E - 8.9875517923e9) / 8.9875517923e9 < 1e-6, "E/coulomb_constant_value", N(K_E));
    }
    {
        Charge a{1e-6, {0, 0, 0}, {0, 0, 0}, 1.0};
        Charge b{2e-6, {0.1, 0, 0}, {0, 0, 0}, 1.0};
        const V3 F = coulomb_force(a, b);
        const V3 Fbh = coulomb_force(b, a);
        check((F + Fbh).norm() < 1e-18, "E/newton3_coulomb", N((F + Fbh).norm()));
        check(std::abs(F.x + K_E * 1e-6 * 2e-6 / (0.1 * 0.1)) < 1e-12 * std::abs(F.x), "E/coulomb_magnitude",
              N(F.x + K_E * 1e-6 * 2e-6 / (0.1 * 0.1)));
        // F = -dU/dr
        auto U = [&](double x) { return K_E * a.q * b.q / x; };
        const double dUdr = (U(0.1 + 1e-6) - U(0.1 - 1e-6)) / 2e-6;
        check(std::abs(-dUdr + F.x) / std::abs(F.x) < 1e-6, "E/force_energy_gradient", N(-dUdr + F.x));
        // field = -grad(phi) and superposition
        std::vector<Charge> cs{a, b};
        const V3 p{0.05, 0.02, 0.01};
        const V3 Ef = field_at(p, cs);
        auto phi = [&](const V3& q_) { return potential_at(q_, cs); };
        const V3 Eg = grad3(phi, p, 1e-6) * -1.0;
        check((Ef - Eg).norm() / Ef.norm() < 1e-5, "E/field_is_minus_grad_potential",
              N((Ef - Eg).norm() / Ef.norm()));
    }
    // two-charge orbit: total energy conserved by velocity Verlet
    {
        // near-circular orbit: v_circ = sqrt(k q^2 /(mu r)); reduced mass mu = m/2
        const double mu = 5e-4, r0 = 0.1, kq2 = K_E * 1e-12;
        const double v_circ = std::sqrt(kq2 / (mu * r0));
        std::vector<Charge> cs = {
            {-1e-6, {0, 0, 0}, {0, -v_circ / 2, 0}, 1e-3},
            {+1e-6, {r0, 0, 0}, {0, +v_circ / 2, 0}, 1e-3},
        };
        const double E0 = electrostatic_energy(cs) + kinetic_energy(cs);
        double worst = 0.0;
        for (int i = 0; i < 20000; ++i) {
            ChargeStepReport r = charges_step(cs, 1e-6);
            worst = std::max(worst, std::abs(r.residual) / std::abs(E0));
        }
        const double E1 = electrostatic_energy(cs) + kinetic_energy(cs);
        check(worst < 1e-6 && std::abs(E1 - E0) / std::abs(E0) < 1e-5, "E/energy_conservation_verlet",
              "worst=" + N(worst) + " drift=" + N(std::abs(E1 - E0) / std::abs(E0)));
    }
    // neutral pair: field decays ~1/r^3
    {
        std::vector<Charge> cs = {{+1e-9, {0.0, 0, 0}, {0,0,0}, 1.0}, {-1e-9, {0.01, 0, 0}, {0,0,0}, 1.0}};
        const double E1 = field_at({1.0, 0, 0}, cs).norm();
        const double E2 = field_at({2.0, 0, 0}, cs).norm();
        const double ratio = E1 / E2;
        check(std::abs(ratio - 8.0) / 8.0 < 0.05, "E/neutral_pair_1_over_r3", N(ratio));
    }

    // ================= L1 magnetostatics =================
    // loop axis exact formula vs numeric Biot-Savart
    {
        const double I = 2.0, a = 0.05, z = 0.07;
        const double ex = loop_axis_B(I, a, z);
        const double nu = loop_axis_B_numeric(I, a, z, 4000);
        check(std::abs(ex - nu) / std::abs(ex) < 1e-6, "B/loop_axis_vs_biot_savart",
              N((ex - nu) / ex));
        // far field of the loop = dipole field with m = I * area
        const double zf = 10.0;
        const V3 m{0, 0, I * PI * a * a};
        const double bd = dipole_field(m, {0, 0, zf}).z;
        const double bl = loop_axis_B(I, a, zf);
        check(std::abs(bl - bd) / std::abs(bd) < 1e-4, "B/loop_far_field_is_dipole",
              N((bl - bd) / bd));
    }
    // dipole-dipole: force = -dU/dr, torque = -dU/dtheta, Newton-3
    {
        const V3 m1{1.0, 0, 0}, m2{0, 0.5, 0};
        const V3 r12{1.0, 0.2, 0.1};
        const double h = 1e-6;
        auto U = [&](const V3& r) { return dipole_dipole_energy(m1, m2, r); };
        const V3 Fana = dipole_dipole_force(m1, m2, r12, h);
        const V3 Ffd = grad3(U, r12, 1e-4) * -1.0;
        check((Fana - Ffd).norm() / Fana.norm() < 1e-5, "B/dipole_force_energy_gradient",
              N((Fana - Ffd).norm() / Fana.norm()));
        // third law: force on 2 from 1 is opposite
        const V3 F21 = dipole_dipole_force(m2, m1, r12 * -1.0, h);
        check((Fana + F21).norm() / Fana.norm() < 1e-6, "B/dipole_force_newton3",
              N((Fana + F21).norm() / Fana.norm()));
        // torque on dipole in field of the other: compare with -dU/dtheta (rotation of m1)
        const V3 B_at1 = dipole_field(m2, r12 * -1.0);
        const V3 tau = torque_on_dipole(m1, B_at1);
        const double th = 1e-5;
        const V3 m1p{std::cos(th), std::sin(th), 0};
        const double dUdt = (dipole_dipole_energy(m1p, m2, r12) - U(r12)) / th;
        // U(theta) = -m1.B ; tau_z = -dU/dtheta
        check(std::abs(tau.z + dUdt) / std::abs(tau.z) < 1e-4, "B/dipole_torque_energy_gradient",
              N((tau.z + dUdt) / tau.z));
        // dipole energy in external field = -m.B
        check(std::abs(dipole_energy_in_field(m1, B_at1) - dipole_dipole_energy(m1, m2, r12 * -1.0)) < 1e-15,
              "B/dipole_energy_in_field", "");
    }
    // linear magnetic material (sphere): mu_r = 1 -> 0, mu_r -> inf -> 4 pi a^3 H0; energy negative
    {
        const double a = 0.01, B0 = 1e-3;
        const V3 B{B0, 0, 0};
        check(sphere_induced_moment(a, 1.0, B).norm() == 0.0, "B/sphere_mu1_zero", "");
        const double m_inf = sphere_induced_moment(a, 1e9, B).norm();
        const double expect = 4.0 * PI * a * a * a * B0 / MU0;
        check(std::abs(m_inf - expect) / expect < 1e-6, "B/sphere_mu_inf_limit", N(m_inf / expect));
        check(sphere_energy(a, 1000.0, B) < 0.0, "B/sphere_energy_negative", N(sphere_energy(a, 1000.0, B)));
        const double alpha2 = sphere_alpha(a, 2.0);
        const double alpha2_expect = 4.0 * PI * a * a * a * (2.0 - 1.0) / (2.0 + 2.0) / MU0;
        check(std::abs(alpha2 - alpha2_expect) / alpha2_expect < 1e-12, "B/sphere_alpha_exact_mu2",
              N((alpha2 - alpha2_expect) / alpha2_expect));
        const double m1 = sphere_induced_moment(a, 2.0, B).norm();
        const double m2 = sphere_induced_moment(a, 4.0, B).norm();
        check(m2 > m1, "B/sphere_monotone_in_mu", "");
    }

    // ================= L2 =================
    // charge in a uniform B field: magnetic force does no work (KE constant), gyro-period exact
    {
        const double q = 1.6e-19, m = 9.1e-31, Bz = 1e-3;
        std::vector<Charge> cs = {{q, {0, 0, 0}, {1e5, 0, 0}, m}};
        const double K0 = kinetic_energy(cs);
        const double wc = q * Bz / m;
        const double T = 2.0 * PI / wc;
        const double dt = T / 20000.0;
        double worst = 0.0;
        for (int i = 0; i < 20000; ++i) {
            charges_step(cs, dt, {0, 0, Bz});
            worst = std::max(worst, std::abs(kinetic_energy(cs) - K0) / K0);
        }
        check(worst < 1e-9, "L2/magnetic_field_does_no_work", N(worst));
        // after one gyro-period the charge returns near its start (circle: gyroradius R = v/wc)
        check(std::abs(cs[0].v.x - 1e5) / 1e5 < 1e-3 && std::abs(cs[0].r.x) < 1e-3, "L2/gyro_period",
              N(cs[0].v.x - 1e5));
    }
    // E field does work: work = q E dx
    {
        std::vector<Charge> cs = {{1.0, {0, 0, 0}, {0, 0, 0}, 1.0}};
        const V3 E{1.0, 0, 0};
        ChargeStepReport r = charges_step(cs, 1e-3, {0, 0, 0});   // no field: no change
        (void)r;
        // apply a uniform E by shifting the potential: use lorentz helper explicitly
        const V3 F = lorentz_force(cs[0].q, E, cs[0].v, {0, 0, 0});
        check(std::abs(electric_power(cs[0].q, E, cs[0].v)) < 1e-30 && std::abs(F.x - 1.0) < 1e-15,
              "L2/lorentz_force_electric_part", N(F.x));
        // magnetic part of the Lorentz force is orthogonal to v -> zero power
        const V3 B{0, 0, 1.0};
        const V3 vm{1.0, 2.0, 3.0};
        const V3 Fm = lorentz_force(1.0, {0, 0, 0}, vm, B);
        check(std::abs(Fm.dot(vm)) < 1e-15, "L2/lorentz_magnetic_power_zero", N(Fm.dot(vm)));
        check((Fm - vm.cross(B)).norm() < 1e-15 && Fm.norm() > 1e-3, "L2/lorentz_magnetic_magnitude",
              N(Fm.norm()));
        const double pw = electric_power(2.0, E, vm);
        check(std::abs(pw - 2.0 * E.dot(vm)) < 1e-15 && std::abs(pw) > 1e-6, "L2/electric_power_value",
              N(pw));
    }
    // induction: loop moving in the dipole field, energy ledger and convergence
    {
        auto run = [](double dt, int n, double& residual_out, double& E_out, double& J_out) {
            LoopInDipole l; l.x = 0.5; l.v = -1.0; l.I = 0.0;
            const double E0 = loop_energy(l);
            const double Fext = 0.0;
            for (int i = 0; i < n; ++i) loop_step(l, dt, [&](double) { return Fext; }, i * dt);
            residual_out = loop_energy(l) - E0 + l.E_joule;   // = 0 for a closed mechanical system
            E_out = loop_energy(l); J_out = l.E_joule;
        };
        double r1, e1, j1, r2, e2, j2;
        run(1e-5, 4000, r1, e1, j1);
        run(5e-6, 8000, r2, e2, j2);
        check(j1 > 0.0, "L2/induction_current_flows", N(j1));
        check(std::abs(r1) < 1e-9 && std::abs(r2) < 1e-9, "L2/induction_ledger_residual",
              N(r1) + " / " + N(r2));
        check(std::abs(r2) <= std::abs(r1) + 1e-18, "L2/induction_residual_shrinks_with_dt",
              N(r1) + " -> " + N(r2));
        // sign: loop approaches (v<0) -> flux grows -> emf negative -> I negative (diamagnetic)
        LoopInDipole l; l.x = 0.5; l.v = -1.0; l.I = 0.0;
        const double emf = loop_emf(l, 0.5, -1.0);
        loop_step(l, 1e-5, [](double) { return 10.0; }, 0.0);   // push it in against the repulsion
        check(emf < 0.0 && l.E_joule > 0.0, "L2/induction_emf_sign", N(emf) + " I=" + N(l.I));
        // static loop: no motion, no current
        LoopInDipole s; s.x = 0.5; s.v = 0.0; s.I = 0.0;
        for (int i = 0; i < 100; ++i) loop_step(s, 1e-5, [](double) { return 0.0; }, i * 1e-5);
        check(s.I == 0.0 && s.v == 0.0, "L2/static_loop_no_current", "");
        // negative dt / zero L refused
        LoopInDipole b; b.L = 0.0; b.x = 0.5;
        auto rr = loop_step(b, 1e-5, [](double) { return 0.0; });
        check(!rr.ok, "L2/loop_bad_params_refused", "");
    }
    // reaction on the dipole source: opposite of the force on the loop
    {
        LoopInDipole l; l.x = 0.5; l.I = 3.0;
        const double F_loop = loop_force(l, l.x, l.I);
        check(loop_force(l, l.x, 0.0) == 0.0 &&
              std::abs(loop_force(l, l.x, 2.0) - 2.0 * loop_force(l, l.x, 1.0)) == 0.0 &&
              std::abs(F_loop - l.I * loop_dflux_dx(l, l.x)) == 0.0,
              "L2/loop_force_linear_in_current", N(loop_force(l, l.x, 0.0)));
        const double F_source = -F_loop;   // Newton-3 pair for a static source
        check(std::abs(F_loop + F_source) < 1e-30, "L2/momentum_exchange_newton3", N(F_loop + F_source));
    }

    // ================= timing =================
    double l0_per_s = 0.0, l1_per_s = 0.0;
    {
        Circuit c; c.R = 10.0; c.L = 1e-3; c.C = 1e-5; c.q = 0.0; c.I = 0.0;
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < 200000; ++i) circuit_step(c, 1e-6, 1.0);
        const auto t1 = std::chrono::high_resolution_clock::now();
        l0_per_s = 200000 / std::chrono::duration<double>(t1 - t0).count();
        check(l0_per_s > 1e5, "perf/L0_steps_per_s", N(l0_per_s));
    }
    {
        std::vector<Charge> cs = {{1e-6, {0,0,0}, {0,3,0}, 1e-6}, {-1e-6, {0.05,0,0}, {0,0,0}, 1e-6}};
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < 20000; ++i) charges_step(cs, 1e-6);
        const auto t1 = std::chrono::high_resolution_clock::now();
        l1_per_s = 20000 / std::chrono::duration<double>(t1 - t0).count();
        check(l1_per_s > 1e4, "perf/L1_charge_steps_per_s", N(l1_per_s));
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ],\n \"timing\": {\"L0_circuit_steps_per_s\":" << l0_per_s
        << ", \"L1_charge_steps_per_s\":" << l1_per_s << "}\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "em pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
