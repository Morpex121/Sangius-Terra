// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/contact_model.hpp
//
// K2L — MODEL_ONLY contact model (no production contact API exists in the mirror).
//
// Status of the mirror (checked 2026-12-30):
//   * uct.hpp, thermo_cycle.hpp, em_core.hpp, SteamDrive.h, ConservativeTransfer.*
//     contain NO contact / impulse / restitution / collision operator;
//   * the only contact code in the mirror is a Python research harness
//     (research/WorldSimulation/CROSS-SYSTEM-COUPLING-NATIVE-1/tests/harness/systems.py,
//      point_contact_model) — not a production C++ API and not part of Convergence.
// Therefore this file is a MODEL_ONLY model: it is NOT production and every scenario
// that uses it must be reported as PASS_MODEL_ONLY.
//
// What it is: a rigid-point contact impulse between two uct::State holders, built
// ONLY from the real project header uct.hpp:
//   * the impulse is applied through uct::apply_exchange (momentum at the contact
//     point -> angular momentum about the origin, and internal energy = heat);
//   * the kinetic-energy loss of an inelastic contact is booked to the internal
//     energy of the two bodies (heat), split by their share of the effective
//     inverse mass, so that  sum(U + KE)  is unchanged by the contact.
//
// Model (one normal impulse, no friction, no penetration model):
//   n          unit normal from A toward B
//   x          world-space contact point (the same point for both bodies)
//   rA = x - comA, rB = x - comB
//   vA* = vA + wA x rA,  vB* = vB + wB x rB      (velocity of the material point)
//   closing = (vA* - vB*) . n                    (> 0 means approaching)
//   k = 1/mA + 1/mB + (rA x n) . IA^-1 (rA x n) + (rB x n) . IB^-1 (rB x n)
//   j = (1 + e) * closing / k                    (0 when closing <= 0)
//   dP_A = -j n at x,  dP_B = +j n at x          (equal and opposite, same point)
//   dKE  = -(1 - e^2) * closing^2 / (2 k)        (booked to U_A + U_B as heat)
//
// Refusals (the state is never modified on a refusal):
//   nonfinite, bad_restitution, bad_normal, invalid_state, derive_failed,
//   singular_inertia, singular_effective_mass, exchange_rejected:*, post_check_failed.
// "separating" is NOT a failure: no impulse is applied and ok == true.
//
// This header changes no production file and includes only uct.hpp.
#pragma once

#include "uct.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace contact {

using uct::Mat3;
using uct::State;
using uct::Vec3;

struct Spec {
    Vec3 normal;                // unit normal from A toward B
    Vec3 point_m;               // world-space contact point (shared by A and B)
    double restitution = 0.0;   // e in [0, 1]; 0 = sticking, 1 = elastic
};

struct Result {
    bool ok = false;              // true: a defined outcome (impulse applied, or "separating")
    std::string code;             // "ok" | "separating" | refusal code
    double closing_m_s = 0.0;     // approach speed at the contact point, m/s
    double k = 0.0;               // effective inverse mass, 1/kg
    double j = 0.0;               // normal impulse magnitude, N s
    double energy_loss_J = 0.0;   // KE converted to internal energy (heat)
    double heat_A_J = 0.0;        // part booked to A.internal_energy_J
    double heat_B_J = 0.0;        // part booked to B.internal_energy_J
    Vec3 impulse_on_A;            // = -j n
    // balances measured on the result (should be round-off small)
    double residual_p = 0.0;      // |pA' + pB' - (pA + pB)|
    double residual_L = 0.0;      // |LA' + LB' - (LA + LB)| about the world origin
    double residual_E = 0.0;      // |(KE + U)' - (KE + U)|
};

// v^T I^-1 v for a symmetric positive (semi)definite inertia I about the centre of
// mass.  A direction with a zero eigenvalue is a null direction: if v has a
// component along it the contact is singular (the body cannot take angular impulse
// about that axis).  I = 0 with v = 0 is a point mass: term 0, not singular.
inline bool inv_inertia_quadratic(const Mat3& I, const Vec3& v, double& out, bool& singular,
                                  double rel_tol = 1e-12, double v_tol = 1e-9) {
    out = 0.0;
    singular = false;
    const uct::SymEig e = uct::eigen_sym(I);
    double lmax = 0.0;
    for (int k = 0; k < 3; ++k) lmax = std::max(lmax, std::abs(e.val[k]));
    const double vscale = v.norm();
    for (int k = 0; k < 3; ++k) {
        const Vec3 vk(e.vec[0][k], e.vec[1][k], e.vec[2][k]);
        const double proj = vk.dot(v);
        if (e.val[k] <= rel_tol * lmax) {
            if (std::abs(proj) > v_tol * vscale) singular = true;
            continue;
        }
        out += proj * proj / e.val[k];
    }
    return std::isfinite(out);
}

