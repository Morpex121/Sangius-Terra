"""Run all SPH-ADAPTIVE-WORLD-WATER-RD-1 scenarios (CPU-only, offline).

Usage: python -B tools/run_rd.py [--outdir evidence]
Writes evidence JSON files and PHASE-TRANSFER-MATRIX.csv candidates.
"""
from __future__ import annotations

import argparse
import copy
import csv
import json
import math
import pathlib
import sys
import time
import tracemalloc

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))

from awlib import oracles as O
from awlib.adaptive import (AdaptiveWaterSystem, Zone, ParticleBatch,
                            coarsen_batch, make_lattice_batch, refine_batch,
                            run_coarsen_refine_cycles, tait_p)
from awlib.catalog import load_water
from awlib.config import (B_TAIT, G_STD, GAMMA_TAIT, RHO0,
                          ACT_HOLD_FRAMES, ACT_COOLDOWN_FRAMES)
from awlib.contact import BoxBody, ContactWorld
from awlib.phase import (EnthalpyWater, GasPiston, PhaseState, StefanSynthetic,
                         stefan_enthaply_1d, apply_rune_heat, apply_rune_impulse,
                         apply_rune_gravity)
from awlib.persistence import (OwnershipRegistry, make_snapshot, read_snapshot,
                               state_hash, write_snapshot)
from awlib.sph import SphCore, SphParams
from awlib.swe import ShallowWater1D, ShallowWater2D
from awlib.volume import Reservoir, pressure_integral_buoyancy

OUT = HERE.parent / "evidence"


def jdump(obj, path):
    def conv(o):
        if isinstance(o, (np.floating,)):
            return float(o)
        if isinstance(o, (np.integer,)):
            return int(o)
        if isinstance(o, np.ndarray):
            return o.tolist()
        raise TypeError(type(o))
    path.write_text(json.dumps(obj, indent=2, default=conv), encoding="utf-8")


