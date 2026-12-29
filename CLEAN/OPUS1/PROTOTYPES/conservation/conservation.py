#!/usr/bin/env python3
"""OPUS-INDEPENDENT-RD-1 · universal inheritance of extensive quantities.

A single partition operator is used for every transfer of state between
"holders": slice, fracture, LOD change, region handoff, sleep, condensation.

Theory (see CONSERVATION-ARCHITECTURE.md):
  * Every transfer is a column-stochastic matrix W over holders
    (each parent column sums to 1 over its children).
  * Scalars (mass, charge, moles, entropy) transfer as  q_child = W q_parent.
  * Vectors (momentum, angular momentum) CANNOT be transferred by W alone:
    they need the child centroid / inertia (rigid-body kinematics).
  * Energy splits into internal (by weight) + kinetic (from the child velocity
    field implied by the parent's linear and angular velocity).

Everything here is pure Python (no numpy), deterministic, offline.
"""
from __future__ import annotations

import math

# --------------------------------------------------------------------------- vector helpers


def vadd(a, b):
    return [a[i] + b[i] for i in range(3)]


def vsub(a, b):
    return [a[i] - b[i] for i in range(3)]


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


# --------------------------------------------------------------------------- inertia


def inertia_tensor(points):
    """points: list of (mass, pos) about the origin -> 3x3 tensor as nested lists."""
    I = [[0.0] * 3 for _ in range(3)]
    for m, p in points:
        r2 = dot(p, p)
        for i in range(3):
            for j in range(3):
                I[i][j] += m * ((r2 if i == j else 0.0) - p[i] * p[j])
    return I


def mat_vec(I, w):
    return [sum(I[i][j] * w[j] for j in range(3)) for i in range(3)]


def mat_inv3(I):
    a, b, c = I[0]
    d, e, f = I[1]
    g, h, i = I[2]
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    if abs(det) < 1e-300:
        raise ValueError("singular inertia")
    cof = [[(e * i - f * h), -(b * i - c * h), (b * f - c * e)],
           [-(d * i - f * g), (a * i - c * g), -(a * f - c * d)],
           [(d * h - e * g), -(a * h - b * g), (a * e - b * d)]]
    return [[cof[j][i] / det for j in range(3)] for i in range(3)]


# --------------------------------------------------------------------------- body state


class Body:
    """An extensive state bundle of a holder."""

    def __init__(self, mass, com, vel, omega, charge, internal_energy, inertia=None):
        self.mass = mass
        self.com = com
        self.vel = vel
        self.omega = omega
        self.charge = charge
        self.internal = internal_energy
        self.inertia = inertia if inertia is not None else [[0.0] * 3 for _ in range(3)]

    # --- derived extensive quantities
    @property
    def momentum(self):
        return vscale(self.vel, self.mass)

    @property
    def angular(self):
        """L about the world origin."""
        return vadd(cross(self.com, self.momentum), mat_vec(self.inertia, self.omega))

    @property
    def kinetic(self):
        return 0.5 * self.mass * dot(self.vel, self.vel) + 0.5 * dot(self.omega, mat_vec(self.inertia, self.omega))

    @property
    def energy(self):
        return self.internal + self.kinetic


def body_from_points(points, vel, omega, charge, internal):
    """Build a consistent body from its mass points (m, r)."""
    m = sum(p[0] for p in points)
    com = [sum(p[0] * p[1][i] for p in points) / m for i in range(3)]
    rel = [(p[0], vsub(p[1], com)) for p in points]
    return Body(m, com, vel, omega, charge, internal, inertia_tensor(rel))


# --------------------------------------------------------------------------- operators


