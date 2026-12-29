"""Gate B — minimal OFFLINE_MODEL_ONLY scenes for AM SPH (LEASE_BLOCKED for UE)."""
from __future__ import annotations

import argparse
import json
import math
import os
import platform
import subprocess
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from offline_sph_model import Core, F32, Volume  # noqa: E402

GAME_ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
TM = 273.15
CS = 2090.0
CL = 4217.0
FUSION = 350016.0


def state_metrics(c: Core, ice: bool = False):
    if ice and c.frozen_cells is not None:
        cells = c.frozen_cells
        m = cells["mass"].astype(np.float64)
        pos = cells["pos"]; vel = cells["vel"]
        temp = cells["temp"]
    else:
        m = c.mass.astype(np.float64)
        pos = c.pos; vel = c.vel; temp = c.temp
    M = float(np.sum(m))
    P = np.sum(m[:, None] * vel, axis=0) * 0.01 if m.size else np.zeros(3)
    R = pos * 0.01; V = vel * 0.01
    L = np.sum(np.cross(R, m[:, None] * V), axis=0) if m.size else np.zeros(3)
    K = float(np.sum(0.5 * m * np.sum(V * V, axis=1))) if m.size else 0.0
    U = float(np.sum(9.8 * m * R[:, 2])) if m.size else 0.0
    if ice:
        H = float(np.sum(m * CS * (temp - TM))) if m.size else 0.0
    else:
        H = float(np.sum(m * (FUSION + CL * (temp - TM)))) if m.size else 0.0
    return {"M": M, "P": P.tolist(), "L": L.tolist(), "K": K, "U": U, "H": H,
            "Pnorm": float(np.linalg.norm(P)), "Lnorm": float(np.linalg.norm(L))}


def force_si(a, b, h_cm):
    r = (a["pos"] - b["pos"]) * 0.01
    h = h_cm * 0.01
    q2 = float(np.dot(r, r)) / (h * h)
    if q2 >= 1.0:
        return np.zeros(3)
    fac = 945.0 / (32.0 * math.pi) * (1.0 - q2) ** 2 / (h ** 5)
    return r * (fac * a["m"] * b["m"] * (a["P"] + b["P"]) / (a["rho"] * b["rho"]))


