"""Common helpers for STRUCTURAL-REFERENCE-RD-1 (CPU-only, SI units)."""
from __future__ import annotations

import hashlib
import json
import math
import time
import tracemalloc
from pathlib import Path
from typing import Any, Callable, Dict, Iterable, List, Sequence, Tuple

import numpy as np


SEED = 20261224


def rng(seed: int = SEED) -> np.random.Generator:
    return np.random.default_rng(seed)


def rel_error(a: float, b: float, scale: float | None = None) -> float:
    denom = abs(scale) if scale is not None else max(abs(a), abs(b), 1e-300)
    return float(abs(a - b) / denom)


def rel_norm_err(a: np.ndarray, b: np.ndarray) -> float:
    a = np.asarray(a, dtype=float)
    b = np.asarray(b, dtype=float)
    denom = np.linalg.norm(b)
    if denom == 0.0:
        denom = max(np.linalg.norm(a), 1e-300)
    return float(np.linalg.norm(a - b) / denom)


def timer_ms(fn: Callable[[], Any], repeats: int = 1, warmup: int = 0) -> Tuple[Any, Dict[str, float]]:
    """Measure wall time of fn; return (result, stats_ms) with p50/p95/max/mean."""
    for _ in range(warmup):
        fn()
    times: List[float] = []
    out = None
    for _ in range(repeats):
        t0 = time.perf_counter()
        out = fn()
        times.append((time.perf_counter() - t0) * 1000.0)
    arr = np.asarray(times, dtype=float)
    stats = {
        "n": int(repeats),
        "p50_ms": float(np.percentile(arr, 50)),
        "p95_ms": float(np.percentile(arr, 95)),
        "min_ms": float(arr.min()),
        "max_ms": float(arr.max()),
        "mean_ms": float(arr.mean()),
    }
    return out, stats


def peak_memory_bytes(fn: Callable[[], Any]) -> Tuple[Any, int]:
    tracemalloc.start()
    try:
        out = fn()
        _, peak = tracemalloc.get_traced_memory()
    finally:
        tracemalloc.stop()
    return out, int(peak)


def canonical_json(obj: Any) -> str:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True, allow_nan=False)


def sha256_text(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def write_json(path: Path, obj: Any) -> None:
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(obj, indent=2, ensure_ascii=True, allow_nan=False, sort_keys=False)
    path.write_text(text + "\n", encoding="utf-8", newline="\n")


def read_json(path: Path) -> Any:
    return json.loads(Path(path).read_text(encoding="utf-8"))


def write_csv(path: Path, rows: Sequence[Dict[str, Any]]) -> None:
    import csv
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    if not rows:
        path.write_text("", encoding="utf-8", newline="\n")
        return
    keys: List[str] = []
    for r in rows:
        for k in r:
            if k not in keys:
                keys.append(k)
    with path.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=keys)
        w.writeheader()
        for r in rows:
            w.writerow(r)


def status_from(bool_ok: bool, pass_label: str = "PASS", fail_label: str = "FAIL") -> str:
    return pass_label if bool_ok else fail_label


def to_native(obj: Any) -> Any:
    """Recursively convert numpy scalars/arrays and tuples to plain JSON-serializable values."""
    if isinstance(obj, dict):
        return {str(k): to_native(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [to_native(v) for v in obj]
    if isinstance(obj, np.ndarray):
        return [to_native(v) for v in obj.tolist()]
    if isinstance(obj, (np.floating,)):
        return float(obj)
    if isinstance(obj, (np.integer,)):
        return int(obj)
    if isinstance(obj, (np.bool_,)):
        return bool(obj)
    if isinstance(obj, Path):
        return str(obj)
    return obj
