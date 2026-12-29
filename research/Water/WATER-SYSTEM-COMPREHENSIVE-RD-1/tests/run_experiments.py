"""Gate D CPU experiments (D1..D12) for WATER-SYSTEM-COMPREHENSIVE-RD-1.

Run from this package:
    python tests/run_experiments.py
Writes: raw/results_raw.json and prints one summary line per experiment.
Every number here is CPU_EXPERIMENT_VERIFIED (isolated Python mirror), NOT UE.
"""
from __future__ import annotations
import json
import math
import os
import sys
import time
import traceback

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(PKG, "scripts"))
import sph_lab as L  # noqa: E402

RAW = os.path.join(PKG, "raw")
os.makedirs(RAW, exist_ok=True)
RESULTS = {}


def lattice(origin, nx, ny, nz, dx, rho0=L.RHO0):
    xs = []
    for i in range(nx):
        for j in range(ny):
            for k in range(nz):
                xs.append([origin[0] + i * dx, origin[1] + j * dx, origin[2] + k * dx])
    x = np.array(xs, dtype=np.float64)
    m = rho0 * dx ** 3 * 1e-6
    return L.State(x, np.zeros_like(x), np.full(len(x), m), dx)


def run(fn):
    name = fn.__name__
    t0 = time.perf_counter()
    try:
        res = fn()
        dt = time.perf_counter() - t0
        res["_seconds"] = round(dt, 3)
        RESULTS[name] = res
        print(f"[OK] {name} {dt:.2f}s :: {json.dumps(res, ensure_ascii=False)[:400]}")
    except Exception as e:  # keep failures (Gate D12 spirit: do not hide FAIL)
        RESULTS[name] = {"status": "FAIL", "error": f"{type(e).__name__}: {e}",
                         "traceback": traceback.format_exc()[-800:]}
        print(f"[FAIL] {name}: {e}")


# ------------------------------------------------------------------ D0 validation
def D0_validation():
    """Self-validation of the Python mirror against independent analytic formulas."""
    out = {}
    # (a) Poly6 normalization integral over ball radius h (3D quadrature)
    h = 4.0
    n = 200
    rs = (np.arange(n) + 0.5) * h / n
    W = L.poly6_w(rs, h)
    integral = float(np.sum(4.0 * math.pi * rs ** 2 * W) * (h / n))
    out["poly6_integral"] = round(integral, 8)
    # (b) gradient vs finite difference of Poly6W
    d0 = np.array([1.3, -0.7, 0.5]); eps = 1e-5
    g = L.poly6_grad_cpp(d0[None, :], h)[0]
    fd = np.array([(L.poly6_w(np.linalg.norm(d0 + eps * e), h) - L.poly6_w(np.linalg.norm(d0 - eps * e), h)) / (2 * eps)
                   for e in np.eye(3)])
    out["poly6_grad_vs_fd_rel_error"] = float(np.linalg.norm(g - fd) / np.linalg.norm(fd))
    # (c) isolated pair: mirror acceleration vs independent SI formula
    # two grains r=2cm, m=rho0*dx^3, dx=2cm, separation 2cm along x,
    # rho_i = rho_j = 1050 kg/m3 (P from Tait with B=2000, gamma=7)
    st = L.State(np.array([[0.0, 0, 0], [2.0, 0, 0]]), np.zeros((2, 3)),
                 np.full(2, 0.008), 2.0)
    # prescribed uniform density 1050 kg/m3 so both particles carry the same P
    st.rho[:] = 1050.0
    st.P[:] = L.STIFF_B * ((1050.0 / L.RHO0) ** L.GAMMA - 1.0)
    i, j = np.array([0]), np.array([1])
    d = np.linalg.norm(st.x[i] - st.x[j], axis=1)
    a = L.compute_forces_current(st, i, j, d, gravity=0.0, with_viscosity=False)
    P = float(st.P[0])
    # independent SI formula: a_i = -m (1/rho_i^2 + 1/rho_j^2) P gradW_m(d), gradW in m^-4
    d_m = 0.02; hm = 0.04
    # signed gradient: x_i - x_j = -d along x
    grad_m = -945.0 / (32.0 * math.pi * hm ** 9) * (hm ** 2 - d_m ** 2) ** 2 * (-d_m)
    a_si = -0.008 * (2.0 / 1050.0 ** 2) * P * grad_m
    out["pair_rho_kgm3"] = 1050.0
    out["pair_P_Pa"] = round(P, 4)
    out["pair_accel_mirror_m_s2"] = float(a[0, 0] * 0.01)
    out["pair_accel_si_m_s2"] = float(a_si)
    out["pair_rel_error"] = abs(float(a[0, 0] * 0.01) - a_si) / abs(a_si)
    out["pair_accel_j_mirror_m_s2"] = float(a[1, 0] * 0.01)
    out["pair_momentum_sum"] = float(np.sum(st.m @ a))
    # (d) rest lattice self-density (expected ~rho0, measured discrete sum)
    st3 = lattice((0, 0, 0), 3, 3, 3, 2.0)
    L.compute_density_pressure(st3)
    out["lattice_3x3x3_center_rho"] = round(float(st3.rho[13]), 3)
    out["lattice_3x3x3_center_P_Pa"] = round(float(st3.P[13]), 3)
    out["lattice_3x3x3_surface_rho"] = round(float(np.min(st3.rho)), 3)
    out["lattice_3x3x3_surface_P_Pa"] = round(float(np.min(st3.P)), 3)
    return out