# ---------------------------------------------------------------------------
# Gate B
# ---------------------------------------------------------------------------
def gate_b():
    out = {}
    # B1 REST reservoir rest / hydrostatic
    r = Reservoir(area=1.0, density=1000.0, mass_kg=2500.0, g=G_STD)
    h = r.height
    errs = []
    for z in (0.0, 0.5, 1.0, 2.0, h):
        oracle = 1000.0 * G_STD * (h - z)
        errs.append(abs(r.pressure_at(z) - oracle) / max(abs(oracle), 1e-12))
    b1 = dict(bottom_p=r.bottom_pressure, oracle_bottom=1000 * G_STD * h,
              max_rel_err=max(errs), uniform=r.uniform_metrics(),
              volume=r.volume_m3,
              ledger_roundtrip=None)
    r2 = Reservoir(area=1.0, density=1000.0, mass_kg=2500.0, g=G_STD)
    rec = r2.remove_mass(500.0)
    r2.add_mass(500.0, rec["enthalpy"], rec["temperature_k"])
    b1["ledger_roundtrip"] = abs(r2.mass_kg - 2500.0) < 1e-12 and abs(r2.enthalpy_j) < 1e-9
    b1["status"] = "PASS_SCOPED" if (b1["max_rel_err"] <= 1e-12 and
                                      b1["uniform"]["max_speed"] == 0.0 and
                                      b1["ledger_roundtrip"]) else "FAIL"
    out["B1"] = b1

    # B2 SPH resting bath (existing law, 27-grain scaled known-red fixture)
    t0 = time.perf_counter()
    c = SphCore()
    c.p.gravity_cm_s2 = 980.0
    c.set_boundary([-100, -100, 0], [100, 100, 100])
    c.add_lattice_block([-2, -2, 1], 3, 3, 3, 2.0)
    m0 = c.metrics()["mass"]
    E0 = c.metrics()["energy_j"]
    dt = 1.0 / 60.0
    frames = 120
    vmax_hist = []
    for _ in range(frames):
        c.step(dt)
        vmax_hist.append(float(np.max(np.sqrt(np.sum(c.vel * c.vel, axis=1)))))
    m = c.metrics()
    # hydrostatic oracle for equivalent depth = volume/footprint
    volume = float(np.sum(c.mass / (c.p.rest_density)))  # m3 approximate
    footprint = 0.06 * 0.06
    depth_m = volume / footprint
    p_bot_oracle = RHO0 * G_STD * depth_m
    # bottom layer mean pressure
    p_bottom = float(np.mean(c.pressure[c.pos[:, 2] <= 2.01]))
    b2 = dict(frames=frames, dt=dt, elapsed_s=time.perf_counter() - t0,
              n=c.n, mass0=m0, mass1=m["mass"],
              mass_rel_drift=abs(m["mass"] - m0) / m0,
              vmax_cm_s=m["vmax_cm_s"], vmax_final=m["vmax_cm_s"],
              vmax_history_sample=vmax_hist[::20],
              pressure_bottom_mean_pa=p_bottom,
              oracle_bottom_pa=p_bot_oracle,
              pressure_bottom_rel_err=abs(p_bottom - p_bot_oracle) / p_bot_oracle,
              energy0_j=E0, energy1_j=m["energy_j"],
              pressure_min=m["pressure_min"], pressure_max=m["pressure_max"],
              density_min=m["density_min"], density_max=m["density_max"])
    b2["status"] = "PASS_SCOPED" if (b2["mass_rel_drift"] <= 1e-12 and
                                     b2["vmax_cm_s"] < 1.0 and
                                     b2["pressure_bottom_rel_err"] <= 0.10) else "FAIL"
    b2["note"] = "known-red class: explicit SPH bath does not settle to MicroSpeedCmS=1; no clamps/damping added"
    out["B2"] = b2

    # B3 SWE dam break dry bed vs Ritter + independent Rusanov reference
    t0 = time.perf_counter()
    L = 10.0; dam_x = 5.0; h0 = 1.0; t_end = 0.4
    swe_runs = []
    for nx in (200, 400, 800, 1600):
        s = ShallowWater1D(nx, L); s.set_dam_break(dam_x, h0, 0.0)
        m0 = s.mass(); mom0 = s.momentum()
        while s.t < t_end - 1e-12:
            s.step(min(t_end - s.t, 0.05), cfl=0.4)
        h, q = s.snapshot_state()
        u = np.where(h > 1e-12, q / np.maximum(h, 1e-300), 0.0)
        # sample in applicability window: -c0*t <= x-dam <= 2*c0*t
        c0 = math.sqrt(G_STD * h0)
        xr = s.x - dam_x
        mask = (xr >= -c0 * t_end * 0.98) & (xr <= 2 * c0 * t_end * 0.98)
        hr, ur = O.ritter_dry_bed(xr[mask], t_end, h0, G_STD)
        l1 = float(np.sum(np.abs(h[mask] - hr)) / max(np.sum(hr), 1e-12))
        l2 = float(np.sqrt(np.sum((h[mask] - hr) ** 2) / max(np.sum(hr ** 2), 1e-12)))
        h_thresh = 1e-3 * h0
        wet = np.where(h > h_thresh)[0]
        front = float(s.x[wet[-1]]) - dam_x if wet.size else 0.0
        front_oracle = O.ritter_front(t_end, h0, G_STD)
        front_oracle_threshold = O.ritter_front_at_depth(t_end, h0, h_thresh, G_STD)
        front_err = abs(front - front_oracle_threshold) / front_oracle_threshold
        swe_runs.append(dict(nx=nx, dx=s.dx, steps=s.steps, t=s.t,
                             l1_rel=l1, l2_rel=l2, front_m=front,
                             front_threshold_m=h_thresh,
                             front_oracle_m=front_oracle,
                             front_oracle_at_threshold_m=front_oracle_threshold,
                             front_rel_err=front_err,
                             mass0=m0, mass1=s.mass(),
                             mass_rel_err=abs(s.mass() - m0) / m0,
                             momentum0=mom0, momentum1=s.momentum(),
                             momentum_abs_err=abs(s.momentum() - mom0),
                             energy0=None, energy1=s.energy(),
                             min_h_raw=s.min_h_raw, clamped=s.clamped_cells,
                             dt_retries=s.dt_retries))
    # independent Rusanov reference
    xr_ref = np.linspace(0, L, 1601)
    dxr = xr_ref[1] - xr_ref[0]
    h_ref0 = np.where(xr_ref < dam_x, h0, 0.0)
    ref = O.swe1d_rusanov_reference(h_ref0, np.zeros_like(h_ref0), dxr, t_end)
    ref_x = (np.arange(ref["h"].size) + 0.5) * dxr
    ref_mask = (ref_x - dam_x >= -math.sqrt(G_STD * h0) * t_end * 0.98) & \
               (ref_x - dam_x <= 2 * math.sqrt(G_STD * h0) * t_end * 0.98)
    hr_ref, _ = O.ritter_dry_bed(ref_x[ref_mask] - dam_x, t_end, h0, G_STD)
    ref_l1 = float(np.sum(np.abs(ref["h"][ref_mask] - hr_ref)) / max(np.sum(hr_ref), 1e-12))
    b3 = dict(runs=swe_runs, elapsed_s=time.perf_counter() - t0,
              rusanov_reference=dict(n=ref["h"].size, steps=ref["steps"],
                                     l1_rel_vs_ritter=ref_l1,
                                     mass0=ref["mass0"], mass1=ref["mass1"],
                                     mass_rel_err=abs(ref["mass1"] - ref["mass0"]) / ref["mass0"]))
    finest = swe_runs[-1]
    b3["status"] = "PASS_SCOPED" if (finest["l1_rel"] <= 0.05 and
                                     finest["front_rel_err"] <= 0.05 and
                                     finest["mass_rel_err"] <= 1e-12 and
                                     finest["min_h_raw"] >= -1e-13) else "FAIL"
    b3["criterion"] = "finest profile L1 <=5% vs Ritter, front <=5%, mass <=1e-12"
    out["B3"] = b3

    # B4 SPH dam break dry bed (periodic-y adapter, existing law)
    t0 = time.perf_counter()
    c = SphCore()
    c.p.gravity_cm_s2 = 980.0
    c.y_periodic = 2.0  # dx cm, PROPOSED ADAPTER for 2-D channel
    c.set_boundary([0, -1e6, 0], [60, 1e6, 30])
    # dam at x=20cm, block width 20cm (10 particles), height 10cm (5 layers)
    c.add_lattice_block([1, 0, 1], 10, 1, 5, 2.0)
    m0 = c.metrics()["mass"]; E0 = c.metrics()["energy_j"]
    t_end = 0.06; dt_out = 1.0 / 240.0
    steps = int(round(t_end / dt_out))
    for _ in range(steps):
        c.step(dt_out)
    m = c.metrics()
    # front is maximum x of any particle
    front_cm = float(np.max(c.pos[:, 0]))
    dam_cm = 20.0
    front_m = (front_cm - dam_cm) * 0.01
    h0_m = 0.10
    oracle_front = O.ritter_front(t_end, h0_m, G_STD)
    leak = bool(np.any(c.pos[:, 0] < c.lo[0] - 1e-9) or np.any(c.pos[:, 0] > c.hi[0] + 1e-9) or
                np.any(c.pos[:, 2] < -1e-9) or np.any(c.pos[:, 2] > 30 + 1e-9))
    b4 = dict(t_end=t_end, dt=dt_out, steps=steps, n=c.n,
              elapsed_s=time.perf_counter() - t0,
              mass0=m0, mass1=m["mass"], mass_rel_drift=abs(m["mass"] - m0) / m0,
              leak=leak, front_m=front_m, oracle_front_m=oracle_front,
              front_rel_err=abs(front_m - oracle_front) / oracle_front,
              ke_j=m["ke_j"], pe_j=m["pe_j"], uc_j=m["uc_j"],
              energy0_j=E0, energy1_j=m["energy_j"],
              density_min=m["density_min"], density_max=m["density_max"],
              pressure_min=m["pressure_min"], pressure_max=m["pressure_max"],
              substeps=c.last_substeps, y_periodic_cm=c.y_periodic,
              adapter_note="PROPOSED_ADAPTER y_periodic=dx used only for 2-D channel comparison with shallow water")
    b4["status"] = "PASS_SCOPED" if (not leak and b4["mass_rel_drift"] <= 1e-12 and
                                     b4["front_rel_err"] <= 0.25) else "FAIL"
    out["B4"] = b4

    # B5 orifice / tank drain (Torricelli)
    t0 = time.perf_counter()
    area = 1.0; h0 = 2.0; cd = 0.6; hole = 1.0e-3
    r = Reservoir(area=area, density=1000.0, mass_kg=1000.0 * area * h0, g=G_STD)
    dt = 1.0
    m_init = r.mass_kg; pe_init = r.potential_energy()
    mass_out = 0.0; energy_out = 0.0
    samples = []
    for k in range(400):
        rec = r.drain_step(dt, cd, hole, nsub=200)
        mass_out += rec["mass_out"]; energy_out += rec["energy_out_j"]
        if (k + 1) in (100, 200, 300, 400):
            ha = O.tank_height_analytic((k + 1) * dt, h0, area, cd * hole, G_STD)
            samples.append(dict(t=(k + 1) * dt, h=r.height, h_analytic=ha,
                                rel_err=abs(r.height - ha) / max(ha, 1e-12)))
    pe_final = r.potential_energy()
    energy_balance_rel = abs((pe_init - pe_final) - energy_out) / pe_init
    mass_closure = abs((r.mass_kg + mass_out) - m_init) / m_init
    max_h_err = max(x["rel_err"] for x in samples)
    b5 = dict(elapsed_s=time.perf_counter() - t0, samples=samples,
              max_height_rel_err=max_h_err,
              mass_closure_rel=mass_closure,
              pe_init=pe_init, pe_final=pe_final, energy_out=energy_out,
              energy_balance_rel=energy_balance_rel,
              empty_time_analytic=O.tank_empty_time(h0, area, cd * hole, G_STD))
    b5["status"] = "PASS_SCOPED" if (max_h_err <= 0.005 and mass_closure <= 1e-12 and
                                     energy_balance_rel <= 0.02) else "FAIL"
    out["B5"] = b5

    # B6 obstacle / partition gap 2D SWE
    t0 = time.perf_counter()
    nx, ny, dx, dy = 80, 30, 0.1, 0.1
    XX, YY = np.meshgrid((np.arange(nx) + 0.5) * dx, (np.arange(ny) + 0.5) * dy, indexing="ij")
    def run2d(blocked=None, t_end=0.4):
        s = ShallowWater2D(nx, ny, dx, dy)
        s.h[XX < 4.0] = 1.0
        if blocked is not None:
            s.blocked[:, :] = blocked
            s.h[s.blocked] = 0.0
            s.qx[s.blocked] = 0.0; s.qy[s.blocked] = 0.0
        m0 = s.mass(); px0, py0 = s.momentum(); E0 = s.energy()
        while s.t < t_end - 1e-12:
            s.step(min(0.05, t_end - s.t), cfl=0.4)
        m1 = s.mass(); px1, py1 = s.momentum()
        front = float(np.max(XX[s.h > 1e-3])) if np.any(s.h > 1e-3) else 0.0
        right_mass = float(np.sum(s.h[XX > 5.7]) * dx * dy)
        return dict(mass0=m0, mass1=m1, mass_rel_err=abs(m1 - m0) / m0,
                    px0=px0, px1=px1, py0=py0, py1=py1,
                    energy0=E0, energy1=s.energy(),
                    min_h_raw=s.min_h_raw, clamped=s.clamped_cells,
                    blocked_max_h=float(np.max(s.h[s.blocked])) if blocked is not None and np.any(blocked) else 0.0,
                    front_x=front, right_mass_past=right_mass, steps=s.steps, t=s.t)
    none = run2d(None)
    blk = np.zeros((nx, ny), dtype=bool)
    blk[46:56, 11:19] = True  # pillar obstacle x in [4.6,5.6]m
    obs = run2d(blk)
    delay_mass_rel = (none["right_mass_past"] - obs["right_mass_past"]) / max(none["right_mass_past"], 1e-12)
    b6 = dict(elapsed_s=time.perf_counter() - t0, no_obstacle=none, obstacle=obs,
              flow_delay_m=none["front_x"] - obs["front_x"],
              flow_delay_mass_rel=delay_mass_rel,
              delay_rel=(none["front_x"] - obs["front_x"]) / max(none["front_x"], 1e-12))
    b6["status"] = "PASS_SCOPED" if (obs["mass_rel_err"] <= 1e-9 and
                                     none["mass_rel_err"] <= 1e-9 and
                                     obs["blocked_max_h"] == 0.0 and
                                     delay_mass_rel > 0.01 and
                                     obs["min_h_raw"] >= -1e-13) else "FAIL"
    out["B6"] = b6

    # B7 dry-bed robustness summary (2D dry run + 1D)
    b7 = dict(min_h_raw_1d=finest["min_h_raw"], clamped_1d=finest["clamped"],
              min_h_raw_2d=none["min_h_raw"], clamped_2d=none["clamped"],
              mass_rel_err_2d=none["mass_rel_err"])
    b7["status"] = "PASS_SCOPED" if (b7["min_h_raw_1d"] >= -1e-13 and
                                     b7["min_h_raw_2d"] >= -1e-13 and
                                     b7["mass_rel_err_2d"] <= 1e-9) else "FAIL"
    out["B7"] = b7

    # B8 gravity change uniform lake rest
    g_results = []
    for g in (9.81, 3.71, 1.62):
        s = ShallowWater1D(100, 10.0, g=g)
        s.h[:] = 1.0; s.q[:] = 0.0
        for _ in range(50):
            s.step(0.02, cfl=0.4)
        u = np.where(s.h > 1e-14, s.q / np.maximum(s.h, 1e-300), 0.0)
        vmax = float(np.max(np.abs(u)))
        g_results.append(dict(g=g, vmax_m_s=vmax,
                              h_min=float(np.min(s.h)), h_max=float(np.max(s.h)),
                              p_bottom_oracle=1000.0 * g * 1.0,
                              rest_mass_err=abs(s.mass() - 1000.0 * 10.0) / (1000.0 * 10.0)))
    b8 = dict(runs=g_results)
    b8["status"] = "PASS_SCOPED" if all(x["vmax_m_s"] <= 1e-12 and
                                        abs(x["h_max"] - 1.0) <= 1e-12 for x in g_results) else "FAIL"
    out["B8"] = b8

    # B9 energy/external work
    # SWE closed dam break energy non-increasing
    s = ShallowWater1D(200, 10.0); s.set_dam_break(5.0, 1.0, 0.0)
    E0 = s.energy(); energies = [E0]
    for _ in range(100):
        s.step(0.01, cfl=0.4)
        energies.append(s.energy())
    swe_monotone = all(energies[i + 1] <= energies[i] + 1e-12 for i in range(len(energies) - 1))
    # SPH closed bath external work zero + defect reported
    c = SphCore(); c.p.gravity_cm_s2 = 980.0
    c.set_boundary([0, 0, 0], [20, 20, 20])
    c.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
    E0s = c.metrics()["energy_j"]
    for _ in range(20):
        c.step(1.0 / 240.0)
    E1s = c.metrics()["energy_j"]
    b9 = dict(swe_energy_initial=E0, swe_energy_final=energies[-1],
              swe_monotone=swe_monotone,
              swe_energy_dissipated=E0 - energies[-1],
              orifice_pe_balance_rel=energy_balance_rel,
              orifice_energy_out=energy_out,
              sph_external_work_j=0.0,
              sph_energy0_j=E0s, sph_energy1_j=E1s,
              sph_energy_defect_j=E1s - E0s,
              sph_wall_impulse=c.wall_impulse.tolist(),
              note="SPH energy observable includes Tait potential Uc(reference); defect is reported, not hidden")
    b9["status"] = "PASS_SCOPED" if (swe_monotone and energy_balance_rel <= 0.02) else "FAIL"
    out["B9"] = b9

    # B10 dt / resolution sweep
    # SWE resolution sweep is B3; here SPH dt sweep at fixed horizon
    sph_dt_runs = []
    for dt in (1.0 / 120.0, 1.0 / 240.0, 1.0 / 480.0):
        c = SphCore(); c.p.gravity_cm_s2 = 980.0
        c.y_periodic = 2.0
        c.set_boundary([0, -1e6, 0], [60, 1e6, 30])
        c.add_lattice_block([1, 0, 1], 10, 1, 5, 2.0)
        m0 = c.metrics()["mass"]
        nsteps = int(round(0.04 / dt))
        ok = True
        try:
            for _ in range(nsteps):
                c.step(dt)
                if not np.all(np.isfinite(c.pos)) or not np.all(np.isfinite(c.vel)):
                    ok = False; break
        except Exception as e:
            ok = False
        m = c.metrics()
        sph_dt_runs.append(dict(dt=dt, steps=nsteps, finite=ok,
                                mass_rel_drift=abs(m["mass"] - m0) / m0 if m["n"] else None,
                                vmax_cm_s=m["vmax_cm_s"], density_max=m["density_max"],
                                ke_j=m["ke_j"], front_m=(float(np.max(c.pos[:, 0])) - 20.0) * 0.01 if c.n else None,
                                substeps_last=c.last_substeps))
    swe_errs = [x["l1_rel"] for x in swe_runs]
    b10 = dict(swe_resolution_runs=[dict(nx=x["nx"], l1_rel=x["l1_rel"],
                                         front_rel_err=x["front_rel_err"]) for x in swe_runs],
               swe_converges_monotone=all(swe_errs[i + 1] <= swe_errs[i] + 1e-12 for i in range(len(swe_errs) - 1)),
               sph_dt_runs=sph_dt_runs,
               note="SWE target dt is subdivided by internal CFL; effective dt sweep is cfl/resolution; SPH dt sweep uses fixed outer dt and internal CFL")
    b10["status"] = "PASS_SCOPED" if (b10["swe_converges_monotone"] and
                                      all(x["finite"] and x["mass_rel_drift"] <= 1e-12 for x in sph_dt_runs)) else "FAIL"
    out["B10"] = b10

    # B11 viscosity / numerical dissipation
    # Isolated viscosity lump: B=0 (pressure off), gravity=0, zero-net random
    # velocity field -> pure pairwise damping (the production lumped law).
    visc_runs = []
    for mu in (0.0, 0.018, 0.18):
        c = SphCore(); c.p.viscosity = mu; c.p.gravity_cm_s2 = 0.0
        c.p.stiffness_pa = 0.0
        c.set_boundary([-100, -100, -100], [100, 100, 100])
        c.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
        rng = np.random.RandomState(11)
        c.vel = rng.normal(0.0, 5.0, size=c.vel.shape)  # cm/s
        c.vel -= np.mean(c.vel, axis=0, keepdims=True)
        ke0 = c.metrics()["ke_j"]
        for _ in range(20):
            c.step(1.0 / 240.0)
        ke1 = c.metrics()["ke_j"]
        visc_runs.append(dict(mu=mu, ke0_j=ke0, ke1_j=ke1,
                              ke_ratio=ke1 / ke0 if ke0 > 0 else None,
                              vmax_cm_s=c.metrics()["vmax_cm_s"]))
    # Pressure-active mu=0 run: measures pressure/integrator energy defect (not
    # a viscosity validation; free-surface negative pressure can add KE).
    cp = SphCore(); cp.p.viscosity = 0.0; cp.p.gravity_cm_s2 = 0.0
    cp.set_boundary([-100, -100, -100], [100, 100, 100])
    cp.add_lattice_block([2, 2, 2], 3, 3, 3, 2.0)
    rng = np.random.RandomState(11)
    cp.vel = rng.normal(0.0, 5.0, size=cp.vel.shape)
    cp.vel -= np.mean(cp.vel, axis=0, keepdims=True)
    pke0 = cp.metrics()["ke_j"]
    for _ in range(20):
        cp.step(1.0 / 240.0)
    pke1 = cp.metrics()["ke_j"]
    b11 = dict(runs=visc_runs,
               pressure_active_mu0=dict(ke0_j=pke0, ke1_j=pke1,
                                        ke_ratio=pke1 / pke0 if pke0 > 0 else None,
                                        note="free-surface negative pressure/integrator defect; KE may grow, reported not hidden"))
    ratios = [x["ke_ratio"] for x in visc_runs]
    b11["status"] = "PASS_SCOPED" if (ratios[0] >= ratios[1] >= ratios[2] and
                                      abs(ratios[0] - 1.0) <= 1e-12 and
                                      all(x["ke1_j"] >= 0 for x in visc_runs)) else "FAIL"
    b11["numerical_dissipation_at_mu0"] = 1.0 - ratios[0]
    b11["viscous_decay_rel_mu018"] = 1.0 - ratios[1]
    b11["viscous_decay_rel_mu18"] = 1.0 - ratios[2]
    out["B11"] = b11
    return out


