"""SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 independent conservative SPH reference.

Research/reference only. It does not modify, enable or claim acceptance for
production SPH or any Terra gate. SI units, double precision, deterministic
brute-force pair order. Compares the historical/common-H pressure formula
(with summation density rho_i = m_i W(0,H_i) + sum_j m_j W(r_ij,H_j), H_i=2r_i)
against one mathematically consistent barotropic Hamiltonian candidate.

Reference formulas (see SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md):
- Poly6 W(r,h)=315/(64*pi*h^9)*(h^2-r^2)^3 for r<h,
  grad_i W = -945/(32*pi*h^9)*(h^2-r^2)^2*(x_i-x_j).
- Tait P=B*((rho/rho0)^gamma-1), no hidden rho/v/P clamps.
- Barotropic specific internal energy:
  u(rho)=B/rho0*[((rho/rho0)^(gamma-1)-1)/(gamma-1) + rho0/rho - 1].
- Consistent fixed-H candidate force (H_i fixed per particle, not h(rho)):
  F_i = -sum_j m_i*m_j*[(P_i/rho_i^2) grad_i W(r_ij,H_j)
                         +(P_j/rho_j^2) grad_i W(r_ij,H_i)].
- Legacy/common-H force:
  F_i = -sum_j m_i*m_j*((P_i+P_j)/(rho_i*rho_j)) grad_i W(r_ij,max(H_i,H_j)).
"""
from __future__ import annotations

import copy
import math
from dataclasses import dataclass, field
from typing import Any

PI = math.pi


class SphRefusal(Exception):
    def __init__(self, code: str, message: str, details: dict[str, Any] | None = None):
        self.code = code
        self.message = message
        self.details = details or {}
        super().__init__(f"{code}: {message}")


@dataclass
class SphEos:
    rho0_kg_m3: float = 1000.0
    stiffness_Pa: float = 2000.0
    gamma: float = 7.0
    min_rho_ratio: float = 1.0e-6
    max_rho_ratio: float = 1.0e6

    def validate_density(self, rho: float) -> None:
        if not math.isfinite(rho) or rho <= 0.0:
            raise SphRefusal("DENSITY_OUT_OF_DOMAIN", f"density must be finite and >0, got {rho!r}")
        lo = self.rho0_kg_m3 * self.min_rho_ratio
        hi = self.rho0_kg_m3 * self.max_rho_ratio
        if rho < lo or rho > hi:
            raise SphRefusal(
                "DENSITY_OUT_OF_DOMAIN",
                f"density {rho:.9g} outside declared domain [{lo:.9g}, {hi:.9g}] kg/m^3",
            )

    def pressure(self, rho: float) -> float:
        self.validate_density(rho)
        s = rho / self.rho0_kg_m3
        return self.stiffness_Pa * (s ** self.gamma - 1.0)

    def dp_drho(self, rho: float) -> float:
        self.validate_density(rho)
        s = rho / self.rho0_kg_m3
        return self.stiffness_Pa * self.gamma / self.rho0_kg_m3 * (s ** (self.gamma - 1.0))

    def sound_speed(self, rho: float) -> float:
        return math.sqrt(self.dp_drho(rho))

    def specific_internal_energy(self, rho: float) -> float:
        self.validate_density(rho)
        s = rho / self.rho0_kg_m3
        return (self.stiffness_Pa / self.rho0_kg_m3) * (
            ((s ** (self.gamma - 1.0) - 1.0) / (self.gamma - 1.0)) + (1.0 / s) - 1.0
        )


@dataclass
class Particle:
    id: int
    pos_m: list[float]
    vel_m_s: list[float]
    mass_kg: float
    radius_m: float
    density_kg_m3: float = 0.0
    pressure_Pa: float = 0.0

    @property
    def h_m(self) -> float:
        return 2.0 * self.radius_m


