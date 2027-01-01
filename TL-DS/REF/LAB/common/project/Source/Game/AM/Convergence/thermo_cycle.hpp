// THERMO-CYCLE v2 (C++20, header-only) · closed water/steam/piston loop
//
// State variables:  m_l, m_v (kg), T (K), x (m), v (m/s), U (J, fluid internal energy).
//   U  = m_total * c_l * (T - T0) + m_v * L0                (sensible + latent, NO piston KE)
//   T  = T0 + (U - m_v * L0) / (m_total * c_l)
//   p  = m_v * R_v * T / V ,  V = A * x
//   p_sat(T) = p0 * exp(-(L0/R_v) * (1/T - 1/T0))           (Clausius-Clapeyron, constant L0)
//
// ENERGY CHANNELS (all explicit, all signed, all cumulative in State):
//   Q_in   : heater -> fluid                       (+ into fluid)
//   Q_out  : fluid -> cooler                       (+ out of fluid)
//   W_gas  : fluid <-> piston KE                   (internal transfer, + = fluid -> piston)
//   W_ext  : piston -> external atmosphere         (+ out, ∫ p_ext A dx)
//   E_drag : piston -> environment reservoir       (+ out, ∫ drag * v0 * dx)
//   E_stop : piston KE -> stop/frame reservoir     (+ out, inelastic impact)
//   Q_stop : part of E_stop returned to the fluid as heat (only if stop_heat_to_fluid)
//
// GLOBAL LEDGER (exact, no artificial correction):
//   d(U + KE) = Q_in - Q_out - W_ext - E_drag - (E_stop - Q_stop)
//   closure() = (U+KE - (U0+KE0)) - (Q_in - Q_out - W_ext - E_drag - E_stop + Q_stop)  == 0
//
// NUMERICAL SCHEME (exact energy bookkeeping, no hidden sinks):
//   - heat: window guards refuse heat instead of clipping T (clipping T never creates energy)
//   - phase equilibrium at FIXED U, solved by hybrid Newton/bisection on m_v
//     (m_v = min(m_total, m_sat(T(U,m_v),V))); an energy floor caps evaporation at T_min
//   - mechanics: semi-implicit velocity update + trapezoid displacement
//       v1 = v0 + F dt / m_p ,  dx = 0.5 (v0 + v1) dt
//       => dKE = F dx exactly  =>  dKE = W_gas - W_ext - E_drag  (identity, test-verified)
//     W_gas = P A dx is debited from U exactly once
//   - stop: inelastic impact; arrival KE = 1/2 m v0^2 + F dx, booked to E_stop (or Q_stop)
//   - step that would leave the temperature window is REJECTED (ok=false), state unchanged
//
// CLOUD-LAB-CAMPAIGN-2.  No production code is modified.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

namespace thermo {

struct Params {
    double T0 = 293.15;             // reference temperature K
    double T_min = 273.15;          // lower admissible temperature K
    double T_max = 647.0;           // upper admissible temperature K (critical)
    double c_l = 4186.0;            // specific heat J/(kg K) (same for liquid and vapour: model simplification)
    double L0 = 2.26e6;             // latent heat J/kg at T0
    double R_v = 461.5;             // vapour gas constant J/(kg K)
    double p0 = 2339.0;             // saturation pressure at T0 (Pa)
    double piston_mass = 10.0;      // kg
    double piston_area = 0.01;      // m^2
    double p_ext = 101325.0;        // external (atmosphere) pressure Pa
    double x_min = 0.01, x_max = 1.0;   // piston stops, m
    double piston_drag = 0.0;       // N s/m (viscous piston drag)
    bool stop_heat_to_fluid = false; // true: KE at the stop returns to the fluid as heat (Q_stop)
};

struct State {
    // state
    double m_l = 0.0, m_v = 0.0;    // kg
    double T = 293.15;              // K (always consistent with U, m_v)
    double x = 0.1;                 // m
    double v = 0.0;                 // m/s
    double U = 0.0;                 // J, fluid internal energy = m*c_l*(T-T0) + m_v*L0 (no KE)

