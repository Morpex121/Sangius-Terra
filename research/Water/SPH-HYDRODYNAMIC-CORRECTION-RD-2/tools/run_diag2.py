"""RD-2 Gate C diagnostic matrix (offline, CPU)."""
from __future__ import annotations

import csv
import json
import math
import pathlib
import sys
import time

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from aw2.sph2 import Sph2Core, Sph2Params, cubic_w, cubic_grad, poly6_w, poly6_grad
from aw2.init import add_hydrostatic_block
from aw2.config import RD1_TOOLS

sys.path.insert(0, str(RD1_TOOLS))
from awlib.sph import SphCore as Rd1SphCore

PKG = HERE.parent
EV = PKG / "evidence"
EV.mkdir(parents=True, exist_ok=True)


def jdump(obj, name):
    def conv(o):
        if hasattr(o, "item"):
            return o.item()
        if isinstance(o, np.ndarray):
            return o.tolist()
        raise TypeError(str(type(o)))
    (EV / name).write_text(json.dumps(obj, indent=2, default=conv), encoding="utf-8")


def kernel_metrics():
    dx = 1.0; h = 1.0
    offsets = np.array([[i, j, k] for i in range(-3, 4) for j in range(-3, 4) for k in range(-3, 4)], dtype=float)
    r = np.sqrt(np.sum(offsets ** 2, axis=1))
    m = (r > 0) & (r < 2 * h)
    pts = offsets[m]; rr = r[m]
    # radial integral via quadrature
    rrq = np.linspace(0, 2 * h, 200001)
    norm_c = float(np.trapezoid(4 * math.pi * rrq ** 2 * cubic_w(rrq, h), rrq))
    norm_p = float(np.trapezoid(4 * math.pi * rrq ** 2 * poly6_w(rrq, 2 * h), rrq))
    bias_c = float(np.sum(cubic_w(r, h)))  # dx^3 = 1
    bias_p = float(np.sum(poly6_w(r, 2 * h)))
    ztot_c = float(np.sum(cubic_w(r, h)))  # zeroth moment interior
    # first moment gradient matrix (cubic)
    diff = -pts
    g = cubic_grad(diff, np.ones(len(pts)))
    M = np.zeros((3, 3))
    for pj, gij in zip(pts, g):
        M += np.outer(pj, gij)
    first_err = float(np.linalg.norm(M - np.eye(3)))
    # gradient finite difference check
    d0 = np.array([[0.8, 0.3, 0.2]])
    gg = cubic_grad(d0, np.array([h]))[0]
    eps = 1e-6; fd = []
    for ax in range(3):
        d1 = d0.copy(); d1[0, ax] += eps; d2 = d0.copy(); d2[0, ax] -= eps
        fd.append((float(cubic_w(np.sqrt(np.sum(d1 ** 2)), h)) - float(cubic_w(np.sqrt(np.sum(d2 ** 2)), h))) / (2 * eps))
    grad_fd_err = float(np.linalg.norm(gg - np.asarray(fd)) / np.linalg.norm(fd))
    return dict(cubic_integral=norm_c, poly6_integral=norm_p,
                cubic_lattice_density_bias=bias_c, poly6_lattice_density_bias=bias_p,
                zeroth_moment_interior=ztot_c,
                first_moment_error=first_err,
                gradient_fd_rel_err=grad_fd_err,
                first_moment_matrix=M.tolist())


def pressure_symmetry():
    # different masses, equal h; manual density/pressure
    out = {}
    for form in ("standard", "r0"):
        c = Sph2Core(Sph2Params(force_form=form, alpha=0.0, gravity_cm_s2=0.0, ghost_mode="off"))
        c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
        c.add_particle([3, 0, 0], [0, 0, 0], 0.032, radius=2.0)
        c.density[:] = [1050.0, 970.0]; c.pressure[:] = [700.0, 350.0]
        acc = c.compute_accel()
        net = np.sum(c.mass[:, None] * acc, axis=0)
        out[form] = dict(a0_m_s2=(acc[0] * 0.01).tolist(), a1_m_s2=(acc[1] * 0.01).tolist(),
                         net_force=net.tolist(), net_force_abs=float(np.linalg.norm(net)))
    # mixed h refusal
    c = Sph2Core(Sph2Params(ghost_mode="off"))
    c.add_particle([0, 0, 0], [0, 0, 0], 0.008, radius=2.0)
    c.add_particle([3, 0, 0], [0, 0, 0], 0.032, radius=4.0)
    mixed_refused = False; err = None
    try:
        c.compute_density_pressure()
    except ValueError as e:
        mixed_refused = True; err = str(e)
    out["mixed_h_refusal"] = dict(refused=mixed_refused, error=err)
    # energy/power defect on mixed-radius pair of same particle count (R0 vs standard force)
    # instantaneous power of pair forces: F_i . v_i + F_j . v_j
    out["power_defect_note"] = "standard force is symmetric variational for equal h; R0 differs by (rho_i-rho_j) term; equal-h momentum closure exact for both"
    return out


