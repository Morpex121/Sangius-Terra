"""Shared helpers: canonical hashing, typed refusal, timing and memory probes."""

from __future__ import annotations

import hashlib
import json
import math
import statistics
import time
import tracemalloc
from typing import Any, Callable


class Refused(Exception):
    """Typed refusal for invalid/stale/duplicate events or inputs."""

    def __init__(self, code: str, detail: str = "") -> None:
        super().__init__(f"{code}: {detail}" if detail else code)
        self.code = code
        self.detail = detail


def finite(value: float) -> bool:
    return isinstance(value, (int, float)) and math.isfinite(float(value))


def require_finite(value: float, name: str = "value") -> float:
    if not finite(value):
        raise Refused("NONFINITE_INPUT", name)
    return float(value)


def require_nonnegative(value: float, name: str = "value") -> float:
    v = require_finite(value, name)
    if v < 0.0:
        raise Refused("NEGATIVE_INPUT", name)
    return v


def canonical_json(obj: Any) -> str:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True, allow_nan=False)


def digest(obj: Any) -> str:
    return hashlib.sha256(canonical_json(obj).encode("utf-8")).hexdigest()


def percentile(values: list[float], p: float) -> float:
    if not values:
        return 0.0
    ordered = sorted(values)
    if len(ordered) == 1:
        return ordered[0]
    rank = (len(ordered) - 1) * p
    lo = int(math.floor(rank))
    hi = int(math.ceil(rank))
    if lo == hi:
        return ordered[lo]
    return ordered[lo] + (ordered[hi] - ordered[lo]) * (rank - lo)


def measure_ms(fn: Callable[[], Any], warmup: int = 3, repeats: int = 21) -> dict[str, Any]:
    """Time fn() in milliseconds. Deterministic workload; caller stores raw list separately."""
    result = None
    for _ in range(warmup):
        result = fn()
    samples: list[float] = []
    for _ in range(repeats):
        t0 = time.perf_counter_ns()
        result = fn()
        t1 = time.perf_counter_ns()
        samples.append((t1 - t0) / 1_000_000.0)
    return {
        "samples_ms": samples,
        "p50_ms": percentile(samples, 0.50),
        "p95_ms": percentile(samples, 0.95),
        "mean_ms": statistics.fmean(samples),
        "max_ms": max(samples),
        "warmup": warmup,
        "repeats": repeats,
        "result": result,
    }


def peak_bytes(fn: Callable[[], Any]) -> tuple[Any, int]:
    tracemalloc.start()
    before, _ = tracemalloc.get_traced_memory()
    result = fn()
    current, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    return result, max(0, peak - before)


def rel_err(got: float, expected: float, floor: float = 1e-30) -> float:
    return abs(got - expected) / max(abs(expected), floor)


def max_abs_diff(a: list[float], b: list[float]) -> float:
    if len(a) != len(b):
        raise ValueError("length mismatch")
    return max((abs(x - y) for x, y in zip(a, b)), default=0.0)


def check_finite_list(values: list[float]) -> bool:
    return all(finite(v) for v in values)


def add_boundary(a: float, b: float, name: str) -> float:
    return require_finite(a, name) + require_finite(b, name)