@dataclass
class SphSystem:
    particles: list[Particle]
    eos: SphEos = field(default_factory=SphEos)
    periodic_box_m: tuple[float, float, float] | None = None
    gravity_m_s2: tuple[float, float, float] = (0.0, 0.0, 0.0)
    boundary_walls: list[dict[str, Any]] = field(default_factory=list)
    work: dict[str, int] = field(
        default_factory=lambda: {
            "steps": 0,
            "density_pair_checks": 0,
            "density_pair_hits": 0,
            "force_pair_checks": 0,
            "force_pair_hits": 0,
            "power_pair_hits": 0,
            "wall_evaluations": 0,
            "finite_difference_density_evals": 0,
        }
    )

    def clone(self) -> "SphSystem":
        return SphSystem(
            particles=[copy.deepcopy(p) for p in self.particles],
            eos=copy.deepcopy(self.eos),
            periodic_box_m=tuple(self.periodic_box_m) if self.periodic_box_m else None,
            gravity_m_s2=tuple(self.gravity_m_s2),
            boundary_walls=copy.deepcopy(self.boundary_walls),
            work=dict(self.work),
        )


def _add(a: list[float], b: list[float], scale: float = 1.0) -> list[float]:
    return [a[0] + scale * b[0], a[1] + scale * b[1], a[2] + scale * b[2]]


def _sub(a: list[float], b: list[float]) -> list[float]:
    return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]


def _dot(a: list[float], b: list[float]) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a: list[float], b: list[float]) -> list[float]:
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def _norm(a: list[float]) -> float:
    return math.sqrt(_dot(a, a))


def _displacement(xi: list[float], xj: list[float], periodic_box: tuple[float, float, float] | None) -> list[float]:
    d = [xi[0] - xj[0], xi[1] - xj[1], xi[2] - xj[2]]
    if periodic_box is not None:
        for axis in range(3):
            length = periodic_box[axis]
            d[axis] -= length * round(d[axis] / length)
    return d


def _wrap(pos: list[float], periodic_box: tuple[float, float, float] | None) -> None:
    if periodic_box is None:
        return
    for axis in range(3):
        length = periodic_box[axis]
        pos[axis] -= length * math.floor(pos[axis] / length)
        # Guard floating -0.0 / exact boundary only by preserving mathematical coordinate.
        if pos[axis] >= length:
            pos[axis] -= length


def poly6_w(r_m: float, h_m: float) -> float:
    if not (0.0 <= r_m < h_m):
        return 0.0
    q = h_m * h_m - r_m * r_m
    return 315.0 / (64.0 * PI * h_m ** 9) * q * q * q


def poly6_grad(rvec_m: list[float], h_m: float) -> list[float]:
    r2 = _dot(rvec_m, rvec_m)
    if r2 <= 0.0 or r2 >= h_m * h_m:
        return [0.0, 0.0, 0.0]
    q = h_m * h_m - r2
    factor = -945.0 / (32.0 * PI * h_m ** 9) * q * q
    return [factor * rvec_m[0], factor * rvec_m[1], factor * rvec_m[2]]


def poly6_dW_dh(r_m: float, h_m: float) -> float:
    if not (0.0 <= r_m < h_m):
        return 0.0
    q = h_m * h_m - r_m * r_m
    return -945.0 / (64.0 * PI * h_m ** 10) * q * q * (h_m * h_m - 3.0 * r_m * r_m)


