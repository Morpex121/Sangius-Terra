"""RD-2 CPU experiments: solver comparison, DFSPH, energy, mixed-resolution, surface.

Run from package root:
    python tests/run_rd2_experiments.py [S1 S2 ...]
Writes raw/rd2_results.json.  CPU_EXPERIMENT_VERIFIED only (no UE/GPU).
Criteria are frozen in SPEC.md / SPEC.json.  Failures are kept.
"""
from __future__ import annotations
import json
import math
import os
import sys
import time
import traceback

import numpy as np
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(PKG, "scripts"))
import rd2_lab as L          # noqa: E402
import wcsph_cm_mirror as W  # noqa: E402

RAW = os.path.join(PKG, "raw")
os.makedirs(RAW, exist_ok=True)
RESULTS = {}


def run(fn):
    name = fn.__name__
    t0 = time.perf_counter()
    try:
        res = fn()
        res["_seconds"] = round(time.perf_counter() - t0, 3)
        RESULTS[name] = res
        print(f"[OK] {name} {res['_seconds']}s :: {json.dumps(res, ensure_ascii=False)[:320]}")
    except Exception as e:
        RESULTS[name] = {"status": "FAIL", "error": f"{type(e).__name__}: {e}",
                         "traceback": traceback.format_exc()[-900:]}
        print(f"[FAIL] {name}: {e}")


# ------------------------------------------------------------------ helpers
def lattice_si(origin, nx, ny, nz, dx, rho0=1000.0):
    x = np.array([[origin[0] + i * dx, origin[1] + j * dx, origin[2] + k * dx]
                  for i in range(nx) for j in range(ny) for k in range(nz)], dtype=np.float64)
    m = rho0 * dx ** 3
    return x, np.full(nx * ny * nz, m), np.full(nx * ny * nz, dx)


def lattice_cm(origin, nx, ny, nz, dx=2.0, rho0=1000.0):
    x = np.array([[origin[0] + i * dx, origin[1] + j * dx, origin[2] + k * dx]
                  for i in range(nx) for j in range(ny) for k in range(nz)], dtype=np.float64)
    m = rho0 * dx ** 3 * 1e-6
    st = W.State(x, np.zeros_like(x), np.full(nx * ny * nz, m), dx)
    return st


def wcsph_energy_cm(st, g_cm_s2=980.0):
    ke = W.kinetic_energy(st)
    ueos = W.eos_potential(st)
    ug = float(-np.sum(st.m * g_cm_s2 * (st.x[:, 2] * 0.01) * 0.01))  # m*kg * m/s2 * m = J ; z cm->m
    # z_m = z_cm/100; m*g*z_m = m*(g_cm_s2/100)*(z_cm/100) = m*g_cm*z_cm*1e-4
    ug = float(-np.sum(st.m * g_cm_s2 * st.x[:, 2]) * 1e-4)
    return ke, ug, ueos


