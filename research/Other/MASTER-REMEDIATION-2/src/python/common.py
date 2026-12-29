"""Shared helpers for MASTER-REMEDIATION-2 (CPU reference, stdlib + optional numpy in gates)."""
from __future__ import annotations

import hashlib
import json
import math
import os
import time

SCHEMA = "master-remediation-2.result.v1"
PKG = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def canon(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=False, allow_nan=False)


def digest(obj):
    return hashlib.sha256(canon(obj).encode("utf-8")).hexdigest()


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: str) -> str:
    return sha256_bytes(open(path, "rb").read())


def is_finite_value(v) -> bool:
    if isinstance(v, bool) or v is None or isinstance(v, str):
        return True
    if isinstance(v, int):
        return True
    if isinstance(v, float):
        return math.isfinite(v)
    if isinstance(v, (list, tuple)):
        return all(is_finite_value(x) for x in v)
    if isinstance(v, dict):
        return all(is_finite_value(x) for x in v.values())
    return False


def close(a, b, rel=1e-9, abs_=1e-12):
    if not (isinstance(a, (int, float)) and isinstance(b, (int, float))):
        return False
    if not (math.isfinite(a) and math.isfinite(b)):
        return False
    return abs(a - b) <= max(abs_, rel * max(abs(a), abs(b)))


def check(name, oracle, expected, actual, passed, detail=None):
    """Structured check record. Aggregator requires oracle/expected/actual/executed."""
    return {
        "id": name,
        "name": name,
        "oracle": str(oracle),
        "expected": expected,
        "actual": actual,
        "passed": bool(passed),
        "executed": True,
        "detail": detail if detail is not None else "",
    }


def mutation(mid, target, applied, killed, failure_kind, reason, failed_checks=None):
    return {
        "id": mid,
        "target": target,
        "applied": bool(applied),
        "killed": bool(killed),
        "executed": True,
        "failure_kind": failure_kind,
        "reason": reason,
        "failed_checks": list(failed_checks or []),
    }


def gate_result(gate_id, name, checks, mutations=None, physical_verdict=None,
                execution_status="OK", errors=None, notes=None, extra=None):
    c = list(checks or [])
    m = list(mutations or [])
    if physical_verdict is None:
        all_ok = all(x.get("passed") is True for x in c) and all(
            x.get("killed") is True and x.get("applied") is True for x in m)
        physical_verdict = "PASS" if all_ok else "FAIL"
    out = {
        "schema": SCHEMA,
        "gate_id": gate_id,
        "name": name,
        "execution_status": execution_status,
        "physical_verdict": physical_verdict,
        "checks": c,
        "mutations": m,
        "errors": list(errors or []),
        "notes": notes or "",
    }
    if extra:
        out["extra"] = extra
    return out


class Timer:
    def __init__(self):
        self.t0 = time.perf_counter()

    def elapsed(self):
        return time.perf_counter() - self.t0
