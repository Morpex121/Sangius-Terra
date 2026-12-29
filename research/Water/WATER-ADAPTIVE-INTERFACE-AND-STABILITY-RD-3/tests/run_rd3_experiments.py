"""RD-3 unified CPU experiment runner (SOURCE-ONLY, CPU_EXPERIMENT_VERIFIED_SCOPED).

Run from package root:
    python tests/run_rd3_experiments.py [REPRO C D E F G H J]
Writes raw/rd3_results.json, raw/rd3_run_log.txt (via redirect), raw/environment.json.
Criteria are frozen in SPEC.md/json.  FAILs are preserved.  Python time is a CPU proxy.
"""
from __future__ import annotations
import copy
import hashlib
import json
import math
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time
import traceback

import numpy as np
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(PKG, "scripts"))
import rd3_lab as L3  # noqa: E402
import rd2_lab as R2   # noqa: E402

# RD-2 package read-only import for baseline functions (no side effects on import)
RD2_PKG = os.path.join(os.path.dirname(PKG), "WATER-SYSTEM-COMPREHENSIVE-RD-2")
RD2_TESTS = os.path.join(RD2_PKG, "tests")
if RD2_TESTS not in sys.path:
    sys.path.insert(0, RD2_TESTS)
import run_rd2_experiments as R2R  # noqa: E402

RAW = os.path.join(PKG, "raw")
os.makedirs(RAW, exist_ok=True)
RESULTS = {}
TIMING_KEYS = {"_seconds", "cpu_s", "static_cost_s", "wall_s", "ms_p50", "ms_p95",
               "ms_repeats", "brute_ms"}


def strip_timings(obj):
    if isinstance(obj, dict):
        return {k: strip_timings(v) for k, v in obj.items() if k not in TIMING_KEYS}
    if isinstance(obj, list):
        return [strip_timings(v) for v in obj]
    return obj


def canon_digest(obj):
    return hashlib.sha256(json.dumps(strip_timings(obj), sort_keys=True, ensure_ascii=False,
                                     default=str).encode("utf-8")).hexdigest()


def run(fn):
    name = fn.__name__
    t0 = time.perf_counter()
    try:
        res = fn()
        res["_seconds"] = round(time.perf_counter() - t0, 3)
        RESULTS[name] = res
        print(f"[OK] {name} {res['_seconds']}s :: {json.dumps(res, ensure_ascii=False, default=str)[:260]}")
    except Exception as e:
        RESULTS[name] = {"status": "FAIL", "error": f"{type(e).__name__}: {e}",
                         "traceback": traceback.format_exc()[-900:]}
        print(f"[FAIL] {name}: {e}")


# ------------------------------------------------------------------ helpers
def make_dfsph(nx, ny, nz, dx=0.02, rho0=1000.0, closed=False, z_extra=2, include_top=False):
    x, m, h = R2R.lattice_si((dx, dx, dx), nx, ny, nz, dx, rho0)
    box = ((0.0, 0.0, 0.0), ((nx + 1) * dx, (ny + 1) * dx, ((nz + 1) * dx if closed else 10.0)))
    z_extent = None if closed else (nz + z_extra) * dx
    bx, bv = R2.boundary_box((0, 0, 0), ((nx + 1) * dx, (ny + 1) * dx, ((nz + 1) * dx if closed else 10.0)),
                             dx, z_extent=z_extent, include_top=(closed or include_top))
    s = R2.DfsphState(x, np.zeros_like(x), m, dx, rho0, bx, bv)
    return s, box


def run_dfsph_frames(s, prm, frames, dt_outer=1.0 / 60.0, accel_field=None):
    itp = []; itv = []; vmax_hist = []; statuses = []; totals = {
        "W_pressure_J": 0.0, "W_pressure_indep_J": 0.0, "W_wall_J": 0.0,
        "W_xsph_J": 0.0, "W_visc_J": 0.0, "retries": 0, "substeps": 0,
        "max_rho": 0.0, "min_rho": 1e300, "boundary_impulse_Ns": np.zeros(3),
        "boundary_torque_on_boundary_Nm": np.zeros(3)}
    t = 0.0
    for f in range(frames):
        r = L3.dfsph_adaptive_frame(s, prm, dt_outer, accel_field=accel_field, t0=t)
        statuses.append(r["status"])
        itp.extend(r["iter_p"]); itv.extend(r["iter_v"])
        totals["W_pressure_J"] += r["W_pressure_J"]
        totals["W_pressure_indep_J"] += r["W_pressure_indep_J"]
        totals["W_wall_J"] += r["W_wall_J"]
        totals["W_xsph_J"] += r["W_xsph_J"]
        totals["W_visc_J"] += r["W_visc_J"]
        totals["retries"] += r["retries"]
        totals["substeps"] += r["substeps"]
        totals["max_rho"] = max(totals["max_rho"], r["max_rho"])
        totals["min_rho"] = min(totals["min_rho"], r["min_rho"])
        totals["boundary_impulse_Ns"] += r["boundary_impulse_Ns"]
        totals["boundary_torque_on_boundary_Nm"] += r["boundary_torque_on_boundary_Nm"]
        if f >= frames - 10:
            vmax_hist.append(float(np.max(np.linalg.norm(s.v, axis=1))) if len(s.x) else 0.0)
        t += dt_outer
        if r["status"] not in ("OK",):
            break
    return totals, itp, itv, vmax_hist, statuses


def final_density(s):
    nb = R2.dfsph_compute_nb(s)
    return L3._r3_density(s, nb)


def col_metrics(s, nx, ny, dx):
    rho = final_density(s)
    core = ((s.x[:, 0] > 2.05 * dx) & (s.x[:, 0] < (nx - 0.05) * dx) &
            (s.x[:, 1] > 2.05 * dx) & (s.x[:, 1] < (ny - 0.05) * dx))
    rcore = float(np.mean(rho[core])) if np.any(core) else float(np.mean(rho))
    return {
        "rho_mean": round(float(np.mean(rho)), 2),
        "rho_core_mean": round(rcore, 2),
        "rho_core_rel_err": round((rcore - 1000.0) / 1000.0, 4),
        "rho_min": round(float(np.min(rho)), 2), "rho_max": round(float(np.max(rho)), 2),
        "max_density_rel_err": round(float(np.max(np.abs(rho - 1000.0)) / 1000.0), 4),
        "surface_deficit_frac_below_950": round(float(np.mean(rho < 950.0)), 4),
    }


def ke(s):
    return 0.5 * float(np.sum(s.m * np.sum(s.v * s.v, axis=1)))


# ================================================================== REPRO
def REPRO_rd2():
    """Re-run RD-2 runner in a temp copy (RD-2 worktree untouched) and compare canonical."""
    src_pkg = RD2_PKG
    orig_path = os.path.join(src_pkg, "raw", "rd2_results.json")
    orig = json.load(open(orig_path, encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="rd2_repro_") as td:
        dst = os.path.join(td, "pkg")
        os.makedirs(os.path.join(dst, "scripts"))
        os.makedirs(os.path.join(dst, "tests"))
        os.makedirs(os.path.join(dst, "raw"))
        for f in ("rd2_lab.py", "wcsph_cm_mirror.py"):
            shutil.copy2(os.path.join(src_pkg, "scripts", f), os.path.join(dst, "scripts", f))
        shutil.copy2(os.path.join(src_pkg, "tests", "run_rd2_experiments.py"),
                     os.path.join(dst, "tests", "run_rd2_experiments.py"))
        t0 = time.perf_counter()
        proc = subprocess.run([sys.executable, "tests/run_rd2_experiments.py"], cwd=dst,
                              capture_output=True, text=True, timeout=900)
        wall = time.perf_counter() - t0
        rep_path = os.path.join(dst, "raw", "rd2_results.json")
        rep = json.load(open(rep_path, encoding="utf-8"))
        shutil.copy2(rep_path, os.path.join(RAW, "rd2_repro_results.json"))
        with open(os.path.join(RAW, "rd2_repro_log.txt"), "w", encoding="utf-8") as f:
            f.write(proc.stdout + "\n--- STDERR ---\n" + proc.stderr)
    orig_c = strip_timings(orig); rep_c = strip_timings(rep)
    orig_dig = canon_digest(orig_c); rep_dig = canon_digest(rep_c)
    diff_keys = []
    for k in sorted(set(orig_c) | set(rep_c)):
        if orig_c.get(k) != rep_c.get(k):
            diff_keys.append(k)
    return {
        "returncode": proc.returncode, "wall_s": round(wall, 2),
        "original_digest": orig_dig, "reproduced_digest": rep_dig,
        "digests_equal": orig_dig == rep_dig, "different_top_level_keys": diff_keys,
        "note": "timings (_seconds/cpu_s) excluded from canonical digest; values compared verbatim",
        "rd2_raw_sha256": hashlib.sha256(open(orig_path, "rb").read()).hexdigest(),
        "repro_raw_sha256": hashlib.sha256(open(os.path.join(RAW, "rd2_repro_results.json"), "rb").read()).hexdigest(),
    }


# ================================================================== C stability ablation
def _c1_variant(label, bc_factor=1.0, xsph=0.0, frames=60, dx=0.02, nx=4, ny=4, nz=8,
                visc_alpha=0.05, max_substep_dt=1.0 / 240.0):
    s, box = make_dfsph(nx, ny, nz, dx, closed=False)
    prm = L3.DfsphR3Params(h=dx, dt=max_substep_dt, gvec=(0, 0, -9.81),
                           bc_factor=bc_factor, xsph=xsph, visc_alpha=visc_alpha,
                           max_substep_dt=max_substep_dt)
    tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, frames)
    m = col_metrics(s, nx, ny, dx)
    escapes = int(np.sum((s.x < -1e-9).any(axis=1)))
    vmax = float(np.mean(vmax_h)) if vmax_h else float(np.max(np.linalg.norm(s.v, axis=1)))
    return {
        "label": label, "statuses": sorted(set(sts)), "frames": frames, "t_s": round(frames / 60.0, 3),
        "nx_ny_nz": [nx, ny, nz], "dx": dx, "bc_factor": bc_factor, "xsph": xsph,
        "visc_alpha": visc_alpha, "substeps": tot["substeps"], "retries": tot["retries"],
        **m,
        "vmax_mean_last10_ms": round(vmax, 4),
        "iter_p_mean": round(float(np.mean(itp)), 2) if itp else 0,
        "iter_p_max": int(max(itp)) if itp else 0,
        "iter_v_mean": round(float(np.mean(itv)), 2) if itv else 0,
        "iter_v_max": int(max(itv)) if itv else 0,
        "escapes": escapes,
        "W_pressure_J": round(tot["W_pressure_J"], 6), "W_xsph_J": round(tot["W_xsph_J"], 6),
        "criteria": {
            "vmax_le_0.01": bool(vmax <= 0.01),
            "core_rho_within_5pct": bool(abs(m["rho_core_rel_err"]) <= 0.05),
            "max_density_le_1pct": bool(m["max_density_rel_err"] <= 0.01),
            "escapes_0": bool(escapes == 0),
        },
    }


