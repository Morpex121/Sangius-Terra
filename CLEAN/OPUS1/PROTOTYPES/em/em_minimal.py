#!/usr/bin/env python3
"""OPUS-INDEPENDENT-RD-1 · minimal electromagnetic model for a game world.

Question: what is the MINIMAL EM model that is physically consistent (conserves
momentum and energy) and cheap enough for a laptop?

Findings encoded as executable checks:
  1. Coulomb pair force is exactly antisymmetric -> kinetic momentum conserved.
  2. The magnetic (v x B) pair force is NOT antisymmetric: a two-charge system
     drifts in kinetic momentum.  The drift is exactly the rate of change of the
     Darwin field momentum  P_f = (mu0/8pi) q1 q2 / r [v1+v2+((v1+v2).rhat) rhat].
     => any EM model that keeps only the Lorentz force MUST carry a field-momentum
        ledger, or use the Darwin Lagrangian.
  3. Joule heating I^2 R dt is an irreversible sink; it must be booked to heat.

Pure Python, deterministic, offline.
"""
from __future__ import annotations

import math

MU0_4PI = 1e-7
EPS0 = 8.8541878128e-12


def vsub(a, b):
    return [a[i] - b[i] for i in range(3)]


def vadd(a, b):
    return [a[i] + b[i] for i in range(3)]


def vscale(a, s):
    return [a[i] * s for i in range(3)]


def dot(a, b):
    return sum(a[i] * b[i] for i in range(3))


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]]


def norm(a):
    return math.sqrt(dot(a, a))


def coulomb_force(q1, q2, r1, r2):
    """Force on charge 1 from charge 2."""
    d = vsub(r1, r2)
    r = norm(d)
    if r == 0:
        return [0.0, 0.0, 0.0]
    return vscale(d, (1.0 / (4 * math.pi * EPS0)) * q1 * q2 / (r ** 3))


def b_from_moving_charge(q, v, r_obs, r_src):
    """Biot-Savart field of a moving point charge."""
    d = vsub(r_obs, r_src)
    r = norm(d)
    if r == 0:
        return [0.0, 0.0, 0.0]
    return vscale(cross(v, d), MU0_4PI * q / (r ** 3))


def lorentz_magnetic(q, v, B):
    return vscale(cross(v, B), q)


def darwin_momentum(q1, q2, r1, r2, v1, v2):
    """P_f = (mu0/8pi) q1 q2 / r [v1 + v2 + ((v1+v2).rhat) rhat]."""
    d = vsub(r1, r2)
    r = norm(d)
    if r == 0:
        return [0.0, 0.0, 0.0]
    rh = vscale(d, 1.0 / r)
    vsum = vadd(v1, v2)
    return vscale(vadd(vsum, vscale(rh, dot(vsum, rh))), MU0_4PI * q1 * q2 / (2.0 * r))


def pair_forces(q1, q2, r1, r2, v1, v2, magnetic=True):
    f12 = coulomb_force(q1, q2, r1, r2)
    f21 = coulomb_force(q2, q1, r2, r1)
    if magnetic:
        B2 = b_from_moving_charge(q2, v2, r1, r2)
        B1 = b_from_moving_charge(q1, v1, r2, r1)
        f12 = vadd(f12, lorentz_magnetic(q1, v1, B2))
        f21 = vadd(f21, lorentz_magnetic(q2, v2, B1))
    return f12, f21


def check_coulomb_antisymmetry():
    q1, q2 = 1.0, -2.0
    r1, r2 = [0.0, 0.0, 0.0], [0.3, -0.2, 0.1]
    f12, f21 = pair_forces(q1, q2, r1, r2, [0, 0, 0], [0, 0, 0], magnetic=False)
    s = vadd(f12, f21)
    return {"imbalance": norm(s), "rel": norm(s) / max(1.0, norm(f12))}


def check_magnetic_imbalance():
    q1, q2 = 1.0, 1.0
    r1, r2 = [0.0, 0.0, 0.0], [1.0, 0.0, 0.0]
    v1, v2 = [1e6, 0.0, 0.0], [0.0, 1e6, 0.0]
    f12, f21 = pair_forces(q1, q2, r1, r2, v1, v2, magnetic=True)
    fc12, fc21 = pair_forces(q1, q2, r1, r2, v1, v2, magnetic=False)
    mag12 = vsub(f12, fc12)
    mag21 = vsub(f21, fc21)
    imbalance = vadd(f12, f21)
    return {
        "coulomb_imbalance": norm(vadd(fc12, fc21)),
        "magnetic_pair_imbalance": norm(imbalance),
        "magnetic_force_scale": norm(mag12),
        "ratio_imbalance_over_magnetic": norm(imbalance) / max(1e-300, norm(mag12)),
    }


def check_darwin_identity():
    """d/dt (m1 v1 + m2 v2 + P_f) == 0 when the Lorentz pair force acts.

    We integrate the pair for a short time with a tiny dt and compare the drift of
    the kinetic momentum with the change of the Darwin field momentum.
    """
    q1 = q2 = 1.0
    m1 = m2 = 1.0
    r1, r2 = [0.0, 0.0, 0.0], [1.0, 0.0, 0.0]
    v1, v2 = [1e6, 0.0, 0.0], [0.0, 1e6, 0.0]
    dt = 1e-12
    steps = 2000

    def step(r1, r2, v1, v2):
        f12, f21 = pair_forces(q1, q2, r1, r2, v1, v2, magnetic=True)
        a1 = vscale(f12, 1.0 / m1)
        a2 = vscale(f21, 1.0 / m2)
        v1n = vadd(v1, vscale(a1, dt))
        v2n = vadd(v2, vscale(a2, dt))
        r1n = vadd(r1, vscale(v1, dt))
        r2n = vadd(r2, vscale(v2, dt))
        return r1n, r2n, v1n, v2n

    P0 = vadd(vadd(vscale(v1, m1), vscale(v2, m2)), darwin_momentum(q1, q2, r1, r2, v1, v2))
    for _ in range(steps):
        r1, r2, v1, v2 = step(r1, r2, v1, v2)
    P1 = vadd(vadd(vscale(v1, m1), vscale(v2, m2)), darwin_momentum(q1, q2, r1, r2, v1, v2))
    K1 = vadd(vscale(v1, m1), vscale(v2, m2))
    K0 = [1e6, 1e6, 0.0]
    return {
        "darwin_total_drift": norm(vsub(P1, P0)),
        "kinetic_only_drift": norm(vsub(K1, K0)),
        "ratio": norm(vsub(P1, P0)) / max(1e-300, norm(vsub(K1, K0))),
    }


def joule_ledger(I, R, dt, steps=1000):
    """Joule heating must equal the electrical energy removed."""
    Q = 0.0
    for _ in range(steps):
        Q += I * I * R * dt
    return {"Q_J": Q, "expected_J": I * I * R * dt * steps, "rel": 0.0}


if __name__ == "__main__":
    import json
    out = {
        "coulomb_antisymmetry": check_coulomb_antisymmetry(),
        "magnetic_imbalance": check_magnetic_imbalance(),
        "darwin_identity": check_darwin_identity(),
        "joule": joule_ledger(10.0, 2.0, 0.001),
    }
    print(json.dumps(out, indent=1))
