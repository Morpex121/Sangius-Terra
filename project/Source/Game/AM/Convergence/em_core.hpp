// ELECTROMAGNETIC-CORE · minimal, transferable C++20 core (header-only)
//
// Levels of approximation (kept strictly separated):
//   L0  lumped electrical circuits: R, L, C, voltage source, charge/current state,
//       Joule heat, magnetic (inductor) and electric (capacitor) stored energy.
//   L1  quasistatic fields: electrostatics (Coulomb, superposition, energy),
//       magnetostatics (Biot-Savart, current loops, magnetic dipoles, dipole-dipole
//       energy/force/torque), linear magnetic material (sphere, Clausius-Mossotti).
//   L2  coupled: Lorentz force F = q(E + v x B), Joule heating, Faraday induction for a
//       moving loop in a dipole field with mechanical coupling (force = I dPhi/dx),
//       explicit energy exchange: mechanical <-> electrical <-> field <-> external sources.
//
// There is NO Maxwell solver.  No fictitious field momentum is introduced; momenta are
// exchanged between matter and the (fixed) field sources, and the recoil is reported as a
// reaction on the source (Newton's third law pair).
//
// Energy ledger: every channel is explicit and cumulative; the residual is the
// discretisation error only (never patched).  For L0 the scheme is an implicit
// trapezoid, which makes the ledger exact to machine precision.
//
// CLOUD-LAB-CAMPAIGN-2.  No production code is modified.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace em {