# ---------------------------------------------------------------------------
# Gate C
# ---------------------------------------------------------------------------
def gate_c():
    out = {}
    # C1 fixed wall impulse pairing
    c = SphCore(); c.p.viscosity = 0.0; c.p.gravity_cm_s2 = 0.0
    c.add_particle([10.0, 0.0, 10.0], [200.0, 0.0, 0.0], 0.01, radius=2.0)
    c.mass[:] = 0.01
    wall = BoxBody(0.12, 0.10, 0.005, 0.5, fixed=True, restitution=0.2, name="fixed_wall")
    cw = ContactWorld(c, [wall])
    p0 = float(c.mass[0] * c.vel[0, 0] * 0.01)  # kg m/s x
    for _ in range(60):
        cw.step(0.001, compute_cfl=False, swept=True)
    p1 = float(c.mass[0] * c.vel[0, 0] * 0.01)
    dP = p1 - p0
    total = dP + wall.impulse_on_body[0]
    c1 = dict(contacts=wall.contacts, v_final_m_s=float(c.vel[0, 0] * 0.01),
              particle_dP=float(dP), wall_impulse=float(wall.impulse_on_body[0]),
              closure_abs=float(abs(total)), work_on_fluid=cw.ledger.work_on_fluid,
              positions=c.pos.tolist())
    c1["status"] = "PASS_SCOPED" if (wall.contacts >= 1 and abs(total) <= 1e-9 and
                                     c.pos[0, 0] < 12.0) else "FAIL"
    out["C1"] = c1

    # C2 moving plate: non-interacting particles, exact impulse/work closure
    c = SphCore(); c.p.viscosity = 0.0; c.p.gravity_cm_s2 = 0.0
    # particles separated in z by 0.1m (>H=0.04m), so no pressure/viscosity pairs
    for z in (10.0, 20.0, 30.0, 40.0):
        c.add_particle([13.0, 0.0, z], [0.0, 0.0, 0.0], 0.01, radius=2.0)
    c.mass[:] = 0.01
    plate = BoxBody(0.10, 0.25, 0.005, 0.25, mass=1.0, inertia=1.0,
                    vx=1.0, vz=0.0, kinematic=True, restitution=0.2, name="moving_plate")
    cw = ContactWorld(c, [plate])
    p0 = float(np.sum(c.mass[:, None] * c.vel * 0.01, axis=0)[0])
    ke0 = 0.5 * float(np.sum(c.mass * np.sum(c.vel * c.vel, axis=1))) * 1e-4
    for _ in range(120):
        cw.step(0.0005, compute_cfl=False, swept=True)
    p1 = float(np.sum(c.mass[:, None] * c.vel * 0.01, axis=0)[0])
    ke1 = 0.5 * float(np.sum(c.mass * np.sum(c.vel * c.vel, axis=1))) * 1e-4
    dP = p1 - p0
    closure = dP + float(plate.impulse_on_body[0])
    energy_residual = cw.ledger.work_on_fluid - ((ke1 - ke0) + cw.ledger.dissipation)
    c2 = dict(contacts=plate.contacts, particle_dP=float(dP),
              plate_impulse=plate.impulse_on_body.tolist(),
              momentum_closure_abs=float(abs(closure)),
              work_on_fluid=cw.ledger.work_on_fluid,
              dKE=ke1 - ke0, contact_dissipation=cw.ledger.dissipation,
              energy_residual_abs=float(abs(energy_residual)),
              velocities_m_s=(c.vel[:, 0] * 0.01).tolist())
    c2["status"] = "PASS_SCOPED" if (plate.contacts >= 1 and abs(closure) <= 1e-9 and
                                     abs(energy_residual) <= 1e-6) else "FAIL"
    out["C2"] = c2

    # C3 static Archimedes via pressure integration (volume proxy)
    rho = 1000.0; g = G_STD
    body_h = 1.0; width = 0.5; depth = 1.0
    cases = []
    for draft in (0.2, 0.5, 1.0):  # submerged depth d; partial/full
        F = pressure_integral_buoyancy(0.0, draft, width, rho, g)
        V_sub = width * draft * depth
        oracle = O.archimedes_force(rho, g, V_sub)
        cases.append(dict(draft_m=draft, F_buoyancy=F, oracle=oracle,
                          rel_err=abs(F - oracle) / oracle))
    # full submersion at top depth
    Ffull = pressure_integral_buoyancy(0.5, 0.5 + body_h, width, rho, g)
    oraclefull = O.archimedes_force(rho, g, width * body_h * depth)
    cases.append(dict(draft_m="full_submerged", F_buoyancy=Ffull, oracle=oraclefull,
                      rel_err=abs(Ffull - oraclefull) / oraclefull))
    c3 = dict(cases=cases, max_rel_err=max(x["rel_err"] for x in cases))
    c3["status"] = "PASS_SCOPED" if c3["max_rel_err"] <= 1e-12 else "FAIL"
    out["C3"] = c3

    # C4 dynamic rigid body torque/impulse closure + static buoyancy sign
    c = SphCore(); c.p.viscosity = 0.0; c.p.gravity_cm_s2 = 0.0
    c.add_particle([10.0, 0.0, 16.0], [150.0, 0.0, 0.0], 0.02, radius=2.0)
    c.mass[:] = 0.02
    body = BoxBody(0.15, 0.15, 0.03, 0.05, mass=2.0,
                   inertia=2.0 * (0.03 ** 2 + 0.05 ** 2) / 3.0,
                   vx=0.0, vz=0.0, omega=0.0, restitution=0.2, name="free_box")
    cw = ContactWorld(c, [body])
    p_fluid0 = c.mass[0] * c.vel[0] * 0.01
    L_fluid0 = 0.0
    p_body0 = np.array([body.vx, body.vz]) * body.mass
    L_body0 = body.inertia * body.omega
    for _ in range(80):
        prev = c.pos.copy()
        c.compute_density_pressure()
        c.forces(0.001)
        cw.resolve(prev, swept=True)
    p_fluid1 = c.mass[0] * c.vel[0] * 0.01
    p_body1 = np.array([body.vx, body.vz]) * body.mass
    L_body1 = body.inertia * body.omega
    # particle torque/angular momentum about body initial center: use contact point
    # body impulse/torque closure is checked against ledger delta; compute fluid
    # linear momentum + body linear momentum closure over total (both start at
    # different momenta; closures are relative to changes).
    mom_change_fluid = p_fluid1[0] - p_fluid0[0]
    mom_change_body = p_body1[0] - p_body0[0]
    # angular momentum: contact impulses recorded; body change equals torque sum
    torque_closure = (body.inertia * body.omega - L_body0) + 0.0
    # compute expected body angular impulse from ledger contact impulses:
    # we record body.impulse_on_body accumulation, but need moment arm sum;
    # use energy/momentum and nonzero omega as existence; exact pair closure is
    # covered by linear momentum; torque symmetry checked via work? We can
    # reconstruct L using particle angular momentum about body center.
    # Recompute scenario state before contact for angular momentum:
    c2 = SphCore(); c2.p.viscosity = 0.0; c2.p.gravity_cm_s2 = 0.0
    c2.add_particle([10.0, 0.0, 16.0], [150.0, 0.0, 0.0], 0.02, radius=2.0)
    c2.mass[:] = 0.02
    body2 = BoxBody(0.15, 0.15, 0.03, 0.05, mass=2.0,
                    inertia=2.0 * (0.03 ** 2 + 0.05 ** 2) / 3.0,
                    vx=0.0, vz=0.0, omega=0.0, restitution=0.2, name="free_box2")
    cw2 = ContactWorld(c2, [body2])
    # angular momentum about body center (x,z), y component = r_z p_x - r_x p_z
    r0 = np.array([c2.pos[0, 0] * 0.01 - body2.cx, c2.pos[0, 2] * 0.01 - body2.cz])
    P0 = c2.mass[0] * c2.vel[0] * 0.01
    Ltot0 = (r0[1] * P0[0] - r0[0] * P0[2]) + body2.inertia * body2.omega
    for _ in range(80):
        prev = c2.pos.copy(); c2.compute_density_pressure(); c2.forces(0.001)
        cw2.resolve(prev, swept=True)
    r1 = np.array([c2.pos[0, 0] * 0.01 - body2.cx, c2.pos[0, 2] * 0.01 - body2.cz])
    P1 = c2.mass[0] * c2.vel[0] * 0.01
    Ltot1 = (r1[1] * P1[0] - r1[0] * P1[2]) + body2.inertia * body2.omega
    ang_closure = Ltot1 - Ltot0
    buoy_sign = pressure_integral_buoyancy(0.0, 0.3, 0.2, rho, g) > 0
    c4 = dict(contacts=body2.contacts, omega_final_rad_s=body2.omega,
              linear_momentum_closure_abs=float(abs(mom_change_fluid + mom_change_body)),
              angular_momentum_closure_abs=float(abs(ang_closure)),
              body_linear_momentum=body2.vx * body2.mass,
              body_kinetic_j=0.5 * body2.mass * (body2.vx ** 2 + body2.vz ** 2) +
                              0.5 * body2.inertia * body2.omega ** 2,
              buoyancy_sign_positive=bool(buoy_sign),
              static_buoyancy_pa=pressure_integral_buoyancy(0.0, 0.3, 0.2, rho, g),
              floating_dynamic_note="full SPH floating-body hydrostatic dynamics is PARTIAL: contact/impulse/torque closure exact; static Archimedes via pressure integral; SPH resting bath B2 fails")
    c4["status"] = "PASS_SCOPED" if (body2.contacts >= 1 and
                                     abs(mom_change_fluid + mom_change_body) <= 1e-8 and
                                     abs(ang_closure) <= 1e-8 and buoy_sign) else "PARTIAL"
    out["C4"] = c4

    # C5 synthetic removable partition (2D SWE)
    nx, ny, dx = 60, 20, 0.1
    s = ShallowWater2D(nx, ny, dx, dx)
    XX5, _ = np.meshgrid((np.arange(nx) + 0.5) * dx, (np.arange(ny) + 0.5) * dx, indexing="ij")
    s.h[XX5 < 2.0] = 1.0
    barrier = np.zeros((nx, ny), dtype=bool)
    barrier[20, :] = True  # wall at x=2.0m
    s.blocked[:, :] = barrier; s.h[barrier] = 0.0
    m0 = s.mass()
    for _ in range(20):
        s.step(0.01, cfl=0.4)
    right_before = float(np.sum(s.h[21:, :]) * dx * dx)
    s.blocked[:, :] = False  # synthetic removal
    for _ in range(60):
        s.step(0.01, cfl=0.4)
    right_after = float(np.sum(s.h[21:, :]) * dx * dx)
    c5 = dict(mass0=m0, mass1=s.mass(), mass_rel_err=abs(s.mass() - m0) / m0,
              right_mass_before_removal=right_before,
              right_mass_after_removal=right_after,
              min_h_raw=s.min_h_raw, steps=s.steps,
              label="SYNTHETIC_WALL_MASK_REMOVAL_NOT_SMS_FRACTURE")
    c5["status"] = "PASS_SCOPED" if (right_before == 0.0 and right_after > 0.0 and
                                     c5["mass_rel_err"] <= 1e-9) else "FAIL"
    out["C5"] = c5

    # C6 thin wall / high speed swept vs naive
    speeds = [0.5, 2.0, 5.0, 10.0]
    rows = []
    for swept in (True, False):
        for v in speeds:
            c = SphCore(); c.p.viscosity = 0.0; c.p.gravity_cm_s2 = 0.0
            c.add_particle([10.0, 0.0, 10.0], [v * 100.0, 0.0, 0.0], 0.01, radius=1.0)
            c.mass[:] = 0.01
            # thin wall thickness 2 mm at x=0.12m, tall in z
            wall = BoxBody(0.121, 0.10, 0.001, 0.5, fixed=True, restitution=0.2, name="thin_wall")
            cw = ContactWorld(c, [wall])
            for _ in range(30):
                cw.step(1.0 / 60.0, compute_cfl=False, swept=swept)
            rows.append(dict(swept=swept, speed_m_s=v, contacts=wall.contacts,
                             tunnel_events=cw.ledger.corrected_swept if swept else cw.ledger.tunnel_events_naive,
                             x_final_m=c.pos[0, 0] * 0.01,
                             reflected=bool(c.vel[0, 0] < 0.0)))
    swept_ok = all(r["contacts"] >= 1 and r["reflected"] and r["x_final_m"] <= 0.121
                   for r in rows if r["swept"])
    naive_tunnels = sum(r["tunnel_events"] for r in rows if not r["swept"])
    c6 = dict(rows=rows, swept_all_correct=swept_ok,
              naive_tunnel_events_total=naive_tunnels,
              technical_limit_note="naive post-step clamp tunnels when particle displacement per dt exceeds expanded wall thickness (2mm+2r); swept collision has no game speed cap; technical limit is CFL/geometry (dt*|v| < wall+r)")
    c6["status"] = "PASS_SCOPED" if swept_ok and naive_tunnels >= 1 else "PARTIAL"
    out["C6"] = c6
    return out