def validate_system(system: SphSystem, min_pair_distance_m: float = 1.0e-9) -> None:
    if not system.particles:
        raise SphRefusal("INVALID_INPUT", "system has no particles")
    seen_ids: set[int] = set()
    max_h = 0.0
    for p in system.particles:
        if p.id in seen_ids:
            raise SphRefusal("INVALID_INPUT", f"duplicate particle id {p.id}")
        seen_ids.add(p.id)
        if not math.isfinite(p.mass_kg) or p.mass_kg <= 0.0:
            raise SphRefusal("INVALID_INPUT", f"particle {p.id}: mass must be finite >0")
        if not math.isfinite(p.radius_m) or p.radius_m <= 0.0:
            raise SphRefusal("INVALID_INPUT", f"particle {p.id}: radius must be finite >0")
        for v in (p.pos_m, p.vel_m_s):
            if len(v) != 3 or any(not math.isfinite(x) for x in v):
                raise SphRefusal("INVALID_INPUT", f"particle {p.id}: non-finite or malformed vector")
        max_h = max(max_h, p.h_m)
    box = system.periodic_box_m
    if box is not None:
        for axis in range(3):
            if not math.isfinite(box[axis]) or box[axis] <= 0.0:
                raise SphRefusal("INVALID_INPUT", "periodic box dimensions must be finite >0")
            if box[axis] <= 2.0 * max_h:
                raise SphRefusal(
                    "PERIODIC_BOX_TOO_SMALL",
                    f"periodic box axis {axis}={box[axis]} must exceed 2*max(H)={2.0*max_h}",
                )
    # Near-coincident distinct particles are outside the central-force model.
    n = len(system.particles)
    for i in range(n):
        xi = system.particles[i].pos_m
        for j in range(i + 1, n):
            d = _displacement(xi, system.particles[j].pos_m, box)
            if _dot(d, d) <= min_pair_distance_m * min_pair_distance_m:
                raise SphRefusal(
                    "REFUSED_NEAR_COINCIDENT_PARTICLES",
                    f"particles {system.particles[i].id},{system.particles[j].id} closer than {min_pair_distance_m} m",
                )


def update_density_pressure(system: SphSystem) -> dict[str, Any]:
    validate_system(system)
    parts = system.particles
    n = len(parts)
    box = system.periodic_box_m
    # Precompute kernel constants and self-density (target/source H_i).
    h2 = [0.0] * n
    norm = [0.0] * n
    masses = [0.0] * n
    xs: list[list[float]] = []
    densities = [0.0] * n
    for i, p in enumerate(parts):
        hi = p.h_m
        hi2 = hi * hi
        ci = 315.0 / (64.0 * PI * hi ** 9)
        h2[i] = hi2
        norm[i] = ci
        masses[i] = p.mass_kg
        xs.append(p.pos_m)
        densities[i] = p.mass_kg * ci * (hi2 * hi2 * hi2)
    checks = 0
    hits = 0
    for i in range(n):
        xi = xs[i]
        mi = masses[i]
        hi2 = h2[i]
        ni = norm[i]
        for j in range(i + 1, n):
            xj = xs[j]
            checks += 1
            dx = xi[0] - xj[0]
            dy = xi[1] - xj[1]
            dz = xi[2] - xj[2]
            if box is not None:
                dx -= box[0] * round(dx / box[0])
                dy -= box[1] * round(dy / box[1])
                dz -= box[2] * round(dz / box[2])
            r2 = dx * dx + dy * dy + dz * dz
            # j contributes to rho_i using source support H_j.
            hj2 = h2[j]
            if r2 < hj2:
                q = hj2 - r2
                densities[i] += masses[j] * norm[j] * q * q * q
                hits += 1
            # i contributes to rho_j using source support H_i.
            if r2 < hi2:
                q = hi2 - r2
                densities[j] += mi * ni * q * q * q
                hits += 1
    system.work["density_pair_checks"] += checks
    system.work["density_pair_hits"] += hits
    # Validate all densities and pressures before mutating particle state.
    pressures = [0.0] * n
    negative = 0
    for i, rho in enumerate(densities):
        pressure = system.eos.pressure(rho)
        if not math.isfinite(pressure):
            raise SphRefusal("NONFINITE_PRESSURE", f"particle {parts[i].id}: non-finite pressure")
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