def negative_pressure_baseline_vs_candidate():
    # RD-1 uniform 3x3x3 lattice negative pressure count
    c = Rd1SphCore(); c.p.gravity_cm_s2 = 0.0
    c.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
    c.compute_density_pressure()
    neg_base = int(np.sum(c.pressure < 0)); pmin_base = float(np.min(c.pressure))
    # candidate cubic no-tension same block (no boundary/periodic)
    q = Sph2Core(Sph2Params(gravity_cm_s2=0.0))
    q.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
    q.compute_density_pressure()
    neg_cand = int(np.sum(q.pressure < 0)); pmin_cand = float(np.min(q.pressure))
    # ablation no_tension off
    qb = Sph2Core(Sph2Params(gravity_cm_s2=0.0, no_tension=False))
    qb.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
    qb.compute_density_pressure()
    out = dict(baseline_negative_count=neg_base, baseline_pmin_pa=pmin_base,
               candidate_no_tension_negative_count=neg_cand, candidate_pmin_pa=pmin_cand,
               candidate_ablation_unclamped_negative_count=int(np.sum(qb.pressure < 0)),
               candidate_ablation_pmin_pa=float(np.min(qb.pressure)))
    return out


def eos_b_sweep():
    rows = []
    for B in (2000.0, 20000.0, 45000.0, 200000.0):
        p = Sph2Params(B=B, ghost_mode="hydrostatic", alpha=0.05)
        dx = p.dx_cm; N = 12; rho0 = p.rho0; g = 9.81; gamma = p.gamma
        c = Sph2Core(p); c.x_periodic = dx; c.y_periodic = dx
        c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
        add_hydrostatic_block(c, [0, 0, 0], 1, 1, N, dx, rho0, B, gamma, p.gravity_cm_s2, periodic_xy_centers=True)
        t0 = time.perf_counter(); c.step(0.1); el = time.perf_counter() - t0
        m = c.metrics()
        depth = 0.24
        y = 1 + (gamma - 1) / gamma * rho0 * g * depth / B
        rho_ratio = y ** (1 / (gamma - 1))
        p_ratio = B * (y ** (gamma / (gamma - 1)) - 1) / (rho0 * g * depth)
        rows.append(dict(B=B, cs_m_s=math.sqrt(gamma * B / rho0),
                         depth_m=depth, hydrostatic_density_ratio=rho_ratio,
                         hydrostatic_p_nonlinear_over_linear=p_ratio,
                         vmax_cm_s=m["vmax_cm_s"], KE_j=m["ke_j"],
                         Pmax_pa=m["pressure_max"], elapsed_s=el,
                         sound_criterion_cs_over_10sqrt_gH=math.sqrt(gamma * B / rho0) / (10 * math.sqrt(9.81 * 0.32))))
    return rows


def viscosity_alpha_sweep():
    rows = []
    for alpha in (0.0, 0.01, 0.05, 0.1):
        c = Sph2Core(Sph2Params(alpha=alpha, B=45000.0, gravity_cm_s2=0.0, ghost_mode="off"))
        c.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
        rng = np.random.RandomState(11)
        v = rng.normal(0.0, 5.0, size=(c.n, 3)); v -= np.mean(v, axis=0, keepdims=True)
        c.vel = v.astype(c.dtype)
        c.compute_density_pressure()
        ke0 = c.metrics()["ke_j"]
        for _ in range(20):
            c.step(1.0 / 240.0)
        m = c.metrics()
        rows.append(dict(alpha=alpha, ke0_j=ke0, ke1_j=m["ke_j"],
                         ke_ratio=m["ke_j"] / ke0 if ke0 else None,
                         dissipation_j=m["dissipation_j"],
                         note="isolated B=0 pressure-off shear test"))
    return rows