# ---------------------------------------------------------------------------
# Gate D
# ---------------------------------------------------------------------------
def gate_d():
    out = {}
    # D1 50 refine/coarsen cycles
    b = make_lattice_batch([0, 0, 0], 2, 2, 1, 0.1, vel=(1.0, 0.0, 0.0))
    b.vel[0] = [1.0, 2.0, 0.0]
    d1 = run_coarsen_refine_cycles(b, cycles=50)
    L_coarse = (2.0 * float(b.volume[0])) ** (1.0 / 3.0)
    pos_bound = 0.5 * L_coarse + 0.1
    d1["declared_bounds"]["particle_position_bound_m_numeric"] = pos_bound
    e = d1["max_rel_errors"]; a = d1["max_abs_errors"]
    d1["status"] = "PASS_SCOPED" if (
        e["mass"] <= 1e-12 and e["volume"] <= 1e-12 and e["h"] <= 1e-12 and
        a["momentum"] <= 1e-9 and a["com"] <= 1e-9 and
        a["particle_position_m"] <= pos_bound and
        d1["dissipated_ledger_j"] >= 0.0) else "FAIL"
    out["D1"] = d1

    # D2 boundary flux both ways (SWE closed tank, mass left/right of x=5m)
    s = ShallowWater1D(200, 10.0); s.set_dam_break(2.0, 1.0, 0.2)
    m_total0 = s.mass()
    m_left = float(np.sum(s.h[s.x < 5.0]) * s.dx)
    pos_flux = 0.0; neg_flux = 0.0; steps_log = []
    t_end = 7.0
    while s.t < t_end - 1e-12:
        s.step(min(0.02, t_end - s.t), cfl=0.4)
        ml = float(np.sum(s.h[s.x < 5.0]) * s.dx)
        d = ml - m_left
        if d > 0:
            pos_flux += d   # right -> left
        elif d < 0:
            neg_flux += -d  # left -> right
        m_left = ml
        if len(steps_log) < 20:
            steps_log.append(dict(t=s.t, m_left=ml, d=d))
    d2 = dict(t_end=t_end, mass0=m_total0, mass1=s.mass(),
              mass_closure_rel=abs(s.mass() - m_total0) / m_total0,
              flux_right_to_left_m3_per_m=pos_flux,
              flux_left_to_right_m3_per_m=neg_flux,
              sample=steps_log)
    d2["status"] = "PASS_SCOPED" if (d2["mass_closure_rel"] <= 1e-12 and
                                     pos_flux > 0 and neg_flux > 0) else "FAIL"
    out["D2"] = d2

    # D3 wave + reflection with quiescent zone roundtrip vs uniform reference
    L = 10.0; nx = 200; dam = 2.0; t_end = 2.5
    ref = ShallowWater1D(nx, L); ref.set_dam_break(dam, 1.0, 0.2)
    ad = ShallowWater1D(nx, L); ad.set_dam_break(dam, 1.0, 0.2)
    # advance both to t=0.2s (wave front not yet at right zone x>=5m)
    for solver in (ref, ad):
        while solver.t < 0.2 - 1e-12:
            solver.step(min(0.02, 0.2 - solver.t), cfl=0.4)
    # right zone [5,10] quiescent: convert to REST aggregate and reload
    maskR = ad.x >= 5.0
    hR = ad.h[maskR]; qR = ad.q[maskR]
    zone_quiescent = bool(np.max(np.abs(hR - 0.2)) <= 1e-12 and np.max(np.abs(qR)) <= 1e-12)
    A_zone = 1.0 * (5.0 / float(np.sum(maskR)))  # width 1m times cell length
    # aggregate per unit width: mass=sum rho*h*dx; simpler use volume per unit width
    vol_zone = float(np.sum(hR) * ad.dx)
    com_zone = float(np.sum(hR * ad.x[maskR]) * ad.dx / np.sum(hR))
    H_zone = vol_zone * RHO0
    # reload exactly as constant free-surface cells from aggregate
    h_reload = np.full(int(np.sum(maskR)), vol_zone / (ad.dx * np.sum(maskR)))
    # compare reloaded cells with previous
    reload_err = float(np.max(np.abs(h_reload - hR)))
    ad.h[maskR] = h_reload
    ad.q[maskR] = 0.0
    while ref.t < t_end - 1e-12:
        ref.step(min(0.05, t_end - ref.t), cfl=0.4)
    while ad.t < t_end - 1e-12:
        ad.step(min(0.05, t_end - ad.t), cfl=0.4)
    surf_l1 = float(np.sum(np.abs(ad.h - ref.h)) * ad.dx)
    max_diff = float(np.max(np.abs(ad.h - ref.h)))
    d3 = dict(t_end=t_end, zone_quiescent=zone_quiescent,
              zone_volume_per_width=vol_zone, zone_com_x=com_zone,
              zone_H_aggregate=H_zone, reload_surface_err=reload_err,
              max_surface_diff_m=max_diff, surface_l1_m=surf_l1,
              ref_mass=ref.mass(), adaptive_mass=ad.mass(),
              mass_closure_rel=abs(ad.mass() - ref.mass()) / ref.mass(),
              wave_reflection_present=bool(np.max(np.abs(ref.q)) > 0 and
                                            np.any(ref.h[ref.x > 8.0] > 0.21)),
              scope_note="zone roundtrip executed on a quiescent zone before wave arrival; dynamic active->rest during wave passage is refused by design and flagged OPEN-BLOCKER")
    d3["status"] = "PASS_SCOPED" if (zone_quiescent and reload_err <= 1e-12 and
                                     d3["mass_closure_rel"] <= 1e-12 and max_diff <= 1e-12) else "PARTIAL"
    out["D3"] = d3

    # D4 moving object activation hysteresis
    sysm = AdaptiveWaterSystem()
    z = Zone("z0", rep="rest", mass_kg=1000.0, volume_m3=1.0, h_total_j=4.0e5,
             com=np.array([0.5, 0.0, 0.0]))
    sysm.register_zone(z)
    m0 = sysm.totals()["mass_kg"]
    below_seq = []
    for _ in range(8):
        st = sysm.activation_update("z0", body_speed_cm_s=30.0, impact_speed_cm_s=80.0,
                                    field_energy_j=500.0, grad_h=0.02,
                                    kinetic_energy_j=1e-4)
        below_seq.append(st)
    still_rest_below = all(x == "rest" for x in below_seq)
    st_active = sysm.activation_update("z0", body_speed_cm_s=60.0)
    hold_seq = []
    for k in range(ACT_HOLD_FRAMES + ACT_COOLDOWN_FRAMES + 4):
        hold_seq.append(sysm.activation_update("z0", body_speed_cm_s=0.0, grad_h=0.0,
                                               kinetic_energy_j=0.0))
    no_early_deactivate = all(x == "active" for x in hold_seq[:ACT_HOLD_FRAMES - 1])
    deactivated = hold_seq[-1] == "rest"
    d4 = dict(below_threshold_states=below_seq,
              still_rest_below_threshold=still_rest_below,
              trigger_state=st_active, hold_states=hold_seq,
              no_early_deactivate=no_early_deactivate,
              deactivated_after_hold=deactivated,
              mass_before=m0, mass_after=sysm.totals()["mass_kg"],
              mass_change=sysm.totals()["mass_kg"] - m0,
              transition_log_entries=len(z.transition_log))
    d4["status"] = "PASS_SCOPED" if (still_rest_below and st_active == "active" and
                                     no_early_deactivate and deactivated and
                                     abs(d4["mass_change"]) <= 1e-12) else "FAIL"
    out["D4"] = d4

    # D5 adjacent zones / exclusive ownership / transition band
    sysm = AdaptiveWaterSystem()
    for i in range(3):
        zi = Zone(f"z{i}", rep="rest", mass_kg=100.0, volume_m3=0.1,
                  h_total_j=1.0e5, com=np.array([float(i), 0.0, 0.0]))
        sysm.register_zone(zi)
    m0 = sysm.totals()["mass_kg"]
    sysm.activation_update("z1", body_speed_cm_s=60.0)
    sysm.activate_neighbors("z1", ["z0", "z2"])
    states = {k: z.state for k, z in sysm.zones.items()}
    owners_unique = len(sysm.owner) == len(set(sysm.owner.keys())) and \
        all(len([1 for e in sysm.owner if e == k]) == 1 for k in sysm.owner)
    double_claim_rejected = False
    try:
        sysm.register_zone(Zone("z1"))
    except ValueError:
        double_claim_rejected = True
    d5 = dict(states=states, owner=sysm.owner, owners_unique=owners_unique,
              duplicate_zone_rejected=double_claim_rejected,
              mass_before=m0, mass_after=sysm.totals()["mass_kg"],
              mass_change=sysm.totals()["mass_kg"] - m0,
              transition_log={k: len(z.transition_log) for k, z in sysm.zones.items()})
    d5["status"] = "PASS_SCOPED" if (states == {"z0": "coarse", "z1": "active", "z2": "coarse"} and
                                     owners_unique and double_claim_rejected and
                                     abs(d5["mass_change"]) <= 1e-12) else "FAIL"
    out["D5"] = d5

    # D6 unload / reload (active refusal, quiescent exact aggregate)
    sysm = AdaptiveWaterSystem()
    b = make_lattice_batch([0, 0, 0], 3, 1, 1, 0.1, vel=(2.0, 0.0, 0.0))
    z = Zone("z0", rep="sph", particles=b, bounds_x=(0.0, 0.3), area_m2=0.2)
    z.derive_from_particles(); sysm.register_zone(z)
    t0 = sysm.totals()
    refused_active = not sysm.zone_to_rest("z0", require_quiescent=True)
    z.particles.vel[:] = 0.005  # 0.5 cm/s <= REST_SPEED 1 cm/s
    z.derive_from_particles()
    t1 = sysm.totals()
    accepted_quiescent = sysm.zone_to_rest("z0", require_quiescent=True)
    snap_rest = sysm.snapshot()
    rest_bytes = len(json.dumps(snap_rest, sort_keys=True, separators=(",", ":")))
    has_particles_key = "particles" in snap_rest["zones"]["z0"]
    t_after_rest = sysm.totals()
    reloaded = sysm.rest_to_coarse("z0", nx=3, area_m2=0.2)
    t_after_reload = sysm.totals()
    com_err = float(np.linalg.norm(t_after_reload["com"] - t_after_rest["com"]))
    d6 = dict(refused_while_active=refused_active,
              accepted_when_quiescent=accepted_quiescent,
              rest_snapshot_has_particles_key=has_particles_key,
              rest_serialized_bytes=rest_bytes,
              mass_before_rest=t1["mass_kg"], mass_after_rest=t_after_rest["mass_kg"],
              mass_after_reload=t_after_reload["mass_kg"],
              h_before_rest=t1["h_total_j"], h_after_reload=t_after_reload["h_total_j"],
              volume_before_rest=t1["volume_m3"], volume_after_reload=t_after_reload["volume_m3"],
              com_error_m=com_err, reloaded=reloaded,
              note="no water created/lost; active unload refused; microstate of rest is not reconstructible (uniform coarse cells centered on COM)")
    d6["status"] = "PASS_SCOPED" if (refused_active and accepted_quiescent and reloaded and
                                     not has_particles_key and
                                     abs(d6["mass_after_reload"] - t1["mass_kg"]) <= 1e-12 and
                                     abs(d6["h_after_reload"] - t1["h_total_j"]) <= 1e-9 and
                                     abs(d6["volume_after_reload"] - t1["volume_m3"]) <= 1e-12 and
                                     com_err <= 1e-9) else "FAIL"
    out["D6"] = d6

    # D7 RAM/bytes/CPU/neighbors measurement
    tracemalloc.start()
    b = make_lattice_batch([0, 0, 0], 6, 6, 6, 0.05, vel=(1.0, 0.0, 0.0))
    t0 = time.perf_counter()
    r = run_coarsen_refine_cycles(b, cycles=50)
    t_cycles = time.perf_counter() - t0
    cur, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
    # active vs rest serialized bytes (canonical snapshot structure)
    sysm = AdaptiveWaterSystem()
    z = Zone("z0", rep="sph", particles=b, bounds_x=(0, 0.3), area_m2=0.2)
    z.derive_from_particles(); sysm.register_zone(z)
    active_snap = sysm.snapshot()
    active_bytes = len(json.dumps(active_snap, sort_keys=True, separators=(",", ":")))
    # transition to REST (quiescent) and measure aggregate-only snapshot bytes
    b.vel[:] = 0.0; z.derive_from_particles()
    sysm.zone_to_rest("z0", require_quiescent=True)
    rest_snap = sysm.snapshot()
    rest_bytes = len(json.dumps(rest_snap, sort_keys=True, separators=(",", ":")))
    rest_has_particles = "particles" in rest_snap["zones"]["z0"]
    # neighbor stats on 4x4x4=64 block
    c = SphCore(); c.set_boundary([0, 0, 0], [30, 30, 30]); c.add_lattice_block([2, 2, 2], 4, 4, 4, 2.0)
    c.compute_density_pressure(); nb = c.neighbor_counts()
    d7 = dict(cycle_50_elapsed_s=t_cycles, peak_traced_bytes=peak,
              active_serialized_bytes=active_bytes, rest_serialized_bytes=rest_bytes,
              byte_ratio_active_vs_rest=active_bytes / max(rest_bytes, 1),
              rest_snapshot_has_particles_key=rest_has_particles,
              particles_active=len(b), particles_rest=0,
              neighbor_stats=nb, worst_case_neighbor_bound="O(N) dense grid worst case; measured pairs documented",
              sar_scope="observe_only MEMORY/MB telemetry proposal; no budget/actuator writes")
    d7["status"] = "PASS_SCOPED" if (active_bytes > rest_bytes and not rest_has_particles and
                                     r["max_rel_errors"]["mass"] <= 1e-12) else "FAIL"
    out["D7"] = d7

    # D8 active SPH <-> SWE transfer
    b = make_lattice_batch([0, 0, 0], 2, 2, 1, 0.1, vel=(1.0, 0.0, 0.0))
    b.vel[0] = [1.0, 0.5, -0.2]
    b.vel[1] = [0.5, 0.1, 0.3]
    sysm = AdaptiveWaterSystem()
    z = Zone("z0", rep="sph", particles=b, bounds_x=(0, 0.4), area_m2=0.2)
    z.derive_from_particles(); sysm.register_zone(z)
    t0 = sysm.totals()
    pyz0 = float(np.sum(b.mass * b.vel[:, 1])); pz0 = float(np.sum(b.mass * b.vel[:, 2]))
    sysm.sph_zone_to_swe("z0", nx=20, length=0.4, x0=0.0, width=0.2)
    t1 = sysm.totals()
    tr = z.transition_log[-1]
    com_err1 = abs(float(t1["com"][0] - t0["com"][0]))
    sysm.swe_zone_to_sph("z0", sub=2)
    t2 = sysm.totals()
    com_err2 = abs(float(t2["com"][0] - t1["com"][0]))
    d8 = dict(
        mass_rel_err_sph_to_swe=abs(t1["mass_kg"] - t0["mass_kg"]) / t0["mass_kg"],
        h_rel_err_sph_to_swe=abs(t1["h_total_j"] - t0["h_total_j"]) / abs(t0["h_total_j"]),
        px_err_sph_to_swe=abs(t1["momentum"][0] - t0["momentum"][0]),
        com_x_err_sph_to_swe=com_err1,
        lost_yz_momentum_recorded=tr.get("lost_momentum_yz"),
        expected_lost_yz_momentum=[pyz0, pz0],
        mass_rel_err_swe_to_sph=abs(t2["mass_kg"] - t1["mass_kg"]) / t1["mass_kg"],
        h_rel_err_swe_to_sph=abs(t2["h_total_j"] - t1["h_total_j"]) / abs(t1["h_total_j"]),
        px_err_swe_to_sph=abs(t2["momentum"][0] - t1["momentum"][0]),
        com_x_err_swe_to_sph=com_err2,
        lost_yz_momentum_after=sysm.zones["z0"].transition_log[-1],
        no_hidden_copy_note="SWE representation stored only h/q grid; particle array released (no shadow copy)")
    d8["status"] = "PASS_SCOPED" if (
        d8["mass_rel_err_sph_to_swe"] <= 1e-9 and d8["h_rel_err_sph_to_swe"] <= 1e-9 and
        d8["px_err_sph_to_swe"] <= 1e-9 and d8["com_x_err_sph_to_swe"] <= 0.01 + 1e-9 and
        d8["mass_rel_err_swe_to_sph"] <= 1e-9 and d8["h_rel_err_swe_to_sph"] <= 1e-9 and
        d8["px_err_swe_to_sph"] <= 1e-9 and abs(d8["lost_yz_momentum_recorded"][0] - pyz0) <= 1e-9 and
        abs(d8["lost_yz_momentum_recorded"][1] - pz0) <= 1e-9) else "FAIL"
    out["D8"] = d8
    return out


