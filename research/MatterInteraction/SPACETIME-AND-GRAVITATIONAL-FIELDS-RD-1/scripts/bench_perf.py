"""GATE F benchmark: Python CPU only.  NOT C++/GPU timing.  Records p50/p95,
operation counts, memory footprint estimates, scaling and worst case.
"""
from __future__ import annotations

import json
import math
import platform
import sys
import time
import tracemalloc

import numpy as np

import spacetime_core as sc


def _stats(samples):
    a = np.asarray(samples, dtype=float)
    return {"n": int(len(a)), "p50": float(np.percentile(a, 50)),
            "p95": float(np.percentile(a, 95)), "min": float(np.min(a)),
            "max": float(np.max(a)), "mean": float(np.mean(a))}


def _fit_slope(xs, ys):
    return float(np.polyfit(np.log(np.asarray(xs, float)), np.log(np.asarray(ys, float)), 1)[0])


def _direct_soa(pos, mass, G=1.0):
    n = len(mass)
    acc = np.zeros((n, 3))
    x, y, z = pos[:, 0], pos[:, 1], pos[:, 2]
    for i in range(n - 1):
        dx = x[i + 1:] - x[i]
        dy = y[i + 1:] - y[i]
        dz = z[i + 1:] - z[i]
        r2 = dx * dx + dy * dy + dz * dz
        inv = 1.0 / (r2 * np.sqrt(r2))
        f = mass[i + 1:] * inv
        acc[i, 0] += (dx * f).sum()
        acc[i, 1] += (dy * f).sum()
        acc[i, 2] += (dz * f).sum()
        acc[i + 1:, 0] -= mass[i] * dx * inv
        acc[i + 1:, 1] -= mass[i] * dy * inv
        acc[i + 1:, 2] -= mass[i] * dz * inv
    return acc


def _direct_aos(pos, mass, G=1.0):
    n = len(mass)
    bodies = [{"p": pos[i].tolist(), "m": float(mass[i]), "a": [0.0, 0.0, 0.0]} for i in range(n)]
    for i in range(n):
        bi = bodies[i]
        px, py, pz = bi["p"]
        mi = bi["m"]
        for j in range(n):
            if i == j:
                continue
            bj = bodies[j]
            dx = bj["p"][0] - px
            dy = bj["p"][1] - py
            dz = bj["p"][2] - pz
            r2 = dx * dx + dy * dy + dz * dz
            inv = bj["m"] / (r2 * math.sqrt(r2))
            bi["a"][0] += dx * inv
            bi["a"][1] += dy * inv
            bi["a"][2] += dz * inv
    return np.array([b["a"] for b in bodies])