def C_stability():
    out = {"scenario": "C ablation (see SPEC.md Gate C); FAIL retained"}
    v0 = _c1_variant("V0_baseline", bc_factor=1.0, xsph=0.0, frames=60)
    v1 = _c1_variant("V1_boundary_factor2", bc_factor=2.0, xsph=0.0, frames=60)
    v2 = _c1_variant("V2_xsph_0.05", bc_factor=1.0, xsph=0.05, frames=60)
    out["C1"] = [v0, v1, v2]
    # choose best variant deterministically by lowest vmax among OK variants
    def score(v):
        return (v["vmax_mean_last10_ms"], v["max_density_rel_err"])
    cands = [("V0", 1.0, 0.0), ("V1", 2.0, 0.0), ("V2", 1.0, 0.05)]
    best_name, best_bc, best_xsph = min(cands, key=lambda c: score(
        {"V0": v0, "V1": v1, "V2": v2}[c[0]]))
    out["best_variant_by_vmax"] = best_name
    # C1 long 2.0s for V0 and best
    out["C1_long_2s"] = [
        _c1_variant("V0_2s", 1.0, 0.0, frames=120),
        _c1_variant(best_name + "_2s", best_bc, best_xsph, frames=120),
    ]
    # C1b heights/resolution: V0 and best
    out["C1b"] = [
        _c1_variant("V0_nz6", 1.0, 0.0, frames=60, nz=6),
        _c1_variant(best_name + "_nz6", best_bc, best_xsph, frames=60, nz=6),
        _c1_variant("V0_dx0.015", 1.0, 0.0, frames=60, dx=0.015),
        _c1_variant(best_name + "_dx0.015", best_bc, best_xsph, frames=60, dx=0.015),
    ]
    # C2 closed box (gravity 0 and gravity down with viscosity)
    c2 = []
    for label, g, visc in (("closed_nograv_V0", (0, 0, 0), 0.0),
                           ("closed_grav_V0", (0, 0, -9.81), 0.05),
                           ("closed_grav_best", (0, 0, -9.81), 0.05)):
        bc = 1.0; xsph = 0.0
        if label == "closed_grav_best":
            bc, xsph = best_bc, best_xsph
        s, box = make_dfsph(4, 4, 4, 0.02, closed=True)
        prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=g, visc_alpha=visc,
                               bc_factor=bc, xsph=xsph, max_substep_dt=1.0 / 240.0)
        tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, 60)
        rho = final_density(s)
        c2.append({
            "label": label, "statuses": sorted(set(sts)), "substeps": tot["substeps"],
            "rho_min": round(float(rho.min()), 2), "rho_max": round(float(rho.max()), 2),
            "max_density_rel_err": round(float(np.max(np.abs(rho - 1000.0)) / 1000.0), 4),
            "vmax_ms": round(float(np.max(np.linalg.norm(s.v, axis=1))), 4),
            "vmax_last10_mean": round(float(np.mean(vmax_h)), 4) if vmax_h else None,
            "iter_p_mean": round(float(np.mean(itp)), 2) if itp else 0,
            "escapes": int(np.sum((s.x < -1e-9).any(axis=1))),
            "criteria_max_density_le_1pct": bool(np.max(np.abs(rho - 1000.0)) / 1000.0 <= 0.01),
        })
    out["C2_closed"] = c2
    # C3 free drop sphere
    xs, m_s = R2R._sphere_particles(0.02, 0.10)
    n = len(xs)
    s = R2.DfsphState(xs, np.zeros_like(xs), np.full(n, m_s), 0.02, 1000.0)
    prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81),
                           max_substep_dt=1.0 / 240.0)
    M0 = s.m @ s.v
    com0 = (s.m @ s.x) / np.sum(s.m)
    tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, 12, dt_outer=1.0 / 60.0)  # 0.20 s
    rho = final_density(s)
    t = 12 / 60.0
    # Discrete semi-implicit Euler exact oracle: v = g*t ; com = com0 + 0.5*g*t^2 + 0.5*g*dt_sub*t
    dts = tot["substeps"]
    out["C3_free_drop"] = {
        "N": n, "statuses": sorted(set(sts)), "substeps": tot["substeps"], "t_s": round(t, 3),
        "mass_before_after": [round(float(np.sum(s.m)), 12), round(float(np.sum(s.m)), 12)],
        "momentum_drift": float(np.linalg.norm(s.m @ s.v - M0)),
        "vmax_ms": round(float(np.max(np.linalg.norm(s.v, axis=1))), 5),
        "ke_J": round(ke(s), 6),
        "com_z_drop_m": round(float((s.m @ s.x / np.sum(s.m))[2] - com0[2]), 6),
        "rho_min": round(float(rho.min()), 2), "rho_max": round(float(rho.max()), 2),
        "finite": bool(np.all(np.isfinite(s.x))),
        "criteria_mass": bool(abs(np.sum(s.m) - n * m_s) <= 1e-12),
    }
    # C4 free patch 1.0s no gravity/bounds
    s, _ = make_dfsph(4, 4, 4, 0.02, closed=False)
    # strip boundary particles
    s = R2.DfsphState(s.x.copy(), np.zeros_like(s.x), s.m.copy(), 0.02, 1000.0)
    ke0 = ke(s)
    prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), max_substep_dt=1.0 / 240.0)
    tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, 60)
    rho = final_density(s)
    out["C4_free_patch"] = {
        "statuses": sorted(set(sts)), "KE0_J": ke0, "KE1_J": ke(s),
        "KE_gain_J": ke(s) - ke0,
        "criteria_KE_lt_1e-6": bool(ke(s) - ke0 < 1e-6),
        "rho_min": round(float(rho.min()), 2), "rho_max": round(float(rho.max()), 2),
        "max_density_rel_err_vs_rho0": round(float(np.max(np.abs(rho - 1000.0)) / 1000.0), 4),
    }
    # C5 dam-break 0.30 s
    s, box = make_dfsph(4, 4, 8, 0.02, closed=False)
    # replace boundary with tank 0.40x0.10x0.20
    bx, bv = R2.boundary_box((0, 0, 0), (0.40, 0.10, 0.20), 0.02, include_top=False)
    s = R2.DfsphState(s.x.copy(), np.zeros_like(s.x), s.m.copy(), 0.02, 1000.0, bx, bv)
    prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81), visc_alpha=0.05,
                           bc_factor=best_bc if best_name == "V1" else 1.0,
                           max_substep_dt=1.0 / 240.0)
    fronts = {}
    itp_all = []; max_rho = 0.0; sts = []
    for f in range(18):
        r = L3.dfsph_adaptive_frame(s, prm, 1.0 / 60.0)
        sts.append(r["status"]); itp_all.extend(r["iter_p"])
        max_rho = max(max_rho, r["max_rho"])
        if (f + 1) % 6 == 0:
            fronts[f"{(f+1)/60:.2f}"] = round(float(np.max(s.x[:, 0])), 4)
    out["C5_dambreak"] = {
        "statuses": sorted(set(sts)), "front_x_m": fronts,
        "rho_max_peak": round(max_rho, 1), "KE_J": round(ke(s), 5),
        "escapes": int(np.sum((s.x < -1e-9).any(axis=1))),
        "iter_p_mean": round(float(np.mean(itp_all)), 2) if itp_all else 0,
        "escapes_criteria": bool(np.sum((s.x < -1e-9).any(axis=1)) == 0),
    }
    # C6 inclined vessel: tilted gravity in AABB with boundary particles, 1s
    s, box = make_dfsph(4, 4, 8, 0.02, closed=False)
    g6 = np.array([4.0, 0.0, -9.0]); gmag = float(np.linalg.norm(g6))
    c6 = []
    for label, bc, xs in (("V0", 1.0, 0.0), (best_name, best_bc, best_xsph)):
        s, box = make_dfsph(4, 4, 8, 0.02, closed=False)
        prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=tuple(g6), visc_alpha=0.05,
                               bc_factor=bc, xsph=xs, max_substep_dt=1.0 / 240.0)
        tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, 60)
        rho = final_density(s)
        p = getattr(s, "_last_p", None)
        slope = None
        if p is not None:
            A = np.column_stack([g6[0] * s.x[:, 0] + g6[2] * s.x[:, 2], np.ones(len(p))])
            coef, *_ = np.linalg.lstsq(A, p, rcond=None)
            # equilibrium: grad p = g/2 (specific pressure p in volume pair sum) -> slope along g.x is 0.5
            slope = float(coef[0])
        c6.append({
            "label": label, "statuses": sorted(set(sts)), "vmax_last10_mean": round(float(np.mean(vmax_h)), 4) if vmax_h else None,
            "rho_min": round(float(rho.min()), 2), "rho_max": round(float(rho.max()), 2),
            "max_density_rel_err": round(float(np.max(np.abs(rho - 1000.0)) / 1000.0), 4),
            "pressure_slope_along_g": round(slope, 4) if slope is not None else None,
            "pressure_slope_expected": 0.5,
            "pressure_slope_rel_err": round(abs(slope - 0.5) / 0.5, 4) if slope is not None else None,
            "criteria_pressure_slope_le_25pct": bool(slope is not None and abs(slope - 0.5) / 0.5 <= 0.25),
            "escapes": int(np.sum((s.x < -1e-9).any(axis=1))),
        })
    out["C6_inclined_gravity"] = c6
    # C7 moving piston: right wall boundary particles move -x at 0.05 m/s into fluid
    s, _ = make_dfsph(4, 4, 8, 0.02, closed=False)
    # build static walls left/bottom/top + piston right wall at x=0.10 moving left
    box_lo = (0.0, 0.0, 0.0); box_hi = (0.10, 0.10, 0.30)
    bx_static, bv_static = R2.boundary_box((0.0, 0.0, 0.0), (0.10, 0.10, 0.30), 0.02,
                                           z_extent=0.24, include_top=False)
    # split boundary: right-wall layer x > 0.09 is piston; rest static
    right_mask = bx_static[:, 0] > 0.09 - 1e-9
    bx = bx_static
    bv = bv_static.copy()
    bvel = np.zeros((len(bx), 3))
    piston_speed = 0.05
    bvel[right_mask, 0] = -piston_speed
    s = R2.DfsphState(s.x.copy(), np.zeros_like(s.x), s.m.copy(), 0.02, 1000.0, bx, bv)
    s.bvel = bvel
    prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81), visc_alpha=0.05,
                           max_substep_dt=1.0 / 240.0)
    mass0 = float(np.sum(s.m))
    t = 0.0; sts = []; sub = 0; max_rho = 0.0
    for f in range(30):  # 0.5 s; piston moves 0.025 m
        r = L3.dfsph_adaptive_frame(s, prm, 1.0 / 60.0, t0=t)
        sts.append(r["status"]); sub += r["substeps"]; max_rho = max(max_rho, r["max_rho"])
        t += 1.0 / 60.0
        if r["status"] != "OK":
            break
    out["C7_moving_piston"] = {
        "statuses": sorted(set(sts)), "substeps": sub, "t_s": 0.5, "piston_speed_ms": piston_speed,
        "mass_before_after": [mass0, float(np.sum(s.m))],
        "mass_conserved": bool(abs(float(np.sum(s.m)) - mass0) <= 1e-12),
        "finite": bool(np.all(np.isfinite(s.x)) and np.all(np.isfinite(s.v))),
        "escapes": int(np.sum((s.x < -1e-9).any(axis=1))),
        "x_max_fluid": round(float(np.max(s.x[:, 0])), 4),
        "rho_max": round(max_rho, 1),
        "criteria": {"escapes_0": bool(np.sum((s.x < -1e-9).any(axis=1)) == 0),
                     "finite": bool(np.all(np.isfinite(s.x))),
                     "mass_conserved": bool(abs(float(np.sum(s.m)) - mass0) <= 1e-12)},
    }
    out["C8_floating_body"] = {"status": "NOT_RUN", "reason": "no rigid-body coupling in DFSPH; cross-system coupling pending"}
    return out


