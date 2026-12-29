// ANALYTIC-ADVANCE · universal analytic / semi-analytic advancement of independent
// (or weakly coupled) physical processes.  C++20, header-only, no dependencies.
//
// Every operator is a closed-form (or controlled-approximation) evolution of a small state
// over WORLD time.  The mechanism never accelerates physics: `advance()` consumes exactly
// the requested amount of world time (dt_advanced <= dt_world); it only replaces a number
// of small numerical steps by one exact step.
//
// Operator concept:
//   bool admissible(const S&, double tol, std::string& why) const;
//   double max_horizon(const S&, double tol) const;      // largest dt with error <= tol
//   double wake_time(const S&) const;                    // time to leave the admissible domain (INF = never)
//   void apply(S&, double dt) const;
//   double error_bound(const S& before, double dt) const;
//   double conservation_drift(const S& before, const S& after) const;
//
// CLOUD-LAB-CAMPAIGN-2.  Production is NOT modified by this header.

#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace aa {

inline constexpr double kInf = std::numeric_limits<double>::infinity();

struct StepReport {
    bool applied = false;
    std::string reason = "ok";
    double dt_world = 0.0;        // world seconds requested by the caller
    double dt_advanced = 0.0;     // world seconds actually covered analytically
    double error_bound = 0.0;
    double conserved_drift = 0.0;
    bool woke = false;            // the state left the admissible domain before dt_world
    bool interrupted = false;     // an external event / dependency changed during the step
};

// Optional interrupt predicate: return true to stop the analytic step (external event).
struct NoInterrupt {
    bool operator()() const { return false; }
};

template <class Op, class S, class Interrupt = NoInterrupt>
StepReport advance(const Op& op, S& s, double dt_world, double tol, Interrupt&& interrupt = Interrupt{}) {
    StepReport r;
    r.dt_world = dt_world;
    if (!(dt_world > 0.0) || !std::isfinite(dt_world)) { r.reason = "nonpositive_dt"; return r; }
    if (!std::isfinite(tol) || tol <= 0.0) { r.reason = "bad_tolerance"; return r; }
    if (interrupt()) { r.interrupted = true; r.reason = "interrupted"; return r; }
    std::string why;
    if (!op.admissible(s, tol, why)) { r.reason = "not_admissible:" + why; return r; }
    const double hmax = op.max_horizon(s, tol);
    const double wake = op.wake_time(s);
    double dt = std::min(dt_world, std::min(hmax, wake));
    if (!(dt > 0.0) || !std::isfinite(dt)) { r.reason = "zero_horizon"; return r; }
    const S before = s;
    op.apply(s, dt);
    r.applied = true;
    r.dt_advanced = dt;
    r.woke = (wake <= dt_world) && std::isfinite(wake);
    r.error_bound = op.error_bound(before, dt);
    r.conserved_drift = op.conservation_drift(before, s);
    r.reason = r.woke ? "ok:woke" : "ok";
    return r;
}

// ============================================================================ 1. viscous film
// dv/dt = -gamma v, dx/dt = v.   Exact.  Kinetic energy lost goes to internal energy.
struct FilmState {
    double vx = 0.0, vy = 0.0;
    double x = 0.0, y = 0.0;
    double mass_kg = 1.0;
    double internal_energy_J = 0.0;
};

struct ViscousFilm {
    double gamma = 1.0;        // 1/s
    double v_cutoff = 1.0;     // m/s: above this the film model is not valid
    bool admissible(const FilmState& s, double tol, std::string& why) const {
        (void)tol;
        if (!(gamma > 0.0)) { why = "gamma_nonpositive"; return false; }
        const double v = std::sqrt(s.vx * s.vx + s.vy * s.vy);
        if (v > v_cutoff) { why = "speed_above_linear_regime"; return false; }
        return true;
    }
    double max_horizon(const FilmState& s, double tol) const {
        (void)s;
        // exact solution: horizon is limited only by the tolerance on the residual speed
        return std::log(1.0 / std::max(tol, 1e-300)) / gamma;
    }
    double wake_time(const FilmState& s) const {
        const double v = std::sqrt(s.vx * s.vx + s.vy * s.vy);
        if (!(v > 0.0) || !(gamma > 0.0)) return kInf;
        return std::log(std::max(v, 1e-300) / 1e-12) / gamma;   // decays to 1e-12 m/s
    }
    void apply(FilmState& s, double dt) const {
        const double F = std::exp(-gamma * dt);
        const double d = (1.0 - F) / gamma;
        s.x += s.vx * d;
        s.y += s.vy * d;
        const double v2 = s.vx * s.vx + s.vy * s.vy;
        s.internal_energy_J += 0.5 * s.mass_kg * v2 * (1.0 - F * F);
        s.vx *= F;
        s.vy *= F;
    }
    double error_bound(const FilmState&, double) const { return 0.0; }   // exact
    double conservation_drift(const FilmState& b, const FilmState& a) const {
        const double E0 = 0.5 * b.mass_kg * (b.vx * b.vx + b.vy * b.vy) + b.internal_energy_J;
        const double E1 = 0.5 * a.mass_kg * (a.vx * a.vx + a.vy * a.vy) + a.internal_energy_J;
        return std::abs(E1 - E0);
    }
};

