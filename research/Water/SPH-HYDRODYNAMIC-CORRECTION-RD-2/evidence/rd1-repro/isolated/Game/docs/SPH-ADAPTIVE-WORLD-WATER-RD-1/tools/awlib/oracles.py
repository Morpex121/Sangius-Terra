"""Independent analytical/numerical oracles for SPH-ADAPTIVE-WORLD-WATER-RD-1.

These functions do not import the candidate implementations (swe.py / sph.py /
volume.py) except for pure math constants. Numerical reference uses a different
scheme (Rusanov/Lax-Friedrichs type) from the candidate HLL solver.
"""
from __future__ import annotations

import math
from typing import Tuple

import numpy as np

from .config import G_STD


# ----------------------------------------------------------------------------
# Hydrostatics / buoyancy
# ----------------------------------------------------------------------------
def hydrostatic_p(rho: float, g: float, h: float, z: float = 0.0) -> float:
    """p(z) = rho*g*(h-z), z measured upward from bottom."""
    return rho * g * (h - z)


def archimedes_force(rho: float, g: float, v_submerged: float) -> float:
    return rho * g * v_submerged


# ----------------------------------------------------------------------------
# Ritter dry-bed dam break (shallow water, flat bed, frictionless)
# Valid only for x/t in [-c0, 2*c0]; h0>0, initial dam at x=0.
# ----------------------------------------------------------------------------
def ritter_dry_bed(x, t: float, h0: float, g: float = G_STD) -> Tuple[np.ndarray, np.ndarray]:
    x = np.asarray(x, dtype=float)
    h = np.zeros_like(x)
    u = np.zeros_like(x)
    if t <= 0.0:
        h[x < 0.0] = h0
        return h, u
    c0 = math.sqrt(g * h0)
    xi = x / t
    left = xi < -c0
    mid = (xi >= -c0) & (xi <= 2.0 * c0)
    h[left] = h0
    u[left] = 0.0
    h[mid] = (1.0 / (9.0 * g)) * (2.0 * c0 - xi[mid]) ** 2
    u[mid] = (2.0 / 3.0) * (c0 + xi[mid])
    return h, u


def ritter_front(t: float, h0: float, g: float = G_STD) -> float:
    return 2.0 * math.sqrt(g * h0) * t


def ritter_front_at_depth(t: float, h0: float, h_thresh: float, g: float = G_STD) -> float:
    """Distance from dam of the h=h_thresh crossing in the Ritter profile.
    h=(1/(9g))(2c0 - x/t)^2 -> x=t*(2c0 - sqrt(9 g h_thresh))."""
    c0 = math.sqrt(g * h0)
    return t * (2.0 * c0 - math.sqrt(9.0 * g * h_thresh))


def ritter_wave_tail(t: float, h0: float, g: float = G_STD) -> float:
    return -math.sqrt(g * h0) * t


def ritter_mass_region(L_left: float, t: float, h0: float, g: float = G_STD) -> float:
    """Mass per unit width on x in (-inf, 0] + moving profile contribution measured
    by a numerical integral on [-c0 t, 2 c0 t]. Exact domain is semi-infinite."""
    c0 = math.sqrt(g * h0)
    xs = np.linspace(-c0 * t, 2.0 * c0 * t, 400001)
    h, _ = ritter_dry_bed(xs, t, h0, g)
    return float(np.trapezoid(h, xs))


# ----------------------------------------------------------------------------
# Torricelli tank drain
# ----------------------------------------------------------------------------
def tank_height_analytic(t: float, h0: float, area_tank: float, cd_area: float,
                         g: float = G_STD) -> float:
    if t <= 0:
        return h0
    c = cd_area / area_tank * math.sqrt(2.0 * g)
    val = math.sqrt(h0) - 0.5 * c * t
    return max(val, 0.0) ** 2


def tank_empty_time(h0: float, area_tank: float, cd_area: float, g: float = G_STD) -> float:
    return (area_tank / cd_area) * math.sqrt(2.0 * h0 / g)


def torricelli_velocity(h: float, g: float = G_STD) -> float:
    return math.sqrt(2.0 * g * max(h, 0.0))