// ------------------------------------------------------------------ vector
struct V3 {
    double x = 0.0, y = 0.0, z = 0.0;
    V3() = default;
    V3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double s) const { return {x * s, y * s, z * s}; }
    V3 operator/(double s) const { return {x / s, y / s, z / s}; }
    V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    V3& operator-=(const V3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    double dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
    V3 cross(const V3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double norm2() const { return x * x + y * y + z * z; }
    double norm() const { return std::sqrt(norm2()); }
};
inline V3 operator*(double s, const V3& v) { return v * s; }

constexpr double PI = 3.14159265358979323846;
constexpr double C0 = 299792458.0;
constexpr double MU0 = 4e-7 * PI;
constexpr double EPS0 = 1.0 / (MU0 * C0 * C0);
constexpr double K_E = 1.0 / (4.0 * PI * EPS0);   // Coulomb constant
constexpr double K_M = MU0 / (4.0 * PI);          // Biot-Savart constant

// ================================================================== L0: lumped circuit
// Series circuit:  V(t) -- R -- L -- C -- return
//   dq/dt = I ,  L dI/dt = V - R I - q/C
// Integrated with the implicit trapezoid (Crank-Nicolson) rule, for which the discrete
// energy identity is exact:
//   d(1/2 L I^2 + q^2/(2C)) = V I_mid dt - R I_mid^2 dt ,   I_mid = (I0+I1)/2.
struct Circuit {
    double R = 0.0, L = 0.0, C = 0.0;   // C <= 0 -> no capacitor ; L <= 0 -> no inductor
    double q = 0.0;                     // capacitor charge (C)
    double I = 0.0;                     // current (A)
    double E_source = 0.0;              // J, integral V I dt  (supplied by the source)
    double E_joule = 0.0;               // J, integral R I^2 dt (heat)
    double steps = 0;
};

inline double circuit_stored(const Circuit& c) {
    double e = 0.5 * c.L * c.I * c.I;
    if (c.C > 0.0) e += c.q * c.q / (2.0 * c.C);
    return e;
}

struct CircuitReport {
    double I_mid = 0.0;
    double dE_stored = 0.0;
    double dE_source = 0.0;
    double dE_joule = 0.0;
    double residual = 0.0;   // dE_stored - (dE_source - dE_joule) ; exact scheme -> 0
    bool ok = true;
};

inline CircuitReport circuit_step(Circuit& c, double dt, double Vsrc) {
    CircuitReport r;
    if (!(dt > 0.0)) { r.ok = false; return r; }
    const double E0 = circuit_stored(c);
    const double I0 = c.I, q0 = c.q;
    if (c.L > 0.0) {
        // unknowns q1, I1 :
        //   q1 = q0 + dt*(I0 + I1)/2
        //   I1 = I0 + dt/L * ( Vsrc - R*(I0+I1)/2 - (q0+q1)/(2C) )
        const double invC = (c.C > 0.0) ? 1.0 / c.C : 0.0;
        const double A = q0 + 0.5 * dt * I0;                 // q1 = A + dt/2 I1
        const double rhs = I0 + (dt / c.L) * (Vsrc - 0.5 * c.R * I0 - 0.5 * invC * (q0 + A));
        const double den = 1.0 + (dt / c.L) * (0.5 * c.R + 0.25 * dt * invC);
        const double I1 = rhs / den;
        const double q1 = A + 0.5 * dt * I1;
        r.I_mid = 0.5 * (I0 + I1);
        c.I = I1; c.q = q1;
    } else {
        // resistive / capacitive instant network: I = (Vsrc - q/C)/R (R > 0)
        if (!(c.R > 0.0)) { r.ok = false; return r; }
        const double invC = (c.C > 0.0) ? 1.0 / c.C : 0.0;
        // backward-Euler on q with I = (V - q/C)/R  (linear -> analytic)
        const double a = 1.0 + dt / (c.R * (c.C > 0.0 ? c.C : 1e300));
        const double q1 = (q0 + dt * Vsrc / c.R) / a;
        const double I1 = (Vsrc - invC * q1) / c.R;
        // Algebraic resistor current has no initial inductive memory.
        r.I_mid = I1;
        c.I = I1; c.q = q1;
    }
    const double E1 = circuit_stored(c);
    r.dE_stored = E1 - E0;
    r.dE_source = Vsrc * r.I_mid * dt;
    r.dE_joule = c.R * r.I_mid * r.I_mid * dt;
    r.residual = r.dE_stored - (r.dE_source - r.dE_joule);
    c.E_source += r.dE_source;
    c.E_joule += r.dE_joule;
    c.steps++;
    return r;
}

// ================================================================== L1: electrostatics
struct Charge {
    double q = 0.0;      // C
    V3 r, v;             // m, m/s
    double mass = 1.0;   // kg
};

inline V3 efield_point(const V3& r, const V3& src, double q) {
    const V3 d = r - src;
    const double r2 = d.norm2();
    if (!(r2 > 0.0)) return {};
    return d * (K_E * q / (r2 * std::sqrt(r2)));
}

inline double potential_of(const V3& r, const Charge& c) {
    const V3 d = r - c.r;
    const double R = d.norm();
    return (R > 0.0) ? K_E * c.q / R : 0.0;
}

inline V3 field_at(const V3& r, const std::vector<Charge>& cs) {
    V3 E;
    for (const auto& c : cs) E += efield_point(r, c.r, c.q);
    return E;
}

inline double potential_at(const V3& r, const std::vector<Charge>& cs) {
    double p = 0.0;
    for (const auto& c : cs) p += potential_of(r, c);
    return p;
}

// pairwise Coulomb force on charge i from charge j
inline V3 coulomb_force(const Charge& a, const Charge& b) {
    return efield_point(a.r, b.r, b.q) * a.q;
}

// total electrostatic energy: sum over pairs  K_E q_i q_j / |r_i - r_j|
inline double electrostatic_energy(const std::vector<Charge>& cs) {
    double U = 0.0;
    for (size_t i = 0; i < cs.size(); ++i)
        for (size_t j = i + 1; j < cs.size(); ++j) {
            const double R = (cs[i].r - cs[j].r).norm();
            if (R > 0.0) U += K_E * cs[i].q * cs[j].q / R;
        }
    return U;
}

// kinetic energy of the charge set
inline double kinetic_energy(const std::vector<Charge>& cs) {
    double K = 0.0;
    for (const auto& c : cs) K += 0.5 * c.mass * c.v.norm2();
    return K;
}

// Boris integrator for the Lorentz force F_i = q_i (E_i + v_i x B), with
//   E_i = Eext + sum_j K_E q_j (r_i - r_j)/|r_i-r_j|^3   and a uniform B = Bext.
// The Boris rotation is exact for the magnetic part: KE is conserved to round-off for
// any dt when E = 0 (the magnetic force does no work).  Only the electric part can
// change the energy: residual = d(KE + U_elec), expected O(dt^2) in the grid.
struct ChargeStepReport {
    double dU_elec = 0.0, dKE = 0.0, residual = 0.0;   // residual = d(KE + U_elec)
    bool ok = true;
};

inline ChargeStepReport charges_step(std::vector<Charge>& cs, double dt, const V3& Bext = {},
                                     const V3& Eext = {}) {
    ChargeStepReport r;
    if (!(dt > 0.0)) { r.ok = false; return r; }
    const size_t n = cs.size();
    const double Ue0 = electrostatic_energy(cs);
    const double K0 = kinetic_energy(cs);
    auto E_at = [&](size_t i) {
        V3 E = Eext;
        for (size_t j = 0; j < n; ++j) if (j != i) E += efield_point(cs[i].r, cs[j].r, cs[j].q);
        return E;
    };
    std::vector<V3> E(n);
    for (size_t i = 0; i < n; ++i) E[i] = E_at(i);
    for (size_t i = 0; i < n; ++i) {
        const double qm = cs[i].q * dt / (2.0 * cs[i].mass);
        const V3 vminus = cs[i].v + E[i] * qm;
        const V3 t = Bext * qm;
        const V3 vprime = vminus + vminus.cross(t);
        const double t2 = t.norm2();
        const V3 s = t * (2.0 / (1.0 + t2));
        const V3 vplus = vminus + vprime.cross(s);
        cs[i].v = vplus + E[i] * qm;
        cs[i].r += cs[i].v * dt;
    }
    const double Ue1 = electrostatic_energy(cs);
    const double K1 = kinetic_energy(cs);
    r.dU_elec = Ue1 - Ue0;
    r.dKE = K1 - K0;
    r.residual = r.dKE + r.dU_elec;
    return r;
}

// ================================================================== L1: magnetostatics
// Biot-Savart contribution of a current element I*dl at position r:  d B(r) = K_M I dl x r_hat / r^2
inline V3 biot_savart(const V3& I_dl, const V3& r) {
    const double rn2 = r.norm2();
    if (!(rn2 > 0.0)) return {};
    return I_dl.cross(r) * (K_M / (rn2 * std::sqrt(rn2)));
}

// axial field of a circular current loop of radius a at distance z on the axis (exact)
inline double loop_axis_B(double I, double a, double z) {
    const double d = a * a + z * z;
    return MU0 * I * a * a / (2.0 * std::pow(d, 1.5));
}

// field of a magnetic dipole m at point r (r from the dipole)
inline V3 dipole_field(const V3& m, const V3& r) {
    const double rn = r.norm();
    if (!(rn > 0.0)) return {};
    const V3 rh = r / rn;
    return (rh * (3.0 * m.dot(rh)) - m) * (K_M / (rn * rn * rn));
}

// dipole-dipole interaction energy:  U12 = K_M ( m1.m2 - 3 (m1.rhat)(m2.rhat) ) / r^3
inline double dipole_dipole_energy(const V3& m1, const V3& m2, const V3& r12) {
    const double rn = r12.norm();
    if (!(rn > 0.0)) return 0.0;
    const V3 rh = r12 / rn;
    return K_M * (m1.dot(m2) - 3.0 * m1.dot(rh) * m2.dot(rh)) / (rn * rn * rn);
}

// torque on a dipole in a field
inline V3 torque_on_dipole(const V3& m, const V3& B) { return m.cross(B); }

// energy of a permanent dipole in an external field
inline double dipole_energy_in_field(const V3& m, const V3& B) { return -m.dot(B); }

// central-difference gradient of a scalar field
template <class F>
inline V3 grad3(const F& f, const V3& r, double h = 1e-6) {
    return {(f({r.x + h, r.y, r.z}) - f({r.x - h, r.y, r.z})) / (2 * h),
            (f({r.x, r.y + h, r.z}) - f({r.x, r.y - h, r.z})) / (2 * h),
            (f({r.x, r.y, r.z + h}) - f({r.x, r.y, r.z - h})) / (2 * h)};
}

// force on a dipole in the field of a source dipole (negative gradient of the pair energy)
inline V3 dipole_dipole_force(const V3& m1, const V3& m2, const V3& r12, double h = 1e-7) {
    auto U = [&](const V3& r) { return dipole_dipole_energy(m1, m2, r); };
    return grad3(U, r12, h) * -1.0;
}

// ------------------------------------------------------------------ linear magnetic material
// Sphere of radius a, relative permeability mu_r, in a uniform external field B0:
//   induced moment m = 4 pi a^3 (mu_r - 1)/(mu_r + 2) * B0/mu0      (Clausius-Mossotti)
//   energy U = -1/2 m . B0      (linear medium: the 1/2 is the induced-dipole factor)
inline double sphere_alpha(double a, double mu_r) {
    return 4.0 * PI * a * a * a * (mu_r - 1.0) / (mu_r + 2.0) / MU0;   // m = alpha * B0
}
inline V3 sphere_induced_moment(double a, double mu_r, const V3& B0) {
    return B0 * sphere_alpha(a, mu_r);
}
inline double sphere_energy(double a, double mu_r, const V3& B0) {
    return -0.5 * sphere_alpha(a, mu_r) * B0.norm2();
}

// ================================================================== L2: Lorentz + induction
// Lorentz force on a point charge (E field + uniform B field)
inline V3 lorentz_force(double q, const V3& E, const V3& v, const V3& B) {
    return E * q + v.cross(B) * q;
}

// Power delivered by the electric field to a point charge: q E.v  (magnetic part does NO work)
inline double electric_power(double q, const V3& E, const V3& v) { return q * E.dot(v); }

// ---------------------------------------------------------------- moving loop in a dipole field
// Small loop (area A, self-inductance L, resistance R, mass mp) moving along the axis (x)
// of a permanent dipole m0 at the origin.  Flux:  Phi(x) = A * Bz(x) = A * 2 K_M m0 / x^3.
//   emf  = -dPhi/dt = -Phi'(x) v
//   L dI/dt = emf - R I
//   mp dv/dt = F_em + F_ext ,   F_em = I * Phi'(x)
// Energy: d(1/2 mp v^2 + 1/2 L I^2)/dt = F_ext v - R I^2   (exact continuous identity).
// Momentum: the reaction on the dipole/source is -F_em (the field is static here, so no
// field momentum is needed or invented).
struct LoopInDipole {
    double A = 0.01;      // loop area, m^2
    double m0 = 1.0;      // source dipole moment, A m^2
    double L = 1e-4;      // loop self-inductance, H
    double R = 0.1;       // loop resistance, ohm
    double mp = 0.1;      // loop mass, kg
    double x = 0.5, v = 0.0, I = 0.0;
    double E_joule = 0.0;
    double W_ext = 0.0;   // mechanical work by the external force
};

inline double loop_flux(const LoopInDipole& l, double x) {
    return l.A * 2.0 * K_M * l.m0 / (x * x * x);
}
inline double loop_dflux_dx(const LoopInDipole& l, double x) {
    return -6.0 * l.A * K_M * l.m0 / (x * x * x * x);
}
inline double loop_emf(const LoopInDipole& l, double x, double v) {
    return -loop_dflux_dx(l, x) * v;
}
inline double loop_force(const LoopInDipole& l, double x, double I) {
    return I * loop_dflux_dx(l, x);
}
inline double loop_energy(const LoopInDipole& l) {
    return 0.5 * l.mp * l.v * l.v + 0.5 * l.L * l.I * l.I;
}

struct LoopStepReport {
    double emf = 0.0, F_em = 0.0, F_ext = 0.0;
    double dE = 0.0, dE_joule = 0.0, dW_ext = 0.0, residual = 0.0;
    bool ok = true;
};

// RK4 over (x, v, I), external force given as a function of time.
template <class Fext>
inline LoopStepReport loop_step(LoopInDipole& destination, double dt, Fext Fext_of_t, double t0 = 0.0) {
    auto l = destination;
    LoopStepReport rep;
    if (!(dt > 0.0) || !(l.L > 0.0)) { rep.ok = false; return rep; }
    const double E0 = loop_energy(l);
    // Current is sampled at each bounded substep.
    const double v0 = l.v;
    auto deriv = [&](double t, double x, double v, double I, double& dx, double& dv, double& dI) {
        const double emf = -loop_dflux_dx(l, x) * v;
        const double F = I * loop_dflux_dx(l, x) + Fext_of_t(t);
        dx = v; dv = F / l.mp; dI = (emf - l.R * I) / l.L;
    };
    // EM-X1: explicit RK4 is unstable for the inductive decay when dt exceeds ~2.8 L/R
    // (stiff R/L).  Sub-step internally so that dt_sub <= 0.5 L/R; the API is unchanged.
    if (!(l.R >= 0 && l.mp > 0) || !std::isfinite(dt) || !std::isfinite(l.L) ||
        !std::isfinite(l.mp)) { rep.ok = false; return rep; }
    int nsub = 1;
    if (l.R > 0.0) {
        const double ratio = dt * l.R / l.L;
        if (!std::isfinite(ratio) || ratio > 32.0) { rep.ok = false; return rep; }
        if (ratio > 0.5) nsub = int(std::ceil(ratio / 0.5));
    }
    const double h = dt / nsub;
    for (int isub = 0; isub < nsub; ++isub) {
        const double ts = t0 + isub * h;
        const double current0 = l.I;
        double k1x, k1v, k1I, k2x, k2v, k2I, k3x, k3v, k3I, k4x, k4v, k4I;
        deriv(ts, l.x, l.v, l.I, k1x, k1v, k1I);
        deriv(ts + h / 2, l.x + h / 2 * k1x, l.v + h / 2 * k1v, l.I + h / 2 * k1I, k2x, k2v, k2I);
        deriv(ts + h / 2, l.x + h / 2 * k2x, l.v + h / 2 * k2v, l.I + h / 2 * k2I, k3x, k3v, k3I);
        deriv(ts + h, l.x + h * k3x, l.v + h * k3v, l.I + h * k3I, k4x, k4v, k4I);
        l.x += h / 6 * (k1x + 2 * k2x + 2 * k3x + k4x);
        l.v += h / 6 * (k1v + 2 * k2v + 2 * k3v + k4v);
        l.I += h / 6 * (k1I + 2 * k2I + 2 * k3I + k4I);
        rep.dE_joule += l.R*h*(current0*current0 + l.I*l.I)*0.5;
    }
    rep.emf = loop_emf(l, l.x, l.v);
    rep.F_em = loop_force(l, l.x, l.I);
    rep.F_ext = Fext_of_t(t0 + dt);
    rep.dE = loop_energy(l) - E0;
    l.E_joule += rep.dE_joule;
    rep.dW_ext = 0.5 * (Fext_of_t(t0) * v0 + Fext_of_t(t0 + dt) * l.v) * dt;
    l.W_ext += rep.dW_ext;
    rep.residual = rep.dE - (rep.dW_ext - rep.dE_joule);
    if (!std::isfinite(rep.residual) || !std::isfinite(l.E_joule) || !std::isfinite(l.W_ext) ||
        !std::isfinite(rep.emf) || !std::isfinite(rep.F_em) || !std::isfinite(l.x)) {
        rep.ok = false; return rep;
    }
    destination = l;
    return rep;
}

// ================================================================== L2: uniform-field material + Lorentz check
// Work and impulse balance helper: total force on the system from an external uniform
// field contains no hidden momentum: F = sum_i q_i (E + v_i x B).
inline V3 total_lorentz_force(const std::vector<Charge>& cs, const V3& E, const V3& B) {
    V3 F;
    for (const auto& c : cs) F += lorentz_force(c.q, E, c.v, B);
    return F;
}

}  // namespace em