// ============================================================================ 2. Newton cooling
struct ThermalState {
    double T = 300.0;
    double mass_kg = 1.0;
    double c_J_per_kgK = 4180.0;
    double internal_energy_J = 0.0;
    double heat_to_env_J = 0.0;      // explicit channel
};

struct NewtonCooling {
    double k = 0.01;              // 1/s
    double T_env = 293.15;
    double T_min = 273.15, T_max = 373.15;   // admissible phase window
    bool admissible(const ThermalState& s, double tol, std::string& why) const {
        (void)tol;
        if (!(k > 0.0)) { why = "k_nonpositive"; return false; }
        if (s.T <= T_min || s.T >= T_max) { why = "temperature_outside_window"; return false; }
        return true;
    }
    double max_horizon(const ThermalState& s, double tol) const {
        (void)s;
        return std::log(1.0 / std::max(tol, 1e-300)) / k;
    }
    double wake_time(const ThermalState& s) const {
        if (s.T > T_env) {
            if (s.T <= T_min) return 0.0;
            return std::log((s.T - T_env) / std::max(T_min - T_env, 1e-300)) / k;
        } else if (s.T < T_env) {
            if (s.T >= T_max) return 0.0;
            return std::log((T_env - s.T) / std::max(T_env - T_max, 1e-300)) / k;
        }
        return kInf;
    }
    void apply(ThermalState& s, double dt) const {
        const double F = std::exp(-k * dt);
        const double Tn = T_env + (s.T - T_env) * F;
        const double dQ = s.mass_kg * s.c_J_per_kgK * (Tn - s.T);
        s.internal_energy_J += dQ;
        s.heat_to_env_J += -dQ;
        s.T = Tn;
    }
    double error_bound(const ThermalState&, double) const { return 0.0; }
    double conservation_drift(const ThermalState& b, const ThermalState& a) const {
        const double E0 = b.internal_energy_J + b.heat_to_env_J;
        const double E1 = a.internal_energy_J + a.heat_to_env_J;
        return std::abs(E1 - E0);
    }
};

// ============================================================================ 3. two-body heat exchange
struct TwoBodyThermal {
    double T1 = 400.0, T2 = 300.0;
    double C1 = 1000.0, C2 = 500.0;    // heat capacities J/K
};

struct TwoBodyHeat {
    double k12 = 0.5;   // W/K
    bool admissible(const TwoBodyThermal& s, double tol, std::string& why) const {
        (void)tol;
        if (!(k12 > 0.0)) { why = "k_nonpositive"; return false; }
        if (!(s.C1 > 0.0) || !(s.C2 > 0.0)) { why = "capacity_nonpositive"; return false; }
        return true;
    }
    double max_horizon(const TwoBodyThermal& s, double tol) const {
        const double lam = k12 * (1.0 / s.C1 + 1.0 / s.C2);
        return std::log(1.0 / std::max(tol, 1e-300)) / lam;
    }
    double wake_time(const TwoBodyThermal&) const { return kInf; }
    void apply(TwoBodyThermal& s, double dt) const {
        const double lam = k12 * (1.0 / s.C1 + 1.0 / s.C2);
        const double Teq = (s.C1 * s.T1 + s.C2 * s.T2) / (s.C1 + s.C2);
        const double F = std::exp(-lam * dt);
        s.T1 = Teq + (s.T1 - Teq) * F;
        s.T2 = Teq + (s.T2 - Teq) * F;
    }
    double error_bound(const TwoBodyThermal&, double) const { return 0.0; }
    double conservation_drift(const TwoBodyThermal& b, const TwoBodyThermal& a) const {
        return std::abs((b.C1 * b.T1 + b.C2 * b.T2) - (a.C1 * a.T1 + a.C2 * a.T2));
    }
};

// ============================================================================ 4. diffusion exchange
struct DiffusionState { double m1 = 1.0, m2 = 0.0; };

