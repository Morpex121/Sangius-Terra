"""Two-way SPH contact prototype: rigid boxes / plates / thin walls.

Impulses are pairwise (equal/opposite), body linear+angular momentum updated from
the same impulse; moving boundary work comes only from contact impulses.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import List, Optional

import numpy as np


def _rot(theta: float):
    c = math.cos(theta); s = math.sin(theta)
    return c, s


@dataclass
class BoxBody:
    cx: float
    cz: float
    hx: float            # half size x (m)
    hz: float            # half size z (m)
    mass: float = 1.0    # kg (ignored when fixed)
    inertia: float = 1.0
    vx: float = 0.0      # m/s
    vz: float = 0.0
    omega: float = 0.0   # rad/s about +y
    theta: float = 0.0
    fixed: bool = False
    kinematic: bool = False
    restitution: float = 0.2
    name: str = "body"
    # ledgers (SI)
    impulse_on_body: np.ndarray = field(default_factory=lambda: np.zeros(2))
    work_received: float = 0.0
    contact_dissipation: float = 0.0
    contacts: int = 0

    def inverse_mass(self) -> float:
        return 0.0 if (self.fixed or self.kinematic) else 1.0 / self.mass

    def inverse_inertia(self) -> float:
        return 0.0 if (self.fixed or self.kinematic) else 1.0 / self.inertia

    def body_velocity_at(self, r_world: np.ndarray) -> np.ndarray:
        rx, rz = r_world
        return np.array([self.vx + self.omega * rz, self.vz - self.omega * rx])


@dataclass
class ContactLedger:
    fluid_impulse: np.ndarray = field(default_factory=lambda: np.zeros(2))
    body_impulse: np.ndarray = field(default_factory=lambda: np.zeros(2))
    work_on_fluid: float = 0.0
    dissipation: float = 0.0
    contacts: int = 0
    tunnel_events_naive: int = 0
    corrected_swept: int = 0


class ContactWorld:
    def __init__(self, sph, bodies: Optional[List[BoxBody]] = None):
        self.sph = sph
        self.bodies = list(bodies or [])
        self.ledger = ContactLedger()

    def _local(self, b: BoxBody, p: np.ndarray):
        c, s = _rot(b.theta)
        dx = p[0] - b.cx; dz = p[1] - b.cz
        return np.array([c * dx + s * dz, -s * dx + c * dz])

    def _world_vec(self, b: BoxBody, v: np.ndarray):
        c, s = _rot(b.theta)
        return np.array([c * v[0] - s * v[1], s * v[0] + c * v[1]])

    @staticmethod
    def _cross_y(r, f):
        # (r x F)_y = r_z*F_x - r_x*F_z in (x,z) plane
        return r[1] * f[0] - r[0] * f[1]

    def _apply_contact(self, idx: int, b: BoxBody, n_world: np.ndarray,
                       contact_point: np.ndarray, particle_mass: float):
        p = self.sph.pos[idx]
        v = self.sph.vel[idx]  # cm/s
        vp = np.array([v[0] * 0.01, v[2] * 0.01])  # m/s (x,z)
        r_vec = contact_point - np.array([b.cx, b.cz])
        vb = b.body_velocity_at(r_vec)
        vrel = vp - vb
        vn = float(np.dot(vrel, n_world))
        if vn >= 0.0:
            return
        inv_mp = 1.0 / particle_mass
        inv_mb = b.inverse_mass()
        inv_ib = b.inverse_inertia()
        cross_rn = self._cross_y(r_vec, n_world)
        denom = inv_mp + inv_mb + cross_rn * cross_rn * inv_ib
        e = b.restitution
        j = -(1.0 + e) * vn / denom
        Jp = j * n_world
        # particle velocity update (back to cm/s)
        self.sph.vel[idx, 0] += Jp[0] * inv_mp * 100.0
        self.sph.vel[idx, 2] += Jp[1] * inv_mp * 100.0
        Jb = -Jp
        if inv_mb > 0:
            b.vx += Jb[0] * inv_mb
            b.vz += Jb[1] * inv_mb
        if inv_ib > 0:
            torque = self._cross_y(r_vec, Jb)
            b.omega += torque * inv_ib
        work_on_fluid = float(np.dot(Jp, vb))
        m_eff = 1.0 / denom
        diss = 0.5 * m_eff * (1.0 - e * e) * vn * vn
        b.impulse_on_body += Jb
        b.work_received += float(np.dot(Jb, vb))
        b.contact_dissipation += diss
        b.contacts += 1
        self.ledger.fluid_impulse += Jp
        self.ledger.body_impulse += Jb
        self.ledger.work_on_fluid += work_on_fluid
        self.ledger.dissipation += diss
        self.ledger.contacts += 1

    def resolve(self, prev_pos_cm: np.ndarray, swept: bool = True):
        n = self.sph.n
        if n == 0:
            return
        for idx in range(n):
            p_cm = self.sph.pos[idx]
            r_cm = float(self.sph.radius[idx])
            p = np.array([p_cm[0], p_cm[2]]) * 0.01  # m (x,z)
            r_m = r_cm * 0.01
            prev = np.array([prev_pos_cm[idx, 0], prev_pos_cm[idx, 2]]) * 0.01
            for b in self.bodies:
                # quick reject in world (rough)
                maxr = math.hypot(b.hx, b.hz) + r_m
                if abs(p[0] - b.cx) > maxr + 0.05 and abs(prev[0] - b.cx) > maxr + 0.05 + 0.2:
                    continue
                loc = self._local(b, p)
                ploc = self._local(b, prev)
                # signed distance / closest point on axis-aligned local box
                hx, hz = b.hx, b.hz
                qx = abs(loc[0]) - hx; qz = abs(loc[1]) - hz
                hit = False
                normal_l = np.zeros(2)
                contact_l = np.zeros(2)
                pen = 0.0
                if qx <= 0 and qz <= 0:
                    # inside: choose nearest face
                    if -qx < -qz:
                        normal_l = np.array([1.0 if loc[0] >= 0 else -1.0, 0.0])
                        contact_l = np.array([normal_l[0] * hx, loc[1]])
                        pen = hx + r_m - abs(loc[0])
                    else:
                        normal_l = np.array([0.0, 1.0 if loc[1] >= 0 else -1.0])
                        contact_l = np.array([loc[0], normal_l[1] * hz])
                        pen = hz + r_m - abs(loc[1])
                    hit = True
                else:
                    cx = max(-hx, min(hx, loc[0]))
                    cz = max(-hz, min(hz, loc[1]))
                    delta = loc - np.array([cx, cz])
                    dist = float(np.hypot(delta[0], delta[1]))
                    if dist < r_m:
                        if dist > 1e-15:
                            normal_l = delta / dist
                            pen = r_m - dist
                        else:
                            # particle center exactly on box edge/outside corner
                            normal_l = np.array([1.0 if loc[0] >= 0 else -1.0, 0.0])
                            pen = r_m
                        contact_l = np.array([cx, cz])
                        hit = True
                if hit:
                    n_world = self._world_vec(b, normal_l)
                    # position correction: push particle out along normal
                    correction = pen  # m
                    p_cm = self.sph.pos[idx]
                    p_cm[0] += n_world[0] * correction * 100.0
                    p_cm[2] += n_world[1] * correction * 100.0
                    contact_world = np.array([b.cx, b.cz]) + self._world_vec(b, contact_l)
                    self._apply_contact(idx, b, n_world, contact_world, float(self.sph.mass[idx]))
                    p = np.array([p_cm[0], p_cm[2]]) * 0.01
                elif swept:
                    # swept segment vs expanded AABB in local frame
                    d = loc - ploc
                    ex = hx + r_m; ez = hz + r_m
                    tmin, tmax = 0.0, 1.0
                    naxis = 0; nsign = 0.0
                    ok = True
                    for ax in range(2):
                        e = ex if ax == 0 else ez
                        if abs(d[ax]) < 1e-15:
                            if ploc[ax] < -e or ploc[ax] > e:
                                ok = False; break
                        else:
                            t1 = (-e - ploc[ax]) / d[ax]
                            t2 = (e - ploc[ax]) / d[ax]
                            if t1 > t2: t1, t2 = t2, t1
                            if t1 > tmin:
                                tmin = t1; naxis = ax; nsign = -1.0 if d[ax] > 0 else 1.0
                            if t2 < tmax: tmax = t2
                            if tmin > tmax:
                                ok = False; break
                    p0_inside = (abs(ploc[0]) <= ex and abs(ploc[1]) <= ez)
                    if ok and (not p0_inside) and 0.0 <= tmin <= 1.0:
                        normal_l = np.zeros(2)
                        normal_l[naxis] = nsign
                        hitpoint_l = ploc + tmin * d
                        contact_l = np.array([max(-hx, min(hx, hitpoint_l[0])),
                                              max(-hz, min(hz, hitpoint_l[1]))])
                        n_world = self._world_vec(b, normal_l)
                        p_cm = np.array([b.cx, b.cz]) + self._world_vec(b, hitpoint_l)
                        self.sph.pos[idx, 0] = p_cm[0] * 100.0
                        self.sph.pos[idx, 2] = p_cm[1] * 100.0
                        contact_world = np.array([b.cx, b.cz]) + self._world_vec(b, contact_l)
                        self._apply_contact(idx, b, n_world, contact_world, float(self.sph.mass[idx]))
                        self.ledger.corrected_swept += 1
                        p = p_cm
                else:
                    # naive mode: detect missed tunneling when segment crossed body
                    # center plane and final is on the other side, outside
                    if (ploc[0] - b.cx) * 0.0 == 0.0:
                        pass
                    p0x = prev[0] - b.cx; p1x = p[0] - b.cx
                    if p0x < -b.hx and p1x > b.hx and abs(p[1] - b.cz) < b.hz:
                        self.ledger.tunnel_events_naive += 1

    def step(self, dt_s: float, compute_cfl: bool = True, swept: bool = True):
        sph = self.sph
        if sph.n == 0:
            return
        # prescribed kinematic body motion (linear; constant velocity)
        for b in self.bodies:
            if b.kinematic or (b.fixed and abs(b.vx) + abs(b.vz) > 0):
                b.cx += b.vx * dt_s
                b.cz += b.vz * dt_s
                b.theta += b.omega * dt_s
        sph.compute_density_pressure()
        nsub = sph.cfl_substeps(dt_s) if compute_cfl else 1
        sph.last_substeps = nsub
        dt_sub = dt_s / nsub
        for k in range(nsub):
            prev = sph.pos.copy()
            sph.forces(float(dt_sub))
            # dynamic bodies integrate after contact impulses from previous step;
            # contact impulses applied in this resolve update velocity for next step
            self.resolve(prev, swept=swept)
            if sph.has_boundary:
                sph.resolve_boundary()
            if k + 1 < nsub:
                sph.compute_density_pressure()
        # integrate dynamic bodies over dt (using post-contact velocities)
        for b in self.bodies:
            if not b.fixed and not b.kinematic:
                b.cx += b.vx * dt_s
                b.cz += b.vz * dt_s
                b.theta += b.omega * dt_s
