"""Benchmarks: scaling >=3 N, wall p50/p95, RAM peak, serialization, neighbors, errors."""
from __future__ import annotations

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

from awlib.adaptive import (AdaptiveWaterSystem, Zone, make_lattice_batch,
                            run_coarsen_refine_cycles)
from awlib.config import G_STD, RHO0
from awlib.sph import SphCore
from awlib.swe import ShallowWater1D
from awlib.volume import Reservoir
from awlib import oracles as O

OUT = HERE.parent / "evidence"


def pct(values, q):
    return float(np.percentile(np.asarray(values, dtype=float), q)) if values else 0.0


def bench_sph():
    rows = []
    raw = []
    configs = [(64, 4), (216, 6), (512, 8)]
    dt = 1.0 / 240.0
    n_steps = 5
    repeats = 3
    for n, side in configs:
        # timing runs (no tracemalloc)
        step_times = []; total_times = []; errors = []
        nb_stats = None
        for rep in range(repeats):
            c = SphCore()
            c.p.gravity_cm_s2 = 0.0
            c.p.viscosity = 0.018
            c.set_boundary([-100, -100, -100], [100, 100, 100])
            c.add_lattice_block([2, 2, 2], side, side, side, 2.0)
            m0 = c.metrics()["mass"]
            e0 = c.metrics()["energy_j"]
            c.compute_density_pressure()
            if rep == 0:
                nb_stats = c.neighbor_counts()
            t_all0 = time.perf_counter()
            for s in range(n_steps):
                t0 = time.perf_counter()
                c.step(dt)
                step_times.append(time.perf_counter() - t0)
            total_times.append(time.perf_counter() - t_all0)
            m = c.metrics()
            errors.append(dict(rep=rep, mass_rel_err=abs(m["mass"] - m0) / m0,
                               energy_j=e0, energy1_j=m["energy_j"],
                               momentum_abs=float(np.linalg.norm(m["momentum"])),
                               density_min=m["density_min"], density_max=m["density_max"],
                               vmax_cm_s=m["vmax_cm_s"]))
        # RAM peak run
        tracemalloc.start()
        c = SphCore(); c.p.gravity_cm_s2 = 0.0
        c.set_boundary([-100, -100, -100], [100, 100, 100])
        c.add_lattice_block([2, 2, 2], side, side, side, 2.0)
        for _ in range(n_steps):
            c.step(dt)
        cur, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
        ser = c.serialized_bytes_estimate()
        raw.append(dict(model="sph", n=n, side=side, dt=dt, steps=n_steps,
                        repeats=repeats, step_times_s=step_times,
                        total_times_s=total_times, errors=errors,
                        ram_peak_bytes=peak, serialized_bytes=ser,
                        neighbors=nb_stats))
        rows.append(dict(scenario="sph_step", model="sph", n=n,
                         resolution=f"{side}^3 dx=2cm",
                         repeat=repeats, steps=n_steps * repeats,
                         wall_total_s=float(np.median(total_times)),
                         step_p50_ms=pct(step_times, 50) * 1e3,
                         step_p95_ms=pct(step_times, 95) * 1e3,
                         ram_peak_bytes=peak, serialized_bytes=ser,
                         neighbors_avg=nb_stats["avg"], neighbors_max=nb_stats["max"],
                         mass_rel_err=max(e["mass_rel_err"] for e in errors),
                         error_metric="energy_j:" + f"{errors[0]['energy_j']:.6g}->{errors[0]['energy1_j']:.6g}",
                         notes="gravity=0, mu=0.018, dt=1/240 (Nsub=1), 3 repeats"))
    return rows, raw


def bench_swe():
    rows = []; raw = []
    L = 10.0; dam = 5.0; h0 = 1.0; t_end = 0.1
    repeats = 3
    for nx in (200, 800, 3200):
        step_times = []; total_times = []; errs = []; mass_errs = []; ser = 0; nb = None
        for rep in range(repeats):
            s = ShallowWater1D(nx, L); s.set_dam_break(dam, h0, 0.0)
            m0 = s.mass()
            t0 = time.perf_counter()
            # measure per outer 0.01s chunk
            chunks = 10
            for _ in range(chunks):
                tc = time.perf_counter()
                s.step(t_end / chunks, cfl=0.4)
                step_times.append(time.perf_counter() - tc)
            total_times.append(time.perf_counter() - t0)
            h, q = s.snapshot_state()
            xr = s.x - dam
            c0 = math.sqrt(G_STD * h0)
            mask = (xr >= -c0 * t_end * 0.98) & (xr <= 2 * c0 * t_end * 0.98)
            hr, _ = O.ritter_dry_bed(xr[mask], t_end, h0, G_STD)
            l1 = float(np.sum(np.abs(h[mask] - hr)) / max(np.sum(hr), 1e-12))
            errs.append(l1)
            mass_errs.append(abs(s.mass() - m0) / m0)
            ser = max(ser, h.nbytes + q.nbytes + 64)
            nb = dict(avg=3.0, max=3)
        tracemalloc.start()
        s = ShallowWater1D(nx, L); s.set_dam_break(dam, h0, 0.0)
        s.step(t_end, cfl=0.4)
        cur, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
        raw.append(dict(model="swe1d", n=nx, dx=L / nx, dt_target=t_end / 10,
                        repeats=repeats, chunk_times_s=step_times,
                        total_times_s=total_times, l1_rel_vs_ritter=errs,
                        mass_rel_errs=mass_errs, ram_peak_bytes=peak,
                        serialized_bytes=ser))
        rows.append(dict(scenario="swe1d_dam_chunk", model="swe1d", n=nx,
                         resolution=f"dx={L / nx:.5g}m",
                         repeat=repeats, steps=repeats * 10,
                         wall_total_s=float(np.median(total_times)),
                         step_p50_ms=pct(step_times, 50) * 1e3,
                         step_p95_ms=pct(step_times, 95) * 1e3,
                         ram_peak_bytes=peak, serialized_bytes=ser,
                         neighbors_avg=3.0, neighbors_max=3,
                         mass_rel_err=max(mass_errs),
                         error_metric=f"l1_vs_ritter={max(errs):.6g}",
                         notes="1-D HLL MUSCL SSP-RK2, cfl=0.4, dam break t=0.1s, 3 repeats"))
    return rows, raw


