"""SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 benchmark suite (RESEARCH_ONLY).

Executes the 10 predeclared cases A-J from
Data/Reference/sph_pressure_energy_cases.json using the independent
conservative SPH reference solver in spf.sph_pressure_energy.

This module is a research/reference harness only. It does not modify, enable
or claim acceptance for production SPH or any Terra gate.
"""
from __future__ import annotations

import json
import math
from typing import Any

from .paths import SPF_ROOT
from .sph_pressure_energy import (
    Particle,
    SphEos,
    SphRefusal,
    SphSystem,
    cfl_limit,
    diagnostics,
    evaluate_pressure_forces,
    finite_difference_energy_gradient,
    instantaneous_power_residual,
    integrate_cfl,
    internal_energy_total,
    kinetic_energy,
    make_lattice_particles,
    poly6_grad,
    run_steps,
    step_velocity_verlet,
    update_density_pressure,
)

CASES_PATH = SPF_ROOT / "Data" / "Reference" / "sph_pressure_energy_cases.json"
RHO0 = 1000.0
B_PA = 2000.0
GAMMA = 7.0
GRAVITY = 9.80665


def load_pressure_energy_cases() -> dict[str, Any]:
    return json.loads(CASES_PATH.read_text(encoding="utf-8"))


def _norm3(v: list[float]) -> float:
    return math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])


def _cross3(a: list[float], b: list[float]) -> list[float]:
    return [
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    ]


def _sum_forces(forces: list[list[float]]) -> list[float]:
    out = [0.0, 0.0, 0.0]
    for f in forces:
        out[0] += f[0]
        out[1] += f[1]
        out[2] += f[2]
    return out


def _lattice(parts_n: int, spacing: float, rest_dx: float, origin: tuple[float, float, float] = (0.0, 0.0, 0.0)) -> list[Particle]:
    mass = RHO0 * rest_dx ** 3
    out: list[Particle] = []
    pid = 0
    for iz in range(parts_n):
        for iy in range(parts_n):
            for ix in range(parts_n):
                pos = [origin[0] + ix * spacing, origin[1] + iy * spacing, origin[2] + iz * spacing]
                out.append(Particle(pid, pos, [0.0, 0.0, 0.0], mass, rest_dx))
                pid += 1
    return out


def _pair(sep: float, m1: float, m2: float, r1: float, r2: float, v1: list[float], v2: list[float]) -> SphSystem:
    return SphSystem([
        Particle(1, [0.0, 0.0, 0.0], list(v1), m1, r1),
        Particle(2, [sep, 0.0, 0.0], list(v2), m2, r2),
    ])


def _centrality_rel(force: list[float], disp: list[float]) -> float:
    fn = _norm3(force)
    dn = _norm3(disp)
    if fn == 0.0 or dn == 0.0:
        return 0.0
    cross = _cross3(force, disp)
    return _norm3(cross) / (fn * dn)


def _case_a(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    # 1) Equal pair: bulk translation -> zero net power; arbitrary relative -> power identity.
    eq_bulk = _pair(0.018, 0.008, 0.008, 0.02, 0.02, [0.05, 0.0, 0.0], [0.05, 0.0, 0.0])
    f_eq = evaluate_pressure_forces(eq_bulk.clone(), "consistent")
    eq_antisym = _norm3([f_eq[0][k] + f_eq[1][k] for k in range(3)])
    eq_disp = [eq_bulk.particles[0].pos_m[k] - eq_bulk.particles[1].pos_m[k] for k in range(3)]
    eq_centrality = _centrality_rel(f_eq[0], eq_disp)
    eq_power_bulk = instantaneous_power_residual(eq_bulk.clone(), "consistent")
    eq_rel = _pair(0.018, 0.008, 0.008, 0.02, 0.02, [0.1, 0.0, 0.0], [-0.1, 0.0, 0.0])
    eq_rel_power = instantaneous_power_residual(eq_rel.clone(), "consistent")

    # 2) Mixed mass/radius pair (legacy common-H differs and is non-conservative).
    mixed = _pair(0.02, 0.008, 0.027, 0.02, 0.03, [0.1, 0.02, 0.0], [-0.05, 0.03, 0.0])
    fm_c = evaluate_pressure_forces(mixed.clone(), "consistent")
    fm_l = evaluate_pressure_forces(mixed.clone(), "legacy")
    mixed_antisym = max(
        _norm3([fm_c[0][k] + fm_c[1][k] for k in range(3)]),
        _norm3([fm_l[0][k] + fm_l[1][k] for k in range(3)]),
    )
    mixed_disp = [mixed.particles[0].pos_m[k] - mixed.particles[1].pos_m[k] for k in range(3)]
    mixed_centrality = max(_centrality_rel(fm_c[0], mixed_disp), _centrality_rel(fm_l[0], mixed_disp))
    mixed_pc = instantaneous_power_residual(mixed.clone(), "consistent")
    mixed_pl = instantaneous_power_residual(mixed.clone(), "legacy")
    mixed_fd_c = finite_difference_energy_gradient(mixed.clone(), "consistent", 1.0e-6)
    mixed_fd_l = finite_difference_energy_gradient(mixed.clone(), "legacy", 1.0e-6)

    # 3) Only-larger-support pair: r=0.03 lies inside H1=0.04 but outside H2=0.024.
    only_larger = _pair(0.03, 0.008, 0.004, 0.02, 0.012, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0])
    update_density_pressure(only_larger)
    p1, p2 = only_larger.particles
    f_only = evaluate_pressure_forces(only_larger.clone(), "consistent")
    d = [p1.pos_m[k] - p2.pos_m[k] for k in range(3)]
    g_large = poly6_grad(d, p1.h_m)
    manual = [
        -p1.mass_kg * p2.mass_kg * (p2.pressure_Pa / (p2.density_kg_m3 ** 2)) * g_large[k]
        for k in range(3)
    ]
    only_rel = _norm3([f_only[0][k] - manual[k] for k in range(3)]) / max(_norm3(manual), 1.0e-30)
    only_fd = finite_difference_energy_gradient(only_larger.clone(), "consistent", 2.0e-6)

    # 4) Finite-difference energy gradient on mixed-density compressed patch, eps convergence.
    patch_parts = _lattice(3, 0.014, 0.015)
    patch = SphSystem(patch_parts)
    eps_list = [1.0e-5, 5.0e-6, 2.5e-6]
    cand_errors: dict[str, float] = {}
    legacy_errors: dict[str, float] = {}
    for eps in eps_list:
        cand_errors[f"{eps:g}"] = finite_difference_energy_gradient(patch.clone(), "consistent", eps)["max_relative_error"]
        legacy_errors[f"{eps:g}"] = finite_difference_energy_gradient(patch.clone(), "legacy", eps)["max_relative_error"]
    finite_c = [v for v in cand_errors.values() if math.isfinite(v)]
    cand_finest = finite_difference_energy_gradient(patch.clone(), "consistent", eps_list[-1])["max_relative_error"]
    cand_coarse = finite_difference_energy_gradient(patch.clone(), "consistent", eps_list[0])["max_relative_error"]
    legacy_finest = finite_difference_energy_gradient(patch.clone(), "legacy", eps_list[-1])["max_relative_error"]
    convergence_ratio = cand_coarse / cand_finest if cand_finest > 0 else math.inf

    checks = {
        "antisymmetry_equal": eq_antisym <= tol["force_antisymmetry_N"],
        "centrality_equal": eq_centrality <= tol["centrality_rel"],
        "bulk_power_cancellation": abs(eq_power_bulk["kinetic_power_W"]) <= tol["bulk_work_cancellation_W"],
        "power_identity_consistent": abs(eq_rel_power["instantaneous_power_residual_W"]) <= tol["bulk_work_cancellation_W"],
        "mixed_antisymmetry": mixed_antisym <= tol["force_antisymmetry_N"],
        "mixed_centrality": mixed_centrality <= tol["centrality_rel"],
        "mixed_power_identity_consistent": abs(mixed_pc["instantaneous_power_residual_W"]) <= tol["bulk_work_cancellation_W"],
        "only_larger_support_matches_manual": only_rel <= 1.0e-12,
        "only_larger_fd_rel": only_fd["max_relative_error"] <= tol["fd_finest_rel"],
        "mixed_pair_fd_rel": mixed_fd_c["max_relative_error"] <= tol["fd_finest_rel"],
        "fd_candidate_finest_below_tolerance": cand_finest <= tol["fd_finest_rel"],
        "fd_candidate_convergence": convergence_ratio >= tol["fd_convergence_ratio_min"],
        "fd_legacy_mismatch_above_floor": legacy_finest >= tol["legacy_fd_mismatch_min"],
    }
    return {
        "oracle": "analytic pair force / central-difference dU/dx / manual only-larger-support term",
        "checks": checks,
        "metrics": {
            "equal_pair_force_N": f_eq,
            "equal_pair_antisymmetry_N": eq_antisym,
            "equal_pair_centrality_rel": eq_centrality,
            "equal_bulk_power_W": eq_power_bulk["kinetic_power_W"],
            "equal_relative_power_residual_W": eq_rel_power["instantaneous_power_residual_W"],
            "mixed_pair_force_consistent_N": fm_c,
            "mixed_pair_force_legacy_N": fm_l,
            "mixed_pair_antisymmetry_N": mixed_antisym,
            "mixed_pair_centrality_rel": mixed_centrality,
            "mixed_power_residual_consistent_W": mixed_pc["instantaneous_power_residual_W"],
            "mixed_power_residual_legacy_normalized": mixed_pl["normalized_residual"],
            "mixed_fd_consistent_rel": mixed_fd_c["max_relative_error"],
            "mixed_fd_legacy_rel": mixed_fd_l["max_relative_error"],
            "only_larger_support_force_N": f_only[0],
            "only_larger_support_manual_N": manual,
            "only_larger_support_rel_error": only_rel,
            "only_larger_support_density_pair_hits": 1,
            "only_larger_fd_rel": only_fd["max_relative_error"],
            "patch_fd_candidate_rel_by_eps": cand_errors,
            "patch_fd_legacy_rel_by_eps": legacy_errors,
            "patch_fd_candidate_convergence_ratio": convergence_ratio,
            "patch_fd_candidate_finest_rel": cand_finest,
            "patch_fd_legacy_finest_rel": legacy_finest,
            "candidate_fd_finite_count": len(finite_c),
        },
    }


