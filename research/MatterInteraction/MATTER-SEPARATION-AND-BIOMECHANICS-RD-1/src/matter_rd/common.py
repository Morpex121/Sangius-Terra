"""Shared constants, deterministic RNG, canonical JSON hashing and measurement helpers."""
import hashlib
import json
import math
import statistics
import time

SEED = 20261224
EPS = 1e-12


class Lcg:
    """Deterministic 64-bit LCG (independent of Python's random module state)."""

    def __init__(self, seed=SEED):
        self.s = (seed * 6364136223846793005 + 1442695040888963407) & ((1 << 64) - 1)

    def next_u64(self):
        self.s = (self.s * 6364136223846793005 + 1442695040888963407) & ((1 << 64) - 1)
        return self.s

    def uniform(self, a=0.0, b=1.0):
        u = (self.next_u64() >> 11) * (1.0 / (1 << 53))
        return a + (b - a) * u

    def randint(self, a, b):
        return a + self.next_u64() % (b - a + 1)


def canonical_json(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True)


def sha256_hex(data):
    if isinstance(data, str):
        data = data.encode("utf-8")
    return hashlib.sha256(data).hexdigest()


def state_hash(obj):
    return sha256_hex(canonical_json(obj))


def bench(fn, repeats=15, warmup=2):
    """Return p50/p95 ms and samples. Measures wall time (perf_counter) only."""
    for _ in range(warmup):
        fn()
    samples = []
    for _ in range(repeats):
        t0 = time.perf_counter()
        fn()
        samples.append((time.perf_counter() - t0) * 1000.0)
    samples.sort()
    return {
        "p50_ms": round(statistics.median(samples), 6),
        "p95_ms": round(samples[min(len(samples) - 1, int(math.ceil(0.95 * len(samples))) - 1)], 6),
        "n": len(samples),
        "min_ms": round(samples[0], 6),
        "max_ms": round(samples[-1], 6),
    }


def rel_err(a, b, scale_floor=1e-300):
    return abs(a - b) / max(abs(b), scale_floor)


def ok_status(criteria):
    return "PASS" if all(c["ok"] for c in criteria) else "FAIL"


def crit(cid, value, op, threshold, oracle="analytic", metric=None):
    if op == "<=":
        ok = bool(value <= threshold)
    elif op == "<":
        ok = bool(value < threshold)
    elif op == ">=":
        ok = bool(value >= threshold)
    elif op == ">":
        ok = bool(value > threshold)
    elif op == "==":
        ok = bool(value == threshold)
    else:
        raise ValueError(op)
    return {
        "id": cid, "metric": metric or cid, "value": value, "op": op,
        "threshold": threshold, "ok": ok, "oracle_kind": oracle,
    }