struct TwoCompartmentDiffusion {
    double k = 0.1;   // 1/s
    bool admissible(const DiffusionState& s, double tol, std::string& why) const {
        (void)s; (void)tol;
        if (!(k > 0.0)) { why = "k_nonpositive"; return false; }
        return true;
    }
    double max_horizon(const DiffusionState& s, double tol) const {
        (void)s;
        return std::log(1.0 / std::max(tol, 1e-300)) / (2.0 * k);
    }
    double wake_time(const DiffusionState&) const { return kInf; }
    void apply(DiffusionState& s, double dt) const {
        const double meq = 0.5 * (s.m1 + s.m2);
        const double F = std::exp(-2.0 * k * dt);
        const double d = (s.m1 - meq) * F;
        s.m1 = meq + d;
        s.m2 = meq - d;
    }
    double error_bound(const DiffusionState&, double) const { return 0.0; }
    double conservation_drift(const DiffusionState& b, const DiffusionState& a) const {
        return std::abs((b.m1 + b.m2) - (a.m1 + a.m2));
    }
};

// ============================================================================ 5. Maxwell stress relaxation
struct StressState { double sigma = 1.0; };

struct MaxwellRelaxation {
    double tau = 1.0;   // s
    bool admissible(const StressState&, double tol, std::string& why) const {
        (void)tol;
        if (!(tau > 0.0)) { why = "tau_nonpositive"; return false; }
        return true;
    }
    double max_horizon(const StressState&, double tol) const { return tau * std::log(1.0 / std::max(tol, 1e-300)); }
    double wake_time(const StressState&) const { return kInf; }
    void apply(StressState& s, double dt) const { s.sigma *= std::exp(-dt / tau); }
    double error_bound(const StressState&, double) const { return 0.0; }
    double conservation_drift(const StressState&, const StressState&) const { return 0.0; }  // dissipative
};

// ============================================================================ 6. RC discharge
struct RCState { double V = 1.0; double C = 1e-6; double R = 1e3; double dissipated_J = 0.0; };

struct RCDischarge {
    bool admissible(const RCState& s, double tol, std::string& why) const {
        (void)tol;
        if (!(s.C > 0.0) || !(s.R > 0.0)) { why = "nonpositive_rc"; return false; }
        return true;
    }
    double max_horizon(const RCState& s, double tol) const {
        return s.R * s.C * std::log(1.0 / std::max(tol, 1e-300));
    }
    double wake_time(const RCState&) const { return kInf; }
    void apply(RCState& s, double dt) const {
        const double tau = s.R * s.C;
        const double F = std::exp(-dt / tau);
        const double E0 = 0.5 * s.C * s.V * s.V;
        s.V *= F;
        const double E1 = 0.5 * s.C * s.V * s.V;
        s.dissipated_J += E0 - E1;
    }
    double error_bound(const RCState&, double) const { return 0.0; }
    double conservation_drift(const RCState& b, const RCState& a) const {
        const double E0 = 0.5 * b.C * b.V * b.V + b.dissipated_J;
        const double E1 = 0.5 * a.C * a.V * a.V + a.dissipated_J;
        return std::abs(E1 - E0);
    }
};

// ============================================================================ 7. damped oscillator
struct OscState { double x = 1.0, v = 0.0; };

struct DampedOscillator {
    double omega0 = 2.0;   // rad/s
    double zeta = 0.1;     // damping ratio (<1 underdamped)
    bool admissible(const OscState&, double tol, std::string& why) const {
        (void)tol;
        if (!(omega0 > 0.0)) { why = "omega0_nonpositive"; return false; }
        if (!(zeta >= 0.0) || !(zeta < 1.0)) { why = "not_underdamped"; return false; }
        return true;
    }
    double max_horizon(const OscState&, double tol) const {
        return std::log(1.0 / std::max(tol, 1e-300)) / (zeta * omega0 + 1e-300);
    }
    double wake_time(const OscState&) const { return kInf; }
    void apply(OscState& s, double dt) const {
        const double wd = omega0 * std::sqrt(1.0 - zeta * zeta);
        const double a = zeta * omega0;
        const double e = std::exp(-a * dt);
        const double c = std::cos(wd * dt), sn = std::sin(wd * dt);
        const double A = s.x;
        const double B = (s.v + a * s.x) / wd;
        const double xn = e * (A * c + B * sn);
        const double vn = e * ((-a * A + B * wd) * c + (-a * B - A * wd) * sn);
        s.x = xn; s.v = vn;
    }
    double error_bound(const OscState&, double) const { return 0.0; }
    double conservation_drift(const OscState&, const OscState&) const { return 0.0; }
};

}  // namespace aa
