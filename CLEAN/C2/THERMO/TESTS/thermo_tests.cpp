// THERMO-CYCLE v2 · closed cycle tests (C++20)
// Exercises every energy channel explicitly and checks the exact discrete ledger.
#include "thermo_cycle.hpp"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <chrono>
using namespace thermo;
static int g_pass = 0, g_fail = 0;
static std::vector<std::string> g_rec;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream o; o.precision(6);
    o << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false") << ",\"detail\":\"" << detail << "\"}";
    g_rec.push_back(o.str());
}
static std::string N(double v) { std::ostringstream o; o.precision(6); o << v; return o.str(); }

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "thermo_results.json";
    Params p;
    p.piston_mass = 10.0; p.piston_area = 0.01; p.p_ext = 101325.0; p.piston_drag = 200.0;
    p.x_min = 0.01; p.x_max = 2.0;
    State s = make_state(p, 1.0, 0.0, 293.15, 0.1, 0.0);
    const State s0 = s;
    const double m0 = total_mass(s);

    // ---- main cycle: heat 300 s at 2000 W, then cool 300 s at 1000 W, dt = 1e-4
    const double dt = 1e-4;
    const int heat_steps = int(300.0 / dt), cool_steps = int(300.0 / dt);
    double maxP = 0, maxT = 0, maxX = 0;
    int limited = 0, clamped = 0, refused = 0;
    for (int i = 0; i < heat_steps + cool_steps; ++i) {
        const double Qh = (i < heat_steps) ? 2000.0 * dt : 0.0;
        const double Qc = (i >= heat_steps) ? 1000.0 * dt : 0.0;
        StepReport r = step(p, s, dt, Qh, Qc);
        if (!r.ok) { ++refused; continue; }
        if (r.limited_by_energy) ++limited;
        if (r.clamped_piston) ++clamped;
        maxP = std::max(maxP, pressure(p, s));
        maxT = std::max(maxT, s.T);
        maxX = std::max(maxX, s.x);
    }
    check(std::abs(total_mass(s) - m0) < 1e-12, "mass/conserved", N(total_mass(s) - m0));
    const double cl = closure(p, s0, s);
    check(std::abs(cl) < 1e-9 * std::max(1.0, std::abs(s.Q_in)), "energy/closure", N(cl));
    check(refused == 0, "energy/no_step_refused_in_cycle", N(refused));
    check(s.W_gas > 0.0, "work/positive_during_expansion", N(s.W_gas));
    check(s.m_evap_total > 0.0 && s.m_cond_total > 0.0, "phase/evaporation_and_condensation_happened",
          "evap=" + N(s.m_evap_total) + " cond=" + N(s.m_cond_total));
    check(s.m_l >= 0.0 && s.m_v >= 0.0, "phase/non_negative_masses", "");
    check(maxP > p.p_ext && maxX > 0.1, "pressure/piston_moved", "maxP=" + N(maxP) + " maxX=" + N(maxX));
    check(maxT > 293.15 && maxT <= p.T_max, "temperature/rises_within_window", N(maxT));
    check(std::abs(s.T - temperature_from_U(p, s.U, total_mass(s), s.m_v)) < 1e-12, "state/T_consistent_with_U", "");
    {
        const double P = pressure(p, s);
        const double expect = s.m_v * p.R_v * s.T / volume(p, s);
        check(std::abs(P - expect) < 1e-9, "state/pressure_consistent", N(P - expect));
    }

    // ---- latent heat: single debit, U does not change in the phase step itself
    {
        Params q = p; State a = make_state(q, 1.0, 0.0, 373.15, 0.1, 0.0);
        State b = a;
        const double U0 = a.U;
        StepReport r = step(q, b, 1e-6, 0.0, 0.0);
        if (r.ok && r.dm > 0 && !r.clamped_piston) {
            const double m = total_mass(b);
            const double dT_expect = (-(r.dm * q.L0) - r.dW_gas + r.Q_stop) / (m * q.c_l);
            const double dT = b.T - a.T;
            check(std::abs(dT - dT_expect) < 1e-6 * std::max(1.0, std::abs(dT_expect)),
                  "phase/latent_heat_single_debit", "dT=" + N(dT) + " expect=" + N(dT_expect));
            const double expect_dU = -(r.dW_gas - r.Q_stop);
            check(std::abs((b.U - U0) - expect_dU) < 1e-6 * std::max(1.0, std::abs(expect_dU)),
                  "phase/latent_energy_identity", "dU=" + N(b.U - U0) + " expect=" + N(expect_dU));
        } else {
            check(false, "phase/latent_heat_single_debit", "no evaporation probe step");
        }
    }
    // ---- evaporation limited by the energy floor at T_min
    {
        Params q = p; State c = make_state(q, 1.0, 0.0, 280.0, 0.1, 0.0);
        c.U = total_mass(c) * q.c_l * (q.T_min - q.T0) + 5.0;   // 5 J above the T_min floor
        c.T = temperature_from_U(q, c.U, total_mass(c), c.m_v);
        StepReport r = step(q, c, 1e-6, 0.0, 0.0);
        const double max_dm = 5.0 / q.L0;
        check(r.limited_by_energy && r.dm <= max_dm + 1e-12, "phase/evaporation_limited_by_energy",
              "dm=" + N(r.dm) + " max=" + N(max_dm));
        check(c.T >= q.T_min - 1e-9, "phase/state_admissible_after_limit", N(c.T));
    }
    // ---- state persists between steps: same snapshot -> same next state
    {
        State a = s, b = s;
        step(p, a, dt, 100.0, 0.0);
        step(p, b, dt, 100.0, 0.0);
        check(a.T == b.T && a.x == b.x && a.U == b.U && a.m_v == b.m_v, "state/persists_between_steps", "");
    }
    // ---- cooler on, locked piston: temperature and vapour fall
    {
        Params pl = p; pl.x_min = 0.3; pl.x_max = 0.3;
        State c = make_state(pl, 0.0, 0.0, 400.0, 0.3, 0.0);
        c.m_v = m_sat(pl, c.T, volume(pl, c), 1.0); c.m_l = 1.0 - c.m_v;
        c.U = fluid_energy(pl, 1.0, c.m_v, c.T);
        const double mv0 = c.m_v, T0 = c.T;
        for (int i = 0; i < 200000; ++i) step(pl, c, 1e-4, 0.0, 1000.0 * 1e-4);
        check(c.T < T0 && c.m_v < mv0 && c.m_l > 0.0, "cooling/temperature_and_vapour_fall",
              "T=" + N(c.T) + " mv=" + N(c.m_v));
    }
    // ---- saturation pressure monotone
    check(p_sat(p, 400.0) > p_sat(p, 350.0) && p_sat(p, 350.0) > p_sat(p, 300.0),
          "feedback/saturation_pressure_monotone", "");

    // ================= mechanism tests (explicit channels) =================
    // (1) inelastic stop: arrival KE absorbed by the frame (E_stop), ledger closes
    {
        Params q = p; q.x_max = 0.5; q.piston_drag = 0.0; q.p_ext = 1e5;
        State c = make_state(q, 1.0, 0.0, 350.0, 0.49, 3.0);
        const State c0 = c;
        const double ke0 = 0.5 * q.piston_mass * c.v * c.v;
        StepReport r = step(q, c, 5e-3, 0.0, 0.0);
        const double ke_wall = ke0 + r.dW_gas - r.W_ext;   // arrival KE at the wall
        check(r.clamped_piston && c.v == 0.0 && c.x == 0.5 &&
              std::abs(r.E_stop - ke_wall) < 1e-6 * std::max(1.0, ke_wall),
              "mech/stop_absorbs_ke", "Estop=" + N(r.E_stop) + " expect=" + N(ke_wall));
        check(std::abs(closure(q, c0, c)) < 1e-9 * std::max(1.0, std::abs(c.E_stop)),
              "mech/stop_closure", N(closure(q, c0, c)));
        check(c.E_stop > 0.0 && c.Q_stop == 0.0, "mech/stop_frame_channel", N(c.E_stop));
    }
    // (1b) stop with stop_heat_to_fluid: the KE is returned to the fluid as heat
    {
        Params q = p; q.x_max = 0.5; q.piston_drag = 0.0; q.p_ext = 1e5; q.stop_heat_to_fluid = true;
        State c = make_state(q, 1.0, 0.0, 350.0, 0.49, 3.0);
        const State c0 = c;
        StepReport r = step(q, c, 5e-3, 0.0, 0.0);
        check(r.clamped_piston && c.Q_stop > 0.0 && c.Q_stop == r.E_stop &&
              std::abs(closure(q, c0, c)) < 1e-9 * std::max(1.0, c.Q_stop),
              "mech/stop_heat_to_fluid", "Qstop=" + N(c.Q_stop) + " closure=" + N(closure(q, c0, c)));
    }
    // (2) drag dissipation: booked to the environment reservoir E_drag, ledger closes
    {
        Params q = p; q.piston_drag = 500.0; q.x_max = 5.0;
        State c = make_state(q, 1.0, 0.0, 340.0, 0.2, 1.0);
        const State c0 = c;
        for (int i = 0; i < 20000; ++i) step(q, c, 1e-4, 0.0, 0.0);
        const double sc = closure(q, c0, c);
        check(c.E_drag > 0.0 && std::abs(sc) < 1e-9 * std::max(1.0, c.E_drag),
              "mech/drag_channel_closure", "Edrag=" + N(c.E_drag) + " closure=" + N(sc));
    }
    // (3) external pressure work: W_ext explicit, ledger closes
    {
        Params q = p; q.p_ext = 5e5; q.piston_drag = 0.0; q.x_max = 5.0;
        State c = make_state(q, 1.0, 0.0, 500.0, 0.2, 0.0);
        const State c0 = c;
        for (int i = 0; i < 20000; ++i) step(q, c, 1e-4, 0.0, 0.0);
        const double sc = closure(q, c0, c);
        check(c.W_ext > 0.0 && std::abs(sc) < 1e-9 * std::max(1.0, c.W_ext),
              "mech/external_work_recorded", "Wext=" + N(c.W_ext) + " closure=" + N(sc));
    }
    // (4) cooling floor at T_min: the refused heat is not energy, closure holds
    {
        Params q = p; q.x_min = 0.3; q.x_max = 0.3;
        State c = make_state(q, 1.0, 0.0, 300.0, 0.3, 0.0);
        const State c0 = c;
        StepReport r = step(q, c, 1.0, 0.0, 1e9);
        check(c.T >= q.T_min - 1e-9 && std::abs(c.T - q.T_min) < 1e-6, "mech/tmin_cooling_floor", N(c.T));
        check(r.Q_rejected_lo > 0.0 && std::abs(closure(q, c0, c)) < 1e-9 * std::max(1.0, std::abs(c.Q_out)),
              "mech/tmin_cooling_closure", "rej=" + N(r.Q_rejected_lo) + " closure=" + N(closure(q, c0, c)));
    }
    // (5) T_min floor with vapour present: condensation warms, nothing is injected
    {
        Params q = p; q.x_min = 0.3; q.x_max = 0.3;
        State c = make_state(q, 1.0, 0.0, 300.0, 0.3, 0.0);
        c.m_v = m_sat(q, c.T, volume(q, c), 1.0); c.m_l = 1.0 - c.m_v;
        c.U = fluid_energy(q, 1.0, c.m_v, c.T);
        const State c0 = c;
        double minT = 1e9;
        for (int i = 0; i < 100000; ++i) { step(q, c, 1e-3, 0.0, 5.0); minT = std::min(minT, c.T); }
        const double sc = closure(q, c0, c);
        check(minT >= q.T_min - 1e-9 && std::abs(sc) < 1e-9 * std::max(1.0, std::abs(c.Q_out)),
              "mech/tmin_with_vapour_no_energy_creation", "minT=" + N(minT) + " closure=" + N(sc));
    }
    // (6) expansion that would leave the window is refused: state unchanged, no energy created
    {
        Params q = p; q.x_max = 100.0; q.x_min = 0.01; q.piston_drag = 0.0; q.p_ext = 0.0;
        State c = make_state(q, 1.0, 0.0, 274.0, 0.2, 5.0);
        const State c0 = c;
        int refused = 0; double minT = 1e9;
        State c_before_refusal = c;
        for (int i = 0; i < 100000 && refused == 0; ++i) {
            const State prev = c;
            StepReport r = step(q, c, 1e-3, 0.0, 0.0);
            if (!r.ok) { ++refused; c_before_refusal = prev; check(r.out_of_window, "mech/oow_reason", r.reason); break; }
            minT = std::min(minT, c.T);
        }
        check(refused == 1 && std::abs(c.U - c_before_refusal.U) < 1e-12 && std::abs(c.x - c_before_refusal.x) < 1e-12
              && c.T == c_before_refusal.T,
              "mech/out_of_window_refused_state_unchanged", "refused=" + N(refused) + " minT=" + N(minT));
        check(std::abs(closure(q, c0, c)) < 1e-9 * std::max(1.0, std::abs(c.Q_in)), "mech/out_of_window_closure", N(closure(q, c0, c)));
    }
    // (7) T_max cap: heater heat above the window is refused (Q_rejected_hi), T stays in window
    {
        Params q = p; q.x_min = 0.3; q.x_max = 0.3;
        State c = make_state(q, 1.0, 0.0, 600.0, 0.3, 0.0);
        c.m_v = m_sat(q, c.T, volume(q, c), 1.0); c.m_l = 1.0 - c.m_v;
        c.U = fluid_energy(q, 1.0, c.m_v, c.T);
        const State c0 = c;
        StepReport r = step(q, c, 1.0, 1e9, 0.0);
        const double sc = closure(q, c0, c);
        check(c.T <= q.T_max + 1e-9 && r.Q_rejected_hi > 0.0 && r.ok &&
              std::abs(sc) < 1e-9 * std::max(1.0, std::abs(c.Q_in)),
              "mech/tmax_refuses_excess", "T=" + N(c.T) + " rej=" + N(r.Q_rejected_hi) + " closure=" + N(sc));
    }
    // (8) phase equilibrium consistency after an unconstrained step
    {
        Params q = p; q.x_min = 0.01; q.x_max = 0.01;
        State c = make_state(q, 1.0, 0.0, 380.0, 0.01, 0.0);
        for (int i = 0; i < 100; ++i) step(q, c, 1e-4, 0.0, 0.0);
        const double meq = m_sat(q, c.T, volume(q, c), total_mass(c));
        check(std::abs(c.m_v - meq) <= 1e-6 * std::max(1e-9, meq) + 1e-12, "phase/equilibrium_consistent",
              "mv=" + N(c.m_v) + " meq=" + N(meq));
    }
    // (8b) after a moving-piston step the state is re-equilibrated at the new T,V
    {
        Params q = p; q.x_min = 0.01; q.x_max = 2.0; q.piston_drag = 0.0;
        State c = make_state(q, 1.0, 0.0, 400.0, 0.1, 5.0);   // expanding, hot
        StepReport r = step(q, c, 1e-4, 0.0, 0.0);
        const double meq = m_sat(q, c.T, volume(q, c), total_mass(c));
        const double Tv = temperature_from_U(q, c.U, total_mass(c), c.m_v);
        check(r.ok && std::abs(c.T - Tv) < 1e-12 &&
              (std::abs(c.m_v - meq) <= 1e-6 * std::max(1e-9, meq) + 1e-12 || r.limited_by_energy),
              "phase/post_mechanics_requilibrium", "mv=" + N(c.m_v) + " meq=" + N(meq));
    }
    // (9) cycle battery: closure over initial conditions, reservoir size, p_ext, flux, dt
    {
        double worst = 0.0; int nbad = 0; int ncase = 0;
        const double dts[] = {1e-3, 2e-3};
        const double pexts[] = {5e4, 101325.0, 4e5};
        const double masses[] = {0.2, 1.0, 5.0};
        const double hflows[] = {500.0, 2000.0};
        for (double dtv : dts) for (double pe : pexts) for (double mm : masses) for (double hf : hflows) {
            Params q = p; q.p_ext = pe; q.piston_drag = 200.0; q.x_min = 0.01; q.x_max = 2.0;
            State c = make_state(q, mm, 0.0, 293.15, 0.1, 0.0);
            const State c0 = c;
            const int nh = int(20.0 / dtv), nc = int(20.0 / dtv);
            for (int i = 0; i < nh + nc; ++i) {
                const double Qh = (i < nh) ? hf * dtv : 0.0;
                const double Qc = (i >= nh) ? 0.5 * hf * dtv : 0.0;
                step(q, c, dtv, Qh, Qc);
            }
            const double rel = std::abs(closure(q, c0, c)) / std::max(1.0, std::abs(c.Q_in));
            worst = std::max(worst, rel);
            if (!(rel < 1e-9) || c.T < q.T_min - 1e-9 || c.T > q.T_max + 1e-9) ++nbad;
            ++ncase;
        }
        check(nbad == 0, "cycle/battery_closure_36_configs", "cases=" + N(ncase) + " worst_rel=" + N(worst));
    }
    // (10) ledger component-wise double-counting check on the main cycle
    {
        const Ledger L = ledger(p, s0, s);
        const double expect_res = (s.U + ke(p, s)) - (s0.U + ke(p, s0))
                                - (s.Q_in - s0.Q_in - (s.Q_out - s0.Q_out) - (s.W_ext - s0.W_ext)
                                   - (s.E_drag - s0.E_drag) - (s.E_stop - s0.E_stop) + (s.Q_stop - s0.Q_stop));
        check(std::abs(L.residual - expect_res) < 1e-9 * std::max(1.0, std::abs(s.Q_in)) &&
              std::abs(L.Q_in - (s.Q_in - s0.Q_in)) < 1e-12 && std::abs(L.E_stop - s.E_stop) < 1e-12,
              "ledger/component_identity", "res=" + N(L.residual));
    }


    // ================= additional checks: negative, dt-invariance, analytic, perf =================
    {
        Params q = p;
        State c = make_state(q, 1.0, 0.0, 300.0, 0.3, 0.0);
        const State c0 = c;
        StepReport r = step(q, c, 0.0, 0.0, 0.0);
        check(!r.ok && r.reason == "bad_dt", "neg/zero_dt_refused", r.reason);
        r = step(q, c, 1e-3, -1.0, 0.0);
        check(!r.ok && r.reason == "negative_heat", "neg/negative_heat_refused", r.reason);
        r = step(q, c, 1e-3, 0.0, -1.0);
        check(!r.ok && r.reason == "negative_heat", "neg/negative_cool_refused", r.reason);
        check(c.U == c0.U && c.x == c0.x && c.m_v == c0.m_v && c.T == c0.T, "neg/refused_does_not_touch_state", "");
        State bad = make_state(q, 1.0, 0.0, 100.0, 0.3, 0.0);
        r = step(q, bad, 1e-3, 0.0, 0.0);
        check(!r.ok && r.reason == "state_below_window", "neg/state_below_window_refused", r.reason);
        State hot = make_state(q, 1.0, 0.0, 700.0, 0.3, 0.0);
        r = step(q, hot, 1e-3, 0.0, 0.0);
        check(!r.ok && r.reason == "state_above_window", "neg/state_above_window_refused", r.reason);
    }
    // dt-invariance of the discrete ledger: closure is exact (machine level) for every dt
    {
        double worst = 0.0;
        for (double dtv : {1e-4, 1e-3, 1e-2, 5e-2}) {
            Params q = p;
            State c = make_state(q, 1.0, 0.0, 305.0, 0.1, 0.0);
            const State c0 = c;
            const int nh = int(60.0 / dtv), nc = int(60.0 / dtv);
            for (int i = 0; i < nh + nc; ++i)
                step(q, c, dtv, (i < nh) ? 2500.0 * dtv : 0.0, (i >= nh) ? 1250.0 * dtv : 0.0);
            worst = std::max(worst, std::abs(closure(q, c0, c)) / std::max(1.0, std::abs(c.Q_in)));
        }
        check(worst < 1e-10, "dt/closure_exact_for_all_dt", N(worst));
    }
    // independent analytic reference: adiabatic reversible expansion of pure vapour
    //   U = m c_l (T-T0) + m L0, dU = -p dV  =>  T * V^(R_v/c_l) = const
    {
        Params q = p; q.piston_drag = 0.0; q.p_ext = 0.0; q.x_max = 50.0;
        q.piston_mass = 1.0e5;                             // quasi-static (huge inertia)
        State c = make_state(q, 0.0, 1e-3, 420.0, 0.5, 0.0);   // 1 g of vapour only
        const double gam = q.R_v / q.c_l;
        const double K0 = c.T * std::pow(volume(q, c), gam);
        for (int i = 0; i < 20000; ++i) step(q, c, 1e-3, 0.0, 0.0);
        const double K1 = c.T * std::pow(volume(q, c), gam);
        check(std::abs(c.m_v - 1e-3) < 1e-12, "analytic/vapour_only_stays_vapour", N(c.m_v));
        check(std::abs(K1 - K0) / K0 < 5e-2, "analytic/adiabatic_TV_gamma",
              "rel=" + N((K1 - K0) / K0));
    }
    // determinism, bitwise
    {
        Params q = p;
        State a = make_state(q, 1.0, 0.0, 300.0, 0.1, 0.0), b = a;
        for (int i = 0; i < 20000; ++i) { step(q, a, 1e-4, 0.2, 0.0); step(q, b, 1e-4, 0.2, 0.0); }
        check(a.U == b.U && a.x == b.x && a.m_v == b.m_v && a.T == b.T, "determinism/bitwise", "");
    }
    // performance
    double steps_per_s = 0.0;
    {
        Params q = p;
        State c = make_state(q, 1.0, 0.0, 300.0, 0.1, 0.0);
        const auto t0 = std::chrono::high_resolution_clock::now();
        const int n = 200000;
        for (int i = 0; i < n; ++i) step(q, c, 1e-3, 2.0, 0.0);
        const auto t1 = std::chrono::high_resolution_clock::now();
        steps_per_s = n / std::chrono::duration<double>(t1 - t0).count();
        check(steps_per_s > 1e4, "perf/steps_per_second", N(steps_per_s));
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ],\n \"cycle\": {\"T_final\":" << s.T << ", \"x_final\":" << s.x << ", \"m_v\":" << s.m_v
        << ", \"m_l\":" << s.m_l << ", \"Q_in\":" << s.Q_in << ", \"Q_out\":" << s.Q_out
        << ", \"W_gas\":" << s.W_gas << ", \"W_ext\":" << s.W_ext << ", \"E_drag\":" << s.E_drag
        << ", \"E_stop\":" << s.E_stop << ", \"Q_stop\":" << s.Q_stop
        << ", \"m_evap_total\":" << s.m_evap_total << ", \"m_cond_total\":" << s.m_cond_total
        << ", \"maxP\":" << maxP << ", \"maxT\":" << maxT << ", \"maxX\":" << maxX
        << ", \"limited_steps\":" << limited << ", \"clamped_steps\":" << clamped
        << ", \"steps_per_s\":" << steps_per_s
        << ", \"refused_steps\":" << refused << ", \"energy_closure\":" << cl
        << ", \"steps\":" << s.steps << "},\n \"perf\": {\"steps_per_s\": " << steps_per_s
        << ", \"sizeof_state\": " << sizeof(State) << "}\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "thermo pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