# ---------------------------------------------------------------------------
# Gate E
# ---------------------------------------------------------------------------
def gate_e():
    out = {}
    wm = EnthalpyWater()
    # E1 freeze/thaw moving mass
    st = PhaseState(wm, 2.0, 2.0 * wm.h_of(300.0, "liquid"), momentum=np.array([5.0, 1.0, -2.0]))
    p0 = st.momentum.copy(); ke0 = st.kinetic_energy(); h0 = st.h_total_j
    r_f = st.freeze_to_ice(260.0)
    p1 = st.momentum.copy(); ke1 = st.kinetic_energy()
    lat_f = r_f["latent_released_j"]
    r_t = st.thaw_to_liquid(300.0)
    h2 = st.h_total_j
    lat_t = r_t["latent_absorbed_j"]
    e1 = dict(p_reserved=float(np.linalg.norm(p1 - p0)),
              ke_reserved=abs(ke1 - ke0),
              latent_released_j=lat_f, expected_latent_j=2.0 * wm.Lf,
              latent_absorbed_j=lat_t,
              latent_cycle_residual_j=lat_f - lat_t,
              h_before=h0, h_after=h2, h_cycle_residual_j=abs(h2 - h0),
              phase_frozen="ice", phase_thawed=st.info()["phase"])
    e1["status"] = "PASS_SCOPED" if (
        e1["p_reserved"] <= 1e-12 and e1["ke_reserved"] <= 1e-12 and
        abs(lat_f - 2.0 * wm.Lf) <= 1e-9 and abs(lat_t - 2.0 * wm.Lf) <= 1e-9 and
        abs(lat_f - lat_t) <= 1e-9 and e1["h_cycle_residual_j"] <= 1e-12) else "FAIL"
    out["E1"] = e1

    # E2 mixed phase plateau / local freeze partial mass
    st = PhaseState(wm, 1.0, wm.h_solid(wm.Tm - 5.0))
    st.add_heat(1.0 * wm.cs * 5.0 + 0.5 * wm.Lf)  # to Tm + half melting
    info = st.info()
    plateau_ok = (abs(info["T"] - wm.Tm) <= 1e-12 and info["phase"] == "melting" and
                  abs(info["x_liquid"] - 0.5) <= 1e-12)
    # local freeze of half mass: split state into two parcels conserving total H
    m_l = 0.5; m_i = 0.5
    liquid = PhaseState(wm, m_l, m_l * wm.h_of(300.0, "liquid"),
                        momentum=np.array([0.5, 0.0, 0.0]))
    ice = PhaseState(wm, m_i, m_i * wm.h_of(300.0, "liquid"),
                     momentum=np.array([0.5, 0.0, 0.0]))
    ice.freeze_to_ice(260.0)
    total_m = liquid.mass_kg + ice.mass_kg
    e2 = dict(plateau_info=info, plateau_mixed_ok=plateau_ok,
              local_freeze_mass_total=total_m, expected_mass=1.0,
              ice_phase=ice.info()["phase"], liquid_phase=liquid.info()["phase"],
              mass_closure_ok=abs(total_m - 1.0) <= 1e-12)
    e2["status"] = "PASS_SCOPED" if (plateau_ok and e2["mass_closure_ok"] and
                                     ice.info()["phase"] == "ice") else "FAIL"
    out["E2"] = e2

    # E3 boiling / condensation
    st = PhaseState(wm, 1.0, wm.h_of(wm.Tb - 10.0, "liquid"))
    h0 = st.h_total_j
    q_to_b = 1.0 * wm.h_l_b - h0
    st.add_heat(q_to_b + 0.5 * wm.Lv)
    info = st.info()
    boiling_ok = (abs(info["T"] - wm.Tb) <= 1e-12 and info["phase"] == "boiling" and
                  abs(info["x_vapor"] - 0.5) <= 1e-12)
    st.add_heat(0.5 * wm.Lv + 1.0 * wm.cg * 10.0)
    gas_info = st.info()
    v_before_cond = st.volume()
    h_gas = st.h_total_j
    # condense back to liquid at Tb-10K
    st.add_heat(-(st.h_total_j - 1.0 * wm.h_of(wm.Tb - 10.0, "liquid")))
    back_info = st.info()
    e3 = dict(boiling_info=info, boiling_ok=boiling_ok,
              gas_phase=gas_info["phase"], gas_T=gas_info["T"],
              v_gas_m3=v_before_cond,
              condense_phase=back_info["phase"], condense_T=back_info["T"],
              h0=h0, h_gas=h_gas, h_back=st.h_total_j,
              h_cycle_residual_j=abs(st.h_total_j - h0),
              latent_vaporization_j=wm.Lv,
              latent_ledger_j=[r["latent_absorbed_j"] for r in st.ledger],
              pressure_work_boil_pa_m3=st.pressure_pa * (v_before_cond - (1.0 / wm.rho_l)),
              note="gas is 0-D homogeneous enthalpy/ideal-gas scope; NOT SPH water")
    e3["status"] = "PASS_SCOPED" if (boiling_ok and gas_info["phase"] == "vapor" and
                                     back_info["phase"] == "liquid" and
                                     e3["h_cycle_residual_j"] <= 1e-9) else "FAIL"
    out["E3"] = e3

    # E4 gas piston model vs analytic
    g = GasPiston(1.0, 300.0, 1.0)
    rec_i = g.isothermal_to(2.0)
    W_i_or = O.gas_isothermal_work(1.0, 8.314462618, 300.0, 1.0, 2.0)
    g2 = GasPiston(1.0, 300.0, 1.0)
    rec_a = g2.adiabatic_to(2.0)
    W_a_or = O.gas_adiabatic_work(1.0, 8.314462618, 300.0, 1.0, 2.0, 1.4)
    e4 = dict(isothermal_work=rec_i["W"], isothermal_oracle=W_i_or,
              isothermal_rel_err=abs(rec_i["W"] - W_i_or) / W_i_or,
              adiabatic_work=rec_a["W"], adiabatic_oracle=W_a_or,
              adiabatic_rel_err=abs(rec_a["W"] - W_a_or) / W_a_or,
              adiabatic_dU=rec_a["dU"], adiabatic_Q=rec_a["Q"],
              scope="0-D ideal gas only; explicitly NOT SPH liquid water")
    e4["status"] = "PASS_SCOPED" if (e4["isothermal_rel_err"] <= 1e-6 and
                                     e4["adiabatic_rel_err"] <= 1e-6 and
                                     abs(rec_a["dU"] + rec_a["W"]) <= 1e-6) else "FAIL"
    out["E4"] = e4

    # E5 moving ice boundary (Stefan) calibration + holdout
    t0 = time.perf_counter()
    mat = StefanSynthetic()
    cal = stefan_enthaply_1d(mat, 200, 0.001, 10.0, 1000.0)
    hold = stefan_enthaply_1d(mat, 200, 0.001, 20.0, 800.0)
    cal_err = abs(cal["front_m"] - cal["front_neumann_m"])
    hold_err = abs(hold["front_m"] - hold["front_neumann_m"])
    dx = 0.001
    e5 = dict(elapsed_s=time.perf_counter() - t0,
              material="SYNTHETIC (not water game numbers)",
              material_fields=dict(rho=mat.rho, cp=mat.cp, k=mat.k, L=mat.L,
                                   Tm=mat.Tm, alpha=mat.alpha),
              calibration=dict(ste=mat.cp * 10.0 / mat.L, t_end=1000.0,
                               front_m=cal["front_m"], neumann_m=cal["front_neumann_m"],
                               abs_err_m=cal_err, err_in_cells=cal_err / dx,
                               steps=cal["steps"]),
              holdout=dict(ste=mat.cp * 20.0 / mat.L, t_end=800.0,
                           front_m=hold["front_m"], neumann_m=hold["front_neumann_m"],
                           abs_err_m=hold_err, err_in_cells=hold_err / dx,
                           steps=hold["steps"]),
              tolerance_cells=3.0)
    e5["status"] = "PASS_SCOPED" if (cal_err <= 3 * dx and hold_err <= 3 * dx) else "FAIL"
    out["E5"] = e5

    # E6 rune channels AB/BA, sequential casts, no double counted latent
    def mkstate():
        return PhaseState(wm, 1.0, 1.0 * wm.h_of(300.0, "liquid"),
                          momentum=np.array([1.0, 0.0, 0.0]))
    Q = 50000.0; J = np.array([0.5, 0.0, 0.2])
    a = mkstate(); b = mkstate()
    apply_rune_heat(a, Q); apply_rune_impulse(a, J)
    apply_rune_impulse(b, J); apply_rune_heat(b, Q)
    ab_ba = abs(a.h_total_j - b.h_total_j) + float(np.linalg.norm(a.momentum - b.momentum))
    # sequential casts additive
    c1 = mkstate(); apply_rune_heat(c1, Q); apply_rune_heat(c1, Q)
    c2 = mkstate(); apply_rune_heat(c2, 2 * Q)
    seq_diff = abs(c1.h_total_j - c2.h_total_j)
    # latent not double counted: melt full mass in two halves vs one shot
    d1 = PhaseState(wm, 1.0, wm.h_solid(wm.Tm - 1.0))
    q_melt_total = 1.0 * (wm.h_l_m + wm.cp_liquid * 0.0 - wm.h_solid(wm.Tm - 1.0)) if False else None
    h_start = wm.h_solid(wm.Tm - 1.0)
    h_full = wm.h_l_m  # just fully melted at Tm
    d1.add_heat(0.5 * (h_full - h_start) * 1.0)
    d1.add_heat(0.5 * (h_full - h_start) * 1.0)
    d2 = PhaseState(wm, 1.0, h_start)
    d2.add_heat((h_full - h_start) * 1.0)
    lat1 = sum(r["latent_absorbed_j"] for r in d1.ledger)
    lat2 = sum(r["latent_absorbed_j"] for r in d2.ledger)
    # gravity/time channel commutativity with heat
    g1 = mkstate(); g2 = mkstate()
    apply_rune_heat(g1, Q); apply_rune_gravity(g1, 0.1, G_STD); g1.advance_position(0.1)
    apply_rune_gravity(g2, 0.1, G_STD); g2.advance_position(0.1); apply_rune_heat(g2, Q)
    gt_diff = abs(g1.h_total_j - g2.h_total_j) + float(np.linalg.norm(g1.momentum - g2.momentum)) + float(np.linalg.norm(g1.com - g2.com))
    e6 = dict(ab_ba_diff=ab_ba, sequential_heat_diff=seq_diff,
              latent_two_half_j=lat1, latent_one_shot_j=lat2,
              latent_diff=abs(lat1 - lat2), expected_latent_j=1.0 * wm.Lf,
              gravity_time_commute_diff=gt_diff, resonance_fixed=1.0,
              channels=["heat -> PhaseState.add_heat", "impulse -> add_impulse",
                        "gravity -> apply_gravity/advance_position", "time -> advance_position"],
              resonance_note="fixed resonance=1.0 PROPOSED_ADAPTER; FCore has no resonance channel implemented; no R2 game fitting")
    e6["status"] = "PASS_SCOPED" if (ab_ba <= 1e-12 and seq_diff <= 1e-12 and
                                     abs(lat1 - lat2) <= 1e-9 and
                                     abs(lat2 - 1.0 * wm.Lf) <= 1e-9 and gt_diff <= 1e-12) else "FAIL"
    out["E6"] = e6

    # E7 ice load contract
    out["E7"] = dict(status="BLOCKED",
                     reason="SMS structural/load transfer contract not ready; enum phase change is not structural ice",
                     requirement="ice load/contact contract from SMS; no SMS fracture PASS claimed")
    return out


