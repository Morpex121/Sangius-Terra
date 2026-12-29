#!/usr/bin/env python3
"""Print compact criterion table from raw/all_results.json."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
d = json.loads((ROOT / "raw" / "all_results.json").read_text(encoding="utf-8"))
for k in sorted(d):
    r = d[k]
    parts = []
    for c in r["criteria"]:
        v = c["value"]
        vs = f"{v:.6g}" if isinstance(v, float) else str(v)
        parts.append(f"{c['id']}={vs}{c['op']}{c['threshold']}:{'ok' if c['ok'] else 'NO'}")
    print(f"{k} {r['status']} | " + " | ".join(parts))
print("F12 rows:")
for row in d["F12"]["data"]["rows"]:
    print({k: row[k] for k in ["N", "E", "full_p50_ms", "full_p95_ms",
                               "tracemalloc_peak_bytes_measured", "buffer_bytes_estimated"]})
print("F04:", {k: d["F04"]["data"][k] for k in ["cube_volume", "tetra_volume", "tetra_small",
                                                "sum_res", "centroid_res", "max_hull_rel", "fail_closed"]})
print("F05:", {k: v for k, v in d["F05"]["data"]["diag"].items() if isinstance(v, (int, float))})
print("F06:", {k: d["F06"]["data"][k] for k in ["G_f_nominal_list", "spread",
                                                "max_deviation_from_Gc", "through_crack_all",
                                                "no_solver_limit", "E3_OPEN_BLOCKER"]})
print("F03:", {k: v for k, v in d["F03"]["data"].items() if k != "trials"})
print("F09:", d["F09"]["data"]["energy"], d["F09"]["data"]["conservation"])