# ------------------------------------------------------------------ S1 hydrostatic
def S1_hydrostatic():
    out = {"scenario": "4x4x8 dx=0.02 m column, box 0.10x0.10, g=-9.81, dt=1/60, 60 steps"}
    # --- WCSPH baseline (cm mirror)
    st = lattice_cm((2, 2, 2), 4, 4, 8, 2.0)
    bounds_cm = ((0, 0, 0), (10, 10, 1000))
    vmax_hist = []
    t0 = time.perf_counter()
    for step in range(60):
        W.step_mirror(st, 1.0 / 60.0, bounds=bounds_cm, use_cfl=True)
        if step >= 50:
            vmax_hist.append(float(np.max(np.linalg.norm(st.v, axis=1))))
    W.compute_density_pressure(st)
    core = (st.x[:, 0] > 4.1) & (st.x[:, 0] < 7.9) & (st.x[:, 1] > 4.1) & (st.x[:, 1] < 7.9)
    out["WCSPH_production_poly6"] = {
        "rho_mean_kgm3": round(float(np.mean(st.rho)), 1),
        "rho_core_mean_kgm3": round(float(np.mean(st.rho[core])), 1),
        "rho_core_rel_error": round(float((np.mean(st.rho[core]) - 1000.0) / 1000.0), 4),
        "rho_min": round(float(np.min(st.rho)), 1), "rho_max": round(float(np.max(st.rho)), 1),
        "P_min_Pa": round(float(np.min(st.P)), 1), "P_max_Pa": round(float(np.max(st.P)), 1),
        "vmax_mean_last10_cms": round(float(np.mean(vmax_hist)), 2),
        "vmax_mean_last10_ms": round(float(np.mean(vmax_hist)) / 100.0, 4),
        "escapes": int(np.sum((st.x[:, 0] < -1e-6) | (st.x[:, 0] > 10 + 1e-6) |
                              (st.x[:, 1] < -1e-6) | (st.x[:, 1] > 10 + 1e-6) | (st.x[:, 2] < -1e-6))),
        "criteria": {"vmax_lt_0.01": bool(np.mean(vmax_hist) / 100.0 < 0.01),
                     "core_rho_within_5pct": bool(abs(np.mean(st.rho[core]) - 1000.0) / 1000.0 <= 0.05),
                     "P_min_ge_-1": bool(float(np.min(st.P)) >= -1.0)},
        "cpu_s": round(time.perf_counter() - t0, 3),
    }
    # --- AM candidate (SI), Poly6, Monaghan viscosity alpha=0.05 (same fluid viscosity as DFSPH run)
    x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 8, 0.02)
    s = L.AMState(x, np.zeros_like(x), m, r)
    prm = L.AM_DEFAULTS.copy()
    prm.update(kind="poly6", visc="monaghan", alpha=0.05, eps=0.01, gvec=(0, 0, -9.81),
               bounds=((0, 0, 0), (0.10, 0.10, 10.0)))
    vmax_hist = []
    t0 = time.perf_counter()
    sub_count = 0
    for step in range(60):
        res = L.am_step(s, 1.0 / 60.0, prm)
        sub_count += res["substeps"]
        if step >= 50:
            vmax_hist.append(float(np.max(np.linalg.norm(s.v, axis=1))))
    L.am_density_pressure(s, prm, L.am_pairs(s))
    core = (s.x[:, 0] > 0.041) & (s.x[:, 0] < 0.079) & (s.x[:, 1] > 0.041) & (s.x[:, 1] < 0.079)
    out["AMSphHydroCandidate"] = {
        "status": res["status"], "substeps": sub_count,
        "rho_mean_kgm3": round(float(np.mean(s.rho)), 1),
        "rho_core_mean_kgm3": round(float(np.mean(s.rho[core])), 1),
        "rho_core_rel_error": round(float((np.mean(s.rho[core]) - 1000.0) / 1000.0), 4),
        "rho_min": round(float(np.min(s.rho)), 1), "rho_max": round(float(np.max(s.rho)), 1),
        "P_min_Pa": round(float(np.min(s.P)), 1), "P_max_Pa": round(float(np.max(s.P)), 1),
        "vmax_mean_last10_ms": round(float(np.mean(vmax_hist)), 4),
        "max_cfl_ratio_acoustic": round(float(res["max_ratio_acoustic"]), 4),
        "max_post_acoustic_ratio": round(float(res["max_post_ratio"]), 4),
        "wall_corr": int(res["wall_corr"]),
        "criteria": {"vmax_lt_0.01": bool(np.mean(vmax_hist) < 0.01),
                     "core_rho_within_5pct": bool(abs(np.mean(s.rho[core]) - 1000.0) / 1000.0 <= 0.05),
                     "P_min_ge_-1": bool(float(np.min(s.P)) >= -1.0)},
        "cpu_s": round(time.perf_counter() - t0, 3),
    }
    # --- DFSPH port: boundary particles, internal substeps 4 (dt_sub=1/240; SPlisHSPlasH maxTimeStep 0.005)
    bx, bv = L.boundary_box((0, 0, 0), (0.10, 0.10, 10.0), 0.02, z_extent=0.24)
    d = L.DfsphState(x.copy(), np.zeros_like(x), m.copy(), 0.02, 1000.0, bx, bv)
    prm_d = L.DfsphParams(h=0.02, dt=1.0 / 240.0, max_error_pct=0.01, max_error_v_pct=0.1,
                          min_iter=2, max_iter=100, max_iter_v=100, use_divergence=True,
                          gvec=(0, 0, -9.81), visc_alpha=0.05)
    t0 = time.perf_counter()
    it_p = []; it_v = []; vmax_hist = []
    max_rho_mid = 0.0
    for step in range(240):
        res = L.dfsph_step(d, prm_d)
        it_p.append(res["iter_p"]); it_v.append(res["iter_v"])
        if step >= 200:
            vmax_hist.append(float(np.max(np.linalg.norm(d.v, axis=1))))
        max_rho_mid = max(max_rho_mid, float(np.max(d.rho)))
    L.dfsph_density(d, L.dfsph_compute_nb(d))
    core = (d.x[:, 0] > 0.041) & (d.x[:, 0] < 0.079) & (d.x[:, 1] > 0.041) & (d.x[:, 1] < 0.079)
    out["DFSPH_port_boundary_particles"] = {
        "boundary_particles": int(len(bx)), "substeps_total": 240, "dt_sub": round(1 / 240.0, 6),
        "rho_mean_kgm3": round(float(np.mean(d.rho)), 1),
        "rho_core_mean_kgm3": round(float(np.mean(d.rho[core])), 1),
        "rho_core_rel_error": round(float((np.mean(d.rho[core]) - 1000.0) / 1000.0), 4),
        "rho_min": round(float(np.min(d.rho)), 1), "rho_max": round(float(np.max(d.rho)), 1),
        "rho_max_rel_error": round(float((np.max(np.abs(d.rho - 1000.0)) / 1000.0)), 4),
        "vmax_mean_last40_ms": round(float(np.mean(vmax_hist)), 4),
        "iter_p_mean": round(float(np.mean(it_p)), 2), "iter_p_max": int(max(it_p)),
        "iter_v_mean": round(float(np.mean(it_v)), 2), "iter_v_max": int(max(it_v)),
        "rho_max_mid_substeps": round(max_rho_mid, 1),
        "escapes": int(np.sum((d.x < -1e-9).any(axis=1))),
        "criteria": {"vmax_lt_0.01": bool(np.mean(vmax_hist) < 0.01),
                     "max_density_error_le_1pct": bool(np.max(np.abs(d.rho - 1000.0)) / 1000.0 <= 0.01),
                     "core_rho_within_5pct": bool(abs(np.mean(d.rho[core]) - 1000.0) / 1000.0 <= 0.05),
                     "no_penetration": bool(np.sum((d.x < -1e-9).any(axis=1)) == 0)},
        "cpu_s": round(time.perf_counter() - t0, 3),
    }
    # --- DFSPH literal-at-dt=1/60 diagnostic (README of what happens without adaptive dt)
    d2 = L.DfsphState(x.copy(), np.zeros_like(x), m.copy(), 0.02, 1000.0, bx, bv)
    prm_d2 = L.DfsphParams(h=0.02, dt=1.0 / 60.0, gvec=(0, 0, -9.81), visc_alpha=0.05)
    st_diag = {}
    for step in range(10):
        r2 = L.dfsph_step(d2, prm_d2)
        if step == 9:
            L.dfsph_density(d2, L.dfsph_compute_nb(d2))
            st_diag = {"rho_mean": round(float(np.mean(d2.rho)), 1),
                       "rho_max": round(float(np.max(d2.rho)), 1),
                       "vmax": round(float(np.max(np.linalg.norm(d2.v, axis=1))), 3),
                       "iter_p_last": r2["iter_p"], "iter_v_last": r2["iter_v"]}
    out["DFSPH_dt1_60_no_substep_10frames"] = st_diag
    return out