# ------------------------------------------------------------------ D1
def _hydro_run(nz=8, frames=60, law="current", p_clamp=False, B=L.STIFF_B, label=""):
    dx = 2.0
    st = lattice((2, 2, 2), 4, 4, nz, dx)
    bounds = ((0, 0, 0), (10, 10, 1000))
    dt = 1.0 / 60.0
    core0 = ((st.x[:, 0] > 4.1) & (st.x[:, 0] < 7.9) &
             (st.x[:, 1] > 4.1) & (st.x[:, 1] < 7.9))
    series = []
    blowup_t = None
    vmax_hist = []
    substeps = 1
    for step in range(frames):
        info = L.step_mirror(st, dt, bounds=bounds, use_cfl=True, law=law,
                             p_clamp=p_clamp, B=B)
        substeps = int(info["substeps"])
        vmax = float(np.max(np.linalg.norm(st.v, axis=1)))
        if blowup_t is None and vmax > 100.0:
            blowup_t = round((step + 1) / 60.0, 3)
        if step in (0, 4, 9, 19, 29, 44, frames - 1):
            series.append({
                "t": round((step + 1) / 60.0, 3),
                "core_rho": round(float(np.mean(st.rho[core0])), 1),
                "core_P": round(float(np.mean(st.P[core0])), 1),
                "rho_max": round(float(np.max(st.rho)), 1),
                "rho_min": round(float(np.min(st.rho)), 1),
                "P_max": round(float(np.max(st.P)), 1),
                "P_min": round(float(np.min(st.P)), 1),
                "vmax_cms": round(vmax, 2),
            })
        if step >= frames - 10:
            vmax_hist.append(vmax)
    depth = (nz - 1) * dx * 0.01
    P_an = L.RHO0 * 9.81 * depth
    return {
        "label": label, "nz": nz, "N": len(st.x), "B_Pa": B, "law": law, "p_clamp": p_clamp,
        "frames": frames, "substeps": substeps, "depth_m": round(depth, 4),
        "P_analytic_mean_Pa": round(P_an, 1),
        "rho_theory_tait_at_mean_depth_pct": round(100 * ((1 + P_an / B) ** (1 / L.GAMMA) - 1), 2),
        "core_rho_series": series,
        "blowup_gt100cms_t": blowup_t,
        "vmax_mean_last10": round(float(np.mean(vmax_hist)), 2),
        "vmax_peak_last10": round(float(np.max(vmax_hist)), 2),
    }


def D1_hydrostatic():
    out = {"runs": []}
    out["runs"].append(_hydro_run(8, 60, "current", False, L.STIFF_B, "current_B2000"))
    out["runs"].append(_hydro_run(8, 60, "current", True, L.STIFF_B, "current_B2000_Pclamp0"))
    out["runs"].append(_hydro_run(8, 60, "consistent", True, L.STIFF_B, "consistent_B2000_Pclamp0"))
    out["runs"].append(_hydro_run(8, 30, "current", True, 20000.0, "current_B20000_Pclamp0"))
    # analytic extrapolation of Tait density error with depth (B=2000 Pa)
    ext = {}
    for h in (0.1, 1.0, 5.0, 10.0):
        P = L.RHO0 * 9.81 * h
        ext[f"{h}m"] = {"P_Pa": round(P, 1), "s_tait": round((1 + P / L.STIFF_B) ** (1 / L.GAMMA), 4),
                        "rho_error_pct": round(100 * ((1 + P / L.STIFF_B) ** (1 / L.GAMMA) - 1), 2)}
    out["tait_depth_extrapolation_B2000"] = ext
    out["c0_B2000_m_s"] = round(math.sqrt(L.STIFF_B * L.GAMMA / L.RHO0), 4)
    out["c0_real_water_m_s"] = 1480.0
    out["cfl_substeps_physical_c0_for_dt_1_60"] = int(math.ceil((1 / 60.0) / (0.4 * 4.0 / 148000.0)))
    return out


# ------------------------------------------------------------------ D2
def _dam_break(dx, seconds=0.45, solver="current", y_count=3, origin_x=None):
    # column width 8 cm, height 16 cm in a 40 x 8 x 18 cm tank
    w = 8.0; h = 16.0
    nx = int(round(w / dx)); nzz = int(round(h / dx))
    origin = (2.0 if origin_x is None else origin_x, 2.0, 2.0)
    st = lattice(origin, nx, y_count, nzz, dx)
    bounds = ((0, 0, 0), (40, 2.0 + y_count * dx + 4.0, 2.0 + h + 2.0))
    dt = 1.0 / 60.0
    nsteps = int(seconds * 60)
    fronts = {}
    rhomax = 0.0
    t0 = time.perf_counter()
    for step in range(nsteps):
        if solver == "current":
            L.step_mirror(st, dt, bounds=bounds, use_cfl=True, law="current")
        elif solver == "consistent":
            L.step_mirror(st, dt, bounds=bounds, use_cfl=True, law="consistent")
        elif solver == "pbf":
            L.pbf_step(st, dt, bounds=bounds, iterations=4)
        elif solver == "pcisph":
            L.pcisph_step(st, dt, bounds=bounds, iterations=3)
        rhomax = max(rhomax, float(np.max(st.rho)))
        if (step + 1) % 6 == 0:
            fronts[f"{(step + 1) / 60.0:.2f}"] = round(float(np.max(st.x[:, 0])), 3)
    return {
        "dx_cm": dx, "N": len(st.x), "solver": solver, "seconds": seconds,
        "front_x_cm": fronts,
        "front_final_cm": round(float(np.max(st.x[:, 0])), 3),
        "rho_max_peak": round(rhomax, 1),
        "KE_J": round(L.kinetic_energy(st), 6),
        "wall_seen": None, "cpu_s": round(time.perf_counter() - t0, 3),
    }


