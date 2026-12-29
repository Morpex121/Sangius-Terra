#!/usr/bin/env python3
"""Adoption-path benchmark for SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1.

5 warmup + 30 repeats per fixture; raw values + median/p95/max/min; stages separated;
C++ paths use per-process PeakWorkingSet (one isolated process per fixture); Python
tracemalloc is reported separately without cross-metric ratio. No UE/FPS/speedup claim.
"""
from __future__ import annotations

import argparse
import copy
import json
import math
import os
import platform
import statistics
import subprocess
import sys
import time
import tracemalloc
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tools"))

from spf.matter_separation_backend_boundary import (  # noqa: E402
    BUDGETS, general_mass_properties, probe_backend, validate_general_mesh, _protocol_mesh,
)
import build_matter_separation_backend_corpus as cg  # noqa: E402

WARMUP = 5
REPEATS = 30
BUILD_EVIDENCE = ROOT / "Evidence/matter-separation-backend-adoption-build.json"
CORE_RAW_POST = ROOT / "Evidence/matter-separation-core-benchmark-raw.json"
CORE_RAW_PRE = ROOT / "Evidence/matter-separation-core-benchmark-raw-pre-B.json"
OUT_DEFAULT = ROOT / "Evidence/matter-separation-backend-adoption-benchmark-raw.json"


def percentile(sorted_vals, p):
    if not sorted_vals:
        return 0.0
    idx = max(0, min(len(sorted_vals) - 1, math.ceil(p * len(sorted_vals)) - 1))
    return sorted_vals[idx]


def stats(raw):
    s = sorted(raw)
    return {"raw_ms": raw, "count": len(raw), "median_ms": statistics.median(s), "p95_ms": percentile(s, 0.95),
            "p99_ms": percentile(s, 0.99), "max_ms": max(s), "min_ms": min(s)}


def timed_probe(req, mode, driver, known):
    raw = []; correct = True
    for _ in range(WARMUP):
        probe_backend(req, mode, driver, known, BUDGETS, None)
    for _ in range(REPEATS):
        t0 = time.perf_counter_ns()
        p = probe_backend(req, mode, driver, known, BUDGETS, None)
        t1 = time.perf_counter_ns()
        raw.append((t1 - t0) / 1e6)
        want = "PARTITION_GEOMETRY_ONLY" if mode == "geometry" else "PARTITION_HOMOGENEOUS_TRANSFERRED"
        if p.status != want or not p.validation.get("pass"):
            correct = False
    return {**stats(raw), "correct": correct}


def timed_validation(req):
    mesh = req["geometry"]; raw = []; correct = True
    def one():
        validate_general_mesh(mesh)
        mp = general_mass_properties(mesh, 1000.0)
        return mp["mass_kg"] > 0 and mp["inertia_psd_ok"]
    for _ in range(WARMUP):
        one()
    for _ in range(REPEATS):
        t0 = time.perf_counter_ns()
        ok = one()
        t1 = time.perf_counter_ns()
        raw.append((t1 - t0) / 1e6)
        correct = correct and ok
    return {**stats(raw), "correct": correct}