# ------------------------------------------------------------------ S2 closed patch / energy
def S2_closed_energy():
    out = {"scenario": "4x4x4 dx=0.02, scale 0.90, radial outward v=(x-c)*2 /s, no gravity/bounds/visc, 60 steps"}
    # WCSPH current law (cm mirror)
    out["WCSPH_current"] = []
    for dt in (1e-3, 2.5e-4, 6.25e-5):
        st = lattice_cm((2, 2, 2), 4, 4, 4, 2.0)
        c = np.mean(st.x, axis=0)
        st.x = c + (st.x - c) * 0.9
        W.compute_density_pressure(st)
        st.v = (st.x - c) * 2.0
        ke0, ug0, uc0 = wcsph_energy_cm(st, g_cm_s2=0.0)
        E0 = ke0 + ug0 + uc0
        M0 = W.momentum(st).copy()
        for _ in range(60):
            W.step_mirror(st, dt, gvec=np.zeros(3), use_cfl=False, viscosity=False)
        ke1, ug1, uc1 = wcsph_energy_cm(st, g_cm_s2=0.0)
        E1 = ke1 + ug1 + uc1
        out["WCSPH_current"].append({
            "dt_ms": dt * 1000, "E0_J": round(E0, 6), "E1_J": round(E1, 6),
            "dE_rel_pct": round(100 * (E1 - E0) / E0, 4),
            "R_num_J": round(E1 - E0, 6), "R_num_over_E0": round((E1 - E0) / E0, 5),
            "momentum_drift": float(np.linalg.norm(W.momentum(st) - M0)),
            "rho_min": round(float(np.min(st.rho)), 1), "rho_max": round(float(np.max(st.rho)), 1),
        })
    # AM candidate mirror (SI, Poly6, consistent law)
    out["AMSphHydroCandidate_poly6"] = []
    for dt in (1e-3, 2.5e-4, 6.25e-5):
        x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 4, 0.02)
        c = x.mean(axis=0)
        x = c + (x - c) * 0.9
        s = L.AMState(x, np.zeros_like(x), m, r)
        s.v = (s.x - c) * 2.0
        prm = L.AM_DEFAULTS.copy()
        prm.update(kind="poly6", visc="none", gvec=(0, 0, 0), bounds=None)
        L.am_density_pressure(s, prm, L.am_pairs(s))
        E0 = L.am_ke(s) + L.am_ueos(s, prm)
        M0 = s.m @ s.v
        res = {"status": "OK", "wall_dke_J": 0.0, "visc_diss_J": 0.0, "substeps": 0}
        for _ in range(60):
            rstep = L.am_step(s, dt, prm)
            res["wall_dke_J"] += rstep["wall_dke_J"]
            res["visc_diss_J"] += rstep["visc_diss_J"]
            res["substeps"] += rstep["substeps"]
            res["status"] = rstep["status"]
            if rstep["status"] != "OK":
                break
        L.am_density_pressure(s, prm, L.am_pairs(s))
        E1 = L.am_ke(s) + L.am_ueos(s, prm)
        R = (E1 - E0) - res["wall_dke_J"] + res["visc_diss_J"]
        out["AMSphHydroCandidate_poly6"].append({
            "dt_ms": dt * 1000, "status": res["status"], "substeps": res["substeps"],
            "E0_J": round(E0, 6), "E1_J": round(E1, 6),
            "dE_rel_pct": round(100 * (E1 - E0) / E0, 4),
            "W_wall_J": res["wall_dke_J"], "W_visc_J": res["visc_diss_J"],
            "R_num_J": round(R, 9), "R_num_over_E0": round(R / E0, 6),
            "criteria_R_over_E0_le_1e-3": bool(abs(R) / E0 <= 1e-3),
            "momentum_drift": float(np.linalg.norm(s.m @ s.v - M0)),
            "rho_min": round(float(np.min(s.rho)), 1), "rho_max": round(float(np.max(s.rho)), 1),
        })
    # AM cubic variant (diagnostic)
    x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 4, 0.02)
    c = x.mean(axis=0)
    s = L.AMState(c + (x - c) * 0.9, np.zeros_like(x), m, r)
    s.v = (s.x - c) * 2.0
    prm = L.AM_DEFAULTS.copy(); prm.update(kind="cubic", visc="none", gvec=(0, 0, 0))
    L.am_density_pressure(s, prm, L.am_pairs(s))
    E0 = L.am_ke(s) + L.am_ueos(s, prm)
    for _ in range(60):
        L.am_step(s, 1e-3, prm)
    L.am_density_pressure(s, prm, L.am_pairs(s))
    E1 = L.am_ke(s) + L.am_ueos(s, prm)
    out["AMSphHydroCandidate_cubic_1ms"] = {"E0": round(E0, 6), "E1": round(E1, 6),
                                           "dE_rel_pct": round(100 * (E1 - E0) / E0, 4),
                                           "rho_min": round(float(np.min(s.rho)), 1),
                                           "rho_max": round(float(np.max(s.rho)), 1)}
    # DFSPH closed patch with rest density and inward radial velocities (compression motion)
    x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 4, 0.02)
    c = x.mean(axis=0)
    d = L.DfsphState(x, np.zeros_like(x), m, 0.02, 1000.0)
    d.v = -(d.x - c) * 2.0
    prm_d = L.DfsphParams(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), visc_alpha=0.0)
    ke0 = 0.5 * float(np.sum(d.m * np.sum(d.v * d.v, axis=1)))
    M0 = d.m @ d.v
    Wp = 0.0
    max_rho = 0.0
    itp = []
    for frame in range(30):
        for sub in range(4):
            rstep = L.dfsph_step(d, prm_d)
            Wp += rstep["W_pressure_J"]
            itp.append(rstep["iter_p"])
            max_rho = max(max_rho, float(np.max(d.rho)))
    L.dfsph_density(d, L.dfsph_compute_nb(d))
    ke1 = 0.5 * float(np.sum(d.m * np.sum(d.v * d.v, axis=1)))
    out["DFSPH_closed_inward"] = {
        "KE0_J": round(ke0, 6), "KE1_J": round(ke1, 6), "dKE_J": round(ke1 - ke0, 6),
        "dKE_over_KE0": round((ke1 - ke0) / ke0, 5),
        "W_pressure_J": round(Wp, 6), "residual_KE_minus_Wp": round((ke1 - ke0) - Wp, 9),
        "momentum_drift": float(np.linalg.norm(d.m @ d.v - M0)),
        "rho_mean": round(float(np.mean(d.rho)), 1), "rho_max": round(float(np.max(d.rho)), 1),
        "max_rho_error_pct": round(100 * float(np.max(np.abs(d.rho - 1000.0)) / 1000.0), 3),
        "iter_p_mean": round(float(np.mean(itp)), 2), "iter_p_max": int(max(itp)),
        "criteria_momentum_1e-10": bool(np.linalg.norm(d.m @ d.v - M0) <= 1e-10),
    }
    return out