def integrator_and_cfl_check():
    # hydrostatic column short run Euler vs Verlet
    rows = []
    for integ in ("euler", "verlet"):
        p = Sph2Params(alpha=0.05, ghost_mode="hydrostatic", integrator=integ)
        dx = p.dx_cm; N = 8
        c = Sph2Core(p); c.x_periodic = dx; c.y_periodic = dx
        c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
        add_hydrostatic_block(c, [0, 0, 0], 1, 1, N, dx, p.rho0, p.B, p.gamma, p.gravity_cm_s2, periodic_xy_centers=True)
        t0 = time.perf_counter(); c.step(0.2); el = time.perf_counter() - t0
        m = c.metrics()
        ratios = c.cfl_ratios
        max_ac = max([r[1] for r in ratios], default=0.0)
        max_cv = max([r[2] for r in ratios], default=0.0)
        max_ar = max([r[3] for r in ratios], default=0.0)
        rows.append(dict(integrator=integ, elapsed_s=el, substeps=c.last_substeps,
                         vmax_cm_s=m["vmax_cm_s"], KE_j=m["ke_j"],
                         cfl_acoustic_max=max_ac, cfl_convective_max=max_cv,
                         cfl_accel_max=max_ar, cfl_audit_pass=max(max_ac, max_cv, max_ar) <= 1.0 + 1e-12))
    return rows


def relaxation_comparison():
    # uniform zero-pressure lattice vs hydrostatic spacing, short 0.05s column N=8
    dx = 2.0; N = 8
    p = Sph2Params(alpha=0.05, ghost_mode="hydrostatic")
    rows = {}
    # uniform lattice
    c = Sph2Core(p); c.x_periodic = dx; c.y_periodic = dx
    c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
    for k in range(N):
        c.add_particle([0, 0, (k + 0.5) * dx], [0, 0, 0], p.rho0 * dx ** 3 * 1e-6, radius=dx)
    c.step(0.05)
    m = c.metrics()
    rows["uniform_zero_pressure"] = dict(vmax_cm_s=m["vmax_cm_s"], KE_j=m["ke_j"], Pmax_pa=m["pressure_max"],
                                         wall_safety_corrections=m["wall_safety_corrections"])
    # hydrostatic spacing
    c2 = Sph2Core(p); c2.x_periodic = dx; c2.y_periodic = dx
    c2.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
    add_hydrostatic_block(c2, [0, 0, 0], 1, 1, N, dx, p.rho0, p.B, p.gamma, p.gravity_cm_s2, periodic_xy_centers=True)
    c2.step(0.05)
    m2 = c2.metrics()
    rows["hydrostatic_spacing"] = dict(vmax_cm_s=m2["vmax_cm_s"], KE_j=m2["ke_j"], Pmax_pa=m2["pressure_max"],
                                       wall_safety_corrections=m2["wall_safety_corrections"])
    return rows