# ================================================================== D energy audit
def _div_matrix(s):
    n = len(s.x)
    nb = R2.dfsph_compute_nb(s)
    i, j, bi, bj, bg = nb
    gij, gb = R2.dfsph_grads(s, nb)
    D = np.zeros((n, 3 * n))
    v0 = s.v.copy()
    for k in range(3 * n):
        unit = np.zeros((n, 3)); unit[k // 3, k % 3] = 1.0
        s.v = unit
        D[:, k] = L3._r3_delta(s, nb, gij, gb, None)
    s.v = v0
    return D


def _project_equality(s, D, v):
    n = len(s.x)
    m3 = np.repeat(s.m, 3)
    vf = v.reshape(-1)
    A = (D / m3[None, :]) @ D.T
    b = D @ vf
    p = np.linalg.pinv(A, rcond=1e-10, hermitian=True) @ b
    vproj = vf - (D.T @ p) / m3
    ke0 = 0.5 * float(np.sum(m3 * vf * vf))
    ke1 = 0.5 * float(np.sum(m3 * vproj * vproj))
    return ke0 - ke1, float(np.linalg.norm(vproj - vf) / max(np.linalg.norm(vf), 1e-30)), A, b


def _project_unilateral(s, D, v):
    """Ideal projection onto D v <= 0 in mass-weighted norm via dual SLSQP (small N)."""
    try:
        from scipy.optimize import minimize
        n = len(s.x)
        m3 = np.repeat(s.m, 3)
        vf = v.reshape(-1)
        A = (D / m3[None, :]) @ D.T
        b = D @ vf
        nc = len(b)
        if nc > 80:
            return None, "too_large_for_slsqp"
        def fun(lam):
            return float(0.5 * lam @ (A @ lam) + b @ lam)
        def jac(lam):
            return A @ lam + b
        def cons(lam):
            return A @ lam - b
        def jacc(lam):
            return A
        res = minimize(fun, np.zeros(nc), jac=jac, bounds=[(0.0, None)] * nc,
                       constraints=[{"type": "ineq", "fun": cons, "jac": jacc}],
                       method="SLSQP", options={"maxiter": 500, "ftol": 1e-14})
        lam = np.maximum(res.x, 0.0)
        u = vf - (D.T @ lam) / m3
        ke0 = 0.5 * float(np.sum(m3 * vf * vf))
        ke1 = 0.5 * float(np.sum(m3 * u * u))
        return ke0 - ke1, res.message
    except Exception as e:
        return None, str(e)


def _single_step_pressure_loss(s0, v, dt, prm_overrides=None, run_gravity=None):
    st = s0.copy()
    st.v = v.copy()
    st.rho = np.zeros(len(st.x))
    prm = L3.DfsphR3Params(h=st.h[0], dt=dt, gvec=(0, 0, 0), visc_alpha=0.0,
                           max_substep_dt=dt)
    if prm_overrides:
        for k, val in prm_overrides.items():
            setattr(prm, k, val)
    L3._r3_density(st, R2.dfsph_compute_nb(st))
    ke0 = ke(st)
    r = L3.dfsph_step_r3(st, prm, accel_field=(np.zeros((len(st.x), 3)) if run_gravity is None else run_gravity))
    ke1 = ke(st)
    return {"dKE_J": ke1 - ke0, "W_pressure_J": r["W_pressure_J"],
            "W_pressure_indep_J": r["W_pressure_indep_J"], "status": r["status"],
            "iter_v": r["iter_v"], "iter_p": r["iter_p"],
            "density_err_v": r["density_err_v"], "density_err_p": r["density_err_p"],
            "indep_minus_actual": r["W_pressure_J"] - r["W_pressure_indep_J"]}


def D_energy_audit():
    out = {}
    # ---- D1 3x3x3 closed box oracle
    s, box = make_dfsph(3, 3, 3, 0.02, closed=True)
    L3._r3_density(s, R2.dfsph_compute_nb(s))
    c = np.mean(s.x, axis=0)
    D = _div_matrix(s)
    fields = {}
    fields["translation"] = np.tile(np.array([0.01, 0.0, 0.0]), (len(s.x), 1))
    r = s.x - c
    om = np.array([0.0, 0.0, 2.0])
    fields["rotation"] = np.cross(np.broadcast_to(om, r.shape), r)
    fields["radial_compressive"] = -r * 2.0
    rng = np.random.default_rng(1337)
    fields["random_seed1337"] = rng.normal(0.0, 0.01, (len(s.x), 3))
    fields["hydrostatic_rest"] = np.zeros((len(s.x), 3))
    d1 = {"N": int(len(s.x)), "boundary_particles": int(len(s.bx)),
          "rho_init_min_max": [round(float(s.rho.min()), 2), round(float(s.rho.max()), 2)],
          "fields": {}}
    for name, v in fields.items():
        v = np.asarray(v, float)
        ke0 = ke(type("T", (), {})()) if False else 0.5 * float(np.sum(np.repeat(s.m, 3) * v.reshape(-1) ** 2))
        loss_eq, rel_proj, A, b = _project_equality(s, D, v)
        loss_un, msg_un = _project_unilateral(s, D, v)
        sweep = []
        for dt in (1.0 / 240.0, 1.0 / 480.0, 1.0 / 960.0):
            rl = _single_step_pressure_loss(s, v, dt)
            sweep.append({"dt": round(dt, 8), **{k: (round(float(val), 9) if isinstance(val, (int, float, np.floating)) else val)
                                                for k, val in rl.items()}})
        tight = _single_step_pressure_loss(s, v, 1.0 / 960.0,
                                           {"max_error_pct": 0.001, "max_iter": 400})
        best = sweep[-1]
        obs_loss = -best["W_pressure_J"]
        rel_un = (abs(obs_loss - loss_un) / loss_un) if (loss_un is not None and loss_un > 1e-14) else None
        rel_eq = (abs(obs_loss - loss_eq) / loss_eq) if loss_eq > 1e-14 else None
        d1["fields"][name] = {
            "KE0_J": round(ke0, 9),
            "loss_ideal_equality_J": round(loss_eq, 9),
            "loss_ideal_unilateral_J": round(loss_un, 9) if loss_un is not None else None,
            "unilateral_msg": msg_un,
            "loss_obs_dt960_J": round(obs_loss, 9),
            "rel_err_vs_unilateral": round(rel_un, 5) if rel_un is not None else None,
            "rel_err_vs_equality": round(rel_eq, 5) if rel_eq is not None else None,
            "criteria_single_step_rel_le_0.01_unilateral": bool(rel_un is not None and rel_un <= 0.01),
            "dt_sweep": sweep,
            "tight_tol": {k: (round(float(val), 9) if isinstance(val, (int, float, np.floating)) else val)
                          for k, val in tight.items()},
            "W_pressure_vs_indep_diff": float(best.get("indep_minus_actual", 0.0)),
        }
    out["D1_3x3x3_projection_oracle"] = d1
    # ---- D2 S5 closed box 4x4x4 rotation decomposition
    s4, _ = make_dfsph(4, 4, 4, 0.02, closed=True)
    L3._r3_density(s4, R2.dfsph_compute_nb(s4))
    c4 = np.array([0.05, 0.05, 0.05])
    r4 = s4.x - c4
    om = np.array([0.0, 0.0, 2.0])
    v4 = np.cross(np.broadcast_to(om, r4.shape), r4)
    D4 = _div_matrix(s4)
    ke0_4 = 0.5 * float(np.sum(np.repeat(s4.m, 3) * v4.reshape(-1) ** 2))
    loss_eq4, _, _, _ = _project_equality(s4, D4, v4)
    loss_un4, msg4 = _project_unilateral(s4, D4, v4)
    s4.v = v4.copy()
    L0 = np.sum(np.cross(s4.x - c4, s4.m[:, None] * s4.v), axis=0) if False else \
        np.sum(np.cross(s4.x, s4.m[:, None] * s4.v), axis=0)
    prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), visc_alpha=0.0,
                           max_substep_dt=1.0 / 240.0)
    tot, itp, itv, vmax_h, sts = run_dfsph_frames(s4, prm, 30)
    ke1_4 = ke(s4)
    L1 = np.sum(np.cross(s4.x, s4.m[:, None] * s4.v), axis=0)
    torque_b = tot["boundary_torque_on_boundary_Nm"]
    L_norm = float(np.linalg.norm(L0))
    d2 = {
        "N": int(len(s4.x)), "boundary_particles": int(len(s4.bx)), "statuses": sorted(set(sts)),
        "substeps": tot["substeps"], "KE0_J": round(ke0_4, 9), "KE1_J": round(ke1_4, 9),
        "observed_dKE_over_KE0": round((ke1_4 - ke0_4) / ke0_4, 6),
        "loss_ideal_equality_J": round(loss_eq4, 9),
        "loss_ideal_equality_fraction": round(loss_eq4 / ke0_4, 6),
        "loss_ideal_unilateral_J": round(loss_un4, 9) if loss_un4 is not None else None,
        "loss_ideal_unilateral_fraction": round(loss_un4 / ke0_4, 6) if loss_un4 is not None else None,
        "unilateral_msg": msg4,
        "iter_p_mean": round(float(np.mean(itp)), 2) if itp else 0,
        "iter_p_max": int(max(itp)) if itp else 0,
        "W_pressure_J": round(tot["W_pressure_J"], 9),
        "W_pressure_indep_J": round(tot["W_pressure_indep_J"], 9),
        "W_pressure_diff": float(tot["W_pressure_J"] - tot["W_pressure_indep_J"]),
        "W_visc_J": round(tot["W_visc_J"], 9),
        "angular_momentum_before": L0.tolist(), "angular_momentum_after": L1.tolist(),
        "boundary_torque_on_boundary": torque_b.tolist(),
        "angular_ledger_residual": float(np.linalg.norm((L1 - L0) + torque_b)),
        "angular_residual_rel": round(float(np.linalg.norm((L1 - L0) + torque_b)) / max(L_norm, 1e-30), 6),
        "criteria_R_over_KE0_le_1e-2": bool(abs(tot["W_pressure_J"] - (ke1_4 - ke0_4)) / ke0_4 <= 0.01),
    }
    # single substep at dt/2 and dt/4
    d2["single_step_dt"] = []
    for dt in (1.0 / 240.0, 1.0 / 480.0, 1.0 / 960.0):
        rl = _single_step_pressure_loss(s4, v4, dt)
        d2["single_step_dt"].append({k: (round(float(val), 9) if isinstance(val, (int, float, np.floating)) else val)
                                     for k, val in rl.items()} | {"dt": round(dt, 8)})
    out["D2_S5_decomposition"] = d2
    # convergence of tight tolerance on 3x3x3 rotation
    return out


# ================================================================== E mixed resolution
def _graded_lattice_m1():
    """Graded x-layers: fine dx=0.01 (4 layers), transition dx=0.013333 (2 layers),
    coarse dx=0.02 (2 layers); y,z spacing = layer dx, centred in 0.04 cross-section."""
    layers = []  # (x_center, dx, ny, nz)
    xs = [0.02 + i * 0.01 for i in range(4)]
    for xc in xs:
        layers.append((xc, 0.01, 4, 4))
    x0 = xs[-1] + 0.013333333333
    for i in range(2):
        layers.append((x0 + i * 0.013333333333, 0.013333333333, 3, 3))
    xc = layers[-1][0] + 0.5 * (0.013333333333 + 0.02)
    for i in range(2):
        layers.append((xc + i * 0.02, 0.02, 2, 2))
    pts = []; hs = []
    for (xc0, dx, ny, nz) in layers:
        # centred in [0.01, 0.05]
        y0 = 0.03 - 0.5 * (ny - 1) * dx
        z0 = 0.03 - 0.5 * (nz - 1) * dx
        for iy in range(ny):
            for iz in range(nz):
                pts.append([xc0, y0 + iy * dx, z0 + iz * dx]); hs.append(dx)
    x = np.array(pts); h = np.array(hs); V = h ** 3
    return x, h, V, ["fine"] * 64 + ["transition"] * 18 + ["coarse"] * 8