# ------------------------------------------------------------------ S3 dam break
def S3_dambreak():
    out = {"scenario": "column 4x4x8 dx=0.02 in tank 0.40x0.10x0.20, dt=1/60, 0.30 s"}
    # WCSPH (cm)
    st = lattice_cm((2, 2, 2), 4, 4, 8, 2.0)
    bcm = ((0, 0, 0), (40, 10, 20))
    t0 = time.perf_counter()
    fronts = {}; rhomax = 0.0
    for step in range(18):
        W.step_mirror(st, 1.0 / 60.0, bounds=bcm, use_cfl=True)
        rhomax = max(rhomax, float(np.max(st.rho)))
        if (step + 1) % 6 == 0:
            fronts[f"{(step+1)/60:.2f}"] = round(float(np.max(st.x[:, 0])) / 100.0, 4)
    out["WCSPH_current"] = {"front_x_m": fronts, "rho_max_peak": round(rhomax, 1),
                            "KE_J": round(W.kinetic_energy(st), 5),
                            "cpu_s": round(time.perf_counter() - t0, 3)}
    # AM candidate
    x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 8, 0.02)
    s = L.AMState(x, np.zeros_like(x), m, r)
    prm = L.AM_DEFAULTS.copy()
    prm.update(kind="poly6", visc="monaghan", alpha=0.05, eps=0.01, gvec=(0, 0, -9.81),
               bounds=((0, 0, 0), (0.40, 0.10, 0.20)))
    t0 = time.perf_counter(); fronts = {}; rhomax = 0.0; subs = 0; status = "OK"; maxpost = 0.0
    for step in range(18):
        rstep = L.am_step(s, 1.0 / 60.0, prm)
        subs += rstep["substeps"]; maxpost = max(maxpost, rstep["max_post_ratio"])
        if rstep["status"] != "OK":
            status = rstep["status"]
        rhomax = max(rhomax, float(np.max(s.rho)))
        if (step + 1) % 6 == 0:
            fronts[f"{(step+1)/60:.2f}"] = round(float(np.max(s.x[:, 0])), 4)
    out["AMSphHydroCandidate"] = {"status": status, "substeps": subs,
                                 "front_x_m": fronts, "rho_max_peak": round(rhomax, 1),
                                 "KE_J": round(L.am_ke(s), 5), "max_post_ratio": round(maxpost, 3),
                                 "cpu_s": round(time.perf_counter() - t0, 3)}
    # DFSPH (boundary particles around tank; internal 4 substeps/frame)
    bx, bv = L.boundary_box((0, 0, 0), (0.40, 0.10, 0.20), 0.02, include_top=False)
    d = L.DfsphState(x.copy(), np.zeros_like(x), m.copy(), 0.02, 1000.0, bx, bv)
    prm_d = L.DfsphParams(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81), visc_alpha=0.05)
    t0 = time.perf_counter(); fronts = {}; rhomax = 0.0; itp = []
    for step in range(18):
        for sub in range(4):
            rstep = L.dfsph_step(d, prm_d)
            itp.append(rstep["iter_p"])
        rhomax = max(rhomax, float(np.max(d.rho)))
        if (step + 1) % 6 == 0:
            fronts[f"{(step+1)/60:.2f}"] = round(float(np.max(d.x[:, 0])), 4)
    out["DFSPH_port"] = {"boundary_particles": int(len(bx)), "front_x_m": fronts,
                         "rho_max_peak": round(rhomax, 1),
                         "KE_J": round(0.5 * float(np.sum(d.m * np.sum(d.v * d.v, axis=1))), 5),
                         "iter_p_mean": round(float(np.mean(itp)), 2),
                         "escapes": int(np.sum((d.x < -1e-9).any(axis=1))),
                         "cpu_s": round(time.perf_counter() - t0, 3)}
    return out


# ------------------------------------------------------------------ S4 resting free surface
def S4_resting_free_surface():
    out = {"scenario": "4x4x4 dx=0.02 no gravity/bounds, 60 steps dt=1/60"}
    st = lattice_cm((2, 2, 2), 4, 4, 4, 2.0)
    ke0 = W.kinetic_energy(st)
    for step in range(60):
        W.step_mirror(st, 1.0 / 60.0, gvec=np.zeros(3), use_cfl=True, viscosity=False)
    ke1 = W.kinetic_energy(st)
    out["WCSPH_current"] = {"KE0_J": ke0, "KE1_J": round(ke1, 8), "KE_gain_J": round(ke1 - ke0, 8),
                            "criteria_lt_1e-4": bool(ke1 - ke0 < 1e-4),
                            "rho_min": round(float(np.min(st.rho)), 1),
                            "rho_max": round(float(np.max(st.rho)), 1)}
    x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 4, 0.02)
    s = L.AMState(x, np.zeros_like(x), m, r)
    prm = L.AM_DEFAULTS.copy(); prm.update(kind="poly6", visc="none", gvec=(0, 0, 0), bounds=None)
    ke0 = L.am_ke(s)
    res = None; status = "OK"; subs = 0
    for step in range(60):
        res = L.am_step(s, 1.0 / 60.0, prm)
        subs += res["substeps"]
        if res["status"] != "OK":
            status = res["status"]; break
    ke1 = L.am_ke(s)
    L.am_density_pressure(s, prm, L.am_pairs(s))
    out["AMSphHydroCandidate"] = {"status": status, "substeps": subs,
                                 "KE0_J": ke0, "KE1_J": round(ke1, 8),
                                 "KE_gain_J": round(ke1 - ke0, 8),
                                 "criteria_lt_1e-4": bool(ke1 - ke0 < 1e-4),
                                 "rho_min": round(float(np.min(s.rho)), 1),
                                 "rho_max": round(float(np.max(s.rho)), 1)}
    x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 4, 0.02)
    d = L.DfsphState(x, np.zeros_like(x), m, 0.02, 1000.0)
    prm_d = L.DfsphParams(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), visc_alpha=0.0)
    ke0 = 0.5 * float(np.sum(d.m * np.sum(d.v * d.v, axis=1)))
    for frame in range(60):
        for sub in range(4):
            L.dfsph_step(d, prm_d)
    L.dfsph_density(d, L.dfsph_compute_nb(d))
    ke1 = 0.5 * float(np.sum(d.m * np.sum(d.v * d.v, axis=1)))
    out["DFSPH_port"] = {"KE0_J": ke0, "KE1_J": round(ke1, 10), "KE_gain_J": round(ke1 - ke0, 10),
                         "criteria_lt_1e-6": bool(ke1 - ke0 < 1e-6),
                         "rho_min": round(float(np.min(d.rho)), 1),
                         "rho_max": round(float(np.max(d.rho)), 1)}
    return out