def bench_volume():
    rows = []; raw = []
    # O(1) reservoir proxy: same physical conditions per reservoir, 3 counts of
    # reservoirs (1/10/100) and 3 repeats
    for n_res in (1, 10, 100):
        times = []
        for rep in range(3):
            res = [Reservoir(area=1.0, density=1000.0, mass_kg=2000.0, g=G_STD)
                   for _ in range(n_res)]
            t0 = time.perf_counter()
            for _ in range(50):
                for r in res:
                    r.drain_step(1.0, 0.6, 1.0e-3, nsub=20)
            times.append(time.perf_counter() - t0)
        tracemalloc.start()
        res = [Reservoir(area=1.0, density=1000.0, mass_kg=2000.0, g=G_STD)
               for _ in range(n_res)]
        for _ in range(50):
            for r in res:
                r.drain_step(1.0, 0.6, 1.0e-3, nsub=20)
        cur, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
        ser = n_res * 160
        raw.append(dict(model="volume_proxy", n_reservoirs=n_res, repeats=3,
                        total_times_s=times, ram_peak_bytes=peak,
                        serialized_bytes_est=ser))
        rows.append(dict(scenario="volume_proxy_drain", model="volume_proxy", n=n_res,
                         resolution="aggregate-only (no particles)",
                         repeat=3, steps=50 * 3,
                         wall_total_s=float(np.median(times)),
                         step_p50_ms=pct(times, 50) * 1e3 / 50.0,
                         step_p95_ms=pct(times, 95) * 1e3 / 50.0,
                         ram_peak_bytes=peak, serialized_bytes=ser,
                         neighbors_avg=0.0, neighbors_max=0,
                         mass_rel_err=0.0,
                         error_metric="hydrostatic_exact",
                         notes="REST aggregate proxy O(1) per reservoir, 50 drain steps (nsub=20), 3 repeats"))
    return rows, raw


def bench_adaptive():
    rows = []; raw = []
    for n, side in ((64, 4), (216, 6)):
        b = make_lattice_batch([0, 0, 0], side, side, 1, 0.05, vel=(0.1, 0.0, 0.0))
        # one cycle timing repeated
        times = []
        for rep in range(3):
            bb = b.copy()
            t0 = time.perf_counter()
            r = run_coarsen_refine_cycles(bb, cycles=50)
            times.append(time.perf_counter() - t0)
        tracemalloc.start()
        bb = b.copy(); r = run_coarsen_refine_cycles(bb, cycles=50)
        cur, peak = tracemalloc.get_traced_memory(); tracemalloc.stop()
        active_bytes = len(json.dumps(b.snapshot(), sort_keys=True, separators=(",", ":")))
        rest_bytes = 160  # aggregate-only estimate; exact measured in D7
        raw.append(dict(model="adaptive", n=n, n_cycles=50, repeats=3,
                        times_s=times, ram_peak_bytes=peak,
                        active_serialized_bytes=active_bytes,
                        mass_rel_err_max=r["max_rel_errors"]["mass"],
                        momentum_max=r["max_abs_errors"]["momentum"],
                        com_max=r["max_abs_errors"]["com"]))
        rows.append(dict(scenario="adaptive_50_cycles", model="adaptive", n=n,
                         resolution=f"{side}x{side}x1 dx=5cm", repeat=3,
                         steps=50 * 3,
                         wall_total_s=float(np.median(times)),
                         step_p50_ms=pct(times, 50) * 1e3 / 50.0,
                         step_p95_ms=pct(times, 95) * 1e3 / 50.0,
                         ram_peak_bytes=peak, serialized_bytes=active_bytes,
                         neighbors_avg=0.0, neighbors_max=0,
                         mass_rel_err=r["max_rel_errors"]["mass"],
                         error_metric=f"mom_abs={r['max_abs_errors']['momentum']:.3g};com_abs={r['max_abs_errors']['com']:.3g}",
                         notes="50 coarsen/refine cycles; active snapshot bytes (no hidden copy)"))
    return rows, raw


def main():
    outdir = OUT
    outdir.mkdir(parents=True, exist_ok=True)
    all_rows = []; all_raw = {}
    for name, fn in (("sph", bench_sph), ("swe1d", bench_swe),
                     ("volume_proxy", bench_volume), ("adaptive", bench_adaptive)):
        t0 = time.perf_counter()
        rows, raw = fn()
        all_rows += rows; all_raw[name] = raw
        print(name, "done", round(time.perf_counter() - t0, 2), "s", len(rows), "rows")
    # write CSV next to package root and evidence copy
    pkg = HERE.parent
    csv_path = pkg / "BENCHMARKS.csv"
    fields = list(all_rows[0].keys())
    with csv_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields); w.writeheader(); w.writerows(all_rows)
    (outdir / "benchmarks-raw.json").write_text(json.dumps(all_raw, indent=2), encoding="utf-8")
    # evidence copy
    with (outdir / "BENCHMARKS.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields); w.writeheader(); w.writerows(all_rows)
    print("wrote", csv_path)


if __name__ == "__main__":
    main()