def evaluate_pressure_forces(system: SphSystem, formulation: str = "consistent") -> list[list[float]]:
    if formulation not in {"consistent", "legacy"}:
        raise SphRefusal("UNKNOWN_FORMULATION", f"unknown formulation: {formulation}")
    update_density_pressure(system)
    parts = system.particles
    n = len(parts)
    box = system.periodic_box_m
    forces = [[0.0, 0.0, 0.0] for _ in range(n)]
    # Precompute per-particle constants. Poly6 W=C*q^3, grad_i W=-6*C*q^2*(x_i-x_j).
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
    checks = 0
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
            checks += 1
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
            if formulation == "legacy":
                if hi >= hj:
                    pair_h2 = hi2
                    pair_norm = ni
                else:
                    pair_h2 = hj2
                    pair_norm = norm[j]
                if r2 <= 0.0 or r2 >= pair_h2:
                    continue
                q = pair_h2 - r2
                pj_p = press[j]
                pj_rho = rho[j]
                coef = (pi_p + pj_p) / (rho_i * pj_rho)
                scalar = 6.0 * mi * masses[j] * coef * pair_norm * q * q
            else:
                if r2 <= 0.0:
                    raise SphRefusal("REFUSED_NEAR_COINCIDENT_PARTICLES", "zero separation in force pair")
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
    system.work["force_pair_checks"] += checks
    system.work["force_pair_hits"] += hits
    return forces


def wall_forces_and_energy(system: SphSystem) -> tuple[list[list[float]], float, list[dict[str, Any]]]:
    """Smooth conservative penalty planes: U=0.5*k*penetration^2 inside thickness.

    A wall is {"axis":0|1|2, "side":"min"|"max", "coordinate_m":c,
               "stiffness_N_m":k, "thickness_m":d}. Particle radius offsets the
    allowed center coordinate from the physical plane. Boundary energy is
    included in total energy; work done by static walls = -delta U_wall.
    """
    n = len(system.particles)
    forces = [[0.0, 0.0, 0.0] for _ in range(n)]
    total = 0.0
    per_wall: list[dict[str, Any]] = []
    for w_index, wall in enumerate(system.boundary_walls):
        axis = int(wall["axis"])
        if axis not in (0, 1, 2) or wall["side"] not in ("min", "max"):
            raise SphRefusal("INVALID_WALL", "wall axis/side malformed")
        k = float(wall["stiffness_N_m"])
        thick = float(wall["thickness_m"])
        coord = float(wall["coordinate_m"])
        if not (math.isfinite(k) and k > 0.0 and math.isfinite(thick) and thick > 0.0 and math.isfinite(coord)):
            raise SphRefusal("INVALID_WALL", "wall stiffness/thickness/coordinate must be finite and positive")
        u_wall = 0.0
        contacts = 0
        for i, p in enumerate(system.particles):
            if wall["side"] == "min":
                gap = p.pos_m[axis] - (coord + p.radius_m)
                if gap < thick:
                    pen = thick - gap
                    if pen < 0.0:
                        pen = 0.0
                    u_wall += 0.5 * k * pen * pen
                    forces[i][axis] += k * pen
                    contacts += 1
            else:
                gap = (coord - p.radius_m) - p.pos_m[axis]
                if gap < thick:
                    pen = thick - gap
                    if pen < 0.0:
                        pen = 0.0
                    u_wall += 0.5 * k * pen * pen
                    forces[i][axis] -= k * pen
                    contacts += 1
        total += u_wall
        per_wall.append({"index": w_index, "energy_J": u_wall, "contacts": contacts})
    system.work["wall_evaluations"] += 1
    return forces, total, per_wall


def accelerations(system: SphSystem, formulation: str = "consistent") -> tuple[list[list[float]], dict[str, Any]]:
    forces = evaluate_pressure_forces(system, formulation)
    density_info = {
        "density_min": min(p.density_kg_m3 for p in system.particles),
        "density_max": max(p.density_kg_m3 for p in system.particles),
        "pressure_min": min(p.pressure_Pa for p in system.particles),
        "pressure_max": max(p.pressure_Pa for p in system.particles),
        "negative_pressure_particles": sum(1 for p in system.particles if p.pressure_Pa < 0.0),
    }
    wall_forces, wall_energy, _ = wall_forces_and_energy(system)
    g = system.gravity_m_s2
    acc = [
        [(forces[i][0] + wall_forces[i][0]) / system.particles[i].mass_kg + g[0],
         (forces[i][1] + wall_forces[i][1]) / system.particles[i].mass_kg + g[1],
         (forces[i][2] + wall_forces[i][2]) / system.particles[i].mass_kg + g[2]]
        for i in range(len(system.particles))
    ]
    return acc, {"density": density_info, "wall_energy_J": wall_energy}