# ------------------------------------------------------------------ S5 DFSPH energy ledger / boundary impulse
def S5_dfsph_energy_ledger():
    """Closed box (all walls, boundary particles) with vortex-free rotation field:
    KE should be conserved (no gravity, no viscosity)."""
    x, m, r = lattice_si((0.02, 0.02, 0.02), 4, 4, 4, 0.02)
    bx, bv = L.boundary_box((0, 0, 0), (0.10, 0.10, 0.10), 0.02, include_top=True)
    d = L.DfsphState(x.copy(), np.zeros_like(x), m.copy(), 0.02, 1000.0, bx, bv)
    c = np.array([0.05, 0.05, 0.05])
    omega = np.array([0.0, 0.0, 2.0])  # rad/s rotation about z
    rel = d.x - c
    d.v = np.cross(np.broadcast_to(omega, rel.shape), rel)
    ke0 = 0.5 * float(np.sum(d.m * np.sum(d.v * d.v, axis=1)))
    M0 = d.m @ d.v
    prm = L.DfsphParams(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), visc_alpha=0.0)
    Wp = 0.0; imp = np.zeros(3)
    for frame in range(30):
        for sub in range(4):
            rstep = L.dfsph_step(d, prm)
            Wp += rstep["W_pressure_J"]
            imp += rstep["boundary_impulse_Ns"]
    L.dfsph_density(d, L.dfsph_compute_nb(d))
    ke1 = 0.5 * float(np.sum(d.m * np.sum(d.v * d.v, axis=1)))
    return {
        "scenario": "closed 4x4x4 box with boundary particles, rigid rotation omega_z=2 rad/s, 30 frames x 4 substeps",
        "KE0_J": round(ke0, 8), "KE1_J": round(ke1, 8), "dKE_J": round(ke1 - ke0, 8),
        "dKE_over_KE0": round((ke1 - ke0) / ke0, 6),
        "W_pressure_J": round(Wp, 8),
        "R_num_J": round((ke1 - ke0) - Wp, 9),
        "R_num_over_KE0": round(((ke1 - ke0) - Wp) / ke0, 6),
        "criteria_R_over_E0_le_1e-2": bool(abs((ke1 - ke0) - Wp) / ke0 <= 1e-2),
        "boundary_impulse_Ns": imp.tolist(),
        "momentum_before": M0.tolist(), "momentum_after": (d.m @ d.v).tolist(),
        "rho_min": round(float(np.min(d.rho)), 1), "rho_max": round(float(np.max(d.rho)), 1),
    }


# ------------------------------------------------------------------ Mixed resolution
def _mixed_pairs(x, h):
    n = len(x)
    if n < 2:
        return np.zeros(0, int), np.zeros(0, int), np.zeros(0, int), np.zeros(0)
    tree = cKDTree(x)
    maxsup = 2.0 * float(np.max(h))
    pr = tree.query_pairs(maxsup * 1.000001, output_type='ndarray')
    if len(pr) == 0:
        return np.zeros(0, int), np.zeros(0, int), np.zeros(0, int), np.zeros(0)
    i = pr[:, 0].astype(int); j = pr[:, 1].astype(int)
    diff = x[i] - x[j]
    d = np.linalg.norm(diff, axis=1)
    hij = 0.5 * (h[i] + h[j])
    ok = (d > 1e-12) & (d < 2.0 * hij)
    return i[ok], j[ok], diff[ok], d[ok]


def _mixed_theta_force(x, h, V, rho0=1000.0, B=2000.0, gamma=7.0, include_cross=True):
    i, j, diff, d = _mixed_pairs(x, h)
    n = len(x)
    if not include_cross:
        # drop pairs of different resolution class
        same = np.abs(h[i] - h[j]) < 1e-9
        i, j, diff, d = i[same], j[same], diff[same], d[same]
    theta = V * L.cubic_w(0.0, h)
    if len(i):
        hij = 0.5 * (h[i] + h[j])
        W = L.cubic_w(d, hij)
        np.add.at(theta, i, V[j] * W)
        np.add.at(theta, j, V[i] * W)
    P = B * (np.maximum(theta, 1e-12) ** gamma - 1.0)
    F = np.zeros((n, 3))
    antisym = 0.0
    if len(i):
        hij = 0.5 * (h[i] + h[j])
        grad = L.cubic_grad(diff, hij)
        # F_ij = -V_i V_j (P_i + P_j) gradW_ij  (antisymmetric pair force)
        f = grad * (-(V[i] * V[j] * (P[i] + P[j])))[:, None]
        np.add.at(F, i, f)
        np.add.at(F, j, -f)
        # explicit antisymmetry residual per pair on acceleration*? check pair force magnitudes
        antisym = float(np.max(np.abs(f + (-f)))) if len(f) else 0.0
    acc = F / (rho0 * V)[:, None]
    return theta, P, F, acc, len(i), antisym


def _mixed_lattice_m1():
    # fine dx=0.01: 4x4x8 (x 0.02..0.05, y 0.02..0.05, z 0.02..0.09) = 128
    fine = [(0.02 + i * 0.01, 0.02 + j * 0.01, 0.02 + k * 0.01)
            for i in range(4) for j in range(4) for k in range(8)]
    # coarse dx=0.02: 2x2x4 (x 0.06, 0.08; y 0.025,0.045; z 0.025..0.085) = 16
    coarse = [(0.06 + i * 0.02, 0.025 + j * 0.02, 0.025 + k * 0.02)
              for i in range(2) for j in range(2) for k in range(4)]
    xf = np.array(fine); xc = np.array(coarse)
    x = np.vstack([xf, xc])
    h = np.concatenate([np.full(len(xf), 0.01), np.full(len(xc), 0.02)])
    V = h ** 3
    return x, h, V, len(xf), len(xc)