def partition_stochastic(body, children):
    """Correct operator: weights w_i (sum=1), child positions r_i.

    Rigid-body kinematics: the child velocity is v_cm + omega x (r_i - com).
    """
    w_sum = sum(c["weight"] for c in children)
    if abs(w_sum - 1.0) > 1e-12:
        raise ValueError("weights must sum to 1")
    out = []
    for c in children:
        m_i = c["weight"] * body.mass
        r = c["pos"]
        v_i = vadd(body.vel, cross(body.omega, vsub(r, body.com)))
        I_i = c.get("inertia")            # child's own inertia about its centroid
        spin = mat_vec(I_i, body.omega) if I_i is not None else [0.0, 0.0, 0.0]
        spin_ke = 0.5 * dot(body.omega, spin) if I_i is not None else 0.0
        out.append({
            "mass": m_i,
            "pos": r,
            "momentum": vscale(v_i, m_i),
            "charge": c["weight"] * body.charge,
            "internal": c["weight"] * body.internal,
            # orbital part of the child kinetic energy (from the rigid velocity field)
            "kinetic": 0.5 * m_i * dot(v_i, v_i) + spin_ke,
            "spin": spin,
            "weight": c["weight"],
        })
    return out


def partition_naive(body, children):
    """Naive operator: every extensive quantity scaled by weight (the D-001 pattern)."""
    out = []
    for c in children:
        w = c["weight"]
        out.append({
            "mass": w * body.mass,
            "pos": c["pos"],
            "momentum": vscale(body.momentum, w),
            "charge": w * body.charge,
            "internal": w * body.internal,
            "kinetic": w * body.kinetic,
        })
    return out


def partition_double_charge(body, children):
    """The FractureGC pattern (Qwen D-001): each child gets the FULL parent charge."""
    out = []
    for c in children:
        w = c["weight"]
        out.append({
            "mass": w * body.mass,
            "pos": c["pos"],
            "momentum": vscale(body.momentum, w),
            "charge": body.charge,          # <-- extensive treated as intensive
            "internal": w * body.internal,
            "kinetic": w * body.kinetic,
        })
    return out


# --------------------------------------------------------------------------- checks


def totals(body, children, kin_key="kinetic"):
    """Sum child extensive quantities; compare with the parent."""
    m = sum(c["mass"] for c in children)
    p = [sum(c["momentum"][i] for c in children) for i in range(3)]
    q = sum(c["charge"] for c in children)
    L = [0.0, 0.0, 0.0]
    for c in children:
        L = vadd(L, cross(c["pos"], c["momentum"]))
        if "spin" in c:
            L = vadd(L, c["spin"])
    e = sum(c["internal"] + c[kin_key] for c in children)
    return {
        "mass": (m, body.mass),
        "momentum": (p, body.momentum),
        "charge": (q, body.charge),
        "angular": (L, body.angular),
        "energy": (e, body.energy),
    }


def rel_err(a, b):
    if isinstance(a, list):
        return norm(vsub(a, b)) / max(1.0, norm(a), norm(b))
    return abs(a - b) / max(1.0, abs(a), abs(b))


def report(body, children, kin_key="kinetic"):
    t = totals(body, children, kin_key)
    out = {}
    for k, (a, b) in t.items():
        out[k] = rel_err(a, b)
    return out


# --------------------------------------------------------------------------- demo / self-test


def demo():
    # a 2 kg granite block at (1, 2, 3) m, spinning, charged
    pts = []
    for ix in range(4):
        for iy in range(4):
            for iz in range(4):
                pts.append((2.0 / 64, [1.0 + 0.1 * ix, 2.0 + 0.1 * iy, 3.0 + 0.1 * iz]))
    body = body_from_points(pts, [0.3, -0.2, 0.1], [0.4, 0.1, -0.3], 5.0, 1200.0)

    # cut the block by the plane x = 1.15 -> two halves
    left = [p for p in pts if p[1][0] < 1.15]
    right = [p for p in pts if p[1][0] >= 1.15]
    def agg(group):
        m = sum(p[0] for p in group)
        c = [sum(p[0] * p[1][i] for p in group) / m for i in range(3)]
        # the child keeps its own inertia about its centroid (parallel-axis theorem)
        rel = [(p[0], vsub(p[1], c)) for p in group]
        return {"weight": m / body.mass, "pos": c, "inertia": inertia_tensor(rel)}
    kids = [agg(left), agg(right)]

    res = {
        "correct": report(body, partition_stochastic(body, kids)),
        "naive_weight_split": report(body, partition_naive(body, kids)),
        "fracturegc_double_charge": report(body, partition_double_charge(body, kids)),
    }
    return res


if __name__ == "__main__":
    import json
    print(json.dumps(demo(), indent=1))