// One contact impulse between A and B.  Atomic: A and B are modified only on
// success (ok == true with code "ok"); a refusal leaves both states untouched.
inline Result contact(State& A, State& B, const Spec& c, double tol = 1e-9) {
    Result r;
    if (!c.normal.finite() || !c.point_m.finite() || !std::isfinite(c.restitution)) {
        r.code = "nonfinite";
        return r;
    }
    if (!(c.restitution >= 0.0 && c.restitution <= 1.0)) {
        r.code = "bad_restitution";
        return r;
    }
    const double nn = c.normal.norm();
    if (!(nn > 0.0) || std::abs(nn - 1.0) > 1e-9) {
        r.code = "bad_normal";
        return r;
    }
    const std::string ea = uct::validate(A, tol), eb = uct::validate(B, tol);
    if (!ea.empty() || !eb.empty()) {
        r.code = "invalid_state";
        return r;
    }
    uct::Derived dA, dB;
    std::string err;
    if (!uct::derive(A, dA, err) || !uct::derive(B, dB, err)) {
        r.code = "derive_failed";
        return r;
    }

    const Vec3 rA = c.point_m - A.com_m;
    const Vec3 rB = c.point_m - B.com_m;
    const Vec3 vAp = dA.velocity_m_s + dA.omega_rad_s.cross(rA);
    const Vec3 vBp = dB.velocity_m_s + dB.omega_rad_s.cross(rB);
    r.closing_m_s = (vAp - vBp).dot(c.normal);

    double termA = 0.0, termB = 0.0;
    bool singA = false, singB = false;
    if (!inv_inertia_quadratic(A.inertia_kgm2, rA.cross(c.normal), termA, singA) || singA ||
        !inv_inertia_quadratic(B.inertia_kgm2, rB.cross(c.normal), termB, singB) || singB) {
        r.code = "singular_inertia";
        return r;
    }
    r.k = 1.0 / A.mass_kg + 1.0 / B.mass_kg + termA + termB;
    if (!(r.k > 0.0) || !std::isfinite(r.k)) {
        r.code = "singular_effective_mass";
        return r;
    }

    // No approach: nothing to do (not an error).
    if (r.closing_m_s <= 0.0) {
        r.ok = true;
        r.code = "separating";
        return r;
    }

    const double e = c.restitution;
    r.j = (1.0 + e) * r.closing_m_s / r.k;
    r.energy_loss_J = 0.5 * (1.0 - e * e) * r.closing_m_s * r.closing_m_s / r.k;
    // heat split: share of the effective inverse mass (sums to 1 by construction)
    const double wA = (1.0 / A.mass_kg + termA) / r.k;
    const double wB = (1.0 / B.mass_kg + termB) / r.k;
    r.heat_A_J = r.energy_loss_J * wA;
    r.heat_B_J = r.energy_loss_J * wB;
    r.impulse_on_A = c.normal * (-r.j);
    if (!(r.j >= 0.0) || !std::isfinite(r.j) || !std::isfinite(r.energy_loss_J)) {
        r.code = "nonfinite";
        return r;
    }

    // balances of the pre-state (oracle-side quantities, not used to decide)
    const double E0 = dA.kinetic_J + dB.kinetic_J + A.internal_energy_J + B.internal_energy_J;
    const Vec3 P0 = A.momentum_kgms + B.momentum_kgms;
    const Vec3 L0 = A.angular_momentum_kgm2s + B.angular_momentum_kgm2s;

    State a2 = A, b2 = B;
    uct::Ledger la, lb;
    std::string code;
    uct::Exchange exa;
    exa.momentum_kgms = c.normal * (-r.j);
    exa.point_m = c.point_m;
    exa.has_point = true;
    exa.internal_energy_J = r.heat_A_J;
    if (!uct::apply_exchange(a2, exa, la, code, tol)) {
        r.code = "exchange_rejected:" + code;
        return r;
    }
    uct::Exchange exb;
    exb.momentum_kgms = c.normal * r.j;
    exb.point_m = c.point_m;
    exb.has_point = true;
    exb.internal_energy_J = r.heat_B_J;
    if (!uct::apply_exchange(b2, exb, lb, code, tol)) {
        r.code = "exchange_rejected:" + code;
        return r;
    }

    // post-state balances: the contact must not create or destroy P, L or (KE + U)
    uct::Derived da2, db2;
    std::string e2;
    if (!uct::derive(a2, da2, e2) || !uct::derive(b2, db2, e2)) {
        r.code = "post_check_failed";
        return r;
    }
    const double E1 = da2.kinetic_J + db2.kinetic_J + a2.internal_energy_J + b2.internal_energy_J;
    const Vec3 P1 = a2.momentum_kgms + b2.momentum_kgms;
    const Vec3 L1 = a2.angular_momentum_kgm2s + b2.angular_momentum_kgm2s;
    r.residual_p = (P1 - P0).norm();
    r.residual_L = (L1 - L0).norm();
    r.residual_E = std::abs(E1 - E0);
    const double pscale = std::max({1e-12, P0.norm(), P1.norm()});
    const double lscale = std::max({1e-12, L0.norm(), L1.norm()});
    const double escale = std::max({1e-12, std::abs(E0), std::abs(E1)});
    if (r.residual_p > 1e-9 * pscale || r.residual_L > 1e-9 * lscale ||
        r.residual_E > 1e-9 * escale) {
        r.code = "post_check_failed";
        return r;
    }

    A = a2;
    B = b2;
    r.ok = true;
    r.code = "ok";
    return r;
}

}  // namespace contact
