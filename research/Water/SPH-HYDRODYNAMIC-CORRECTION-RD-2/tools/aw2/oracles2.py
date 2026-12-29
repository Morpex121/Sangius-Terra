"""RD-2 measurement helpers / independent oracles (Ritter material front, pressure metrics)."""
from __future__ import annotations

import math
import numpy as np


def ritter_particle_front(t: float, x0: float, h0: float, g: float = 9.81) -> float:
    """Continuum material trajectory for a particle initially at x0<0 (dam at 0)
    in the Ritter dry-bed solution. Valid before wall reflection; x0 is the initial
    position of the leading SPH column center (dx/2 behind the dam).
    For x0=0 this gives 2*c0*t; for x0<0 head arrival t0=-x0/c0 and
    x(t) = 2 c0 t + C t^(2/3), C=(x0-2 c0 t0)/t0^(2/3)."""
    c0 = math.sqrt(g * h0)
    if x0 >= 0.0:
        return 2.0 * c0 * t
    t0 = -x0 / c0
    if t <= t0:
        return x0
    C = (x0 - 2.0 * c0 * t0) / (t0 ** (2.0 / 3.0))
    return 2.0 * c0 * t + C * (t ** (2.0 / 3.0))


def pressure_profile_metrics(z_cm, pressure_pa, h_particle_cm, dx_cm,
                             rho0=1000.0, g=9.81):
    """Interior/boundary hydrostatic metrics from a vertical column/block profile.
    Free surface height estimated from top layer center + half local spacing."""
    z = np.asarray(z_cm, dtype=float)
    P = np.asarray(pressure_pa, dtype=float)
    zsort = np.sort(z)
    sp = np.diff(zsort)
    dz_top = float(sp[-1]) if len(sp) else dx_cm
    ztop = float(zsort[-1]) + 0.5 * dz_top
    depth = ztop - z
    oracle = rho0 * g * depth * 0.01  # Pa
    interior = (depth >= 2.0 * dx_cm) & (z >= 2.0 * dx_cm)
    boundary = ~interior
    out = dict(ztop_cm=ztop, depth_cm=depth.tolist(), oracle_pa=oracle.tolist(),
               pressure_pa=P.tolist(), interior_mask=interior.tolist(),
               boundary_mask=boundary.tolist())
    if np.any(interior):
        oi = oracle[interior]; pi = P[interior]
        rel_l1 = float(np.sum(np.abs(pi - oi)) / max(np.sum(oi), 1e-12))
        abs_err = np.abs(pi - oi)
        rel_each = abs_err / np.maximum(oi, 1e-12)
        k = float(np.dot(pi, oi) / max(np.dot(oi, oi), 1e-30))
        resid = np.abs(pi - k * oi) / np.maximum(oi, 1e-12)
        out.update(interior_rel_l1=rel_l1,
                   interior_rel_max=float(np.max(rel_each)),
                   interior_rel_mean=float(np.mean(rel_each)),
                   interior_abs_max_pa=float(np.max(abs_err)),
                   slope_ratio=k, slope_error=float(abs(k - 1.0)),
                   slope_max_residual=float(np.max(resid)),
                   interior_count=int(np.sum(interior)))
    if np.any(boundary):
        ob = oracle[boundary]; pb = P[boundary]
        out.update(boundary_rel_l1=float(np.sum(np.abs(pb - ob)) / max(np.sum(ob), 1e-12)),
                   boundary_rel_max=float(np.max(np.abs(pb - ob) / np.maximum(ob, 1e-12))),
                   boundary_count=int(np.sum(boundary)))
    return out


def binned_depth_profile(pos_x_cm, mass_kg, dx_cm, y_period_cm, rho0=1000.0,
                         x_max_cm=120.0, bin_cm=2.0):
    edges = np.arange(0.0, x_max_cm + 1e-9, bin_cm)
    hbin = np.zeros(len(edges) - 1)
    area = bin_cm * y_period_cm * 1e-4  # m^2
    for x, m in zip(pos_x_cm, mass_kg):
        bi = min(max(int(x // bin_cm), 0), len(hbin) - 1)
        hbin[bi] += m / (rho0 * area)
    xc = (edges[:-1] + edges[1:]) / 2.0 / 100.0
    return xc, hbin