# ---------------------------------------------------------------------------
# Gate F
# ---------------------------------------------------------------------------
def gate_f(tmpdir):
    out = {}
    wm = EnthalpyWater()
    # build a system state with two zones
    sysm = AdaptiveWaterSystem()
    b = make_lattice_batch([0, 0, 0], 2, 2, 1, 0.1, vel=(0.5, 0.0, 0.0))
    z0 = Zone("zone-0", rep="sph", particles=b, bounds_x=(0, 0.3), area_m2=0.2)
    z0.derive_from_particles(); sysm.register_zone(z0)
    z1 = Zone("zone-1", rep="rest", mass_kg=50.0, volume_m3=0.05, h_total_j=5.0e6,
              com=np.array([2.0, 0.0, 0.1]))
    sysm.register_zone(z1)
    state = sysm.snapshot()
    payload = make_snapshot(state, "vol-water-1", revision=3, epoch=1)
    snap_path = tmpdir / "f-snapshot.json"
    wr = write_snapshot(snap_path, payload)
    # F1 save/load + replay
    loaded = read_snapshot(snap_path, current_revision=3)
    h_saved = state_hash(payload["state"])
    h_loaded = state_hash(loaded["state"])
    # replay deterministic transitions on a batch restored from snapshot
    pz = loaded["state"]["zones"]["zone-0"]["particles"]
    def batch_from_snapshot(d):
        return ParticleBatch(pos=np.asarray(d["pos"], dtype=float),
                             vel=np.asarray(d["vel"], dtype=float),
                             mass=np.asarray(d["mass"], dtype=float),
                             volume=np.asarray(d["volume"], dtype=float),
                             h_spec=np.asarray(d["h_spec"], dtype=float),
                             ids=list(d["ids"]))
    b_orig = batch_from_snapshot(pz)
    b_rest = batch_from_snapshot(pz)
    replayed = refine_batch(coarsen_batch(b_orig, pair_count=2))
    # identical replay from restored copy
    replayed2 = refine_batch(coarsen_batch(b_rest, pair_count=2))
    replay_hash_1 = state_hash(replayed.snapshot())
    replay_hash_2 = state_hash(replayed2.snapshot())
    f1 = dict(snapshot_path=snap_path.as_posix(), write=wr,
              hash_saved=h_saved, hash_loaded=h_loaded,
              state_equal=h_saved == h_loaded,
              replay_hash_1=replay_hash_1, replay_hash_2=replay_hash_2,
              replay_equal=replay_hash_1 == replay_hash_2)
    f1["status"] = "PASS_SCOPED" if (f1["state_equal"] and f1["replay_equal"]) else "FAIL"
    out["F1"] = f1

    # F2 corrupted snapshot
    raw = bytearray(snap_path.read_bytes())
    idx = raw.find(b'"schema":"awc.water.snapshot.v1"')
    if idx < 0:
        idx = len(raw) // 2
    raw[idx] = ord("X") if raw[idx] != ord("X") else ord("Y")
    bad_path = tmpdir / "f-snapshot-corrupt.json"
    bad_path.write_bytes(bytes(raw))
    corrupt_rejected = False; corrupt_err = None
    try:
        read_snapshot(bad_path, current_revision=3)
    except ValueError as e:
        corrupt_rejected = True; corrupt_err = str(e)
    bad2 = tmpdir / "f-snapshot-truncated.json"
    bad2.write_bytes(snap_path.read_bytes()[:len(raw) // 3])
    trunc_rejected = False
    try:
        read_snapshot(bad2, current_revision=3)
    except ValueError:
        trunc_rejected = True
    f2 = dict(bitflip_rejected=corrupt_rejected, bitflip_error=corrupt_err,
              truncated_rejected=trunc_rejected)
    f2["status"] = "PASS_SCOPED" if corrupt_rejected and trunc_rejected else "FAIL"
    out["F2"] = f2

    # F3 transactions repeated / conflict
    reg = OwnershipRegistry({"vol-1": "zone-A"}, revision=7)
    tx_payload = {"operation": "transfer_ownership", "mass_kg": 12.5}
    r1 = reg.transfer("tx-100", "vol-1", "zone-A", "zone-B", tx_payload)
    rev_after_1 = reg.revision
    r2 = reg.transfer("tx-100", "vol-1", "zone-A", "zone-B", tx_payload)
    rev_after_2 = reg.revision
    conflict_rejected = False
    try:
        reg.transfer("tx-100", "vol-1", "zone-A", "zone-B", {"mass_kg": 99.0})
    except ValueError as e:
        conflict_rejected = str(e) == "TX_CONFLICT"
    f3 = dict(first=r1, repeat=r2, revision_after_first=rev_after_1,
              revision_after_repeat=rev_after_2,
              idempotent=(rev_after_1 == rev_after_2 and r2.get("replayed") and
                          r2["receipt_sha"] == r1["receipt_sha"]),
              conflict_rejected=conflict_rejected,
              owners=reg.owners, single_owner=reg.check_single_owner("vol-1"))
    f3["status"] = "PASS_SCOPED" if (f3["idempotent"] and conflict_rejected and
                                     f3["single_owner"] and f3["owners"]["vol-1"] == "zone-B") else "FAIL"
    out["F3"] = f3

    # F4 stale revision restore
    stale_rejected = False; stale_err = None
    try:
        read_snapshot(snap_path, current_revision=4)
    except ValueError as e:
        stale_rejected = True; stale_err = str(e)
    f4 = dict(stale_rejected=stale_rejected, error=stale_err)
    f4["status"] = "PASS_SCOPED" if stale_rejected and stale_err == "STALE_REVISION" else "FAIL"
    out["F4"] = f4

    # F5 double ownership
    reg2 = OwnershipRegistry({"vol-1": "zone-A"}, revision=1)
    wrong_from_rejected = False
    try:
        reg2.transfer("tx-1", "vol-1", "zone-B", "zone-C", {"x": 1})
    except ValueError as e:
        wrong_from_rejected = "OWNERSHIP_CONFLICT" in str(e)
    # duplicate particle ids across two zones in a snapshot
    dup_state = copy.deepcopy(state)
    z0p = dup_state["zones"]["zone-0"]["particles"]
    dup_state["zones"]["zone-1"] = {"zone_id": "zone-1", "rep": "sph", "state": "active",
                                    "particles": copy.deepcopy(z0p)}
    dup_payload = make_snapshot(dup_state, "vol-water-dup", revision=5)
    dup_rejected = False; dup_err = None
    try:
        # validate without writing stale/side effects
        from awlib.persistence import validate_payload
        validate_payload(dup_payload, current_revision=None)
    except ValueError as e:
        dup_rejected = True; dup_err = str(e)
    f5 = dict(wrong_expected_owner_rejected=wrong_from_rejected,
              duplicate_particle_owner_rejected=dup_rejected,
              duplicate_error=dup_err,
              registry_single_owner=reg2.check_single_owner("vol-1"))
    f5["status"] = "PASS_SCOPED" if (wrong_from_rejected and dup_rejected) else "FAIL"
    out["F5"] = f5

    # F6 WGS water shape; F7 native persistence
    out["F6"] = dict(status="BLOCKED",
                     blocker="WGS water shape is NOT ratified; world generation exposes water descriptors only (StTerrainWaterBridge BuildWaterBodies maps descriptors+chunk mesh to one REST volume, largest body applied, skipped counted). No water body/shape contract for lakes/rivers/streams exists.",
                     candidate="awc.water.shape.v1 candidate: per-body stable volume_id, geometry (bounds/free-surface descriptor/terrain grid ref), material (catalog row id), mass/H/p, boundary revision, active/rest, rigid-body links; requires WGS owner ratification")
    out["F7"] = dict(status="NOT_RUN",
                     note="WMS v1 scope is copper-only; this prototype is a mock snapshot, not native WMS persistence. No WMS files/tree fragment IDs changed; native persistence requires WMS owner contract")
    return out


def write_phase_matrix(path, wm):
    rows = [
        dict(transition="liquid->ice", property="mass", model="m conserved; independent parcel", invariant="mass exact",
             latent="releases m*Lf", pressure_work="p*dV recorded", representation="PhaseState/ice cell; load contract BLOCKED (SMS)",
             status="PASS_SCOPED physics / BLOCKED structural load", evidence="evidence/gate-e-scenarios.json#E1,E2,E7",
             blocker="SMS ice load/contact contract not ready"),
        dict(transition="ice->liquid", property="momentum", model="p=sum m*v unchanged; no scripted impulse", invariant="momentum/KE exact",
             latent="absorbs m*Lf", pressure_work="p*dV recorded", representation="moving patch thaw returns cells (FCore ThawMovingPatch keeps velocity)",
             status="PASS_SCOPED", evidence="evidence/gate-e-scenarios.json#E1", blocker="none in offline scope"),
        dict(transition="liquid->vapor", property="enthalpy", model="enthalpy plateau at Tb with Lv from catalog", invariant="H exact; latent=Lv",
             latent="absorbs m*Lv", pressure_work="plateau p*dV reported; 0-D gas scope", representation="0-D homogeneous gas; NOT SPH water",
             status="PASS_SCOPED", evidence="evidence/gate-e-scenarios.json#E3", blocker="gas transport/SPH coupling not implemented"),
        dict(transition="vapor->liquid", property="enthalpy", model="reverse latent release; H cycle closure", invariant="H cycle residual <=1e-9 J",
             latent="releases m*Lv", pressure_work="p*dV reported", representation="0-D gas/liquid; NOT SPH",
             status="PASS_SCOPED", evidence="evidence/gate-e-scenarios.json#E3", blocker="condensation spatial transport not modeled"),
        dict(transition="liquid<->ice moving boundary", property="front/enthalpy", model="1-D enthalpy conduction vs Neumann similarity", invariant="latent front; synthetic material",
             latent="Stefan latent", pressure_work="not modeled in 1-D conduction", representation="1-D grid; synthetic non-game material",
             status="PASS_SCOPED synthetic", evidence="evidence/gate-e-scenarios.json#E5", blocker="real water ice conduction/load not integrated"),
        dict(transition="all", property="rune channels", model="heat/impulse/gravity/time AB/BA; fixed resonance 1.0", invariant="order diff <=1e-12",
             latent="no double count", pressure_work="n/a", representation="PROPOSED_ADAPTER; FCore has no resonance channel",
             status="PASS_SCOPED adapter", evidence="evidence/gate-e-scenarios.json#E6", blocker="production rune channel wiring not done"),
        dict(transition="gas piston", property="work/energy", model="0-D ideal gas isothermal/adiabatic vs analytic", invariant="Q=dU+W",
             latent="n/a", pressure_work="W vs analytic <=1e-6", representation="0-D only; gas not obliged to be SPH water",
             status="PASS_SCOPED", evidence="evidence/gate-e-scenarios.json#E4", blocker="none for 0-D scope"),
    ]
    with path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader(); w.writerows(rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--outdir", default=str(OUT))
    args = ap.parse_args()
    outdir = pathlib.Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    tmpdir = outdir / "f-files"
    tmpdir.mkdir(parents=True, exist_ok=True)
    wm = load_water()
    summary = {"catalog": wm.__dict__, "gates": {}}
    for name, fn in (("gate_b", gate_b), ("gate_c", gate_c), ("gate_d", gate_d), ("gate_e", gate_e)):
        t0 = time.perf_counter()
        res = fn()
        jdump(res, outdir / f"{name.replace('_','-')}-scenarios.json")
        summary["gates"][name] = {"elapsed_s": time.perf_counter() - t0,
                                  "statuses": {k: v.get("status") for k, v in res.items()}}
        print(name, "done", round(time.perf_counter() - t0, 2), "s",
              {k: v.get("status") for k, v in res.items()})
    fr = gate_f(tmpdir)
    jdump(fr, outdir / "f-persistence.json")
    summary["gates"]["gate_f"] = {"statuses": {k: v.get("status") for k, v in fr.items()}}
    print("gate_f done", {k: v.get("status") for k, v in fr.items()})
    write_phase_matrix(outdir / "PHASE-TRANSFER-MATRIX.csv", wm)
    jdump(summary, outdir / "run-rd-summary.json")


if __name__ == "__main__":
    main()
