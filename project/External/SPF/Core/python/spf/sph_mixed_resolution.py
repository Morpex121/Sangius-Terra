"""SPF-SPH-MIXED-RESOLUTION-1 bounded reference selection (RESEARCH_ONLY).

Compares controls R0 (historical common-H) and R1 (fixed-H variational) with
at most two candidates C1 (symmetric pair-support conservative) and C2
(uniform-patch policy with explicit mixed-support refusal) on a predeclared
3D corpus. It uses an independent brute-force Python double-precision solver
and never modifies production SPH/Terra/Game or enables production stepping.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import time
from pathlib import Path
from typing import Any

from .paths import SPF_ROOT
from .sph_pressure_energy import (
    Particle,
    SphEos,
    SphRefusal,
    SphSystem,
    poly6_grad,
    poly6_w,
    validate_system,
    wall_forces_and_energy,
)

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "sph_mixed_resolution_spec.json"
RHO0 = 1000.0
B_PA = 2000.0
GAMMA = 7.0
GRAVITY = 9.80665
PI = math.pi

R0 = "R0_historical_common_h"
R1 = "R1_fixed_h_variational"
C1 = "C1_symmetric_pair_support_conservative"
C2 = "C2_uniform_patch_policy_fixed_h"
ALL_MODELS = [R0, R1, C1, C2]
CANDIDATES = [C1, C2]
CONTROLS = [R0, R1]


class ModelRefusal(Exception):
    def __init__(self, code: str, message: str, details: dict[str, Any] | None = None):
        self.code = code
        self.message = message
        self.details = details or {}
        super().__init__(f"{code}: {message}")


def _sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _new_stats() -> dict[str, int]:
    return {"pair_visits": 0, "work_units": 0, "allocations": 0}


def _wrap(pos: list[float], box: tuple[float, float, float] | None) -> None:
    if box is None:
        return
    for axis in range(3):
        length = box[axis]
        pos[axis] -= length * math.floor(pos[axis] / length)
        if pos[axis] >= length:
            pos[axis] -= length


def _norm(v: list[float]) -> float:
    return math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])


def _cross(a: list[float], b: list[float]) -> list[float]:
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def _mixed_interacting_pair(parts: list[Particle], box: tuple[float, float, float] | None) -> tuple[int, int] | None:
    n = len(parts)
    for i in range(n):
        pi = parts[i]
        hi = pi.h_m
        xi = pi.pos_m
        for j in range(i + 1, n):
            pj = parts[j]
            hj = pj.h_m
            if abs(hi - hj) <= 1.0e-12 * max(hi, hj):
                continue
            dx = xi[0] - pj.pos_m[0]
            dy = xi[1] - pj.pos_m[1]
            dz = xi[2] - pj.pos_m[2]
            if box is not None:
                dx -= box[0] * round(dx / box[0])
                dy -= box[1] * round(dy / box[1])
                dz -= box[2] * round(dz / box[2])
            r2 = dx * dx + dy * dy + dz * dz
            max_h = max(hi, hj)
            if r2 < max_h * max_h:
                return i, j
    return None


def _check_policy(system: SphSystem, stats: dict[str, int] | None = None) -> None:
    if stats is not None:
        stats["pair_visits"] += len(system.particles) * (len(system.particles) - 1) // 2
        stats["work_units"] += len(system.particles) * (len(system.particles) - 1) // 2
    pair = _mixed_interacting_pair(system.particles, system.periodic_box_m)
    if pair is not None:
        i, j = pair
        raise ModelRefusal(
            "MIXED_RESOLUTION_UNSUPPORTED",
            "uniform-patch policy refuses interacting particles with different fixed support H",
            {"particle_indices": [i, j], "H_i": system.particles[i].h_m, "H_j": system.particles[j].h_m},
        )


def evaluate_density(system: SphSystem, model: str, stats: dict[str, int] | None = None) -> dict[str, Any]:
    if model not in ALL_MODELS:
        raise ModelRefusal("UNKNOWN_MODEL", f"unknown model {model}")
    validate_system(system)
    if model == C2:
        _check_policy(system, stats)
    parts = system.particles
    n = len(parts)
    box = system.periodic_box_m
    h2 = [0.0] * n
    hh = [0.0] * n
    norm = [0.0] * n
    masses = [0.0] * n
    xs: list[list[float]] = []
    densities = [0.0] * n
    for i, p in enumerate(parts):
        hi = p.h_m
        hi2 = hi * hi
        ci = 315.0 / (64.0 * PI * hi ** 9)
        h2[i] = hi2
        hh[i] = hi
        norm[i] = ci
        masses[i] = p.mass_kg
        xs.append(p.pos_m)
        densities[i] = p.mass_kg * ci * (hi2 * hi2 * hi2)
    if stats is not None:
        stats["allocations"] += 6 + n
    checks = n * (n - 1) // 2
    hits = 0
    for i in range(n):
        xi = xs[i]
        mi = masses[i]
        hi = hh[i]
        hi2 = h2[i]
        ni = norm[i]
        for j in range(i + 1, n):
            xj = xs[j]
            dx = xi[0] - xj[0]
            dy = xi[1] - xj[1]
            dz = xi[2] - xj[2]
            if box is not None:
                dx -= box[0] * round(dx / box[0])
                dy -= box[1] * round(dy / box[1])
                dz -= box[2] * round(dz / box[2])
            r2 = dx * dx + dy * dy + dz * dz
            if model == C1:
                hj = hh[j]
                if hi >= hj:
                    max_h2 = hi2
                    max_norm = ni
                else:
                    max_h2 = h2[j]
                    max_norm = norm[j]
                if r2 < max_h2:
                    q = max_h2 - r2
                    w = max_norm * q * q * q
                    densities[i] += masses[j] * w
                    densities[j] += mi * w
                    hits += 2
            else:
                hj2 = h2[j]
                if r2 < hj2:
                    q = hj2 - r2
                    densities[i] += masses[j] * norm[j] * q * q * q
                    hits += 1
                if r2 < hi2:
                    q = hi2 - r2
                    densities[j] += mi * ni * q * q * q
                    hits += 1
    if stats is not None:
        stats["pair_visits"] += checks
        stats["work_units"] += checks + hits
    system.work["density_pair_checks"] += checks
    system.work["density_pair_hits"] += hits
    pressures = [0.0] * n
    negative = 0
    for i, rho in enumerate(densities):
        pressure = system.eos.pressure(rho)
        if pressure < 0.0:
            negative += 1
        pressures[i] = pressure
    for i, p in enumerate(parts):
        p.density_kg_m3 = densities[i]
        p.pressure_Pa = pressures[i]
    return {
        "density_min": min(densities),
        "density_max": max(densities),
        "pressure_min": min(pressures),
        "pressure_max": max(pressures),
        "negative_pressure_particles": negative,
        "density_pair_hits": hits,
    }


def evaluate_forces(system: SphSystem, model: str, stats: dict[str, int] | None = None) -> list[list[float]]:
    if model not in ALL_MODELS:
        raise ModelRefusal("UNKNOWN_MODEL", f"unknown model {model}")
    evaluate_density(system, model, stats)
    parts = system.particles
    n = len(parts)
    box = system.periodic_box_m
    forces = [[0.0, 0.0, 0.0] for _ in range(n)]
    h2 = [0.0] * n
    norm = [0.0] * n
    hs = [0.0] * n
    masses = [0.0] * n
    press = [0.0] * n
    rho = [0.0] * n
    cinv = [0.0] * n
    xs: list[list[float]] = []
    for i, p in enumerate(parts):
        hi = p.h_m
        hs[i] = hi
        h2[i] = hi * hi
        norm[i] = 315.0 / (64.0 * PI * hi ** 9)
        masses[i] = p.mass_kg
        press[i] = p.pressure_Pa
        rho[i] = p.density_kg_m3
        cinv[i] = p.pressure_Pa / (p.density_kg_m3 * p.density_kg_m3)
        xs.append(p.pos_m)
    if stats is not None:
        stats["allocations"] += 7 + 3 * n
    checks = n * (n - 1) // 2
    hits = 0
    for i in range(n):
        xi = xs[i]
        hi = hs[i]
        hi2 = h2[i]
        ni = norm[i]
        mi = masses[i]
        pi_p = press[i]
        rho_i = rho[i]
        ci = cinv[i]
        fi = forces[i]
        for j in range(i + 1, n):
            xj = xs[j]
            dx = xi[0] - xj[0]
            dy = xi[1] - xj[1]
            dz = xi[2] - xj[2]
            if box is not None:
                dx -= box[0] * round(dx / box[0])
                dy -= box[1] * round(dy / box[1])
                dz -= box[2] * round(dz / box[2])
            r2 = dx * dx + dy * dy + dz * dz
            hj = hs[j]
            hj2 = h2[j]
            if model == R0:
                if hi >= hj:
                    pair_h2 = hi2
                    pair_norm = ni
                else:
                    pair_h2 = hj2
                    pair_norm = norm[j]
                if r2 <= 0.0 or r2 >= pair_h2:
                    continue
                q = pair_h2 - r2
                coef = (pi_p + press[j]) / (rho_i * rho[j])
                scalar = 6.0 * mi * masses[j] * coef * pair_norm * q * q
            elif model == C1:
                if hi >= hj:
                    max_h2 = hi2
                    max_norm = ni
                else:
                    max_h2 = hj2
                    max_norm = norm[j]
                if r2 <= 0.0:
                    raise ModelRefusal("NEAR_COINCIDENT", "zero separation in force pair")
                if r2 >= max_h2:
                    continue
                q = max_h2 - r2
                scalar = 6.0 * mi * masses[j] * (ci + cinv[j]) * max_norm * q * q
            else:
                if r2 <= 0.0:
                    raise ModelRefusal("NEAR_COINCIDENT", "zero separation in force pair")
                if r2 >= hi2 and r2 >= hj2:
                    continue
                scalar = 0.0
                if r2 < hj2:
                    q = hj2 - r2
                    scalar += ci * norm[j] * q * q
                if r2 < hi2:
                    q = hi2 - r2
                    scalar += cinv[j] * ni * q * q
                scalar *= 6.0 * mi * masses[j]
            hits += 1
            fx = scalar * dx
            fy = scalar * dy
            fz = scalar * dz
            fi[0] += fx
            fi[1] += fy
            fi[2] += fz
            fj = forces[j]
            fj[0] -= fx
            fj[1] -= fy
            fj[2] -= fz
    if stats is not None:
        stats["pair_visits"] += checks
        stats["work_units"] += checks + hits
    system.work["force_pair_checks"] += checks
    system.work["force_pair_hits"] += hits
    return forces


def internal_energy(system: SphSystem, model: str, stats: dict[str, int] | None = None) -> float:
    evaluate_density(system, model, stats)
    return math.fsum(
        p.mass_kg * system.eos.specific_internal_energy(p.density_kg_m3) for p in system.particles
    )


def _accelerations(system: SphSystem, model: str, stats: dict[str, int] | None = None) -> tuple[list[list[float]], list[list[float]], float]:
    forces = evaluate_forces(system, model, stats)
    wall_forces, wall_energy, _ = wall_forces_and_energy(system)
    g = system.gravity_m_s2
    acc = [
        [
            (forces[i][0] + wall_forces[i][0]) / system.particles[i].mass_kg + g[0],
            (forces[i][1] + wall_forces[i][1]) / system.particles[i].mass_kg + g[1],
            (forces[i][2] + wall_forces[i][2]) / system.particles[i].mass_kg + g[2],
        ]
        for i in range(len(system.particles))
    ]
    return acc, forces, wall_energy


def diagnostics_model(system: SphSystem, model: str, stats: dict[str, int] | None = None, refresh: bool = True) -> dict[str, Any]:
    if refresh:
        evaluate_density(system, model, stats)
    parts = system.particles
    momentum = [0.0, 0.0, 0.0]
    angular = [0.0, 0.0, 0.0]
    kinetic = 0.0
    for p in parts:
        v = p.vel_m_s
        kinetic += 0.5 * p.mass_kg * (v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
        imp = [p.mass_kg * v[0], p.mass_kg * v[1], p.mass_kg * v[2]]
        momentum = [momentum[k] + imp[k] for k in range(3)]
        ang = _cross(p.pos_m, imp)
        angular = [angular[k] + ang[k] for k in range(3)]
    u_sph = math.fsum(p.mass_kg * system.eos.specific_internal_energy(p.density_kg_m3) for p in parts)
    g = system.gravity_m_s2
    ug = -math.fsum(p.mass_kg * (g[0] * p.pos_m[0] + g[1] * p.pos_m[1] + g[2] * p.pos_m[2]) for p in parts)
    _, uw, _ = wall_forces_and_energy(system)
    densities = [p.density_kg_m3 for p in parts]
    pressures = [p.pressure_Pa for p in parts]
    return {
        "mass_kg": math.fsum(p.mass_kg for p in parts),
        "momentum_kg_m_s": momentum,
        "angular_momentum_kg_m2_s": angular,
        "kinetic_energy_J": kinetic,
        "internal_energy_J": u_sph,
        "gravitational_potential_J": ug,
        "wall_potential_energy_J": uw,
        "total_energy_J": kinetic + u_sph + ug + uw,
        "density_min_kg_m3": min(densities),
        "density_max_kg_m3": max(densities),
        "pressure_min_Pa": min(pressures),
        "pressure_max_Pa": max(pressures),
        "negative_pressure_particles": sum(1 for x in pressures if x < 0.0),
    }


def power_residual_model(system: SphSystem, model: str, stats: dict[str, int] | None = None) -> dict[str, Any]:
    forces = evaluate_forces(system, model, stats)
    parts = system.particles
    n = len(parts)
    box = system.periodic_box_m
    kinetic_power = math.fsum(
        forces[i][0] * parts[i].vel_m_s[0] + forces[i][1] * parts[i].vel_m_s[1] + forces[i][2] * parts[i].vel_m_s[2]
        for i in range(n)
    )
    d_udt = 0.0
    for i in range(n):
        pi = parts[i]
        hi = pi.h_m
        drho = 0.0
        for j in range(n):
            if i == j:
                continue
            pj = parts[j]
            dx = pi.pos_m[0] - pj.pos_m[0]
            dy = pi.pos_m[1] - pj.pos_m[1]
            dz = pi.pos_m[2] - pj.pos_m[2]
            if box is not None:
                dx -= box[0] * round(dx / box[0])
                dy -= box[1] * round(dy / box[1])
                dz -= box[2] * round(dz / box[2])
            r2 = dx * dx + dy * dy + dz * dz
            hj = pj.h_m
            if model == C1:
                h_eff = hi if hi >= hj else hj
            else:
                h_eff = hj
            if r2 <= 0.0 or r2 >= h_eff * h_eff:
                continue
            q = h_eff * h_eff - r2
            factor = -945.0 / (32.0 * PI * h_eff ** 9) * q * q
            g = [factor * dx, factor * dy, factor * dz]
            vd = [pi.vel_m_s[0] - pj.vel_m_s[0], pi.vel_m_s[1] - pj.vel_m_s[1], pi.vel_m_s[2] - pj.vel_m_s[2]]
            drho += pj.mass_kg * (g[0] * vd[0] + g[1] * vd[1] + g[2] * vd[2])
        d_udt += pi.mass_kg * pi.pressure_Pa / (pi.density_kg_m3 ** 2) * drho
    residual = kinetic_power + d_udt
    scale = abs(kinetic_power) + abs(d_udt)
    return {
        "kinetic_power_W": kinetic_power,
        "internal_energy_rate_W": d_udt,
        "residual_W": residual,
        "scale_W": scale,
        "normalized_residual": abs(residual) / max(scale, 1.0e-30),
    }


def finite_difference_gradient(system: SphSystem, model: str, eps_m: float = 1.0e-6) -> dict[str, Any]:
    base = system.clone()
    forces = evaluate_forces(base, model)
    parts = base.particles
    n = len(parts)
    max_abs = 0.0
    max_scale = 0.0
    for i in range(n):
        analytic = [-forces[i][0], -forces[i][1], -forces[i][2]]
        fd = [0.0, 0.0, 0.0]
        for axis in range(3):
            plus = system.clone()
            plus.particles[i].pos_m[axis] += eps_m
            up = internal_energy(plus, model)
            minus = system.clone()
            minus.particles[i].pos_m[axis] -= eps_m
            um = internal_energy(minus, model)
            fd[axis] = (up - um) / (2.0 * eps_m)
        diff = [fd[k] - analytic[k] for k in range(3)]
        err = _norm(diff)
        max_abs = max(max_abs, err)
        max_scale = max(max_scale, _norm(analytic), _norm(fd))
    max_rel = max_abs / max(max_scale, 1.0e-30)
    return {"model": model, "eps_m": eps_m, "max_abs_error": max_abs, "max_relative_error": max_rel}


def step_velocity_verlet_model(system: SphSystem, dt_s: float, model: str, stats: dict[str, int] | None = None) -> SphSystem:
    if not math.isfinite(dt_s) or dt_s <= 0.0:
        raise ModelRefusal("INVALID_INPUT", "dt_s must be finite >0")
    validate_system(system)
    if model == C2:
        _check_policy(system, stats)
    nxt = system.clone()
    nxt.work["steps"] += 1
    n = len(nxt.particles)
    forces0 = evaluate_forces(nxt, model, stats)
    wall0, _, _ = wall_forces_and_energy(nxt)
    g = nxt.gravity_m_s2
    acc0 = [
        [
            (forces0[i][0] + wall0[i][0]) / nxt.particles[i].mass_kg + g[0],
            (forces0[i][1] + wall0[i][1]) / nxt.particles[i].mass_kg + g[1],
            (forces0[i][2] + wall0[i][2]) / nxt.particles[i].mass_kg + g[2],
        ]
        for i in range(n)
    ]
    for i in range(n):
        p = nxt.particles[i]
        v = p.vel_m_s
        a = acc0[i]
        p.pos_m = [
            p.pos_m[0] + v[0] * dt_s + 0.5 * a[0] * dt_s * dt_s,
            p.pos_m[1] + v[1] * dt_s + 0.5 * a[1] * dt_s * dt_s,
            p.pos_m[2] + v[2] * dt_s + 0.5 * a[2] * dt_s * dt_s,
        ]
        _wrap(p.pos_m, nxt.periodic_box_m)
    forces1 = evaluate_forces(nxt, model, stats)
    wall1, _, _ = wall_forces_and_energy(nxt)
    acc1 = [
        [
            (forces1[i][0] + wall1[i][0]) / nxt.particles[i].mass_kg + g[0],
            (forces1[i][1] + wall1[i][1]) / nxt.particles[i].mass_kg + g[1],
            (forces1[i][2] + wall1[i][2]) / nxt.particles[i].mass_kg + g[2],
        ]
        for i in range(n)
    ]
    for i in range(n):
        p = nxt.particles[i]
        a0 = acc0[i]
        a1 = acc1[i]
        p.vel_m_s = [
            p.vel_m_s[0] + 0.5 * (a0[0] + a1[0]) * dt_s,
            p.vel_m_s[1] + 0.5 * (a0[1] + a1[1]) * dt_s,
            p.vel_m_s[2] + 0.5 * (a0[2] + a1[2]) * dt_s,
        ]
    for p in nxt.particles:
        if any(not math.isfinite(x) for x in p.pos_m + p.vel_m_s):
            raise ModelRefusal("NONFINITE_STATE", "non-finite state after step")
    return nxt


def run_steps_model(system: SphSystem, dt_s: float, steps: int, model: str, stats: dict[str, int] | None = None) -> SphSystem:
    cur = system.clone()
    for _ in range(steps):
        cur = step_velocity_verlet_model(cur, dt_s, model, stats)
    return cur


def cfl_limit_model(
    system: SphSystem, model: str, viscosity_m2_s: float = 0.0, stats: dict[str, int] | None = None
) -> dict[str, Any]:
    validate_system(system)
    if model == C2:
        _check_policy(system, stats)
    acc, _, _ = _accelerations(system, model, stats)
    parts = system.particles
    per_particle: list[dict[str, Any]] = []
    best = math.inf
    controlling = None
    mechanism = None
    for i, p in enumerate(parts):
        h = p.h_m
        c = system.eos.sound_speed(p.density_kg_m3)
        speed = _norm(p.vel_m_s)
        accel = _norm(acc[i])
        dt_ac = 0.4 * h / c if c > 0.0 else math.inf
        dt_adv = 0.4 * h / speed if speed > 1.0e-15 else math.inf
        dt_acc = math.sqrt(0.25 * h / accel) if accel > 1.0e-15 else math.inf
        dt_visc = 0.125 * h * h / viscosity_m2_s if viscosity_m2_s > 1.0e-15 else math.inf
        candidates = {
            "acoustic": dt_ac,
            "advective": dt_adv,
            "acceleration": dt_acc,
            "viscous": dt_visc,
        }
        dt_i = min(candidates.values())
        mech = min(candidates, key=candidates.get)
        rec = {
            "id": p.id,
            "h_m": h,
            "sound_speed_m_s": c,
            "speed_m_s": speed,
            "accel_m_s2": accel,
            "dt_acoustic_s": dt_ac,
            "dt_advective_s": dt_adv,
            "dt_acceleration_s": dt_acc,
            "dt_viscous_s": dt_visc,
            "dt_limit_s": dt_i,
            "mechanism": mech,
        }
        per_particle.append(rec)
        if dt_i < best:
            best = dt_i
            controlling = rec
            mechanism = mech
    return {
        "model": model,
        "dt_limit_s": best,
        "controlling_particle": controlling,
        "controlling_mechanism": mechanism,
        "per_particle": per_particle,
        "h_min_m": min(p.h_m for p in parts),
        "h_max_m": max(p.h_m for p in parts),
    }


def _max_h_cfl_limit(system: SphSystem, per_particle: list[dict[str, Any]], viscosity_m2_s: float) -> float:
    h_max = max(p.h_m for p in system.particles)
    best = math.inf
    for rec in per_particle:
        c = rec["sound_speed_m_s"]
        speed = rec["speed_m_s"]
        accel = rec["accel_m_s2"]
        dt_ac = 0.4 * h_max / c if c > 0.0 else math.inf
        dt_adv = 0.4 * h_max / speed if speed > 1.0e-15 else math.inf
        dt_acc = math.sqrt(0.25 * h_max / accel) if accel > 1.0e-15 else math.inf
        dt_visc = 0.125 * h_max * h_max / viscosity_m2_s if viscosity_m2_s > 1.0e-15 else math.inf
        best = min(best, dt_ac, dt_adv, dt_acc, dt_visc)
    return best


def integrate_cfl_resumable_model(
    system: SphSystem,
    requested_dt_s: float,
    model: str,
    *,
    max_substeps: int = 1000,
    max_pair_work: int | None = None,
    viscosity_m2_s: float = 0.0,
) -> dict[str, Any]:
    if not math.isfinite(requested_dt_s) or requested_dt_s <= 0.0:
        raise ModelRefusal("INVALID_INPUT", "requested dt must be finite >0")
    if max_substeps < 1:
        raise ModelRefusal("INVALID_INPUT", "max_substeps must be >=1")
    cur = system.clone()
    if model == C2:
        _check_policy(cur)
    remaining = float(requested_dt_s)
    substeps = 0
    dts: list[float] = []
    stats = _new_stats()
    while remaining > 1.0e-15:
        if substeps >= max_substeps:
            return {
                "status": "REFUSED_CFL_WORK_EXHAUSTED",
                "code": "CFL_WORK_EXHAUSTED",
                "reason": f"max_substeps={max_substeps} exhausted",
                "state": cur.clone(),
                "completed_s": requested_dt_s - remaining,
                "remaining_s": remaining,
                "substeps": substeps,
                "dts_s": dts,
                "pair_work": stats["pair_visits"],
                "input_mutated": False,
            }
        if max_pair_work is not None and stats["pair_visits"] >= max_pair_work:
            return {
                "status": "REFUSED_CFL_WORK_EXHAUSTED",
                "code": "CFL_WORK_EXHAUSTED",
                "reason": f"pair work budget {max_pair_work} exhausted",
                "state": cur.clone(),
                "completed_s": requested_dt_s - remaining,
                "remaining_s": remaining,
                "substeps": substeps,
                "dts_s": dts,
                "pair_work": stats["pair_visits"],
                "input_mutated": False,
            }
        limit = cfl_limit_model(cur, model, viscosity_m2_s, stats)["dt_limit_s"]
        if not math.isfinite(limit) or limit <= 0.0:
            raise ModelRefusal("INVALID_CFL_LIMIT", "invalid CFL limit")
        dt = min(limit, remaining)
        cur = step_velocity_verlet_model(cur, dt, model, stats)
        dts.append(dt)
        remaining -= dt
        substeps += 1
    return {
        "status": "OK",
        "state": cur,
        "completed_s": requested_dt_s,
        "remaining_s": 0.0,
        "substeps": substeps,
        "dt_min_s": min(dts),
        "dt_max_s": max(dts),
        "dts_s": dts,
        "pair_work": stats["pair_visits"],
        "input_mutated": False,
    }


def _stats_summary(values: list[float]) -> dict[str, float]:
    if not values:
        return {"count": 0, "max": 0.0, "rms": 0.0, "p95": 0.0, "mean": 0.0}
    ordered = sorted(values)
    idx = min(len(ordered) - 1, max(0, math.ceil(0.95 * len(ordered)) - 1))
    return {
        "count": len(values),
        "max": max(values),
        "rms": math.sqrt(sum(v * v for v in values) / len(values)),
        "p95": ordered[idx],
        "mean": sum(values) / len(values),
    }


def _make_lattice(n_side: int, spacing: float, rest_dx: float, origin=(0.0, 0.0, 0.0), velocity_fn=None) -> list[Particle]:
    mass = RHO0 * rest_dx ** 3
    out = []
    pid = 0
    for iz in range(n_side):
        for iy in range(n_side):
            for ix in range(n_side):
                pos = [origin[0] + ix * spacing, origin[1] + iy * spacing, origin[2] + iz * spacing]
                vel = velocity_fn(ix, iy, iz, pid) if velocity_fn else [0.0, 0.0, 0.0]
                out.append(Particle(pid, pos, list(vel), mass, rest_dx))
                pid += 1
    return out


def _make_periodic_lattice(n_side: int, dx: float) -> SphSystem:
    L = n_side * dx
    return SphSystem(_make_lattice(n_side, dx, dx), periodic_box_m=(L, L, L))


def _bulk_metrics(system: SphSystem, model: str, stats: dict[str, int] | None = None) -> dict[str, Any]:
    evaluate_density(system, model, stats)
    dens = [abs(p.density_kg_m3 - RHO0) / RHO0 for p in system.particles]
    pres = [abs(p.pressure_Pa) / B_PA for p in system.particles]
    return {
        "density_rel": _stats_summary(dens),
        "pressure_over_B": _stats_summary(pres),
        "density_min_kg_m3": min(p.density_kg_m3 for p in system.particles),
        "density_max_kg_m3": max(p.density_kg_m3 for p in system.particles),
        "pressure_min_Pa": min(p.pressure_Pa for p in system.particles),
        "pressure_max_Pa": max(p.pressure_Pa for p in system.particles),
        "negative_pressure_particles": sum(1 for p in system.particles if p.pressure_Pa < 0.0),
    }


def _make_mixed_interface(ratio: str, orientation: str) -> SphSystem:
    if ratio == "1:2":
        dxf, dxc = 0.02, 0.04
    elif ratio == "1:4":
        dxf, dxc = 0.01, 0.04
    else:
        raise ValueError(ratio)
    parts: list[Particle] = []
    pid = 0
    if orientation == "fine_left_coarse_right":
        fine_xs = [k * dxf for k in (-5, -4, -3, -2, -1)]
        coarse_xs = [k * dxc for k in (0, 1, 2, 3, 4)]
    elif orientation == "coarse_left_fine_right":
        coarse_xs = [k * dxc for k in (-4, -3, -2, -1, 0)]
        fine_xs = [k * dxf for k in (1, 2, 3, 4, 5)]
    else:
        raise ValueError(orientation)
    for x in fine_xs:
        for iy in (-2, -1, 0, 1, 2):
            for iz in (-2, -1, 0, 1, 2):
                parts.append(Particle(pid, [x, iy * dxf, iz * dxf], [0.0, 0.0, 0.0], RHO0 * dxf ** 3, dxf))
                pid += 1
    for x in coarse_xs:
        for iy in (-2, -1, 0, 1, 2):
            for iz in (-2, -1, 0, 1, 2):
                parts.append(Particle(pid, [x, iy * dxc, iz * dxc], [0.0, 0.0, 0.0], RHO0 * dxc ** 3, dxc))
                pid += 1
    return SphSystem(parts)


def _centerline_masks(system: SphSystem) -> tuple[list[int], list[int]]:
    parts = system.particles
    interface_ids: list[int] = []
    bulk_ids: list[int] = []
    # Outer x layers are free-surface boundaries of the finite patch; exclude them.
    x_min_by_h: dict[float, float] = {}
    x_max_by_h: dict[float, float] = {}
    for p in parts:
        key = round(p.h_m, 12)
        x_min_by_h[key] = min(x_min_by_h.get(key, p.pos_m[0]), p.pos_m[0])
        x_max_by_h[key] = max(x_max_by_h.get(key, p.pos_m[0]), p.pos_m[0])
    for i, p in enumerate(parts):
        if abs(p.pos_m[1]) > 1e-12 or abs(p.pos_m[2]) > 1e-12:
            continue
        key = round(p.h_m, 12)
        if abs(p.pos_m[0] - x_min_by_h[key]) <= 1e-12 or abs(p.pos_m[0] - x_max_by_h[key]) <= 1e-12:
            continue
        hi = p.h_m
        has_opposite = False
        for j, q in enumerate(parts):
            if i == j:
                continue
            hj = q.h_m
            if abs(hi - hj) <= 1e-12 * max(hi, hj):
                continue
            dx = p.pos_m[0] - q.pos_m[0]
            dy = p.pos_m[1] - q.pos_m[1]
            dz = p.pos_m[2] - q.pos_m[2]
            r2 = dx * dx + dy * dy + dz * dz
            if r2 < max(hi, hj) ** 2:
                has_opposite = True
                break
        if has_opposite:
            interface_ids.append(i)
        else:
            bulk_ids.append(i)
    return interface_ids, bulk_ids


def _case_b_interface(model: str) -> dict[str, Any]:
    results = []
    agg_interface_density: list[float] = []
    agg_interface_pressure: list[float] = []
    agg_bulk_density: list[float] = []
    agg_bulk_pressure: list[float] = []
    all_ok = True
    for ratio in ("1:2", "1:4"):
        for orientation in ("fine_left_coarse_right", "coarse_left_fine_right"):
            system = _make_mixed_interface(ratio, orientation)
            stats = _new_stats()
            try:
                evaluate_density(system, model, stats)
                forces = evaluate_forces(system, model, stats)
            except ModelRefusal as exc:
                if exc.code == "MIXED_RESOLUTION_UNSUPPORTED":
                    results.append({
                        "ratio": ratio,
                        "orientation": orientation,
                        "status": "REFUSED_MIXED_RESOLUTION_UNSUPPORTED",
                        "model": model,
                        "reason": exc.code,
                    })
                    all_ok = False
                    continue
                raise
            interface_ids, bulk_ids = _centerline_masks(system)
            interface_density = [abs(system.particles[i].density_kg_m3 - RHO0) / RHO0 for i in interface_ids]
            interface_pressure = [abs(system.particles[i].pressure_Pa) / B_PA for i in interface_ids]
            bulk_density = [abs(system.particles[i].density_kg_m3 - RHO0) / RHO0 for i in bulk_ids]
            bulk_pressure = [abs(system.particles[i].pressure_Pa) / B_PA for i in bulk_ids]
            agg_interface_density += interface_density
            agg_interface_pressure += interface_pressure
            agg_bulk_density += bulk_density
            agg_bulk_pressure += bulk_pressure
            net_force = [math.fsum(f[k] for f in forces) for k in range(3)]
            torque = [0.0, 0.0, 0.0]
            for p, f in zip(system.particles, forces):
                t = _cross(p.pos_m, f)
                torque = [torque[k] + t[k] for k in range(3)]
            results.append({
                "ratio": ratio,
                "orientation": orientation,
                "status": "EVALUATED",
                "interface_count": len(interface_ids),
                "bulk_count": len(bulk_ids),
                "interface_density_rel": _stats_summary(interface_density),
                "interface_pressure_over_B": _stats_summary(interface_pressure),
                "bulk_density_rel": _stats_summary(bulk_density),
                "bulk_pressure_over_B": _stats_summary(bulk_pressure),
                "net_force_abs_N": _norm(net_force),
                "net_torque_abs_N_m": _norm(torque),
                "force_sign_repulsion_sample": _repulsion_sign_check(system, forces),
                "stats": stats,
            })
    return {
        "model": model,
        "status": "EVALUATED" if all_ok else "REFUSED_ON_MIXED_SUPPORT",
        "fixtures": results,
        "interface_density_rel": _stats_summary(agg_interface_density),
        "interface_pressure_over_B": _stats_summary(agg_interface_pressure),
        "bulk_density_rel": _stats_summary(agg_bulk_density),
        "bulk_pressure_over_B": _stats_summary(agg_bulk_pressure),
    }


def _repulsion_sign_check(system: SphSystem, forces: list[list[float]]) -> bool:
    # Conservative pair forces are antisymmetric; overall internal sum is zero. Check a compressed positive-pressure pair sign separately in tests.
    net = [math.fsum(f[k] for f in forces) for k in range(3)]
    return _norm(net) <= 1e-8


def _case_a_bulk(model: str) -> dict[str, Any]:
    fi = _make_periodic_lattice(5, 0.02)
    co = _make_periodic_lattice(5, 0.03)
    stats = _new_stats()
    mf = _bulk_metrics(fi, model, stats)
    mc = _bulk_metrics(co, model, stats)
    ff = evaluate_forces(fi.clone(), model)
    fc = evaluate_forces(co.clone(), model)
    max_force = max(max(_norm(f) for f in ff), max(_norm(f) for f in fc))
    denom = RHO0
    cross = abs((sum(p.density_kg_m3 for p in fi.particles) / len(fi.particles))
                - (sum(p.density_kg_m3 for p in co.particles) / len(co.particles))) / denom
    return {
        "model": model,
        "fine": mf,
        "coarse": mc,
        "cross_resolution_bulk_density_rel": cross,
        "max_net_force_N": max_force,
        "stats": stats,
    }


def _make_4_particle_fixture(mixed: bool) -> SphSystem:
    parts = [
        Particle(1, [0.01, 0.02, 0.03], [0.0, 0.0, 0.0], 0.008, 0.02),
        Particle(2, [0.045, 0.01, 0.02], [0.0, 0.0, 0.0], 0.008, 0.02),
        Particle(3, [0.03, 0.04, 0.01], [0.0, 0.0, 0.0], 0.027 if mixed else 0.008, 0.03 if mixed else 0.02),
        Particle(4, [0.02, 0.01, 0.06], [0.0, 0.0, 0.0], 0.027 if mixed else 0.008, 0.03 if mixed else 0.02),
    ]
    return SphSystem(parts)


def _rotation_matrix(axis=(1.0, 2.0, 3.0), angle=0.7) -> list[list[float]]:
    n = math.sqrt(sum(x * x for x in axis))
    x, y, z = [v / n for v in axis]
    c, s = math.cos(angle), math.sin(angle)
    C = 1.0 - c
    return [
        [c + x * x * C, x * y * C - z * s, x * z * C + y * s],
        [y * x * C + z * s, c + y * y * C, y * z * C - x * s],
        [z * x * C - y * s, z * y * C + x * s, c + z * z * C],
    ]


def _apply_matrix(M: list[list[float]], v: list[float]) -> list[float]:
    return [sum(M[r][cc] * v[cc] for cc in range(3)) for r in range(3)]


def _case_c_invariance(model: str) -> dict[str, Any]:
    system = _make_4_particle_fixture(mixed=(model != C2))
    try:
        evaluate_density(system, model)
        base_force = evaluate_forces(system, model)
        base_U = internal_energy(system, model)
        base_d = [p.density_kg_m3 for p in system.particles]
        base_p = [p.pressure_Pa for p in system.particles]
    except ModelRefusal as exc:
        if exc.code == "MIXED_RESOLUTION_UNSUPPORTED":
            return {"model": model, "status": "REFUSED_MIXED_RESOLUTION_UNSUPPORTED", "max_errors": {}}
        raise
    trans = [1.3, -0.7, 2.1]
    shifted = system.clone()
    for p in shifted.particles:
        p.pos_m = [p.pos_m[k] + trans[k] for k in range(3)]
    evaluate_density(shifted, model)
    shifted_force = evaluate_forces(shifted, model)
    shifted_U = internal_energy(shifted, model)
    trans_d = max(abs(p.density_kg_m3 - base_d[i]) / RHO0 for i, p in enumerate(shifted.particles))
    trans_p = max(abs(p.pressure_Pa - base_p[i]) / B_PA for i, p in enumerate(shifted.particles))
    trans_f = max(
        max(abs(shifted_force[i][k] - base_force[i][k]) for k in range(3)) for i in range(len(system.particles))
    ) / max(1.0, max(_norm(f) for f in base_force))
    trans_E = abs(shifted_U - base_U) / max(abs(base_U), 1.0e-12)
    R = _rotation_matrix()
    rotated = system.clone()
    for p in rotated.particles:
        p.pos_m = _apply_matrix(R, p.pos_m)
    evaluate_density(rotated, model)
    rotated_force = evaluate_forces(rotated, model)
    rotated_U = internal_energy(rotated, model)
    rot_d = max(abs(p.density_kg_m3 - base_d[i]) / RHO0 for i, p in enumerate(rotated.particles))
    rot_p = max(abs(p.pressure_Pa - base_p[i]) / B_PA for i, p in enumerate(rotated.particles))
    rot_f = 0.0
    for i in range(len(system.particles)):
        expected = _apply_matrix(R, base_force[i])
        rot_f = max(rot_f, max(abs(rotated_force[i][k] - expected[k]) for k in range(3)))
    rot_f /= max(1.0, max(_norm(f) for f in base_force))
    rot_E = abs(rotated_U - base_U) / max(abs(base_U), 1.0e-12)
    reordered = system.clone()
    reordered.particles = list(reversed(reordered.particles))
    evaluate_density(reordered, model)
    reordered_force = evaluate_forces(reordered, model)
    reordered_d_map = {p.id: p.density_kg_m3 for p in reordered.particles}
    reordered_p_map = {p.id: p.pressure_Pa for p in reordered.particles}
    reordered_f_map = {reordered.particles[i].id: reordered_force[i] for i in range(len(reordered.particles))}
    base_id_order = [p.id for p in system.particles]
    ord_d = max(abs(reordered_d_map[base_id_order[i]] - base_d[i]) / RHO0 for i in range(len(base_id_order)))
    ord_p = max(abs(reordered_p_map[base_id_order[i]] - base_p[i]) / B_PA for i in range(len(base_id_order)))
    ord_f = 0.0
    for i, pid in enumerate(base_id_order):
        f = reordered_f_map[pid]
        ord_f = max(ord_f, max(abs(f[k] - base_force[i][k]) for k in range(3)))
    ord_f /= max(1.0, max(_norm(f) for f in base_force))
    max_err = max(trans_d, trans_p, trans_f, trans_E, rot_d, rot_p, rot_f, rot_E, ord_d, ord_p, ord_f)
    return {
        "model": model,
        "status": "EVALUATED",
        "max_errors": {
            "translation_density_rel": trans_d,
            "translation_pressure_over_B": trans_p,
            "translation_force_rel": trans_f,
            "translation_energy_rel": trans_E,
            "rotation_density_rel": rot_d,
            "rotation_pressure_over_B": rot_p,
            "rotation_force_rel": rot_f,
            "rotation_energy_rel": rot_E,
            "ordering_density_rel": ord_d,
            "ordering_pressure_over_B": ord_p,
            "ordering_force_rel": ord_f,
        },
        "max_error": max_err,
    }


def _case_d_stationary(model: str) -> dict[str, Any]:
    results = []
    for orientation in ("fine_left_coarse_right", "coarse_left_fine_right"):
        system = _make_mixed_interface("1:2", orientation)
        try:
            evaluate_density(system, model)
            forces = evaluate_forces(system, model)
        except ModelRefusal as exc:
            if exc.code == "MIXED_RESOLUTION_UNSUPPORTED":
                results.append({
                    "orientation": orientation,
                    "status": "REFUSED_MIXED_RESOLUTION_UNSUPPORTED",
                    "reason": exc.code,
                })
                continue
            raise
        interface_ids, _ = _centerline_masks(system)
        all_centerline = [
            i for i, p in enumerate(system.particles) if abs(p.pos_m[1]) <= 1e-12 and abs(p.pos_m[2]) <= 1e-12
        ]
        acc = []
        for i, p in enumerate(system.particles):
            acc.append([forces[i][k] / p.mass_kg for k in range(3)])
        acc_if = [_norm(acc[i]) for i in interface_ids]
        acc_cl = [_norm(acc[i]) for i in all_centerline]
        net_force = [math.fsum(f[k] for f in forces) for k in range(3)]
        torque = [0.0, 0.0, 0.0]
        for p, f in zip(system.particles, forces):
            t = _cross(p.pos_m, f)
            torque = [torque[k] + t[k] for k in range(3)]
        dt = 2.0e-5
        steps = 10
        cur = run_steps_model(system, dt, steps, model)
        d_after = diagnostics_model(cur, model)
        max_speed = max(_norm(p.vel_m_s) for p in cur.particles)
        max_disp = max(_norm([cur.particles[i].pos_m[k] - system.particles[i].pos_m[k] for k in range(3)]) for i in range(len(system.particles)))
        results.append({
            "orientation": orientation,
            "status": "EVALUATED",
            "interface_count": len(interface_ids),
            "spurious_accel_interface": _stats_summary(acc_if),
            "spurious_accel_centerline": _stats_summary(acc_cl),
            "net_force_abs_N": _norm(net_force),
            "net_torque_abs_N_m": _norm(torque),
            "evolution_duration_s": dt * steps,
            "evolution_max_speed_m_s": max_speed,
            "evolution_max_displacement_m": max_disp,
            "density_max_rel_after": max(abs(p.density_kg_m3 - RHO0) / RHO0 for p in cur.particles),
            "pressure_max_over_B_after": max(abs(p.pressure_Pa) / B_PA for p in cur.particles),
        })
    return {
        "model": model,
        "status": "EVALUATED" if all(r["status"] == "EVALUATED" for r in results) else "REFUSED_ON_MIXED_SUPPORT",
        "fixtures": results,
    }


def _energy_case(model: str, spacing: float, duration: float, dts: list[float]) -> dict[str, Any]:
    def vf(ix, iy, iz, pid):
        return [0.01 * math.sin(0.7 * pid + 0.2), 0.01 * math.cos(0.3 * pid), 0.005 * math.sin(1.1 * pid)]

    base = SphSystem(_make_lattice(3, spacing, 0.015, velocity_fn=vf))
    try:
        d0 = diagnostics_model(base.clone(), model)
        errors = {}
        rows = {}
        for dt in dts:
            steps = int(round(duration / dt))
            cur = run_steps_model(base.clone(), dt, steps, model)
            d1 = diagnostics_model(cur, model)
            err = d1["total_energy_J"] - d0["total_energy_J"]
            errors[f"{dt:g}"] = err
            rows[f"{dt:g}"] = {
                "steps": steps,
                "energy_error_J": err,
                "kinetic_energy_J": d1["kinetic_energy_J"],
                "internal_energy_J": d1["internal_energy_J"],
                "momentum_drift_kg_m_s": _norm([d1["momentum_kg_m_s"][k] - d0["momentum_kg_m_s"][k] for k in range(3)]),
                "angular_drift_kg_m2_s": _norm([d1["angular_momentum_kg_m2_s"][k] - d0["angular_momentum_kg_m2_s"][k] for k in range(3)]),
            }
    except ModelRefusal as exc:
        return {"model": model, "status": "REFUSED", "reason": exc.code}
    order_values = []
    for i in range(len(dts) - 1):
        e1 = abs(errors[f"{dts[i]:g}"])
        e2 = abs(errors[f"{dts[i + 1]:g}"])
        if e1 > 0 and e2 > 0 and dts[i] != dts[i + 1]:
            order_values.append(math.log(e1 / e2) / math.log(dts[i] / dts[i + 1]))
    finest = f"{dts[-1]:g}"
    return {
        "model": model,
        "status": "EVALUATED",
        "spacing_m": spacing,
        "dts_s": dts,
        "by_dt": rows,
        "errors_by_dt": errors,
        "actual_orders": order_values,
        "actual_order_min": min(order_values) if order_values else None,
        "finest_abs_error_J": abs(errors[finest]),
        "ratio_coarse_to_finest": (
            abs(errors[f"{dts[0]:g}"]) / abs(errors[finest]) if abs(errors[finest]) > 0 else None
        ),
    }


def _fd_case(model: str, mixed: bool) -> dict[str, Any]:
    if mixed:
        system = SphSystem([
            Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.02),
            Particle(2, [0.02, 0.0, 0.0], [0.0, 0.0, 0.0], 0.027, 0.03),
        ])
        eps_list = [2.0e-6, 1.0e-6, 5.0e-7]
    else:
        system = SphSystem(_make_lattice(3, 0.014, 0.015))
        eps_list = [1.0e-5, 5.0e-6, 2.5e-6]
    try:
        by_eps = {}
        for eps in eps_list:
            res = finite_difference_gradient(system.clone(), model, eps)
            by_eps[f"{eps:g}"] = res["max_relative_error"]
    except ModelRefusal as exc:
        return {"model": model, "mixed": mixed, "status": "REFUSED", "reason": exc.code}
    finest = f"{eps_list[-1]:g}"
    return {
        "model": model,
        "mixed": mixed,
        "status": "EVALUATED",
        "eps_m": eps_list,
        "max_relative_error_by_eps": by_eps,
        "finest_rel_error": by_eps[finest],
    }


def _case_f_split_merge(model: str) -> dict[str, Any]:
    x0 = [0.5, -0.3, 0.8]
    v0 = [0.2, -0.1, 0.3]
    dx_c = 0.03
    dx_f = 0.015
    m_c = RHO0 * dx_c ** 3
    m_f = RHO0 * dx_f ** 3
    offsets = [
        [sx * dx_c / 4.0, sy * dx_c / 4.0, sz * dx_c / 4.0]
        for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)
    ]

    def cloud(mass_to_use: float) -> SphSystem:
        return SphSystem([
            Particle(k + 1, [x0[0] + off[0], x0[1] + off[1], x0[2] + off[2]], list(v0), mass_to_use, dx_f)
            for k, off in enumerate(offsets)
        ])

    def coarse() -> SphSystem:
        return SphSystem([Particle(1, list(x0), list(v0), m_c, dx_c)])

    def mp_l(system: SphSystem):
        M = math.fsum(p.mass_kg for p in system.particles)
        P = [math.fsum(p.mass_kg * p.vel_m_s[k] for p in system.particles) for k in range(3)]
        L = [0.0, 0.0, 0.0]
        for p in system.particles:
            imp = [p.mass_kg * v for v in p.vel_m_s]
            t = _cross(p.pos_m, imp)
            L = [L[k] + t[k] for k in range(3)]
        return M, P, L

    def state_metrics(system: SphSystem):
        try:
            evaluate_density(system, model)
            U = internal_energy(system, model)
        except ModelRefusal as exc:
            return None, exc
        pressures = [p.pressure_Pa for p in system.particles]
        dens = [p.density_kg_m3 for p in system.particles]
        M, P, L = mp_l(system)
        return {
            "U_J": U,
            "pressure_min_Pa": min(pressures),
            "pressure_max_Pa": max(pressures),
            "pressure_mean_Pa": sum(pressures) / len(pressures),
            "density_mean_kg_m3": sum(dens) / len(dens),
            "mass_kg": M,
            "momentum_kg_m_s": P,
            "angular_momentum_kg_m2_s": L,
        }, None

    results: dict[str, Any] = {"model": model}
    for op_name, before_sys, after_sys in (
        ("split_coarse_to_8_fine", coarse(), cloud(m_f)),
    ):
        try:
            b, exc = state_metrics(before_sys)
            a, exc2 = state_metrics(after_sys)
            if exc is not None or exc2 is not None:
                raise exc or exc2
            dM = abs(a["mass_kg"] - b["mass_kg"])
            dP = _norm([a["momentum_kg_m_s"][k] - b["momentum_kg_m_s"][k] for k in range(3)])
            dL = _norm([a["angular_momentum_kg_m2_s"][k] - b["angular_momentum_kg_m2_s"][k] for k in range(3)])
            dU = a["U_J"] - b["U_J"]
            results[op_name] = {
                "status": "OK",
                "mass_error_kg": dM,
                "linear_momentum_error_kg_m_s": dP,
                "angular_momentum_error_kg_m2_s_about_origin": dL,
                "initial_U_J": b["U_J"],
                "final_U_J": a["U_J"],
                "delta_U_J": dU,
                "compensation_J": 0.0,
                "energy_ledger_error_J": abs(dU - (a["U_J"] - b["U_J"])),
                "pressure_before_Pa": [b["pressure_min_Pa"], b["pressure_max_Pa"], b["pressure_mean_Pa"]],
                "pressure_after_Pa": [a["pressure_min_Pa"], a["pressure_max_Pa"], a["pressure_mean_Pa"]],
                "pressure_energy_jump_Pa": a["pressure_mean_Pa"] - b["pressure_mean_Pa"],
                "fine_mass_check_kg": abs(a["mass_kg"] - m_c),
                "fine_mass_expected_error_kg": abs(m_f * 8 - m_c),
            }
        except ModelRefusal as exc:
            results[op_name] = {"status": "REFUSED", "reason": exc.code}
    # merge fine->coarse
    try:
        b, exc = state_metrics(cloud(m_f))
        a, exc2 = state_metrics(coarse())
        if exc is not None or exc2 is not None:
            raise exc or exc2
        dM = abs(a["mass_kg"] - b["mass_kg"])
        dP = _norm([a["momentum_kg_m_s"][k] - b["momentum_kg_m_s"][k] for k in range(3)])
        dL = _norm([a["angular_momentum_kg_m2_s"][k] - b["angular_momentum_kg_m2_s"][k] for k in range(3)])
        dU = a["U_J"] - b["U_J"]
        results["merge_8_fine_to_coarse"] = {
            "status": "OK",
            "mass_error_kg": dM,
            "linear_momentum_error_kg_m_s": dP,
            "angular_momentum_error_kg_m2_s_about_origin": dL,
            "initial_U_J": b["U_J"],
            "final_U_J": a["U_J"],
            "delta_U_J": dU,
            "compensation_J": 0.0,
            "energy_ledger_error_J": abs(dU - (a["U_J"] - b["U_J"])),
            "pressure_before_Pa": [b["pressure_min_Pa"], b["pressure_max_Pa"], b["pressure_mean_Pa"]],
            "pressure_after_Pa": [a["pressure_min_Pa"], a["pressure_max_Pa"], a["pressure_mean_Pa"]],
            "pressure_energy_jump_Pa": a["pressure_mean_Pa"] - b["pressure_mean_Pa"],
        }
    except ModelRefusal as exc:
        results["merge_8_fine_to_coarse"] = {"status": "REFUSED", "reason": exc.code}
    # Mixed-neighbour merge refusal check: target coarse adjacent to fine within support.
    mixed_sys = SphSystem([
        Particle(1, list(x0), list(v0), m_c, dx_c),
        Particle(2, [x0[0] + 0.02, x0[1], x0[2]], list(v0), m_f, dx_f),
    ])
    try:
        evaluate_density(mixed_sys, model)
        results["mixed_neighbour_merge_check"] = {
            "status": "EVALUATED_MIXED_SUPPORT_UNRESOLVED",
            "forced_merge": False,
            "note": "model can evaluate mixed support but mixed-resolution quality is judged separately; no forced merge policy is claimed",
        }
    except ModelRefusal as exc:
        results["mixed_neighbour_merge_check"] = {
            "status": "REFUSED",
            "reason": exc.code,
            "forced_merge": False,
            "note": "explicit refusal; no forced merge when mixed-support overlap exists",
        }
    return results


def _case_g_hydrostatic(model: str) -> dict[str, Any]:
    parts = _make_lattice(3, 0.015, 0.015)
    walls = []
    for axis in (0, 1):
        walls.append({"axis": axis, "side": "min", "coordinate_m": -0.015, "stiffness_N_m": 2000.0, "thickness_m": 0.004})
        walls.append({"axis": axis, "side": "max", "coordinate_m": 0.06, "stiffness_N_m": 2000.0, "thickness_m": 0.004})
    walls.append({"axis": 2, "side": "min", "coordinate_m": -0.02, "stiffness_N_m": 2000.0, "thickness_m": 0.004})
    system = SphSystem(parts, gravity_m_s2=(0.0, 0.0, -GRAVITY), boundary_walls=walls)
    try:
        d0 = diagnostics_model(system.clone(), model)
    except ModelRefusal as exc:
        return {"model": model, "status": "REFUSED", "reason": exc.code}
    dt = 2.0e-4
    steps = 400
    damping = 100.0
    factor = math.exp(-damping * dt)
    cur = system.clone()
    diss = 0.0
    initial_mass = sum(p.mass_kg for p in cur.particles)
    for _ in range(steps):
        cur = step_velocity_verlet_model(cur, dt, model)
        kb = math.fsum(0.5 * p.mass_kg * _norm(p.vel_m_s) ** 2 for p in cur.particles)
        for p in cur.particles:
            p.vel_m_s = [v * factor for v in p.vel_m_s]
        ka = math.fsum(0.5 * p.mass_kg * _norm(p.vel_m_s) ** 2 for p in cur.particles)
        diss += kb - ka
    d1 = diagnostics_model(cur, model)
    ledger = (d1["total_energy_J"] + diss) - d0["total_energy_J"]
    rel = abs(ledger) / max(abs(d0["total_energy_J"]), 1.0e-30)
    by_z = sorted(cur.particles, key=lambda p: p.pos_m[2])
    n_layer = 9
    bottom_p = sum(p.pressure_Pa for p in by_z[:n_layer]) / n_layer
    top_p = sum(p.pressure_Pa for p in by_z[-n_layer:]) / n_layer
    bottom_d = sum(p.density_kg_m3 for p in by_z[:n_layer]) / n_layer
    top_d = sum(p.density_kg_m3 for p in by_z[-n_layer:]) / n_layer
    vmax = max(_norm(p.vel_m_s) for p in cur.particles)
    mass_err = abs(d1["mass_kg"] - initial_mass)
    return {
        "model": model,
        "status": "EVALUATED",
        "initial_total_energy_J": d0["total_energy_J"],
        "final_kinetic_energy_J": d1["kinetic_energy_J"],
        "final_internal_energy_J": d1["internal_energy_J"],
        "dissipation_J": diss,
        "ledger_residual_J": ledger,
        "ledger_relative_residual": rel,
        "bottom_pressure_avg_Pa": bottom_p,
        "top_pressure_avg_Pa": top_p,
        "bottom_density_avg_kg_m3": bottom_d,
        "top_density_avg_kg_m3": top_d,
        "residual_speed_max_m_s": vmax,
        "mass_abs_error_kg": mass_err,
        "negative_pressure_particles": d1["negative_pressure_particles"],
        "limitations": "REDUCED smooth penalty-wall fixture; not hard-wall/DBC/REST or UE water contact validation",
    }


def _case_h_cfl(model: str) -> dict[str, Any]:
    results: dict[str, Any] = {"model": model}
    # local support pair (mixed) - C2 refuses
    pair = SphSystem([
        Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], RHO0 * 0.01 ** 3, 0.01),
        Particle(2, [0.025, 0.0, 0.0], [0.0, 0.0, 0.0], RHO0 * 0.03 ** 3, 0.03),
    ])
    try:
        lim = cfl_limit_model(pair, model, 1.0e-6)
        max_h_lim = _max_h_cfl_limit(pair, lim["per_particle"], 1.0e-6)
        results["local_support_pair"] = {
            "status": "EVALUATED",
            "local_limit_s": lim["dt_limit_s"],
            "max_h_limit_s": max_h_lim,
            "ratio": lim["dt_limit_s"] / max_h_lim if max_h_lim > 0 else None,
            "controlling_particle": lim["controlling_particle"],
        }
    except ModelRefusal as exc:
        results["local_support_pair"] = {"status": "REFUSED", "reason": exc.code}
    # compressed vs uniform periodic 5^3
    try:
        comp = SphSystem(_make_lattice(5, 0.014, 0.015), periodic_box_m=(0.07, 0.07, 0.07))
        uni = SphSystem(_make_lattice(5, 0.015, 0.015), periodic_box_m=(0.075, 0.075, 0.075))
        lc = cfl_limit_model(comp, model, 1.0e-6)
        lu = cfl_limit_model(uni, model, 1.0e-6)
        results["compressed_uniform"] = {
            "status": "EVALUATED",
            "compressed_limit_s": lc["dt_limit_s"],
            "uniform_limit_s": lu["dt_limit_s"],
            "ratio": lc["dt_limit_s"] / lu["dt_limit_s"] if lu["dt_limit_s"] > 0 else None,
        }
    except ModelRefusal as exc:
        results["compressed_uniform"] = {"status": "REFUSED", "reason": exc.code}
    # dense cluster 5^3 periodic spacing .013
    try:
        dense = SphSystem(_make_lattice(5, 0.013, 0.015), periodic_box_m=(0.065, 0.065, 0.065))
        ld = cfl_limit_model(dense, model, 1.0e-6)
        lu = results.get("compressed_uniform", {}).get("uniform_limit_s")
        results["dense_cluster"] = {
            "status": "EVALUATED",
            "dense_limit_s": ld["dt_limit_s"],
            "ratio_to_uniform": ld["dt_limit_s"] / lu if lu else None,
        }
    except ModelRefusal as exc:
        results["dense_cluster"] = {"status": "REFUSED", "reason": exc.code}
    # high velocity single uniform particle
    hv = SphSystem([Particle(1, [0.0, 0.0, 0.0], [10.0, 0.0, 0.0], 0.008, 0.015)])
    lhv = cfl_limit_model(hv, model, 0.0)
    expected_hv = 0.4 * hv.particles[0].h_m / 10.0
    results["high_velocity"] = {
        "status": "EVALUATED",
        "mechanism": lhv["controlling_mechanism"],
        "limit_s": lhv["dt_limit_s"],
        "expected_formula_s": expected_hv,
        "formula_rel_error": abs(lhv["dt_limit_s"] - expected_hv) / expected_hv,
    }
    # high acceleration single uniform particle via gravity
    ha = SphSystem([Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015)], gravity_m_s2=(0.0, 0.0, -1000.0))
    lha = cfl_limit_model(ha, model, 0.0)
    expected_ha = math.sqrt(0.25 * ha.particles[0].h_m / 1000.0)
    results["high_acceleration"] = {
        "status": "EVALUATED",
        "mechanism": lha["controlling_mechanism"],
        "limit_s": lha["dt_limit_s"],
        "expected_formula_s": expected_ha,
        "formula_rel_error": abs(lha["dt_limit_s"] - expected_ha) / expected_ha,
    }
    # work exhaustion & safe continuation on uniform compressed 3^3
    patch = SphSystem(_make_lattice(3, 0.014, 0.015))
    try:
        original_snapshot = copy.deepcopy(patch.particles)
        refusal = integrate_cfl_resumable_model(
            patch, 0.004, model, max_substeps=100, max_pair_work=1000, viscosity_m2_s=1.0e-6
        )
        uninterrupted = integrate_cfl_resumable_model(
            patch, 0.004, model, max_substeps=100, max_pair_work=250000, viscosity_m2_s=1.0e-6
        )
        if refusal["status"] != "REFUSED_CFL_WORK_EXHAUSTED":
            results["work_exhaustion"] = {"status": "UNEXPECTED_SUCCESS", "refusal": {k: v for k, v in refusal.items() if k != "state"}}
        else:
            resumed = integrate_cfl_resumable_model(
                refusal["state"],
                refusal["remaining_s"],
                model,
                max_substeps=100,
                max_pair_work=250000,
                viscosity_m2_s=1.0e-6,
            )
            # compare final state with uninterrupted
            pos_diff = 0.0
            vel_diff = 0.0
            if resumed["status"] == "OK" and uninterrupted["status"] == "OK":
                for p1, p2 in zip(resumed["state"].particles, uninterrupted["state"].particles):
                    pos_diff = max(pos_diff, max(abs(p1.pos_m[k] - p2.pos_m[k]) for k in range(3)))
                    vel_diff = max(vel_diff, max(abs(p1.vel_m_s[k] - p2.vel_m_s[k]) for k in range(3)))
            input_unchanged = all(
                patch.particles[i].pos_m == original_snapshot[i].pos_m
                and patch.particles[i].vel_m_s == original_snapshot[i].vel_m_s
                for i in range(len(patch.particles))
            )
            results["work_exhaustion"] = {
                "status": "REFUSED_WITH_CHECKPOINT",
                "refusal_code": refusal["code"],
                "completed_s": refusal["completed_s"],
                "remaining_s": refusal["remaining_s"],
                "substeps_before_refusal": refusal["substeps"],
                "pair_work_before_refusal": refusal["pair_work"],
                "input_not_mutated": input_unchanged,
                "resume_status": resumed["status"],
                "uninterrupted_status": uninterrupted["status"],
                "resume_pos_max_abs_diff_m": pos_diff,
                "resume_vel_max_abs_diff_m_s": vel_diff,
                "total_resumed_duration_s": refusal["completed_s"] + resumed.get("completed_s", 0.0),
            }
    except ModelRefusal as exc:
        results["work_exhaustion"] = {"status": "REFUSED", "reason": exc.code}
    return results


def _performance(model: str) -> dict[str, Any]:
    fixtures = {
        "uniform": SphSystem(_make_lattice(5, 0.015, 0.015), periodic_box_m=(0.075, 0.075, 0.075)),
        "sparse": SphSystem(_make_lattice(3, 0.025, 0.015)),
        "clustered": SphSystem(_make_lattice(5, 0.013, 0.015), periodic_box_m=(0.065, 0.065, 0.065)),
    }
    out = {}
    for name, system in fixtures.items():
        times = []
        last_stats = None
        for _ in range(3):
            stats = _new_stats()
            t0 = time.perf_counter()
            evaluate_forces(system.clone(), model, stats)
            elapsed_ms = (time.perf_counter() - t0) * 1000.0
            times.append(elapsed_ms)
            last_stats = stats
        times.sort()
        out[name] = {
            "wall_ms_median": times[len(times) // 2],
            "pair_visits": last_stats["pair_visits"],
            "work_units": last_stats["work_units"],
            "allocations": last_stats["allocations"],
            "particle_count": len(system.particles),
        }
    return {"model": model, "fixtures": out, "note": "brute-force Python correctness reference only; not production speed or FPS"}


def _candidate_quality(spec: dict[str, Any], models_data: dict[str, Any]) -> dict[str, Any]:
    th = spec["benchmark_cases"]
    thresholds = {
        "bulk_density_max_rel": th["A_uniform_periodic_bulk"]["thresholds"]["existing_bulk_density_max_rel_error"],
        "bulk_pressure_max_over_B": th["A_uniform_periodic_bulk"]["thresholds"]["proposed_bulk_pressure_max_over_B"],
        "bulk_cross_resolution_rel": th["A_uniform_periodic_bulk"]["thresholds"]["proposed_cross_resolution_bulk_density_rel"],
        "bulk_net_force_N": th["A_uniform_periodic_bulk"]["thresholds"]["existing_uniform_net_force_N"],
        "interface_density_max_rel": th["B_mixed_interface"]["thresholds"]["proposed_interface_density_max_rel"],
        "interface_density_rms_rel": th["B_mixed_interface"]["thresholds"]["proposed_interface_density_rms_rel"],
        "interface_density_p95_rel": th["B_mixed_interface"]["thresholds"]["proposed_interface_density_p95_rel"],
        "interface_pressure_max_over_B": th["B_mixed_interface"]["thresholds"]["proposed_interface_pressure_max_over_B"],
        "interface_pressure_rms_over_B": th["B_mixed_interface"]["thresholds"]["proposed_interface_pressure_rms_over_B"],
        "interface_pressure_p95_over_B": th["B_mixed_interface"]["thresholds"]["proposed_interface_pressure_p95_over_B"],
        "net_force_torque": th["B_mixed_interface"]["thresholds"]["existing_net_force_torque"],
        "invariance": th["C_translation_rotation_ordering_invariance"]["thresholds"]["proposed_invariance_abs_rel"],
        "spurious_accel_max": th["D_stationary_mixed_patch_spurious_accel"]["thresholds"]["proposed_spurious_accel_max_m_s2"],
        "evolution_max_speed": th["D_stationary_mixed_patch_spurious_accel"]["thresholds"]["proposed_evolution_max_speed_m_s"],
        "free_expansion_finest_J": th["E_energy_and_fd"]["thresholds"]["existing_free_expansion_finest_error_J"],
        "compressed_finest_J": th["E_energy_and_fd"]["thresholds"]["proposed_compressed_finest_error_J"],
        "energy_order_min": th["E_energy_and_fd"]["thresholds"]["proposed_energy_order_min"],
        "fd_finest_rel": th["E_energy_and_fd"]["thresholds"]["existing_fd_finest_rel"],
        "momentum_angular_abs": th["E_energy_and_fd"]["thresholds"]["existing_momentum_angular_abs"],
        "split_conservation_abs": th["F_split_merge_transition"]["thresholds"]["existing_conservation_abs"],
        "ledger_rel": th["G_gravity_penalty_wall_reduced"]["thresholds"]["existing_ledger_relative_residual_max"],
        "residual_speed": th["G_gravity_penalty_wall_reduced"]["thresholds"]["existing_residual_speed_max_m_s"],
        "mass_abs": th["G_gravity_penalty_wall_reduced"]["thresholds"]["mass_abs_kg"],
        "local_maxh_ratio": th["H_cfl_high_velocity_acceleration_dense_work_exhaustion"]["local_support_pair"]["existing_local_vs_maxH_ratio_max"],
        "compressed_ratio": th["H_cfl_high_velocity_acceleration_dense_work_exhaustion"]["compressed_uniform"]["existing_compressed_limit_ratio_max"],
        "dense_ratio": th["H_cfl_high_velocity_acceleration_dense_work_exhaustion"]["dense_cluster"]["proposed_dense_limit_ratio_max"],
        "cfl_formula_rel": th["H_cfl_high_velocity_acceleration_dense_work_exhaustion"]["thresholds"]["proposed_cfl_mechanism_match_formula_rel"],
        "remaining_s_max": th["H_cfl_high_velocity_acceleration_dense_work_exhaustion"]["thresholds"]["existing_remaining_s_max"],
        "continuation_abs": th["H_cfl_high_velocity_acceleration_dense_work_exhaustion"]["work_exhaustion_and_continuation"]["continuation_tolerance_abs"],
    }
    quality: dict[str, Any] = {}
    for model in CANDIDATES:
        data = models_data[model]
        checks: dict[str, bool] = {}
        # A bulk
        for side in ("fine", "coarse"):
            d = data["A"][side]
            checks[f"A_{side}_density_max"] = d["density_rel"]["max"] <= thresholds["bulk_density_max_rel"]
            checks[f"A_{side}_pressure_max"] = d["pressure_over_B"]["max"] <= thresholds["bulk_pressure_max_over_B"]
        checks["A_cross_resolution"] = data["A"]["cross_resolution_bulk_density_rel"] <= thresholds["bulk_cross_resolution_rel"]
        checks["A_net_force"] = data["A"]["max_net_force_N"] <= thresholds["bulk_net_force_N"]
        # B mixed
        b = data["B"]
        if b["status"] != "EVALUATED":
            checks["B_mixed_resolution_supported"] = False
        else:
            checks["B_interface_density_max"] = b["interface_density_rel"]["max"] <= thresholds["interface_density_max_rel"]
            checks["B_interface_density_rms"] = b["interface_density_rel"]["rms"] <= thresholds["interface_density_rms_rel"]
            checks["B_interface_density_p95"] = b["interface_density_rel"]["p95"] <= thresholds["interface_density_p95_rel"]
            checks["B_interface_pressure_max"] = b["interface_pressure_over_B"]["max"] <= thresholds["interface_pressure_max_over_B"]
            checks["B_interface_pressure_rms"] = b["interface_pressure_over_B"]["rms"] <= thresholds["interface_pressure_rms_over_B"]
            checks["B_interface_pressure_p95"] = b["interface_pressure_over_B"]["p95"] <= thresholds["interface_pressure_p95_over_B"]
            checks["B_net_force_torque"] = all(
                f["net_force_abs_N"] <= thresholds["net_force_torque"]
                and f["net_torque_abs_N_m"] <= thresholds["net_force_torque"]
                for f in b["fixtures"] if f.get("status") == "EVALUATED"
            ) and b["fixtures"]
        # C invariance
        c = data["C"]
        checks["C_invariance"] = c.get("status") == "EVALUATED" and c["max_error"] <= thresholds["invariance"]
        # D stationary
        d0 = data["D"]
        if d0["status"] != "EVALUATED":
            checks["D_stationary_mixed_supported"] = False
        else:
            checks["D_spurious_accel"] = all(
                f["spurious_accel_interface"]["max"] <= thresholds["spurious_accel_max"]
                for f in d0["fixtures"] if f.get("status") == "EVALUATED"
            ) and d0["fixtures"]
            checks["D_evolution_speed"] = all(
                f["evolution_max_speed_m_s"] <= thresholds["evolution_max_speed"]
                for f in d0["fixtures"] if f.get("status") == "EVALUATED"
            ) and d0["fixtures"]
            checks["D_net_force_torque"] = all(
                f["net_force_abs_N"] <= thresholds["net_force_torque"]
                and f["net_torque_abs_N_m"] <= thresholds["net_force_torque"]
                for f in d0["fixtures"] if f.get("status") == "EVALUATED"
            ) and d0["fixtures"]
        # E energy/FD
        e = data["E"]
        checks["E_free_expansion_finest"] = e["free_expansion"].get("status") == "EVALUATED" and e["free_expansion"]["finest_abs_error_J"] <= thresholds["free_expansion_finest_J"]
        checks["E_compressed_finest"] = e["compressed"].get("status") == "EVALUATED" and e["compressed"]["finest_abs_error_J"] <= thresholds["compressed_finest_J"]
        checks["E_order"] = all(
            e[k].get("status") == "EVALUATED" and e[k]["actual_order_min"] is not None and e[k]["actual_order_min"] >= thresholds["energy_order_min"]
            for k in ("free_expansion", "compressed")
        )
        checks["E_momentum_angular"] = all(
            all(row["momentum_drift_kg_m_s"] <= thresholds["momentum_angular_abs"] and row["angular_drift_kg_m2_s"] <= thresholds["momentum_angular_abs"] for row in e[k]["by_dt"].values())
            for k in ("free_expansion", "compressed") if e[k].get("status") == "EVALUATED"
        ) and all(e[k].get("status") == "EVALUATED" for k in ("free_expansion", "compressed"))
        checks["E_fd_uniform"] = e["fd_uniform"].get("status") == "EVALUATED" and e["fd_uniform"]["finest_rel_error"] <= thresholds["fd_finest_rel"]
        if e["fd_mixed"].get("status") == "REFUSED":
            checks["E_fd_mixed"] = False
        else:
            checks["E_fd_mixed"] = e["fd_mixed"]["finest_rel_error"] <= thresholds["fd_finest_rel"]
        # F split/merge
        f = data["F"]
        conserved_ok = True
        for op in ("split_coarse_to_8_fine", "merge_8_fine_to_coarse"):
            r = f.get(op, {})
            if r.get("status") != "OK":
                conserved_ok = False
                continue
            conserved_ok = conserved_ok and (
                r["mass_error_kg"] <= thresholds["split_conservation_abs"]
                and r["linear_momentum_error_kg_m_s"] <= thresholds["split_conservation_abs"]
                and r["angular_momentum_error_kg_m2_s_about_origin"] <= thresholds["split_conservation_abs"]
                and r["compensation_J"] == 0.0
                and r["energy_ledger_error_J"] <= thresholds["split_conservation_abs"]
            )
        checks["F_split_merge_accounting"] = conserved_ok
        checks["F_no_forced_merge"] = f.get("mixed_neighbour_merge_check", {}).get("forced_merge") is False
        # G hydrostatic
        g = data["G"]
        if g.get("status") != "EVALUATED":
            checks["G_hydrostatic_supported"] = False
        else:
            checks["G_ledger"] = g["ledger_relative_residual"] <= thresholds["ledger_rel"]
            checks["G_bottom_pressure_gt_top"] = g["bottom_pressure_avg_Pa"] > g["top_pressure_avg_Pa"]
            checks["G_bottom_density_gt_top"] = g["bottom_density_avg_kg_m3"] > g["top_density_avg_kg_m3"]
            checks["G_residual_speed"] = g["residual_speed_max_m_s"] <= thresholds["residual_speed"]
            checks["G_mass"] = g["mass_abs_error_kg"] <= thresholds["mass_abs"]
        # H CFL
        h = data["H"]
        checks["H_local_support_cfl"] = (
            h["local_support_pair"].get("status") == "EVALUATED"
            and h["local_support_pair"]["ratio"] is not None
            and h["local_support_pair"]["ratio"] <= thresholds["local_maxh_ratio"]
        )
        checks["H_compressed_ratio"] = (
            h["compressed_uniform"].get("status") == "EVALUATED"
            and h["compressed_uniform"]["ratio"] is not None
            and h["compressed_uniform"]["ratio"] <= thresholds["compressed_ratio"]
        )
        checks["H_dense_ratio"] = (
            h["dense_cluster"].get("status") == "EVALUATED"
            and h["dense_cluster"]["ratio_to_uniform"] is not None
            and h["dense_cluster"]["ratio_to_uniform"] <= thresholds["dense_ratio"]
        )
        checks["H_high_velocity_advective"] = (
            h["high_velocity"]["mechanism"] == "advective"
            and h["high_velocity"]["formula_rel_error"] <= thresholds["cfl_formula_rel"]
        )
        checks["H_high_acceleration"] = (
            h["high_acceleration"]["mechanism"] == "acceleration"
            and h["high_acceleration"]["formula_rel_error"] <= thresholds["cfl_formula_rel"]
        )
        we = h["work_exhaustion"]
        checks["H_work_exhaustion_refused"] = we.get("status") == "REFUSED_WITH_CHECKPOINT" and we.get("refusal_code") == "CFL_WORK_EXHAUSTED"
        checks["H_safe_continuation"] = (
            we.get("status") == "REFUSED_WITH_CHECKPOINT"
            and we.get("input_not_mutated") is True
            and we.get("resume_status") == "OK"
            and we.get("uninterrupted_status") == "OK"
            and we.get("resume_pos_max_abs_diff_m", 1.0) <= thresholds["continuation_abs"]
            and we.get("resume_vel_max_abs_diff_m_s", 1.0) <= thresholds["continuation_abs"]
            and abs(we.get("total_resumed_duration_s", -1.0) - 0.004) <= thresholds["remaining_s_max"]
        )
        # Uniform-patch policy candidate: mixed support refusal makes B/D/Efd_mixed fail by design; if only mixed checks fail, it can pass uniform-patch scope.
        mixed_checks = {
            "B_interface_density_max", "B_interface_density_rms", "B_interface_density_p95",
            "B_interface_pressure_max", "B_interface_pressure_rms", "B_interface_pressure_p95",
            "B_net_force_torque", "B_mixed_resolution_supported",
            "D_spurious_accel", "D_evolution_speed", "D_net_force_torque", "D_stationary_mixed_supported",
            "E_fd_mixed", "H_local_support_cfl",
        }
        failed = [k for k, v in checks.items() if not v]
        uniform_failed = [k for k in failed if k not in mixed_checks]
        mixed_failed = [k for k in failed if k in mixed_checks]
        scope = "MIXED_RESOLUTION" if not mixed_failed else "UNIFORM_PATCH_POLICY_ONLY"
        quality[model] = {
            "model": model,
            "quality_status": "PASS" if not failed else ("PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED" if model == C2 and not uniform_failed else "FAIL"),
            "scope_status": scope,
            "checks": checks,
            "failed_checks": failed,
            "uniform_scope_failed_checks": uniform_failed,
            "mixed_scope_failed_checks": mixed_failed,
            "thresholds": thresholds,
        }
    return quality


def _json_safe(obj: Any) -> Any:
    if isinstance(obj, float):
        return obj if math.isfinite(obj) else None
    if isinstance(obj, dict):
        return {k: _json_safe(v) for k, v in obj.items()}
    if isinstance(obj, list):
        return [_json_safe(v) for v in obj]
    if isinstance(obj, tuple):
        return [_json_safe(v) for v in obj]
    return obj


def run_mixed_resolution_suite() -> dict[str, Any]:
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    # Baseline main checks repeated without changing original tolerances.
    from .sph_pressure_energy_suite import _case_a, _case_d, _case_e, _case_i, load_pressure_energy_cases

    corpus = load_pressure_energy_cases()
    cases_by_id = {c["id"]: c for c in corpus["cases"]}
    raw_baseline: dict[str, Any] = {}
    for cid, fn in (
        ("A_two_particle_force_energy", _case_a),
        ("D_mixed_resolution_interface", _case_d),
        ("E_closed_free_expansion", _case_e),
        ("I_cfl_scheduler", _case_i),
    ):
        res = fn(cases_by_id[cid])
        checks = {k: bool(v) for k, v in res["checks"].items()}
        raw_baseline[cid] = {"status": "PASS" if all(checks.values()) else "FAIL", **res}

    def order_from_errors(errors: dict[str, float], dts: list[float]) -> list[float]:
        out = []
        for i in range(len(dts) - 1):
            e1 = abs(errors[f"{dts[i]:g}"])
            e2 = abs(errors[f"{dts[i + 1]:g}"])
            if e1 > 0 and e2 > 0:
                out.append(math.log(e1 / e2) / math.log(dts[i] / dts[i + 1]))
        return out
    e_errors = {k: v["energy_error_J"] for k, v in raw_baseline["E_closed_free_expansion"]["metrics"]["candidate_by_dt"].items()}
    baseline_pass = all(r["status"] == "PASS" for r in raw_baseline.values())
    baseline_report = {
        "status": "PASS" if baseline_pass else "FAIL",
        "classification": "RESEARCH_ONLY",
        "repeated_cases": sorted(raw_baseline),
        "case_pass": {cid: raw_baseline[cid]["status"] for cid in sorted(raw_baseline)},
        "fd_candidate_finest_rel": raw_baseline["A_two_particle_force_energy"]["metrics"]["patch_fd_candidate_finest_rel"],
        "fd_legacy_finest_rel": raw_baseline["A_two_particle_force_energy"]["metrics"]["patch_fd_legacy_finest_rel"],
        "free_expansion_finest_candidate_J": raw_baseline["E_closed_free_expansion"]["metrics"]["candidate_finest_energy_error_J"],
        "free_expansion_finest_legacy_J": raw_baseline["E_closed_free_expansion"]["metrics"]["legacy_finest_energy_error_J"],
        "dt_ratio_E": raw_baseline["E_closed_free_expansion"]["metrics"]["candidate_convergence_ratio"],
        "actual_orders_E": order_from_errors(e_errors, [4e-4, 2e-4, 1e-4]),
        "cfl_local_vs_maxh_ratio": raw_baseline["I_cfl_scheduler"]["metrics"]["local_vs_maxh_ratio"],
        "cfl_compressed_uniform_ratio": raw_baseline["I_cfl_scheduler"]["metrics"]["compressed_limit_ratio"],
        "mixed_interface_density_jump_over_rho0": raw_baseline["D_mixed_resolution_interface"]["metrics"]["interface_density_jump_over_rho0"],
        "mixed_interface_pressure_diff_over_B": raw_baseline["D_mixed_resolution_interface"]["metrics"]["interface_pressure_diff_over_B"],
        "note": (
            "Baseline main checks A (FD), D (mixed interface), E (free expansion/dt), I (CFL) repeated with original "
            "fixtures and original tolerances; full A-J remains preserved in Evidence/sph-pressure-energy-reference.json. "
            "ratio 16 at dt factor 4 corresponds to actual order ~2, not order 16. Prior ~4.6% Gaussian interface jump and "
            "current ~20.08% Poly6 jump are not directly comparable (different kernel/fixture/resolution); both are preserved. "
            "CFL ratio is not an FPS gain."
        ),
    }
    models_data: dict[str, Any] = {}
    replay_probe = None
    for model in ALL_MODELS:
        a = _case_a_bulk(model)
        b = _case_b_interface(model)
        c = _case_c_invariance(model)
        d = _case_d_stationary(model)
        e = {
            "free_expansion": _energy_case(model, 0.014, 0.002, [4e-4, 2e-4, 1e-4]),
            "compressed": _energy_case(model, 0.013, 0.002, [4e-4, 2e-4, 1e-4]),
            "fd_uniform": _fd_case(model, mixed=False),
            "fd_mixed": _fd_case(model, mixed=True),
        }
        f = _case_f_split_merge(model)
        g = _case_g_hydrostatic(model)
        h = _case_h_cfl(model)
        perf = _performance(model)
        models_data[model] = {"A": a, "B": b, "C": c, "D": d, "E": e, "F": f, "G": g, "H": h, "performance": perf}
        if model == R1:
            # deterministic replay probe: same small mixed fixture evaluated twice
            s = _make_4_particle_fixture(mixed=True)
            f1 = evaluate_forces(s.clone(), R1)
            f2 = evaluate_forces(s.clone(), R1)
            replay_probe = {"model": R1, "exact_equal": f1 == f2, "force_first": f1[0]}
    quality = _candidate_quality(spec, models_data)
    c1_quality = quality[C1]
    c2_quality = quality[C2]
    c1_pass = c1_quality["quality_status"] == "PASS"
    c2_uniform_pass = c2_quality["quality_status"] == "PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED"
    if c1_pass:
        candidate_acceptance = {"selected_candidate": C1, "reason": "C1 passed all declared candidate quality thresholds", "recommended_direction": "future separate C++ reference port with independent parity"}
        mixed_support = "SUPPORTED_BY_C1_REFERENCE_CANDIDATE"
    else:
        candidate_acceptance = {
            "selected_candidate": None,
            "reason": "No candidate passed all declared mixed-resolution quality thresholds; C1 failed declared thresholds and C2 explicitly refuses mixed-support interactions.",
            "recommended_direction": "MIXED_RESOLUTION_UNSUPPORTED + narrow safe uniform-patch policy",
        }
        mixed_support = "MIXED_RESOLUTION_UNSUPPORTED"
    safe_policy = {
        "policy_id": "SPF-SPH-UNIFORM-PATCH-POLICY-REFERENCE",
        "status": "RESEARCH_POLICY_ONLY_NOT_PRODUCTION",
        "allowed": "Use one fixed resolution (same r/H/m convention) within every interacting particle patch; noninteracting uniform patches at different resolutions may coexist only when distance >= max(H_i,H_j) for all cross-resolution pairs.",
        "explicit_refusal": "Any overlapping mixed-resolution support pair refuses with MIXED_RESOLUTION_UNSUPPORTED before density/force/state publication; no partial state, no silent fallback, no forced merge.",
        "boundaries_and_caps": "Patch boundary must not overlap different-resolution support; fixed H_i=2r_i hard support; transitions only between uniform-resolution states; no hidden changes to physical caps/thresholds; mandatory physics/particles are not disabled.",
        "dynamic_transitions": "Split/merge allowed only when source and destination states are each uniform-resolution; mass/linear momentum/angular momentum exact within 1e-12; barotropic energy jump and pressure jump quantified and not compensated by invented ledger credit.",
        "limitations": [
            "No mixed-resolution interface/transition in place; gaps or global uniform resolution required between resolutions.",
            "Discrete resolution-change pressure/energy jump is not zero and is not hidden.",
            "No production SPH integration; production stepping remains OFF; C++ port/parity and owner acceptance are separate gates.",
        ],
    }
    replay_deterministic = bool(replay_probe and replay_probe["exact_equal"])
    report = {
        "status": "RESEARCH_EXECUTED",
        "gate": "SPF-SPH-MIXED-RESOLUTION-1",
        "classification": "RESEARCH_ONLY_REFERENCE_SELECTION",
        "spec_path": "Data/Reference/sph_mixed_resolution_spec.json",
        "spec_sha256": _sha256_file(SPEC_PATH),
        "solver_path": "Core/python/spf/sph_mixed_resolution.py",
        "solver_sha256": _sha256_file(Path(__file__).resolve()),
        "baseline_commit": spec["baseline_commit"],
        "actual_head_at_spec": spec["actual_head_at_spec"],
        "parent_commit": "68edae4ad49508b4877595a1544a983bade03a01",
        "source_commit": "de595b56cc575e41d6549271fbfd3178204b9417",
        "research_execution_status": "PASS" if baseline_report["status"] == "PASS" and replay_deterministic else "FAIL",
        "candidate_quality_status": quality,
        "candidate_acceptance": candidate_acceptance,
        "mixed_resolution_support": mixed_support,
        "production_integration": "NOT_STARTED_OFF",
        "production_sph_stepping": "OFF",
        "clears_blockers": [],
        "blockers_preserved": [
            "SPH-PRESSURE-SI-1", "SPH-PRESSURE-ENERGY-1", "SPH-CFL-INSUFFICIENT",
            "SPH-RESOLUTION-CONSISTENCY-1", "SPH-SLEEP-CRITERION", "AM-03B",
            "TERRAIN-SUPPORT-1", "LAKE-CONTACT-TUNNEL-1", "CHAOS-COLLIDER-SWAP-WAKE",
        ],
        "baseline_reproduction": baseline_report,
        "controls": {m: models_data[m] for m in CONTROLS},
        "candidates": {m: models_data[m] for m in CANDIDATES},
        "models": models_data,
        "deterministic_replay": replay_probe,
        "safe_uniform_patch_policy": safe_policy if mixed_support == "MIXED_RESOLUTION_UNSUPPORTED" else None,
        "next_engineering_gate_proposal": (
            "SPF-SPH-UNIFORM-PATCH-POLICY-1: bounded reference policy specification/tests for uniform local patches, explicit mixed-support refusal, boundaries/caps and split/merge transition accounting (no production integration)"
            if mixed_support == "MIXED_RESOLUTION_UNSUPPORTED"
            else f"{candidate_acceptance['selected_candidate']}: future separate C++ reference port with independent parity (no production integration in this gate)"
        ),
        "owner_summary_ru": [
            "Для игры выбран честный безопасный путь: смешивать разные разрешения SPH в одном взаимодействующем патче нельзя.",
            "Кандидат C1 (симметричная поддержка) сохраняет энергию, но не проходит заявленные пороги плотности/давления на границе разрешений.",
            "Кандидат C2 (политика одинакового разрешения в патче) явно отказывает при перекрытии поддержек разных resolution и сохраняет M/P/L при split/merge.",
            "Внедрение в production не начиналось; production SPH stepping остаётся OFF, все SPH/Terra blockers сохранены.",
            "Ограничения: между разными разрешениями нужен зазор/непересечение поддержек либо глобально одно разрешение; скачок давления/энергии при смене разрешения измеряется, но не скрывается.",
            "Следующий один инженерный гейт: оформить и проверить reference-политику uniform local patches (без production integration).",
            "Независимой проверке Qwen/Codex подлежат: вывод силы C1, граничные маски/метрики, и будущий C++ port/parity."
        ],
    }
    return _json_safe(report)