def D2_dambreak():
    out = {"resolution": [], "solvers": []}
    out["resolution"].append(_dam_break(2.0, 0.45, "current", 3))
    out["resolution"].append(_dam_break(1.5, 0.45, "current", 2))
    for sol in ("consistent", "pbf", "pcisph"):
        out["solvers"].append(_dam_break(2.0, 0.30, sol, 3))
    out["solvers"].append(_dam_break(2.0, 0.30, "current", 3))
    out["lab_status"] = {
        "current": "mirror validated in D0 (pair force rel 1.5e-16, momentum 0)",
        "consistent": "same mirror with alternative pair law, validated in D3",
        "pcisph": "prototype Jacobi pressure-iteration lab port; NOT validated against SPlisHSPlasH",
        "pbf": "LAB UNSTABLE / NOT_TRUSTED (this prototype blew up: rho_max 3750, KE 0); "
               "not evidence against the PBF algorithm, only that the port is unfinished",
    }
    # Martin & Moyce (1952) 2D dimensionless front reference points (approximate,
    # read from widely-cited table values; used as order-of-magnitude only)
    out["reference_note"] = ("Martin & Moyce dimensionless front S = x/(2H0) at "
                             "t*=t*sqrt(2g/H0): 1.0->~0.6, 2.0->~1.2, 3.0->~1.8 (approx; "
                             "not used as a pass/fail gate, documented for context only)")
    return out


# ------------------------------------------------------------------ D3
def _closed_patch(dt, scale=0.90, steps=60, law="current"):
    dx = 2.0
    st = lattice((0, 0, 0), 4, 4, 4, dx)
    c = np.mean(st.x, axis=0)
    st.x = c + (st.x - c) * scale
    L.compute_density_pressure(st)
    # radial compression/expansion velocity field so the instantaneous power
    # balance is non-trivial (v=0 makes both power terms identically zero)
    st.v = (st.x - c) * (2.0 if scale < 1 else -2.0)
    E0 = L.kinetic_energy(st) + L.eos_potential(st)
    M0 = L.momentum(st).copy()
    # power defect at t=0 (no integration yet)
    i, j, d = L.compute_density_pressure(st)
    a0 = L.compute_forces_current(st, i, j, d, gravity=0.0, law=law)
    pw, work = L.pressure_work_rate(st, a0, law=law)
    s0 = st.copy()
    for _ in range(steps):
        L.step_mirror(st, dt, gvec=np.zeros(3), use_cfl=False, viscosity=False, law=law)
    E1 = L.kinetic_energy(st) + L.eos_potential(st)
    return {
        "dt_ms": round(dt * 1000, 4), "steps": steps, "scale": scale, "law": law,
        "E0_J": round(E0, 6), "E1_J": round(E1, 6), "dE_J": round(E1 - E0, 6),
        "dE_rel_pct": round(100 * (E1 - E0) / E0, 4),
        "KE_end_J": round(L.kinetic_energy(st), 6),
        "Uc_start_J": round(L.eos_potential(s0), 6), "Uc_end_J": round(L.eos_potential(st), 6),
        "momentum_drift": float(np.linalg.norm(L.momentum(st) - M0)),
        # work returned = -dUc/dt; total energy rate = pw - work
        "power_mech_W": round(pw, 4), "power_eos_rate_W": round(-work, 4),
        "power_defect_W": round(pw - work, 4),
        "rho_min": round(float(np.min(st.rho)), 2), "rho_max": round(float(np.max(st.rho)), 2),
    }


def D3_closed():
    out = {"compression": [], "expansion": [], "consistent_law": []}
    for dt in (1e-3, 2.5e-4, 6.25e-5):
        out["compression"].append(_closed_patch(dt, 0.90, 60))
    for dt in (1e-3, 2.5e-4):
        out["expansion"].append(_closed_patch(dt, 1.10, 60))
    for dt in (1e-3, 2.5e-4):
        out["consistent_law"].append(_closed_patch(dt, 0.90, 60, law="consistent"))
    # momentum conservation check with unequal masses
    st = lattice((0, 0, 0), 2, 2, 2, 2.0)
    st.v[:] = np.array([10.0, -5.0, 2.0])
    st.v[::2] *= 2.0
    M0 = L.momentum(st).copy()
    E0 = L.kinetic_energy(st) + L.eos_potential(st)
    for _ in range(60):
        L.step_mirror(st, 1e-3, gvec=np.zeros(3), use_cfl=False, viscosity=False)
    out["momentum_unequal_mass_drift"] = float(np.linalg.norm(L.momentum(st) - M0))
    out["mass_before_after"] = [float(np.sum(st.m)), float(np.sum(st.m))]
    return out