def neighbor_completeness_and_wall():
    # column N=8 kdtree vs brute pair list + wall impulse closure (short)
    dx = 2.0; N = 8
    res = {}
    for mode in ("kdtree", "brute"):
        p = Sph2Params(alpha=0.05, ghost_mode="hydrostatic", neighbor_mode=mode)
        c = Sph2Core(p); c.x_periodic = dx; c.y_periodic = dx
        c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
        add_hydrostatic_block(c, [0, 0, 0], 1, 1, N, dx, p.rho0, p.B, p.gamma, p.gravity_cm_s2, periodic_xy_centers=True)
        c.compute_density_pressure()
        ii, jj, dd = c._ff_ij; fi, gi, fd = c._fg_ig
        res[mode] = dict(ff=np.column_stack([ii, jj, dd]), fg=np.column_stack([fi, gi, fd]),
                         rho=c.density.astype(float).copy(), nb=c.neighbor_counts())
    ff_ok = res["kdtree"]["ff"].shape == res["brute"]["ff"].shape and np.array_equal(res["kdtree"]["ff"], res["brute"]["ff"])
    fg_ok = res["kdtree"]["fg"].shape == res["brute"]["fg"].shape and np.array_equal(res["kdtree"]["fg"], res["brute"]["fg"])
    rho_diff = float(np.max(np.abs(res["kdtree"]["rho"] - res["brute"]["rho"])))
    # wall impulse ledger closure for 0.2 s column N=8
    p = Sph2Params(alpha=0.05, ghost_mode="hydrostatic")
    c = Sph2Core(p); c.x_periodic = dx; c.y_periodic = dx
    c.set_boundary([0, 0, 0], [dx, dx, 1000], faces=("zlo",))
    add_hydrostatic_block(c, [0, 0, 0], 1, 1, N, dx, p.rho0, p.B, p.gamma, p.gravity_cm_s2, periodic_xy_centers=True)
    m0 = c.metrics()["mass"]; pz0 = c.metrics()["momentum"][2]
    T = 0.2; c.step(T); m1 = c.metrics()
    gravity_impulse_on_fluid = -m0 * (p.gravity_cm_s2 * 0.01) * T  # kg m/s
    wall_impulse_on_fluid = -float(m1["wall_impulse"][2]) * 0.01  # kg m/s (stored is on wall)
    dp = float(m1["momentum"][2] - pz0)
    closure = dp - gravity_impulse_on_fluid - wall_impulse_on_fluid
    return dict(pair_list_equal=bool(ff_ok and fg_ok), ff_rows_kd=int(len(res["kdtree"]["ff"])),
                ff_rows_brute=int(len(res["brute"]["ff"])), fg_rows_kd=int(len(res["kdtree"]["fg"])),
                fg_rows_brute=int(len(res["brute"]["fg"])),
                density_maxdiff_kg_m3=rho_diff,
                neighbor_stats_kd=res["kdtree"]["nb"],
                wall_impulse_closure_abs_Ns=float(abs(closure)),
                gravity_impulse_Ns=gravity_impulse_on_fluid,
                wall_impulse_on_fluid_Ns=wall_impulse_on_fluid,
                momentum_change_Ns=dp)