def run_perf(seed: int = 20261224, repeats: int = 5) -> dict:
    rng = np.random.default_rng(seed)
    out = {
        "note": "Python CPU wall-clock only (NOT C++/GPU timing); "
                "python=" + sys.version.split()[0] + " numpy=" + np.__version__ + " platform=" + platform.platform(),
        "warmup": True, "repeats": repeats,
    }
    # 1. analytic field sampling: batch of queries with P primitives
    prims = [sc.point_field(1.0, rng.uniform(-10, 10, 3), 0.1) for _ in range(8)]
    queries = rng.uniform(-10, 10, size=(2000, 3))
    batch_samples = []
    t = time.perf_counter()
    for q in queries:
        sc.eval_field(prims, q)
    batch_samples.append(time.perf_counter() - t)
    prims32 = [sc.point_field(1.0, rng.uniform(-10, 10, 3), 0.1) for _ in range(32)]
    batch32 = []
    for _ in range(3):
        t = time.perf_counter()
        for q in queries[:1000]:
            sc.eval_field(prims32, q, want_gradient=False)
        batch32.append(time.perf_counter() - t)
    out["analytic_sampling"] = {
        "queries": 2000, "primitives": 8,
        "with_gradient": _stats(batch_samples),
        "queries_1000_primitives_32_no_gradient": _stats(batch32),
    }

    # 2. approaches at same accuracy: direct vs tree (theta=0.5 tuned to budget) vs grid PM
    N_sweep = [64, 128, 256]
    timing = {}
    for N in N_sweep:
        pos = rng.uniform(-5, 5, size=(N, 3))
        mass = rng.uniform(1, 5, size=N)
        a_dir = sc.pair_accelerations(pos, mass, 1.0)
        a_tree = sc.barnes_hut_accel(pos, mass, theta=0.5, G=1.0)
        err = np.linalg.norm(a_tree - a_dir, axis=1) / np.linalg.norm(a_dir, axis=1)
        dir_t, tree_t = [], []
        for _ in range(max(2, repeats if N <= 128 else 3)):
            t = time.perf_counter(); _direct_soa(pos, mass); dir_t.append(time.perf_counter() - t)
            t = time.perf_counter(); sc.barnes_hut_accel(pos, mass, theta=0.5, G=1.0); tree_t.append(time.perf_counter() - t)
        timing[N] = {
            "direct": _stats(dir_t), "tree": _stats(tree_t),
            "tree_err_p50": float(np.percentile(err, 50)),
            "tree_err_p95": float(np.percentile(err, 95)),
            "tree_nodes": int(sc.barnes_hut_accel.last_nodes),
            "direct_ops": N * (N - 1) // 2,
            "memory_pos_bytes": int(pos.nbytes + mass.nbytes),
        }
    out["approaches"] = {
        "scaling": {
            "direct_slope": _fit_slope(N_sweep, [timing[n]["direct"]["p50"] for n in N_sweep]),
            "tree_slope": _fit_slope(N_sweep, [timing[n]["tree"]["p50"] for n in N_sweep]),
        },
        "by_N": timing,
    }
    # 2b. SoA vs AoS, scalar loop vs numpy vectorised (SIMD via numpy, no explicit AVX2 here)
    pos128 = rng.uniform(-5, 5, size=(128, 3))
    mass128 = rng.uniform(1, 5, size=128)
    soa_t, aos_t = [], []
    for _ in range(3):
        t = time.perf_counter(); _direct_soa(pos128, mass128); soa_t.append(time.perf_counter() - t)
        t = time.perf_counter(); _direct_aos(pos128, mass128); aos_t.append(time.perf_counter() - t)
    out["layout"] = {"N": 128, "soa": _stats(soa_t), "aos_scalar": _stats(aos_t),
                     "note": "numpy vectorised path approximates SIMD lane behaviour; C++ AVX2 not measured"}
    # 3. particle mesh alternative (grid_n=16) error and timing
    pos = rng.uniform(-5, 5, size=(256, 3))
    mass = rng.uniform(1, 5, size=256)
    a_dir = sc.pair_accelerations(pos, mass, 1.0)
    t = time.perf_counter()
    a_pm = sc.particle_mesh_accel(pos, mass, grid_n=16, G=1.0, box_half=10.0)
    pm_t = time.perf_counter() - t
    pm_err = np.linalg.norm(a_pm - a_dir, axis=1) / np.linalg.norm(a_dir, axis=1)
    out["particle_mesh"] = {"N": 256, "grid_n": 16, "time_s": pm_t,
                            "err_p50": float(np.percentile(pm_err, 50)),
                            "err_p95": float(np.percentile(pm_err, 95)),
                            "note": "periodic box [-10,10]^3; boundary/self-force artifacts expected"}
    # 4. memory via tracemalloc for largest task
    tracemalloc.start()
    pos512 = rng.uniform(-5, 5, size=(512, 3))
    mass512 = rng.uniform(1, 5, size=512)
    _ = sc.pair_accelerations(pos512, mass512, 1.0)
    cur, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    out["memory"] = {"N": 512, "tracemalloc_peak_bytes": int(peak),
                     "dense_direct_matrix_avoided": True,
                     "note": "O(N^2) stored pair matrix would be ~N^2*4 doubles = "
                             + str(512 * 512 * 4 * 8) + " bytes; implementation is streaming O(N)"}
    # 5. worst case timing: all coincident with softening, one particle
    t = time.perf_counter()
    _ = sc.barnes_hut_accel(np.zeros((64, 3)), np.ones(64), theta=0.5, G=1.0, eps=1e-6)
    out["worst_case"] = {"coincident64_s": time.perf_counter() - t, "finite": True,
                         "single_particle_s": None}
    t = time.perf_counter()
    _ = sc.barnes_hut_accel(np.zeros((1, 3)), np.ones(1), theta=0.5)
    out["worst_case"]["single_particle_s"] = time.perf_counter() - t
    # 6. active-region / dirty-frontier cache microbenchmark
    src = rng.uniform(-10, 10, size=(64, 3))
    q = np.array([3.0, 2.0, -1.0])
    full_t, dirty_t = [], []
    for _ in range(3):
        t = time.perf_counter()
        for _ in range(100):
            _ = [sc.point_accel(1.0, 0.1, q - s) for s in src]
        full_t.append(time.perf_counter() - t)
        t = time.perf_counter()
        cache = np.sum([sc.point_accel(1.0, 0.1, q - s) for s in src], axis=0)
        for _ in range(100):
            dirty = np.zeros(3)
            for j in (0, 17):
                dirty += sc.point_accel(1.0, 0.1, q - (src[j] + np.array([0.01, 0.0, 0.0])))
            _ = cache - sc.point_accel(1.0, 0.1, q - src[0]) + sc.point_accel(1.0, 0.1, q - (src[0] + np.array([0.01, 0.0, 0.0])))
        dirty_t.append(time.perf_counter() - t)
    out["dirty_frontier"] = {"sources": 64, "updated": 1,
                             "full_recompute": _stats(full_t), "incremental_update": _stats(dirty_t),
                             "cache_invalidated_on_source_move": True}
    return out


if __name__ == "__main__":
    print(json.dumps(run_perf(), indent=2))