# ----------------------------------------------------------------------------
# Independent 1-D shallow-water reference: Rusanov/Lax-Friedrichs finite volume.
# Deliberately differs from candidate HLL solver in swe.py.
# ----------------------------------------------------------------------------
def swe1d_rusanov_reference(h0: np.ndarray, u0: np.ndarray, dx: float, t_end: float,
                            g: float = G_STD, cfl: float = 0.35,
                            wall_left: bool = True, wall_right: bool = True) -> dict:
    """Returns final h,u and diagnostics. Wall BC by mirror ghost cells (reflective)."""
    h = np.asarray(h0, dtype=float).copy()
    u = np.asarray(u0, dtype=float).copy()
    n = h.size
    q = h * u
    t = 0.0
    it = 0
    max_speed = 0.0
    mass0 = float(np.sum(h) * dx)
    mom0 = float(np.sum(q) * dx)
    while t < t_end - 1e-15:
        c = np.sqrt(g * np.maximum(h, 0.0))
        a = np.abs(u) + c
        max_speed = max(max_speed, float(np.max(a)) if n else 0.0)
        dt = cfl * dx / max(float(np.max(a)) if n else 1.0, 1e-12)
        if t + dt > t_end:
            dt = t_end - t
        hh = np.concatenate(([h[0]], h, [h[-1]]))
        qq = np.concatenate(([-q[0]], q, [-q[-1]]))  # mirror wall momentum
        # local Rusanov numerical flux at each face i+1/2 (n+1 faces)
        # states L = cell i, R = cell i+1 in padded array
        hL = hh[:-1]; hR = hh[1:]
        qL = qq[:-1]; qR = qq[1:]
        uL = np.where(hL > 1e-14, qL / np.maximum(hL, 1e-300), 0.0)
        uR = np.where(hR > 1e-14, qR / np.maximum(hR, 1e-300), 0.0)
        FL_h = qL
        FL_q = qL * uL + 0.5 * g * hL * hL
        FR_h = qR
        FR_q = qR * uR + 0.5 * g * hR * hR
        cL = np.sqrt(g * np.maximum(hL, 0.0)); cR = np.sqrt(g * np.maximum(hR, 0.0))
        s = np.maximum(np.abs(uL) + cL, np.abs(uR) + cR)
        Fh = 0.5 * (FL_h + FR_h) - 0.5 * s * (hR - hL)
        Fq = 0.5 * (FL_q + FR_q) - 0.5 * s * (qR - qL)
        # zero flux at outer domain wall faces: cell i flux divergence uses
        # Fh[i+1]-Fh[i] over internal faces; wall boundary face flux has 0 mass,
        # 0.5 g h_wall^2 momentum. Padded construction: index 0 is ghost-left face.
        Fh[0] = 0.0; Fh[-1] = 0.0
        Fq[0] = 0.5 * g * hL[0] ** 2
        Fq[-1] = 0.5 * g * hR[-1] ** 2
        h = h - dt / dx * (Fh[1:] - Fh[:-1])
        q = q - dt / dx * (Fq[1:] - Fq[:-1])
        h = np.maximum(h, 0.0)
        u = np.where(h > 1e-14, q / np.maximum(h, 1e-300), 0.0)
        t += dt
        it += 1
    return dict(h=h, u=u, q=q, steps=it, mass0=mass0, mass1=float(np.sum(h) * dx),
                mom0=mom0, mom1=float(np.sum(q) * dx), max_speed=max_speed)


# ----------------------------------------------------------------------------
# Neumann one-phase Stefan solution (synthetic material, not water game numbers)
# ----------------------------------------------------------------------------
def neumann_lambda(ste: float) -> float:
    """Solve lambda*exp(lambda^2)*erf(lambda) = ste/sqrt(pi)."""
    from scipy.optimize import brentq
    from scipy.special import erf
    target = ste / math.sqrt(math.pi)
    lo, hi = 1e-9, 10.0
    f = lambda lam: lam * math.exp(lam * lam) * erf(lam) - target
    return float(brentq(f, lo, hi))


def stefan_front(t: float, alpha: float, ste: float) -> float:
    lam = neumann_lambda(ste)
    return 2.0 * lam * math.sqrt(alpha * t)


def stefan_lambda(ste: float) -> float:
    return neumann_lambda(ste)


# ----------------------------------------------------------------------------
# Ideal gas piston work (0-D)
# ----------------------------------------------------------------------------
def gas_isothermal_work(n: float, r: float, t: float, v1: float, v2: float) -> float:
    return n * r * t * math.log(v2 / v1)


def gas_adiabatic_t2(t1: float, v1: float, v2: float, gamma: float = 1.4) -> float:
    return t1 * (v1 / v2) ** (gamma - 1.0)


def gas_adiabatic_work(n: float, r: float, t1: float, v1: float, v2: float,
                       gamma: float = 1.4) -> float:
    return n * r * (t1 - gas_adiabatic_t2(t1, v1, v2, gamma)) / (gamma - 1.0)
