"""OFFLINE_MODEL_ONLY mirror of Game/Source/Game/Runes/WaterSphCore.{h,cpp}.

Purpose: reproducible Gate A/B/C offline scenarios when the exclusive UE/UBT slot is
not available (LEASE_BLOCKED).  This is NOT the UE binary and NOT a substitute for
UE automation evidence.  Formulas, float32 field rounding, branch order and
constants follow the pinned source (base SHA recorded by the caller).  Vectorised
reductions may differ from UE float rounding in the last ulps; pair/oracle checks
are compared against independently computed double/SI values with explicit
tolerances.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Any

import numpy as np

F32 = np.float32
PI32 = F32(3.14159265358979323846)
KINDA = F32(1.0e-4)
M5_TO_CM5 = F32(1.0e10)


def f32(x: Any) -> np.float32:
    return F32(x)


def poly6_w(dist: Any, h: Any) -> Any:
    """Poly6W(float DistCm, float H) from WaterSphCore.cpp:16-22."""
    d = np.asarray(dist, dtype=np.float32)
    hh = np.asarray(h, dtype=np.float32)
    t = F32(315.0) / (F32(64.0) * PI32 * np.power(hh, F32(9.0)))
    q = hh * hh - d * d
    w = t * q * q * q
    return np.where((d >= F32(0.0)) & (d < hh), w, F32(0.0))


def poly6_grad(diff: np.ndarray, h: np.ndarray) -> np.ndarray:
    """Poly6GradW(Diff, H) from WaterSphCore.cpp:24-31 (double vector * float coeff)."""
    d = np.sqrt(np.sum(diff * diff, axis=-1)).astype(np.float32)
    hh = np.asarray(h, dtype=np.float32)
    t = -F32(945.0) / (F32(32.0) * PI32 * np.power(hh, F32(9.0)))
    q = hh * hh - d * d
    coeff = (t * q * q).astype(np.float64)
    return diff * coeff[..., None]


def pressure_of(rho: Any, rho0: Any, stiff: Any, gamma: Any) -> Any:
    r = np.maximum(np.asarray(rho, dtype=np.float32), KINDA)
    r0 = F32(rho0)
    return F32(stiff) * (np.power(r / r0, F32(gamma)) - F32(1.0))


@dataclass
class Volume:
    bounds_min: np.ndarray = field(default_factory=lambda: np.zeros(3))
    bounds_max: np.ndarray = field(default_factory=lambda: np.zeros(3))
    bounds_valid: bool = False
    mass_kg: float = 0.0
    density_kg_m3: float = 1000.0
    surface_z_cm: float = 0.0
    temperature_k: float = 293.15
    b_well_mixed: bool = True
    b_frozen: bool = False


@dataclass
class Params:
    rest_density: float = 1000.0
    stiffness_pa: float = 2000.0
    poly_gamma: float = 7.0
    viscosity: float = 0.018
    gravity_cm_s2: float = 980.0
    fixed_dt_s: float = 1.0 / 60.0
    grain_radius_near_cm: float = 2.0
    grain_radius_far_cm: float = 8.0
    split_radius_max_cm: float = 12.0
    active_cap_global: int = 4096
    active_cap_local: int = 512
    wake_impact_speed_cm_s: float = 100.0
    wake_body_speed_cm_s: float = 50.0
    wake_field_energy_j: float = 1000.0
    boundary_restitution: float = 0.2
    micro_speed_cm_s: float = 1.0
    micro_amplitude_cm: float = 2.0
    sleep_energy_j: float = 50.0
    sleep_frames_required: int = 30
    sleep_cooldown_frames: int = 60
    latent_fusion_j_per_kg: float = 350016.0


class Core:
    HARD_PARTICLE_LIMIT = 4096

    def __init__(self) -> None:
        self.params = Params()
        self.volume = Volume()
        self.pos = np.zeros((0, 3), dtype=np.float64)
        self.vel = np.zeros((0, 3), dtype=np.float64)
        self.mass = np.zeros(0, dtype=np.float32)
        self.radius = np.zeros(0, dtype=np.float32)
        self.density = np.zeros(0, dtype=np.float32)
        self.pressure = np.zeros(0, dtype=np.float32)
        self.energy = np.zeros(0, dtype=np.float32)
        self.temp = np.zeros(0, dtype=np.float64)
        self.tier = np.zeros(0, dtype=np.int32)
        self.low = np.zeros(0, dtype=np.int32)
        self.cool = np.zeros(0, dtype=np.int32)
        self.ids = np.zeros(0, dtype=np.int64)
        self.region = np.zeros(0, dtype=np.int32)
        self.next_id = 1
        self.ledger: list[dict[str, Any]] = []
        self.refusals = 0
        self.mass_guard_violations = 0
        self.last_substeps = 0
        self.peak_sleep_cells = 0
        self.sleep_loss_j = 0.0
        self.sleep_loss_p = 0.0
        self.sleep_loss_l = 0.0
        self.b_thaw_pending = False
        self.boundary_min = np.zeros(3)
        self.boundary_max = np.zeros(3)
        self.has_boundary = False
        self.frozen_cells: dict[str, np.ndarray] | None = None
        self.freeze_events = 0
        self.thaw_events = 0
        self.coarsen_fines = 0

    def n(self) -> int:
        return int(self.pos.shape[0])

    def _append(self, p: dict[str, Any]) -> int:
        self.pos = np.vstack([self.pos, np.asarray(p["pos"], dtype=np.float64)[None, :]])
        self.vel = np.vstack([self.vel, np.asarray(p["vel"], dtype=np.float64)[None, :]])
        for name, val, dt in [
            ("mass", p["mass"], np.float32), ("radius", p["radius"], np.float32),
            ("density", p["density"], np.float32), ("pressure", p["pressure"], np.float32),
            ("energy", p["energy"], np.float32), ("temp", p["temp"], np.float64),
            ("tier", p["tier"], np.int32), ("low", p["low"], np.int32),
            ("cool", p["cool"], np.int32), ("ids", p["id"], np.int64),
            ("region", p["region"], np.int32),
        ]:
            arr = getattr(self, name)
            setattr(self, name, np.append(arr, dt(val)))
        return self.n() - 1

    def add_particle(self, pos, vel, mass, tier=1) -> int:
        if self.frozen_cells is not None or self.n() >= self.HARD_PARTICLE_LIMIT:
            self.refusals += 1
            return 0
        r = float(self.params.grain_radius_near_cm if tier == 1 else self.params.grain_radius_far_cm)
        rho = float(self.volume.density_kg_m3 if self.volume.density_kg_m3 > 0 else self.params.rest_density)
        v = np.asarray(vel, dtype=np.float64)
        m = F32(mass)
        e = F32(0.5) * m * np.float32(np.sum(v * v)) / F32(10000.0)
        temp = float(self.volume.temperature_k if self.volume.temperature_k > 0 else 293.15)
        pid = self.next_id
        self.next_id += 1
        idx = self._append(dict(pos=pos, vel=vel, mass=m, radius=F32(r), density=F32(rho),
                                pressure=F32(0), energy=e, temp=temp, tier=int(tier),
                                low=0, cool=0, id=pid, region=0))
        self._guard_mass_radius(float(m), r)
        return idx

    def _guard_mass_radius(self, mass: float, radius: float) -> None:
        if mass <= float(KINDA) or radius <= float(KINDA):
            return
        rho0 = self.volume.density_kg_m3 if self.volume.density_kg_m3 > 0 else self.params.rest_density
        rho_self = F32(mass) * poly6_w(F32(0.0), F32(2.0) * F32(radius)) * F32(1e6)
        if rho_self > 8.0 * rho0 or rho_self < 0.05 * rho0:
            self.mass_guard_violations += 1

    def add_lattice_grain(self, pos, vel, dx, tier=1) -> int:
        rho = self.volume.density_kg_m3 if self.volume.density_kg_m3 > 0 else self.params.rest_density
        dxf = F32(dx)
        m = F32(rho) * dxf * dxf * dxf * F32(1e-6)
        before = self.n()
        self.add_particle(pos, vel, m, tier)
        if self.n() == before:
            return -1
        self.radius[-1] = dxf
        return before

    def set_volume(self, v: Volume) -> None:
        if self.frozen_cells is not None:
            if not v.b_frozen or v.mass_kg != self.volume.mass_kg:
                self.refusals += 1
                return
            self.frozen_cells["temp"][:] = v.temperature_k
        self.b_thaw_pending = self.volume.b_frozen and not v.b_frozen
        self.volume = v

    def set_boundary(self, bmin, bmax) -> None:
        self.boundary_min = np.asarray(bmin, dtype=np.float64)
        self.boundary_max = np.asarray(bmax, dtype=np.float64)
        self.has_boundary = True

    def compute_density_pressure(self) -> None:
        n = self.n()
        if n == 0:
            return
        h = F32(2.0) * self.radius  # float32
        diff = self.pos[:, None, :] - self.pos[None, :, :]
        dist = np.sqrt(np.sum(diff * diff, axis=2)).astype(np.float32)
        w = poly6_w(dist, h[None, :])
        rho = np.sum(self.mass[None, :] * w, axis=1, dtype=np.float32)
        self.density = rho * F32(1e6)
        self.pressure = pressure_of(self.density, self.params.rest_density,
                                    self.params.stiffness_pa, self.params.poly_gamma).astype(np.float32)

    def cfl_substep_count(self, dt: float) -> int:
        if dt <= 0 or self.n() == 0:
            return 1
        h = F32(2.0) * self.radius
        hmax = float(np.max(h))
        rhomax = max(float(self.params.rest_density), float(np.max(self.density)))
        vmax = float(np.max(np.sqrt(np.sum(self.vel * self.vel, axis=1))))
        if hmax <= float(KINDA):
            return 1
        rho0 = F32(self.params.rest_density)
        c0 = F32(100.0) * np.sqrt(F32(self.params.stiffness_pa) * F32(self.params.poly_gamma) / rho0)
        cs = c0 * np.power(F32(rhomax) / rho0, F32(3.0))
        nu = F32(self.params.viscosity) / rho0 * F32(1e4)
        dt_limit = F32(0.4) * F32(hmax) / max(cs, KINDA)
        if vmax > float(KINDA):
            dt_limit = min(dt_limit, F32(0.4) * F32(hmax) / F32(vmax))
        dt_limit = min(dt_limit, F32(0.125) * F32(hmax) * F32(hmax) / max(nu, KINDA))
        dtl = max(float(dt_limit), float(KINDA))
        return max(1, int(math.ceil(float(dt) / dtl)))

    def step_forces(self, dt: float, accel_out: np.ndarray | None = None) -> np.ndarray:
        n = self.n()
        g = F32(self.params.gravity_cm_s2)
        accel = np.zeros((n, 3), dtype=np.float64)
        accel[:, 2] = -float(g)
        if n > 1:
            iu, ju = np.triu_indices(n, k=1)
            hi = F32(2.0) * self.radius[iu]
            hj = F32(2.0) * self.radius[ju]
            pair_h = np.maximum(hi, hj)
            diff = self.pos[iu] - self.pos[ju]
            dist = np.sqrt(np.sum(diff * diff, axis=1)).astype(np.float32)
            support = (dist > KINDA) & (dist < pair_h)
            if np.any(support):
                si, sj = iu[support], ju[support]
                sd = diff[support]
                sph = pair_h[support]
                p_over_rho = ((self.pressure[si] + self.pressure[sj]) /
                              (self.density[si] * self.density[sj]) * M5_TO_CM5).astype(np.float32)
                grad = poly6_grad(sd, sph)
                add_i = np.zeros_like(grad)
                add_j = np.zeros_like(grad)
                eq = self.mass[si] == self.mass[sj]
                if np.any(eq):
                    common = ((self.mass[si[eq]] * p_over_rho[eq]).astype(np.float32).astype(np.float64)
                              [:, None] * grad[eq])
                    add_i[eq] -= common
                    add_j[eq] += common
                if np.any(~eq):
                    ne = ~eq
                    factor = (self.mass[si[ne]].astype(np.float64) * self.mass[sj[ne]].astype(np.float64)
                              * p_over_rho[ne].astype(np.float64))
                    force = grad[ne] * factor[:, None]
                    add_i[ne] -= force / self.mass[si[ne]].astype(np.float64)[:, None]
                    add_j[ne] += force / self.mass[sj[ne]].astype(np.float64)[:, None]
                for ax in range(3):
                    accel[:, ax] += np.bincount(si, weights=add_i[:, ax], minlength=n)
                    accel[:, ax] += np.bincount(sj, weights=add_j[:, ax], minlength=n)
            # viscosity: i<j, dist < H, dist > KINDA
            hmax_pair = F32(2.0) * np.maximum(self.radius[iu], self.radius[ju])
            visc_mask = support & (dist > KINDA)
            if np.any(visc_mask):
                vi, vj = iu[visc_mask], ju[visc_mask]
                vd = dist[visc_mask]
                vh = hmax_pair[visc_mask]
                w = poly6_w(vd, vh)
                rel = self.vel[vj] - self.vel[vi]
                scalar = (F32(self.params.viscosity) * F32(10.0) * w).astype(F32).astype(np.float64)
                damp = rel * scalar[:, None]
                mi = np.maximum(self.mass[vi], KINDA).astype(np.float64)
                mj = np.maximum(self.mass[vj], KINDA).astype(np.float64)
                di = damp / mi[:, None]
                dj = -damp / mj[:, None]
                for ax in range(3):
                    accel[:, ax] += np.bincount(vi, weights=di[:, ax], minlength=n)
                    accel[:, ax] += np.bincount(vj, weights=dj[:, ax], minlength=n)
        if accel_out is not None:
            accel_out[:] = accel
        dtf = F32(dt)
        self.vel = self.vel + accel * float(dtf)
        self.pos = self.pos + self.vel * float(dtf)
        speed2 = np.sum(self.vel * self.vel, axis=1)
        ke = 0.5 * self.mass.astype(np.float64) * speed2 * 1e-4
        pe = (self.mass.astype(np.float64) * float(g) *
              np.maximum(self.pos[:, 2], 0.0) * 1e-4)
        self.energy = (ke + pe).astype(np.float32)
        return accel

    def resolve_boundary(self) -> int:
        if not self.has_boundary:
            return 0
        hits = 0
        rest = F32(self.params.boundary_restitution)
        impact = F32(self.params.wake_impact_speed_cm_s)
        lo, hi = self.boundary_min, self.boundary_max
        for i in range(self.n()):
            r = float(self.radius[i])
            for ax in range(3):
                if self.pos[i, ax] < lo[ax] + r:
                    self.pos[i, ax] = lo[ax] + r
                    if self.vel[i, ax] < 0:
                        hits += 1
                        inc = -self.vel[i, ax]
                        self.vel[i, ax] = (inc * float(rest)) if inc >= float(impact) else 0.0
                if self.pos[i, ax] > hi[ax] - r:
                    self.pos[i, ax] = hi[ax] - r
                    if self.vel[i, ax] > 0:
                        hits += 1
                        inc = self.vel[i, ax]
                        self.vel[i, ax] = (-inc * float(rest)) if inc >= float(impact) else 0.0
        return hits

    def step_sleep(self, dt: float) -> None:
        self.peak_sleep_cells = max(self.peak_sleep_cells,
                                    min(self.n(), self.HARD_PARTICLE_LIMIT))
        keep = np.ones(self.n(), dtype=bool)
        for i in range(self.n() - 1, -1, -1):
            if self.cool[i] > 0:
                self.cool[i] -= 1
            if self.cool[i] != 0:
                continue
            speed = float(np.sqrt(np.sum(self.vel[i] * self.vel[i])))
            if float(self.energy[i]) < float(self.params.sleep_energy_j) and \
                    speed < float(self.params.micro_speed_cm_s):
                self.low[i] += 1
                if int(self.low[i]) >= int(self.params.sleep_frames_required):
                    imp = self.vel[i] * (0.01 * float(self.mass[i]))
                    k = 0.00005 * float(self.mass[i]) * speed * speed
                    l = float(np.sqrt(np.sum(np.cross(self.pos[i] * 0.01, imp) ** 2)))
                    if (k > 1e-6 or float(np.sqrt(np.sum(imp * imp))) > 1e-4 or l > 1e-4 or
                            self.sleep_loss_j + k > self.peak_sleep_cells * 1e-6 or
                            self.sleep_loss_p + float(np.sqrt(np.sum(imp * imp))) > self.peak_sleep_cells * 1e-4 or
                            self.sleep_loss_l + l > self.peak_sleep_cells * 1e-4):
                        self.low[i] = 0
                        continue
                    if (not self.volume.b_frozen and
                            float(self.temp[i]) != float(self.volume.temperature_k)):
                        tm = 273.0
                        tb = 373.0
                        liq = lambda x: x > tm and x < tb
                        if (not self.volume.b_well_mixed or not liq(float(self.temp[i])) or
                                (self.volume.mass_kg > 0 and not liq(self.volume.temperature_k))):
                            self.low[i] = 0
                            continue
                        if self.volume.mass_kg > 0:
                            self.volume.temperature_k = (
                                self.volume.temperature_k + (float(self.temp[i]) - self.volume.temperature_k) *
                                (float(self.mass[i]) / (self.volume.mass_kg + float(self.mass[i]))))
                        else:
                            self.volume.temperature_k = float(self.temp[i])
                    self.sleep_loss_j += k
                    self.sleep_loss_p += float(np.sqrt(np.sum(imp * imp)))
                    self.sleep_loss_l += l
                    self.ledger.append(dict(event="SleepToVolume", mass=float(self.mass[i]),
                                            volume=float(self.mass[i]) / (float(self.density[i]) * 1e-6),
                                            impulse=float(self.mass[i]) * speed,
                                            energy=float(self.energy[i]), delta_energy=float(self.energy[i]),
                                            enthalpy=(float(self.mass[i]) * float(self.params.latent_fusion_j_per_kg)
                                                      if self.volume.b_frozen else 0.0),
                                            temperature=float(self.temp[i]), count=1))
                    self.volume.mass_kg += float(self.mass[i])
                    keep[i] = False
            else:
                self.low[i] = 0
        if not np.all(keep):
            self._select(keep)

    def _select(self, mask: np.ndarray) -> None:
        for name in ("pos", "vel", "mass", "radius", "density", "pressure", "energy",
                     "temp", "tier", "low", "cool", "ids", "region"):
            setattr(self, name, getattr(self, name)[mask])

    def step(self, dt: float, seed: int = 0) -> None:
        self.compute_density_pressure()
        n_sub = self.cfl_substep_count(dt)
        self.last_substeps = n_sub
        dt_sub = F32(dt) / F32(n_sub)
        for k in range(n_sub):
            self.step_forces(float(dt_sub))
            self.resolve_boundary()
            if k + 1 < n_sub:
                self.compute_density_pressure()
        self.step_sleep(dt)

    def merge_pair(self, a: int, b: int) -> int:
        if a < 0 or b < 0 or a >= self.n() or b >= self.n() or a == b:
            return -1
        m = F32(self.mass[a] + self.mass[b])
        if m <= KINDA:
            return -1
        va, vb = self.vel[a], self.vel[b]
        v_mid = (F32(self.mass[a]) * va + F32(self.mass[b]) * vb) / float(m)
        rho = self.volume.density_kg_m3 if self.volume.density_kg_m3 > 0 else self.params.rest_density
        vm = float(m) / (float(rho) * 1e-6)
        rm = F32(vm ** (1.0 / 3.0))
        pos = self.pos[a] + (self.pos[b] - self.pos[a]) * (float(self.mass[b]) / (float(self.mass[a]) + float(self.mass[b])))
        e_before = float(self.energy[a]) + float(self.energy[b])
        e_after = F32(0.5) * m * F32(float(np.sum(v_mid * v_mid))) * F32(1e-4)
        delta_e = F32(e_before - float(e_after))
        tm = float(self.temp[a]) + (float(self.temp[b]) - float(self.temp[a])) * (float(self.mass[b]) / (float(self.mass[a]) + float(self.mass[b])))
        impulse = self.mass[a] * self.vel[a] + self.mass[b] * self.vel[b]
        self.ledger.append(dict(event="Merge", mass=float(m), volume=vm,
                                impulse=float(np.sqrt(np.sum(impulse * impulse))), energy=float(e_after),
                                delta_energy=float(delta_e), temperature=tm, count=2, enthalpy=0.0))
        self.pos[a] = pos
        self.vel[a] = v_mid
        self.mass[a] = m
        self.radius[a] = rm
        self.temp[a] = tm
        self.density[a] = F32(float(m) / (vm * 1e-6))
        self.pressure[a] = pressure_of(float(self.density[a]), self.params.rest_density,
                                       self.params.stiffness_pa, self.params.poly_gamma)
        self.energy[a] = e_after
        self.tier[a] = max(int(self.tier[a]), int(self.tier[b]))
        self.cool[a] = max(int(self.cool[a]), int(self.cool[b]))
        self._guard_mass_radius(float(m), float(rm))
        keep = np.ones(self.n(), dtype=bool)
        keep[b] = False
        self._select(keep)
        return a

    def split_grain(self, a: int, seed: int) -> int:
        if a < 0 or a >= self.n():
            return -1
        if float(self.mass[a]) <= 2 * float(KINDA) or float(self.radius[a]) > float(self.params.split_radius_max_cm):
            return -1
        if self.n() >= self.HARD_PARTICLE_LIMIT:
            self.refusals += 1
            return -1
        rng = np.random.RandomState(seed & 0xFFFFFFFF)
        d = rng.uniform(-1, 1, 3)
        nrm = math.sqrt(float(np.sum(d * d)))
        if nrm == 0:
            d = np.array([0.0, 0.0, 1.0])
        d = d / nrm
        m2 = F32(self.mass[a] * F32(0.5))
        rho = self.volume.density_kg_m3 if self.volume.density_kg_m3 > 0 else self.params.rest_density
        v2 = float(m2) / (float(rho) * 1e-6)
        r2 = F32(v2 ** (1.0 / 3.0))
        sep = float(self.radius[a]) * 0.5
        e_before = float(self.energy[a])
        p = self.pos[a].copy(); v = self.vel[a].copy(); t = float(self.temp[a])
        pb = dict(pos=p + d * sep, vel=v.copy(), mass=m2, radius=r2,
                  density=F32(float(m2) / (v2 * 1e-6)), pressure=self.pressure[a],
                  energy=F32(0.5) * m2 * F32(float(np.sum(v * v))) * F32(1e-4),
                  temp=t, tier=int(self.tier[a]), low=int(self.low[a]), cool=int(self.cool[a]),
                  id=self.next_id, region=int(self.region[a]))
        self.next_id += 1
        self.mass[a] = m2
        self.radius[a] = r2
        self.pos[a] = p - d * sep
        self.density[a] = F32(float(m2) / (v2 * 1e-6))
        self.pressure[a] = pressure_of(float(self.density[a]), self.params.rest_density,
                                       self.params.stiffness_pa, self.params.poly_gamma)
        self.energy[a] = F32(0.5) * m2 * F32(float(np.sum(v * v))) * F32(1e-4)
        e_after = float(self.energy[a]) + float(pb["energy"])
        self.ledger.append(dict(event="Split", mass=float(m2) * 2, volume=2 * v2,
                                impulse=float(np.sqrt(np.sum((m2 * v) ** 2))), energy=e_after,
                                delta_energy=e_before - e_after, temperature=t, count=2, enthalpy=0.0))
        self._append(pb)
        return self.n() - 1

    def wake_from_volume(self, center, radius_cm: float, max_grains: int) -> int:
        rho = self.volume.density_kg_m3 if self.volume.density_kg_m3 > 0 else self.params.rest_density
        if rho <= KINDA or max_grains <= 0 or self.volume.b_frozen:
            return 0
        free = self.HARD_PARTICLE_LIMIT - self.n()
        if free <= 0:
            self.refusals += 1
            return 0
        b_thaw = self.b_thaw_pending
        self.b_thaw_pending = False
        if b_thaw:
            self.thaw_events += 1
        dx = float(self.params.grain_radius_near_cm)
        m_full = float(F32(rho) * F32(dx) * F32(dx) * F32(dx) * F32(1e-6))
        volt = float(self.volume.temperature_k if self.volume.temperature_k > 0 else 293.15)
        spawned = 0
        center = np.asarray(center, dtype=np.float64)
        while spawned < max_grains and spawned < free and self.volume.mass_kg > float(KINDA):
            mgd = min(m_full, self.volume.mass_kg)
            mg = F32(mgd)
            if float(mg) > self.volume.mass_kg:
                mg = F32(np.nextafter(float(mg), 0.0))
            debit = mgd if b_thaw else float(mg)
            rg = dx if mgd >= m_full else (float(mg) / (float(rho) * 1e-6)) ** (1.0 / 3.0)
            a = 2.0 * math.pi * (spawned + 1) / max_grains
            rad = min(float(radius_cm), 4.0 * rg * (spawned + 1))
            pos = center + np.array([rad * math.cos(a), rad * math.sin(a), rg])
            if self.has_boundary:
                pos = np.clip(pos, self.boundary_min + rg, self.boundary_max - rg)
            before = self.n()
            self.add_particle(pos, [0.0, 0.0, 0.0], mg, 1)
            if self.n() == before:
                break
            self.radius[-1] = F32(rg)
            self.temp[-1] = volt
            self.volume.mass_kg -= debit
            self.ledger.append(dict(event="WakeFromVolume", mass=debit,
                                    volume=debit / (float(rho) * 1e-6),
                                    enthalpy=(-mgd * float(self.params.latent_fusion_j_per_kg) if b_thaw else 0.0),
                                    temperature=volt, count=1))
            spawned += 1
        if spawned == free and spawned < max_grains and self.volume.mass_kg > float(KINDA):
            self.refusals += 1
        return spawned

    def freeze_moving_patch(self, ice: Volume) -> int:
        if (not ice.b_frozen or self.volume.b_frozen or self.frozen_cells is not None or
                self.n() == 0 or self.n() > self.HARD_PARTICLE_LIMIT or
                ice.mass_kg != self.volume.mass_kg or not (ice.density_kg_m3 > 0) or
                not math.isfinite(ice.temperature_k) or ice.temperature_k < 0):
            return -1
        mass = float(np.sum(self.mass.astype(np.float64)))
        if not math.isfinite(mass + ice.mass_kg):
            return -1
        ice2 = Volume(**vars(ice))
        ice2.mass_kg = ice.mass_kg + mass
        cells = {name: getattr(self, name).copy() for name in
                 ("pos", "vel", "mass", "radius", "density", "pressure", "energy", "temp",
                  "tier", "low", "cool", "ids", "region")}
        self.volume = ice2
        self.frozen_cells = cells
        self.b_thaw_pending = False
        cells["temp"][:] = self.volume.temperature_k
        for i in range(cells["mass"].shape[0]):
            self._audit_phase_cell(cells, i, True)
        self.pos = np.zeros((0, 3)); self.vel = np.zeros((0, 3))
        for name in ("mass", "radius", "density", "pressure", "energy", "temp",
                     "tier", "low", "cool", "ids", "region"):
            setattr(self, name, np.zeros(0, dtype=getattr(self, name).dtype))
        self.freeze_events += 1
        return int(cells["mass"].shape[0])

    def _audit_phase_cell(self, cells: dict, i: int, freezing: bool) -> None:
        m = float(cells["mass"][i]); v = cells["vel"][i]
        self.ledger.append(dict(event=("SleepToVolume" if freezing else "WakeFromVolume"),
                                mass=m, volume=m * 1e6 / float(self.volume.density_kg_m3),
                                impulse=m * float(np.sqrt(np.sum(v * v))),
                                energy=0.00005 * m * float(np.sum(v * v)),
                                enthalpy=(1.0 if freezing else -1.0) * m * float(self.params.latent_fusion_j_per_kg),
                                temperature=float(cells["temp"][i]), count=1))

    def thaw_moving_patch(self, temperature_k: float) -> int:
        if (not self.volume.b_frozen or self.frozen_cells is None or self.n() != 0 or
                not math.isfinite(temperature_k) or temperature_k < 0):
            return -1
        c = self.frozen_cells
        mass = float(np.sum(c["mass"].astype(np.float64)))
        if mass > self.volume.mass_kg:
            return -1
        self.volume.mass_kg -= mass
        self.volume.b_frozen = False
        self.volume.temperature_k = temperature_k
        self.b_thaw_pending = False
        for name in ("pos", "vel", "mass", "radius", "density", "pressure", "energy", "temp",
                     "tier", "low", "cool", "ids", "region"):
            setattr(self, name, c[name].copy())
        self.frozen_cells = None
        self.temp[:] = temperature_k
        self.low[:] = 0
        self.cool[:] = int(self.params.sleep_cooldown_frames)
        for i in range(self.n()):
            self._audit_phase_cell({"mass": self.mass, "vel": self.vel, "temp": self.temp}, i, False)
        self.thaw_events += 1
        return self.n()

    def step_ice(self, dt: float) -> None:
        if not (dt > 0) or not self.volume.b_frozen or self.frozen_cells is None:
            return
        c = self.frozen_cells
        dvz = -float(self.params.gravity_cm_s2) * float(dt)
        c["pos"][:, 0] += c["vel"][:, 0] * dt
        c["pos"][:, 1] += c["vel"][:, 1] * dt
        c["pos"][:, 2] += c["vel"][:, 2] * dt + 0.5 * dvz * dt
        c["vel"][:, 2] += dvz
        # boundary resolve on cells
        if self.has_boundary:
            rest = F32(self.params.boundary_restitution)
            impact = F32(self.params.wake_impact_speed_cm_s)
            lo, hi = self.boundary_min, self.boundary_max
            for i in range(c["mass"].shape[0]):
                r = float(c["radius"][i])
                for ax in range(3):
                    if c["pos"][i, ax] < lo[ax] + r:
                        c["pos"][i, ax] = lo[ax] + r
                        if c["vel"][i, ax] < 0:
                            inc = -c["vel"][i, ax]
                            c["vel"][i, ax] = inc * float(rest) if inc >= float(impact) else 0.0
                    if c["pos"][i, ax] > hi[ax] - r:
                        c["pos"][i, ax] = hi[ax] - r
                        if c["vel"][i, ax] > 0:
                            inc = c["vel"][i, ax]
                            c["vel"][i, ax] = -inc * float(rest) if inc >= float(impact) else 0.0
        v2 = np.sum(c["vel"] * c["vel"], axis=1)
        c["energy"] = (0.00005 * c["mass"] * v2 +
                       0.0001 * c["mass"] * float(self.params.gravity_cm_s2) *
                       np.maximum(0.0, c["pos"][:, 2])).astype(np.float32)

    def hash_signature(self) -> tuple:
        return (self.n(), round(float(np.sum(self.mass.astype(np.float64))), 12),
                tuple(np.round(self.pos.ravel(), 9))[:24])