    // explicit cumulative energy channels (J)
    double Q_in = 0.0;              // heater -> fluid
    double Q_out = 0.0;             // fluid -> cooler
    double W_gas = 0.0;             // fluid -> piston (work by gas)
    double W_ext = 0.0;             // piston -> atmosphere (p_ext A dx)
    double E_drag = 0.0;            // piston -> environment (viscous dissipation)
    double E_stop = 0.0;            // piston KE -> stop/frame
    double Q_stop = 0.0;            // stop -> fluid heat (subset of E_stop, only if stop_heat_to_fluid)

    // heat refused by the window guards (never added to the state)
    double Q_rejected_hi = 0.0;     // heater heat refused at T_max
    double Q_rejected_lo = 0.0;     // cooler heat refused at T_min

    // phase-change bookkeeping
    double m_evap_total = 0.0, m_cond_total = 0.0;

    // diagnostics
    unsigned long long steps = 0;
};

// ------------------------------------------------------------------ helpers

inline double total_mass(const State& s) { return s.m_l + s.m_v; }
inline double volume(const Params& p, const State& s) { return p.piston_area * s.x; }
inline double ke(const Params& p, const State& s) { return 0.5 * p.piston_mass * s.v * s.v; }

// fluid internal energy implied by (m_total, m_v, T)
inline double fluid_energy(const Params& p, double m, double m_v, double T) {
    return m * p.c_l * (T - p.T0) + m_v * p.L0;
}

inline double temperature_from_U(const Params& p, double U, double m, double m_v) {
    if (!(m > 0.0)) return p.T0;
    return p.T0 + (U - m_v * p.L0) / (m * p.c_l);
}

inline double pressure(const Params& p, const State& s) {
    const double V = volume(p, s);
    if (!(V > 0.0) || !(s.m_v > 0.0)) return 0.0;
    return s.m_v * p.R_v * s.T / V;
}

inline double p_sat(const Params& p, double T) {
    if (!(T > 0.0)) return 0.0;
    return p.p0 * std::exp(-(p.L0 / p.R_v) * (1.0 / T - 1.0 / p.T0));
}

// saturated vapour mass (kg) that fits in volume V at temperature T (ideal gas, capped by m_tot)
inline double m_sat(const Params& p, double T, double V, double m_tot) {
    if (!(T > 0.0) || !(V > 0.0)) return 0.0;
    const double m = p_sat(p, T) * V / (p.R_v * T);
    return std::min(m, m_tot);
}

// total mechanical + internal energy of the system (fluid + piston)
inline double total_energy(const Params& p, const State& s) { return s.U + ke(p, s); }

// construct a consistent state from (m_l, m_v, T, x, v)
inline State make_state(const Params& p, double m_l, double m_v, double T, double x, double v = 0.0) {
    State s;
    s.m_l = m_l; s.m_v = m_v; s.T = T; s.x = x; s.v = v;
    s.U = fluid_energy(p, m_l + m_v, m_v, T);
    return s;
}

// temperature implied by the state's U and m_v (KE is NOT part of U)
inline double temperature_of(const Params& p, const State& s) {
    return temperature_from_U(p, s.U, total_mass(s), s.m_v);
}

// equilibrium vapour mass at FIXED U and V:
//   m_v = min(m_total, m_sat(T(U,m_v), V)),  T = T0 + (U - m_v L0)/(m c_l)
// phi(m) = m - m_sat is strictly increasing -> hybrid Newton / bisection.
inline double solve_phase(const Params& p, double U, double m_tot, double V, double guess, int* iters = nullptr) {
    if (!(m_tot > 0.0)) return 0.0;
    auto T_of = [&](double mv) { return temperature_from_U(p, U, m_tot, mv); };
    auto phi = [&](double mv) { return mv - m_sat(p, T_of(mv), V, m_tot); };
    if (phi(m_tot) <= 0.0) { if (iters) *iters = 0; return m_tot; }   // all vapour
    double lo = 0.0, hi = m_tot;
    double x = std::min(std::max(guess, 0.0), m_tot);
    int n = 0;
    for (; n < 100; ++n) {
        const double f = phi(x);
        if (std::abs(f) <= 1e-15 * m_tot) break;
        if (f < 0.0) lo = x; else hi = x;
        const double T = T_of(x);
        double ms = p_sat(p, T) * V / (p.R_v * T);
        double dms = 0.0;
        if (ms < m_tot) dms = ms * (p.L0 / (p.R_v * T * T) - 1.0 / T);   // d m_sat / dT
        const double fp = 1.0 + dms * (p.L0 / (m_tot * p.c_l));          // d phi / d m_v  (>= 1)
        double xn = x - f / fp;
        if (!(xn > lo && xn < hi)) xn = 0.5 * (lo + hi);
        x = xn;
    }
    if (iters) *iters = n;
    return x;
}

struct StepReport {
    double dm = 0.0;              // net change of m_v this step (kg): + evaporation, - condensation
    double dW_gas = 0.0;          // J, work by gas on the piston
    double W_ext = 0.0;           // J, work by piston on the atmosphere
    double E_drag = 0.0;          // J, viscous dissipation
    double E_stop = 0.0;          // J, KE absorbed at the stop
    double Q_in = 0.0, Q_out = 0.0;                 // J actually exchanged
    double Q_rejected_hi = 0.0, Q_rejected_lo = 0.0; // J refused by the window guards
    double Q_stop = 0.0;          // J, KE returned to the fluid (stop_heat_to_fluid)
    bool limited_by_energy = false;  // evaporation capped by the T_min energy floor
    bool clamped_piston = false;     // piston hit a stop
    bool out_of_window = false;      // step refused: it would leave [T_min, T_max]
    bool ok = true;
    std::string reason;
};

// Admissible-energy bounds of the temperature window at volume V:
//   U_floor = energy of the equilibrium state at T_min
//   U_ceil  = energy of the equilibrium state at T_max
struct Window {
    double m_v_floor = 0.0, m_v_ceil = 0.0;
    double U_floor = 0.0, U_ceil = 0.0;
};

inline Window window_of(const Params& p, const State& s) {
    Window w;
    const double V = volume(p, s);
    const double mt = total_mass(s);
    w.m_v_floor = m_sat(p, p.T_min, V, mt);
    w.m_v_ceil = m_sat(p, p.T_max, V, mt);
    w.U_floor = mt * p.c_l * (p.T_min - p.T0) + w.m_v_floor * p.L0;
    w.U_ceil = mt * p.c_l * (p.T_max - p.T0) + w.m_v_ceil * p.L0;
    return w;
}

// ------------------------------------------------------------------ main step

// One step of length dt.
//   Q_heater : heat offered by the heater this step (J, >= 0)
//   Q_cool   : heat offered to the cooler this step (J, >= 0)
inline StepReport step(Params p, State& s, double dt, double Q_heater, double Q_cool) {
    StepReport r;
    if (!(dt > 0.0) || !std::isfinite(dt)) { r.ok = false; r.reason = "bad_dt"; return r; }
    if (!(Q_heater >= 0.0) || !(Q_cool >= 0.0)) { r.ok = false; r.reason = "negative_heat"; return r; }
    if (!(s.m_l >= 0.0) || !(s.m_v >= 0.0)) { r.ok = false; r.reason = "negative_mass"; return r; }

    const State backup = s;   // a refused step leaves the state untouched
    auto refuse = [&](const char* why) {
        s = backup; r.ok = false; r.out_of_window = (why == std::string("out_of_window")); r.reason = why;
        return r;
    };

    const double mt = total_mass(s);
    if (!std::isfinite(mt) || !std::isfinite(s.U) || !std::isfinite(s.x) || !std::isfinite(s.v) ||
        !(s.x > 0 && p.piston_area > 0 && p.piston_mass > 0) ||
        !std::isfinite(Q_heater) || !std::isfinite(Q_cool)) return refuse("invalid_state");
    if (!(mt > 0.0)) return refuse("zero_mass");   // THERMO-X1: a massless "fluid" is not a state
    const double V = volume(p, s);
    Window w = window_of(p, s);

    // ---- 1. heat exchange with temperature-window guards (refuse heat, never clip T)
    // entry check: the state's implied temperature must be inside the window
    {
        const double T_in = temperature_from_U(p, s.U, mt, s.m_v);
        if (T_in > p.T_max) return refuse("state_above_window");
        if (T_in < p.T_min) return refuse("state_below_window");
    }

    const double qh = std::min(Q_heater, std::max(0.0, w.U_ceil - s.U));
    s.U += qh; s.Q_in += qh;
    r.Q_in = qh; r.Q_rejected_hi = Q_heater - qh;

    const double qc = std::min(Q_cool, std::max(0.0, s.U - w.U_floor));
    s.U -= qc; s.Q_out += qc;
    r.Q_out = qc; r.Q_rejected_lo = Q_cool - qc;

    // ---- 2. phase equilibrium at fixed U (latent heat is paid from the sensible part,
    //         so U does not change: no double debit)
    {
        const double mv0 = s.m_v;
        double mv = solve_phase(p, s.U, mt, V, s.m_v);
        // energy floor: cannot evaporate past T_min (T = T_min when capped)
        const double mv_cap = std::max(0.0, (s.U - mt * p.c_l * (p.T_min - p.T0)) / p.L0);
        if (mv > mv_cap) { mv = mv_cap; r.limited_by_energy = true; }
        mv = std::min(std::max(mv, 0.0), mt);
        s.m_v = mv; s.m_l = mt - mv;
        const double dm = mv - mv0;
        r.dm += dm;
        if (dm > 0.0) s.m_evap_total += dm; else s.m_cond_total += -dm;
        s.T = temperature_from_U(p, s.U, mt, s.m_v);
    }

    // ---- 3. mechanical step: semi-implicit velocity + trapezoid displacement
    const double P = (s.m_v > 0.0) ? (s.m_v * p.R_v * s.T / (p.piston_area * s.x)) : 0.0;
    const double A = p.piston_area;
    const double v0 = s.v;
    const double F = (P - p.p_ext) * A - p.piston_drag * v0;
    double v1 = v0 + F / p.piston_mass * dt;
    double dx = 0.5 * (v0 + v1) * dt;      // trapezoid: dKE = F*dx exactly
    double x1 = s.x + dx;

    if (x1 > p.x_max || x1 < p.x_min) {
        // the face (x_max if moving out, x_min if moving in)
        const double xstop = (x1 > p.x_max) ? p.x_max : p.x_min;
        const double dx_h = xstop - s.x;    // travel to the stop
        const double ke_arr = 0.5 * p.piston_mass * v0 * v0 + F * dx_h;
        if (ke_arr > 0.0) {
            // inelastic impact: arrival KE is absorbed by the stop (or returned as heat)
            dx = dx_h;
            r.E_stop = ke_arr;
            r.clamped_piston = true;
            v1 = 0.0;
            if (p.stop_heat_to_fluid) { r.Q_stop = ke_arr; }
        } else {
            // the piston turns around before reaching the stop: it stops where KE = 0
            dx = (F != 0.0) ? (-0.5 * p.piston_mass * v0 * v0 / F) : 0.0;
            // keep inside the interval
            if ((x1 > p.x_max && s.x + dx > p.x_max) || (x1 < p.x_min && s.x + dx < p.x_min))
                dx = xstop - s.x;
            v1 = 0.0;
            r.clamped_piston = false;
        }
        x1 = s.x + dx;
        x1 = std::min(std::max(x1, p.x_min), p.x_max);
    }

    // ---- 4. energy channels of the mechanical sub-step (exact discrete work)
    const double Wg = P * A * dx;                 // work by the gas
    const double Wext = p.p_ext * A * dx;         // work against the atmosphere
    const double Wd = p.piston_drag * v0 * dx;    // viscous dissipation (>0 while moving)

    // ---- 5. apply
    s.x = x1; s.v = v1;
    s.U -= Wg;
    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += Wd;
    r.dW_gas = Wg; r.W_ext = Wext; r.E_drag = Wd;
    if (p.stop_heat_to_fluid && r.Q_stop > 0.0) { s.U += r.Q_stop; s.Q_stop += r.Q_stop; }
    s.E_stop += r.E_stop;

    // ---- 6. phase equilibrium again after the mechanical temperature change
    {
        const double mv0 = s.m_v;
        const double Vn = volume(p, s);
        double mv = solve_phase(p, s.U, mt, Vn, s.m_v);
        const double T_test = temperature_from_U(p, s.U, mt, mv);
        if (T_test < p.T_min || T_test > p.T_max) return refuse("out_of_window");
        const double mv_cap = std::max(0.0, (s.U - mt * p.c_l * (p.T_min - p.T0)) / p.L0);
        if (mv > mv_cap) { mv = mv_cap; r.limited_by_energy = true; }
        mv = std::min(std::max(mv, 0.0), mt);
        s.m_v = mv; s.m_l = mt - mv;
        const double dm = mv - mv0;
        r.dm += dm;
        if (dm > 0.0) s.m_evap_total += dm; else s.m_cond_total += -dm;
        s.T = temperature_from_U(p, s.U, mt, s.m_v);
    }

    // ---- 7. accept only a state inside the window
    if (!(s.T >= p.T_min) || !(s.T <= p.T_max) || !std::isfinite(s.T)) {
        r.out_of_window = true;
        return refuse("out_of_window");
    }
    if (s.m_l < 0.0 || s.m_v < 0.0) return refuse("negative_mass");

    s.steps++;
    return r;
}

// ------------------------------------------------------------------ ledger

// Global ledger residual over an interval [s0, s]:
//   residual = (U+KE - (U0+KE0)) - (Q_in - Q_out - W_ext - E_drag - E_stop + Q_stop)
// Exact zeros are expected (no tolerance term is baked in).
inline double closure(const Params& p, const State& s0, const State& s) {
    const double dE = total_energy(p, s) - total_energy(p, s0);
    const double supplied = (s.Q_in - s0.Q_in) - (s.Q_out - s0.Q_out)
                          - (s.W_ext - s0.W_ext) - (s.E_drag - s0.E_drag)
                          - (s.E_stop - s0.E_stop) + (s.Q_stop - s0.Q_stop);
    return dE - supplied;
}

// component-wise ledger (for reports / double-counting checks)
struct Ledger {
    double dE_sys = 0.0;      // change of U + KE
    double dU = 0.0;          // change of fluid internal energy
    double dKE = 0.0;         // change of piston kinetic energy
    double Q_in = 0.0, Q_out = 0.0, W_ext = 0.0, E_drag = 0.0, E_stop = 0.0, Q_stop = 0.0;
    double W_gas = 0.0;
    double residual = 0.0;
};

inline Ledger ledger(const Params& p, const State& s0, const State& s) {
    Ledger L;
    L.dU = s.U - s0.U;
    L.dKE = ke(p, s) - ke(p, s0);
    L.dE_sys = L.dU + L.dKE;
    L.Q_in = s.Q_in - s0.Q_in; L.Q_out = s.Q_out - s0.Q_out;
    L.W_ext = s.W_ext - s0.W_ext; L.E_drag = s.E_drag - s0.E_drag;
    L.E_stop = s.E_stop - s0.E_stop; L.Q_stop = s.Q_stop - s0.Q_stop;
    L.W_gas = s.W_gas - s0.W_gas;
    L.residual = L.dE_sys - (L.Q_in - L.Q_out - L.W_ext - L.E_drag - L.E_stop + L.Q_stop);
    return L;
}

// identity of the mechanical sub-step:  dKE == W_gas - W_ext - E_drag  (+ E_stop boundary term)
// residual of the discrete work-energy theorem over an interval
inline double mech_identity_residual(const Params& p, const State& s0, const State& s) {
    const double dKE = ke(p, s) - ke(p, s0);
    const double dWg = s.W_gas - s0.W_gas;
    return dKE - (dWg - (s.W_ext - s0.W_ext) - (s.E_drag - s0.E_drag) - (s.E_stop - s0.E_stop));
}

}  // namespace thermo
