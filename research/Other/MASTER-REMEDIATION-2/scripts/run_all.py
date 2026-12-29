#!/usr/bin/env python3
"""Run MASTER-REMEDIATION-2 gates A-G (CPU reference) and write canonical
deterministic evidence (raw/deterministic) separated from telemetry timing
(raw/telemetry). Gate H is run separately by scripts/run_gate_h.py after a
commit because it verifies disposable git-archive replay + manifest.
"""
from __future__ import annotations

import hashlib
import json
import os
import platform
import sys
import time
import traceback

import numpy as np

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(PKG, "src"))

from python.common import canon, digest  # noqa: E402
from python.registry import REQUIRED_GATES, SPEC_VERSION, SCHEMA_VERSION  # noqa: E402

TIMING_KEYS = {"elapsed_s", "cpu_s", "wall_s", "wall_s_runner", "_seconds", "seconds",
               "time_s", "timing_s", "ms_p50", "ms_p95", "time_direct_s_median",
               "time_tree_s_median", "wall_time_s"}
CANON_ROOT = os.path.join(PKG, "raw", "deterministic")
TEL_ROOT = os.path.join(PKG, "raw", "telemetry")


def sanitize(obj, stripped):
    if isinstance(obj, dict):
        out = {}
        for k, v in obj.items():
            if k in TIMING_KEYS:
                stripped.append(k)
                continue
            out[str(k)] = sanitize(v, stripped)
        return out
    if isinstance(obj, (list, tuple)):
        return [sanitize(v, stripped) for v in obj]
    if isinstance(obj, np.generic):
        return obj.item()
    if isinstance(obj, np.ndarray):
        return [sanitize(v, stripped) for v in obj.tolist()]
    if isinstance(obj, float) and not np.isfinite(obj):
        return obj  # keep NaN/Inf so writer/aggregator fail closed
    return obj


def run_id_for():
    spec_path = os.path.join(PKG, "SPEC.json")
    return "mr2-" + hashlib.sha256(open(spec_path, "rb").read()).hexdigest()[:16]


def main(argv):
    os.makedirs(CANON_ROOT, exist_ok=True)
    os.makedirs(TEL_ROOT, exist_ok=True)
    run_id = run_id_for()
    gates_arg = None
    for a in argv:
        if a.startswith("--gates="):
            gates_arg = [x.strip().upper() for x in a.split("=", 1)[1].split(",") if x.strip()]
    gate_order = ["A", "B", "C", "D", "E", "F", "G"]
    if gates_arg:
        gate_order = [g for g in gate_order if g in gates_arg]
    mods = {
        "A": ("python.gate_a", "run_gate_a"),
        "B": ("python.gate_b_structural", "run_gate_b"),
        "C": ("python.gate_c_water", "run_gate_c"),
        "D": ("python.gate_d_matter", "run_gate_d"),
        "E": ("python.gate_e_spacetime", "run_gate_e"),
        "F": ("python.gate_f_transactions", "run_gate_f"),
        "G": ("python.gate_g_native", "run_gate_g"),
    }
    results = []
    telemetry = {"schema": "master-remediation-2.telemetry.v1",
                 "provenance": "Python CPU wall-clock timing telemetry only; NOT deterministic evidence; NOT GPU/UE performance",
                 "python": sys.version.split()[0], "numpy": np.__version__,
                 "platform": platform.platform(), "gates": {}, "stripped_timing_keys": {}}
    any_error = False
    for gid in gate_order:
        t0 = time.perf_counter()
        try:
            modname, fnname = mods[gid]
            mod = __import__(modname, fromlist=[fnname])
            fn = getattr(mod, fnname)
            r = fn(run_id)
            stripped = []
            r_clean = sanitize(r, stripped)
            r_clean["schema"] = SCHEMA_VERSION
            r_clean["spec_version"] = SPEC_VERSION
            r_clean["run_id"] = run_id
            text = json.dumps(r_clean, ensure_ascii=False, indent=2, sort_keys=True, allow_nan=False) + "\n"
            with open(os.path.join(CANON_ROOT, f"gate_{gid}.json"), "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
            results.append(r_clean)
            telemetry["stripped_timing_keys"][gid] = sorted(set(stripped))
            status = "PASS" if r_clean.get("physical_verdict") == "PASS" and r_clean.get("execution_status") == "OK" else r_clean.get("physical_verdict")
        except Exception as e:
            any_error = True
            err = f"{type(e).__name__}: {e}"
            r_clean = {
                "schema": SCHEMA_VERSION, "spec_version": SPEC_VERSION, "run_id": run_id,
                "gate_id": gid, "name": REQUIRED_GATES.get(gid, {}).get("name", gid),
                "execution_status": "ERROR", "physical_verdict": "FAIL",
                "checks": [], "mutations": [], "errors": [err],
                "traceback_tail": traceback.format_exc().splitlines()[-8:],
            }
            with open(os.path.join(CANON_ROOT, f"gate_{gid}.json"), "w", encoding="utf-8", newline="\n") as f:
                json.dump(r_clean, f, ensure_ascii=False, indent=2, sort_keys=True, allow_nan=False)
                f.write("\n")
            results.append(r_clean)
            status = "ERROR"
        elapsed = time.perf_counter() - t0
        telemetry["gates"][gid] = {"elapsed_s": round(elapsed, 6)}
        print(f"gate {gid}: {status} ({elapsed:.2f}s)")
    # deterministic run meta
    meta = {
        "schema": "master-remediation-2.run-meta.v1",
        "run_id": run_id,
        "spec_version": SPEC_VERSION,
        "spec_sha256": hashlib.sha256(open(os.path.join(PKG, "SPEC.json"), "rb").read()).hexdigest(),
        "base_commit": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
        "gates_run": gate_order,
        "gate_files": {g: hashlib.sha256(open(os.path.join(CANON_ROOT, f"gate_{g}.json"), "rb").read()).hexdigest()
                       for g in gate_order},
        "gate_status": {g: {"execution_status": next(r["execution_status"] for r in results if r["gate_id"] == g),
                            "physical_verdict": next(r["physical_verdict"] for r in results if r["gate_id"] == g)}
                        for g in gate_order},
        "timing_note": "wall timing is in raw/telemetry (not canonical evidence)",
    }
    with open(os.path.join(CANON_ROOT, "run_meta.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(meta, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    with open(os.path.join(TEL_ROOT, "timings.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(telemetry, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    all_phys_pass = all(c["physical_verdict"] == "PASS" and c["execution_status"] == "OK" for c in results)
    print("RUN_ALL", "PASS" if (all_phys_pass and not any_error) else "BLOCKED_OR_PARTIAL",
          "overall_exit", 0 if (all_phys_pass and not any_error) else 1)
    return 0 if (all_phys_pass and not any_error) else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