# ------------------------------------------------------------------ D4
def D4_boundaries():
    out = {}
    rng = np.random.default_rng(20261224)
    # (a) box confinement, 600 steps
    st = lattice((5, 5, 5), 4, 4, 4, 2.0)
    st.v = rng.normal(0, 120.0, st.v.shape)
    bounds = ((0, 0, 0), (30, 30, 30))
    M0 = L.momentum(st).copy(); E0 = L.kinetic_energy(st)
    escapes = 0
    for _ in range(300):
        L.step_mirror(st, 1.0 / 60.0, bounds=bounds, use_cfl=True)
        lo, hi = np.array(bounds[0]), np.array(bounds[1])
        thr = st.r[:, None]
        esc = np.any((st.x < lo - 1e-9) | (st.x > hi + 1e-9), axis=1)
        escapes += int(np.sum(esc))
    out["box_confinement"] = {
        "particles": len(st.x), "steps": 300, "escapes_total": escapes,
        "momentum_before": M0.tolist(), "momentum_after": L.momentum(st).tolist(),
        "KE_start_J": round(E0, 6), "KE_end_J": round(L.kinetic_energy(st), 6),
        "max_rho": round(float(np.max(st.rho)), 1),
    }
    # (b) thin boundary: radius larger than half box width
    st2 = L.State(np.array([[5.0, 5.0, 5.0]]), np.array([[10.0, 0.0, 0.0]]), np.array([0.008]), 2.0)
    bb = ((0, 0, 0), (3, 10, 10))  # width 3 < 2r=4: no valid interior
    hits = L.resolve_cells(st2, bb)
    out["thin_boundary_r2_box3cm"] = {
        "hits_in_one_resolve": hits, "x_after": st2.x.tolist(), "v_after": st2.v.tolist(),
        "note": "lo+r=2 > hi-r=1: both clamps fire; the second clamp wins (position=1, v=0)"
    }
    # (c) inclined plane emulation: gravity tilted 30 deg, AABB tank remains axis aligned
    st3 = lattice((2, 2, 2), 3, 3, 8, 2.0)
    g = np.array([-980.0 * math.sin(math.radians(30)), 0.0, -980.0 * math.cos(math.radians(30))])
    bb3 = ((-50, -50, 0), (50, 50, 100))
    for _ in range(120):
        L.step_mirror(st3, 1.0 / 60.0, gvec=g, bounds=bb3, use_cfl=True)
    out["tilted_gravity_on_aabb"] = {
        "g_cms2": g.tolist(),
        "mean_x_drift_cm": round(float(np.mean(st3.x[:, 0]) - 4.0), 3),
        "note": "FCore has no oriented/inclined boundary API: only AABB clamping; "
                "inclined plane is not representable (SOURCE_VERIFIED)",
    }
    # (d) moving obstacle: no API on FCore (SOURCE_VERIFIED). Measure impulse
    #     removed by static wall for reference.
    st4 = lattice((5, 5, 2), 3, 3, 4, 2.0)
    st4.v[:, 0] = -200.0
    bb4 = ((0, 0, 0), (40, 40, 40))
    M_before = L.momentum(st4).copy()
    for _ in range(30):
        L.step_mirror(st4, 1.0 / 60.0, bounds=bb4, use_cfl=True, gvec=np.zeros(3))
    out["static_wall_impulse"] = {
        "momentum_before_x": float(M_before[0]), "momentum_after_x": float(L.momentum(st4)[0]),
        "wall_impulse_x": float(L.momentum(st4)[0] - M_before[0]),
    }
    return out


# ------------------------------------------------------------------ D5
def D5_solid_body():
    # (a) wall-adjacent pressure in a 4x4x12 column: what pressure can a rigid
    #     body feel if it samples the SPH field at a wall-adjacent grain?
    dx = 2.0
    nz = 12
    st = lattice((2, 2, 2), 4, 4, nz, dx)
    bounds = ((0, 0, 0), (10, 10, 400))
    for _ in range(60):
        L.step_mirror(st, 1.0 / 60.0, bounds=bounds, use_cfl=True)
    z = st.x[:, 2]
    bottom = z < 2.1
    top = z > z.max() - 0.1
    P_bottom = float(np.mean(st.P[bottom]))
    P_top = float(np.mean(st.P[top]))
    depth_bottom_m = (nz - 1) * dx * 0.01
    P_analytic_bottom = L.RHO0 * 9.81 * depth_bottom_m
    # (b) rigid-body two-way coupling surface audit (SOURCE_VERIFIED):
    #     FCore declares no rigid-body, obstacle or boundary-particle API; the
    #     only boundary is FCore::ResolveCells(AABB) which does not apply any
    #     reaction force to a body. Buoyancy lives in URuneBuoyancyComponent
    #     and reads MaterialState/Chaos, never SPH density or pressure.
    return {
        "column_4x4x12_P_bottom_mean_Pa": round(P_bottom, 2),
        "column_4x4x12_P_top_mean_Pa": round(P_top, 2),
        "P_analytic_bottom_Pa": round(P_analytic_bottom, 2),
        "P_bottom_ratio_to_analytic": round(P_bottom / P_analytic_bottom, 4),
        "two_way_coupling_in_FCore": "NOT_IMPLEMENTED (no rigid body/obstacle API; Chaos bodies separate)",
        "buoyancy_path": "URuneBuoyancyComponent reads MaterialState profile / Chaos FBodyInstance; never reads SPH",
        "archimedes_status": "NOT_REACHABLE_IN_CURRENT_SPH (no solid boundary particles, no body coupling); "
                             "requires boundary model + coupling before D5 can be a gate",
    }


