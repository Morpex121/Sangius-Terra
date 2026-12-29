"""Adaptive water representation prototype (ownership, conservative transfers,
activation hysteresis, unload/reload, telemetry). No hidden particle copies."""
from __future__ import annotations

import copy
import json
import math
import tracemalloc
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

import numpy as np

from .config import (ACT_BODY_SPEED_CM_S, ACT_COOLDOWN_FRAMES, ACT_E_HI_J,
                     ACT_E_LO_J, ACT_FIELD_ENERGY_J, ACT_GRAD_HI, ACT_GRAD_LO,
                     ACT_HOLD_FRAMES, ACT_IMPACT_SPEED_CM_S, B_TAIT,
                     GAMMA_TAIT, G_STD, RHO0, REST_SPEED_CM_S)


# Gate G mutation toggles (default OFF; test harness only)
MUT_LOST_P_ON_COARSEN = False
MUT_HIDDEN_COPY = False


def tait_p(rho):
    return B_TAIT * (np.power(np.maximum(rho, 1e-4) / RHO0, GAMMA_TAIT) - 1.0)


@dataclass
class ParticleBatch:
    pos: np.ndarray          # (N,3) m
    vel: np.ndarray          # (N,3) m/s
    mass: np.ndarray         # (N,) kg
    volume: np.ndarray       # (N,) m3 reference cell volume
    h_spec: np.ndarray       # (N,) J/kg total specific enthalpy
    ids: List[str]           # stable IDs
    dissipated_j: float = 0.0
    ledger: List[Dict] = field(default_factory=list)
    shadow: Optional[dict] = None  # SHADOW_TEST only, never serialized

    def __len__(self):
        return len(self.ids)

    def copy(self) -> "ParticleBatch":
        return ParticleBatch(pos=self.pos.copy(), vel=self.vel.copy(),
                             mass=self.mass.copy(), volume=self.volume.copy(),
                             h_spec=self.h_spec.copy(), ids=list(self.ids),
                             dissipated_j=self.dissipated_j,
                             ledger=copy.deepcopy(self.ledger), shadow=None)

    def totals(self) -> dict:
        m = float(np.sum(self.mass))
        com = np.sum(self.mass[:, None] * self.pos, axis=0) / m if m > 0 else np.zeros(3)
        mom = np.sum(self.mass[:, None] * self.vel, axis=0)
        ke = 0.5 * float(np.sum(self.mass * np.sum(self.vel * self.vel, axis=1)))
        H = float(np.sum(self.mass * self.h_spec))
        V = float(np.sum(self.volume))
        rho = self.mass / self.volume
        P = tait_p(rho)
        return dict(mass=m, com=com, momentum=mom, ke_j=ke, h_total_j=H,
                    volume_m3=V, pressure_min=float(np.min(P)) if len(self) else 0.0,
                    pressure_max=float(np.max(P)) if len(self) else 0.0,
                    pressure_massweighted_mean=float(np.sum(self.mass * P) / m) if m else 0.0)

    def max_speed_cm_s(self) -> float:
        if len(self) == 0:
            return 0.0
        return float(np.max(np.sqrt(np.sum(self.vel * self.vel, axis=1))) * 100.0)

    def state_bytes_serialized(self) -> int:
        return len(json.dumps(self.snapshot(), sort_keys=True, separators=(",", ":")))

    def snapshot(self) -> dict:
        # current representation only; no shadow/microstate copy is stored
        return dict(kind="particles", ids=list(self.ids),
                    pos=np.round(self.pos, 12).tolist(),
                    vel=np.round(self.vel, 12).tolist(),
                    mass=np.round(self.mass, 15).tolist(),
                    volume=np.round(self.volume, 15).tolist(),
                    h_spec=np.round(self.h_spec, 9).tolist(),
                    dissipated_j=self.dissipated_j)


def make_lattice_batch(origin, nx, ny, nz, spacing, rho=RHO0, h_spec=1.0e5,
                       vel=(0.0, 0.0, 0.0), prefix="p") -> ParticleBatch:
    pos = []; ids = []
    o = np.asarray(origin, dtype=float)
    idx = 0
    for k in range(nz):
        for j in range(ny):
            for i in range(nx):
                pos.append(o + np.array([i, j, k]) * spacing)
                ids.append(f"{prefix}{idx}")
                idx += 1
    pos = np.asarray(pos, dtype=float)
    n = len(ids)
    vol = spacing ** 3
    mass = rho * vol
    return ParticleBatch(pos=pos, vel=np.tile(np.asarray(vel, dtype=float), (n, 1)),
                         mass=np.full(n, mass), volume=np.full(n, vol),
                         h_spec=np.full(n, float(h_spec)), ids=ids)


