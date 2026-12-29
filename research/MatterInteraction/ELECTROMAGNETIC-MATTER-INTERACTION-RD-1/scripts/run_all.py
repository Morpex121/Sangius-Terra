"""Single reproducible runner for ELECTROMAGNETIC-MATTER-INTERACTION-RD-1.

Usage (from any directory):
  python Game/docs/ELECTROMAGNETIC-MATTER-INTERACTION-RD-1/scripts/run_all.py
Writes raw JSON/CSV/log with commands, versions, seed, elapsed, steps, residuals.
No production code is imported; no compiler/editor/GPU is used.
"""
from __future__ import annotations

import sys
sys.dont_write_bytecode = True

import csv
import datetime as dt
import hashlib
import json
import os
import platform
import subprocess
import time
import traceback
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
SCRIPTS = PKG / "scripts"
RAW = PKG / "raw"
sys.path.insert(0, str(SCRIPTS))


def main():
    import numpy as np
    import scipy
    import em_core as em
    import benchmarks as bm

    RAW.mkdir(parents=True, exist_ok=True)
    spec = json.loads((PKG / "SPEC.json").read_text(encoding="utf-8"))
    seed = int(spec["seed"])
    np.random.seed(seed)
    started = dt.datetime.now(dt.timezone.utc).isoformat()
    t_start = time.perf_counter()
    log_lines = []
    def log(line):
        print(line)
        log_lines.append(line)

    env_info = {
        "command": " ".join(sys.argv),
        "python": sys.version.replace("\n", " "),
        "numpy": np.__version__,
        "scipy": scipy.__version__,
        "platform": platform.platform(),
        "processor": platform.processor(),
        "seed": seed,
        "started_utc": started,
        "cwd": os.getcwd(),
    }
    try:
        env_info["git_head"] = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=str(PKG),
                                                       stderr=subprocess.DEVNULL).decode().strip()
    except Exception:
        env_info["git_head"] = "UNKNOWN"
    log(f"RUN {spec['id']} python={env_info['python']} numpy={np.__version__} scipy={scipy.__version__}")
    log(f"seed={seed} git={env_info['git_head']}")

    experiments = []
    summary_rows = []
    for n in range(1, 16):
        eid = f"E{n:02d}"
        fn = getattr(em, f"exp_{eid}")
        t0 = time.perf_counter()
        try:
            res = fn()
            exc = None
        except Exception as ex:
            res = {"id": eid, "checks": [], "metrics": {}, "exception": repr(ex),
                   "traceback": traceback.format_exc()}
            exc = repr(ex)
        elapsed = time.perf_counter() - t0
        checks = res.get("checks", [])
        all_ok = (exc is None) and len(checks) > 0 and all(c.get("ok", False) for c in checks)
        status = "PASS" if all_ok else "FAIL"
        entry = {
            "id": eid, "status": status, "elapsed_s": round(elapsed, 6),
            "exception": exc, "checks": checks, "metrics": res.get("metrics", {}),
        }
        if eid == "E15":
            entry["controls"] = res.get("controls", [])
        experiments.append(entry)
        failed = [c["name"] for c in checks if not c.get("ok", False)]
        log(f"{eid} {status} elapsed={elapsed:.3f}s checks={len(checks)} failed={failed}")
        for c in checks:
            summary_rows.append({
                "experiment": eid, "check": c["name"], "ok": bool(c["ok"]),
                "value": json.dumps(c["value"], default=str)[:200], "note": c.get("note", ""),
            })

    # mutants
    mutants_out = []
    for m in em.MUTANTS:
        fn = getattr(em, f"exp_{m['exp']}")
        t0 = time.perf_counter()
        err = None
        try:
            res = fn({m["flag"]: True})
            failed = [c["name"] for c in res["checks"] if not c["ok"]]
            killed = len(failed) > 0
        except Exception as ex:
            failed = ["EXCEPTION:" + repr(ex)]
            killed = True
            err = repr(ex)
        el = time.perf_counter() - t0
        mutants_out.append({"id": m["id"], "target_experiment": m["exp"], "flag": m["flag"],
                            "description": m["desc"], "killed": killed,
                            "failing_checks": failed, "elapsed_s": round(el, 4), "exception": err})
        log(f"MUTANT {m['id']} -> {m['exp']} flag={m['flag']} killed={killed} failed={failed[:3]}")

    # negative controls (from E15)
    neg = next((e.get("controls", []) for e in experiments if e["id"] == "E15"), [])

    # benchmarks
    t0 = time.perf_counter()
    try:
        bench = bm.run_all_benchmarks()
        bench_err = None
    except Exception as ex:
        bench = []
        bench_err = repr(ex) + "\n" + traceback.format_exc()
    bench_elapsed = time.perf_counter() - t0
    log(f"BENCHMARKS n={len(bench)} elapsed={bench_elapsed:.2f}s err={bench_err}")

    total_elapsed = time.perf_counter() - t_start
    counts = {s: sum(1 for e in experiments if e["status"] == s) for s in ("PASS", "FAIL")}
    killed_n = sum(1 for m in mutants_out if m["killed"])
    neg_ok = sum(1 for c in neg if c.get("ok"))

    write_json(RAW / "experiment_results.json", {
        "id": spec["id"], "environment": env_info, "spec_frozen": spec["frozen_utc"],
        "elapsed_total_s": round(total_elapsed, 4),
        "summary": {"experiments": counts, "checks_total": len(summary_rows),
                    "checks_failed": sum(1 for r in summary_rows if not r["ok"]),
                    "mutants_total": len(mutants_out), "mutants_killed": killed_n,
                    "negative_controls_total": len(neg), "negative_controls_ok": neg_ok},
        "experiments": experiments,
    })
    write_json(RAW / "mutants.json", {"mutants": mutants_out,
                                      "killed": killed_n, "total": len(mutants_out)})
    write_json(RAW / "negative_controls.json", {"controls": neg,
                                                "ok": neg_ok, "total": len(neg)})
    write_json(RAW / "benchmarks.json", {
        "protocol": {"warmup": bm.WARMUP, "repeats": bm.REPEATS, "python_cpu_only": True,
                     "note": "Python timing is NOT C++/GPU timing"},
        "environment": env_info, "elapsed_s": round(bench_elapsed, 4),
        "error": bench_err, "benchmarks": bench})
    with open(RAW / "summary.csv", "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["experiment", "check", "ok", "value", "note"],
                           lineterminator="\n")
        w.writeheader()
        w.writerows(summary_rows)
    log_lines.append(f"TOTAL elapsed={total_elapsed:.2f}s experiments={counts} "
                     f"mutants_killed={killed_n}/{len(mutants_out)} neg_ok={neg_ok}/{len(neg)}")
    (RAW / "log.txt").write_text("\n".join(log_lines) + "\n", encoding="utf-8", newline="\n")
    return 0


def write_json(path: Path, obj):
    text = json.dumps(obj, indent=2, sort_keys=False, default=_json_default, ensure_ascii=False)
    path.write_text(text + "\n", encoding="utf-8", newline="\n")


def _json_default(o):
    import numpy as np
    if isinstance(o, (np.floating,)):
        return float(o)
    if isinstance(o, (np.integer,)):
        return int(o)
    if isinstance(o, (np.bool_,)):
        return bool(o)
    if isinstance(o, np.ndarray):
        return o.tolist()
    return str(o)


if __name__ == "__main__":
    raise SystemExit(main())
