"""Run E1-E7 experiments and write raw JSON, summary CSV, run metadata/log."""
from __future__ import annotations

import json
import platform
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

import numpy as np  # noqa: E402
import scipy  # noqa: E402

from structural_ref import experiments as X  # noqa: E402
from structural_ref.common import SEED, to_native, write_csv, write_json  # noqa: E402


def main() -> int:
    raw = ROOT / "results" / "raw"
    raw.mkdir(parents=True, exist_ok=True)
    log = []
    t_start = time.time()
    all_res = {}
    for name, fn in (
        ("E1", X.E1_affine_patch), ("E2", X.E2_beam_cantilever), ("E3", X.E3_fracture_gc),
        ("E4", X.E4_impact), ("E5", X.E5_fragments_lifecycle), ("E6", X.E6_connectivity), ("E7", X.E7_cost_scaling),
    ):
        t0 = time.perf_counter()
        res = fn()
        wall = time.perf_counter() - t0
        res["wall_s"] = wall
        res = to_native(res)
        all_res[name] = res
        fname = {
            "E1": "E1_affine.json", "E2": "E2_beam.json", "E3": "E3_fracture_gc.json",
            "E4": "E4_impact.json", "E5": "E5_fragments_lifecycle.json",
            "E6": "E6_connectivity.json", "E7": "E7_cost_scaling.json",
        }[name]
        write_json(raw / fname, res)
        line = f"{name} status={res.get('status')} wall_s={wall:.3f} file=results/raw/{fname}"
        log.append(line)
        print(line, flush=True)
    write_json(ROOT / "results" / "all_results.json", all_res)
    # summary csv
    rows = []
    def add(exp, model, case, status, key, value):
        rows.append({"experiment": exp, "model": model, "case": case, "status": status, "metric": key, "value": value})
    e1 = all_res["E1"]
    for m, v in e1["models"].items():
        add("E1", m, "affine_patch", v["verdict"], "stress_rel_error", v["stress_rel_error"])
        add("E1", m, "affine_patch", v["verdict"], "displacement_rel_error", v["displacement_rel_error"])
    e2 = all_res["E2"]
    for m, v in e2["models"].items():
        add("E2", m, "cantilever", v["verdict"], "finest_rel_error_vs_timoshenko", v["finest_rel_error"])
    e3 = all_res["E3"]
    for s in e3["lattice"]["series"]:
        add("E3", "lattice", f"dx={s['dx_m']}", "FAIL" if not s["through_crack"] else "PASS", "G_f_over_Gc", s["G_f_over_Gc"])
    for s in e3["fem_crack_band"]["series"]:
        add("E3", "fem_crack_band", f"h={s['h_nominal_m']}", "FAIL" if not s["through_crack"] else "PASS", "G_f_over_Gc", s["G_f_over_Gc"])
    e4 = all_res["E4"]
    for key in ("baseline_brittle", "refinement_dt_half", "refinement_dt_quarter", "ductile_quarter", "ductile_eighth", "damped_baseline", "damped_quarter"):
        r = e4[key]
        add("E4", "node_beam", key, e4["status"], "closure_rel", r["closure_rel"])
        add("E4", "node_beam", key, e4["status"], "bonds_broken", r["bonds_broken"])
    e5 = all_res["E5"]
    for k, v in e5["checks"].items():
        add("E5", "fragments_lifecycle", k, "PASS" if v else "FAIL", "ok", v)
    e6 = all_res["E6"]
    add("E6", "connectivity", "correctness", e6["status"], "graph_ok", e6["graph_correctness_ok"])
    add("E6", "connectivity", "correctness", e6["status"], "voxel_ok", e6["voxel_correctness_ok"])
    for b in e6["voxel_typical_bench"]:
        add("E6", "voxel", f"n={b['shape'][0]}", e6["perf_status"], "median_speedup", b["median_speedup"])
    e7 = all_res["E7"]
    for r in e7["node_beam_step_scaling"]:
        add("E7", "node_beam", f"N={r['n_nodes']}", "MEASURED", "step_p50_ms", r["step_p50_ms"])
    add("E7", "node_beam", "scaling", "MEASURED", "loglog_slope", e7["node_beam_step_loglog_slope"])
    write_csv(ROOT / "results" / "summary.csv", rows)
    meta = {
        "experiment": "STRUCTURAL-REFERENCE-RD-1",
        "seed": SEED,
        "python": platform.python_version(),
        "numpy": np.__version__,
        "scipy": scipy.__version__,
        "platform": platform.platform(),
        "processor": platform.processor(),
        "wall_s": time.time() - t_start,
        "statuses": {k: v.get("status") for k, v in all_res.items()},
    }
    write_json(ROOT / "results" / "run_meta.json", to_native(meta))
    (ROOT / "results" / "run_log.txt").write_text("\n".join(log) + "\n", encoding="utf-8", newline="\n")
    print("OVERALL", json.dumps(meta["statuses"]), flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
