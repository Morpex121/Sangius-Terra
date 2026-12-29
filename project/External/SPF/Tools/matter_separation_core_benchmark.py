#!/usr/bin/env python3
"""Predeclared Python-reference vs native C++ core benchmark for SPF-MATTER-SEPARATION-CORE-PORT-1."""
from __future__ import annotations

import argparse
import copy
import json
import math
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import time
import tracemalloc
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.matter_separation import compute_cut, make_box, make_prism, _clip_side  # noqa: E402

DRIVER = ROOT / "Core" / "bin" / "spf-matter-separation-driver.exe"
RAW_OUT = ROOT / "Evidence" / "matter-separation-core-benchmark-raw.json"
WARMUP = 5
REPEATS = 30
WATER = {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0,
         "specific_internal_energy_J_per_kg": 100.0, "specific_charge_C_per_kg": 0.002}
COPPER = {"material_id": "Copper", "phase": "Solid", "density_kg_m3": 8960.0, "temperature_K": 350.0,
          "specific_internal_energy_J_per_kg": 200.0, "specific_charge_C_per_kg": 0.001}


def snap(body, sid, geom, state, vel=(0.1, 0.0, 0.0), omega=(0.0, 0.0, 0.1)):
    return {"schema_version": "1.0", "body_id": body, "snapshot_id": sid, "origin_m": [0, 0, 0],
            "geometry": geom, "state": state, "linear_velocity_m_s": list(vel),
            "angular_velocity_rad_s": list(omega), "lineage": []}


def build_fixtures():
    fixtures = []
    def add_prism(name, sides):
        g = make_prism(sides, 1.0, 0.0, 1.0)
        op = {"operation_id": name, "plane": {"point_m": [0.0, 0.0, 0.5], "normal": [0.3, 0.4, 0.5]}}
        fixtures.append({"fixture": name, "snapshot": snap("prism", "prism_" + name, g, {"homogeneous": dict(WATER)}),
                         "operation": op, "known_materials": ["Water", "Copper"]})
    add_prism("prism_4_sides", 4)
    add_prism("prism_16_sides", 16)
    add_prism("prism_64_sides", 64)
    # piecewise_regions_16: 16-sided prism partitioned exactly by plane x=0 using reference clipper.
    pg = make_prism(16, 1.0, 0.0, 1.0)
    neg, _ = _clip_side(pg, [0.0, 0.0, 0.5], [1.0, 0.0, 0.0], True)
    pos, _ = _clip_side(pg, [0.0, 0.0, 0.5], [1.0, 0.0, 0.0], False)
    regions = {"regions": [
        {"id": "water_half", "geometry": neg, "state": dict(WATER)},
        {"id": "copper_half", "geometry": pos, "state": dict(COPPER)},
    ]}
    fixtures.append({
        "fixture": "piecewise_regions_16",
        "snapshot": snap("prism_pw", "prism_pw_snap", pg, regions),
        "operation": {"operation_id": "pw_cut", "plane": {"point_m": [0.0, 0.0, 0.5], "normal": [0.2, 0.6, 0.5]}},
        "known_materials": ["Water", "Copper"],
    })
    # sequential_two_cuts_16: prism 16 cut first, then child A cut second (workload times both cuts).
    g16 = make_prism(16, 1.0, 0.0, 1.0)
    fixtures.append({
        "fixture": "sequential_two_cuts_16",
        "snapshot": snap("prism_seq", "prism_seq_snap", g16, {"homogeneous": dict(WATER)}),
        "operation": {"operation_id": "seq1", "plane": {"point_m": [0.0, 0.0, 0.5], "normal": [1.0, 0.0, 0.0]}},
        "second_operation": {"operation_id": "seq2", "plane": {"point_m": [0.0, 0.3, 0.5], "normal": [0.0, 1.0, 0.0]}},
        "known_materials": ["Water", "Copper"],
    })
    return fixtures


def python_workload(fx):
    snap0 = fx["snapshot"]
    op1 = fx["operation"]
    r1 = compute_cut(snap0, op1)
    if not fx.get("second_operation"):
        return r1, None
    child = next(p for p in r1["parts"] if p["side"] == "A")
    child_snap = {
        "schema_version": "1.0", "body_id": child["child_id"], "snapshot_id": "bench_child_snap",
        "origin_m": list(snap0.get("origin_m", [0, 0, 0])), "geometry": child["geometry"],
        "state": copy.deepcopy(snap0["state"]), "linear_velocity_m_s": child["linear_velocity_m_s"],
        "angular_velocity_rad_s": child["angular_velocity_rad_s"], "lineage": child["lineage"],
    }
    r2 = compute_cut(child_snap, fx["second_operation"])
    return r1, r2