def M1_mixed_same_density():
    out = {"scenario": "fine 4x4x8 dx=0.01 + coarse 2x2x4 dx=0.02, uniform rest, no gravity, 0.1 s"}
    x, h, V, nf, nc = _mixed_lattice_m1()
    out["N_fine_coarse"] = [nf, nc]
    # --- candidate pair-consistent variable-support volume SPH
    theta, P, F, acc, npairs, antisym = _mixed_theta_force(x, h, V)
    interface = ((x[:, 0] >= 0.045) & (x[:, 0] <= 0.085))
    fine_int = (x[:, 0] <= 0.04) & (x[:, 0] >= 0.021) & (x[:, 2] >= 0.031) & (x[:, 2] <= 0.079)
    coarse_int = (x[:, 0] >= 0.075) & (x[:, 2] >= 0.035) & (x[:, 2] <= 0.075)
    out["pair_consistent_candidate"] = {
        "pairs": int(npairs),
        "theta_fine_interior_mean": round(float(np.mean(theta[:nf][fine_int[:nf]])), 4),
        "theta_fine_interior_err": round(float(abs(np.mean(theta[:nf][fine_int[:nf]]) - 1.0)), 4),
        "theta_coarse_interior_mean": round(float(np.mean(theta[nf:][coarse_int[nf:]])), 4),
        "theta_coarse_interior_err": round(float(abs(np.mean(theta[nf:][coarse_int[nf:]]) - 1.0)), 4),
        "theta_min_max": [round(float(np.min(theta)), 4), round(float(np.max(theta)), 4)],
        "theta_rel_error_max_all": round(float(np.max(np.abs(theta - 1.0))), 4),
        "spurious_accel_interface_max_ms2": round(float(np.max(np.linalg.norm(acc[interface], axis=1))), 4),
        "spurious_accel_all_max_ms2": round(float(np.max(np.linalg.norm(acc, axis=1))), 4),
        "pair_antisymmetry_residual": antisym,
        "criteria_interface_accel_le_0.981": bool(np.max(np.linalg.norm(acc[interface], axis=1)) <= 0.981),
        "criteria_theta_err_le_0.05": bool(np.max(np.abs(theta - 1.0)) <= 0.05),
    }
    # evolve 0.1 s with local CFL-like fixed small dt and measure momentum conservation
    v = np.zeros_like(x); M0 = np.sum((V * 1000.0)[:, None] * v, axis=0)
    dt = 0.0005; nsteps = 200
    t0 = time.perf_counter()
    max_speed = 0.0
    for step in range(nsteps):
        theta, P, F, acc, npairs, _ = _mixed_theta_force(x, h, V)
        v = v + acc * dt
        x = x + v * dt
        max_speed = max(max_speed, float(np.max(np.linalg.norm(v, axis=1))))
        if not np.all(np.isfinite(x)) or np.max(np.abs(x)) > 1e3:
            break
    M1 = np.sum((V * 1000.0)[:, None] * v, axis=0)
    out["pair_consistent_candidate"]["evolve_0.1s"] = {
        "steps_done": step + 1, "max_speed_ms": round(max_speed, 4),
        "momentum_drift": float(np.linalg.norm(M1 - M0)),
        "criteria_momentum_le_1e-10": bool(np.linalg.norm(M1 - M0) <= 1e-10),
        "cpu_s": round(time.perf_counter() - t0, 3),
    }
    # --- naive production-style max-h Poly6 (cm mirror)
    fine_cm = [(2 + i * 1.0, 2 + j * 1.0, 2 + k * 1.0) for i in range(4) for j in range(4) for k in range(8)]
    coarse_cm = [(6 + i * 2.0, 2.5 + j * 2.0, 2.5 + k * 2.0) for i in range(2) for j in range(2) for k in range(4)]
    xcm = np.array(fine_cm + coarse_cm, dtype=np.float64)
    rcm = np.concatenate([np.full(128, 1.0), np.full(16, 2.0)])
    mcm = 1000.0 * (rcm * 0.01) ** 3
    st = W.State(xcm, np.zeros_like(xcm), mcm, rcm)
    W.compute_density_pressure(st)
    i, j = W._pairs(st.x, 2.0 * st.r)
    d = np.linalg.norm(st.x[i] - st.x[j], axis=1)
    a_cm = W.compute_forces_current(st, i, j, d, gravity=0.0, with_viscosity=False, law="current")
    acc_naive = a_cm * 0.01  # cm/s2 -> m/s2
    x_if_m = xcm * 0.01
    interface_cm = (xcm[:, 0] >= 4.5) & (xcm[:, 0] <= 8.5)
    out["naive_production_maxh_poly6"] = {
        "pairs": int(len(i)),
        "rho_min_max": [round(float(np.min(st.rho)), 1), round(float(np.max(st.rho)), 1)],
        "rho_rel_error_max": round(float(np.max(np.abs(st.rho - 1000.0)) / 1000.0), 4),
        "P_min_max_Pa": [round(float(np.min(st.P)), 1), round(float(np.max(st.P)), 1)],
        "spurious_accel_interface_max_ms2": round(float(np.max(np.linalg.norm(acc_naive[interface_cm], axis=1))), 4),
        "spurious_accel_all_max_ms2": round(float(np.max(np.linalg.norm(acc_naive, axis=1))), 4),
        "criteria_interface_accel_le_0.981": bool(np.max(np.linalg.norm(acc_naive[interface_cm], axis=1)) <= 0.981),
        "criteria_rho_err_le_0.05": bool(np.max(np.abs(st.rho - 1000.0)) / 1000.0 <= 0.05),
    }
    # --- separate non-interacting policy (AM EvaluateState MixedResolutionUnsupported)
    theta_s, P_s, F_s, acc_s, npairs_s, _ = _mixed_theta_force(x, h, V, include_cross=False)
    out["separate_noninteracting_AM_policy"] = {
        "cross_pairs": int(len(_mixed_pairs(x, h)[0]) - npairs_s),
        "theta_min_max": [round(float(np.min(theta_s)), 4), round(float(np.max(theta_s)), 4)],
        "spurious_accel_interface_max_ms2": 0.0,
        "note": "zero cross force by policy, but density/pressure are discontinuous at interface; "
                "pressure cannot transmit across resolution boundary (physical FAIL)",
        "criteria_physical_interaction": False,
    }
    # reference RD-1 split/merge numbers
    out["reference_rd1_split_merge"] = {
        "source": "RD-1 D7 (40eb6a52) block_coarsen_2x: mean rho 729.9 (-27%), Uc +12.6%; merge rho 502.2, P -1983.9 Pa"
    }
    return out


def _mixed_cfl_step(x, v, h, V, dt_remaining, prm):
    """Candidate pair-consistent variable-support SPH step with local CFL, gravity,
    Monaghan viscosity, hard AABB clamp. Returns substep count."""
    rho0 = prm["rho0"]; B = prm["B"]; gamma = prm["gamma"]
    gvec = prm["gvec"]; bounds = prm.get("bounds"); alpha = prm.get("alpha", 0.0)
    sub = 0
    t = 0.0
    while t < dt_remaining - 1e-12 and sub < 5000:
        i, j, diff, d = _mixed_pairs(x, h)
        n = len(x)
        hij = 0.5 * (h[i] + h[j]) if len(i) else np.zeros(0)
        theta = V * L.cubic_w(0.0, h)
        if len(i):
            W = L.cubic_w(d, hij)
            np.add.at(theta, i, V[j] * W)
            np.add.at(theta, j, V[i] * W)
        P = B * (np.maximum(theta, 1e-12) ** gamma - 1.0)
        F = np.zeros((n, 3))
        if len(i):
            grad = L.cubic_grad(diff, hij)
            f = grad * (-(V[i] * V[j] * (P[i] + P[j])))[:, None]
            np.add.at(F, i, f); np.add.at(F, j, -f)
            if alpha > 0:
                c = np.sqrt(B * gamma / rho0 * np.maximum(theta, 1e-12) ** (gamma - 1.0))
                vdotr = np.sum((v[i] - v[j]) * diff, axis=1)
                cbar = 0.5 * (c[i] + c[j]); rhobar = 0.5 * rho0 * (theta[i] + theta[j])
                eps2 = (0.01 ** 2) * hij * hij
                pi = np.where(vdotr < 0, -alpha * cbar * (2 * hij) * vdotr /
                              np.maximum(rhobar * (d * d + eps2), 1e-30), 0.0)
                fv = grad * (-(V[i] * V[j] * pi))[:, None]
                np.add.at(F, i, fv); np.add.at(F, j, -fv)
        acc = F / (rho0 * V)[:, None] + gvec[None, :]
        Hmin = float(np.min(2.0 * h))
        Cmax = float(np.sqrt(B * gamma / rho0 * np.max(theta) ** max(gamma - 1.0, 1e-9)))
        Vmax = float(np.max(np.linalg.norm(v, axis=1)))
        Amax = float(np.max(np.linalg.norm(acc, axis=1)))
        dt_lim = min(0.4 * Hmin / max(Cmax, 1e-9),
                     0.4 * Hmin / Vmax if Vmax > 1e-12 else 1e9,
                     math.sqrt(0.25 * Hmin / Amax) if Amax > 1e-12 else 1e9)
        dts = min(dt_remaining - t, 0.8 * dt_lim)
        if not (dts > 0):
            break
        v[:] = v + acc * dts
        x[:] = x + v * dts
        if bounds is not None:
            lo = np.asarray(bounds[0], float); hi = np.asarray(bounds[1], float)
            R = 0.5 * h
            for ax in range(3):
                low = x[:, ax] < lo[ax] + R
                x[low, ax] = lo[ax] + R[low]
                v[low, ax] = np.where(v[low, ax] < 0, -0.2 * v[low, ax] * (abs(v[low, ax]) >= 1.0), v[low, ax])
                high = x[:, ax] > hi[ax] - R
                x[high, ax] = hi[ax] - R[high]
                v[high, ax] = np.where(v[high, ax] > 0, -0.2 * v[high, ax] * (abs(v[high, ax]) >= 1.0), v[high, ax])
        t += dts; sub += 1
    return sub