def internal_energy_total(system: SphSystem) -> float:
    # Recompute density deterministically from current positions.
    update_density_pressure(system)
    return math.fsum(
        p.mass_kg * system.eos.specific_internal_energy(p.density_kg_m3) for p in system.particles
    )


def kinetic_energy(system: SphSystem) -> float:
    return math.fsum(0.5 * p.mass_kg * _dot(p.vel_m_s, p.vel_m_s) for p in system.particles)


def gravitational_potential(system: SphSystem) -> float:
    # U_g = -sum m_i g.x_i; force = -grad U_g = +m g.
    g = system.gravity_m_s2
    return -math.fsum(p.mass_kg * _dot(g, p.pos_m) for p in system.particles)


def diagnostics(system: SphSystem, *, refresh_density: bool = True) -> dict[str, Any]:
    if refresh_density:
        density_info = update_density_pressure(system)
    else:
        density_info = {}
    parts = system.particles
    momentum = [0.0, 0.0, 0.0]
    angular = [0.0, 0.0, 0.0]
    for p in parts:
        imp = [p.mass_kg * p.vel_m_s[0], p.mass_kg * p.vel_m_s[1], p.mass_kg * p.vel_m_s[2]]
        momentum = _add(momentum, imp)
        angular = _add(angular, _cross(p.pos_m, imp))
    u_sph = math.fsum(p.mass_kg * system.eos.specific_internal_energy(p.density_kg_m3) for p in parts)
    k = kinetic_energy(system)
    ug = gravitational_potential(system)
    _, uw, walls = wall_forces_and_energy(system)
    densities = [p.density_kg_m3 for p in parts]
    pressures = [p.pressure_Pa for p in parts]
    return {
        "mass_kg": math.fsum(p.mass_kg for p in parts),
        "momentum_kg_m_s": momentum,
        "angular_momentum_kg_m2_s": angular,
        "kinetic_energy_J": k,
        "internal_energy_J": u_sph,
        "gravitational_potential_J": ug,
        "wall_potential_energy_J": uw,
        "wall_energy_breakdown": walls,
        "total_energy_J": k + u_sph + ug + uw,
        "density_min_kg_m3": min(densities),
        "density_max_kg_m3": max(densities),
        "pressure_min_Pa": min(pressures),
        "pressure_max_Pa": max(pressures),
        "negative_pressure_particles": sum(1 for p in pressures if p < 0.0),
        "density_info": density_info,
    }


def instantaneous_power_residual(system: SphSystem, formulation: str = "consistent") -> dict[str, Any]:
    """Instantaneous dK/dt + dU_sph/dt for pressure-only forces.

    dU/dt is computed independently from kernel gradients and velocities:
      drho_i/dt = sum_{j!=i} m_j grad_i W(x_i-x_j,H_j) . (v_i-v_j)
      dU/dt = sum_i m_i P_i/rho_i^2 * drho_i/dt.
    """
    forces = evaluate_pressure_forces(system, formulation)
    parts = system.particles
    n = len(parts)
    box = system.periodic_box_m
    kinetic_power = math.fsum(_dot(forces[i], parts[i].vel_m_s) for i in range(n))
    dU_dt = 0.0
    hits = 0
    for i in range(n):
        pi = parts[i]
        drho = 0.0
        for j in range(n):
            if i == j:
                continue
            pj = parts[j]
            d = _displacement(pi.pos_m, pj.pos_m, box)
            hj = pj.h_m
            r2 = _dot(d, d)
            if r2 <= 0.0 or r2 >= hj * hj:
                continue
            g = poly6_grad(d, hj)
            vdiff = _sub(pi.vel_m_s, pj.vel_m_s)
            drho += pj.mass_kg * _dot(g, vdiff)
            hits += 1
        dU_dt += pi.mass_kg * pi.pressure_Pa / (pi.density_kg_m3 * pi.density_kg_m3) * drho
    system.work["power_pair_hits"] += hits
    residual = kinetic_power + dU_dt
    scale = abs(kinetic_power) + abs(dU_dt)
    return {
        "formulation": formulation,
        "kinetic_power_W": kinetic_power,
        "internal_energy_rate_W": dU_dt,
        "instantaneous_power_residual_W": residual,
        "scale_W": scale,
        "normalized_residual": abs(residual) / max(scale, 1.0e-30),
    }