def add_batch(b: ParticleBatch, pos, vel, mass, volume, h_spec, pid) -> int:
    b.pos = np.vstack([b.pos, np.asarray(pos, dtype=float)[None, :]])
    b.vel = np.vstack([b.vel, np.asarray(vel, dtype=float)[None, :]])
    b.mass = np.append(b.mass, float(mass))
    b.volume = np.append(b.volume, float(volume))
    b.h_spec = np.append(b.h_spec, float(h_spec))
    b.ids.append(pid)
    return len(b.ids) - 1


def coarsen_batch(b: ParticleBatch, pair_count: Optional[int] = None) -> ParticleBatch:
    """Merge adjacent pairs conserving m, V, P, COM, H; lost KE -> ledger."""
    n = len(b)
    pairs = (n // 2) if pair_count is None else min(pair_count, n // 2)
    used = np.zeros(n, dtype=bool)
    out_pos = []; out_vel = []; out_m = []; out_v = []; out_h = []; out_ids = []
    ke_before_total = 0.0; ke_after_total = 0.0
    for k in range(pairs):
        a = 2 * k; c = 2 * k + 1
        used[a] = used[c] = True
        ma, mb = b.mass[a], b.mass[c]
        m = ma + mb
        V = b.volume[a] + b.volume[c]
        pos = (ma * b.pos[a] + mb * b.pos[c]) / m
        if MUT_LOST_P_ON_COARSEN:
            vel = (ma * b.vel[a] + 0.0 * b.vel[c]) / m
        else:
            vel = (ma * b.vel[a] + mb * b.vel[c]) / m
        hs = (ma * b.h_spec[a] + mb * b.h_spec[c]) / m
        ke0 = 0.5 * ma * float(np.dot(b.vel[a], b.vel[a])) + 0.5 * mb * float(np.dot(b.vel[c], b.vel[c]))
        ke1 = 0.5 * m * float(np.dot(vel, vel))
        ke_before_total += ke0; ke_after_total += ke1
        out_pos.append(pos); out_vel.append(vel); out_m.append(m); out_v.append(V)
        out_h.append(hs); out_ids.append(b.ids[a])
        b.ledger.append(dict(event="CoarsenMerge", survivor=b.ids[a], retired=b.ids[c],
                             mass=float(m), volume=float(V), lost_ke_j=float(ke0 - ke1),
                             pos_before=[b.pos[a].tolist(), b.pos[c].tolist()],
                             pos_after=pos.tolist()))
    for i in range(n):
        if not used[i]:
            out_pos.append(b.pos[i]); out_vel.append(b.vel[i]); out_m.append(b.mass[i])
            out_v.append(b.volume[i]); out_h.append(b.h_spec[i]); out_ids.append(b.ids[i])
    # compute total KE before across all particles for exact delta
    ke_all_before = 0.5 * float(np.sum(b.mass * np.sum(b.vel * b.vel, axis=1)))
    nb = ParticleBatch(pos=np.asarray(out_pos), vel=np.asarray(out_vel),
                       mass=np.asarray(out_m), volume=np.asarray(out_v),
                       h_spec=np.asarray(out_h), ids=out_ids,
                       dissipated_j=b.dissipated_j, ledger=copy.deepcopy(b.ledger))
    ke_all_after = 0.5 * float(np.sum(nb.mass * np.sum(nb.vel * nb.vel, axis=1)))
    delta_ke = ke_all_before - ke_all_after
    nb.dissipated_j = b.dissipated_j + max(delta_ke, 0.0)
    nb.ledger.append(dict(event="CoarsenTotal", lost_ke_j=float(delta_ke),
                          dissipated_total_j=nb.dissipated_j))
    return nb


def refine_batch(b: ParticleBatch) -> ParticleBatch:
    """Split each particle into 2 equal children; conserves m,V,P,COM,H; no new
    micro-velocity is invented (lost velocity variance is declared unobservable)."""
    out_pos = []; out_vel = []; out_m = []; out_v = []; out_h = []; out_ids = []
    for i in range(len(b)):
        m = b.mass[i]; V = b.volume[i]
        L = V ** (1.0 / 3.0) if V > 0 else 0.0
        off = 0.25 * L
        for sign, tag in ((-1.0, "a"), (1.0, "b")):
            p = b.pos[i].copy(); p[0] += sign * off
            out_pos.append(p); out_vel.append(b.vel[i].copy())
            out_m.append(0.5 * m); out_v.append(0.5 * V); out_h.append(b.h_spec[i])
            out_ids.append(f"{b.ids[i]}.{tag}")
    nb = ParticleBatch(pos=np.asarray(out_pos), vel=np.asarray(out_vel),
                       mass=np.asarray(out_m), volume=np.asarray(out_v),
                       h_spec=np.asarray(out_h), ids=out_ids,
                       dissipated_j=b.dissipated_j, ledger=copy.deepcopy(b.ledger))
    nb.ledger.append(dict(event="RefineSplit", count=len(nb), note="no micro-velocity created"))
    return nb


def tait_pressure_std(density: np.ndarray) -> np.ndarray:
    return tait_p(density)


# ---------------------------------------------------------------------------
# Zone and exclusive ownership manager
# ---------------------------------------------------------------------------
@dataclass
class Zone:
    zone_id: str
    rep: str = "rest"  # rest | sph | coarse | swe | ice | gas
    mass_kg: float = 0.0
    volume_m3: float = 0.0
    momentum: np.ndarray = field(default_factory=lambda: np.zeros(3))
    com: np.ndarray = field(default_factory=lambda: np.zeros(3))
    h_total_j: float = 0.0
    temperature_k: float = 293.15
    particles: Optional[ParticleBatch] = None
    swe: Optional[dict] = None  # h,q arrays + dx,x0,width,h_spec,rho
    bounds_x: Tuple[float, float] = (0.0, 0.0)
    area_m2: float = 1.0
    state: str = "rest"  # active state for hysteresis
    below_frames: int = 0
    cooldown: int = 0
    transition_log: List[Dict] = field(default_factory=list)

    def derive_from_particles(self):
        if self.particles is None:
            return
        t = self.particles.totals()
        self.mass_kg = t["mass"]; self.volume_m3 = t["volume_m3"]
        self.momentum = t["momentum"]; self.com = t["com"]
        self.h_total_j = t["h_total_j"]
        if self.mass_kg > 0:
            self.temperature_k = self.temperature_k  # carried separately

    def derive_from_swe(self):
        if self.swe is None:
            return
        s = self.swe
        h = s["h"]; q = s["q"]; dx = s["dx"]; W = s["width"]
        rho = s["rho"]
        x = s["x0"] + (np.arange(len(h)) + 0.5) * dx
        mcell = rho * W * dx * h
        M = float(np.sum(mcell))
        self.mass_kg = M
        self.volume_m3 = M / rho
        self.com = np.array([float(np.sum(mcell * x)) / M if M > 0 else s["x0"], 0.0, 0.0])
        self.momentum = np.array([float(np.sum(mcell * np.where(h > 1e-14, q / np.maximum(h, 1e-300), 0.0))), 0.0, 0.0])
        self.h_total_j = M * s["h_spec"]
        self.area_m2 = W * (len(h) * dx)
        self.bounds_x = (s["x0"], s["x0"] + len(h) * dx)


class AdaptiveWaterSystem:
    def __init__(self):
        self.zones: Dict[str, Zone] = {}
        self.owner: Dict[str, str] = {}  # entity -> owner zone
        self.transaction_log: List[Dict] = []
        self.dissipated_ledger_j = 0.0
        self.flux_log: List[Dict] = []

    def register_zone(self, z: Zone):
        if z.zone_id in self.zones:
            raise ValueError("zone exists")
        if z.zone_id in self.owner:
            raise ValueError("double ownership")
        self.zones[z.zone_id] = z
        self.owner[z.zone_id] = z.zone_id

    def claim(self, entity_id: str, to_zone: str, tx: str):
        if to_zone not in self.zones:
            raise KeyError(to_zone)
        cur = self.owner.get(entity_id)
        if cur is not None and cur != to_zone:
            raise ValueError(f"double owner: {entity_id} owned by {cur}, claim by {to_zone}")
        self.owner[entity_id] = to_zone
        self.transaction_log.append(dict(tx=tx, entity=entity_id, owner=to_zone))

    def release(self, entity_id: str, tx: str):
        if entity_id in self.owner:
            del self.owner[entity_id]
            self.transaction_log.append(dict(tx=tx, entity=entity_id, owner=None))

    def totals(self) -> dict:
        M = sum(z.mass_kg for z in self.zones.values())
        V = sum(z.volume_m3 for z in self.zones.values())
        P = sum((z.momentum for z in self.zones.values()), np.zeros(3))
        H = sum(z.h_total_j for z in self.zones.values())
        com = sum((z.mass_kg * z.com for z in self.zones.values()), np.zeros(3)) / M if M > 0 else np.zeros(3)
        return dict(mass_kg=M, volume_m3=V, momentum=P, h_total_j=H, com=com,
                    dissipated_j=self.dissipated_ledger_j)

    def refresh_all(self):
        for z in self.zones.values():
            if z.particles is not None:
                z.derive_from_particles()
            elif z.swe is not None:
                z.derive_from_swe()

    # -- representation transitions -----------------------------------------
    def coarsen_zone(self, zone_id: str, pair_count=None):
        z = self.zones[zone_id]
        if z.particles is None:
            raise ValueError("zone has no particles")
        old = z.particles.totals()
        nb = coarsen_batch(z.particles, pair_count)
        z.particles = nb
        z.rep = "coarse"
        z.derive_from_particles()
        new = nb.totals()
        self.dissipated_ledger_j += max(old["ke_j"] - new["ke_j"], 0.0)
        z.transition_log.append(dict(event="coarsen", n_before=len(old) if False else None,
                                     mass_before=old["mass"], mass_after=new["mass"]))

    def refine_zone(self, zone_id: str):
        z = self.zones[zone_id]
        if z.particles is None:
            raise ValueError("zone has no particles")
        nb = refine_batch(z.particles)
        z.particles = nb
        z.rep = "sph"
        z.derive_from_particles()

    def sph_zone_to_swe(self, zone_id: str, nx: int, length: float, x0: float = 0.0,
                        width: float = 1.0, rho: float = RHO0):
        z = self.zones[zone_id]
        if z.particles is None:
            raise ValueError("no particles")
        b = z.particles
        dx = length / nx
        h = np.zeros(nx); moms = np.zeros(nx); mom_y = 0.0; mom_z = 0.0
        h_spec_sum = float(np.sum(b.mass * b.h_spec))
        m_total = float(np.sum(b.mass))
        hs_mean = h_spec_sum / m_total if m_total > 0 else 0.0
        x = b.pos[:, 0]
        idx = np.clip((x / dx).astype(int), 0, nx - 1)
        for i in range(nx):
            mask = idx == i
            if np.any(mask):
                mc = float(np.sum(b.mass[mask]))
                h[i] = mc / (rho * dx * width)
                moms[i] = float(np.sum(b.mass[mask] * b.vel[mask, 0])) / (rho * dx * width)
                mom_y += float(np.sum(b.mass[mask] * b.vel[mask, 1]))
                mom_z += float(np.sum(b.mass[mask] * b.vel[mask, 2]))
        # restore x momentum lost to quantization? per-cell assignment exact
        post = float(np.sum(moms) * rho * dx * width)
        pre_x = float(np.sum(b.mass * b.vel[:, 0]))
        # tiny rounding transfer: put difference into last wet cell so P_x exact
        if np.any(h > 0):
            last = int(np.where(h > 0)[0][-1])
            moms[last] += (pre_x - post) / (rho * dx * width)
        xs = x0 + (np.arange(nx) + 0.5) * dx
        swe = dict(h=h, q=moms, dx=dx, x0=x0, width=width, rho=rho,
                   h_spec=hs_mean, xs=xs)
        z.swe = swe
        z.particles = None
        z.rep = "swe"
        z.derive_from_swe()
        # record lost vertical momentum (not representable in 1-D SWE)
        z.transition_log.append(dict(event="sph_to_swe", lost_momentum_yz=[mom_y, mom_z],
                                     x_com_quant_bound_m=dx * 0.5,
                                     mass_particles=m_total, mass_swe=z.mass_kg,
                                     h_before=h_spec_sum, h_after=z.h_total_j,
                                     p_x_before=pre_x, p_x_after=z.momentum[0]))
        return z

    def swe_zone_to_sph(self, zone_id: str, sub: int = 2, rho: float = RHO0):
        z = self.zones[zone_id]
        if z.swe is None:
            raise ValueError("no swe")
        s = z.swe
        h = s["h"]; q = s["q"]; dx = s["dx"]; W = s["width"]; x0 = s["x0"]
        hs = s["h_spec"]
        pos = []; vel = []; mass = []; vol = []; hsp = []; ids = []
        counter = 0
        for i in range(len(h)):
            if h[i] <= 0:
                continue
            mc = rho * W * dx * h[i]
            u = q[i] / h[i] if h[i] > 1e-14 else 0.0
            mp = mc / (sub * sub)
            for ix in range(sub):
                xc = x0 + i * dx + (ix + 0.5) * dx / sub
                for iz in range(sub):
                    zc = (iz + 0.5) * h[i] / sub
                    pos.append([xc, 0.0, zc])
                    vel.append([u, 0.0, 0.0])
                    mass.append(mp); vol.append(mp / rho); hsp.append(hs)
                    ids.append(f"{zone_id}-swe-{counter}")
                    counter += 1
        b = ParticleBatch(pos=np.asarray(pos), vel=np.asarray(vel),
                          mass=np.asarray(mass), volume=np.asarray(vol),
                          h_spec=np.asarray(hsp), ids=ids)
        z.particles = b
        z.swe = None
        z.rep = "sph"
        z.derive_from_particles()
        z.transition_log.append(dict(event="swe_to_sph", sub=sub, n=len(b),
                                     mass_before=z.mass_kg, mass_after=z.mass_kg))
        return z

    def zone_to_rest(self, zone_id: str, require_quiescent: bool = True,
                     speed_limit_cm_s: float = REST_SPEED_CM_S) -> bool:
        z = self.zones[zone_id]
        if z.particles is not None:
            vmax = z.particles.max_speed_cm_s()
            if require_quiescent and vmax > speed_limit_cm_s:
                z.transition_log.append(dict(event="unload_refused", vmax_cm_s=vmax))
                return False
            old = z.particles.totals()
            # thermalize residual KE below threshold into declared ledger
            residual_ke = old["ke_j"]
            self.dissipated_ledger_j += residual_ke
            if MUT_HIDDEN_COPY:
                z._hidden_copy = z.particles.copy()
            z.particles = None
            z.rep = "rest"
            z.mass_kg = old["mass"]; z.volume_m3 = old["volume_m3"]
            z.momentum = np.zeros(3); z.com = old["com"]
            z.h_total_j = old["h_total_j"]
            z.transition_log.append(dict(event="to_rest", mass=z.mass_kg,
                                         volume=z.volume_m3, h=z.h_total_j,
                                         thermalized_j=residual_ke,
                                         stored_fields="aggregate_only"))
            return True
        if z.swe is not None:
            z.derive_from_swe()
            h = z.swe["h"]; q = z.swe["q"]
            u = np.where(h > 1e-14, q / np.maximum(h, 1e-300), 0.0)
            vmax_cm = float(np.max(np.abs(u)) * 100.0) if len(u) else 0.0
            if require_quiescent and vmax_cm > speed_limit_cm_s:
                z.transition_log.append(dict(event="unload_refused", vmax_cm_s=vmax_cm))
                return False
            z.swe = None
            z.rep = "rest"
            z.momentum = np.zeros(3)
            z.transition_log.append(dict(event="to_rest", mass=z.mass_kg,
                                         volume=z.volume_m3, h=z.h_total_j,
                                         stored_fields="aggregate_only"))
            return True
        return True

    def rest_to_coarse(self, zone_id: str, nx: int, dz: float = 0.1,
                       area_m2: Optional[float] = None, rho: float = RHO0,
                       h_spec: Optional[float] = None) -> bool:
        """Cold reload: reconstruct a coarse representation from aggregate only.
        Amount of water is exact (mass/volume/H); microstate is synthetic."""
        z = self.zones[zone_id]
        if z.rep != "rest":
            return False
        if z.mass_kg <= 0:
            return False
        A = area_m2 if area_m2 is not None else max(z.area_m2, 1e-9)
        hs = h_spec if h_spec is not None else z.h_total_j / z.mass_kg
        # one layer of coarse cells: depth = volume/A, length = bounds_x width
        x0, x1 = z.bounds_x
        if x1 <= x0:
            x1 = x0 + 1.0
        n = max(1, nx)
        dx = (x1 - x0) / n
        pos = []; ids = []
        mp = z.mass_kg / n
        vp = z.volume_m3 / n
        # uniform coarse cells centered on the stored COM -> COM exact
        for i in range(n):
            xi = z.com[0] + (i - (n - 1) * 0.5) * dx
            pos.append([xi, z.com[1], z.com[2]])
            ids.append(f"{zone_id}-reload-{i}")
        b = ParticleBatch(pos=np.asarray(pos), vel=np.zeros((n, 3)),
                          mass=np.full(n, mp), volume=np.full(n, vp),
                          h_spec=np.full(n, hs), ids=ids)
        z.particles = b; z.rep = "coarse"
        z.derive_from_particles()
        z.transition_log.append(dict(event="reload_from_rest", n=n,
                                     mass=z.mass_kg, volume=z.volume_m3))
        return True

    # -- activation hysteresis ---------------------------------------------
    def activation_update(self, zone_id: str, *, body_speed_cm_s: float = 0.0,
                          impact_speed_cm_s: float = 0.0, field_energy_j: float = 0.0,
                          grad_h: float = 0.0, kinetic_energy_j: float = 0.0,
                          contact: bool = False) -> str:
        z = self.zones[zone_id]
        wake_trigger = (body_speed_cm_s >= ACT_BODY_SPEED_CM_S or
                        impact_speed_cm_s >= ACT_IMPACT_SPEED_CM_S or
                        field_energy_j >= ACT_FIELD_ENERGY_J or
                        grad_h >= ACT_GRAD_HI or kinetic_energy_j >= ACT_E_HI_J or
                        contact)
        stay = (grad_h >= ACT_GRAD_LO or kinetic_energy_j >= ACT_E_LO_J)
        prev = z.state
        if z.cooldown > 0:
            z.cooldown -= 1
        if z.state != "active":
            if wake_trigger:
                z.state = "active"; z.below_frames = 0
                z.transition_log.append(dict(event="activate", reason="trigger",
                                             body_speed=body_speed_cm_s, grad=grad_h,
                                             ke=kinetic_energy_j))
        else:
            if stay:
                z.below_frames = 0
            else:
                z.below_frames += 1
                if z.below_frames >= ACT_HOLD_FRAMES and z.cooldown <= 0:
                    z.state = "coarse" if prev == "active" else "rest"
                    z.state = "rest"
                    z.below_frames = 0
                    z.cooldown = ACT_COOLDOWN_FRAMES
                    z.transition_log.append(dict(event="deactivate", to="rest"))
        if prev != z.state:
            self.owner[zone_id] = zone_id
        return z.state

    def activate_neighbors(self, active_zone_id: str, neighbors: List[str]):
        for nid in neighbors:
            nz = self.zones[nid]
            if nz.state == "rest":
                nz.state = "coarse"
                nz.transition_log.append(dict(event="neighbor_transition_band",
                                              because=active_zone_id))
                self.owner[nid] = nid

    def snapshot(self) -> dict:
        out = {}
        for zid, z in self.zones.items():
            d = dict(zone_id=zid, rep=z.rep, state=z.state, mass_kg=z.mass_kg,
                     volume_m3=z.volume_m3, momentum=z.momentum.tolist(),
                     com=z.com.tolist(), h_total_j=z.h_total_j,
                     temperature_k=z.temperature_k, bounds_x=list(z.bounds_x),
                     area_m2=z.area_m2)
            if z.particles is not None:
                d["particles"] = z.particles.snapshot()
            if MUT_HIDDEN_COPY and hasattr(z, "_hidden_copy") and z._hidden_copy is not None:
                d["hidden_copy"] = z._hidden_copy.snapshot()
            if z.swe is not None:
                d["swe"] = dict(h=z.swe["h"].tolist(), q=z.swe["q"].tolist(),
                                dx=z.swe["dx"], x0=z.swe["x0"],
                                width=z.swe["width"], rho=z.swe["rho"],
                                h_spec=z.swe["h_spec"])
            out[zid] = d
        return dict(zones=out, owner=dict(self.owner),
                    dissipated_ledger_j=self.dissipated_ledger_j)


def run_coarsen_refine_cycles(batch: ParticleBatch, cycles: int = 50) -> dict:
    """50 refine/coarsen cycles with SHADOW_TEST reference only for error metrics."""
    shadow_pos0 = batch.pos.copy(); shadow_vel0 = batch.vel.copy()
    inv0 = batch.totals()
    mass0 = inv0["mass"]; V0 = inv0["volume_m3"]; H0 = inv0["h_total_j"]
    P0 = inv0["momentum"].copy(); C0 = inv0["com"].copy()
    cur = batch.copy()
    max_mass_err = 0.0; max_V_err = 0.0; max_H_err = 0.0; max_P_err = 0.0; max_com_err = 0.0
    max_pos_err = 0.0; max_p_err = 0.0
    per_cycle = []
    for cyc in range(cycles):
        before = cur.totals()
        coarse = coarsen_batch(cur, pair_count=len(cur) // 2)
        mt = coarse.totals()
        # invariants after coarsen
        max_mass_err = max(max_mass_err, abs(mt["mass"] - mass0) / max(mass0, 1e-300))
        max_V_err = max(max_V_err, abs(mt["volume_m3"] - V0) / max(V0, 1e-300))
        max_H_err = max(max_H_err, abs(mt["h_total_j"] - H0) / max(abs(H0), 1e-300))
        max_P_err = max(max_P_err, float(np.linalg.norm(mt["momentum"] - P0)))
        max_com_err = max(max_com_err, float(np.linalg.norm(mt["com"] - C0)))
        ref = refine_batch(coarse)
        rt = ref.totals()
        max_mass_err = max(max_mass_err, abs(rt["mass"] - mass0) / max(mass0, 1e-300))
        max_V_err = max(max_V_err, abs(rt["volume_m3"] - V0) / max(V0, 1e-300))
        max_H_err = max(max_H_err, abs(rt["h_total_j"] - H0) / max(abs(H0), 1e-300))
        max_P_err = max(max_P_err, float(np.linalg.norm(rt["momentum"] - P0)))
        max_com_err = max(max_com_err, float(np.linalg.norm(rt["com"] - C0)))
        if len(ref) == len(batch):
            max_pos_err = max(max_pos_err, float(np.max(np.linalg.norm(ref.pos - shadow_pos0, axis=1))))
            # pressure observable difference vs shadow density m/V
            rho_shadow = batch.mass / batch.volume
            rho_ref = ref.mass / ref.volume
            max_p_err = max(max_p_err, float(np.max(np.abs(tait_p(rho_ref) - tait_p(rho_shadow)))))
        per_cycle.append(dict(cycle=cyc + 1, mass=rt["mass"], volume=rt["volume_m3"],
                              h=rt["h_total_j"], com=rt["com"].tolist(),
                              momentum=rt["momentum"].tolist(),
                              dissipated_j=ref.dissipated_j,
                              n=len(ref)))
        cur = ref
    end = cur.totals()
    L_coarse0 = max(batch.volume) ** (1.0 / 3.0) if len(batch) else 0.0
    return dict(cycles=cycles, initial=dict(mass=mass0, volume_m3=V0, h_total_j=H0,
                                            momentum=P0.tolist(), com=C0.tolist(),
                                            n=len(batch)),
                final=dict(mass=end["mass"], volume_m3=end["volume_m3"],
                           h_total_j=end["h_total_j"], momentum=end["momentum"].tolist(),
                           com=end["com"].tolist(), n=len(cur),
                           dissipated_j=cur.dissipated_j),
                max_rel_errors=dict(mass=max_mass_err, volume=max_V_err, h=max_H_err),
                max_abs_errors=dict(momentum=max_P_err, com=max_com_err,
                                    particle_position_m=max_pos_err,
                                    pressure_pa=max_p_err),
                declared_bounds=dict(
                    mass_rel=1e-12, volume_rel=1e-12, h_rel=1e-12,
                    momentum_abs=1e-9, com_abs=1e-9,
                    particle_position_m="<= 0.5*L_coarse + initial separation",
                    pressure_pa="honestly measured (not bounded a priori); microstate density distribution is not reconstructed"),
                dissipated_ledger_j=cur.dissipated_j,
                shadow_note="SHADOW_TEST only; shadow arrays stored outside AdaptiveWaterSystem and never serialized",
                per_cycle=per_cycle)