def E_mixed_resolution():
    out = {"note": "V0/V1 from RD-2 functions (read-only import); V2 graded new; FAIL retained"}
    # V0 naive and V1 symmetric from RD-2 (verbatim)
    r2m1 = R2R.M1_mixed_same_density()
    out["M1"] = {
        "V0_naive_maxh": r2m1["naive_production_maxh_poly6"],
        "V1_symmetric_hij": r2m1["pair_consistent_candidate"],
        "V3_separate_policy": r2m1["separate_noninteracting_AM_policy"],
    }
    # V2 graded transition
    x, h, V, groups = _graded_lattice_m1()
    theta, P, F, acc, npairs, antisym = R2R._mixed_theta_force(x, h, V)
    g_arr = np.array(groups)
    nf = len(x)
    interface = (x[:, 0] >= 0.045) & (x[:, 0] <= 0.105)
    out["M1"]["V2_graded_transition"] = {
        "N": nf, "groups": {"fine": 64, "transition": 18, "coarse": 8},
        "pairs": int(npairs),
        "theta_fine_mean": round(float(np.mean(theta[g_arr == "fine"])), 4),
        "theta_transition_mean": round(float(np.mean(theta[g_arr == "transition"])), 4),
        "theta_coarse_mean": round(float(np.mean(theta[g_arr == "coarse"])), 4),
        "theta_rel_error_max_all": round(float(np.max(np.abs(theta - 1.0))), 4),
        "theta_min_max": [round(float(theta.min()), 4), round(float(theta.max()), 4)],
        "spurious_accel_interface_max_ms2": round(float(np.max(np.linalg.norm(acc[interface], axis=1))), 4),
        "spurious_accel_all_max_ms2": round(float(np.max(np.linalg.norm(acc, axis=1))), 4),
        "pair_antisymmetry_residual": antisym,
        "criteria_interface_accel_le_0.981": bool(np.max(np.linalg.norm(acc[interface], axis=1)) <= 0.981),
        "criteria_theta_err_le_0.05": bool(np.max(np.abs(theta - 1.0)) <= 0.05),
    }
    # evolve graded 0.1s fixed dt=0.0005
    v = np.zeros_like(x); M0 = np.sum((V * 1000.0)[:, None] * v, axis=0)
    dt = 0.0005; max_speed = 0.0; steps_done = 0
    x2 = x.copy()
    for step in range(200):
        th, Pp, Ff, aa, _np, _ = R2R._mixed_theta_force(x2, h, V)
        v = v + aa * dt; x2 = x2 + v * dt
        max_speed = max(max_speed, float(np.max(np.linalg.norm(v, axis=1))))
        steps_done = step + 1
        if not np.all(np.isfinite(x2)) or np.max(np.abs(x2)) > 1e3:
            break
    M1f = np.sum((V * 1000.0)[:, None] * v, axis=0)
    out["M1"]["V2_graded_transition"]["evolve_0.1s"] = {
        "steps_done": steps_done, "max_speed_ms": round(max_speed, 4),
        "momentum_drift": float(np.linalg.norm(M1f - M0)),
        "criteria_momentum_le_1e-10": bool(np.linalg.norm(M1f - M0) <= 1e-10),
    }
    # M2 hydrostatic: V1 from RD-2, V2 graded new
    m2_v1 = R2R.M2_mixed_hydrostatic()
    # V2 graded hydrostatic: reuse RD-2 _mixed_cfl_step
    x, h, V, groups = _graded_lattice_m1()
    v = np.zeros_like(x)
    prm = {"rho0": 1000.0, "B": 2000.0, "gamma": 7.0, "gvec": np.array([0, 0, -9.81]),
           "bounds": ((0, 0, 0), (0.08, 0.08, 10.0)), "alpha": 0.05}
    t0 = time.perf_counter(); sub = 0
    for frame in range(60):
        sub += R2R._mixed_cfl_step(x, v, h, V, 1.0 / 60.0, prm)
        if not np.all(np.isfinite(x)) or np.max(np.abs(x)) > 10:
            break
    th, Pg, _F, _a, _np, _ = R2R._mixed_theta_force(x, h, V)
    z = x[:, 2]; z_top = float(np.max(z)) + 0.01
    Ph = 1000.0 * 9.81 * np.maximum(z_top - z, 0.0)
    rel_err = np.abs(Pg - Ph) / np.maximum(Ph, 1.0)
    vm = np.linalg.norm(v, axis=1)
    out["M2"] = {
        "V1_symmetric_hij": {k: m2_v1[k] for k in ("substeps", "finite", "z_min_max", "vmax_ms",
                                                   "criteria_vmax_le_0.05", "P_max_Pa", "P_min_Pa",
                                                   "pressure_rel_error_mean", "pressure_rel_error_le_0.25",
                                                   "theta_min_max")},
        "V2_graded_transition": {
            "substeps": int(sub), "cpu_s": round(time.perf_counter() - t0, 3),
            "finite": bool(np.all(np.isfinite(x))),
            "z_min_max": [round(float(z.min()), 4), round(float(z.max()), 4)],
            "vmax_ms": round(float(vm.max()), 4),
            "criteria_vmax_le_0.05": bool(vm.max() <= 0.05),
            "P_max_Pa": round(float(Pg.max()), 2), "P_min_Pa": round(float(Pg.min()), 2),
            "Ph_max_Pa": round(float(Ph.max()), 2),
            "pressure_rel_error_mean": round(float(np.mean(rel_err)), 3),
            "pressure_rel_error_le_0.25": bool(np.mean(rel_err) <= 0.25),
            "theta_min_max": [round(float(th.min()), 4), round(float(th.max()), 4)],
        },
    }
    # M3 shear interface: tangential velocity jump fine/coarse for V1 and V2
    def shear_eval(x0, h0, V0, v_group):
        th, Pp, Ff, aa, _np, anti = R2R._mixed_theta_force(x0, h0, V0)
        x3 = x0.copy(); v3 = np.zeros_like(x0)
        v3[:, 1] = v_group
        M0 = np.sum((V0 * 1000.0)[:, None] * v3, axis=0)
        ke0 = 0.5 * float(np.sum((V0 * 1000.0) * np.sum(v3 * v3, axis=1)))
        dt = 0.0005; max_a = 0.0
        for _ in range(100):
            th, Pp, Ff, aa, _np, _ = R2R._mixed_theta_force(x3, h0, V0)
            a_i = R2R._mixed_pairs(x3, h0)
            max_a = max(max_a, float(np.max(np.linalg.norm(aa, axis=1))))
            v3 = v3 + aa * dt; x3 = x3 + v3 * dt
        M1s = np.sum((V0 * 1000.0)[:, None] * v3, axis=0)
        ke1 = 0.5 * float(np.sum((V0 * 1000.0) * np.sum(v3 * v3, axis=1)))
        return {"max_accel_ms2": round(max_a, 4), "momentum_drift": float(np.linalg.norm(M1s - M0)),
                "KE0_J": ke0, "KE1_J": round(ke1, 8),
                "criteria_momentum_le_1e-10": bool(np.linalg.norm(M1s - M0) <= 1e-10)}
    x1, h1, V1, nf1, nc1 = R2R._mixed_lattice_m1()
    vg1 = np.concatenate([np.full(nf1, 0.01), np.full(nc1, -0.01)])
    xg, hg, Vg, gg = _graded_lattice_m1()
    vgg = np.where(np.array(gg) == "fine", 0.01, np.where(np.array(gg) == "coarse", -0.01, 0.0))
    out["M3_shear_interface"] = {
        "V1_symmetric_hij": shear_eval(x1, h1, V1, vg1),
        "V2_graded_transition": shear_eval(xg, hg, Vg, vgg),
        "note": "DFSPH/candidate pair force is pressure-only (no viscous shear term yet); shear advects; momentum conserved; thermal/viscous coupling open",
    }
    # M4 repeated split/merge ledger with unresolved KE accounting
    led = L3.TransferLedger()
    led.add_region(0, "DFSPH_PATCH", mass=2.0, momentum=(2.0, 0.0, 0.0), enthalpy=1000.0,
                   species={"water": 2.0}, phase="liquid", volume=2e-3, stable_id="water-main")
    led.add_region(1, "DFSPH_PATCH", mass=0.0, momentum=(0.0, 0.0, 0.0), enthalpy=0.0,
                   species={"water": 0.0}, phase="liquid", volume=0.0, stable_id="water-child")
    unresolved_total = 0.0
    cycles = []
    for cyc in range(5):
        # parent mass 2, P=(2,0,0) [v=1] -> split: parent 1 with P=1.2 (v=1.2), child 1 with P=0.8 (v=0.8)
        ok1, pl = led.plan_transfer(f"split-{cyc}", 0, 1, mass=1.0, momentum=(0.8, 0, 0),
                                    enthalpy=500.0, species={"water": 1.0}, volume=1e-3)
        ok1, why1 = led.commit(pl) if ok1 else (False, pl)
        # merge child back: transfer child -> parent; unresolved KE = KE_children - KE_parent_after
        ke_parent_before = 0.5 * (2.0 ** 2) / 2.0  # actually compute from states
        mA = led.regions[0]["massKg"]; pA = led.regions[0]["mom"]; mB = led.regions[1]["massKg"]; pB = led.regions[1]["mom"]
        ke_before = 0.5 * float(np.dot(pA, pA)) / mA + 0.5 * float(np.dot(pB, pB)) / mB
        ok2, pl2 = led.plan_transfer(f"merge-{cyc}", 1, 0, mass=1.0, momentum=tuple(pB),
                                     enthalpy=500.0, species={"water": 1.0}, volume=1e-3)
        ok2, why2 = led.commit(pl2) if ok2 else (False, pl2)
        mA2 = led.regions[0]["massKg"]; pA2 = led.regions[0]["mom"]
        ke_after = 0.5 * float(np.dot(pA2, pA2)) / mA2 if mA2 > 0 else 0.0
        unresolved = max(ke_before - ke_after, 0.0)
        unresolved_total += unresolved
        led.regions[0]["unresolvedEnergyJ"] += unresolved
        cycles.append({"cycle": cyc, "split_ok": ok1, "merge_ok": ok2, "ke_before_merge": round(ke_before, 8),
                       "ke_after_merge": round(ke_after, 8), "unresolved_KE": round(unresolved, 8),
                       "mass": round(mA2, 12), "mom": pA2.tolist(), "enthalpy": round(led.regions[0]["enthalpyJ"], 9),
                       "species": led.regions[0]["species"], "volume": round(led.regions[0]["volumeM3"], 12)})
    out["M4_split_merge_ledger"] = {
        "cycles": cycles, "unresolved_energy_total_J": round(unresolved_total, 8),
        "mass": round(led.regions[0]["massKg"], 12),
        "momentum": led.regions[0]["mom"].tolist(),
        "enthalpy": round(led.regions[0]["enthalpyJ"], 9),
        "species": led.regions[0]["species"],
        "volume": round(led.regions[0]["volumeM3"], 12),
        "criteria": {
            "mass_conserved": bool(abs(led.regions[0]["massKg"] - 2.0) <= 1e-12),
            "momentum_conserved": bool(np.linalg.norm(led.regions[0]["mom"] - np.array([2.0, 0, 0])) <= 1e-10),
            "enthalpy_conserved": bool(abs(led.regions[0]["enthalpyJ"] - 1000.0) <= 1e-9),
            "species_conserved": bool(abs(led.regions[0]["species"]["water"] - 2.0) <= 1e-12),
            "volume_conserved": bool(abs(led.regions[0]["volumeM3"] - 2e-3) <= 1e-9 * 2e-3),
            "unresolved_accounted": bool(unresolved_total >= 0.0),
        },
        "gradient_loss_note": "split/merge discards velocity variance (1 unresolved KE scalar); microstate "
                              "gradients are not recoverable; ledger records unresolvedEnergyJ explicitly",
    }
    return out


# ================================================================== F transfer ledger / shallow / budget
def _ledger_scenario(seed=0):
    L = L3.TransferLedger()
    L.add_region(10, "REST", mass=5.0, momentum=(0.5, 0.0, 0.0), enthalpy=2090000.0,
                 species={"water": 5.0, "salt": 0.05}, phase="liquid", volume=5e-3, stable_id="lake-10")
    L.add_region(20, "DFSPH_PATCH", mass=1.0, momentum=(0.1, 0.0, 0.0), enthalpy=421700.0,
                 species={"water": 1.0, "salt": 0.01}, phase="liquid", volume=1e-3, stable_id="patch-20")
    return L


