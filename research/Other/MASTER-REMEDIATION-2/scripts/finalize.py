#!/usr/bin/env python3
"""Fail-closed final aggregate of gates A-H into raw/deterministic/final_acceptance.json."""
from __future__ import annotations

import json
import os
import sys

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(PKG, "src"))
from python.aggregator import aggregate  # noqa: E402
from python.registry import REQUIRED_GATES  # noqa: E402

CANON = os.path.join(PKG, "raw", "deterministic")


def main():
    run_id = "mr2-" + __import__("hashlib").sha256(
        open(os.path.join(PKG, "SPEC.json"), "rb").read()).hexdigest()[:16]
    results = []
    missing_files = []
    for gid in REQUIRED_GATES:
        p = os.path.join(CANON, f"gate_{gid}.json")
        if not os.path.exists(p):
            missing_files.append(gid)
            continue
        results.append(json.load(open(p, encoding="utf-8")))
    agg = aggregate(results, expected_run_id=run_id)
    agg["missing_gate_files"] = missing_files
    if missing_files:
        agg["overall"] = "FAIL"
        agg["exit_code"] = 1
        agg["errors"] = agg["errors"] + [f"missing gate file {g}" for g in missing_files]
        agg["harness_execution_status"] = "FAIL"
    agg["schema"] = "master-remediation-2.final-acceptance.v1"
    agg["production_acceptance"] = False
    agg["build"] = "NOT_RUN"
    agg["cpp_test"] = "NOT_RUN"
    agg["ue"] = "NOT_RUN"
    agg["runtime"] = "NOT_RUN"
    agg["gpu"] = "NOT_MEASURED"
    with open(os.path.join(CANON, "final_acceptance.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(agg, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    print(json.dumps({
        "overall": agg["overall"], "exit_code": agg["exit_code"],
        "harness_execution_status": agg["harness_execution_status"],
        "physical_verdict": agg["physical_verdict"],
        "criteria_status": agg["criteria_status"],
        "errors_count": len(agg["errors"]),
        "criteria_failures_count": len(agg["criteria_failures"]),
        "gates": agg["gates"],
    }, indent=2))
    return 0 if agg["overall"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