def percentile(sorted_vals, p):
    if not sorted_vals:
        return 0.0
    idx = max(0, min(len(sorted_vals) - 1, math.ceil(p * len(sorted_vals)) - 1))
    return sorted_vals[idx]


def env_info():
    cache = ROOT / "Core" / "build" / "CMakeCache.txt"
    compiler = None
    linker = None
    generator = None
    if cache.exists():
        for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith("CMAKE_CXX_COMPILER:"):
                compiler = line.split("=", 1)[1]
            elif line.startswith("CMAKE_LINKER:"):
                linker = line.split("=", 1)[1]
            elif line.startswith("CMAKE_GENERATOR:INTERNAL="):
                generator = line.split("=", 1)[1]
    if not compiler and linker:
        cand = str(Path(linker).with_name("cl.exe"))
        if Path(cand).is_file():
            compiler = cand
    msvc = None
    if compiler:
        m = re.search(r"/MSVC/([0-9.]+)/", compiler.replace("\\", "/"))
        if m:
            msvc = m.group(1)
    cmake_ver = None
    cmake_candidates = [shutil.which("cmake"),
                        "C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
                        "C:/Program Files (x86)/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"]
    for cand in cmake_candidates:
        if not cand or not Path(cand).is_file():
            continue
        try:
            p = subprocess.run([cand, "--version"], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=10)
            if p.returncode == 0:
                cmake_ver = p.stdout.splitlines()[0].strip()
                break
        except Exception:
            pass
    return {
        "python": platform.python_version(),
        "platform": platform.platform(),
        "processor": platform.processor() or os.environ.get("PROCESSOR_IDENTIFIER"),
        "cpu_count": os.cpu_count(),
        "cmake_version": cmake_ver,
        "cmake_generator": generator,
        "compiler_path": compiler,
        "msvc_tools_version_observed": msvc,
        "build_configuration": "Release (Core/build Release; separate Debug build tested by gate)",
        "timer_python": "time.perf_counter_ns (core-only in-process)",
        "timer_cpp": "std::chrono::steady_clock (core-only in-process inside driver bench mode)",
        "warmup_per_fixture": WARMUP,
        "repetitions_per_fixture": REPEATS,
        "ue_runtime_measured": False,
        "UE_SPEEDUP": "NOT_MEASURED",
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(RAW_OUT))
    args = parser.parse_args()
    fixtures = build_fixtures()
    py_results = []
    # Python core-only benchmark.
    for fx in fixtures:
        for _ in range(WARMUP):
            python_workload(fx)
        tracemalloc.start()
        sanity = python_workload(fx)
        _cur, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        raw = []
        correct = True
        for _ in range(REPEATS):
            t0 = time.perf_counter_ns()
            r1, r2 = python_workload(fx)
            t1 = time.perf_counter_ns()
            raw.append((t1 - t0) / 1e6)
            if r1.get("status") != "PARTITION_OK" or (r2 is not None and r2.get("status") != "PARTITION_OK"):
                correct = False
        s = sorted(raw)
        py_results.append({
            "fixture": fx["fixture"], "operation_count": REPEATS, "warmup": WARMUP, "repeats": REPEATS,
            "correct": correct, "raw_core_ms": raw, "median_ms": statistics.median(s),
            "p95_ms": percentile(s, 0.95), "min_ms": s[0], "max_ms": s[-1],
            "peak_python_tracemalloc_bytes_approx": peak,
            "tracemalloc_scope": "one measured workload per fixture (approximate Python allocation sampling)",
        })
    # C++ native core-only benchmark through driver bench mode.
    # B0 remediation: one fresh driver process per fixture so peak_working_set_bytes is a
    # per-fixture process peak, not a cumulative peak across all fixtures in one process.
    cpp_results = []
    for fx in fixtures:
        bench_req = {
            "case_id": "bench", "mode": "bench", "warmup": WARMUP, "repeats": REPEATS,
            "cases": [{k: v for k, v in fx.items() if k in ("fixture", "snapshot", "operation", "second_operation", "known_materials")}],
        }
        proc = subprocess.run([str(DRIVER)], input=(json.dumps(bench_req, separators=(",", ":")) + "\n").encode("utf-8"),
                              capture_output=True, timeout=600)
        if proc.returncode != 0:
            raise RuntimeError(f"driver bench failed for {fx['fixture']}: {proc.stderr.decode('utf-8', 'replace')[:1000]}")
        cpp_out = json.loads(proc.stdout.decode("utf-8").splitlines()[0])
        cpp_results.extend(cpp_out.get("results", []))
    # Full-path JSON I/O + driver startup per single request (separate from core-only; includes process startup/marshaling).
    full_path = []
    for fx in fixtures:
        req = {"case_id": fx["fixture"], "mode": "cut", "snapshot": fx["snapshot"], "operation": fx["operation"],
               "known_materials": fx["known_materials"]}
        line = (json.dumps(req, separators=(",", ":")) + "\n").encode("utf-8")
        times = []
        for _ in range(5):
            t0 = time.perf_counter_ns()
            p = subprocess.run([str(DRIVER)], input=line, capture_output=True, timeout=60)
            t1 = time.perf_counter_ns()
            if p.returncode != 0:
                raise RuntimeError("driver full-path request failed")
            json.loads(p.stdout.decode("utf-8"))
            times.append((t1 - t0) / 1e6)
        s = sorted(times)
        full_path.append({"fixture": fx["fixture"], "median_ms": statistics.median(s), "p95_ms": percentile(s, 0.95),
                          "repeats": len(times), "note": "Includes Python JSON encode + process startup + stdin/stdout + parse; NOT core-only."})
    # Compare fixture correctness and attach paired table.
    paired = []
    for py, cpp, fp in zip(py_results, cpp_results, full_path):
        paired.append({
            "fixture": py["fixture"],
            "python_median_ms": py["median_ms"], "python_p95_ms": py["p95_ms"],
            "cpp_median_ms": cpp["median_ms"], "cpp_p95_ms": cpp["p95_ms"],
            "python_correct": py["correct"], "cpp_correct": bool(cpp.get("correct")),
            "cpp_peak_working_set_bytes": cpp.get("peak_working_set_bytes"),
            "python_peak_tracemalloc_bytes_approx": py["peak_python_tracemalloc_bytes_approx"],
            "ratio_cpp_over_python_median": (cpp["median_ms"] / py["median_ms"]) if py["median_ms"] > 0 else None,
            "full_path_json_io_median_ms": fp["median_ms"],
        })
    report = {
        "gate": "SPF-MATTER-SEPARATION-CORE-PORT-1",
        "status": "MEASURED" if all(p["python_correct"] and p["cpp_correct"] for p in paired) else "FAIL_CORRECTNESS",
        "protocol": {"warmup_per_fixture": WARMUP, "repetitions_per_fixture": REPEATS,
                     "metric": "wall-clock ms per workload; median and p95; raw values recorded",
                     "core_only_python": "in-process Python reference compute_cut",
                     "core_only_cpp": "in-process C++ ComputeCut driver bench mode",
                     "full_path_json_io": "driver subprocess per request incl startup/marshaling, reported separately"},
        "environment": env_info(),
        "fixtures": paired,
        "python_raw": py_results,
        "cpp_raw": cpp_results,
        "full_path_json_io": full_path,
        "notes": [
            "No mandatory speedup threshold; slow-but-correct port would not falsify correctness. UE_SPEEDUP=NOT_MEASURED.",
            "C++ peak working set is process-level GetProcessMemoryInfo value measured in one fresh driver process per fixture (B0 remediation; historical multi-fixture cumulative peak evidence unchanged in git history); not per-operation heap accounting; Python peak is tracemalloc approximate.",
            "Historical ~22/~84/~646 ms Python references were not used as denominator; both implementations were re-measured on this machine.",
        ],
    }
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": report["status"], "out": str(out_path.relative_to(ROOT)).replace("\\", "/"),
                      "fixtures": [{k: f[k] for k in ("fixture", "python_median_ms", "python_p95_ms", "cpp_median_ms", "cpp_p95_ms", "cpp_correct", "python_correct")} for f in paired]},
                     indent=2, ensure_ascii=False))
    return 0 if report["status"] == "MEASURED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