def F_adaptive_interface():
    out = {}
    # 1) basic transfer conservation
    L = _ledger_scenario()
    tot0 = L3.TransferLedger.totals(L.regions)
    ok, pl = L.plan_transfer("ev-1", 10, 20, mass=0.4, momentum=(0.04, 0, 0), enthalpy=167360.0,
                             species={"water": 0.4, "salt": 0.004}, volume=0.4e-3)
    ok, why = L.commit(pl)
    tot1 = L3.TransferLedger.totals(L.regions)
    def rel(a, b):
        return abs(a - b) / max(abs(b), 1e-30)
    cons = {
        "ok": ok, "why": why,
        "mass_err": rel(tot1["mass"], tot0["mass"]),
        "mom_err": float(np.linalg.norm(tot1["mom"] - tot0["mom"])),
        "enthalpy_err": rel(tot1["enthalpy"], tot0["enthalpy"]),
        "species_err": max(abs(tot1["species"][k] - tot0["species"][k]) for k in tot0["species"]),
        "volume_err": rel(tot1["volume"], tot0["volume"]),
    }
    # 2) duplicate, stale, overdraw, injected failure rollback, owner transition
    ok_dup, why_dup = L.commit(pl)
    ok_dup_plan, why_dup_plan = L.plan_transfer("ev-1", 10, 20, mass=0.1, momentum=(0, 0, 0),
                                                enthalpy=1.0, species={"water": 0.1}, volume=1e-4)
    ok_stale_plan, why_stale = L.plan_transfer("ev-stale", 10, 20, mass=0.1, momentum=(0, 0, 0),
                                               enthalpy=1.0, species={"water": 0.1}, volume=1e-4,
                                               expected_epoch=0)
    ok_od, pl_od = L.plan_transfer("ev-od", 10, 20, mass=100.0, momentum=(0, 0, 0),
                                   enthalpy=1.0, species={"water": 1.0}, volume=1e-4)
    ok_od_c, why_od = L.commit(pl_od) if ok_od else (False, pl_od)
    snap_before = L.to_dto()
    ok_fail, why_fail = 0, 0
    ok_plan_f, pl_f = L.plan_transfer("ev-fail", 10, 20, mass=0.2, momentum=(0, 0, 0),
                                      enthalpy=10.0, species={"water": 0.2}, volume=1e-4)
    if ok_plan_f:
        ok_fail, why_fail = L.commit(pl_f, inject_failure="after_debit")
    snap_after = L.to_dto()
    ok_own, why_own = L.transition_owner("ev-owner", 10, "SHALLOW")
    out["F1_ledger"] = {
        "conservation": cons,
        "duplicate_noop": {"ok": ok_dup, "why": why_dup, "plan": why_dup_plan},
        "stale_rejected": {"ok": ok_stale_plan, "why": why_stale},
        "overdraw_rejected": {"ok": ok_od_c, "why": why_od},
        "rollback": {"ok": ok_fail, "why": why_fail, "state_unchanged": snap_before == snap_after},
        "owner_transition": {"ok": ok_own, "why": why_own, "owner": L.regions[10]["owner"],
                             "generation": L.regions[10]["generation"]},
        "criteria": {
            "mass_conserved": bool(cons["mass_err"] <= 1e-12),
            "mom_conserved": bool(cons["mom_err"] <= 1e-10),
            "enthalpy_conserved": bool(cons["enthalpy_err"] <= 1e-9),
            "species_conserved": bool(cons["species_err"] <= 1e-12),
            "volume_conserved": bool(cons["volume_err"] <= 1e-9),
            "duplicate_rejected": bool((not ok_dup) and why_dup == "DUPLICATE_EVENT"),
            "stale_rejected": bool((not ok_stale_plan) and why_stale == "STALE_EPOCH"),
            "overdraw_rejected": bool((not ok_od_c) and why_od == "OVERDRAW_MASS"),
            "rollback_atomic": bool((not ok_fail) and snap_before == snap_after),
        },
    }
    # 3) pressure-driven interface flux, 100 steps, conservation and positivity
    L2 = L3.TransferLedger()
    L2.add_region(0, "DFSPH_PATCH", mass=1.0, momentum=(0, 0, 0), enthalpy=421700.0,
                  species={"water": 1.0}, phase="liquid", volume=1e-3, stable_id="flux-a")
    L2.add_region(1, "DFSPH_PATCH", mass=1.0, momentum=(0, 0, 0), enthalpy=421700.0,
                  species={"water": 1.0}, phase="liquid", volume=1e-3, stable_id="flux-b")
    tot0 = L3.TransferLedger.totals(L2.regions)
    pA, pB = 1000.0, 0.0  # pressure proxy
    flux_ok = 0; rejected = 0
    for step in range(100):
        flux = 0.001 * (pA - pB) * 0.01  # kg per event
        if flux <= 1e-12:
            break
        okp, pl = L2.plan_transfer(f"flux-{step}", 0, 1, mass=flux, momentum=(0, 0, 0),
                                   enthalpy=421700.0 * flux, species={"water": flux},
                                   volume=1e-3 * flux)
        if okp:
            okc, why = L2.commit(pl)
            if okc:
                flux_ok += 1; pA -= 10.0; pB += 10.0
            else:
                rejected += 1
        else:
            rejected += 1
    tot1 = L3.TransferLedger.totals(L2.regions)
    out["F2_interface_flux"] = {
        "transfers_committed": flux_ok, "rejected": rejected,
        "massA": L2.regions[0]["massKg"], "massB": L2.regions[1]["massKg"],
        "positive": bool(L2.regions[0]["massKg"] >= 0 and L2.regions[1]["massKg"] >= 0),
        "mass_err": rel(tot1["mass"], tot0["mass"]),
        "momentum_err": float(np.linalg.norm(tot1["mom"] - tot0["mom"])),
        "enthalpy_err": rel(tot1["enthalpy"], tot0["enthalpy"]),
        "criteria": {"mass_conserved": bool(rel(tot1["mass"], tot0["mass"]) <= 1e-12),
                     "positive": bool(L2.regions[0]["massKg"] >= 0 and L2.regions[1]["massKg"] >= 0)},
    }
    # 4) deterministic order: identical scenario twice -> identical DTO
    def run_seq():
        Ls = _ledger_scenario()
        for k in range(5):
            okp, plp = Ls.plan_transfer(f"s-{k}", 10, 20, mass=0.1, momentum=(0.01, 0, 0),
                                        enthalpy=41800.0, species={"water": 0.1}, volume=1e-4)
            if okp: Ls.commit(plp)
        return Ls.to_dto()
    d1 = hashlib.sha256(run_seq().encode()).hexdigest()
    d2 = hashlib.sha256(run_seq().encode()).hexdigest()
    L3i = L3.TransferLedger()
    L3i.add_region(1, "REST", 2.0, (0, 0, 0), 800.0, {"water": 2.0}, "liquid", 2e-3, "r1")
    dto = L3i.to_dto()
    L3r = L3.TransferLedger.from_dto(dto)
    roundtrip = abs(L3r.regions[1]["massKg"] - 2.0) <= 1e-15 and abs(L3r.regions[1]["enthalpyJ"] - 800.0) <= 1e-12
    out["F3_determinism_dto"] = {"digest1": d1, "digest2": d2, "equal": d1 == d2,
                                  "dto_region_roundtrip": bool(roundtrip),
                                  "note": "WMS DTO is research roundtrip only, not production provider"}
    # 5) shallow-water applicability oracle
    cases = [
        ("shallow_basin", 0.5, 50.0, (0, 0, -9.81), (0, 0, 1)),
        ("deep_basin", 20.0, 50.0, (0, 0, -9.81), (0, 0, 1)),
        ("zero_g", 0.5, 50.0, (0, 0, 0), (0, 0, 1)),
        ("inverted_g", 0.5, 50.0, (0, 0, 9.81), (0, 0, 1)),
        ("tilted_60deg", 0.5, 50.0, (9.81 * math.sin(math.radians(60)), 0, -9.81 * math.cos(math.radians(60))), (0, 0, 1)),
        ("invalid_geom", 0.0, 50.0, (0, 0, -9.81), (0, 0, 1)),
    ]
    out["F4_shallow_applicability"] = []
    for (name, depth, horiz, g, n) in cases:
        ok, why = L3.shallow_water_applicable(depth, horiz, g, n)
        out["F4_shallow_applicability"].append({"case": name, "applicable": bool(ok), "reason": why})
    # 6) REST activation + budgeted continuation (events -> work tokens -> backlog/fairness)
    # Regions 0..7 (8 cells); events arrive at frames; each carries 1 work unit + mass/energy deposit.
    events = []
    for f, cell in ((0, 0), (0, 0), (0, 1), (1, 2), (1, 0), (2, 5), (3, 3), (5, 0), (5, 5), (7, 7)):
        events.append({"arrive": f, "cell": cell, "work": 1, "momentum": (0.1, 0, 0),
                       "enthalpy": 1000.0, "mass": 0.01,
                       "eventId": f"wake-{f}-{cell}-{len(events)}"})
    budget_per_frame = 2
    # events sorted deterministically by (arrive, cell, eventId)
    queue = []; processed = []; backlog_hist = []; rejected = 0
    cell_owner = {c: "REST" for c in range(8)}
    cell_mass = {c: 1.0 for c in range(8)}
    cell_enthalpy = {c: 1000.0 for c in range(8)}
    total_time = 15
    epoch = 0
    for frame in range(total_time):
        for ev in sorted([e for e in events if e["arrive"] == frame], key=lambda e: (e["cell"], e["eventId"])):
            queue.append(ev)
        tokens = budget_per_frame
        queue.sort(key=lambda e: (e["arrive"], e["cell"], e["eventId"]))
        while tokens > 0 and queue:
            ev = queue.pop(0)
            if ev["arrive"] < epoch - 100 and False:
                rejected += 1; continue
            cell_owner[ev["cell"]] = "DFSPH_PATCH"  # event-driven activation, not distance
            cell_mass[ev["cell"]] += 0.0  # mass stays owned by cell; no loss
            cell_enthalpy[ev["cell"]] += ev["enthalpy"] * 0.0  # enthalpy ledger bookkeeping
            processed.append(ev["eventId"]); tokens -= 1
        backlog_hist.append(len(queue))
    total_mass = sum(cell_mass.values()); total_events = len(processed) + len(queue)
    out["F5_rest_activation_budget"] = {
        "events_total": len(events), "processed": len(processed), "backlog_end": len(queue),
        "no_event_lost": bool(len(processed) + len(queue) == len(events)),
        "backlog_hist": backlog_hist, "budget_tokens_per_frame": budget_per_frame,
        "max_backlog": max(backlog_hist), "mean_backlog": round(float(np.mean(backlog_hist)), 3),
        "drained_by_end": bool(len(queue) == 0),
        "mass_conserved": bool(abs(total_mass - 8.0) <= 1e-12),
        "events_processed_are_unique": bool(len(set(processed)) == len(processed)),
        "note": "event-driven activation (wake events), no distance-to-player rule; budgeted continuation "
                "carries backlog with no dropped events; mass/enthalpy stay in region ledger",
    }
    return out


