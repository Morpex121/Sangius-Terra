"""PYTHON_ONLY performance microbenchmarks (full scan vs dirty-region index).

Timings are Python wall-clock on the harness host. They are NOT UE
performance, NOT C++ performance and NOT GPU measurements.
"""
from __future__ import annotations

import math
import random
import time
import tracemalloc
from typing import Dict, List, Tuple


def build_world(n: int, seed: int) -> Tuple[List[Dict[str, float]], Dict[Tuple[int, int], List[int]]]:
    rng = random.Random(seed)
    cells: List[Dict[str, float]] = []
    grid: Dict[Tuple[int, int], List[int]] = {}
    for i in range(n):
        x = rng.randrange(0, 1000)
        y = rng.randrange(0, 1000)
        cells.append({"x": x, "y": y, "mass": 1.0, "temp": 0.0})
        grid.setdefault((x // 32, y // 32), []).append(i)
    return cells, grid


def full_scan(cells: List[Dict[str, float]], dirty_box: Tuple[int, int, int, int]) -> int:
    x0, y0, x1, y1 = dirty_box
    count = 0
    for c in cells:
        if x0 <= c["x"] <= x1 and y0 <= c["y"] <= y1:
            c["temp"] += 1.0
            count += 1
    return count


def dirty_region(cells: List[Dict[str, float]], grid: Dict[Tuple[int, int], List[int]],
                 dirty_box: Tuple[int, int, int, int]) -> int:
    x0, y0, x1, y1 = dirty_box
    gx0, gx1 = x0 // 32, x1 // 32
    gy0, gy1 = y0 // 32, y1 // 32
    count = 0
    for gx in range(gx0, gx1 + 1):
        for gy in range(gy0, gy1 + 1):
            for idx in grid.get((gx, gy), []):
                c = cells[idx]
                if x0 <= c["x"] <= x1 and y0 <= c["y"] <= y1:
                    c["temp"] += 1.0
                    count += 1
    return count


def percentile(samples: List[float], p: float) -> float:
    if not samples:
        return 0.0
    s = sorted(samples)
    k = min(len(s) - 1, max(0, int(math.ceil(p * len(s))) - 1))
    return s[k]


def benchmark_size(n: int, seeds: List[int], repeats: int = 7,
                   dirty_fraction: float = 0.02) -> Dict[str, object]:
    full_ms: List[float] = []
    dirty_ms: List[float] = []
    for seed in seeds:
        box = (100, 100, int(100 + 1000 * math.sqrt(dirty_fraction)),
               int(100 + 1000 * math.sqrt(dirty_fraction)))
        cells_a, grid_a = build_world(n, seed)
        cells_b, grid_b = build_world(n, seed)
        # warmup
        full_scan(cells_a, box); dirty_region(cells_b, grid_b, box)
        for _ in range(repeats):
            t0 = time.perf_counter(); cnt_a = full_scan(cells_a, box); t1 = time.perf_counter()
            full_ms.append((t1 - t0) * 1000.0)
            t0 = time.perf_counter(); cnt_b = dirty_region(cells_b, grid_b, box); t1 = time.perf_counter()
            dirty_ms.append((t1 - t0) * 1000.0)
            if cnt_a != cnt_b:
                raise AssertionError("dirty_region_result_mismatch")
            # reset temps to keep work equal across repeats
            for c in cells_a:
                c["temp"] = 0.0
            for c in cells_b:
                c["temp"] = 0.0
    return {
        "n": n,
        "seeds": seeds,
        "repeats": repeats,
        "dirty_fraction_linear": math.sqrt(dirty_fraction),
        "full_scan_ms_p50": percentile(full_ms, 0.5),
        "full_scan_ms_p95": percentile(full_ms, 0.95),
        "dirty_region_ms_p50": percentile(dirty_ms, 0.5),
        "dirty_region_ms_p95": percentile(dirty_ms, 0.95),
        "speedup_p50_python_only": percentile(full_ms, 0.5) / max(1e-9, percentile(dirty_ms, 0.5)),
        "label": "PYTHON_ONLY",
    }


def memory_estimate(n: int, seed: int) -> Dict[str, float]:
    tracemalloc.start()
    cells, grid = build_world(n, seed)
    current, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    return {"n": n, "current_bytes": float(current), "peak_bytes": float(peak)}


def complexity_note() -> Dict[str, str]:
    return {
        "full_scan": "O(N) per operation",
        "dirty_region": "O(K + buckets) per operation, K = dirty cells",
        "caveat": "Python timings imported nowhere into UE; C++/GPU speedup NOT_MEASURED",
        "target_host": "i5 10th gen, 32 GB RAM, RTX 3060 6 GB (shared UE budget)",
    }