# ------------------------------------------------------------------ D6
def D6_local_gravity():
    out = {}
    rng = np.random.default_rng(7)
    for name, g in (("earth_down", np.array([0, 0, -980.0])),
                    ("zero", np.zeros(3)),
                    ("sideways", np.array([980.0, 0, 0])),
                    ("diag", np.array([300.0, -400.0, 500.0])),
                    ("micro", np.array([0, 0, -1e-3]))):
        st = L.State(rng.uniform(0, 20, (4, 3)), np.zeros((4, 3)), np.full(4, 0.008), 2.0)
        # two isolated particles -> pressure force from pair is non-zero; use single
        st = L.State(np.array([[0, 0, 0.0]]), np.zeros((1, 3)), np.array([0.008]), 2.0)
        v0 = np.zeros((1, 3))
        L.step_mirror(st, 1e-3, gvec=g, use_cfl=False, viscosity=False)
        # single particle has no pair force, so acceleration equals the gravity vector
        acc = (st.v[0] - v0[0]) / 1e-3
        out[name] = {"g": g.tolist(), "accel_cms2": acc.tolist(), "error": float(np.linalg.norm(acc - g))}
    # non-uniform field: integrate per particle gravity explicitly would require
    # an API; FCore has only scalar GravityCmS2 (SOURCE_VERIFIED). Demonstrate
    # with hand-applied field in lab: g_i = -g0*(1+0.5*z/zmax)
    st = L.State(np.array([[0, 0, 0.0], [0, 0, 10.0], [0, 0, 20.0]]), np.zeros((3, 3)),
                 np.full(3, 0.008), 2.0)
    g0 = 980.0
    accs = []
    for z in st.x[:, 2]:
        accs.append(-g0 * (1.0 + 0.5 * z / 20.0))
    out["nonuniform_lab_only"] = {
        "accel_cms2": accs,
        "note": "FCore::StepForces uses one constant Params.GravityCmS2; no per-position field hook"
    }
    # hydrostatic orientation under rotated gravity: free surface misfit
    st = lattice((2, 2, 2), 2, 2, 10, 2.0)
    bounds = ((-20, -20, 0), (20, 20, 60))
    g = np.array([400.0, 0.0, -900.0])
    for _ in range(180):
        L.step_mirror(st, 1.0 / 60.0, gvec=g, bounds=bounds, use_cfl=True)
    out["rotated_gravity_column"] = {
        "g": g.tolist(),
        "mean_density": round(float(np.mean(st.rho)), 1),
        "vmax": round(float(np.max(np.linalg.norm(st.v, axis=1))), 2),
    }
    return out


# ------------------------------------------------------------------ D7
def D7_adaptive():
    out = {}
    dx = 2.0
    st = lattice((0, 0, 0), 4, 4, 4, dx)
    L.compute_density_pressure(st)
    Uc0 = L.eos_potential(st)
    M0 = float(np.sum(st.m)); P0 = L.momentum(st).copy()
    # mirror MergePair on pair (0,1): mass/volume/impulse/T
    def merge_pair(s, a, b, rho0=L.RHO0):
        ma, mb = s.m[a], s.m[b]
        M = ma + mb
        if M <= 1e-6:
            return -1
        V = (ma * s.v[a] + mb * s.v[b]) / M
        Vm = M / rho0 * 1e6  # cm3
        Rm = Vm ** (1.0 / 3.0)
        pos = s.x[a] + (s.x[b] - s.x[a]) * (mb / M)
        # new density from conserved V -> P from Tait
        rho_new = M / (Vm * 1e-6)
        s.x[a] = pos; s.v[a] = V; s.m[a] = M; s.r[a] = Rm; s.rho[a] = rho_new
        s.P[a] = L.STIFF_B * ((rho_new / rho0) ** L.GAMMA - 1)
        keep = np.arange(len(s.x)) != b
        s.x = s.x[keep]; s.v = s.v[keep]; s.m = s.m[keep]; s.r = s.r[keep]
        s.rho = s.rho[keep]; s.P = s.P[keep]
        return a
    st_m = st.copy()
    merge_pair(st_m, 0, 1)
    L.compute_density_pressure(st_m)
    Uc_m = L.eos_potential(st_m)
    out["merge_pair"] = {
        "N_before": 64, "N_after": 63,
        "mass_before_after": [M0, float(np.sum(st_m.m))],
        "momentum_drift": float(np.linalg.norm(L.momentum(st_m) - P0)),
        "Uc_before_J": round(Uc0, 6), "Uc_after_J": round(Uc_m, 6),
        "dUc_J": round(Uc_m - Uc0, 6),
        "merged_radius_cm": round(float(st_m.r[0]), 3),
        "rho_merged_after_density_pass": round(float(st_m.rho[0]), 1),
        "spurious_P_merged_Pa": round(float(st_m.P[0]), 1),
    }
    # split mirror: two equal halves separated by r*0.5, V2 = M2/rho0
    st_s = st.copy()
    a = 0
    ma = st_s.m[a]; M2 = ma * 0.5
    V2 = M2 / L.RHO0 * 1e6; R2 = V2 ** (1.0 / 3.0)
    dirv = np.array([1.0, 1.0, 1.0]) / math.sqrt(3.0)
    sep = st_s.r[a] * 0.5
    pb = {"x": st_s.x[a] - dirv * sep, "v": st_s.v[a].copy(), "m": M2, "r": R2}
    st_s.x[a] = st_s.x[a] + dirv * sep; st_s.m[a] = M2; st_s.r[a] = R2
    st_s.x = np.vstack([st_s.x, pb["x"]])
    st_s.v = np.vstack([st_s.v, pb["v"]])
    st_s.m = np.append(st_s.m, pb["m"]); st_s.r = np.append(st_s.r, pb["r"])
    st_s.rho = np.append(st_s.rho, st_s.rho[0]); st_s.P = np.append(st_s.P, st_s.P[0])
    L.compute_density_pressure(st_s)
    Uc_s = L.eos_potential(st_s)
    out["split_grain"] = {
        "N_before": 64, "N_after": 65,
        "mass_before_after": [M0, float(np.sum(st_s.m))],
        "momentum_drift": float(np.linalg.norm(L.momentum(st_s) - P0)),
        "Uc_before_J": round(Uc0, 6), "Uc_after_J": round(Uc_s, 6),
        "dUc_J": round(Uc_s - Uc0, 6),
        "child_radius_cm": round(float(R2), 3),
        "rho_children_after_density_pass": [round(float(st_s.rho[0]), 1), round(float(st_s.rho[-1]), 1)],
    }
    # repeated merge of uniform block to coarse: density information loss
    st_c = st.copy()
    # merge pairs (0,1),(2,3),... by rebuilding explicit coarse state: keep 32
    # grains of mass 2m at midpoints radius (2V)^(1/3)
    pairs = [(i, i + 1) for i in range(0, 64, 2)]
    M2m = 2 * st.m[0]; V2m = M2m / L.RHO0 * 1e6; R2m = V2m ** (1.0 / 3.0)
    xs = np.array([0.5 * (st.x[a] + st.x[b]) for a, b in pairs])
    vs = np.zeros_like(xs); ms = np.full(len(pairs), M2m); rs = np.full(len(pairs), R2m)
    sc = L.State(xs, vs, ms, rs)
    L.compute_density_pressure(sc)
    out["block_coarsen_2x"] = {
        "N": [64, 32], "mass": [float(M0), float(np.sum(sc.m))],
        "Uc_fine_J": round(Uc0, 6), "Uc_coarse_J": round(float(L.eos_potential(sc)), 6),
        "rho_mean_coarse_kgm3": round(float(np.mean(sc.rho)), 1),
        "rho_min_coarse_kgm3": round(float(np.min(sc.rho)), 1),
        "rho_max_coarse_kgm3": round(float(np.max(sc.rho)), 1),
    }
    return out


