"""Existing-law SPH mirror (WaterSphCore.*) in cm internals, float64 numpy.

PROPOSED ADAPTER extension: optional y_periodic (period in cm) used only for the
2-D channel comparison against shallow water; default 0 == production box geometry.
Mutation toggles (mut_*) exist only for Gate G mutation testing and default OFF.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Optional

import numpy as np

from .config import (B_TAIT, GAMMA_TAIT, MU_WATER, RHO0, SPH_ACTIVE_CAP_GLOBAL,
                     SPH_ACTIVE_CAP_LOCAL, SPH_G_CM, SPH_GRAIN_RADIUS_CM,
                     SPH_RESTITUTION, SPH_WAKE_IMPACT_CM_S)

KINDA = 1.0e-4


def poly6_w(dist, h):
    d = np.asarray(dist, dtype=float)
    hh = np.asarray(h, dtype=float)
    t = 315.0 / (64.0 * math.pi * np.power(hh, 9.0))
    q = np.maximum(hh * hh - d * d, 0.0)
    w = t * q * q * q
    return np.where((d >= 0.0) & (d < hh), w, 0.0)


def poly6_grad(diff, h):
    d = np.sqrt(np.sum(diff * diff, axis=-1))
    hh = np.asarray(h, dtype=float)
    t = -945.0 / (32.0 * math.pi * np.power(hh, 9.0))
    q = np.maximum(hh * hh - d * d, 0.0)
    coeff = t * q * q
    return diff * coeff[..., None]


def tait_p(rho_kg_m3, rho0=RHO0, b=B_TAIT, gamma=GAMMA_TAIT):
    r = np.maximum(rho_kg_m3, KINDA)
    return b * (np.power(r / rho0, gamma) - 1.0)


def tait_u_specific(rho_kg_m3, rho0=RHO0, b=B_TAIT, gamma=GAMMA_TAIT):
    """u(rho)=int_{rho0}^{rho} P/rho'^2 d rho' (J/kg), Tait barotropic."""
    s = np.maximum(np.asarray(rho_kg_m3, dtype=float) / rho0, 1e-9)
    return (b / rho0) * ((np.power(s, gamma - 1.0) - 1.0) / (gamma - 1.0) + 1.0 / s - 1.0)


@dataclass
class SphParams:
    rest_density: float = 1000.0
    stiffness_pa: float = 2000.0
    poly_gamma: float = 7.0
    viscosity: float = 0.018
    gravity_cm_s2: float = 980.0
    boundary_restitution: float = 0.2
    wake_impact_speed_cm_s: float = 100.0
    micro_speed_cm_s: float = 1.0
    grain_radius_cm: float = 2.0


class SphCore:
    def __init__(self, params: Optional[SphParams] = None):
        self.p = params or SphParams()
        self.pos = np.zeros((0, 3))
        self.vel = np.zeros((0, 3))
        self.mass = np.zeros(0)
        self.radius = np.zeros(0)
        self.density = np.zeros(0)
        self.pressure = np.zeros(0)
        self.temp = np.zeros(0)
        self.ids = np.zeros(0, dtype=np.int64)
        self.next_id = 1
        self.has_boundary = False
        self.lo = np.zeros(3)
        self.hi = np.zeros(3)
        self.last_substeps = 0
        self.wall_impulse = np.zeros(3)
        self.wall_hits = 0
        self.y_periodic = 0.0
        self.neighbor_stats = dict(avg=0.0, max=0, pairs=0)
        # mutation toggles (Gate G only, default OFF)
        self.mut_asymmetric_force = False
        self.mut_boundary_leak = False
        self.mut_wrong_dt = False
        self.mut_lost_mass_drop = False
        self.ledger: list[dict] = []

    @property
    def n(self) -> int:
        return int(self.pos.shape[0])

    def add_particle(self, pos, vel, mass, radius=None, temp=293.15) -> int:
        r = self.p.grain_radius_cm if radius is None else radius
        self.pos = np.vstack([self.pos, np.asarray(pos, dtype=float)[None, :]])
        self.vel = np.vstack([self.vel, np.asarray(vel, dtype=float)[None, :]])
        self.mass = np.append(self.mass, float(mass))
        self.radius = np.append(self.radius, float(r))
        self.density = np.append(self.density, self.p.rest_density)
        self.pressure = np.append(self.pressure, 0.0)
        self.temp = np.append(self.temp, float(temp))
        self.ids = np.append(self.ids, self.next_id)
        self.next_id += 1
        return self.n - 1

    def add_lattice_block(self, origin_xyz, nx, ny, nz, dx_cm, vel=(0, 0, 0),
                          rho0=None):
        """Lattice positions origin + (i,j,k)*dx; m=rho0*dx^3*1e-6 kg, r=dx_cm."""
        rho = self.p.rest_density if rho0 is None else rho0
        m = rho * dx_cm ** 3 * 1e-6
        o = np.asarray(origin_xyz, dtype=float)
        for k in range(nz):
            for j in range(ny):
                for i in range(nx):
                    self.add_particle(o + np.array([i, j, k]) * dx_cm, vel, m,
                                      radius=dx_cm)
        return self.n

    def set_boundary(self, lo, hi):
        self.lo = np.asarray(lo, dtype=float)
        self.hi = np.asarray(hi, dtype=float)
        self.has_boundary = True

    def _image_shifts(self):
        if self.y_periodic and self.y_periodic > 0:
            return (-self.y_periodic, 0.0, self.y_periodic)
        return (0.0,)

    def compute_density_pressure(self):
        n = self.n
        if n == 0:
            return
        H = 2.0 * self.radius
        # density: self + sum_j m_j W(d_ij(n), H_j)
        rho_cm3 = self.mass * poly6_w(np.zeros(n), H)  # self term W(0,H_i)
        pos = self.pos
        # base diff: pos[i]-pos[j] with shape (n,n,3)
        diff0 = pos[:, None, :] - pos[None, :, :]
        pair_h = H[None, :]  # neighbour's H_j used for density
        for shift in self._image_shifts():
            diff = diff0.copy()
            if shift != 0.0:
                diff[:, :, 1] += shift
            d = np.sqrt(np.sum(diff * diff, axis=2))
            if shift == 0.0:
                np.fill_diagonal(d, np.inf)  # self term already added above
            w = poly6_w(d, np.broadcast_to(pair_h, d.shape))
            rho_cm3 += w @ self.mass
        self.density = rho_cm3 * 1e6  # kg/m3
        self.pressure = tait_p(self.density, self.p.rest_density,
                               self.p.stiffness_pa, self.p.poly_gamma)

    def cfl_substeps(self, dt_s: float) -> int:
        if dt_s <= 0 or self.n == 0:
            return 1
        H = 2.0 * self.radius
        hmax = float(np.max(H))
        if hmax <= KINDA:
            return 1
        rho_max = max(self.p.rest_density, float(np.max(self.density)))
        vmax = float(np.max(np.sqrt(np.sum(self.vel * self.vel, axis=1)))) if self.n else 0.0
        c0 = 100.0 * math.sqrt(self.p.stiffness_pa * self.p.poly_gamma / self.p.rest_density)
        cs = c0 * (rho_max / self.p.rest_density) ** 3
        nu = self.p.viscosity / self.p.rest_density * 1e4
        dt_limit = 0.4 * hmax / max(cs, KINDA)
        if vmax > KINDA:
            dt_limit = min(dt_limit, 0.4 * hmax / vmax)
        dt_limit = min(dt_limit, 0.125 * hmax * hmax / max(nu, KINDA))
        dt_limit = max(dt_limit, KINDA)
        return max(1, int(math.ceil(dt_s / dt_limit)))

    def _pair_accel(self, diff, pair_h, pi, pj, rho_i, rho_j, m_i, m_j):
        """Return accel contribution on i from j for ordered pairs (broadcast arrays)."""
        pass

    def forces(self, dt_s: float):
        n = self.n
        if n == 0:
            return
        dt = dt_s * (2.0 if self.mut_wrong_dt else 1.0)
        pos = self.pos
        H = 2.0 * self.radius
        acc = np.zeros((n, 3))
        acc[:, 2] = -self.p.gravity_cm_s2
        if n > 1:
            iu, ju = np.triu_indices(n, k=1)
            diff0 = pos[iu] - pos[ju]
            Hi = H[iu]; Hj = H[ju]
            pair_h_base = np.maximum(Hi, Hj)
            for shift in self._image_shifts():
                diff = diff0.copy()
                if shift != 0.0:
                    diff[:, 1] += shift
                dist = np.sqrt(np.sum(diff * diff, axis=1))
                support = (dist > KINDA) & (dist < pair_h_base)
                if not np.any(support):
                    continue
                ii = iu[support]; jj = ju[support]
                sd = diff[support]; sdist = dist[support]; sph = pair_h_base[support]
                POverRho = (self.pressure[ii] + self.pressure[jj]) / (
                    self.density[ii] * self.density[jj]) * 1e10  # 100^5
                grad = poly6_grad(sd, sph)
                # unified exact production form:
                # a_i -= m_j * POverRho * Grad ; a_j += m_i * POverRho * Grad
                ci = (self.mass[jj] * POverRho)[:, None] * grad
                cj = (self.mass[ii] * POverRho)[:, None] * grad
                for ax in range(3):
                    acc[:, ax] += np.bincount(ii, weights=-ci[:, ax], minlength=n)
                    if not self.mut_asymmetric_force:
                        acc[:, ax] += np.bincount(jj, weights=+cj[:, ax], minlength=n)
                mu = self.p.viscosity
                if mu > 0:
                    w = poly6_w(sdist, sph)
                    rel = self.vel[jj] - self.vel[ii]
                    damp = (mu * 10.0 * w)[:, None] * rel
                    mi = np.maximum(self.mass[ii], KINDA)
                    mj = np.maximum(self.mass[jj], KINDA)
                    for ax in range(3):
                        acc[:, ax] += np.bincount(ii, weights=damp[:, ax] / mi, minlength=n)
                        acc[:, ax] -= np.bincount(jj, weights=damp[:, ax] / mj, minlength=n)
        self.vel = self.vel + acc * dt
        self.pos = self.pos + self.vel * dt
        if self.y_periodic and self.y_periodic > 0:
            # wrap y; gravity y=0 so images keep physical equivalence
            self.pos[:, 1] = np.mod(self.pos[:, 1], self.y_periodic)

    def resolve_boundary(self) -> np.ndarray:
        dp_wall = np.zeros(3)
        if not self.has_boundary or self.n == 0:
            return dp_wall
        rest = self.p.boundary_restitution
        impact = self.p.wake_impact_speed_cm_s
        for i in range(self.n):
            r = float(self.radius[i])
            for ax in range(3):
                if self.mut_boundary_leak and ax == 2:
                    continue  # mutated: floor leak -> particle falls out
                if self.pos[i, ax] < self.lo[ax] + r:
                    self.pos[i, ax] = self.lo[ax] + r
                    if self.vel[i, ax] < 0:
                        self.wall_hits += 1
                        inc = -self.vel[i, ax]
                        v_old = self.vel[i, ax]
                        self.vel[i, ax] = (inc * rest) if inc >= impact else 0.0
                        dp_wall[ax] += self.mass[i] * (v_old - self.vel[i, ax])
                if self.pos[i, ax] > self.hi[ax] - r:
                    self.pos[i, ax] = self.hi[ax] - r
                    if self.vel[i, ax] > 0:
                        self.wall_hits += 1
                        inc = self.vel[i, ax]
                        v_old = self.vel[i, ax]
                        self.vel[i, ax] = (-inc * rest) if inc >= impact else 0.0
                        dp_wall[ax] += self.mass[i] * (v_old - self.vel[i, ax])
        self.wall_impulse += dp_wall
        if self.mut_lost_mass_drop:
            # mutated representation transition drops a slice of particles
            if self.n > 2:
                keep = np.arange(self.n) != 0
                self.pos = self.pos[keep]; self.vel = self.vel[keep]
                self.mass = self.mass[keep]; self.radius = self.radius[keep]
                self.density = self.density[keep]; self.pressure = self.pressure[keep]
                self.temp = self.temp[keep]; self.ids = self.ids[keep]
        return dp_wall

    def step(self, dt_s: float, compute_cfl: bool = True):
        if self.n == 0:
            return
        self.compute_density_pressure()
        nsub = self.cfl_substeps(dt_s) if compute_cfl else 1
        self.last_substeps = nsub
        dt_sub = dt_s / nsub
        for k in range(nsub):
            self.forces(float(dt_sub))
            self.resolve_boundary()
            if k + 1 < nsub:
                self.compute_density_pressure()

    # ---- diagnostics (SI) -------------------------------------------------
    def metrics(self) -> dict:
        n = self.n
        if n == 0:
            return dict(n=0, mass=0.0, com=[0, 0, 0], momentum=[0, 0, 0],
                        angular_momentum=[0, 0, 0], ke_j=0.0, pe_j=0.0, uc_j=0.0,
                        energy_j=0.0, vmax_cm_s=0.0, pressure_min=0.0,
                        pressure_max=0.0, density_min=0.0, density_max=0.0,
                        substeps=self.last_substeps)
        m = self.mass
        v = self.vel
        r = self.pos
        mass = float(np.sum(m))
        com_cm = np.sum(m[:, None] * r, axis=0) / mass
        mom_kg_cm = np.sum(m[:, None] * v, axis=0)
        r_cm = r - com_cm[None, :]
        L = np.sum(m[:, None] * np.cross(r_cm, v), axis=0) * 1e-4  # kg m^2/s
        ke = 0.5 * float(np.sum(m * np.sum(v * v, axis=1))) * 1e-4
        peg = np.sum(m * self.p.gravity_cm_s2 * (r[:, 2] * 0.01)) * 1e-4
        uc = float(np.sum(m * tait_u_specific(self.density, self.p.rest_density,
                                              self.p.stiffness_pa, self.p.poly_gamma)))
        return dict(
            n=n, mass=mass,
            com=(com_cm * 0.01).tolist(),
            momentum=(mom_kg_cm * 0.01).tolist(),
            angular_momentum=L.tolist(),
            ke_j=ke, pe_j=float(peg), uc_j=uc, energy_j=ke + float(peg) + uc,
            vmax_cm_s=float(np.max(np.sqrt(np.sum(v * v, axis=1)))),
            pressure_min=float(np.min(self.pressure)),
            pressure_max=float(np.max(self.pressure)),
            density_min=float(np.min(self.density)),
            density_max=float(np.max(self.density)),
            substeps=self.last_substeps,
        )

    def neighbor_counts(self) -> dict:
        n = self.n
        if n == 0:
            return dict(avg=0.0, max=0, pairs=0)
        H = 2.0 * self.radius
        diff = self.pos[:, None, :] - self.pos[None, :, :]
        d = np.sqrt(np.sum(diff * diff, axis=2))
        mask = (d > KINDA) & (d < np.maximum(H[:, None], H[None, :]))
        np.fill_diagonal(mask, False)
        counts = np.sum(mask, axis=1)
        self.neighbor_stats = dict(avg=float(np.mean(counts)), max=int(np.max(counts)),
                                   pairs=int(np.sum(mask)) // 2)
        return self.neighbor_stats

    def serialized_bytes_estimate(self) -> int:
        # exact canonical binary size of arrays + metadata
        total = 0
        for a in (self.pos, self.vel, self.mass, self.radius, self.density,
                  self.pressure, self.temp, self.ids):
            total += a.nbytes
        return total + 64
