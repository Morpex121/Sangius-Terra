#!/usr/bin/env python3
"""Aggregate SIMULATION-OPTIMIZATION-RD-2 raw NDJSON into BENCHMARKS.json/csv."""
import csv
import hashlib
import json
import os
import sys

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EV = os.path.join(BASE, "evidence")

def load_ndjson(name):
    rows = []
    with open(os.path.join(EV, name), encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows

def main():
    raw = load_ndjson("sph-opt-raw.ndjson")
    muts = load_ndjson("sph-mutations-raw.ndjson")
    golden = [r for r in raw if r.get("type") == "golden"]
    meta = [r for r in raw if r.get("type") == "meta"]
    layouts = [r for r in raw if r.get("type") == "layout"]
    dynamic = [r for r in raw if r.get("type") == "dynamic"]

    by_layout = {}
    for r in layouts:
        key = f"{r['layout']}_{r['particles']}"
        by_layout.setdefault(key, {})[r["variant"]] = r
    by_dyn = {}
    for r in dynamic:
        by_dyn.setdefault(r["layout"], {})[r["variant"]] = r

    def ratio(scn, base="baseline", cand="csr_pair_symmetric"):
        b = scn.get(base, {}).get("median_us")
        c = scn.get(cand, {}).get("median_us")
        return round(b / c, 3) if b and c else None

    static_summary = {}
    for key, v in by_layout.items():
        b = v["baseline"]["median_us"]
        static_summary[key] = {
            "baseline_median_us": b,
            "csr_pair_median_us": v["csr_pair_symmetric"]["median_us"],
            "verlet_skin_0.25_median_us": v["verlet_skin_0.25"]["median_us"],
            "speedup_csr_pair": ratio(v),
            "speedup_verlet_skin_0.25": ratio(v, cand="verlet_skin_0.25"),
            "parity_csr_pair": v["csr_pair_symmetric"]["parity"],
            "parity_verlet_skin_0.25": v["verlet_skin_0.25"]["parity"],
            "candidate_checks_baseline": v["baseline"]["candidates"],
            "candidate_checks_csr_pair": v["csr_pair_symmetric"]["candidates"],
            "candidate_checks_verlet_skin_0.25": v["verlet_skin_0.25"]["candidates"],
            "builds_baseline": v["baseline"]["builds"],
            "builds_csr_pair": v["csr_pair_symmetric"]["builds"],
        }
    dynamic_summary = {}
    for scn, v in by_dyn.items():
        frames = v["baseline"]["frames"]
        entry = {"frames": frames, "speedups": {}, "parity_all": all(x["parity"] for x in v.values())}
        for var, r in v.items():
            entry.setdefault("median_us_per_frame", {})[var] = round(r["median_us"] / frames, 3)
            entry.setdefault("rebuilds", {})[var] = r["rebuilds"]
            entry.setdefault("reuses", {})[var] = r["reuses"]
            entry.setdefault("candidates", {})[var] = r["candidates"]
            if var != "baseline":
                entry["speedups"][var] = round(v["baseline"]["median_us"] / r["median_us"], 3)
        dynamic_summary[scn] = entry

    mutated = [m for m in muts if not m.get("is_control")]
    controls = [m for m in muts if m.get("is_control")]
    mutation_summary = {
        "total_mutants": len(mutated),
        "detected": sum(1 for m in mutated if m["detected"]),
        "all_detected": all(m["detected"] for m in mutated),
        "controls_pass": all(m["control_pass"] for m in controls),
        "control_count": len(controls),
    }

    out = {
        "schema": "SIMULATION-OPTIMIZATION-RD-2-BENCHMARKS-1",
        "units": {"time": "us", "memory": "bytes"},
        "meta": meta[0] if meta else {},
        "golden_brute_parity": golden[0] if golden else {},
        "static_layouts": by_layout,
        "static_summary": static_summary,
        "dynamic_scenarios": by_dyn,
        "dynamic_summary": dynamic_summary,
        "mutations": muts,
        "mutation_summary": mutation_summary,
        "raw_files": {
            "bench_ndjson_sha256": hashlib.sha256(open(os.path.join(EV, "sph-opt-raw.ndjson"), "rb").read()).hexdigest(),
            "mutations_ndjson_sha256": hashlib.sha256(open(os.path.join(EV, "sph-mutations-raw.ndjson"), "rb").read()).hexdigest(),
        },
    }
    with open(os.path.join(BASE, "BENCHMARKS.json"), "w", encoding="utf-8") as f:
        json.dump(out, f, indent=2)
        f.write("\n")

    cols = ["type", "scenario", "variant", "particles", "samples", "frames",
            "median_us", "p95_us", "max_us", "min_us", "median_us_per_frame",
            "builds", "candidates", "hits", "rebuilds", "reuses", "drift_rejects",
            "radius_rejects", "pairs", "alloc_calls", "alloc_bytes", "parity", "hash"]
    with open(os.path.join(BASE, "BENCHMARKS.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for r in layouts + dynamic:
            frames = r.get("frames") or 0
            w.writerow({
                "type": r.get("type"),
                "scenario": r.get("layout"),
                "variant": r.get("variant"),
                "particles": r.get("particles"),
                "samples": r.get("samples"),
                "frames": frames or "",
                "median_us": r.get("median_us"),
                "p95_us": r.get("p95_us"),
                "max_us": r.get("max_us"),
                "min_us": r.get("min_us"),
                "median_us_per_frame": round(r["median_us"] / frames, 3) if frames else "",
                "builds": r.get("builds", ""),
                "candidates": r.get("candidates", ""),
                "hits": r.get("hits", ""),
                "rebuilds": r.get("rebuilds", ""),
                "reuses": r.get("reuses", ""),
                "drift_rejects": r.get("drift_rejects", ""),
                "radius_rejects": r.get("radius_rejects", ""),
                "pairs": r.get("pairs", ""),
                "alloc_calls": r.get("alloc_calls"),
                "alloc_bytes": r.get("alloc_bytes"),
                "parity": r.get("parity"),
                "hash": r.get("hash"),
            })

    print(json.dumps({
        "static_parity_all": all(r["parity"] for r in layouts),
        "dynamic_parity_all": all(r["parity"] for r in dynamic),
        "mutation_summary": mutation_summary,
        "selected_speedups": {
            k: {"csr_pair": static_summary[k]["speedup_csr_pair"], "verlet_0.25": static_summary[k]["speedup_verlet_skin_0.25"]}
            for k in ["uniform_512", "uniform_2048", "uniform_4096", "variable_512", "dense_512"]
        },
        "dynamic_speedups": {k: v["speedups"] for k, v in dynamic_summary.items()},
    }, indent=2))

if __name__ == "__main__":
    main()