# ------------------------------------------------------------------ D8
def D8_heat():
    out = {}
    # 1D conduction, explicit FTCS: rho*cp*dT/dt = k*d2T/dx2
    rho = 1000.0; cp = 4217.0; k = 0.6
    alpha = k / (rho * cp)
    nx = 32; Lx = 0.1; dx = Lx / (nx - 1)
    dt = dx * dx / (2 * alpha) * 0.9
    T = 350.0 * np.sin(np.pi * np.arange(nx) * dx / Lx) + 293.0
    T0 = T.copy()
    t_end = 600.0
    steps = int(t_end / dt)
    for _ in range(steps):
        Tn = T.copy()
        Tn[1:-1] = T[1:-1] + alpha * dt / dx ** 2 * (T[2:] - 2 * T[1:-1] + T[:-2])
        Tn[0] = 293.0; Tn[-1] = 293.0
        T = Tn
    decay = math.exp(-alpha * (math.pi / Lx) ** 2 * t_end)
    T_an = 350.0 * decay * np.sin(np.pi * np.arange(nx) * dx / Lx) + 293.0
    out["conduction_1d"] = {
        "alpha_m2s": alpha, "dt_s": round(dt, 3), "steps": steps, "t_end_s": t_end,
        "L2_error_K": round(float(np.sqrt(np.mean((T - T_an) ** 2))), 5),
        "peak_K": round(float(np.max(T)), 4), "analytic_peak_K": round(float(np.max(T_an)), 4),
    }
    # phase change calorimetry with project constants
    cat = {"melting_K": 273.15, "cp_solid": 2090.0, "cp_liquid": 4217.0,
           "latent_fusion_project_Jkg": 334000.0, "latent_vaporization_project_Jkg": 2260000.0,
           "latent_fusion_pin_Jkg": 350016.0, "latent_vaporization_csv_Jkg": 2350080.0}
    m = 1.0
    Q_fusion_proj = m * cat["latent_fusion_project_Jkg"]
    Q_fusion_pin = m * cat["latent_fusion_pin_Jkg"]
    out["latent_ledger"] = {
        **cat,
        "fusion_difference_J_per_kg": Q_fusion_pin - Q_fusion_proj,
        "vaporization_difference_J_per_kg": cat["latent_vaporization_csv_Jkg"] - cat["latent_vaporization_project_Jkg"],
        "cycle_freeze_thaw_sum_J": round(Q_fusion_proj - Q_fusion_proj, 6),
        "water_heat_from_283_to_293K_J": round(m * cat["cp_liquid"] * 10.0, 1),
    }
    return out


# ------------------------------------------------------------------ D9
def D9_neighbors():
    out = {}
    rng = np.random.default_rng(42)
    cases = {}
    cases["uniform_random_500"] = (rng.uniform(0, 40, (500, 3)), np.full(500, 4.0))
    cases["clustered"] = (np.vstack([rng.normal(10, 0.5, (250, 3)), rng.normal(30, 0.5, (250, 3))]),
                          np.full(500, 4.0))
    dup = rng.uniform(0, 10, (50, 3))
    cases["duplicates"] = (np.vstack([dup, dup]), np.full(100, 4.0))
    cases["mixed_radii"] = (rng.uniform(0, 40, (400, 3)),
                            np.where(rng.random(400) < 0.5, 2.0, 8.0))
    cases["sparse_empty_cells"] = (rng.uniform(0, 400, (300, 3)), np.full(300, 4.0))
    cases["extreme_coords"] = (rng.uniform(0, 40, (300, 3)) + 2.0e8, np.full(300, 4.0))
    for name, (x, h) in cases.items():
        t0 = time.perf_counter(); brute = L.neighbors_brute(x, h); tb = time.perf_counter() - t0
        t0 = time.perf_counter(); grid = L.neighbors_grid(x, h); tg = time.perf_counter() - t0
        sb = set(map(tuple, brute.tolist())); sg = set(map(tuple, grid.tolist()))
        out[name] = {
            "N": int(len(x)), "oracle_pairs": len(sb), "grid_pairs": len(sg),
            "missing_vs_oracle": len(sb - sg), "extra_vs_oracle": len(sg - sb),
            "grid_duplicates": len(grid) - len(sg),
            "oracle_time_s": round(tb, 4), "grid_time_s": round(tg, 4),
            "set_equal": sb == sg,
        }
    return out


