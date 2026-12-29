"""RD-2 CPU benchmark: candidate vs RD-1 baseline, identical N/workload; p50/p95, RAM, bytes."""
from __future__ import annotations

import csv
import json
import pathlib
import sys
import time
import tracemalloc

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from aw2.sph2 import Sph2Core, Sph2Params
from aw2.config import RD1_TOOLS
sys.path.insert(0, str(RD1_TOOLS))
from awlib.sph import SphCore as Rd1SphCore

PKG = HERE.parent
EV = PKG / "evidence"
EV.mkdir(parents=True, exist_ok=True)


def pct(xs, q):
    return float(np.percentile(np.asarray(xs, dtype=float), q)) if xs else 0.0


def bench_model(model, n, side, repeats=3, steps=5, dt=1.0 / 240.0):
    step_times = []; totals = []; errors = []; nb = None
    for rep in range(repeats):
        if model == "baseline_rd1":
            c = Rd1SphCore(); c.p.gravity_cm_s2 = 0.0; c.p.viscosity = 0.018
            c.set_boundary([-100, -100, -100], [100, 100, 100])
            c.add_lattice_block([2, 2, 2], side, side, side, 2.0)
            c.compute_density_pressure()
            m0 = c.metrics()["mass"]
            if rep == 0:
                nb = c.neighbor_counts()
            t_all = time.perf_counter()
            for _ in range(steps):
                t0 = time.perf_counter(); c.step(dt); step_times.append(time.perf_counter() - t0)
            totals.append(time.perf_counter() - t_all)
            m = c.metrics()
            errors.append(dict(mass_rel_err=abs(m["mass"] - m0) / m0,
                               ke_j=m["ke_j"], energy_j=m["energy_j"],
                               vmax_cm_s=m["vmax_cm_s"], density_max=m["density_max"]))
        else:
            p = Sph2Params(alpha=0.05, gravity_cm_s2=0.0, ghost_mode="off",
                           dx_cm=2.0, B=45000.0)
            c = Sph2Core(p)
            c.add_lattice_block([2, 2, 2], side, side, side, 2.0)
            c.compute_density_pressure()
            m0 = c.metrics()["mass"]
            if rep == 0:
                nb = c.neighbor_counts()
            t_all = time.perf_counter()
            for _ in range(steps):
                t0 = time.perf_counter(); c.step(dt); step_times.append(time.perf_counter() - t0)
            totals.append(time.perf_counter() - t_all)
            m = c.metrics()
            errors.append(dict(mass_rel_err=abs(m["mass"] - m0) / m0,
                               ke_j=m["ke_j"], energy_j=m["energy_j"],
                               vmax_cm_s=m["vmax_cm_s"], density_max=m["density_max"]))
    # RAM peak run (separate, not timed)
    tracemalloc.start()
    if model == "baseline_rd1":
        c = Rd1SphCore(); c.p.gravity_cm_s2 = 0.0; c.p.viscosity = 0.018
        c.set_boundary([-100, -100, -100], [100, 100, 100])
        c.add_lattice_block([2, 2, 2], side, side, side, 2.0)
        for _ in range(steps):
            c.step(dt)
        ser = int(sum(a.nbytes for a in (c.pos, c.vel, c.mass, c.radius, c.density, c.pressure, c.temp, c.ids)) + 64)
    else:
        p = Sph2Params(alpha=0.05, gravity_cm_s2=0.0, ghost_mode="off", dx_cm=2.0, B=45000.0)
        c = Sph2Core(p)
        c.add_lattice_block([2, 2, 2], side, side, side, 2.0)
        for _ in range(steps):
            c.step(dt)
        ser = c.serialized_bytes_estimate()
    cur, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
    row = dict(scenario="sph_step_scaling", model=model, n=n, resolution=f"{side}^3 dx=2cm",
               repeat=repeats, steps=steps * repeats,
               wall_total_s=float(np.median(totals)),
               step_p50_ms=pct(step_times, 50) * 1e3,
               step_p95_ms=pct(step_times, 95) * 1e3,
               ram_peak_bytes=int(peak), serialized_bytes=int(ser),
               neighbors_avg=float(nb["avg"]), neighbors_max=int(nb["max"]),
               mass_rel_err=float(max(e["mass_rel_err"] for e in errors)),
               error_metric=f"KE={errors[0]['ke_j']:.6g};vmax={errors[0]['vmax_cm_s']:.3f}",
               notes="gravity=0, dt=1/240, 5 steps, 3 repeats; candidate cubic B=45000 alpha=.05 kdtree; baseline RD-1 Poly6 B=2000 lump")
    raw = dict(model=model, n=n, side=side, step_times_s=step_times,
               total_times_s=totals, errors=errors, ram_peak_bytes=int(peak),
               serialized_bytes=ser, neighbors=nb)
    return row, raw


def adaptive_cost():
    sys.path.insert(0, str(RD1_TOOLS))
    from awlib.adaptive import make_lattice_batch, run_coarsen_refine_cycles
    rows = []; raw = []
    for n, side in ((64, 4), (216, 6)):
        b = make_lattice_batch([0, 0, 0], side, side, 1, 0.05, vel=(0.1, 0, 0))
        times = []
        for _ in range(3):
            t0 = time.perf_counter(); r = run_coarsen_refine_cycles(b.copy(), 50); times.append(time.perf_counter() - t0)
        tracemalloc.start(); r = run_coarsen_refine_cycles(b.copy(), 50)
        cur, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
        active_bytes = len(json.dumps(b.snapshot(), sort_keys=True, separators=(",", ":")))
        row = dict(scenario="adaptive_50_coarsen_refine", model="rd1_adaptive_ref", n=n,
                   resolution=f"{side}x{side}x1 dx=5cm", repeat=3, steps=150,
                   wall_total_s=float(np.median(times)),
                   step_p50_ms=pct(times, 50) * 1e3 / 50.0,
                   step_p95_ms=pct(times, 95) * 1e3 / 50.0,
                   ram_peak_bytes=int(peak), serialized_bytes=int(active_bytes),
                   neighbors_avg=0.0, neighbors_max=0, mass_rel_err=r["max_rel_errors"]["mass"],
                   error_metric=f"mom_abs={r['max_abs_errors']['momentum']:.3g};com_abs={r['max_abs_errors']['com']:.3g}",
                   notes="RD-1 adaptive reference (read-only), active snapshot bytes, no hidden copy")
        rows.append(row)
        raw.append(dict(n=n, times_s=times, peak=int(peak), active_bytes=active_bytes))
    return rows, raw


def main():
    rows = []; raw = {"scaling": [], "adaptive": []}
    for model in ("baseline_rd1", "candidate_sph2"):
        for n, side in ((64, 4), (216, 6), (512, 8)):
            t0 = time.perf_counter()
            row, r = bench_model(model, n, side)
            rows.append(row); raw["scaling"].append(r)
            print(model, n, "done", round(time.perf_counter() - t0, 2), "s p50",
                  round(row["step_p50_ms"], 3), "ms p95", round(row["step_p95_ms"], 3), "ms")
    arows, araw = adaptive_cost()
    rows += arows; raw["adaptive"] = araw
    with (PKG / "BENCHMARKS.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys())); w.writeheader(); w.writerows(rows)
    (EV / "BENCHMARKS.csv").write_text((PKG / "BENCHMARKS.csv").read_text(encoding="utf-8"), encoding="utf-8")
    (EV / "benchmarks-raw.json").write_text(json.dumps(raw, indent=2), encoding="utf-8")
    print("wrote BENCHMARKS.csv")


if __name__ == "__main__":
    main()