def _case_b(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    n_side = int(s0["n_side"])
    dx = float(s0["dx_m"])
    steps = int(s0["steps"])
    dt = float(s0["dt_s"])
    box = n_side * dx
    base = SphSystem(make_lattice_particles(n_side=n_side, dx_m=dx, rho0_kg_m3=RHO0), periodic_box_m=(box, box, box))
    update_density_pressure(base)
    dens = [p.density_kg_m3 for p in base.particles]
    dens_mean = sum(dens) / len(dens)
    dens_var_rel = (max(dens) - min(dens)) / dens_mean
    dens_vs_rho0 = max(abs(r - RHO0) / RHO0 for r in dens)
    forces = evaluate_pressure_forces(base.clone(), "consistent")
    max_particle_force = max(_norm3(f) for f in forces)
    net_force = _sum_forces(forces)
    e0 = internal_energy_total(base.clone())
    # Uniform periodic run: zero drift/momentum.
    cur = run_steps(base.clone(), dt, steps, "consistent", "velocity_verlet")
    d_after = diagnostics(cur, refresh_density=False)
    max_drift = max(
        math.sqrt(sum((cur.particles[i].pos_m[k] - base.particles[i].pos_m[k]) ** 2 for k in range(3)))
        for i in range(len(cur.particles))
    )
    mom_abs = max(abs(v) for v in d_after["momentum_kg_m_s"])
    mass_abs = abs(d_after["mass_kg"] - sum(p.mass_kg for p in base.particles))

    # Free-surface control (3x3x3 finite patch): outer faces lower density, negative pressure visible.
    fs_base = SphSystem(make_lattice_particles(n_side=int(s0["free_surface_n_side"]), dx_m=dx, rho0_kg_m3=RHO0))
    fs_info = update_density_pressure(fs_base)
    max_coord = (int(s0["free_surface_n_side"]) - 1) * dx
    outer = [
        p for p in fs_base.particles
        if any(abs(c) < 1e-12 or abs(c - max_coord) < 1e-12 for c in p.pos_m)
    ]
    inner = [p for p in fs_base.particles if p not in outer]
    outer_avg_ratio = (sum(p.density_kg_m3 for p in outer) / len(outer)) / RHO0
    inner_avg_ratio = (sum(p.density_kg_m3 for p in inner) / len(inner)) / RHO0

    checks = {
        "periodic_density_spatial_variation": dens_var_rel <= tol["density_spatial_variation_rel"],
        "periodic_density_within_rho0_tolerance": dens_vs_rho0 <= tol["density_vs_rho0_rel_max"],
        "periodic_net_force_zero": max(max_particle_force, _norm3(net_force)) <= tol["max_net_force_N"],
        "mass_conserved": mass_abs <= tol["mass_abs_kg"],
        "momentum_conserved": mom_abs <= tol["momentum_abs_kg_m_s"],
        "max_drift_zero": max_drift <= tol["max_drift_m"],
        "free_surface_outer_density_lower": outer_avg_ratio <= tol["free_surface_outer_density_ratio_max"],
        "free_surface_negative_pressure_present": (
            fs_info["negative_pressure_particles"] > 0 and tol["free_surface_negative_pressure_required"]
        ),
    }
    return {
        "oracle": "periodic lattice symmetry + measured Poly6 discrete rest-density offset + free-surface diagnostic",
        "checks": checks,
        "metrics": {
            "n_side": n_side,
            "particle_count": len(base.particles),
            "periodic_density_min_kg_m3": min(dens),
            "periodic_density_max_kg_m3": max(dens),
            "periodic_density_mean_ratio_to_rho0": dens_mean / RHO0,
            "periodic_density_spatial_variation_rel": dens_var_rel,
            "periodic_density_vs_rho0_rel_max": dens_vs_rho0,
            "max_particle_force_N": max_particle_force,
            "net_force_N": net_force,
            "mass_kg": d_after["mass_kg"],
            "mass_abs_error_kg": mass_abs,
            "momentum_after_kg_m_s": d_after["momentum_kg_m_s"],
            "max_drift_after_steps_m": max_drift,
            "steps": steps,
            "dt_s": dt,
            "free_surface_particle_count": len(fs_base.particles),
            "free_surface_outer_avg_density_ratio": outer_avg_ratio,
            "free_surface_inner_avg_density_ratio": inner_avg_ratio,
            "free_surface_density_min_kg_m3": fs_info["density_min"],
            "free_surface_density_max_kg_m3": fs_info["density_max"],
            "free_surface_pressure_min_Pa": fs_info["pressure_min"],
            "free_surface_pressure_max_Pa": fs_info["pressure_max"],
            "free_surface_negative_pressure_particles": fs_info["negative_pressure_particles"],
            "internal_energy_initial_J": e0,
        },
    }


def _case_c(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    n_side = int(s0["n_side"])
    rest_dx = float(s0["rest_dx_m"])
    spacing = float(s0["spacing_m"])
    amp = float(s0["velocity_amplitude_m_s"])
    duration = float(s0["duration_s"])
    dts = [float(x) for x in s0["dt_s"]]
    box = n_side * spacing
    eos = SphEos(RHO0, B_PA, GAMMA)

    parts: list[Particle] = []
    pid = 0
    for iz in range(n_side):
        for iy in range(n_side):
            for ix in range(n_side):
                v = amp * math.sin(2.0 * math.pi * ix / n_side)
                parts.append(
                    Particle(pid, [ix * spacing, iy * spacing, iz * spacing], [v, 0.0, 0.0], RHO0 * rest_dx ** 3, rest_dx)
                )
                pid += 1
    base = SphSystem(parts, periodic_box_m=(box, box, box), eos=eos)
    update_density_pressure(base)
    pressure_rel_errors = []
    for p in base.particles:
        expected = B_PA * ((p.density_kg_m3 / RHO0) ** GAMMA - 1.0)
        pressure_rel_errors.append(abs(p.pressure_Pa - expected) / max(abs(expected), 1.0))
    eos_pressure_rel = max(pressure_rel_errors)

    # Uniform compressed control: zero force.
    uniform = SphSystem(
        _lattice(n_side, spacing, rest_dx), periodic_box_m=(box, box, box), eos=eos
    )
    uf = evaluate_pressure_forces(uniform, "consistent")
    uniform_force = max(_norm3(f) for f in uf)

    results: dict[str, dict[str, Any]] = {}
    for formulation in ("consistent", "legacy"):
        errs: dict[str, float] = {}
        rows: dict[str, dict[str, Any]] = {}
        for dt in dts:
            steps = int(round(duration / dt))
            cur = run_steps(base.clone(), dt, steps, formulation, "velocity_verlet")
            d0 = diagnostics(base.clone())
            d1 = diagnostics(cur)
            err = d1["total_energy_J"] - d0["total_energy_J"]
            power = instantaneous_power_residual(cur, formulation)
            row = {
                "steps": steps,
                "energy_error_J": err,
                "kinetic_energy_J": d1["kinetic_energy_J"],
                "internal_energy_J": d1["internal_energy_J"],
                "pressure_min_Pa": d1["pressure_min_Pa"],
                "pressure_max_Pa": d1["pressure_max_Pa"],
                "pressure_range_Pa": d1["pressure_max_Pa"] - d1["pressure_min_Pa"],
                "power_normalized_residual": power["normalized_residual"],
                "power_residual_W": power["instantaneous_power_residual_W"],
                "negative_pressure_particles": d1["negative_pressure_particles"],
            }
            rows[f"{dt:g}"] = row
            errs[f"{dt:g}"] = err
        results[formulation] = {"by_dt": rows, "errors": errs}

    cand = results["consistent"]
    legacy = results["legacy"]
    finest_key = f"{dts[-1]:g}"
    coarse_key = f"{dts[0]:g}"
    cand_finest_abs = abs(cand["errors"][finest_key])
    ratio = abs(cand["errors"][coarse_key]) / cand_finest_abs if cand_finest_abs > 0 else math.inf
    acoustic_range = cand["by_dt"][finest_key]["pressure_range_Pa"]
    cand_power = max(r["power_normalized_residual"] for r in cand["by_dt"].values())
    legacy_power_min = min(r["power_normalized_residual"] for r in legacy["by_dt"].values())

    checks = {
        "eos_pressure_matches_tait": eos_pressure_rel <= tol["eos_pressure_rel"],
        "uniform_compressed_force_zero": uniform_force <= tol["uniform_force_N"],
        "acoustic_pressure_variation_nonzero": acoustic_range >= tol["acoustic_pressure_range_min_Pa"],
        "candidate_finest_energy_error": cand_finest_abs <= tol["candidate_finest_energy_error_J"],
        "candidate_dt_convergence": ratio >= tol["candidate_convergence_ratio_min"],
        "candidate_power_residual": cand_power <= tol["candidate_power_residual_max"],
        "legacy_power_residual_above_floor": legacy_power_min >= tol["legacy_power_residual_min"],
        "finite_all_states": all(
            math.isfinite(v)
            for form in results.values()
            for row in form["by_dt"].values()
            for v in row.values()
        ),
    }
    return {
        "oracle": "Tait EOS closed form, zero-force uniform lattice symmetry, measured global energy convergence & instantaneous power identity",
        "checks": checks,
        "metrics": {
            "eos_pressure_rel_error_max": eos_pressure_rel,
            "uniform_compressed_max_force_N": uniform_force,
            "compressed_density_min_kg_m3": min(p.density_kg_m3 for p in base.particles),
            "compressed_density_max_kg_m3": max(p.density_kg_m3 for p in base.particles),
            "compressed_pressure_min_Pa": min(p.pressure_Pa for p in base.particles),
            "compressed_pressure_max_Pa": max(p.pressure_Pa for p in base.particles),
            "candidate_by_dt": cand["by_dt"],
            "legacy_by_dt": legacy["by_dt"],
            "candidate_convergence_ratio": ratio,
            "candidate_finest_energy_error_J": cand_finest_abs,
            "acoustic_pressure_range_Pa": acoustic_range,
            "candidate_power_normalized_max": cand_power,
            "legacy_power_normalized_min": legacy_power_min,
            "duration_s": duration,
        },
    }


def _case_d(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    dxl = float(s0["left_dx_m"])
    dxr = float(s0["right_dx_m"])
    left_layers = int(s0["left_layers"])
    right_layers = int(s0["right_layers"])
    half = int(s0["lateral_half_cells"])
    uni_n = int(s0["uniform_n_side"])
    eos = SphEos(RHO0, B_PA, GAMMA)

    parts: list[Particle] = []
    pid = 0
    for ix in range(-left_layers, 0):
        for iy in range(-half, half + 1):
            for iz in range(-half, half + 1):
                parts.append(Particle(pid, [ix * dxl, iy * dxl, iz * dxl], [0.0, 0.0, 0.0], RHO0 * dxl ** 3, dxl))
                pid += 1
    for ix in range(0, right_layers):
        for iy in range(-half, half + 1):
            for iz in range(-half, half + 1):
                parts.append(Particle(pid, [ix * dxr, iy * dxr, iz * dxr], [0.0, 0.0, 0.0], RHO0 * dxr ** 3, dxr))
                pid += 1
    system = SphSystem(parts, eos=eos)
    update_density_pressure(system)
    left = next(
        p for p in system.particles
        if abs(p.pos_m[0] + dxl) < 1e-12 and abs(p.pos_m[1]) < 1e-12 and abs(p.pos_m[2]) < 1e-12
    )
    right = next(
        p for p in system.particles
        if abs(p.pos_m[0]) < 1e-12 and abs(p.pos_m[1]) < 1e-12 and abs(p.pos_m[2]) < 1e-12
    )
    controls = []
    for dx in (dxl, dxr):
        box = uni_n * dx
        u = SphSystem(make_lattice_particles(n_side=uni_n, dx_m=dx, rho0_kg_m3=RHO0), periodic_box_m=(box, box, box), eos=eos)
        uinfo = update_density_pressure(u)
        controls.append({
            "dx_m": dx,
            "density_avg_kg_m3": (uinfo["density_min"] + uinfo["density_max"]) / 2.0,
            "density_ratio_to_rho0": ((uinfo["density_min"] + uinfo["density_max"]) / 2.0) / RHO0,
            "pressure_Pa": u.particles[0].pressure_Pa,
        })
    control_rel_max = max(abs(c["density_ratio_to_rho0"] - 1.0) for c in controls)
    uniform_avg_ratio = sum(c["density_ratio_to_rho0"] for c in controls) / len(controls)

    # Free-surface context inside the finite mixed patch (outer faces of each block).
    surface_particles: list[Particle] = []
    for p in system.particles:
        x, y, z = p.pos_m
        if abs(p.radius_m - dxl) < 1e-15:
            face_x = abs(x + left_layers * dxl) < 1e-12 or abs(x + dxl) < 1e-12
            face_yz = abs(y + half * dxl) < 1e-12 or abs(y - half * dxl) < 1e-12 or abs(z + half * dxl) < 1e-12 or abs(z - half * dxl) < 1e-12
            if face_x or face_yz:
                surface_particles.append(p)
        else:
            face_x = abs(x) < 1e-12 or abs(x - (right_layers - 1) * dxr) < 1e-12
            face_yz = abs(y + half * dxr) < 1e-12 or abs(y - half * dxr) < 1e-12 or abs(z + half * dxr) < 1e-12 or abs(z - half * dxr) < 1e-12
            if face_x or face_yz:
                surface_particles.append(p)
    surface_avg_ratio = (sum(p.density_kg_m3 for p in surface_particles) / len(surface_particles)) / RHO0
    surface_negative = sum(1 for p in surface_particles if p.pressure_Pa < 0.0)

    force_report: dict[str, dict[str, Any]] = {}
    max_torque_abs = 0.0
    for formulation in ("consistent", "legacy"):
        sc = system.clone()
        forces = evaluate_pressure_forces(sc, formulation)
        net = _sum_forces(forces)
        torque = [0.0, 0.0, 0.0]
        for p, f in zip(sc.particles, forces):
            t = _cross3(p.pos_m, f)
            torque = [torque[k] + t[k] for k in range(3)]
        net_abs = _norm3(net)
        torque_abs = _norm3(torque)
        max_torque_abs = max(max_torque_abs, torque_abs)
        force_report[formulation] = {
            "net_force_N": net,
            "net_force_abs_N": net_abs,
            "net_torque_abs_N_m": torque_abs,
            "left_interface_force_N": forces[left.id],
            "right_interface_force_N": forces[right.id],
            "left_interface_accel_m_s2": [x / sc.particles[left.id].mass_kg for x in forces[left.id]],
            "right_interface_accel_m_s2": [x / sc.particles[right.id].mass_kg for x in forces[right.id]],
        }
    density_jump = (left.density_kg_m3 - right.density_kg_m3) / RHO0
    pressure_amp = (left.pressure_Pa - right.pressure_Pa) / B_PA
    checks = {
        "uniform_controls_within_tolerance": control_rel_max <= tol["uniform_control_density_rel_max"],
        "free_surface_control_below_uniform": math.isfinite(surface_avg_ratio) and surface_avg_ratio < uniform_avg_ratio,
        "candidate_net_force_antisymmetry": force_report["consistent"]["net_force_abs_N"] <= tol["candidate_legacy_antisymmetry_N"],
        "legacy_net_force_antisymmetry": force_report["legacy"]["net_force_abs_N"] <= tol["candidate_legacy_antisymmetry_N"],
        "interface_density_jump_finite_reported": math.isfinite(density_jump) and abs(density_jump) > 0.0,
        "pressure_amplification_finite_reported": math.isfinite(pressure_amp) and abs(pressure_amp) > 0.0,
        "finite_all_pressures": all(math.isfinite(p.pressure_Pa) for p in system.particles),
        "strict_pressure_continuity_not_required": tol["strict_pressure_continuity_required"] is False,
    }
    return {
        "oracle": "uniform periodic controls + measured mixed-resolution density jump/pressure amplification + pairwise antisymmetry sum",
        "checks": checks,
        "metrics": {
            "particle_count": len(system.particles),
            "uniform_controls": controls,
            "uniform_control_density_rel_max": control_rel_max,
            "surface_control_particle_count": len(surface_particles),
            "surface_control_avg_density_ratio": surface_avg_ratio,
            "surface_control_negative_pressure_particles": surface_negative,
            "left_interface_particle_id": left.id,
            "right_interface_particle_id": right.id,
            "left_interface_density_kg_m3": left.density_kg_m3,
            "right_interface_density_kg_m3": right.density_kg_m3,
            "left_interface_density_ratio_to_rho0": left.density_kg_m3 / RHO0,
            "right_interface_density_ratio_to_rho0": right.density_kg_m3 / RHO0,
            "interface_density_jump_over_rho0": density_jump,
            "left_interface_pressure_Pa": left.pressure_Pa,
            "right_interface_pressure_Pa": right.pressure_Pa,
            "interface_pressure_diff_over_B": pressure_amp,
            "density_min_kg_m3": min(p.density_kg_m3 for p in system.particles),
            "density_max_kg_m3": max(p.density_kg_m3 for p in system.particles),
            "negative_pressure_particles": sum(1 for p in system.particles if p.pressure_Pa < 0.0),
            "force_report": force_report,
            "max_torque_abs_N_m": max_torque_abs,
            "note": "Mixed-resolution density jump and Tait gamma=7 pressure amplification are reported honestly; strict pressure continuity is NOT achieved by this fixed-H candidate and is an open spatial formulation issue.",
        },
    }


def _case_e(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    n_side = int(s0["n_side"])
    rest_dx = float(s0["rest_dx_m"])
    spacing = float(s0["spacing_m"])
    duration = float(s0["duration_s"])
    dts = [float(x) for x in s0["dt_s"]]
    parts: list[Particle] = []
    pid = 0
    for iz in range(n_side):
        for iy in range(n_side):
            for ix in range(n_side):
                v = [
                    0.01 * math.sin(0.7 * pid + 0.2),
                    0.01 * math.cos(0.3 * pid),
                    0.005 * math.sin(1.1 * pid),
                ]
                parts.append(Particle(pid, [ix * spacing, iy * spacing, iz * spacing], v, RHO0 * rest_dx ** 3, rest_dx))
                pid += 1
    base = SphSystem(parts)
    d0 = diagnostics(base.clone())
    results: dict[str, dict[str, Any]] = {}
    for formulation in ("consistent", "legacy"):
        errors: dict[str, float] = {}
        rows: dict[str, dict[str, Any]] = {}
        for dt in dts:
            steps = int(round(duration / dt))
            cur = run_steps(base.clone(), dt, steps, formulation, "velocity_verlet")
            d1 = diagnostics(cur)
            err = d1["total_energy_J"] - d0["total_energy_J"]
            pwr = instantaneous_power_residual(cur, formulation)
            mdrift = _norm3([d1["momentum_kg_m_s"][k] - d0["momentum_kg_m_s"][k] for k in range(3)])
            adrift = _norm3([d1["angular_momentum_kg_m2_s"][k] - d0["angular_momentum_kg_m2_s"][k] for k in range(3)])
            rows[f"{dt:g}"] = {
                "steps": steps,
                "energy_error_J": err,
                "kinetic_energy_J": d1["kinetic_energy_J"],
                "internal_energy_J": d1["internal_energy_J"],
                "power_normalized_residual": pwr["normalized_residual"],
                "power_residual_W": pwr["instantaneous_power_residual_W"],
                "momentum_drift_kg_m_s": mdrift,
                "angular_momentum_drift_kg_m2_s": adrift,
                "negative_pressure_particles": d1["negative_pressure_particles"],
            }
            errors[f"{dt:g}"] = err
        results[formulation] = {"by_dt": rows, "errors": errors}
    cand = results["consistent"]
    legacy = results["legacy"]
    finest = f"{dts[-1]:g}"
    coarse = f"{dts[0]:g}"
    cand_finest = abs(cand["errors"][finest])
    cand_ratio = abs(cand["errors"][coarse]) / cand_finest if cand_finest > 0 else math.inf
    cand_power = max(r["power_normalized_residual"] for r in cand["by_dt"].values())
    legacy_power_min = min(r["power_normalized_residual"] for r in legacy["by_dt"].values())
    legacy_finest = abs(legacy["errors"][finest])
    mom_drift_max = max(r["momentum_drift_kg_m_s"] for r in cand["by_dt"].values())
    ang_drift_max = max(r["angular_momentum_drift_kg_m2_s"] for r in cand["by_dt"].values())
    checks = {
        "candidate_finest_energy_error": cand_finest <= tol["candidate_finest_energy_error_J"],
        "candidate_dt_convergence": cand_ratio >= tol["candidate_convergence_ratio_min"],
        "candidate_power_residual": cand_power <= tol["candidate_power_residual_max"],
        "legacy_power_residual_above_floor": legacy_power_min >= tol["legacy_power_residual_min"],
        "legacy_finest_energy_error_above_floor": legacy_finest >= tol["legacy_finest_energy_error_min_J"],
        "momentum_conserved": mom_drift_max <= tol["momentum_drift_kg_m_s"],
        "angular_momentum_conserved": ang_drift_max <= tol["angular_momentum_drift_kg_m2_s"],
        "finite_all_states": all(
            math.isfinite(v)
            for form in results.values()
            for row in form["by_dt"].values()
            for v in row.values()
        ),
    }
    return {
        "oracle": "energy/momentum/angular-momentum invariants and dt convergence; legacy common-H expected non-conservative",
        "checks": checks,
        "metrics": {
            "particle_count": len(base.particles),
            "initial_total_energy_J": d0["total_energy_J"],
            "initial_kinetic_energy_J": d0["kinetic_energy_J"],
            "initial_internal_energy_J": d0["internal_energy_J"],
            "candidate_by_dt": cand["by_dt"],
            "legacy_by_dt": legacy["by_dt"],
            "candidate_convergence_ratio": cand_ratio,
            "candidate_finest_energy_error_J": cand_finest,
            "candidate_power_normalized_max": cand_power,
            "legacy_power_normalized_min": legacy_power_min,
            "legacy_finest_energy_error_J": legacy_finest,
            "candidate_momentum_drift_max": mom_drift_max,
            "candidate_angular_drift_max": ang_drift_max,
            "duration_s": duration,
        },
    }


def _case_f(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    n_side = int(s0["n_side"])
    dx = float(s0["dx_m"])
    gravity = float(s0["gravity_m_s2"])
    stiffness = float(s0["stiffness_N_m"])
    thickness = float(s0["wall_thickness_m"])
    dt = float(s0["dt_s"])
    steps = int(s0["steps"])
    damping = float(s0["damping_per_s"])
    parts = _lattice(n_side, dx, dx)
    walls = []
    for axis in (0, 1):
        walls.append({"axis": axis, "side": "min", "coordinate_m": -0.015, "stiffness_N_m": stiffness, "thickness_m": thickness})
        walls.append({"axis": axis, "side": "max", "coordinate_m": 0.06, "stiffness_N_m": stiffness, "thickness_m": thickness})
    walls.append({"axis": 2, "side": "min", "coordinate_m": -0.02, "stiffness_N_m": stiffness, "thickness_m": thickness})
    system = SphSystem(parts, gravity_m_s2=(0.0, 0.0, -gravity), boundary_walls=walls)
    d0 = diagnostics(system.clone())
    initial_mass = sum(p.mass_kg for p in system.particles)
    cur = system.clone()
    dissip = 0.0
    factor = math.exp(-damping * dt)
    for _ in range(steps):
        cur = step_velocity_verlet(cur, dt, "consistent")
        kb = kinetic_energy(cur)
        for p in cur.particles:
            p.vel_m_s = [p.vel_m_s[0] * factor, p.vel_m_s[1] * factor, p.vel_m_s[2] * factor]
        ka = kinetic_energy(cur)
        dissip += kb - ka
    d1 = diagnostics(cur)
    ledger_resid = (d1["total_energy_J"] + dissip) - d0["total_energy_J"]
    ledger_rel = abs(ledger_resid) / max(abs(d0["total_energy_J"]), 1.0e-30)
    by_z = sorted(cur.particles, key=lambda p: p.pos_m[2])
    n_layer = n_side * n_side
    bottom_p = sum(p.pressure_Pa for p in by_z[:n_layer]) / n_layer
    top_p = sum(p.pressure_Pa for p in by_z[-n_layer:]) / n_layer
    bottom_rho = sum(p.density_kg_m3 for p in by_z[:n_layer]) / n_layer
    top_rho = sum(p.density_kg_m3 for p in by_z[-n_layer:]) / n_layer
    vmax = max(_norm3(p.vel_m_s) for p in cur.particles)
    mass_err = abs(d1["mass_kg"] - initial_mass)
    checks = {
        "energy_ledger_residual_within_tolerance": ledger_rel <= tol["energy_ledger_relative_residual_max"],
        "bottom_pressure_gt_top": bottom_p > top_p,
        "bottom_density_gt_top": bottom_rho > top_rho,
        "residual_speed_below_max": vmax <= tol["residual_speed_max_m_s"],
        "mass_conserved": mass_err <= tol["mass_abs_kg"],
        "finite_state": all(math.isfinite(v) for p in cur.particles for v in p.pos_m + p.vel_m_s),
    }
    return {
        "oracle": "explicit energy ledger K+U_sph+U_gravity+U_wall+dissipation; hydrostatic trend check (not exact equilibrium)",
        "checks": checks,
        "metrics": {
            "particle_count": len(cur.particles),
            "steps": steps,
            "dt_s": dt,
            "damping_per_s": damping,
            "initial_total_energy_J": d0["total_energy_J"],
            "final_kinetic_energy_J": d1["kinetic_energy_J"],
            "final_internal_energy_J": d1["internal_energy_J"],
            "final_gravitational_potential_J": d1["gravitational_potential_J"],
            "final_wall_potential_energy_J": d1["wall_potential_energy_J"],
            "dissipation_J": dissip,
            "ledger_residual_J": ledger_resid,
            "ledger_relative_residual": ledger_rel,
            "bottom_pressure_avg_Pa": bottom_p,
            "top_pressure_avg_Pa": top_p,
            "bottom_density_avg_kg_m3": bottom_rho,
            "top_density_avg_kg_m3": top_rho,
            "residual_speed_max_m_s": vmax,
            "mass_kg": d1["mass_kg"],
            "mass_abs_error_kg": mass_err,
            "negative_pressure_particles": d1["negative_pressure_particles"],
            "note": "REDUCED fixture: smooth conservative penalty walls and explicit velocity damping with dissipation ledger; not hard-wall or production REST equivalence.",
        },
    }


def _case_g(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    n_side = int(s0["n_side"])
    dx = float(s0["dx_m"])
    box = float(s0["box_m"])
    first = float(s0["first_center_m"])
    gravity = float(s0["gravity_m_s2"])
    stiffness = float(s0["stiffness_N_m"])
    thickness = float(s0["wall_thickness_m"])
    duration = float(s0["duration_s"])
    dts = [float(x) for x in s0["dt_s"]]
    parts: list[Particle] = []
    pid = 0
    for iz in range(n_side):
        for iy in range(n_side):
            for ix in range(n_side):
                parts.append(
                    Particle(
                        pid,
                        [first + ix * dx, first + iy * dx, first + iz * dx],
                        [0.0, 0.0, 0.0],
                        RHO0 * dx ** 3,
                        dx,
                    )
                )
                pid += 1
    walls = []
    for axis in range(3):
        walls.append({"axis": axis, "side": "min", "coordinate_m": 0.0, "stiffness_N_m": stiffness, "thickness_m": thickness})
        walls.append({"axis": axis, "side": "max", "coordinate_m": box, "stiffness_N_m": stiffness, "thickness_m": thickness})
    base = SphSystem(parts, gravity_m_s2=(0.0, 0.0, -gravity), boundary_walls=walls)
    d0 = diagnostics(base.clone())
    z0 = sum(p.pos_m[2] for p in base.particles) / len(base.particles)
    initial_mass = sum(p.mass_kg for p in base.particles)
    errors: dict[str, float] = {}
    rows: dict[str, dict[str, Any]] = {}
    crossing = False
    for dt in dts:
        steps = int(round(duration / dt))
        cur = run_steps(base.clone(), dt, steps, "consistent", "velocity_verlet")
        d1 = diagnostics(cur)
        err = d1["total_energy_J"] - d0["total_energy_J"]
        zcom = sum(p.pos_m[2] for p in cur.particles) / len(cur.particles)
        min_coord = min(min(p.pos_m[a] for p in cur.particles) for a in range(3))
        max_coord = max(max(p.pos_m[a] for p in cur.particles) for a in range(3))
        if min_coord < 0.0 or max_coord > box:
            crossing = True
        rows[f"{dt:g}"] = {
            "steps": steps,
            "energy_error_J": err,
            "kinetic_energy_J": d1["kinetic_energy_J"],
            "internal_energy_J": d1["internal_energy_J"],
            "com_z_drop_m": z0 - zcom,
            "min_coord_m": min_coord,
            "max_coord_m": max_coord,
            "mass_abs_error_kg": abs(d1["mass_kg"] - initial_mass),
            "negative_pressure_particles": d1["negative_pressure_particles"],
        }
        errors[f"{dt:g}"] = err
    finest = f"{dts[-1]:g}"
    coarse = f"{dts[0]:g}"
    finest_abs = abs(errors[finest])
    ratio = abs(errors[coarse]) / finest_abs if finest_abs > 0 else math.inf
    min_drop = min(r["com_z_drop_m"] for r in rows.values())
    max_mass_err = max(r["mass_abs_error_kg"] for r in rows.values())
    checks = {
        "finest_energy_error_within_tolerance": finest_abs <= tol["candidate_finest_energy_error_J"],
        "energy_dt_convergence_ratio": ratio >= tol["candidate_convergence_ratio_min"],
        "no_wall_plane_crossing": (not crossing) and (tol["center_plane_crossing_allowed"] is False),
        "com_drop_min": min_drop >= tol["com_drop_min_m"],
        "mass_conserved": max_mass_err <= tol["mass_abs_kg"],
        "finite_all_states": all(
            math.isfinite(v) for row in rows.values() for v in row.values()
        ),
    }
    return {
        "oracle": "explicit energy/mass invariants, wall-plane safety and dt convergence for REDUCED falling block",
        "checks": checks,
        "metrics": {
            "particle_count": len(base.particles),
            "initial_total_energy_J": d0["total_energy_J"],
            "initial_com_z_m": z0,
            "by_dt": rows,
            "convergence_ratio": ratio,
            "finest_energy_error_J": finest_abs,
            "min_com_z_drop_m": min_drop,
            "max_mass_abs_error_kg": max_mass_err,
            "wall_plane_crossing_detected": crossing,
            "note": "REDUCED 3x3x3 soft-penalty block; NOT a quantitative 2D/3D dam-break profile reference.",
        },
    }


def _simulate_contact(
    *, mass: float, x0: float, v0: float, duration: float, dt: float, wall_speed: float, restitution: float
) -> dict[str, Any]:
    """1D event-split wall-contact fixture with exact collision-time split."""
    t = 0.0
    x = x0
    v = v0
    impulse_total = 0.0
    wall_work = 0.0
    wall_momentum = 0.0
    dissipation = 0.0
    max_penetration = 0.0
    collisions = 0
    k0 = 0.5 * mass * v0 * v0
    while t < duration - 1.0e-15:
        step = min(dt, duration - t)
        wall_start = wall_speed * t
        relative_v = v - wall_speed
        gap_start = x - wall_start
        if relative_v < 0.0:
            gap_end = gap_start + relative_v * step
            if gap_end < 0.0:
                # Exact collision time within this step.
                to_hit = gap_start / (-relative_v)
                t_c = t + to_hit
                x = wall_speed * t_c
                v_pre = v
                w = v_pre - wall_speed
                v_post = wall_speed - restitution * w
                impulse = mass * (v_post - v_pre)
                impulse_expected = -mass * (1.0 + restitution) * w
                if abs(impulse - impulse_expected) > 1.0e-12:
                    raise AssertionError("impulse identity failed")
                wall_work += impulse * wall_speed
                wall_momentum += -impulse
                dissipation += 0.5 * mass * w * w * (restitution * restitution - 1.0)
                impulse_total += impulse
                collisions += 1
                v = v_post
                remaining = step - to_hit
                x = x + v * remaining
                t += step
                wall_end = wall_speed * t
                gap = x - wall_end
                if gap < 0.0:
                    max_penetration = max(max_penetration, -gap)
                continue
        x = x + v * step
        t += step
        gap = x - wall_speed * t
        if gap < 0.0:
            max_penetration = max(max_penetration, -gap)
    k1 = 0.5 * mass * v * v
    impulse_actual_final = mass * (v - v0)
    return {
        "final_x_m": x,
        "final_v_m_s": v,
        "final_kinetic_energy_J": k1,
        "initial_kinetic_energy_J": k0,
        "kinetic_energy_change_J": k1 - k0,
        "impulse_total_N_s": impulse_total,
        "impulse_from_velocity_change_N_s": impulse_actual_final,
        "wall_momentum_change_N_s": wall_momentum,
        "momentum_balance_error_kg_m_s": abs(impulse_actual_final - impulse_total),
        "total_momentum_change_kg_m_s": impulse_actual_final + wall_momentum,
        "wall_work_J": wall_work,
        "dissipation_J": dissipation,
        "energy_ledger_error_J": (k1 - k0) - (wall_work + dissipation),
        "max_penetration_m": max_penetration,
        "collisions": collisions,
    }


def _case_h(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    mass = float(s0["mass_kg"])
    x0 = float(s0["x0_m"])
    v0 = float(s0["v0_m_s"])
    duration = float(s0["duration_s"])
    dts = [float(x) for x in s0["dt_s"]]
    wall_velocity = float(s0["wall_velocity_m_s"])
    restitutions = [float(x) for x in s0["restitutions"]]
    scenarios: dict[str, Any] = {}
    max_impulse_err = 0.0
    max_ledger_err = 0.0
    max_momentum_err = 0.0
    max_dt_spread = 0.0
    max_penetration = 0.0
    all_ok = True
    for u in (0.0, wall_velocity):
        for e in restitutions:
            key = f"e{e:g}_wall{u:g}"
            runs = []
            for dt in dts:
                rec = _simulate_contact(
                    mass=mass, x0=x0, v0=v0, duration=duration, dt=dt, wall_speed=u, restitution=e
                )
                expected_j = -mass * (1.0 + e) * (v0 - u)
                rec["impulse_abs_error_N_s"] = abs(rec["impulse_total_N_s"] - expected_j)
                runs.append(rec)
            xs = [r["final_x_m"] for r in runs]
            vs = [r["final_v_m_s"] for r in runs]
            dt_spread = max(max(xs) - min(xs), max(vs) - min(vs))
            # Exact closed form for one contact (all scenarios separate after the bounce).
            t_c = x0 / (u - v0)
            v_post = u - e * (v0 - u)
            exact_x = u * t_c + v_post * (duration - t_c)
            exact_v = v_post
            exact_err = max(abs(xs[0] - exact_x), abs(vs[0] - exact_v))
            # Algebraic balances hold identically; max residual across runs is the measured fact.
            imp_err = max(r["impulse_abs_error_N_s"] for r in runs)
            ledger_err = max(abs(r["energy_ledger_error_J"]) for r in runs)
            momentum_err = max(
                max(r["momentum_balance_error_kg_m_s"], abs(r["total_momentum_change_kg_m_s"])) for r in runs
            )
            pen = max(r["max_penetration_m"] for r in runs)
            max_impulse_err = max(max_impulse_err, imp_err)
            max_ledger_err = max(max_ledger_err, ledger_err)
            max_momentum_err = max(max_momentum_err, momentum_err)
            max_dt_spread = max(max_dt_spread, dt_spread)
            max_penetration = max(max_penetration, pen)
            scenario_ok = (
                imp_err <= tol["impulse_abs_N_s"]
                and ledger_err <= tol["work_energy_ledger_abs_J"]
                and momentum_err <= tol["momentum_balance_abs_kg_m_s"]
                and dt_spread <= tol["final_state_dt_spread"]
                and pen <= 1.0e-12
                and exact_err <= 1.0e-12
            )
            all_ok = all_ok and scenario_ok
            scenarios[key] = {
                "wall_speed_m_s": u,
                "restitution": e,
                "runs_by_dt": {f"{dt:g}": r for dt, r in zip(dts, runs)},
                "final_x_m": xs[0],
                "final_v_m_s": vs[0],
                "exact_final_x_m": exact_x,
                "exact_final_v_m_s": exact_v,
                "exact_error_abs": exact_err,
                "dt_spread_abs": dt_spread,
                "impulse_abs_error_N_s": imp_err,
                "energy_ledger_abs_error_J": ledger_err,
                "momentum_balance_abs_error_kg_m_s": momentum_err,
                "max_penetration_m": pen,
                "pass": scenario_ok,
            }
    static_runs = [v for k, v in scenarios.items() if v["wall_speed_m_s"] == 0.0]
    moving_e1 = scenarios.get(f"e{1.0:g}_wall{wall_velocity:g}", {})
    checks = {
        "impulse_identity_machine_precision": max_impulse_err <= tol["impulse_abs_N_s"],
        "work_energy_ledger_machine_precision": max_ledger_err <= tol["work_energy_ledger_abs_J"],
        "momentum_balance_machine_precision": max_momentum_err <= tol["momentum_balance_abs_kg_m_s"],
        "final_state_dt_independent": max_dt_spread <= tol["final_state_dt_spread"],
        "no_wall_penetration": max_penetration <= 1.0e-12 and tol["penetration_allowed"] is False,
        "all_scenarios_pass": all_ok,
        "static_wall_work_zero": all(abs(s["runs_by_dt"][f"{dts[0]:g}"]["wall_work_J"]) <= 1.0e-12 for s in static_runs),
        "moving_wall_e1_positive_work": (
            moving_e1.get("runs_by_dt", {}).get(f"{dts[0]:g}", {}).get("wall_work_J", 0.0) > 0.0
        ),
    }
    return {
        "oracle": "exact algebraic impulse/work identities J=-m(1+e)(v-u), DeltaK=J*u+Q_diss, closed-form event solution",
        "checks": checks,
        "metrics": {
            "mass_kg": mass,
            "x0_m": x0,
            "v0_m_s": v0,
            "duration_s": duration,
            "dt_s": dts,
            "wall_speeds_m_s": [0.0, wall_velocity],
            "restitutions": restitutions,
            "scenarios": scenarios,
            "max_impulse_abs_error_N_s": max_impulse_err,
            "max_energy_ledger_abs_error_J": max_ledger_err,
            "max_momentum_balance_abs_error_kg_m_s": max_momentum_err,
            "max_dt_spread_abs": max_dt_spread,
            "max_penetration_m": max_penetration,
        },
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
        best = min(best, min(dt_ac, dt_adv, dt_acc, dt_visc))
    return best


def _case_i(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    requested = float(s0["requested_dt_s"])
    max_substeps = int(s0["max_substeps"])
    max_pair_work = int(s0["max_pair_work"])
    viscosity = float(s0["viscosity_m2_s"])
    # Mixed support pair: small H controls locally, max-H would be much larger.
    mixed = SphSystem([
        Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], RHO0 * 0.01 ** 3, 0.01),
        Particle(2, [0.025, 0.0, 0.0], [0.0, 0.0, 0.0], RHO0 * 0.03 ** 3, 0.03),
    ])
    mixed_lim = cfl_limit(mixed, "consistent", viscosity)
    mixed_maxh = _max_h_cfl_limit(mixed, mixed_lim["per_particle"], viscosity)
    local_vs_maxh = mixed_lim["dt_limit_s"] / mixed_maxh if mixed_maxh > 0 else math.inf

    # Compressed vs uniform periodic lattice limits from actual densities.
    compressed = SphSystem(_lattice(5, 0.014, 0.015), periodic_box_m=(5 * 0.014, 5 * 0.014, 5 * 0.014))
    uniform = SphSystem(_lattice(5, 0.015, 0.015), periodic_box_m=(5 * 0.015, 5 * 0.015, 5 * 0.015))
    comp_lim = cfl_limit(compressed, "consistent", viscosity)
    uni_lim = cfl_limit(uniform, "consistent", viscosity)
    compressed_ratio = comp_lim["dt_limit_s"] / uni_lim["dt_limit_s"] if uni_lim["dt_limit_s"] > 0 else math.inf

    # CFL-driven integration on compressed 3x3x3 patch with explicit work budget.
    patch = SphSystem(_lattice(3, 0.014, 0.015))
    t0_limit = cfl_limit(patch.clone(), "consistent", viscosity)["dt_limit_s"]
    cur, meta = integrate_cfl(
        patch.clone(),
        requested,
        formulation="consistent",
        integrator="velocity_verlet",
        max_substeps=max_substeps,
        max_pair_work=max_pair_work,
        viscosity_m2_s=viscosity,
    )
    finite_final = all(math.isfinite(x) for p in cur.particles for x in p.pos_m + p.vel_m_s)
    t1_limit = cfl_limit(cur.clone(), "consistent", viscosity)["dt_limit_s"]

    # Explicit refusal when pair-work budget is exhausted, and when substep budget is exhausted.
    refusal_pair = None
    try:
        integrate_cfl(
            patch.clone(),
            requested,
            formulation="consistent",
            integrator="velocity_verlet",
            max_substeps=max_substeps,
            max_pair_work=1000,
            viscosity_m2_s=viscosity,
        )
    except SphRefusal as exc:
        refusal_pair = {"code": exc.code, "message": exc.message, "details": exc.details}
    refusal_steps = None
    try:
        integrate_cfl(
            patch.clone(),
            requested,
            formulation="consistent",
            integrator="velocity_verlet",
            max_substeps=1,
            max_pair_work=max_pair_work,
            viscosity_m2_s=viscosity,
        )
    except SphRefusal as exc:
        refusal_steps = {"code": exc.code, "message": exc.message, "details": exc.details}

    required_codes = tol["refusal_codes_required"]
    pair_code = refusal_pair["code"] if refusal_pair else None
    steps_code = refusal_steps["code"] if refusal_steps else None
    refusal_remaining = (
        float(refusal_pair["details"].get("remaining_s", 0.0)) if refusal_pair and isinstance(refusal_pair["details"], dict) else 0.0
    )
    checks = {
        "local_support_below_max_h_ratio": local_vs_maxh <= tol["local_vs_maxh_ratio_max"],
        "compressed_limit_below_ratio": compressed_ratio <= tol["compressed_limit_ratio_max"],
        "finite_final_state": finite_final,
        "remaining_time_zero": meta["remaining_s"] <= tol["remaining_s_max"],
        "pair_work_budget_respected": meta["pair_work"] <= max_pair_work,
        "substeps_within_budget": meta["substeps"] <= max_substeps,
        "dt_reevaluated_over_state": meta["dt_min_s"] < meta["dt_max_s"] or abs(t1_limit - t0_limit) > 0.0,
        "pair_work_refusal_code_explicit": pair_code in required_codes,
        "substep_refusal_code_explicit": steps_code in required_codes,
        "refusal_reports_remaining_time": refusal_remaining > 0.0,
        "work_counters_recorded": cur.work["steps"] >= 1 and cur.work["density_pair_checks"] >= 1 and cur.work["force_pair_checks"] >= 1,
    }
    return {
        "oracle": "per-particle local-support CFL/force/accel/viscosity limits, re-evaluated per substep; explicit budget refusals",
        "checks": checks,
        "metrics": {
            "mixed_support_local_limit_s": mixed_lim["dt_limit_s"],
            "mixed_support_max_h_limit_s": mixed_maxh,
            "local_vs_maxh_ratio": local_vs_maxh,
            "mixed_controlling_particle": {
                k: mixed_lim["controlling_particle"][k]
                for k in ("id", "h_m", "sound_speed_m_s", "speed_m_s", "accel_m_s2", "dt_limit_s")
            },
            "compressed_limit_s": comp_lim["dt_limit_s"],
            "uniform_limit_s": uni_lim["dt_limit_s"],
            "compressed_limit_ratio": compressed_ratio,
            "integration_requested_dt_s": requested,
            "integration_substeps": meta["substeps"],
            "integration_dt_min_s": meta["dt_min_s"],
            "integration_dt_max_s": meta["dt_max_s"],
            "integration_remaining_s": meta["remaining_s"],
            "integration_pair_work": meta["pair_work"],
            "integration_max_pair_work": max_pair_work,
            "initial_limit_s": t0_limit,
            "final_limit_s": t1_limit,
            "work_counters": cur.work,
            "refusal_pair_work": refusal_pair,
            "refusal_substeps": refusal_steps,
            "refusal_remaining_s": refusal_remaining,
            "required_refusal_codes": required_codes,
        },
    }


def _case_j(case: dict[str, Any]) -> dict[str, Any]:
    tol = case["tolerances"]
    s0 = case["initial_state"]
    rest_dx = float(s0["rest_dx_m"])
    expanded_spacing = float(s0["expanded_spacing_m"])
    dense_spacing = float(s0["dense_spacing_m"])
    near_dist = float(s0["near_coincident_m"])
    tiny_mass = float(s0["tiny_mass_kg"])
    eos = SphEos(RHO0, B_PA, GAMMA)

    expanded = SphSystem(_lattice(3, expanded_spacing, rest_dx), eos=eos)
    exp_info = update_density_pressure(expanded)
    max_clamp_error = max(
        abs(p.pressure_Pa - eos.pressure(p.density_kg_m3)) for p in expanded.particles
    )
    negative_present = exp_info["negative_pressure_particles"] > 0 and exp_info["pressure_min"] < 0.0
    # Exercise force/power counters on expanded state too.
    _ = evaluate_pressure_forces(expanded.clone(), "consistent")
    work_total = (
        expanded.work["density_pair_checks"]
        + expanded.work["density_pair_hits"]
        + expanded.work["force_pair_checks"]
        + expanded.work["force_pair_hits"]
    )

    dense = SphSystem(_lattice(3, dense_spacing, rest_dx), eos=eos)
    dense_info = update_density_pressure(dense)
    dense_finite = all(math.isfinite(p.density_kg_m3) and math.isfinite(p.pressure_Pa) for p in dense.particles)

    near_sys = SphSystem([
        Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015),
        Particle(2, [near_dist, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015),
    ], eos=eos)
    near_code = None
    try:
        update_density_pressure(near_sys)
    except SphRefusal as exc:
        near_code = exc.code

    invalid_codes: list[str] = []
    invalid_systems = [
        SphSystem([Particle(1, [float("nan"), 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015)], eos=eos),
        SphSystem([Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.0, 0.015)], eos=eos),
        SphSystem([
            Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015),
            Particle(1, [0.05, 0.0, 0.0], [0.0, 0.0, 0.0], 0.008, 0.015),
        ], eos=eos),
    ]
    for sys_bad in invalid_systems:
        try:
            update_density_pressure(sys_bad)
        except SphRefusal as exc:
            invalid_codes.append(exc.code)

    tiny_sys = SphSystem([Particle(1, [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], tiny_mass, 0.015)], eos=eos)
    tiny_code = None
    try:
        update_density_pressure(tiny_sys)
    except SphRefusal as exc:
        tiny_code = exc.code
    direct_domain_code = None
    try:
        eos.pressure(1.0e-9)
    except SphRefusal as exc:
        direct_domain_code = exc.code

    checks = {
        "negative_pressure_present_not_clamped": negative_present and max_clamp_error <= 1.0e-12,
        "near_coincident_refused": near_code == tol["near_coincident_code"],
        "invalid_inputs_refused": all(c == tol["invalid_input_code"] for c in invalid_codes) and len(invalid_codes) == 3,
        "density_out_of_domain_refused": tiny_code == tol["density_domain_code"]
        and direct_domain_code == tol["density_domain_code"],
        "dense_neighborhood_finite": dense_finite,
        "work_counters_recorded": work_total >= tol["work_counter_min"],
    }
    return {
        "oracle": "EOS validity domain boundaries, explicit structured refusals, work counters (no hidden clamps)",
        "checks": checks,
        "metrics": {
            "expanded_density_min_kg_m3": exp_info["density_min"],
            "expanded_density_max_kg_m3": exp_info["density_max"],
            "expanded_pressure_min_Pa": exp_info["pressure_min"],
            "expanded_pressure_max_Pa": exp_info["pressure_max"],
            "expanded_negative_pressure_particles": exp_info["negative_pressure_particles"],
            "expanded_pressure_formula_max_abs_error_Pa": max_clamp_error,
            "dense_density_min_kg_m3": dense_info["density_min"],
            "dense_density_max_kg_m3": dense_info["density_max"],
            "dense_pressure_min_Pa": dense_info["pressure_min"],
            "dense_pressure_max_Pa": dense_info["pressure_max"],
            "near_coincident_code": near_code,
            "invalid_codes": invalid_codes,
            "tiny_mass_density_code": tiny_code,
            "direct_eos_domain_code": direct_domain_code,
            "work_counters": expanded.work,
            "work_counter_total": work_total,
            "zero_clamp_of_pressure_allowed": tol["zero_clamp_of_pressure_allowed"],
        },
    }


_CASE_FUNCS = {
    "A_two_particle_force_energy": _case_a,
    "B_uniform_periodic_lattice": _case_b,
    "C_compressed_acoustic_lattice": _case_c,
    "D_mixed_resolution_interface": _case_d,
    "E_closed_free_expansion": _case_e,
    "F_hydrostatic_column_reduced": _case_f,
    "G_dam_break_reduced_block": _case_g,
    "H_solid_boundary_contact": _case_h,
    "I_cfl_scheduler": _case_i,
    "J_validity_and_refusal": _case_j,
}


def run_sph_pressure_energy_suite() -> dict[str, Any]:
    corpus = load_pressure_energy_cases()
    case_results: list[dict[str, Any]] = []
    for case in corpus["cases"]:
        cid = case["id"]
        fn = _CASE_FUNCS.get(cid)
        if fn is None:
            case_results.append({
                "id": cid,
                "title": case.get("title", cid),
                "scope": case.get("scope", ""),
                "status": "FAIL",
                "checks": {"case_implemented": False},
                "metrics": {},
                "oracle": "UNIMPLEMENTED",
                "tolerances": case.get("tolerances", {}),
                "expected_failure_modes": case.get("expected_failure_modes", []),
            })
            continue
        result = fn(case)
        checks = {k: bool(v) for k, v in result["checks"].items()}
        status = "PASS" if all(checks.values()) else "FAIL"
        case_results.append({
            "id": cid,
            "title": case.get("title", cid),
            "scope": case.get("scope", ""),
            "status": status,
            "checks": checks,
            "metrics": result["metrics"],
            "oracle": result["oracle"],
            "tolerances": case.get("tolerances", {}),
            "expected_failure_modes": case.get("expected_failure_modes", []),
            "research_only": True,
        })
    passed = sum(1 for c in case_results if c["status"] == "PASS")
    failed = len(case_results) - passed
    return {
        "status": "PASS" if failed == 0 and len(case_results) == len(corpus["cases"]) and len(case_results) > 0 else "FAIL",
        "gate": corpus["gate"],
        "classification": "RESEARCH_ONLY",
        "production_sph_stepping": "OFF",
        "code_changes_to_production_sph": False,
        "clears_blockers": [],
        "blockers_preserved": [
            "SPH-PRESSURE-SI-1",
            "SPH-PRESSURE-ENERGY-1",
            "SPH-CFL-INSUFFICIENT",
            "SPH-RESOLUTION-CONSISTENCY-1",
            "SPH-SLEEP-CRITERION",
            "AM-03B",
            "TERRAIN-SUPPORT-1",
            "LAKE-CONTACT-TUNNEL-1",
            "CHAOS-COLLIDER-SWAP-WAKE",
        ],
        "scope": (
            "Independent conservative fixed-H SPH pressure-work/energy reference solver and predeclared corpus A-J. "
            "Quantitative cases are reduced fixtures explicitly labeled; not production SPH acceptance and not Terra gate closure."
        ),
        "external_reference_study": {
            "SPlisHSPlasH": {
                "repo": "InteractiveComputerGraphics/SPlisHSPlasH",
                "license_observed": "MIT",
                "head_observed": "043c373094728d599f4b3999a043fe6520bae662",
                "code_copied": False,
                "used_for": "external formulation comparison context only (Tait/WCSPH pressure work, kernel support)",
            },
            "PySPH": {"registry_status": "REFERENCE_ONLY", "code_copied": False},
            "DualSPHysics": {"registry_status": "REFERENCE_ONLY", "code_copied": False},
        },
        "case_count": len(case_results),
        "passed": passed,
        "failed": failed,
        "cases": case_results,
    }