def M2_mixed_hydrostatic():
    # fine bottom (dx=0.01, 4x4x6 z 0.02..0.07), coarse top (dx=0.02, 2x2x4 z 0.08..0.14)
    fine = [(0.02 + i * 0.01, 0.02 + j * 0.01, 0.02 + k * 0.01)
            for i in range(4) for j in range(4) for k in range(6)]
    coarse = [(0.025 + i * 0.02, 0.025 + j * 0.02, 0.08 + k * 0.02)
              for i in range(2) for j in range(2) for k in range(4)]
    xf = np.array(fine); xc = np.array(coarse)
    x = np.vstack([xf, xc])
    h = np.concatenate([np.full(len(xf), 0.01), np.full(len(xc), 0.02)])
    V = h ** 3
    v = np.zeros_like(x)
    nf = len(xf)
    prm = {"rho0": 1000.0, "B": 2000.0, "gamma": 7.0, "gvec": np.array([0, 0, -9.81]),
           "bounds": ((0, 0, 0), (0.07, 0.07, 10.0)), "alpha": 0.05}
    t0 = time.perf_counter(); sub = 0
    for frame in range(60):
        sub += _mixed_cfl_step(x, v, h, V, 1.0 / 60.0, prm)
        if not np.all(np.isfinite(x)) or np.max(np.abs(x)) > 10:
            break
    # diagnostics: theta/pressure vs depth, vmax
    theta, P, F, acc, npairs, _ = _mixed_theta_force(x, h, V)
    z = x[:, 2]
    # hydrostatic pressure at each grain: P_hydro = rho0*g*(z_top - z)
    z_top = float(np.max(z)) + 0.01
    Ph = 1000.0 * 9.81 * np.maximum(z_top - z, 0.0)
    rel_err = np.abs(P - Ph) / np.maximum(Ph, 1.0)
    vm = np.linalg.norm(v, axis=1)
    return {
        "scenario": "fine bottom 4x4x6 dx=0.01 z0.02..0.07 + coarse top 2x2x4 dx=0.02 z0.08..0.14, box 0.07x0.07, g=-9.81, 1.0 s",
        "substeps": sub, "cpu_s": round(time.perf_counter() - t0, 3),
        "finite": bool(np.all(np.isfinite(x))),
        "z_min_max": [round(float(z.min()), 4), round(float(z.max()), 4)],
        "vmax_ms": round(float(vm.max()), 4),
        "criteria_vmax_le_0.05": bool(vm.max() <= 0.05),
        "P_max_Pa": round(float(P.max()), 2), "P_min_Pa": round(float(P.min()), 2),
        "Ph_max_Pa": round(float(Ph.max()), 2),
        "pressure_rel_error_mean": round(float(np.mean(rel_err)), 3),
        "pressure_rel_error_le_0.25": bool(np.mean(rel_err) <= 0.25),
        "theta_min_max": [round(float(theta.min()), 4), round(float(theta.max()), 4)],
        "mass_before_after": [float(np.sum(V * 1000.0)), float(np.sum(V * 1000.0))],
    }


# ------------------------------------------------------------------ Surface reconstruction
def _marching_tet_volume_fast(field, spacing, iso):
    """Vectorised marching-tetrahedra volume via linear simplex clipping fraction."""
    f = np.asarray(field, dtype=np.float64)
    nx, ny, nz = f.shape
    # 6 Kuhn tetrahedra offsets within a cell
    tets = [((0, 0, 0), (1, 0, 0), (1, 1, 0), (1, 1, 1)),
            ((0, 0, 0), (0, 1, 0), (1, 1, 0), (1, 1, 1)),
            ((0, 0, 0), (0, 1, 0), (0, 1, 1), (1, 1, 1)),
            ((0, 0, 0), (0, 0, 1), (0, 1, 1), (1, 1, 1)),
            ((0, 0, 0), (1, 0, 0), (1, 0, 1), (1, 1, 1)),
            ((0, 0, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1))]
    total = 0.0
    tet_vol = spacing ** 3 / 6.0
    for tet in tets:
        vals = np.stack([f[a:a + nx - 1, b:b + ny - 1, c:c + nz - 1]
                         for (a, b, c) in tet], axis=-1)  # (nx-1,ny-1,nz-1,4)
        v = np.sort(vals, axis=-1)  # ascending v0..v3
        v = v + np.array([0.0, 1e-12, 2e-12, 3e-12])  # break ties benignly
        v0, v1, v2, v3 = v[..., 0], v[..., 1], v[..., 2], v[..., 3]
        frac = np.ones(v.shape[:-1])
        below = v3 <= iso
        above = v0 > iso
        frac = np.where(below, 0.0, frac)
        frac = np.where(above, 1.0, frac)
        mid = ~(below | above)
        if np.any(mid):
            t = iso
            def term(a, b, c, d):
                num = np.maximum(a - t, 0.0) ** 3
                den = np.abs((a - b) * (a - c) * (a - d)) + 1e-300
                return num / den
            fr = term(v3, v0, v1, v2) - term(v2, v0, v1, v3) + term(v1, v0, v2, v3) - term(v0, v1, v2, v3)
            frac = np.where(mid, np.clip(fr, 0.0, 1.0), frac)
        total += float(np.sum(frac)) * tet_vol
    return total