def finite_difference_energy_gradient(
    system: SphSystem,
    formulation: str = "consistent",
    eps_m: float = 1.0e-6,
) -> dict[str, Any]:
    """Central-difference ∂U/∂x vs analytic -F for small fixtures."""
    forces = evaluate_pressure_forces(system, formulation)
    parts = system.particles
    n = len(parts)
    max_abs = 0.0
    max_scale = 0.0
    per_particle = []
    for i in range(n):
        analytic = [-forces[i][0], -forces[i][1], -forces[i][2]]
        fd = [0.0, 0.0, 0.0]
        for axis in range(3):
            plus = system.clone()
            plus.particles[i].pos_m[axis] += eps_m
            up = internal_energy_total(plus)
            minus = system.clone()
            minus.particles[i].pos_m[axis] -= eps_m
            um = internal_energy_total(minus)
            system.work["finite_difference_density_evals"] += 2
            fd[axis] = (up - um) / (2.0 * eps_m)
        diff = _sub(fd, analytic)
        err = _norm(diff)
        scale = max(_norm(analytic), _norm(fd), 1.0e-30)
        max_abs = max(max_abs, err)
        max_scale = max(max_scale, scale)
        per_particle.append({"id": parts[i].id, "analytic_grad_U": analytic, "fd_grad_U": fd, "abs_err": err})
    return {
        "formulation": formulation,
        "eps_m": eps_m,
        "max_abs_error": max_abs,
        "max_relative_error": max_abs / max(max_scale, 1.0e-30),
        "per_particle": per_particle,
    }


