"""Hydrostatic-consistent initialisation for the corrected SPH candidate (PROPOSED_ADAPTER)."""
from __future__ import annotations

import math
import numpy as np


def hydrostatic_spacings(nz: int, dx_cm: float, rho0: float, B: float,
                         gamma: float, g_cm_s2: float) -> np.ndarray:
    """Vertical layer spacings (cm) from top (free surface) to bottom for a
    weakly-compressible Tait hydrostatic column: rho(d)=rho0*(1+(g-1)/g*rho0*g*d/B)^(1/(g-1)),
    layer mass per area = rho0*dx. Returns array top->bottom."""
    dz = np.full(nz, dx_cm, dtype=float)
    for _ in range(4):
        cap = ((gamma - 1.0) / gamma) * (rho0 * g_cm_s2 * 1e-4) / B  # careful: use cm-consistent
        # Work in cm/g: pressure in Pa = kg/(m s2); hydrostatic p = rho0 * g_m_s2 * depth_m.
        # For Tait nonlinear profile use y = 1 + (gamma-1)/gamma * rho0 * g_m_s2 * depth_m / B
        # with depth_m = depth_cm * 0.01.
        s = 0.0
        new = np.zeros(nz)
        for k in range(nz):
            dz_guess = new[k] if False else dz[k]
            s_mid = s + 0.5 * dz_guess
            depth_m = s_mid * 0.01
            y = 1.0 + (gamma - 1.0) / gamma * (rho0 * (g_cm_s2 * 0.01) * depth_m) / B
            rho = rho0 * (max(y, 1.0) ** (1.0 / (gamma - 1.0)))
            dz_new = rho0 * dx_cm / rho
            new[k] = dz_new
            s += dz_new
        dz = new
    return dz


def add_hydrostatic_block(core, origin_xyz, nx: int, ny: int, nz: int, dx_cm: float,
                          rho0: float, B: float, gamma: float, g_cm_s2: float,
                          periodic_xy_centers: bool = False):
    """Add nx*ny*nz particles on a cubic lattice with hydrostatic vertical spacing.
    origin_xyz = (x_min, y_min, z_floor_cm). x/y centers at +0.5dx lattice;
    z layers compressed from floor to free surface using hydrostatic_spacings."""
    dz_top_down = hydrostatic_spacings(nz, dx_cm, rho0, B, gamma, g_cm_s2)
    dz_bottom_up = dz_top_down[::-1]
    # cumulative centers from floor
    zc = []
    z = 0.0
    for dz in dz_bottom_up:
        zc.append(z + 0.5 * dz)
        z += dz
    total_h = z
    m = rho0 * dx_cm ** 3 * 1e-6
    ox, oy, oz = [float(v) for v in origin_xyz]
    if periodic_xy_centers:
        for k in range(nz):
            core.add_particle([ox, oy, oz + zc[k]], [0, 0, 0], m, radius=dx_cm)
    else:
        for k in range(nz):
            for j in range(ny):
                for i in range(nx):
                    core.add_particle([ox + (i + 0.5) * dx_cm, oy + (j + 0.5) * dx_cm, oz + zc[k]],
                                      [0, 0, 0], m, radius=dx_cm)
    return dict(total_height_cm=float(total_h), nominal_height_cm=float(nz * dx_cm),
                layer_z_centers_cm=[float(oz + v) for v in zc],
                layer_dz_cm=[float(v) for v in dz_bottom_up])
