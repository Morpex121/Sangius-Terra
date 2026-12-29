"""Orchestrator for RD-1 CPU experiments: runs suite, mutations, environment, run log."""
from __future__ import annotations

import datetime
import json
import os
import platform
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)
RAW = os.path.join(PKG, "raw")


def main() -> int:
    os.makedirs(RAW, exist_ok=True)
    started = datetime.datetime.now(datetime.timezone.utc)
    t0 = time.perf_counter()
    cmd_suite = [sys.executable, os.path.join(PKG, "tests", "run_all.py"), "--out", os.path.join(RAW, "results.json")]
    cmd_mut = [sys.executable, os.path.join(PKG, "tests", "run_mutations.py"), os.path.join(RAW, "mutations.json")]
    suite = subprocess.run(cmd_suite, capture_output=True, text=True, timeout=600)
    mut = subprocess.run(cmd_mut, capture_output=True, text=True, timeout=1200)
    env = {
        "schema": "physical-crafting-rd1.environment.v1",
        "captured_utc": started.isoformat(),
        "python": sys.version,
        "python_executable": sys.executable,
        "platform": platform.platform(),
        "machine": platform.machine(),
        "processor": platform.processor(),
        "cpu_count": os.cpu_count(),
        "cwd_independent": True,
        "package_root_relative": "Game/docs/PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1",
        "network_used_for": "Gate B metadata/license fetch only (see raw/source_evidence.json)",
    }
    with open(os.path.join(RAW, "environment.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump(env, fh, indent=1, sort_keys=True, ensure_ascii=True)
        fh.write("\n")
    run_id = started.strftime("%Y%m%d-%H%M%S")
    runs = {
        "schema": "physical-crafting-rd1.runs.v1",
        "run_id": run_id,
        "started_utc": started.isoformat(),
        "duration_s": time.perf_counter() - t0,
        "commands": [
            {"id": "suite", "argv": ["python", "tests/run_all.py", "--out", "raw/results.json"],
             "returncode": suite.returncode, "stdout_tail": suite.stdout[-2000:], "stderr_tail": suite.stderr[-1000:]},
            {"id": "mutations", "argv": ["python", "tests/run_mutations.py", "raw/mutations.json"],
             "returncode": mut.returncode, "stdout_tail": mut.stdout[-2000:], "stderr_tail": mut.stderr[-1000:]},
        ],
        "exit_code": 0 if suite.returncode == 0 and mut.returncode == 0 else 1,
        "open_cases": ["E06_MESH_OBJECTIVITY"],
        "failures_retained": [],
        "note": "FAIL and OPEN are preserved in raw/results.json; no masking fallback.",
    }
    with open(os.path.join(RAW, "runs.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump(runs, fh, indent=1, sort_keys=True, ensure_ascii=True)
        fh.write("\n")
    print(json.dumps({"run_id": run_id, "suite_rc": suite.returncode, "mutations_rc": mut.returncode,
                      "exit_code": runs["exit_code"]}))
    return runs["exit_code"]


if __name__ == "__main__":
    raise SystemExit(main())