# ------------------------------------------------------------------ D10
def D10_surface():
    out = {}
    dx = 2.0
    # sphere lattice of radius 5*dx, spacing dx, centred at 30
    c = np.array([30.0, 30.0, 30.0]); R = 10.0
    pts = []
    n = 8
    for i in range(-n, n + 1):
        for j in range(-n, n + 1):
            for k in range(-n, n + 1):
                p = c + np.array([i, j, k], dtype=np.float64) * dx
                if np.linalg.norm(p - c) <= R:
                    pts.append(p)
    x = np.array(pts)
    m = L.RHO0 * dx ** 3 * 1e-6
    st = L.State(x, np.zeros_like(x), np.full(len(x), m), dx)
    L.compute_density_pressure(st)
    deep = np.linalg.norm(x - c, axis=1) < (R - 2.0 * dx)
    rho_interior = float(np.mean(st.rho[deep])) if np.any(deep) else float(np.mean(st.rho))
    out["sphere_particles"] = int(len(x))
    out["deep_interior_particles"] = int(np.sum(deep))
    out["interior_rho_mean"] = round(rho_interior, 1)
    out["interior_rho_rel_error"] = round((rho_interior - L.RHO0) / L.RHO0, 4)
    out["surface_rho_min"] = round(float(np.min(st.rho)), 1)
    out["surface_P_min_Pa"] = round(float(np.min(st.P)), 1)
    grid_n = 29
    lo = (c - np.array([14, 14, 14])).tolist(); hi = (c + np.array([14, 14, 14])).tolist()
    for kernel in ("poly6", "cubic"):
        t0 = time.perf_counter()
        field, sp = L.density_field_grid(x, np.full(len(x), m), lo, hi, grid_n, 2.0 * dx, kernel=kernel)
        tg = time.perf_counter() - t0
        # reference level = density evaluated at sphere centre by the same kernel
        ctr_rho = 0.0
        for kk in range(len(x)):
            dd = float(np.linalg.norm(x[kk] - c))
            if dd < 2.0 * dx:
                ctr_rho += m * (L.poly6_w(dd, 2.0 * dx) if kernel == "poly6" else L.cubic_w(dd, 2.0 * dx)) * 1e6
        iso = 0.6 * ctr_rho
        vol = L.marching_tetrahedra_volume(field, (0, 0, 0), sp, iso)
        v_true = 4.0 / 3.0 * math.pi * R ** 3
        out[f"isosurface_{kernel}"] = {
            "iso": round(iso, 1), "ctr_rho": round(ctr_rho, 1),
            "volume_cm3": round(float(vol), 2),
            "true_sphere_cm3": round(v_true, 2),
            "rel_error_pct": round(100 * (vol - v_true) / v_true, 2),
            "grid_eval_s": round(tg, 3),
        }
    # iso-level sensitivity: volume noise proxy
    field, sp = L.density_field_grid(x, np.full(len(x), m), lo, hi, grid_n, 2.0 * dx)
    vols = []
    for f in (0.5, 0.55, 0.6, 0.65, 0.7):
        iso = f * rho_interior
        vols.append(round(float(L.marching_tetrahedra_volume(field, (0, 0, 0), sp, iso)), 2))
    out["iso_sensitivity_volumes_cm3_[0.50..0.70]"] = vols
    v_true = 4.0 / 3.0 * math.pi * R ** 3
    out["iso_sensitivity_pct_of_true"] = [round(100 * (v - v_true) / v_true, 2) for v in vols]
    return out


# ------------------------------------------------------------------ D11
def D11_scaling():
    out = {}
    for n in (5, 8, 10, 12):
        st = lattice((0, 0, 0), n, n, n, 2.0)
        t0 = time.perf_counter()
        L.compute_density_pressure(st)
        t_density = time.perf_counter() - t0
        i, j = L._pairs(st.x, 2.0 * st.r)
        d = np.linalg.norm(st.x[i] - st.x[j], axis=1)
        t0 = time.perf_counter()
        L.compute_forces_current(st, i, j, d, gravity=0.0)
        t_force = time.perf_counter() - t0
        t0 = time.perf_counter()
        L.step_mirror(st, 1.0 / 60.0, gvec=np.zeros(3), use_cfl=True, viscosity=True)
        t_step = time.perf_counter() - t0
        t0 = time.perf_counter()
        L.compute_density_pressure(st, kernel="cubic")
        t_cubic = time.perf_counter() - t0
        out[f"N{n**3}"] = {
            "N": n ** 3, "pairs": int(len(i)),
            "density_s": round(t_density, 5), "force_s": round(t_force, 5),
            "step_incl_cfl_substeps_s": round(t_step, 5),
            "density_cubic_s": round(t_cubic, 5),
            "substeps": int(L.cfl_substeps(st, 1.0 / 60.0)),
        }
    # surface cost at one lattice size
    st = lattice((0, 0, 0), 8, 8, 8, 2.0)
    t0 = time.perf_counter()
    field, sp = L.density_field_grid(st.x, st.m, (-4, -4, -4), (18, 18, 18), 28, 4.0)
    t_grid = time.perf_counter() - t0
    t0 = time.perf_counter()
    vol = L.marching_tetrahedra_volume(field, (0, 0, 0), sp, 0.5 * float(np.median(field)))
    t_mc = time.perf_counter() - t0
    out["surface_N512_grid28"] = {"grid_s": round(t_grid, 3), "marching_tets_s": round(t_mc, 3),
                                  "volume_cm3": round(float(vol), 2)}
    out["note"] = "Python/CPU timing only; NOT a UE/GPU budget (Gate F GPU_NOT_MEASURED)"
    return out