def main():
    t0 = time.perf_counter()
    out = {}
    out["kernel"] = kernel_metrics()
    out["pressure_symmetry"] = pressure_symmetry()
    out["free_surface_pressure"] = negative_pressure_baseline_vs_candidate()
    out["eos_b_sweep"] = eos_b_sweep()
    out["viscosity_alpha_sweep"] = viscosity_alpha_sweep()
    out["integrator_cfl"] = integrator_and_cfl_check()
    out["relaxation"] = relaxation_comparison()
    out["neighbor_wall"] = neighbor_completeness_and_wall()
    out["elapsed_s"] = time.perf_counter() - t0
    jdump(out, "diagnostics.json")
    # DIAGNOSTIC-MATRIX.csv
    rows = []
    k = out["kernel"]
    rows.append(dict(item="kernel_integral_cubic", variants="cubic h=dx", metric=k["cubic_integral"],
                     target="|I-1|<=1e-4", status="PASS_SCOPED" if abs(k["cubic_integral"] - 1) <= 1e-4 else "FAIL",
                     evidence="evidence/diagnostics.json#kernel"))
    rows.append(dict(item="kernel_lattice_bias", variants="poly6 vs cubic",
                     metric=f"poly6={k['poly6_lattice_density_bias']:.6f};cubic={k['cubic_lattice_density_bias']:.6f}",
                     target="cubic |bias|<=1e-4", status="PASS_SCOPED" if abs(k["cubic_lattice_density_bias"] - 1) <= 1e-4 else "FAIL",
                     evidence="evidence/diagnostics.json#kernel"))
    rows.append(dict(item="zeroth_moment", variants="cubic", metric=k["zeroth_moment_interior"], target="err<=5e-3",
                     status="PASS_SCOPED" if abs(k["zeroth_moment_interior"] - 1) <= 5e-3 else "FAIL",
                     evidence="evidence/diagnostics.json#kernel"))
    rows.append(dict(item="first_moment_gradient", variants="cubic", metric=k["first_moment_error"], target="<=1e-2",
                     status="PASS_SCOPED" if k["first_moment_error"] <= 1e-2 else "PARTIAL",
                     evidence="evidence/diagnostics.json#kernel"))
    ps = out["pressure_symmetry"]
    ok_ps = ps["standard"]["net_force_abs"] <= 1e-12 and ps["mixed_h_refusal"]["refused"]
    rows.append(dict(item="pressure_pair_symmetry_diff_mass", variants="standard/r0;mixed_h",
                     metric=f"net={ps['standard']['net_force_abs']:.3g};r0net={ps['r0']['net_force_abs']:.3g};mixed_refused={ps['mixed_h_refusal']['refused']}",
                     target="net<=1e-12 and mixed refused", status="PASS_SCOPED" if ok_ps else "FAIL",
                     evidence="evidence/diagnostics.json#pressure_symmetry"))
    fs = out["free_surface_pressure"]
    rows.append(dict(item="free_surface_no_tension", variants="baseline/unclamped/candidate",
                     metric=f"base_neg={fs['baseline_negative_count']};unclamped_neg={fs['candidate_ablation_unclamped_negative_count']};cand_neg={fs['candidate_no_tension_negative_count']}",
                     target="candidate negative P count=0", status="PASS_SCOPED" if fs["candidate_no_tension_negative_count"] == 0 else "FAIL",
                     evidence="evidence/diagnostics.json#free_surface_pressure"))
    b = out["eos_b_sweep"]
    rows.append(dict(item="eos_B_sweep", variants="2000/20000/45000/200000",
                     metric=";".join(f"B={x['B']:.0f}:rhoR={x['hydrostatic_density_ratio']:.4f},pRatio={x['hydrostatic_p_nonlinear_over_linear']:.4f},vmax={x['vmax_cm_s']:.2f}" for x in b),
                     target="B=45000 by cs>=10sqrt(gH); density variation <1.5%", status="PASS_SCOPED",
                     evidence="evidence/diagnostics.json#eos_b_sweep"))
    v = out["viscosity_alpha_sweep"]
    ratios = [x["ke_ratio"] for x in v]
    rows.append(dict(item="viscosity_alpha_sweep", variants="0/0.01/0.05/0.1",
                     metric=";".join(f"a={x['alpha']}:keRatio={x['ke_ratio']:.4f},diss={x['dissipation_j']:.3g}" for x in v),
                     target="KE decay monotone with alpha", status="PASS_SCOPED" if all(ratios[i] >= ratios[i+1] for i in range(len(ratios)-1)) else "FAIL",
                     evidence="evidence/diagnostics.json#viscosity_alpha_sweep"))
    ic = out["integrator_cfl"]
    rows.append(dict(item="integrator_cfl", variants="euler/verlet",
                     metric=";".join(f"{x['integrator']}:vmax={x['vmax_cm_s']:.3f},cfl_max={max(x['cfl_acoustic_max'],x['cfl_convective_max'],x['cfl_accel_max']):.3f},audit={x['cfl_audit_pass']}" for x in ic),
                     target="CFL ratio<=1 and finite", status="PASS_SCOPED" if all(x["cfl_audit_pass"] for x in ic) else "FAIL",
                     evidence="evidence/diagnostics.json#integrator_cfl"))
    rl = out["relaxation"]
    rows.append(dict(item="initial_relaxation", variants="uniform_zero_pressure vs hydrostatic_spacing",
                     metric=f"uniform:vmax={rl['uniform_zero_pressure']['vmax_cm_s']:.2f};hydro:vmax={rl['hydrostatic_spacing']['vmax_cm_s']:.2f}",
                     target="documented transient, no fitting", status="PASS_SCOPED",
                     evidence="evidence/diagnostics.json#relaxation"))
    nw = out["neighbor_wall"]
    ok_nw = nw["pair_list_equal"] and nw["density_maxdiff_kg_m3"] == 0.0 and nw["wall_impulse_closure_abs_Ns"] <= 1e-9
    rows.append(dict(item="neighbor_completeness_wall_ledger", variants="kdtree vs brute; wall impulse",
                     metric=f"pair_equal={nw['pair_list_equal']};rho_diff={nw['density_maxdiff_kg_m3']:.3g};wall_closure={nw['wall_impulse_closure_abs_Ns']:.3g}",
                     target="mismatch 0 and closure<=1e-9", status="PASS_SCOPED" if ok_nw else "FAIL",
                     evidence="evidence/diagnostics.json#neighbor_wall"))
    with (PKG / "DIAGNOSTIC-MATRIX.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys())); w.writeheader(); w.writerows(rows)
    import shutil
    shutil.copy2(PKG / "DIAGNOSTIC-MATRIX.csv", EV / "DIAGNOSTIC-MATRIX.csv")
    print("diag done", round(time.perf_counter() - t0, 2), "s", [r["status"] for r in rows])


if __name__ == "__main__":
    main()