def step_velocity_verlet(system: SphSystem, dt_s: float, formulation: str = "consistent") -> SphSystem:
    if not math.isfinite(dt_s) or dt_s <= 0.0:
        raise SphRefusal("INVALID_INPUT", "dt_s must be finite and >0")
    validate_system(system)
    nxt = system.clone()
    nxt.work["steps"] += 1
    n = len(nxt.particles)
    # Force/acceleration at old positions (evaluate_pressure_forces refreshes density).
    forces0 = evaluate_pressure_forces(nxt, formulation)
    wall_forces0, _, _ = wall_forces_and_energy(nxt)
    g = nxt.gravity_m_s2
    acc0 = [
        [(forces0[i][0] + wall_forces0[i][0]) / nxt.particles[i].mass_kg + g[0],
         (forces0[i][1] + wall_forces0[i][1]) / nxt.particles[i].mass_kg + g[1],
         (forces0[i][2] + wall_forces0[i][2]) / nxt.particles[i].mass_kg + g[2]]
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
    forces1 = evaluate_pressure_forces(nxt, formulation)
    wall_forces1, _, _ = wall_forces_and_energy(nxt)
    acc1 = [
        [(forces1[i][0] + wall_forces1[i][0]) / nxt.particles[i].mass_kg + g[0],
         (forces1[i][1] + wall_forces1[i][1]) / nxt.particles[i].mass_kg + g[1],
         (forces1[i][2] + wall_forces1[i][2]) / nxt.particles[i].mass_kg + g[2]]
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
    # Validate finite state after step (refusals do not return partial state).
    for p in nxt.particles:
        if any(not math.isfinite(x) for x in p.pos_m + p.vel_m_s):
            raise SphRefusal("NONFINITE_STATE", f"step produced non-finite state for particle {p.id}")
    return nxt


def step_kick_drift(system: SphSystem, dt_s: float, formulation: str = "consistent") -> SphSystem:
    """Explicit symplectic Euler kick-drift (matches historical source order)."""
    if not math.isfinite(dt_s) or dt_s <= 0.0:
        raise SphRefusal("INVALID_INPUT", "dt_s must be finite and >0")
    validate_system(system)
    nxt = system.clone()
    nxt.work["steps"] += 1
    forces = evaluate_pressure_forces(nxt, formulation)
    wall_forces, _, _ = wall_forces_and_energy(nxt)
    g = nxt.gravity_m_s2
    for i, p in enumerate(nxt.particles):
        a = [(forces[i][0] + wall_forces[i][0]) / p.mass_kg + g[0],
             (forces[i][1] + wall_forces[i][1]) / p.mass_kg + g[1],
             (forces[i][2] + wall_forces[i][2]) / p.mass_kg + g[2]]
        p.vel_m_s = [p.vel_m_s[0] + a[0] * dt_s, p.vel_m_s[1] + a[1] * dt_s, p.vel_m_s[2] + a[2] * dt_s]
        p.pos_m = [p.pos_m[0] + p.vel_m_s[0] * dt_s, p.pos_m[1] + p.vel_m_s[1] * dt_s, p.pos_m[2] + p.vel_m_s[2] * dt_s]
        _wrap(p.pos_m, nxt.periodic_box_m)
    update_density_pressure(nxt)
    for p in nxt.particles:
        if any(not math.isfinite(x) for x in p.pos_m + p.vel_m_s):
            raise SphRefusal("NONFINITE_STATE", f"step produced non-finite state for particle {p.id}")
    return nxt


def run_steps(
    system: SphSystem,
    dt_s: float,
    steps: int,
    formulation: str = "consistent",
    integrator: str = "velocity_verlet",
) -> SphSystem:
    if steps < 0:
        raise SphRefusal("INVALID_INPUT", "steps must be >=0")
    if integrator == "velocity_verlet":
        step = step_velocity_verlet
    elif integrator == "kick_drift":
        step = step_kick_drift
    else:
        raise SphRefusal("INVALID_INTEGRATOR", f"unknown integrator: {integrator}")
    cur = system.clone()
    for _ in range(steps):
        cur = step(cur, dt_s, formulation)
    return cur


def cfl_limit(system: SphSystem, formulation: str = "consistent", viscosity_m2_s: float = 0.0) -> dict[str, Any]:
    """Local-support CFL/force/acceleration/viscosity limit from actual current state.

    Uses each particle's own H_i (never automatic max H) and takes the minimum
    per-particle limit. c_i = sqrt(dP/drho(rho_i)); v_i = |v_i|; a_i from actual
    force+gravity; viscous bound uses H_i^2/nu.
    """
    validate_system(system)
    acc, info = accelerations(system, formulation)
    parts = system.particles
    per_particle: list[dict[str, Any]] = []
    controlling = None
    best = math.inf
    for i, p in enumerate(parts):
        h = p.h_m
        c = system.eos.sound_speed(p.density_kg_m3)
        speed = _norm(p.vel_m_s)
        accel = _norm(acc[i])
        dt_ac = 0.4 * h / c if c > 0.0 else math.inf
        dt_adv = 0.4 * h / speed if speed > 1.0e-15 else math.inf
        dt_acc = math.sqrt(0.25 * h / accel) if accel > 1.0e-15 else math.inf
        dt_visc = 0.125 * h * h / viscosity_m2_s if viscosity_m2_s > 1.0e-15 else math.inf
        dt_i = min(dt_ac, dt_adv, dt_acc, dt_visc)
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
        }
        per_particle.append(rec)
        if dt_i < best:
            best = dt_i
            controlling = rec
    return {
        "formulation": formulation,
        "dt_limit_s": best,
        "controlling_particle": controlling,
        "h_min_m": min(p.h_m for p in parts),
        "h_max_m": max(p.h_m for p in parts),
        "per_particle": per_particle,
        "density_info": info.get("density", {}),
    }


def integrate_cfl(
    system: SphSystem,
    requested_dt_s: float,
    *,
    formulation: str = "consistent",
    integrator: str = "velocity_verlet",
    max_substeps: int = 1000,
    max_pair_work: int | None = None,
    viscosity_m2_s: float = 0.0,
) -> tuple[SphSystem, dict[str, Any]]:
    if not math.isfinite(requested_dt_s) or requested_dt_s <= 0.0:
        raise SphRefusal("INVALID_INPUT", "requested dt must be finite and >0")
    if max_substeps < 1:
        raise SphRefusal("INVALID_INPUT", "max_substeps must be >=1")
    cur = system.clone()
    remaining = float(requested_dt_s)
    substeps = 0
    dts: list[float] = []
    initial_pair_work = cur.work["density_pair_checks"] + cur.work["force_pair_checks"]
    while remaining > 1.0e-15:
        if substeps >= max_substeps:
            raise SphRefusal(
                "CFL_WORK_EXHAUSTED",
                f"max_substeps={max_substeps} exhausted with remaining={remaining:.9g}s",
                {"substeps": substeps, "remaining_s": remaining, "dts": dts},
            )
        if max_pair_work is not None:
            pair_work = cur.work["density_pair_checks"] + cur.work["force_pair_checks"]
            if pair_work - initial_pair_work >= max_pair_work:
                raise SphRefusal(
                    "CFL_WORK_EXHAUSTED",
                    f"pair work budget {max_pair_work} exhausted with remaining={remaining:.9g}s",
                    {"substeps": substeps, "remaining_s": remaining, "pair_work": pair_work - initial_pair_work},
                )
        limit = cfl_limit(cur, formulation, viscosity_m2_s)["dt_limit_s"]
        if not math.isfinite(limit) or limit <= 0.0:
            raise SphRefusal("INVALID_CFL_LIMIT", f"invalid CFL limit {limit!r}")
        dt = min(limit, remaining)
        if integrator == "velocity_verlet":
            cur = step_velocity_verlet(cur, dt, formulation)
        elif integrator == "kick_drift":
            cur = step_kick_drift(cur, dt, formulation)
        else:
            raise SphRefusal("INVALID_INTEGRATOR", f"unknown integrator: {integrator}")
        dts.append(dt)
        remaining -= dt
        substeps += 1
    return cur, {
        "requested_dt_s": requested_dt_s,
        "substeps": substeps,
        "dt_min_s": min(dts),
        "dt_max_s": max(dts),
        "remaining_s": max(0.0, remaining),
        "pair_work": (cur.work["density_pair_checks"] + cur.work["force_pair_checks"]) - initial_pair_work,
        "dts_s": dts,
    }


def make_lattice_particles(
    *,
    n_side: int,
    dx_m: float,
    rho0_kg_m3: float = 1000.0,
    origin_m: tuple[float, float, float] = (0.0, 0.0, 0.0),
    velocity_fn: Any = None,
) -> list[Particle]:
    """Simple cubic lattice; m=rho0*dx^3, radius=dx (H=2dx) as in pinned source."""
    mass = rho0_kg_m3 * dx_m ** 3
    out: list[Particle] = []
    pid = 0
    for iz in range(n_side):
        for iy in range(n_side):
            for ix in range(n_side):
                pos = [origin_m[0] + ix * dx_m, origin_m[1] + iy * dx_m, origin_m[2] + iz * dx_m]
                vel = velocity_fn(ix, iy, iz, pos) if velocity_fn else [0.0, 0.0, 0.0]
                out.append(Particle(pid, pos, list(vel), mass, dx_m))
                pid += 1
    return out


def make_two_particles(
    *,
    separation_m: float,
    m1: float = 0.008,
    m2: float = 0.008,
    r1: float = 0.02,
    r2: float = 0.02,
    pressure_override: tuple[float, float] | None = None,
    rho_override: tuple[float, float] | None = None,
    vel1: tuple[float, float, float] = (0.0, 0.0, 0.0),
    vel2: tuple[float, float, float] = (0.0, 0.0, 0.0),
) -> SphSystem:
    p1 = Particle(1, [0.0, 0.0, 0.0], list(vel1), m1, r1)
    p2 = Particle(2, [separation_m, 0.0, 0.0], list(vel2), m2, r2)
    return SphSystem([p1, p2])