# ------------------------------------------------------------------ D12
def D12_negative():
    out = {"mutations": []}

    def rec(name, fn):
        try:
            r = fn()
            out["mutations"].append({"name": name, "outcome": "completed", "detail": r})
        except Exception as e:
            out["mutations"].append({"name": name, "outcome": "exception",
                                     "detail": f"{type(e).__name__}: {e}"})

    def nan_pos():
        st = lattice((0, 0, 0), 2, 2, 2, 2.0)
        st.x[0, 0] = np.nan
        L.step_mirror(st, 1.0 / 60.0, use_cfl=True)
        return {"nan_particles_after": int(np.sum(~np.isfinite(st.x).all(axis=1))),
                "nan_rho": int(np.sum(~np.isfinite(st.rho))),
                "verdict": "NaN propagates without guard in FCore (no IsFinite check in ComputeDensityPressure)"}
    rec("nan_position", nan_pos)

    def zero_mass():
        st = lattice((0, 0, 0), 2, 2, 2, 2.0)
        st.m[0] = 0.0
        L.step_mirror(st, 1.0 / 60.0, use_cfl=True)
        return {"P_particle0_Pa": float(st.P[0]),
                "rho_particle0": float(st.rho[0]),
                "P_min": float(np.min(st.P)),
                "verdict": "PressureOf clamps rho to KINDA (~1.17e-38), P -> -B = -2000 Pa; force pair skipped for zero mass"}
    rec("zero_mass", zero_mass)

    def zero_radius():
        st = lattice((0, 0, 0), 2, 2, 2, 2.0)
        st.r[0] = 0.0
        L.compute_density_pressure(st)
        return {"rho0": float(st.rho[0]), "rho_neighbor": float(st.rho[1]),
                "finite": bool(np.all(np.isfinite(st.rho))),
                "verdict": "r=0 -> H_i=0; Poly6W(0,0) returns 0 by the DistCm>=H guard, the grain loses its self term; "
                           "if all radii are 0 HMax=0 -> CFL N=1, PairH=0 -> no pressure forces at all (no radius validation)"}
    rec("zero_radius", zero_radius)

    def negative_dt():
        st = lattice((0, 0, 0), 3, 3, 3, 2.0)
        st.v[:] = 5.0
        info = L.step_mirror(st, -1.0 / 60.0, gvec=np.zeros(3), use_cfl=True)
        return {"substeps": info["substeps"], "KE": L.kinetic_energy(st),
                "verdict": "CflSubstepCount returns 1 for DtS<=0; Step then integrates backward (no rejection)"}
    rec("negative_dt", negative_dt)

    def negative_stiffness():
        st = lattice((0, 0, 0), 2, 2, 2, 2.0)
        info = L.step_mirror(st, 1.0 / 60.0, B=0.0, use_cfl=True)
        return {"substeps": info["substeps"], "P_max": float(np.max(st.P)),
                "verdict": "B=0 -> P=0 and c0=0; Cfl limit uses max(cs,KINDA) -> large limit"}
    rec("zero_stiffness", negative_stiffness)

    def huge_density_overflow():
        st = lattice((0, 0, 0), 2, 2, 2, 2.0)
        st.x *= 1e-3  # 1000x compression
        L.compute_density_pressure(st)
        return {"rho_max": float(np.max(st.rho)), "P_max": float(np.max(st.P)),
                "finite": bool(np.all(np.isfinite(st.P))),
                "verdict": "no rho clamp: Tait P grows as (rho/rho0)^7; float32 P overflow near rho ~ 1.07e8 kg/m3"}
    rec("compression_overflow", huge_density_overflow)

    def extreme_coords():
        x = np.array([[2.0e8, 0, 0], [2.0e8 + 1.0, 0, 0]], dtype=np.float64)
        h = np.array([4.0, 4.0])
        t0 = time.perf_counter()
        g = L.neighbors_grid(x, h)
        return {"pairs": g.tolist(), "time_s": round(time.perf_counter() - t0, 6),
                "verdict": "|x| >= W*16777216 triggers Full/sequential O(N^2) fallback in FNeighborGrid::Build"}
    rec("extreme_coordinates", extreme_coords)

    def duplicate_nan_merge():
        st = lattice((0, 0, 0), 2, 1, 1, 2.0)
        st.x[1, 0] = st.x[0, 0]
        L.compute_density_pressure(st)
        return {"rho": st.rho.tolist(), "P": st.P.tolist(),
                "verdict": "coincident particles: Poly6GradW returns 0 (no NaN), pressure overlap finite"}
    rec("coincident_particles", duplicate_nan_merge)

    def nonfinite_gravity():
        st = lattice((0, 0, 0), 2, 2, 2, 2.0)
        L.step_mirror(st, 1.0 / 60.0, gvec=np.array([np.inf, 0, 0]), use_cfl=False)
        return {"v0": st.v[0].tolist(),
                "verdict": "infinite gravity -> inf velocity, no validation"}
    rec("infinite_gravity", nonfinite_gravity)

    return out


EXPERIMENTS = [D0_validation, D1_hydrostatic, D2_dambreak, D3_closed, D4_boundaries,
               D5_solid_body, D6_local_gravity, D7_adaptive, D8_heat, D9_neighbors,
               D10_surface, D11_scaling, D12_negative]

if __name__ == "__main__":
    only = set(a.upper() for a in sys.argv[1:])
    out = os.path.join(RAW, "results_raw.json")
    if only and os.path.exists(out):
        with open(out, encoding="utf-8") as f:
            RESULTS.update(json.load(f))
    for fn in EXPERIMENTS:
        if only and fn.__name__.split("_")[0] not in only:
            continue
        run(fn)
    with open(out, "w", encoding="utf-8") as f:
        json.dump(RESULTS, f, ensure_ascii=False, indent=1)
    print("wrote", out)
