#!/usr/bin/env python3
"""Run E01..E16 CPU reference harness and emit raw outputs."""
from __future__ import annotations

import json
import os
import sys
import time

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(PKG, "tests"))

from harness.scenarios import SCENARIOS, run_scenario  # noqa: E402
from harness.successor import run_successor_scenarios  # noqa: E402


def main() -> int:
    raw_dir = os.path.join(PKG, "raw")
    os.makedirs(raw_dir, exist_ok=True)
    results = []
    t0 = time.perf_counter()
    succ = run_successor_scenarios()
    all_runs = [(eid, (lambda e=eid: run_scenario(e))) for eid, _ in SCENARIOS] \
        + [(s["id"], (lambda s=s: s)) for s in succ]
    for eid, fn in all_runs:
        r = fn()
        results.append(r)
        with open(os.path.join(raw_dir, eid + ".json"), "w", encoding="utf-8", newline="\n") as f:
            json.dump(r, f, ensure_ascii=False, indent=2, sort_keys=True, allow_nan=False)
            f.write("\n")
        failed = [c["name"] for c in r["checks"] if not c["ok"]]
        print(f"{eid}: {'PASS' if r['pass'] else 'FAIL'} checks={len(r['checks'])}"
              + (f" failed={failed}" if failed else ""))
    elapsed = time.perf_counter() - t0
    summary = {"status": "PASS" if all(r["pass"] for r in results) else "FAIL",
               "scenarios": [{"id": r["id"], "pass": r["pass"],
                              "checks": len(r["checks"]),
                              "failed": [c["name"] for c in r["checks"] if not c["ok"]]}
                             for r in results],
               "elapsed_s": round(elapsed, 6),
               "python": sys.version.split()[0],
               "note": "CPU_EXPERIMENT_VERIFIED_SCOPED only; NOT C++ execution, NOT UE"}
    with open(os.path.join(raw_dir, "all_results.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(summary, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    print(f"OVERALL: {summary['status']} ({len(results)} scenarios, {elapsed:.3f}s)")
    return 0 if summary["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