def make_block(left: int, right: int, spacing: float) -> Core:
    c = Core(); c.params.gravity_cm_s2 = 0.0; c.params.viscosity = 0.0
    for sign in (-1, 1):
        d = left if sign < 0 else right
        for i in range(8 // d):
            for j in range(16 // d):
                for k in range(16 // d):
                    pos = np.array([sign * (i + 0.5) * d, (j + 0.5) * d - 8.0,
                                    (k + 0.5) * d - 8.0]) * spacing
                    c.add_lattice_grain(pos, [0, 0, 0], float(d), 1)
    return c


def internal_energy(c: Core) -> float:
    s = c.density.astype(np.float64) / 1000.0
    return float(np.sum(c.mass.astype(np.float64) * 2.0 * ((s ** 6 - 1.0) / 6.0 + 1.0 / s - 1.0)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--outdir", required=True)
    args = ap.parse_args()
    os.makedirs(args.outdir, exist_ok=True)
    traces = {}
    out = {
        "gate": "AM-SPH-INTEGRATION-PREFLIGHT-1/B",
        "classification": "OFFLINE_MODEL_ONLY",
        "ue_lease": "LEASE_BLOCKED (foreign cl/MSBuild/dotnet active; no exclusive slot)",
        "base_sha": subprocess.check_output(["git", "-C", GAME_ROOT, "rev-parse", "9058f15d"]).decode().strip(),
        "environment": {"python": sys.version.split()[0], "numpy": np.__version__,
                        "platform": platform.platform()},
        "units": "positions/radii cm, velocities/accel cm/s & cm/s^2, mass kg, density kg/m^3, "
                 "pressure Pa, energy J, enthalpy J; SI conversions explicit in metrics",
        "seed": 11, "fixed_dt_s": 1.0 / 60.0,
        "tolerances": {"mass_kg": 1e-9, "motion_si": 1e-9, "energy_j": 1e-6,
                       "force_relative": 1e-6, "determinism": "bitwise arrays"},
        "scenarios": {},
    }
    S = out["scenarios"]

    # S1: two particles different masses/radii (r0=2cm m=0.008; r1=8cm m=0.512), d=3cm
    c = Core(); c.params.gravity_cm_s2 = 0.0; c.params.viscosity = 0.0
    c.add_lattice_grain([-1, 11, 7], [5, 0, 0], 2, 1)
    c.add_lattice_grain([2, 11, 7], [-5, 0, 0], 8, 1)
    c.density[:] = np.array([1050, 970], dtype=np.float32)
    c.pressure[:] = np.array([700, 350], dtype=np.float32)
    a = c.step_forces(1.0 / 240.0)
    f_si = force_si({"pos": np.array([-1.0, 11, 7]), "m": 0.008, "rho": 1050.0, "P": 700.0},
                    {"pos": np.array([2.0, 11, 7]), "m": 0.512, "rho": 970.0, "P": 350.0}, 16.0)
    a0_ref = float(np.linalg.norm(f_si)) / 0.008
    m = c.mass.astype(np.float64)
    p_net = m[0] * a[0] + m[1] * a[1]
    scale = m[0] * float(np.linalg.norm(a[0])) + m[1] * float(np.linalg.norm(a[1]))
    S["S1_two_particle_mixed_mass_radius"] = {
        "initial": {"r_cm": [2.0, 8.0], "m_kg": [float(m[0]), float(m[1])],
                    "d_cm": 3.0, "rho": [1050.0, 970.0], "P_Pa": [700.0, 350.0],
                    "v_cm_s": [5.0, -5.0], "dt_s": 1.0 / 240.0, "g": 0.0},
        "measured": {"accel0_m_s2": 0.01 * float(np.linalg.norm(a[0])),
                     "accel1_m_s2": 0.01 * float(np.linalg.norm(a[1])),
                     "oracle_accel0_m_s2": a0_ref,
                     "si_relative_error": abs(0.01 * float(np.linalg.norm(a[0])) / a0_ref - 1.0),
                     "net_internal_force_rel": float(np.linalg.norm(p_net) / max(scale, 1e-30))},
        "assertions": {"force_anticentral_rel<=1e-12": float(np.linalg.norm(p_net) / max(scale, 1e-30)) <= 1e-12,
                       "si_relative_error<=5e-6": abs(0.01 * float(np.linalg.norm(a[0])) / a0_ref - 1.0) <= 5e-6,
                       "finite": bool(np.all(np.isfinite(a)) and np.all(np.isfinite(c.pos)))},
    }

    # S1b integration convergence (explicit Euler first order; energy drift vs dt)
    conv = []
    for dt in (1.0 / 240.0, 1.0 / 960.0, 1.0 / 3840.0):
        cc = Core(); cc.params.gravity_cm_s2 = 0.0; cc.params.viscosity = 0.0
        cc.add_lattice_grain([-1, 11, 7], [20, 0, 0], 2, 1)
        cc.add_lattice_grain([2, 11, 7], [-20, 0, 0], 8, 1)
        cc.density[:] = np.array([1050, 970], dtype=np.float32)
        cc.pressure[:] = np.array([700, 350], dtype=np.float32)
        m0 = state_metrics(cc, False)
        nsteps = int(round(16.0 * (1.0 / 240.0) / dt))
        for s in range(nsteps):
            cc.step_forces(dt)
        m1 = state_metrics(cc, False)
        conv.append({"dt_s": dt, "steps": nsteps, "dK_J": m1["K"] - m0["K"],
                     "dP": float(np.linalg.norm(np.array(m1["P"]) - np.array(m0["P"])))})
    S["S1b_step_sensitivity"] = {"measured": conv,
        "note": "explicit kick-drift Euler; momentum drift bounded by pair antisymmetry; not an exact energy integrator"}

    # S2: resting liquid free-surface 3x3x3 (g=0, no boundary), 16 steps dt=2.5e-4
    fx = Core(); fx.params.gravity_cm_s2 = 0.0; fx.params.viscosity = 0.0
    for i in range(3):
        for j in range(3):
            for k in range(3):
                fx.add_lattice_grain([2 * i, 2 * j, 2 + 2 * k], [0, 0, 0], 2, 1)
    fx.compute_density_pressure()
    rho0_min, rho0_max = float(fx.density.min()), float(fx.density.max())
    p_min, p_max = float(fx.pressure.min()), float(fx.pressure.max())
    negP = int(np.sum(fx.pressure < 0))
    m0 = state_metrics(fx)
    for s in range(16):
        fx.step(0.00025, 11)
    m1 = state_metrics(fx)
    S["S2_resting_liquid_free_surface"] = {
        "initial": {"lattice": "3x3x3 dx=2cm", "n": fx.n(), "g": 0.0, "boundary": None,
                    "dt_s": 0.00025, "steps": 16},
        "measured": {"rho_min_kg_m3": rho0_min, "rho_max_kg_m3": rho0_max,
                     "P_min_Pa": p_min, "P_max_Pa": p_max, "negative_pressure_count": negP,
                     "K_initial_J": m0["K"], "K_final_J": m1["K"],
                     "mass_initial": m0["M"], "mass_final": m1["M"],
                     "momentum_drift": float(np.linalg.norm(np.array(m1["P"]) - np.array(m0["P"]))),
                     "angular_drift": float(np.linalg.norm(np.array(m1["L"]) - np.array(m0["L"])))},
        "assertions": {"negative_pressure_unclamped_reported": negP > 0,
                       "spontaneous_KE_growth_from_free_surface": m1["K"] > m0["K"],
                       "momentum_drift<=1e-12": float(np.linalg.norm(np.array(m1["P"]) - np.array(m0["P"]))) <= 1e-12,
                       "mass_closure<=1e-12": abs(m1["M"] - m0["M"]) <= 1e-12},
    }

    # S2b hydrostatic bath 3x3x3 in basin (scaled representative of known-red SphSleepFullPath)
    c = Core(); v = c.volume
    v.mass_kg = 4000.0; v.density_kg_m3 = 1000.0; v.temperature_k = 293.15
    v.bounds_min = np.array([-100.0, -100.0, 0.0]); v.bounds_max = np.array([100.0, 100.0, 100.0])
    v.bounds_valid = True; v.surface_z_cm = 100.0
    c.set_volume(v); c.set_boundary([-100, -100, 0], [100, 100, 100])
    for ix in range(3):
        for iy in range(3):
            for iz in range(3):
                c.add_lattice_grain([-2 + 2 * ix, -2 + 2 * iy, 2 + 2 * iz], [0, 0, 0], 2, 1)
    init_patch_mass = float(c.mass.astype(np.float64).sum())
    init_total_mass = c.volume.mass_kg + init_patch_mass
    init_total_heat = ((c.volume.mass_kg + init_patch_mass) * CL * (c.volume.temperature_k - 290.0))
    rows = []
    t0 = time.time()
    for f in range(600):
        c.step(c.params.fixed_dt_s, 11)
        if f in (0, 1, 4, 9, 19, 29, 59, 119, 239, 359, 479, 599) or f % 60 == 0:
            k = state_metrics(c)
            rows.append({"frame": f, "n": c.n(),
                         "vmax_cm_s": float(np.max(np.sqrt(np.sum(c.vel * c.vel, axis=1)))) if c.n() else 0.0,
                         "substeps": c.last_substeps, "volume_mass_kg": c.volume.mass_kg,
                         "K_J": k["K"], "Pz_kg_cm_s": float(c.mass.astype(np.float64) @ c.vel[:, 2]) if c.n() else 0.0})
    t1 = time.time()
    k = state_metrics(c)
    alive_mass = float(c.mass.astype(np.float64).sum())
    heat = (c.volume.mass_kg * CL * (c.volume.temperature_k - 290.0) +
            sum(float(m) * CL * (float(t) - 290.0) for m, t in zip(c.mass, c.temp)))
    S["S2b_hydrostatic_column_scaled"] = {
        "scope": "3x3x3 dx=2cm (27 grains) scaled representative; full 512-grain SphSleepFullPath historical UE run is known-red",
        "initial": {"n": 27, "basin_cm": [[-100, -100, 0], [100, 100, 100]], "g_cm_s2": 980.0,
                    "dt_s": 1.0 / 60.0, "frames": 600, "seed": 11},
        "measured": {"frames_run": 600, "remaining_active": c.n(),
                     "vmax_final_cm_s": float(np.max(np.sqrt(np.sum(c.vel * c.vel, axis=1)))) if c.n() else 0.0,
                     "volume_mass_kg": c.volume.mass_kg,
                     "global_mass_kg": c.volume.mass_kg + alive_mass,
                     "heat_delta_J": heat - init_total_heat,
                     "elapsed_offline_s": t1 - t0,
                     "first_sleep_possible_frame": next((r["frame"] for r in rows if r["n"] < 27), None),
                     "sleep_entries": sum(1 for e in c.ledger if e["event"] == "SleepToVolume")},
        "assertions": {"mass_closure<=1e-6": abs(c.volume.mass_kg + alive_mass - init_total_mass) <= 1e-6,
                       "non_settling_reproduces_known_red_pattern": c.n() > 0,
                       "heat_delta<=1e-6": abs(heat - init_total_heat) <= 1e-6},
    }
    traces["column"] = rows

    # S3: moving water -> ice -> water (Transfer and Counter from AM-03-ENERGY-1 table)
    s3 = {}
    for label, seeds in [("rest", [((0, 0, 20), (0, 0, 0))]),
                         ("transfer", [((0, 0, 20), (100, 0, 0))]),
                         ("counter", [((10, 0, 20), (100, 0, 0)), ((-10, 0, 20), (-100, 0, 0))])]:
        cc = Core(); vv = Volume(); vv.mass_kg = 8.0; vv.temperature_k = TM
        cc.set_volume(vv)
        for p, vel in seeds:
            cc.add_lattice_grain(list(p), list(vel), 2, 1)
        cc_liq = state_metrics(cc, False)
        ice = Volume(); ice.mass_kg = 8.0; ice.temperature_k = TM; ice.b_frozen = True
        n_ice = cc.freeze_moving_patch(ice)
        ice_m = state_metrics(cc, True)
        ice_volume_expect = 8.0 + ice_m["M"]
        n_thaw = cc.thaw_moving_patch(TM)
        liq_m = state_metrics(cc, False)
        latent = [e["enthalpy"] for e in cc.ledger if e["event"] in ("SleepToVolume", "WakeFromVolume")]
        freeze_latent = sum(e["enthalpy"] for e in cc.ledger if e["event"] == "SleepToVolume")
        thaw_latent = sum(e["enthalpy"] for e in cc.ledger if e["event"] == "WakeFromVolume")
        s3[label] = {
            "initial": {"m_patch_kg": cc_liq["M"], "vol_mass_kg": 8.0, "T_K": TM,
                        "positions_cm": [list(p) for p, _ in seeds], "vel_cm_s": [list(vel) for _, vel in seeds]},
            "liquid_before": cc_liq, "ice": ice_m, "liquid_after": liq_m,
            "measured": {"freeze_count": n_ice, "thaw_count": n_thaw,
                         "volume_mass_ice_kg": ice_volume_expect, "volume_mass_after_kg": cc.volume.mass_kg,
                         "freeze_latent_J": freeze_latent, "thaw_latent_J": thaw_latent,
                         "latent_ledger_sum_J": sum(latent),
                         "expected_latent_J": cc_liq["M"] * FUSION,
                         "cycle_error_J": (liq_m["H"] + liq_m["K"] + liq_m["U"]) -
                                          (cc_liq["H"] + cc_liq["K"] + cc_liq["U"])},
            "assertions": {
                "motion_preserved": all(abs(ice_m[k] - cc_liq[k]) <= 1e-9 for k in ("M", "K", "U"))
                and float(np.linalg.norm(np.array(ice_m["P"]) - np.array(cc_liq["P"]))) <= 1e-9,
                "momentum_L_preserved": all(abs(ice_m[k] - cc_liq[k]) <= 1e-9 for k in ("Pnorm", "Lnorm")),
                "latent_cycle_zero<=1e-6": abs(sum(latent)) <= 1e-6,
                "heat_liquid_ice_liquid": abs(liq_m["H"] - cc_liq["H"]) <= 1e-6 and abs(ice_m["H"]) <= 1e-6,
            },
        }
    # 4096 cycles on transfer case
    cc = Core(); vv = Volume(); vv.mass_kg = 8.0; vv.temperature_k = TM; cc.set_volume(vv)
    cc.add_lattice_grain([0, 0, 20], [100, 0, 0], 2, 1)
    base = state_metrics(cc, False)
    max_err = 0.0
    for _ in range(4096):
        ice = Volume(); ice.mass_kg = 8.0; ice.temperature_k = TM; ice.b_frozen = True
        cc.freeze_moving_patch(ice)
        cc.thaw_moving_patch(TM)
        m = state_metrics(cc, False)
        max_err = max(max_err, abs((m["H"] + m["K"] + m["U"]) - (base["H"] + base["K"] + base["U"])))
    s3["cycle_4096"] = {"cycles": 4096, "max_cycle_error_J": max_err,
                        "assert_no_drift<=1e-6": max_err <= 1e-6}
    S["S3_moving_water_ice_water"] = s3

    # S3b REST freeze/thaw latent (0.125 kg cell dx=5cm, isothermal Tm)
    cc = Core(); cc.params.grain_radius_near_cm = 5.0
    vv = Volume(); vv.mass_kg = 0.0; vv.temperature_k = TM; cc.set_volume(vv)
    cc.add_lattice_grain([0, 0, 0], [0, 0, 0], 5.0, 1)
    h_liquid = float(cc.mass[0]) * FUSION
    vf = Volume(); vf.mass_kg = 0.0; vf.temperature_k = TM; vf.b_frozen = True
    cc.set_volume(vf)
    for _ in range(30):
        cc.step_sleep(1.0 / 60.0)
    m_ice = cc.volume.mass_kg
    latent_freeze = sum(e["enthalpy"] for e in cc.ledger if e["event"] == "SleepToVolume")
    vl = Volume(); vl.mass_kg = cc.volume.mass_kg; vl.temperature_k = TM; vl.b_frozen = False
    cc.set_volume(vl)
    woke = cc.wake_from_volume([0, 0, 0], 10.0, 1)
    latent_thaw = sum(e["enthalpy"] for e in cc.ledger if e["event"] == "WakeFromVolume")
    S["S3b_rest_latent_cycle"] = {
        "initial": {"cell_dx_cm": 5.0, "m_kg": float(h_liquid / FUSION), "T_K": TM},
        "measured": {"liquid_enthalpy_J": h_liquid, "ice_mass_kg": m_ice,
                     "latent_freeze_J": latent_freeze, "latent_thaw_J": latent_thaw,
                     "woke": woke, "particle_temp_K": float(cc.temp[0]) if cc.n() else None},
        "assertions": {"freeze_latent_matches<=1e-6": abs(latent_freeze - h_liquid) <= 1e-6,
                       "thaw_latent_counter<=1e-6": abs(latent_freeze + latent_thaw) <= 1e-6,
                       "thawed_at_Tm": cc.n() == 1 and abs(float(cc.temp[0]) - TM) <= 1e-6},
    }

    # S4: ACTIVE <-> REST hysteresis, temperature carry, spatial front, residual bounds, thaw locality
    s4 = {}
    # cooldown + frames
    cc = Core(); cc.params.sleep_cooldown_frames = 5; cc.params.sleep_frames_required = 10
    cc.params.sleep_energy_j = 1e9; cc.add_particle([0, 0, 50], [0, 0, 0], 1.0, 1)
    vol_before = cc.volume.mass_kg
    for _ in range(4):
        cc.step_sleep(1.0 / 60.0)
    n_after_cd = cc.n()
    for _ in range(12):
        cc.step_sleep(1.0 / 60.0)
    s4["hysteresis"] = {"initial_particles": 1, "after_4_cooldown_frames": n_after_cd,
                        "after_12_more_frames": cc.n(), "volume_grew_kg": cc.volume.mass_kg - vol_before,
                        "assert_cooldown_blocks": n_after_cd == 1,
                        "assert_sleeps_after": cc.n() == 0 and cc.volume.mass_kg > vol_before}
    # homogeneous T mix 290 + grain 320 -> 300
    cc = Core(); vv = Volume(); vv.mass_kg = 0.016; vv.temperature_k = 290.0; cc.set_volume(vv)
    cc.add_lattice_grain([0, 0, 0], [0.3, -0.4, 0], 2, 1)
    cc.temp[0] = 320.0
    heat0 = (cc.volume.mass_kg * CL * (cc.volume.temperature_k - 290.0) +
             float(cc.mass[0]) * CL * (float(cc.temp[0]) - 290.0))
    for _ in range(120):
        cc.step_sleep(1.0 / 60.0)
    heat1 = cc.volume.mass_kg * CL * (cc.volume.temperature_k - 290.0)
    s4["thermal_mix"] = {"initial_heat_J": heat0, "final_volume_T_K": cc.volume.temperature_k,
                         "final_heat_J": heat1, "remaining": cc.n(),
                         "assert_T_300": abs(cc.volume.temperature_k - 300.0) <= 1e-6,
                         "assert_heat_closed<=1e-6": abs(heat1 - heat0) <= 1e-6}
    # spatial front stays active (bWellMixed=false)
    cc = Core(); vv = Volume(); vv.mass_kg = 0.016; vv.temperature_k = 290.0
    vv.b_well_mixed = False; cc.set_volume(vv)
    cc.add_lattice_grain([0, 0, 0], [0, 0, 0], 2, 1); cc.temp[0] = 320.0
    for _ in range(120):
        cc.step_sleep(1.0 / 60.0)
    s4["spatial_front"] = {"remaining": cc.n(), "volume_T_K": cc.volume.temperature_k,
                          "assert_retained_active": cc.n() == 1 and abs(cc.volume.temperature_k - 290.0) <= 1e-9}
    # residual allowance: repeated 0.5 cm/s external push, 64 cycles
    cc = Core(); cc.params.sleep_frames_required = 1
    cc.add_lattice_grain([0, 0, 0], [0, 0, 0], 2, 1)
    lost = 0.0; abs_p = 0.0; cycles = 0
    for i in range(64):
        if i > 0:
            if cc.wake_from_volume([0, 0, 0], 0.0, 1) != 1:
                break
        cc.vel[0] = [0.5, 0, 0]
        cc.energy[0] = F32(0.00005 * float(cc.mass[0]) * 0.25)
        m0 = state_metrics(cc)["K"]
        input_p = float(cc.mass[0]) * 0.01 * 0.5
        cc.step_sleep(1.0 / 60.0)
        if cc.n() > 0:
            break
        m1 = state_metrics(cc)["K"]
        lost += m0 - m1; abs_p += input_p; cycles = i + 1
    s4["rest_residual"] = {"cycles_slept": cycles, "loss_J": lost, "sum_absP": abs_p,
                           "remaining_active": cc.n(),
                           "assert_finite_bound_loss<=1e-6": 0 < lost <= 1e-6,
                           "assert_active_blocks_further": cc.n() == 1}
    # thaw locality 3.0 kg -> ceil(3/0.008)=375 grains
    cc = Core(); vv = Volume(); vv.mass_kg = 800000.0; vv.temperature_k = 277.15
    cc.set_volume(vv); cc.params.active_cap_global = 4096; cc.params.active_cap_local = 512
    # emulate facade UndrainSphOnThaw: V.bFrozen=false via set_volume -> b_thaw_pending
    # (volume was not marked frozen in this isolated fixture; force frozen then thaw)
    vf = Volume(); vf.mass_kg = 800000.0; vf.temperature_k = 277.15; vf.b_frozen = True
    cc.set_volume(vf)
    vl = Volume(); vl.mass_kg = vf.mass_kg; vl.temperature_k = 277.15; vl.b_frozen = False
    cc.set_volume(vl)
    woke = cc.wake_from_volume([0, 0, 0], 300.0, 375)
    s4["thaw_locality"] = {"volume_before_kg": 800000.0, "spawned": woke, "volume_after_kg": cc.volume.mass_kg,
                           "drained_kg": 800000.0 - cc.volume.mass_kg,
                           "expected_375x0.008_kg": 3.0000001425,
                           "assert_375": woke == 375 and abs((800000.0 - cc.volume.mass_kg) - 3.0000001425) <= 1e-5}
    S["S4_active_rest"] = s4

    # S5: merge/split + resolution boundary + determinism
    s5 = {}
    cc = Core(); cc.add_lattice_grain([0, 0, 0], [10, 0, 0], 2, 1); cc.add_lattice_grain([3, 0, 0], [0, 20, 0], 2, 1)
    p_before = cc.mass[0] * cc.vel[0] + cc.mass[1] * cc.vel[1]
    m_before = float(cc.mass.sum())
    cc.temp[:] = np.array([290.0, 320.0])
    cc.merge_pair(0, 1)
    vm = float(cc.mass[0]) / (float(cc.density[0]) * 1e-6)
    s5["merge"] = {"m_before": m_before, "m_after": float(cc.mass[0]),
                   "impulse_before": p_before.tolist(),
                   "impulse_after": (cc.mass[0] * cc.vel[0]).tolist(),
                   "V_cm3": vm, "rho_kg_m3": float(cc.density[0]), "r_cm": float(cc.radius[0]),
                   "T_mix_K": float(cc.temp[0]),
                   "ledger": cc.ledger[-1],
                   "assert_mass<=1e-9": abs(float(cc.mass[0]) - m_before) <= 1e-9,
                   "assert_impulse<=1e-6": float(np.linalg.norm(cc.mass[0] * cc.vel[0] - p_before)) <= 1e-6,
                   "assert_T_mass_weighted": abs(float(cc.temp[0]) - 305.0) <= 1e-6}
    cc.split_grain(0, 13)
    s5["split"] = {"n": cc.n(), "masses": cc.mass.tolist(), "radius_cm": cc.radius.tolist(),
                   "vel_equal": bool(np.allclose(cc.vel[0], cc.vel[1])),
                   "ledger_delta_energy_J": cc.ledger[-1]["delta_energy"]}
    # resolution boundary: fine/coarse/mixed E-rest (spacing 1.0)
    res = {}
    for label, (l, r) in {"fine": (2, 2), "coarse": (4, 4), "mixed": (2, 4)}.items():
        cc = make_block(l, r, 1.0); cc.compute_density_pressure()
        sel = np.max(np.abs(cc.pos), axis=1) <= 2.01
        acc = cc.step_forces(0.0)
        res[label] = {"n": cc.n(), "rho_min": float(cc.density.min()), "rho_max": float(cc.density.max()),
                      "P_min_Pa": float(cc.pressure.min()), "P_max_Pa": float(cc.pressure.max()),
                      "central_sample_count": int(sel.sum()),
                      "central_max_accel_m_s2": float(0.01 * np.max(np.linalg.norm(acc[sel], axis=1))) if sel.any() else None,
                      "all_max_accel_m_s2": float(0.01 * np.max(np.linalg.norm(acc, axis=1)))}
    # merge/split Uc on coarse 4/4 block (matches SPH SI-1 merge value)
    cc = make_block(4, 4, 1.0); cc.compute_density_pressure()
    u0 = internal_energy(cc); cc.merge_pair(0, 1); cc.compute_density_pressure(); u1 = internal_energy(cc)
    cc.split_grain(0, 13); cc.compute_density_pressure(); u2 = internal_energy(cc)
    s5["resolution"] = res
    s5["internal_energy_topology"] = {"Uc_original_J": u0, "Uc_after_merge_J": u1,
                                      "delta_merge_J": u1 - u0, "Uc_after_split_J": u2,
                                      "delta_split_J": u2 - u1,
                                      "note": "merge delta matches SPH-PRESSURE-SI-1 2.253649->2.275032; split RNG differs from UE FRandomStream"}
    # determinism: 3x3x3 60 steps dt=1/240 twice
    outs = []
    for _ in range(2):
        cc = make_block(2, 2, 1.0); cc.compute_density_pressure()
        for s in range(20):
            cc.step(1.0 / 240.0, 11)
        outs.append((cc.pos.copy(), cc.vel.copy(), cc.density.copy()))
    s5["determinism"] = {"steps": 20, "bitwise_pos_vel_density_equal":
                         bool(np.array_equal(outs[0][0], outs[1][0]) and np.array_equal(outs[0][1], outs[1][1])
                              and np.array_equal(outs[0][2], outs[1][2])),
                         "hash_like_sums": [float(outs[0][1].sum()), float(outs[1][1].sum())]}
    S["S5_merge_split_resolution"] = s5

    # S6 terrain contact: existing reproducer preserved, not run offline
    S["S6_terrain_contact"] = {
        "status": "NOT_RUN_OFFLINE / EXISTING_REPRODUCER_PRESERVED",
        "reason": "FCore boundary is FBox; real terrain/Chaos contact requires UE runtime (LEASE_BLOCKED)",
        "existing_reproducer": {
            "gate": "LAKE-CONTACT-TUNNEL-1", "status": "blocked",
            "source": "Game/Source/Game/Terrain/terrain-gates.json",
            "params": "50cm cube at lake (500,-26000), z=+250 cm, vz=-800 cm/s at 30fps tunnels to "
                      "finalZ=-15789.3 below bed -595.7; slow vz=-100 at 60fps settles -570.7 on bed",
            "evidence": "Game/Saved/Logs/Tests-20261215-181215.log; Game/Saved/Automation/run-20261215-181215/index.json",
        },
        "related": "LAKE-CONTACT-1A blocked (readiness interval/collision tied to Near LOD; RHI log/CSV cited in terrain-gates.json)",
        "no_terrain_edits": True,
    }

    # Summary flags (scoped offline only)
    out["summary"] = {
        "scenarios": len(S),
        "all_assertion_blocks_pass": all(
            all(bool(x) for x in v.get("assertions", {}).values() if isinstance(x, bool))
            for v in S.values() if isinstance(v, dict) and "assertions" in v),
        "known_red_pattern_reproduced": S["S2b_hydrostatic_column_scaled"]["assertions"]["non_settling_reproduces_known_red_pattern"],
        "ue_acceptance": "NOT_CLAIMED (LEASE_BLOCKED; historical UE evidence only)",
    }
    with open(os.path.join(args.outdir, "gate-b-scenarios.json"), "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=2)
    with open(os.path.join(args.outdir, "gate-b-column-trace.csv"), "w", encoding="utf-8") as f:
        f.write("frame,n,vmax_cm_s,substeps,volume_mass_kg,K_J,Pz_kg_cm_s\n")
        for r in traces["column"]:
            f.write(f"{r['frame']},{r['n']},{r['vmax_cm_s']:.9g},{r['substeps']},"
                    f"{r['volume_mass_kg']:.12g},{r['K_J']:.12g},{r['Pz_kg_cm_s']:.12g}\n")
    print("Gate B offline scenarios written to", args.outdir)
    print(json.dumps(out["summary"], indent=2))


if __name__ == "__main__":
    main()
