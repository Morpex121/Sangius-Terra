"""One reproducible runner for SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1 CPU experiments.

Usage (from package root):
  python scripts/run_all.py
Writes raw/S01.json ... raw/S15.json, raw/perf.json, raw/summary.json.
Never modifies anything outside raw/.
"""
from __future__ import annotations

import json
import os
import sys
import time
import platform
from pathlib import Path

HERE = Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(HERE))

import numpy as np  # noqa: E402
import spacetime_core as sc  # noqa: E402
import experiments_s01_s05 as e15  # noqa: E402
import experiments_s06_s10 as e610  # noqa: E402
import experiments_s11_s15 as e1115  # noqa: E402
import bench_perf  # noqa: E402


def _jsonable(o):
    if isinstance(o, (np.floating, np.integer)):
        return o.item()
    if isinstance(o, np.ndarray):
        return o.tolist()
    if isinstance(o, (np.bool_,)):
        return bool(o)
    if isinstance(o, dict):
        return {str(k): _jsonable(v) for k, v in o.items()}
    if isinstance(o, (list, tuple)):
        return [_jsonable(v) for v in o]
    return o


def main() -> int:
    with open(PKG / "SPEC.json", "r", encoding="utf-8") as f:
        spec = json.load(f)
    raw_dir = PKG / "raw"
    raw_dir.mkdir(exist_ok=True)
    runs = [
        ("S01", e15.run_s01), ("S02", e15.run_s02), ("S03", e15.run_s03),
        ("S04", e15.run_s04), ("S05", e15.run_s05),
        ("S06", e610.run_s06), ("S07", e610.run_s07), ("S08", e610.run_s08),
        ("S09", e610.run_s09), ("S10", e610.run_s10),
        ("S11", e1115.run_s11), ("S12", e1115.run_s12), ("S13", e1115.run_s13),
        ("S14", e1115.run_s14), ("S15", e1115.run_s15),
    ]
    summary = {"started_unix": time.time(), "python": sys.version.split()[0],
               "numpy": np.__version__, "platform": platform.platform(),
               "command": "python scripts/run_all.py", "results": {}}
    total_t0 = time.perf_counter()
    for name, fn in runs:
        t0 = time.perf_counter()
        try:
            res = fn(spec)
        except Exception as exc:  # record, never hide
            import traceback
            res = {"scenario": name, "pass": False, "error": repr(exc),
                   "traceback": traceback.format_exc()}
        res = _jsonable(res)
        res["wall_s_runner"] = time.perf_counter() - t0
        with open(raw_dir / f"{name}.json", "w", encoding="utf-8", newline="\n") as f:
            json.dump(res, f, indent=2, sort_keys=True, ensure_ascii=False)
            f.write("\n")
        n_crit = len(res.get("criteria", {}))
        n_pass = sum(1 for v in res.get("criteria", {}).values() if v.get("pass"))
        passed = bool(res.get("pass"))
        summary["results"][name] = {
            "pass": passed, "criteria_pass": n_pass, "criteria_total": n_crit,
            "elapsed_s": res.get("elapsed_s"), "error": res.get("error")}
        print(f"{name}: pass={passed} criteria={n_pass}/{n_crit} elapsed={res.get('elapsed_s', 0.0):.3f}s"
              + (f" ERROR={res.get('error')}" if res.get("error") else ""))
    perf = bench_perf.run_perf(seed=20261224, repeats=5)
    with open(raw_dir / "perf.json", "w", encoding="utf-8", newline="\n") as f:
        json.dump(_jsonable(perf), f, indent=2, sort_keys=True, ensure_ascii=False)
        f.write("\n")
    summary["perf_written"] = True
    summary["total_elapsed_s"] = time.perf_counter() - total_t0
    summary["all_pass"] = all(v["pass"] for v in summary["results"].values())
    with open(raw_dir / "summary.json", "w", encoding="utf-8", newline="\n") as f:
        json.dump(_jsonable(summary), f, indent=2, sort_keys=True, ensure_ascii=False)
        f.write("\n")
    print(f"ALL_PASS={summary['all_pass']} total={summary['total_elapsed_s']:.2f}s")
    return 0 if summary["all_pass"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