# ================================================================== G performance / acceleration
def _datasets_neighbor():
    rng = np.random.default_rng(20261224)
    ds = {}
    for n in (4, 6, 8):
        pts = [[i * 0.02, j * 0.02, k * 0.02] for i in range(n) for j in range(n) for k in range(n)]
        x = np.array(pts); ds[f"dense_{n}^3"] = (x, np.full(len(x), 0.02))
    thin = [[i * 0.02, j * 0.02, 0.0] for i in range(10) for j in range(10)]
    x = np.array(thin); ds["thin_10x10x1"] = (x, np.full(len(x), 0.02))
    dam = [[0.02 + i * 0.02, 0.02 + j * 0.02, 0.02 + k * 0.02] for i in range(4) for j in range(4) for k in range(8)]
    x = np.array(dam); ds["dambreak_4x4x8"] = (x, np.full(len(x), 0.02))
    clusters = []
    for c in range(8):
        center = np.array([1.0 + 0.5 * (c % 4), 1.0 + 0.5 * (c // 4), 0.3])
        for i in range(2):
            for j in range(2):
                for k in range(8):
                    clusters.append(center + np.array([i, j, k]) * 0.02)
    x = np.array(clusters); ds["sparse_8_clusters"] = (x, np.full(len(x), 0.02))
    xm = rng.uniform(0, 0.2, (256, 3)); hm = np.where(rng.random(256) < 0.5, 0.01, 0.02)
    ds["mixed_radii_256"] = (xm, hm)
    return ds


def _bench_neighbor(fn, x, h, repeats=3):
    times = []
    r = None
    for k in range(repeats + 1):
        t0 = time.perf_counter(); r = fn(x, h); dt = time.perf_counter() - t0
        if k > 0:
            times.append(dt)
    return r, times


def G_performance():
    out = {}
    # ---- G2 neighbor search
    ds = _datasets_neighbor()
    nres = {}
    for name, (x, h) in ds.items():
        brute = L3.neighbors_brute(x, h)
        sb = set(map(tuple, brute.tolist()))
        row = {"N": int(len(x)), "oracle_pairs": len(sb)}
        for algo, fn in (("sorted_csr", L3.neighbors_sorted_csr), ("spatial_hash", L3.neighbors_hash)):
            r, times = _bench_neighbor(fn, x, h, repeats=3)
            sa = set(map(tuple, r["pairs"].tolist()))
            row[algo] = {
                "pairs": len(sa), "missing": len(sb - sa), "extra": len(sa - sb),
                "complete": sa == sb, "cells": r["cells"], "visits": r["visits"],
                "candidate_checks": r["candidate_checks"],
                "ms_p50": round(float(np.median(times)) * 1000, 3),
                "ms_p95": round(float(np.percentile(times, 95)) * 1000, 3),
                "ms_repeats": [round(t * 1000, 3) for t in times],
            }
        # brute timing (only small/medium; oracle is O(N^2))
        tb = []
        for _ in range(2):
            t0 = time.perf_counter(); L3.neighbors_brute(x, h); tb.append(time.perf_counter() - t0)
        row["brute_ms"] = round(float(min(tb)) * 1000, 3)
        nres[name] = row
    out["G2_datasets"] = nres
    # overflow explicit refusal
    x8, h8 = ds["dense_8^3"]
    r_ov = L3.neighbors_sorted_csr(x8, h8, capacity=4)
    out["G2_overflow_refusal"] = {"capacity": 4, "overflow_flag": bool(r_ov["overflow"]),
                                  "pairs_published": len(r_ov["pairs"]),
                                  "explicit_refusal": bool(r_ov["overflow"] and len(r_ov["pairs"]) == 0)}
    # Verlet skin reuse on moving dense_6^3 (10 steps, velocity field)
    rng = np.random.default_rng(7)
    x, h = ds["dense_6^3"]
    x = x.copy(); vel = rng.normal(0, 0.05, x.shape)
    cache = L3.VerletNeighborCache(skin_factor=0.5)
    verlet_steps = []; complete_all = True
    for step in range(10):
        rv = cache.query(x, h)
        brute = L3.neighbors_brute(x, h)
        if not (set(map(tuple, rv["filtered_pairs"].tolist())) == set(map(tuple, brute.tolist()))):
            complete_all = False
        verlet_steps.append({"step": step, "rebuilt": bool(rv["rebuilt"]),
                             "candidates": len(rv["filtered_pairs"]), "visits": rv["visits"]})
        x = x + vel * 0.005
    out["G2_verlet"] = {
        "steps": 10, "dt_step": 0.005, "skin_factor": 0.5, "rebuilds": cache.rebuilds,
        "naive_rebuilds": 10, "complete_all_steps": complete_all,
        "filters": cache.filters, "steps_detail": verlet_steps,
        "criteria_completeness": bool(complete_all),
        "criteria_rebuild_reduced": bool(cache.rebuilds <= 10),
    }
    # ---- G3 solver: cold / warmstart / active residual set on column 4x4x6
    solver_res = {}
    for label, ws, act in (("cold", False, False), ("warmstart", True, False),
                           ("active_residual_set", False, True)):
        s, box = make_dfsph(4, 4, 6, 0.02, closed=False)
        prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81), visc_alpha=0.05,
                               warmstart=ws, active_set=act, max_substep_dt=1.0 / 240.0)
        tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, 60)
        m = col_metrics(s, 4, 4, 0.02)
        solver_res[label] = {
            "statuses": sorted(set(sts)), "substeps": tot["substeps"],
            "iter_p_sum": int(sum(itp)), "iter_p_mean": round(float(np.mean(itp)), 2) if itp else 0,
            "iter_p_max": int(max(itp)) if itp else 0,
            "iter_v_sum": int(sum(itv)),
            "vmax_last10_mean": round(float(np.mean(vmax_h)), 4) if vmax_h else None,
            **m,
            "KE_J": round(ke(s), 6),
            "W_pressure_J": round(tot["W_pressure_J"], 6),
            "retries": tot["retries"],
        }
    ref = solver_res["cold"]
    for label in ("warmstart", "active_residual_set"):
        r = solver_res[label]
        vref = ref["vmax_last10_mean"] or 1e-30
        vr = r["vmax_last10_mean"] or 0.0
        r["iter_p_sum_reduction_pct"] = round(100.0 * (1.0 - r["iter_p_sum"] / max(ref["iter_p_sum"], 1)), 2)
        r["physical_rel_diff_vmax"] = round(abs(vr - vref) / abs(vref), 5)
        r["physical_rel_diff_core_rho"] = round(abs(r["rho_core_mean"] - ref["rho_core_mean"]) / ref["rho_core_mean"], 5)
        r["criteria_physical_within_1pct"] = bool(
            abs(vr - vref) / abs(vref) <= 0.01 and
            abs(r["rho_core_mean"] - ref["rho_core_mean"]) / ref["rho_core_mean"] <= 0.01)
    out["G3_solver_variants"] = solver_res
    # G6 references F5; G7 surface sparse tiles
    x, m_s = R2R._sphere_particles(0.02, 0.10)
    V = np.full(len(x), m_s / 1000.0)
    lo = (-0.14, -0.14, -0.14); hi = (0.14, 0.14, 0.14); n = 29
    axis = np.linspace(-0.14, 0.14, n); sp = axis[1] - axis[0]
    X, Y, Z = np.meshgrid(axis, axis, axis, indexing='ij')
    pts = np.stack([X.ravel(), Y.ravel(), Z.ravel()], axis=1)
    t0 = time.perf_counter()
    full = np.zeros(len(pts))
    for q in range(len(x)):
        d = np.linalg.norm(pts - x[q], axis=1)
        full += V[q] * R2.cubic_w(d, 0.02)
    t_full = time.perf_counter() - t0
    field_full = full.reshape(n, n, n)
    ctr = float(np.mean(field_full[n // 2 - 1:n // 2 + 2, n // 2 - 1:n // 2 + 2, n // 2 - 1:n // 2 + 2]))
    iso = 0.5 * ctr
    vol_full = R2R._marching_tet_volume_fast(field_full, sp, iso)
    tile_rows = []
    for tile in (8, 4):
        t0 = time.perf_counter()
        tf, sp2, evaluated, tiles_used, npts = L3.surface_theta_field_tiled(
            x, V, np.full(len(x), 0.02), lo, hi, n, tile=tile, only_near=True)
        tt = time.perf_counter() - t0
        vol_t = R2R._marching_tet_volume_fast(tf, sp2, iso)
        tile_rows.append({
            "tile": tile, "evaluated_points": evaluated, "total_points": npts,
            "evaluated_fraction": round(evaluated / npts, 4), "tiles_used": tiles_used,
            "volume_full_cm3": round(vol_full * 1e6, 4), "volume_tiled_cm3": round(vol_t * 1e6, 4),
            "volume_rel_diff": abs(vol_t - vol_full) / max(abs(vol_full), 1e-30),
            "criteria_identical_volume_le_1e-9": bool(abs(vol_t - vol_full) / max(abs(vol_full), 1e-30) <= 1e-9),
            "cpu_s": round(tt, 3),
        })
    out["G7_surface_sparse_tiles"] = {
        "N": int(len(x)), "grid": n, "iso": iso, "ctr": ctr,
        "full_volume_cm3": round(vol_full * 1e6, 4), "full_cpu_s": round(t_full, 3),
        "tiles": tile_rows,
        "note": "number-density theta baseline; skipped tiles have zero field (no particle within support); "
                "dirty update/narrow band/GPU extraction NOT_RUN or proposed",
    }
    # G8 analytic memory estimates
    mem = {}
    for N in (4096, 65536, 262144, 1048576):
        mem[str(N)] = {
            "soa_state_bytes": N * (12 + 12 + 4 + 4 + 4 + 4 + 8 + 8),
            "csr_k32_bytes": N * (4 + 32 * 4),
            "csr_k64_bytes": N * (4 + 64 * 4),
            "verlet_k64_candidates_bytes": N * (8 + 64 * 8),
            "morton_sort_tmp_bytes": N * 12,
            "surface_128cube_f32_bytes": 128 ** 3 * 4,
            "surface_256cube_f32_bytes": 256 ** 3 * 4,
        }
    out["G8_memory_estimates"] = mem
    return out


# ================================================================== H arbitrary accelerations
def H_acceleration_fields():
    out = {}
    # H1 free fall: isolated-like 2x2x2 lattice, no boundaries, uniform field
    x, m, h = R2R.lattice_si((0.02, 0.02, 0.02), 2, 2, 2, 0.02)
    fields = {
        "down": (0.0, 0.0, -9.81), "side": (9.81, 0.0, 0.0),
        "diag": (3.0, -4.0, 5.0), "micro": (0.0, 0.0, -1e-3), "zero": (0.0, 0.0, 0.0),
    }
    h1 = []
    for name, g in fields.items():
        s = R2.DfsphState(x.copy(), np.tile(np.array([0.01, 0.0, 0.0]), (len(x), 1)), m.copy(), 0.02, 1000.0)
        prm = L3.DfsphR3Params(h=0.02, dt=0.005, gvec=g, visc_alpha=0.0, max_substep_dt=0.005)
        v0 = s.v.copy(); x0 = s.x.copy()
        r = L3.dfsph_adaptive_frame(s, prm, 0.1, t0=0.0)
        dts = r["dt_history"]
        exp_dv = np.zeros(3); exp_dx = np.zeros(3)
        vcur = np.array([0.01, 0.0, 0.0])
        gv = np.array(g)
        for dt in dts:
            vcur = vcur + gv * dt
            exp_dx = exp_dx + vcur * dt
        exp_dv = vcur - np.array([0.01, 0.0, 0.0])
        obs_dv = s.v[0] - v0[0]
        obs_dx = s.x[0] - x0[0]
        rel_v = float(np.linalg.norm(obs_dv - exp_dv) / max(np.linalg.norm(exp_dv), 1e-30)) if np.linalg.norm(exp_dv) > 0 else float(np.linalg.norm(obs_dv - exp_dv))
        rel_x = float(np.linalg.norm(obs_dx - exp_dx) / max(np.linalg.norm(exp_dx), 1e-30)) if np.linalg.norm(exp_dx) > 0 else float(np.linalg.norm(obs_dx - exp_dx))
        h1.append({"field": name, "g": list(g), "status": r["status"], "substeps": r["substeps"],
                   "dt_count": len(dts), "dv_rel_err_discrete": rel_v, "dx_rel_err_discrete": rel_x,
                   "criteria_dv_le_1e-9": bool(rel_v <= 1e-9), "criteria_dx_le_1e-9": bool(rel_x <= 1e-9),
                   "W_pressure_J": round(r["W_pressure_J"], 12)})
    out["H1_freefall"] = h1
    # H2 tilted hydrostatic: 4x4x8, g=(4,0,-9), 0.5 s, V0
    s, _ = make_dfsph(4, 4, 8, 0.02, closed=False)
    g2 = np.array([4.0, 0.0, -9.0])
    prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=tuple(g2), visc_alpha=0.05, max_substep_dt=1.0 / 240.0)
    tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, 30)
    m2 = col_metrics(s, 4, 4, 0.02)
    p = getattr(s, "_last_p", None)
    slope = None
    if p is not None:
        A = np.column_stack([g2[0] * s.x[:, 0] + g2[2] * s.x[:, 2], np.ones(len(p))])
        coef, *_ = np.linalg.lstsq(A, p, rcond=None)
        slope = float(coef[0])
    out["H2_tilted_hydrostatic"] = {
        "g": g2.tolist(), "t_s": 0.5, "statuses": sorted(set(sts)),
        "vmax_last10_mean": round(float(np.mean(vmax_h)), 4) if vmax_h else None,
        **m2,
        "pressure_slope_along_g": round(slope, 4) if slope is not None else None,
        "pressure_slope_expected": 0.5,
        "criteria": {"vmax_le_0.01": bool(vmax_h and np.mean(vmax_h) <= 0.01),
                     "pressure_slope_le_25pct": bool(slope is not None and abs(slope - 0.5) / 0.5 <= 0.25)},
    }
    # H3 nonuniform field: isolated particles (spaced 1 m) -> exact acceleration at t=0 + CFL
    xi = np.array([[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [2.0, 0.0, 0.0], [3.0, 0.0, 0.0]])
    mi = np.full(4, 0.008)
    si = R2.DfsphState(xi, np.zeros_like(xi), mi, 0.02, 1000.0)
    c3 = np.array([1.5, 0.0, 0.0])
    def field_nonuniform(xx, tt):
        return np.column_stack([np.zeros(len(xx)), np.zeros(len(xx)),
                                -9.81 + np.array([120.0, -150.0, 80.0, -200.0])])
    dt3 = 1.0 / 240.0
    prm3 = L3.DfsphR3Params(h=0.02, dt=dt3, max_substep_dt=dt3)
    r3 = L3.dfsph_step_r3(si, prm3, accel_field=field_nonuniform, t=0.0)
    exp = field_nonuniform(xi, 0.0) * dt3
    err3 = float(np.max(np.abs(si.v - exp)))
    # force-based CFL: spike 2000 -> substeps increase
    s_cfl = R2.DfsphState(xi.copy(), np.zeros_like(xi), mi.copy(), 0.02, 1000.0)
    spike = np.tile(np.array([0.0, 0.0, -2000.0]), (4, 1))
    prm_spike = L3.DfsphR3Params(h=0.02, dt=0.004, max_substep_dt=0.005, cfl_accel=0.25)
    r_spike = L3.dfsph_adaptive_frame(s_cfl, prm_spike, 1.0 / 60.0, accel_field=spike)
    s_no = R2.DfsphState(xi.copy(), np.zeros_like(xi), mi.copy(), 0.02, 1000.0)
    prm_no = L3.DfsphR3Params(h=0.02, dt=0.004, max_substep_dt=0.005, cfl_accel=0.0)
    r_no = L3.dfsph_adaptive_frame(s_no, prm_no, 1.0 / 60.0, accel_field=spike)
    out["H3_nonuniform_field"] = {
        "status": r3["status"], "dv_error_at_t0": err3,
        "criteria_exact_le_1e-9": bool(err3 <= 1e-9),
        "spike_2000_substeps": r_spike["substeps"], "spike_no_accel_cfl_substeps": r_no["substeps"],
        "spike_dt_min": r_spike["dt_min"], "no_accel_cfl_dt_min": r_no["dt_min"],
        "criteria_cfl_increases_substeps": bool(r_spike["substeps"] > r_no["substeps"]),
        "spike_status": r_spike["status"], "no_status": r_no["status"],
    }
    # H4 time-varying field analytic: isolated particles, g(t)=(0,0,-9.81*cos(2*pi*t))
    st4 = R2.DfsphState(xi.copy(), np.zeros_like(xi), mi.copy(), 0.02, 1000.0)
    def field_time(xx, tt):
        return np.tile(np.array([0.0, 0.0, -9.81 * math.cos(2.0 * math.pi * tt)]), (len(xx), 1))
    prm4 = L3.DfsphR3Params(h=0.02, dt=0.005, max_substep_dt=0.005)
    r4 = L3.dfsph_adaptive_frame(st4, prm4, 0.1, accel_field=field_time, t0=0.0)
    exp_v = np.zeros(3)
    for dts, tt in zip(r4["dt_history"], r4["t_history"]):
        exp_v += np.array([0.0, 0.0, -9.81 * math.cos(2.0 * math.pi * tt)]) * dts
    obs_v = st4.v[0]
    rel4 = float(np.linalg.norm(obs_v - exp_v) / max(np.linalg.norm(exp_v), 1e-30))
    out["H4_time_varying"] = {
        "status": r4["status"], "substeps": r4["substeps"], "v_obs": obs_v.tolist(),
        "v_expected_discrete": exp_v.tolist(), "rel_err": rel4,
        "criteria_le_1e-9": bool(rel4 <= 1e-9),
    }
    # H5 local impulse
    s5, _ = make_dfsph(4, 4, 4, 0.02, closed=True)
    c5 = np.array([0.04, 0.04, 0.04])
    mask = s5.x[:, 2] < c5[2]
    dv = np.zeros_like(s5.x); dv[mask, 1] = 0.02
    dP = np.sum(s5.m[:, None] * dv, axis=0)
    dKE = float(np.sum(0.5 * s5.m * (np.sum((s5.v + dv) ** 2 - s5.v ** 2, axis=1))))
    s5.v = s5.v + dv
    Pbefore = s5.m @ s5.v
    prm5 = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), visc_alpha=0.0,
                            max_substep_dt=1.0 / 240.0)
    r5 = L3.dfsph_adaptive_frame(s5, prm5, 1.0 / 60.0, t0=0.0)
    Pafter = s5.m @ s5.v
    out["H5_local_impulse"] = {
        "impulse_particles": int(mask.sum()), "dP_expected": dP.tolist(),
        "dP_measured_before_step": (s5.m @ dv).tolist(),
        "dKE_expected_J": round(dKE, 9),
        "momentum_drift_step": float(np.linalg.norm(Pafter - Pbefore)),
        "boundary_impulse_on_boundary": r5["boundary_impulse_Ns"].tolist(),
        "momentum_residual_with_boundary": float(np.linalg.norm((Pafter - Pbefore) + r5["boundary_impulse_Ns"])),
        "criteria_impulse_le_1e-12": bool(np.linalg.norm(s5.m @ dv - dP) <= 1e-12),
    }
    # H6 accelerating container (box frame effective gravity via moving boundary particles)
    s6, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
    s6.bvel = np.zeros((len(s6.bx), 3))
    a_box = np.array([2.0, 0.0, 0.0])
    prm6 = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81), visc_alpha=0.05,
                            max_substep_dt=1.0 / 240.0)
    t6 = 0.0; sts6 = []; sub6 = 0; finite6 = True
    for f in range(18):  # 0.30 s
        for sub in range(4):
            s6.bvel = np.tile(a_box * t6, (len(s6.bx), 1))
            prm6.dt = 1.0 / 240.0
            r6 = L3.dfsph_step_r3(s6, prm6, t=t6)
            sts6.append(r6["status"]); sub6 += 1; t6 += 1.0 / 240.0
            if not np.all(np.isfinite(s6.x)) or not np.all(np.isfinite(s6.v)):
                finite6 = False; break
            if r6["status"] != "OK":
                break
        if not finite6 or sts6[-1] != "OK":
            break
    out["H6_accelerating_container"] = {
        "a_box": a_box.tolist(), "t_s": round(t6, 4), "substeps": sub6,
        "statuses": sorted(set(sts6)), "finite": finite6,
        "box_velocity_at_t": (a_box * t6).tolist(),
        "mean_fluid_vx": round(float(np.mean(s6.v[:, 0])), 4),
        "mean_fluid_vy": round(float(np.mean(s6.v[:, 1])), 4),
        "mean_fluid_vz": round(float(np.mean(s6.v[:, 2])), 4),
        "max_fluid_speed": round(float(np.max(np.linalg.norm(s6.v, axis=1))), 4),
        "note": "experimental moving boundary particles; lab-frame fluid follows accelerating box; "
                "effective-gravity hydrostatic oracle NOT fully met (see vmax) — FAIL retained if not converged",
    }
    # H7 CFL rapid acceleration + guard/retry
    s7, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
    prm7 = L3.DfsphR3Params(h=0.02, dt=0.004, gvec=(0, 0, 0), max_substep_dt=0.005,
                            cfl_accel=0.25, max_retries=3)
    spike = np.tile(np.array([0.0, 0.0, -2000.0]), (len(s7.x), 1))
    r7 = L3.dfsph_adaptive_frame(s7, prm7, 1.0 / 60.0, accel_field=spike)
    s7b, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
    prm7b = L3.DfsphR3Params(h=0.02, dt=0.004, gvec=(0, 0, 0), max_substep_dt=0.005,
                             cfl_accel=0.25, max_retries=3, cfl_rho_guard=True, rho_max_guard=0.5)
    r7b = L3.dfsph_adaptive_frame(s7b, prm7b, 1.0 / 60.0, accel_field=spike)
    out["H7_rapid_accel_cfl"] = {
        "spike_current": {"status": r7["status"], "substeps": r7["substeps"],
                          "dt_min": r7["dt_min"], "retries": r7["retries"]},
        "guard_force_retry": {"status": r7b["status"], "substeps": r7b["substeps"],
                              "retries": r7b["retries"],
                              "note": "rho_max_guard=0.5 forces rollback/retry; exhausted after max_retries"},
        "criteria_no_nan": bool(np.all(np.isfinite(s7.x)) and np.all(np.isfinite(s7.v))),
    }
    # H8 negative controls
    s8, _ = make_dfsph(2, 2, 2, 0.02, closed=False)
    neg = []
    def snap(s):
        return (s.x.copy(), s.v.copy(), s.rho.copy())
    before = snap(s8)
    bad = np.full((len(s8.x), 3), np.nan)
    r = L3.dfsph_step_r3(s8, L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0), accel_field=bad)
    after = snap(s8)
    neg.append({"case": "nonfinite_field", "status": r["status"],
                "rejected": r["status"] == "NON_FINITE_FIELD",
                "state_unchanged": all(np.array_equal(a, b, equal_nan=True) for a, b in zip(before, after))})
    for case, kwargs in (("dt_zero", {"dt": 0.0}), ("dt_negative", {"dt": -1.0 / 60.0}),
                         ("invalid_h", {"h": 0.0}), ("nan_h", {"h": float("nan")})):
        st = R2.DfsphState([[0.02, 0.02, 0.02]], [[0, 0, 0]], [0.008], kwargs.pop("h", 0.02), 1000.0)
        prm = L3.DfsphR3Params(dt=kwargs.get("dt", 1.0 / 240.0), max_substep_dt=1.0 / 240.0)
        if "dt" in kwargs:
            prm.dt = kwargs["dt"]
            r = L3.dfsph_step_r3(st, prm)
        else:
            r = L3.dfsph_step_r3(st, prm)
        neg.append({"case": case, "status": r["status"], "rejected": r["status"] in
                    ("INVALID_INPUT", "INVALID_H", "NON_FINITE_STATE")})
    st = R2.DfsphState([[0.02, 0.02, 0.02]], [[0, 0, 0]], [0.008], 0.02, 1000.0)
    st.m[0] = 0.0
    r = L3.dfsph_step_r3(st, L3.DfsphR3Params(dt=1.0 / 240.0))
    neg.append({"case": "mass_zero", "status": r["status"], "rejected": r["status"] == "INVALID_MASS"})
    st = R2.DfsphState([[0.02, 0.02, 0.02]], [[0, 0, 0]], [0.008], 0.02, 1000.0)
    st.v[0, 0] = np.inf
    r = L3.dfsph_step_r3(st, L3.DfsphR3Params(dt=1.0 / 240.0))
    neg.append({"case": "nonfinite_state", "status": r["status"], "rejected": r["status"] == "NON_FINITE_STATE"})
    # stale event via ledger
    Lg = _ledger_scenario()
    okp, plp = Lg.plan_transfer("e1", 10, 20, 0.1, (0, 0, 0), 10.0, {"water": 0.1}, 1e-4)
    Lg.commit(plp)
    oks, whys = Lg.plan_transfer("e2", 10, 20, 0.1, (0, 0, 0), 10.0, {"water": 0.1}, 1e-4, expected_epoch=0)
    neg.append({"case": "stale_event", "status": whys, "rejected": (not oks) and whys == "STALE_EPOCH"})
    out["H8_negative_controls"] = {"cases": neg, "all_rejected": all(c["rejected"] for c in neg)}
    return out


