from __future__ import annotations

import math
from typing import Any

from .common import measure_ms, peak_bytes
from .exp_common import _tstats
from .thermal import analytic_cosine, conduction_1d_cn

def _e1_case(n: int) -> list[float]:
    return conduction_1d_cn(
        n=n, length_m=1.0, area_m2=1.0, rho=1000.0, cp=1000.0, k=1.0,
        t0=lambda x: 300.0 + 50.0 * math.cos(math.pi * x / 1.0),
        t_end=10000.0, steps=400,
    )


def run_e1() -> dict[str, Any]:
    alpha = 1.0 / (1000.0 * 1000.0)
    errors: dict[int, float] = {}
    drifts: dict[int, float] = {}
    finite_ok = True
    for n in (64, 128, 256, 1024):
        vals = _e1_case(n)
        dx = 1.0 / n
        oracle = [analytic_cosine((i + 0.5) * dx, 1.0, 10000.0, alpha) for i in range(n)]
        err = math.sqrt(sum((a - b) ** 2 for a, b in zip(vals, oracle)) / n) / 50.0
        errors[n] = err
        cap = 1000.0 * 1000.0 * dx
        init = [300.0 + 50.0 * math.cos(math.pi * ((i + 0.5) * dx) / 1.0) for i in range(n)]
        drift = abs(sum(cap * t for t in vals) - sum(cap * t for t in init)) / (sum(cap * t for t in init))
        drifts[n] = drift
        finite_ok = finite_ok and all(math.isfinite(v) for v in vals)
    order = math.log(errors[64] / errors[256]) / math.log(4.0) if errors[256] > 0 else float("inf")
    timing = {}
    for n in (64, 256, 1024):
        timing[str(n)] = _tstats(measure_ms(lambda n=n: _e1_case(n)))
    _, peak = peak_bytes(lambda: _e1_case(1024))
    checks = {
        "rel_l2_error_N256_max_1e-4": errors[256] <= 1e-4,
        "convergence_order_min_1.8": order >= 1.8,
        "energy_drift_rel_max_1e-10": max(drifts.values()) <= 1e-10,
        "finite": finite_ok,
    }
    return {
        "id": "E1", "name": "thermal_conduction_analytic_cosine",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {"rel_l2_error": {str(k): v for k, v in errors.items()}, "convergence_order": order,
                     "energy_drift_rel": {str(k): v for k, v in drifts.items()},
                     "peak_tracemalloc_bytes": peak},
        "timing": timing,
    }
