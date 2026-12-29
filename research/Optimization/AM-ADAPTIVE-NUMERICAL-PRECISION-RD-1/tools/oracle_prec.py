"""Independent high-precision (Decimal) and closed-form oracles for precision RD.

Does not import prec_lib; constants are the approved catalog Water values.
Decimal precision 50 digits; float64 is evaluated against these where closed form exists.
"""
from __future__ import annotations

import math
from decimal import Decimal, getcontext
from typing import Dict, Tuple

getcontext().prec = 50

WATER = {
    "density": Decimal("1000"), "cs": Decimal("2217"), "cl": Decimal("4217"), "cg": Decimal("2067"),
    "tm": Decimal("273"), "tb": Decimal("373"), "lf": Decimal("350016"), "lv": Decimal("2350080"), "kth": Decimal("0.6"),
}


def d_h_of_T(T_K) -> Decimal:
    T = T_K if isinstance(T_K, Decimal) else Decimal(str(T_K))
    m = WATER
    if T <= m["tm"]:
        return m["cs"] * T
    hm1 = m["cs"] * m["tm"] + m["lf"]
    if T <= m["tb"]:
        return hm1 + m["cl"] * (T - m["tm"])
    hb1 = hm1 + m["cl"] * (m["tb"] - m["tm"]) + m["lv"]
    return hb1 + m["cg"] * (T - m["tb"])


def d_T_phase_of_h(h_J_per_kg) -> Tuple[Decimal, str, Decimal, Decimal, Decimal]:
    h = h_J_per_kg if isinstance(h_J_per_kg, Decimal) else Decimal(str(h_J_per_kg))
    m = WATER
    hm0 = m["cs"] * m["tm"]
    hm1 = hm0 + m["lf"]
    hb0 = hm1 + m["cl"] * (m["tb"] - m["tm"])
    hb1 = hb0 + m["lv"]
    if h < hm0:
        return h / m["cs"], "Solid", Decimal(1), Decimal(0), Decimal(0)
    if h < hm1:
        sf = (hm1 - h) / m["lf"]
        return m["tm"], "Solid", sf, Decimal(1) - sf, Decimal(0)
    if h < hb0:
        return m["tm"] + (h - hm1) / m["cl"], "Liquid", Decimal(0), Decimal(1), Decimal(0)
    if h < hb1:
        gf = (h - hb0) / m["lv"]
        return m["tb"], "Liquid", Decimal(0), Decimal(1) - gf, gf
    return m["tb"] + (h - hb1) / m["cg"], "Gas", Decimal(0), Decimal(0), Decimal(1)


def d_anchors() -> Dict[str, Decimal]:
    m = WATER
    hm0 = m["cs"] * m["tm"]; hm1 = hm0 + m["lf"]
    hb0 = hm1 + m["cl"] * (m["tb"] - m["tm"]); hb1 = hb0 + m["lv"]
    return {"hm0": hm0, "hm1": hm1, "hb0": hb0, "hb1": hb1, "lf": m["lf"], "lv": m["lv"]}


def exact_weak_heat_drift(delta_K: float, n: int, alternating: bool) -> Decimal:
    d = Decimal(str(delta_K))
    if alternating:
        return Decimal(0) if n % 2 == 0 else (d if n >= 1 else Decimal(0))  # sum +d -d ... from 0
        # for odd n sum = +d
    return d * n


def d_contact_linear_exact(Ta0, Tb0, Ca, Cb, k, t) -> Tuple[Decimal, Decimal]:
    Ta0, Tb0, Ca, Cb, k, t = [Decimal(str(x)) for x in (Ta0, Tb0, Ca, Cb, k, t)]
    Teq = (Ca * Ta0 + Cb * Tb0) / (Ca + Cb)
    lam = k * (Decimal(1) / Ca + Decimal(1) / Cb)
    dT = (Ta0 - Tb0) * (-lam * t).exp()
    return Teq + dT * Cb / (Ca + Cb), Teq - dT * Ca / (Ca + Cb)


def d_merge_energy(masses, positions, velocities, origin=(0.0, 0.0, 0.0)) -> Dict[str, Decimal]:
    """Exact Decimal two-body inelastic merge invariants (point particles, spin 0)."""
    ms = [Decimal(str(x)) for x in masses]
    m = sum(ms)
    rs = [[Decimal(str(c)) for c in p] for p in positions]
    vs = [[Decimal(str(c)) for c in v] for v in velocities]
    com = [sum(ms[i] * rs[i][j] for i in range(len(ms))) / m for j in range(3)]
    p = [sum(ms[i] * vs[i][j] for i in range(len(ms))) for j in range(3)]
    v = [p[j] / m for j in range(3)]
    o = [Decimal(str(c)) for c in origin]
    def cross(a, b):
        return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]
    def L(com_i, p_i, v_i, m_i):
        r = [com_i[j] - o[j] for j in range(3)]
        return cross(r, [m_i * x for x in v_i])
    Ltot = [sum(L(rs[i], None, vs[i], ms[i])[j] for i in range(len(ms))) for j in range(3)]
    K_before = sum(Decimal("0.5") * ms[i] * sum(x * x for x in vs[i]) for i in range(len(ms)))
    K_after = Decimal("0.5") * m * sum(x * x for x in v)
    return {"mass": m, "com": com[0], "p": p[0], "L_z": Ltot[2], "K_before": K_before, "K_after": K_after,
            "K_loss": K_before - K_after, "v": v[0]}