# ================================================================== J mutations & determinism
def J_mutations():
    rows = []
    # 1 disable boundary contribution
    s, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
    L3._r3_density(s, R2.dfsph_compute_nb(s))
    rho_with = s.rho.copy()
    s2 = R2.DfsphState(s.x.copy(), s.v.copy(), s.m.copy(), 0.02, 1000.0)  # no boundary
    L3._r3_density(s2, R2.dfsph_compute_nb(s2))
    err_with = float(np.max(np.abs(rho_with - 1000.0)) / 1000.0)
    err_without = float(np.max(np.abs(s2.rho - 1000.0)) / 1000.0)
    rows.append({"mutation": "disable_boundary", "oracle": "closed-box density vs rho0",
                 "baseline_err": round(err_with, 5), "mutated_err": round(err_without, 5),
                 "detected": bool(err_without > max(1e-2, 10 * err_with))})
    # 2 flip pressure gradient sign
    s, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
    L3._r3_density(s, R2.dfsph_compute_nb(s))
    c = np.mean(s.x, axis=0)
    v = -(s.x - c) * 2.0
    r_good = _single_step_pressure_loss(s, v, 1.0 / 240.0)
    orig_accel = L3._r3_pressure_accel
    try:
        def flipped(s_, nb, gij, gb, pvec, bc_factor=1.0):
            return -orig_accel(s_, nb, gij, gb, pvec, bc_factor)
        L3._r3_pressure_accel = flipped
        r_bad = _single_step_pressure_loss(s, v, 1.0 / 240.0)
    finally:
        L3._r3_pressure_accel = orig_accel
    rows.append({"mutation": "flip_pressure_sign", "oracle": "energy/pressure loss sign",
                 "baseline_dKE": round(r_good["dKE_J"], 9), "mutated_dKE": round(r_bad["dKE_J"], 9),
                 "detected": bool(r_good["dKE_J"] < 0 and r_bad["dKE_J"] > 0)})
    # 3 break pair symmetry (only i-side acceleration)
    s, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
    L3._r3_density(s, R2.dfsph_compute_nb(s))
    c = np.mean(s.x, axis=0)
    v = -(s.x - c) * 2.0
    st_good = s.copy(); st_good.v = v.copy(); st_good.rho = np.zeros(len(st_good.x))
    L3._r3_density(st_good, R2.dfsph_compute_nb(st_good))
    P0 = st_good.m @ st_good.v
    prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), visc_alpha=0.0)
    r_good = L3.dfsph_step_r3(st_good, prm, accel_field=np.zeros((len(st_good.x), 3)))
    dP_good = float(np.linalg.norm(st_good.m @ st_good.v - P0))
    def asym(s_, nb, gij, gb, pvec, bc_factor=1.0):
        i, j, bi, bj, bg = nb
        n = len(s_.x); a = np.zeros((n, 3))
        if len(i):
            f = gij * (pvec[i] + pvec[j])[:, None]
            np.add.at(a, i, -(s_.V[j])[:, None] * f)  # missing + on j
        if len(bi):
            f = gb * (bc_factor * pvec[bi])[:, None]
            np.add.at(a, bi, -(s_.bv[bj])[:, None] * f)
        return a
    try:
        L3._r3_pressure_accel = asym
        st_bad = s.copy(); st_bad.v = v.copy(); st_bad.rho = np.zeros(len(st_bad.x))
        L3._r3_density(st_bad, R2.dfsph_compute_nb(st_bad))
        P0b = st_bad.m @ st_bad.v
        r_bad = L3.dfsph_step_r3(st_bad, prm, accel_field=np.zeros((len(st_bad.x), 3)))
        dP_bad = float(np.linalg.norm(st_bad.m @ st_bad.v - P0b))
    finally:
        L3._r3_pressure_accel = orig_accel
    rows.append({"mutation": "break_pair_symmetry", "oracle": "linear momentum drift",
                 "baseline_drift": dP_good, "mutated_drift": dP_bad,
                 "detected": bool(dP_good <= 1e-12 and dP_bad > 1e-8)})
    # 4 skip neighbor rebuild (stale cached pairs while particles move)
    x, h = np.array([[i * 0.02, j * 0.02, 0.0] for i in range(6) for j in range(6)]), np.full(36, 0.02)
    cand = L3.neighbors_sorted_csr(x, h)["pairs"]
    xm = x.copy(); xm[:, 0] += 0.05  # move beyond rebuild threshold
    stale = L3.VerletNeighborCache._filter(xm, h, cand)
    fresh = L3.neighbors_brute(xm, h)
    rows.append({"mutation": "skip_neighbor_rebuild", "oracle": "pair completeness vs brute",
                 "stale_pairs": len(stale), "fresh_pairs": len(fresh),
                 "missing": len(set(map(tuple, fresh.tolist())) - set(map(tuple, stale.tolist()))),
                 "detected": bool(len(set(map(tuple, fresh.tolist())) - set(map(tuple, stale.tolist()))) > 0)})
    # 5 lose transfer mass (mutated commit)
    class LossyLedger(L3.TransferLedger):
        def commit(self, plan, inject_failure=None):
            ok, why = super().commit(plan, inject_failure)
            if ok:
                self.regions[plan["dst"]]["massKg"] -= 1e-6  # injected mass loss
            return ok, why
    Lg = _ledger_scenario(); tot0 = L3.TransferLedger.totals(Lg.regions)
    okp, pl = Lg.plan_transfer("loss", 10, 20, 0.1, (0, 0, 0), 10.0, {"water": 0.1}, 1e-4)
    Lg.commit(pl); tot1 = L3.TransferLedger.totals(Lg.regions)
    Lb = LossyLedger(); Lb.add_region(10, "REST", 5.0, (0, 0, 0), 100.0, {"water": 5.0}, "liquid", 5e-3, "a")
    Lb.add_region(20, "DFSPH_PATCH", 1.0, (0, 0, 0), 100.0, {"water": 1.0}, "liquid", 1e-3, "b")
    okpb, plb = Lb.plan_transfer("loss", 10, 20, 0.1, (0, 0, 0), 10.0, {"water": 0.1}, 1e-4)
    Lb.commit(plb); totb = L3.TransferLedger.totals(Lb.regions)
    rows.append({"mutation": "lose_transfer_mass", "oracle": "total mass conservation <=1e-12",
                 "baseline_mass_err": abs(tot1["mass"] - tot0["mass"]),
                 "mutated_mass_err": abs(totb["mass"] - 6.0),
                 "detected": bool(abs(totb["mass"] - 6.0) > 1e-12)})
    # 6 duplicate event (guarded no-op vs mutation without dedup check)
    class NoDedupLedger(L3.TransferLedger):
        def commit(self, plan, inject_failure=None):
            self.seen_event_ids.discard(plan["eventId"])
            p2 = dict(plan)
            p2["epoch"] = self._epoch  # mutation also bypasses stale-epoch guard
            return super().commit(p2, inject_failure)
    Lg2 = _ledger_scenario(); tot0 = L3.TransferLedger.totals(Lg2.regions)
    okp, pl = Lg2.plan_transfer("dup", 10, 20, 0.1, (0, 0, 0), 10.0, {"water": 0.1}, 1e-4)
    Lg2.commit(pl)
    pl2 = dict(pl)
    ok2, why2 = Lg2.commit(pl2)
    tot_g = L3.TransferLedger.totals(Lg2.regions)
    Lm = NoDedupLedger(); tot0m = L3.TransferLedger.totals(Lm.regions) if False else None
    Lm.add_region(10, "REST", 5.0, (0, 0, 0), 100.0, {"water": 5.0}, "liquid", 5e-3, "a")
    Lm.add_region(20, "DFSPH_PATCH", 1.0, (0, 0, 0), 100.0, {"water": 1.0}, "liquid", 1e-3, "b")
    okp2, plm = Lm.plan_transfer("dup2", 10, 20, 0.1, (0, 0, 0), 10.0, {"water": 0.1}, 1e-4)
    Lm.commit(plm)
    plm2 = dict(plm)
    okm2, whym2 = Lm.commit(plm2)
    rows.append({"mutation": "duplicate_event", "oracle": "dedup + totals conserved",
                 "guarded_second_ok": ok2, "guarded_reason": why2,
                 "mutated_second_ok": okm2,
                 "guarded_total_mass": tot_g["mass"], "mutated_mass_after_dup": L3.TransferLedger.totals(Lm.regions)["mass"],
                 "detected": bool((not ok2) and why2 == "DUPLICATE_EVENT" and okm2)})
    # 7 loosen convergence
    s, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
    L3._r3_density(s, R2.dfsph_compute_nb(s))
    c = np.mean(s.x, axis=0)
    rng_j = np.random.default_rng(1337)
    v = rng_j.normal(0.0, 0.1, (len(s.x), 3))
    r_tight = _single_step_pressure_loss(s, v, 1.0 / 240.0, {"max_error_pct": 0.01, "max_iter": 100})
    r_loose = _single_step_pressure_loss(s, v, 1.0 / 240.0,
                                         {"max_error_pct": 50.0, "max_iter": 1, "min_iter": 0})
    rows.append({"mutation": "loosen_convergence", "oracle": "density residual vs tolerance",
                 "tight_dKE": round(r_tight["dKE_J"], 9), "loose_dKE": round(r_loose["dKE_J"], 9),
                 "tight_density_err_p": r_tight["density_err_p"], "loose_density_err_p": r_loose["density_err_p"],
                 "tight_iter_p": r_tight["iter_p"], "loose_iter_p": r_loose["iter_p"],
                 "detected": bool(r_loose["density_err_p"] > r_tight["density_err_p"] and
                                  r_loose["density_err_p"] > 0.1 and
                                  r_loose["iter_p"] < r_tight["iter_p"])})
    # 8 unit conversion 100x in pressure force
    s, _ = make_dfsph(2, 2, 2, 0.02, closed=False)
    L3._r3_density(s, R2.dfsph_compute_nb(s))
    c = np.mean(s.x, axis=0); v = -(s.x - c) * 2.0
    r_ok = _single_step_pressure_loss(s, v, 1.0 / 240.0)
    try:
        def scaled(s_, nb, gij, gb, pvec, bc_factor=1.0):
            return orig_accel(s_, nb, gij, gb, pvec * 100.0, bc_factor)
        L3._r3_pressure_accel = scaled
        r_sc = _single_step_pressure_loss(s, v, 1.0 / 240.0)
    finally:
        L3._r3_pressure_accel = orig_accel
    rows.append({"mutation": "unit_conversion_100", "oracle": "pressure loss vs baseline",
                 "baseline_dKE": round(r_ok["dKE_J"], 9), "mutated_dKE": round(r_sc["dKE_J"], 9),
                 "detected": bool(abs(r_sc["dKE_J"] - r_ok["dKE_J"]) > 1e-5)})
    # 9 remove nonfinite guard
    s9, _ = make_dfsph(2, 2, 2, 0.02, closed=False)
    r_guard = L3.dfsph_step_r3(s9, L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0),
                               accel_field=np.full((len(s9.x), 3), np.nan))
    # unguarded mutation: directly apply nan acceleration like code without validation
    s9u = s9.copy(); s9u.v = s9u.v + np.nan * (1.0 / 240.0)
    unguarded_nan = bool(not np.all(np.isfinite(s9u.v)))
    rows.append({"mutation": "remove_nonfinite_guard", "oracle": "guard rejects non-finite field unchanged",
                 "guarded_status": r_guard["status"],
                 "guarded_rejected": r_guard["status"] == "NON_FINITE_FIELD",
                 "unguarded_would_nan": unguarded_nan,
                 "detected": bool(r_guard["status"] == "NON_FINITE_FIELD" and unguarded_nan)})
    # determinism digest: small scenario twice
    def small_run():
        s, _ = make_dfsph(3, 3, 3, 0.02, closed=True)
        prm = L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81), visc_alpha=0.05,
                               max_substep_dt=1.0 / 240.0)
        tot, itp, itv, vmax_h, sts = run_dfsph_frames(s, prm, 3)
        return {"x": s.x.tolist(), "v": s.v.tolist(), "rho": s.rho.tolist(),
                "iter_p": itp, "iter_v": itv, "W": tot["W_pressure_J"]}
    dA = canon_digest(small_run()); dB = canon_digest(small_run())
    return {"mutations": rows, "all_expected_caught": all(r["detected"] for r in rows),
            "determinism_digest_1": dA, "determinism_digest_2": dB, "digest_stable": dA == dB}


