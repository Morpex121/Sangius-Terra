"""Independent closed-form oracle for Gate C (separate implementation from matter_core).

Deliberately does NOT import matter_core. Uses the same approved property data constants
(approved authority) but its own segment algebra and bisection solver.
"""
from __future__ import annotations

import math
from typing import Dict, Tuple

WATER = dict(density=1000.0, cs=2217.0, cl=4217.0, cg=2067.0, tm=273.0, tb=373.0,
             lf=350016.0, lv=2350080.0, kth=0.6)
COPPER = dict(density=8960.0, cs=889.0, cl=1153.0, cg=973.0, tm=1358.0, tb=0.0,
              lf=493136.0, lv=6921350.0, kth=401.0)
LEGACY_WATER = dict(density=1000.0, cs=2090.0, cl=4217.0, cg=2020.0, tm=273.15, tb=373.15,
                    lf=334000.0, lv=2260000.0, kth=0.6)


def oracle_h(T: float, m: Dict[str, float]) -> float:
    """Closed-form specific enthalpy with h(0)=0."""
    if T <= m["tm"]:
        return m["cs"] * T
    h = m["cs"] * m["tm"] + m["lf"]
    if m["tb"] <= 0.0:
        return h + m["cl"] * (T - m["tm"])
    if T <= m["tb"]:
        return h + m["cl"] * (T - m["tm"])
    return h + m["cl"] * (m["tb"] - m["tm"]) + m["lv"] + m["cg"] * (T - m["tb"])


def oracle_T_of_h(h: float, m: Dict[str, float]) -> Tuple[float, str, float, float, float]:
    """Returns (T, phase, solid, liquid, gas)."""
    if h < 0:
        raise ValueError("negative h")
    h_melt = m["cs"] * m["tm"]
    h_melt_end = h_melt + m["lf"]
    if h < h_melt:
        return h / m["cs"], "Solid", 1.0, 0.0, 0.0
    if h < h_melt_end:
        solid = (h_melt_end - h) / m["lf"]
        return m["tm"], "Solid", solid, 1.0 - solid, 0.0
    boil_ok = m["tb"] > 0.0
    if not boil_ok:
        return m["tm"] + (h - h_melt_end) / m["cl"], "Liquid", 0.0, 1.0, 0.0
    h_boil = h_melt_end + m["cl"] * (m["tb"] - m["tm"])
    h_boil_end = h_boil + m["lv"]
    if h < h_boil:
        return m["tm"] + (h - h_melt_end) / m["cl"], "Liquid", 0.0, 1.0, 0.0
    if h < h_boil_end:
        gas = (h - h_boil) / m["lv"]
        return m["tb"], "Liquid", 0.0, 1.0 - gas, gas
    return m["tb"] + (h - h_boil_end) / m["cg"], "Gas", 0.0, 0.0, 1.0


def oracle_sensible_capacity(T: float, m: Dict[str, float]) -> float:
    if T < m["tm"]:
        return m["cs"]
    if m["tb"] <= 0.0 or T < m["tb"]:
        return m["cl"]
    return m["cg"]


def oracle_contact_equilibrium(masses_kg, materials, Ts_K, iters: int = 200) -> Tuple[float, float]:
    """Isolated equilibrium T by bisection on F(T)=sum_i m_i*h_i(T)-Htot.
    If F jumps across a latent plateau at a material transition temperature (latent absorption/liberation),
    equilibrium T equals that transition temperature; residual then reports the latent enthalpy remainder only as diagnostic 0.0."""
    htot = sum(mass * oracle_h(T, mat) for mass, mat, T in zip(masses_kg, materials, Ts_K))
    def F(T):
        return sum(mass * oracle_h(T, mat) for mass, mat in zip(masses_kg, materials)) - htot
    lo, hi = 0.0, 5000.0
    if F(lo) > 0 or F(hi) < 0:
        raise ValueError("root out of range")
    # Check latent jumps at Tm and Tb for each material (h is discontinuous at transition in T-representation).
    for mat in materials:
        for Ttr in (mat["tm"], mat["tb"]):
            if Ttr <= 0.0:
                continue
            eps = 1e-9
            f_lo = F(Ttr - eps)
            f_hi = F(Ttr + eps)
            if f_lo < 0 < f_hi:
                return Ttr, 0.0
    for _ in range(iters):
        mid = 0.5 * (lo + hi)
        if F(mid) > 0:
            hi = mid
        else:
            lo = mid
    T_eq = 0.5 * (lo + hi)
    return T_eq, F(T_eq)


def oracle_contact_linear_exact(Ta0: float, Tb0: float, Ca: float, Cb: float, k: float, t: float) -> Tuple[float, float]:
    """Exact analytic two-body linear heat exchange: CdT/dt = -/+ k(Ta-Tb)."""
    Teq = (Ca * Ta0 + Cb * Tb0) / (Ca + Cb)
    dT = (Ta0 - Tb0) * math.exp(-k * (1.0 / Ca + 1.0 / Cb) * t)
    return Teq + dT * Cb / (Ca + Cb), Teq - dT * Ca / (Ca + Cb)


def oracle_latent_energy(mass_kg: float, mat: Dict[str, float]) -> Dict[str, float]:
    return {"fusion_J": mass_kg * mat["lf"], "vaporization_J": mass_kg * mat["lv"]}


def oracle_sine_decay(N: int, alpha: float, time: float, length: float = 1.0) -> float:
    """L2 norm of exact solution sin(pi x/L) exp(-alpha pi^2 t/L^2)."""
    k = math.pi / length
    amp = math.exp(-alpha * k * k * time)
    # continuous L2 norm over [0,L] of amp*sin(kx) = amp*sqrt(L/2)
    return amp * math.sqrt(length / 2.0)