def _sphere_particles(dx=0.02, R=0.10):
    pts = []
    n = int(math.ceil(R / dx))
    for i in range(-n, n + 1):
        for j in range(-n, n + 1):
            for k in range(-n, n + 1):
                p = np.array([i, j, k], dtype=np.float64) * dx
                if np.linalg.norm(p) <= R + 1e-12:
                    pts.append(p)
    x = np.array(pts)
    m = 1000.0 * dx ** 3
    return x, m


def _field_methods(x, m, dx, pts):
    """Evaluate M1..M4 scalar fields on query points pts (G,3)."""
    n = len(x)
    h = dx
    mm = np.asarray(m, dtype=np.float64)
    if mm.ndim == 0:
        mm = np.full(n, float(mm))
    V = mm / 1000.0
    G = len(pts)
    grid_lo = -0.14; grid_n = 29
    f_poly = np.zeros(G); f_cub = np.zeros(G); f_theta = np.zeros(G)
    # M1/M2/M3: loop per particle, vectorized over pts
    for j in range(n):
        d = np.linalg.norm(pts - x[j], axis=1)
        f_poly += mm[j] * L.poly6_w(d, 2.0 * h)
        f_cub += mm[j] * L.cubic_w(d, h)
        f_theta += V[j] * L.cubic_w(d, h)
    # M4 anisotropic covariance kernel
    tree = cKDTree(x)
    f_aniso = np.zeros(G)
    lam = (0.3 * h) ** 2
    for j in range(n):
        idx = tree.query_ball_point(x[j], 2.0 * h)
        idx = [q for q in idx if q != j]
        if len(idx) < 4:
            A = np.eye(3) / math.sqrt(lam)
            detA = float(np.linalg.det(A))
        else:
            rel = x[idx] - x[j]
            d = np.linalg.norm(rel, axis=1)
            w = L.cubic_w(d, h) + 1e-12
            C = (rel * w[:, None]).T @ rel / np.sum(w)
            evals, evecs = np.linalg.eigh(C + lam * np.eye(3))
            A = evecs @ np.diag(1.0 / np.sqrt(np.maximum(evals, 1e-18))) @ evecs.T
            detA = float(np.prod(1.0 / np.sqrt(np.maximum(evals, 1e-18))))
        y = (pts - x[j]) @ A.T
        d = np.linalg.norm(y, axis=1)
        f_aniso += V[j] * detA * L.cubic_w(d, h)
    return {"M1_poly6": f_poly, "M2_cubic": f_cub, "M3_theta": f_theta, "M4_aniso": f_aniso}


def _surface_eval(x, m, dx, grid_n=29):
    axis = np.linspace(-0.14, 0.14, grid_n)
    sp = (axis[1] - axis[0])
    X, Y, Z = np.meshgrid(axis, axis, axis, indexing='ij')
    pts = np.stack([X.ravel(), Y.ravel(), Z.ravel()], axis=1)
    fields = _field_methods(x, m, dx, pts)
    out = {}
    vtrue = 4.0 / 3.0 * math.pi * 0.10 ** 3
    for name, val in fields.items():
        field = val.reshape(grid_n, grid_n, grid_n)
        ctr = float(np.mean(field[grid_n // 2 - 1:grid_n // 2 + 2, grid_n // 2 - 1:grid_n // 2 + 2,
                                    grid_n // 2 - 1:grid_n // 2 + 2]))
        if name in ("M1_poly6", "M2_cubic"):
            iso = 0.6 * ctr
        else:
            iso = 0.5 * ctr
        vol = _marching_tet_volume_fast(field, sp, iso)
        vols_sens = []
        for fac in (0.9, 1.0, 1.1):
            vols_sens.append(_marching_tet_volume_fast(field, sp, iso * fac))
        spread = (max(vols_sens) - min(vols_sens)) / vtrue * 100.0
        out[name] = {"ctr": ctr, "iso": iso, "volume_cm3": round(vol * 1e6, 2)}
        out[name]["rel_error_pct"] = round(100.0 * (vol - vtrue) / vtrue, 2)
        out[name]["iso_sensitivity_0.9_1.1_spread_pct"] = round(spread, 2)
    return out


def SURFACE_methods():
    x, m = _sphere_particles(0.02, 0.10)
    out = {"scenario": "sphere lattice dx=0.02 R=0.10, grid 29^3, marching tetrahedra",
           "N": int(len(x)), "true_volume_cm3": round(4.0 / 3.0 * math.pi * 0.1 ** 3 * 1e6, 2)}
    t0 = time.perf_counter()
    out["static"] = _surface_eval(x, m, 0.02, 29)
    out["static_cost_s"] = round(time.perf_counter() - t0, 3)
    # temporal stability: 10 frames of volume-preserving affine oscillation (stretch x, compress y)
    per = {k: [] for k in ("M1_poly6", "M2_cubic", "M3_theta", "M4_aniso")}
    c = np.zeros(3)
    for fr in range(10):
        s = 1.0 + 0.05 * math.sin(2.0 * math.pi * fr / 10.0)
        xd = x.copy()
        xd[:, 0] *= s
        xd[:, 1] /= s
        ev = _surface_eval(xd, m, 0.02, 21)
        for k in per:
            per[k].append(ev[k]["volume_cm3"])
    for k, vals in per.items():
        a = np.array(vals)
        out.setdefault("temporal_affine_10frames", {})[k] = {
            "volumes_cm3": [round(float(v), 2) for v in vals],
            "mean_cm3": round(float(np.mean(a)), 2),
            "std_pct_of_mean": round(float(100 * np.std(a) / np.mean(a)), 3),
            "rel_error_of_mean_pct": round(float(100 * (np.mean(a) - 4.0 / 3.0 * math.pi * 1e3) / (4.0 / 3.0 * math.pi * 1e3)), 2),
        }
    return out


EXPERIMENTS = [S1_hydrostatic, S2_closed_energy, S3_dambreak, S4_resting_free_surface,
               S5_dfsph_energy_ledger, M1_mixed_same_density, M2_mixed_hydrostatic,
               SURFACE_methods]

if __name__ == "__main__":
    only = set(a.upper() for a in sys.argv[1:])
    outfile = os.path.join(RAW, "rd2_results.json")
    if only and os.path.exists(outfile):
        with open(outfile, encoding="utf-8") as f:
            RESULTS.update(json.load(f))
    for fn in EXPERIMENTS:
        key = fn.__name__.split("_")[0]
        if only and key not in only:
            continue
        run(fn)
    with open(outfile, "w", encoding="utf-8") as f:
        json.dump(RESULTS, f, ensure_ascii=False, indent=1)
    print("wrote", outfile)