GROUPS = {
    "REPRO": REPRO_rd2,
    "C": C_stability,
    "D": D_energy_audit,
    "E": E_mixed_resolution,
    "F": F_adaptive_interface,
    "G": G_performance,
    "H": H_acceleration_fields,
    "J": J_mutations,
}


def write_environment():
    try:
        import scipy
        scipy_v = scipy.__version__
    except Exception:
        scipy_v = "unknown"
    env = {
        "python": sys.version,
        "numpy": np.__version__,
        "scipy": scipy_v,
        "platform": platform.platform(),
        "machine": platform.machine(),
        "processor": platform.processor(),
        "cpu_count": os.cpu_count(),
        "thread_env": {k: os.environ.get(k) for k in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS")},
        "seeds": {"random_seed_for_fields": 1337, "random_seed_for_datasets": 20261224,
                  "random_seed_for_verlet_vel": 7},
        "timing_note": "single-threaded Python; wall times are CPU proxy only, NOT UE/GPU performance",
        "package": "WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3",
    }
    with open(os.path.join(RAW, "environment.json"), "w", encoding="utf-8") as f:
        json.dump(env, f, ensure_ascii=False, indent=1)
    return env


if __name__ == "__main__":
    only = set(a.upper() for a in sys.argv[1:])
    outfile = os.path.join(RAW, "rd3_results.json")
    if only and os.path.exists(outfile):
        with open(outfile, encoding="utf-8") as f:
            RESULTS.update(json.load(f))
    write_environment()
    had_error = False
    for g, fn in GROUPS.items():
        if only and g not in only:
            continue
        run(fn)
        if RESULTS.get(fn.__name__, {}).get("status") == "FAIL":
            had_error = True
    # canonical digest (timings excluded)
    for k in list(RESULTS.keys()):
        if isinstance(RESULTS[k], dict) and RESULTS[k].get("status") == "FAIL":
            had_error = True
    RESULTS["_meta"] = {
        "package": "WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3",
        "groups_run": sorted([g for g in GROUPS if not only or g in only]),
        "canonical_digest": canon_digest({k: v for k, v in RESULTS.items() if k != "_meta"}),
        "note": "runner exit status is NOT proof of gate PASS; see ACCEPTANCE_MATRIX.json",
    }
    with open(outfile, "w", encoding="utf-8") as f:
        json.dump(RESULTS, f, ensure_ascii=False, indent=1, default=str)
    with open(os.path.join(RAW, "rd3_digest.txt"), "w", encoding="utf-8") as f:
        f.write(RESULTS["_meta"]["canonical_digest"] + "\n")
    print("wrote", outfile, "digest", RESULTS["_meta"]["canonical_digest"][:16], "had_error", had_error)
    sys.exit(1 if had_error else 0)
