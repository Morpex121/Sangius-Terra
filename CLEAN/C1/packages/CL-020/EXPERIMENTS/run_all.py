#!/usr/bin/env python3
"""CL-CL-020 reproducible experiments: sample, edges, seeds, timing.

Writes RESULTS/sample.json, RESULTS/edges.json, RESULTS/cost.json,
RESULTS/summary.json. Deterministic; no network; no UE.
"""
from __future__ import annotations

import importlib.util
import json
import math
import platform
import time
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
RES = PKG / "RESULTS"
RES.mkdir(exist_ok=True)


def _load():
    spec = importlib.util.spec_from_file_location("solve_020", PKG / "SOURCE" / "solve.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


S = _load()
SAMPLE = {'checks': ['missing_git', 'missing_exe', 'hash_mismatch', 'verified', 'missing_csv']}
EXPECTED = ['BLOCKED', 'BLOCKED', 'FAIL', 'PASS', 'BLOCKED']
EDGES = json.loads((PKG / "TESTS" / "edges.json").read_text(encoding="utf-8"))
N_ITER = 200


def same(a, b):
    if isinstance(b, list):
        return isinstance(a, list) and len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(b, bool):
        return isinstance(a, bool) and a == b
    if isinstance(b, (int, float)):
        return isinstance(a, (int, float)) and not isinstance(a, bool) and math.isclose(a, b, abs_tol=1e-9, rel_tol=1e-9)
    return type(a) is type(b) and a == b


def main():
    out = S.solve(SAMPLE)
    (RES / "sample.json").write_text(json.dumps({
        "case": SAMPLE, "expected": EXPECTED, "got": out, "match": same(out, EXPECTED)
    }, ensure_ascii=False, indent=1), encoding="utf-8")

    rows = []
    for c in EDGES:
        row = {"name": c["name"], "case": c["case"]}
        try:
            got = S.solve(c["case"])
            row["got"] = got
            row["expect_error"] = False
            row["match"] = same(got, c["expect"])
        except (ValueError, KeyError, TypeError) as exc:
            row["error"] = str(exc)
            row["expect_error"] = bool(c.get("expect_error"))
            row["match"] = bool(c.get("expect_error"))
        rows.append(row)
    (RES / "edges.json").write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding="utf-8")

    # timing: sample repeated (pure CPU, single thread)
    t0 = time.perf_counter()
    for _ in range(N_ITER):
        S.solve(SAMPLE)
    per_call_us = (time.perf_counter() - t0) / N_ITER * 1e6
    (RES / "cost.json").write_text(json.dumps({
        "n_iter": N_ITER,
        "solve_per_call_us": per_call_us,
        "memory": "O(1) workspace (input-size only)",
        "python": platform.python_version(),
        "machine": platform.machine(),
    }, ensure_ascii=False, indent=1), encoding="utf-8")

    summary = {
        "task": "CL-020",
        "sample_match": same(out, EXPECTED),
        "edges_total": len(rows),
        "edges_match": sum(1 for r in rows if r["match"]),
        "solve_per_call_us": per_call_us,
    }
    (RES / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps(summary, ensure_ascii=False))
    return 0 if summary["sample_match"] and summary["edges_match"] == summary["edges_total"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