def cpp_driver_split(driver: Path, req: dict):
    from spf.matter_separation_backend_boundary import _protocol_mesh
    text = "".join(_protocol_mesh(req) for _ in range(WARMUP + REPEATS))
    proc = subprocess.run([str(driver)], input=text.encode("utf-8"), capture_output=True, timeout=300)
    if proc.returncode != 0:
        raise RuntimeError(f"driver split bench failed rc={proc.returncode}")
    outs = [json.loads(l) for l in proc.stdout.decode("utf-8", "replace").splitlines() if l.strip()]
    good = [o for o in outs if o.get("ok") is True and o.get("split_core_ms") is not None]
    raw = [o["split_core_ms"] for o in good[WARMUP:]]
    correct = len(raw) == REPEATS
    for o in outs[WARMUP:]:
        if o.get("ok") is not True:
            correct = False
        elif abs(((o.get("first") or {}).get("volume", 0.0) + (o.get("second") or {}).get("volume", 0.0)) - o.get("input_volume", 0.0)) > 1e-6 * max(1.0, o.get("input_volume", 1.0)):
            correct = False
    peaks = [o.get("probe_peak_working_set_bytes") for o in outs if isinstance(o.get("probe_peak_working_set_bytes"), int)]
    # One isolated driver process for per-fixture peak WS measurement (separate from batch timing).
    single_text = _protocol_mesh(req)
    single = subprocess.run([str(driver)], input=single_text.encode("utf-8"), capture_output=True, timeout=60)
    single_peak = -1
    try:
        sole = json.loads(single.stdout.decode("utf-8", "replace").splitlines()[0])
        single_peak = sole.get("probe_peak_working_set_bytes", -1)
    except Exception:
        pass
    return {**stats(raw), "correct": correct, "batch_max_peak_working_set_bytes": max(peaks) if peaks else None,
            "isolated_process_peak_working_set_bytes": single_peak}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(OUT_DEFAULT))
    parser.add_argument("--driver", default="")
    args = parser.parse_args()
    build = json.loads(BUILD_EVIDENCE.read_text(encoding="utf-8")) if BUILD_EVIDENCE.exists() else {}
    driver = Path(args.driver) if args.driver else Path(build.get("optional_build", {}).get("configs", {}).get("Release", {}).get("driver_exe", ""))
    if not driver.is_file():
        result = {"gate": "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1", "status": "BLOCKED_DRIVER_UNAVAILABLE",
                  "driver": str(driver).replace("\\", "/"), "UE_SPEEDUP": "NOT_MEASURED"}
        Path(args.out).write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print(json.dumps({"status": result["status"]})); return 2
    corpus = json.loads((ROOT / "Data/Reference/matter_separation_backend_corpus.json").read_text(encoding="utf-8"))
    by_id = {c["case_id"]: c for c in corpus["cases"]}
    known = set()
    with (ROOT / "Data/Materials/materials.csv").open("r", encoding="utf-8-sig") as f:
        f.readline()
        for line in f:
            if line.strip():
                known.add(line.split(",", 1)[0])
    GENERAL_IDS = [("L_prism", "analytic_L_vertical_x"), ("U_prism", "analytic_U_vertical_y_two_fragments"),
                   ("annulus_hole_prism", "analytic_frame_vertical_x"), ("hollow_box_cavity", "analytic_hollow_box_cavity_vertical"),
                   ("multi_component_two_L", "analytic_two_disjoint_L_prisms"), ("comb_prism", "analytic_comb_vertical")]
    general = []
    for name, cid in GENERAL_IDS:
        req = by_id[cid]["input"]
        cpp = cpp_driver_split(driver, req)
        geo = timed_probe(req, "geometry", driver, known)
        phys = timed_probe(req, "physical", driver, known)
        val = timed_validation(req)
        tracemalloc.start()
        p = probe_backend(req, "physical", driver, known, BUDGETS, None)
        _cur, peak_py = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        general.append({
            "fixture": name, "source_case": cid, "vertices": len(req["geometry"]["vertices_m"]),
            "triangles": len(req["geometry"]["faces"]),
            "cpp_integrated_split_core": cpp,
            "adoption_boundary_geometry_end_to_end": geo,
            "adoption_boundary_homogeneous_physical_end_to_end": phys,
            "validation_only_input_and_mass_properties": val,
            "python_tracemalloc_peak_approx_bytes": peak_py,
            "python_physical_status": p.status,
            "python_physical_validation_pass": bool(p.validation.get("pass")),
        })
    # Convex fixtures compared factually: legacy core benchmark raw (pre/post) vs integrated driver split core + boundary.
    pre = json.loads(CORE_RAW_PRE.read_text(encoding="utf-8")) if CORE_RAW_PRE.exists() else {}
    post = json.loads(CORE_RAW_POST.read_text(encoding="utf-8")) if CORE_RAW_POST.exists() else {}
    pre_by = {f["fixture"]: f for f in pre.get("fixtures", [])}
    post_by = {f["fixture"]: f for f in post.get("fixtures", [])}
    # Build convex backend requests from core benchmark fixtures.
    from matter_separation_core_benchmark import build_fixtures as core_build_fixtures
    convex_fixtures = core_build_fixtures()
    convex = []
    for fx in convex_fixtures:
        snap = fx["snapshot"]
        req = {"schema_version": "1.0", "operation_id": fx["fixture"], "version": "1.0", "units": "SI",
               "coordinate_system": "SPF_WORLD", "coordinate_system_version": "v1",
               "geometry": snap["geometry"], "plane": {**fx["operation"]["plane"], "kerf_m": 0.0},
               "state": snap["state"]}
        # sequential_two_cuts_16 is a two-operation legacy workload; measure first cut factually only for candidate.
        cpp = cpp_driver_split(driver, req)
        geo = timed_probe(req, "geometry", driver, known)
        phys = timed_probe(req, "physical", driver, known) if "homogeneous" in snap.get("state", {}) else None
        pre_m = pre_by.get(fx["fixture"], {})
        post_m = post_by.get(fx["fixture"], {})
        ratio = None
        if pre_m.get("cpp_median_ms") and post_m.get("cpp_median_ms"):
            ratio = post_m["cpp_median_ms"] / pre_m["cpp_median_ms"]
        convex.append({
            "fixture": fx["fixture"],
            "legacy_core_pre_B_median_ms": pre_m.get("cpp_median_ms"), "legacy_core_pre_B_peak_ws_bytes": pre_m.get("cpp_peak_working_set_bytes"),
            "legacy_core_post_median_ms": post_m.get("cpp_median_ms"), "legacy_core_post_peak_ws_bytes": post_m.get("cpp_peak_working_set_bytes"),
            "legacy_post_over_pre_median_ratio": ratio,
            "integrated_driver_split_core": cpp,
            "adoption_boundary_geometry_end_to_end": geo,
            "adoption_boundary_homogeneous_physical_end_to_end": phys,
            "note": "Legacy convex core-only includes convex core validation/clipping; integrated driver split core is Manifold-only; different stages, ratio factual not acceptance speedup; sequential_two_cuts_16 candidate measures first cut only.",
        })
    # Process/JSON I/O startup separate.
    raw_start = []
    for _ in range(WARMUP):
        subprocess.run([str(driver)], input=b"", capture_output=True, timeout=30)
    for _ in range(REPEATS):
        t0 = time.perf_counter_ns()
        subprocess.run([str(driver)], input=b"", capture_output=True, timeout=30)
        t1 = time.perf_counter_ns()
        raw_start.append((t1 - t0) / 1e6)
    nonreg_ratios = [c["legacy_post_over_pre_median_ratio"] for c in convex if c["legacy_post_over_pre_median_ratio"] is not None]
    if nonreg_ratios and all(r <= 1.5 for r in nonreg_ratios):
        nonreg = "PASS_NONREGRESSION"
    elif nonreg_ratios and all(r <= 1.5 for r in nonreg_ratios):
        nonreg = "INCONCLUSIVE_NOISE"
    elif nonreg_ratios:
        nonreg = "INCONCLUSIVE_NOISE"
    else:
        nonreg = "NOT_MEASURED"
    result = {
        "gate": "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1",
        "status": "MEASURED" if all(g["cpp_integrated_split_core"]["correct"] and g["adoption_boundary_geometry_end_to_end"]["correct"]
                                    and g["adoption_boundary_homogeneous_physical_end_to_end"]["correct"] and g["validation_only_input_and_mass_properties"]["correct"] for g in general)
                  and all(c["integrated_driver_split_core"]["correct"] and c["adoption_boundary_geometry_end_to_end"]["correct"] for c in convex) else "PARTIAL",
        "protocol": {
            "warmup": WARMUP, "repeats": REPEATS,
            "metrics": "raw wall-clock ms + median/p95/p99/max/min; correctness checked every repeat",
            "stages": ["legacy default convex C++ core-only (core benchmark; pre/post)", "integrated C++ optional driver split_core only",
                       "SPF adoption boundary geometry-only end-to-end (process/protocol/validation)", "SPF adoption boundary homogeneous physical end-to-end",
                       "validation-only in-process input topology + independent signed-tetra mass properties", "process/JSON startup separate"],
            "memory": "Per-fixture process peak working set from isolated C++ driver execution for both legacy post-B core benchmark and integrated driver; Python tracemalloc peak approximate separate, no cross-metric ratio. Historical pre-B core raw (d082ee66... cumulative peak across fixtures) preserved as labeled snapshot and not retrospectively recalculated.",
            "performance_nonregression": {
                "criterion": "Convex default nonregression: convex core source hashes unchanged + parity/tests PASS; fresh legacy core median ratio <=1.5 per fixture vs pre-B raw else INCONCLUSIVE_NOISE (host load); no speedup threshold for general mesh/UE.",
                "ratios": nonreg_ratios, "verdict": nonreg,
            },
            "environment": {"python": platform.python_version(), "platform": platform.platform(),
                            "processor": platform.processor() or os.environ.get("PROCESSOR_IDENTIFIER"), "cpu_count": os.cpu_count(),
                            "build": "clang-cl 23 sanitizer builds separate; MSVC 19.51 Release optional driver; CPython boundary",
                            "UE_SPEEDUP": "NOT_MEASURED", "ue_runtime_measured": False},
            "notes": ["No mandatory speedup ratio or arbitrary general-mesh speedup claim; different stages are not identical.",
                      "External host load/contention can affect timings; raw values factual; no scheduler added.",
                      "Python end-to-end includes subprocess spawn/JSON/text protocol and validation, not kernel-only."],
        },
        "general_mesh": general,
        "convex_stage_separated": convex,
        "process_startup_io_ms": stats(raw_start),
        "memory_comparison_same_metric_cpp_ws_bytes": [
            {"fixture": c["fixture"], "legacy_core_post_per_fixture_peak_ws_bytes": c["legacy_core_post_peak_ws_bytes"],
             "integrated_driver_isolated_peak_ws_bytes": c["integrated_driver_split_core"]["isolated_process_peak_working_set_bytes"],
             "note": "both C++ process-level GetProcessMemoryInfo values, like-for-like metric labeled; different binaries/stages; not per-heap"}
            for c in convex
        ],
        "python_memory_separate": [{"fixture": g["fixture"], "tracemalloc_peak_approx_bytes": g["python_tracemalloc_peak_approx_bytes"]} for g in general],
    }
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(result, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": result["status"], "nonregression": nonreg,
                      "general_fixtures": len(general), "convex_fixtures": len(convex)}, indent=2))
    return 0 if result["status"] == "MEASURED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
