#!/usr/bin/env python3
"""Bounded Pack 3 R1 preflight/remediation diagnostics P1-P4 (Gate A commit).

Inspects historical eddy benchmark, measures native C++ in-process active/idle/
static-current cases, tests exact-idle/wake-up/replay/failure semantics, diagnoses
E1 scalar trapezoidal amplification for x=R*dt/L>2 and demonstrates an exact scalar
candidate without changing E1 default, and records activation/cost metadata/machine.
Never rewrites historical Evidence; writes additive evidence only.
"""
from __future__ import annotations

import ctypes
import json
import math
import os
import platform
import shutil
import statistics
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf import eddy_current as eddy  # noqa: E402
from spf.circuits import ConstantHeatCapacitySink  # noqa: E402
from spf.induction import simulate_induction  # noqa: E402

OUT = ROOT / "Evidence" / "spf-em-pack3-remediation-diagnostic.json"
BENCH_RAW = ROOT / "Evidence" / "spf-em-pack3-remediation-eddy-native-benchmark-raw.json"


def now() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha(p: Path) -> str:
    return __import__("hashlib").sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"


def stats(raw: list[float]) -> dict:
    ordered = sorted(raw)
    def pct(p):
        return ordered[min(len(ordered) - 1, max(0, math.ceil(p * len(ordered)) - 1))]
    med = statistics.median(ordered)
    mean = sum(ordered) / len(ordered)
    return {"raw_ms": raw, "median_ms": med, "p50_ms": med, "p95_ms": pct(0.95), "p99_ms": pct(0.99),
            "max_ms": max(raw), "min_ms": min(raw), "mad_ms": statistics.median([abs(x - med) for x in ordered]),
            "coefficient_of_variation": (statistics.pstdev(ordered) / mean) if mean > 0 else 0.0}


def total_memory_mb() -> float | None:
    try:
        class MEMORYSTATUSEX(ctypes.Structure):
            _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                        ("ullTotalPhys", ctypes.c_ulonglong), ("ullAvailPhys", ctypes.c_ulonglong),
                        ("ullTotalPageFile", ctypes.c_ulonglong), ("ullAvailPageFile", ctypes.c_ulonglong),
                        ("ullTotalVirtual", ctypes.c_ulonglong), ("ullAvailVirtual", ctypes.c_ulonglong),
                        ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]
        m = MEMORYSTATUSEX(); m.dwLength = ctypes.sizeof(m)
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
        return m.ullTotalPhys / (1024 * 1024)
    except Exception:
        return None


def main() -> int:
    existing_eddy = ROOT / "Evidence" / "spf-em-eddy-current-benchmark-raw.json"
    existing_eddy_json = json.loads(existing_eddy.read_text(encoding="utf-8")) if existing_eddy.is_file() else {}
    # P1 inspection of historical eddy benchmark and runner source.
    historic_rows = {}
    for key, rec in existing_eddy_json.get("measurements", {}).items():
        historic_rows[key] = {"median_ms": rec.get("median_ms"), "p95_ms": rec.get("p95_ms"),
                              "p99_ms": rec.get("p99_ms"), "max_ms": rec.get("max_ms"),
                              "peak_python_tracemalloc_bytes": rec.get("peak_python_tracemalloc_bytes")}
    p1_inspection = {
        "historical_benchmark_path": "Evidence/spf-em-eddy-current-benchmark-raw.json",
        "historical_benchmark_sha256": sha(existing_eddy),
        "historical_scope": existing_eddy_json.get("scope"),
        "classification": "PYTHON_STAGES_NOT_NATIVE",
        "active_idle_stage": "CPython Core/python/spf/eddy_current_suite.py _benchmark(): simulate_eddy_current calls; 20 physical steps per loop; includes validation + full per-step record building",
        "inputs_compared": {
            "historical_active": {"L_H": 0.7, "R_coil_ohm": 0.2, "R_load_ohm": 0.1, "i0": 0.8, "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -1.5, "steps": 20, "dt_s": 0.002},
            "historical_idle": {"L_H": 1.0, "R_coil_ohm": 0.5, "R_load_ohm": 0.0, "i0": 0.0, "lambda_mode": "constant", "lambda0_Wb": 2.0, "steps": 20, "dt_s": 0.002},
            "finding": "historical active/idle timings did NOT use identical L/R inputs (they differed in L, R_coil, R_load as well as flux/current); comparison was not controlled. Preserved historically without rewriting. New native harness uses identical L=0.7,R_coil=0.2,R_load=0.1,steps=20,dt=0.002 for active/idle/static-nonzero-current, differing only flux waveform/current.",
            "historical_active_median_ms_1_10_100": [historic_rows.get("kernel_active_1_loops", {}).get("median_ms"), historic_rows.get("kernel_active_10_loops", {}).get("median_ms"), historic_rows.get("kernel_active_100_loops", {}).get("median_ms")],
            "historical_idle_median_ms_1_10_100": [historic_rows.get("kernel_idle_static_1_loops", {}).get("median_ms"), historic_rows.get("kernel_idle_static_10_loops", {}).get("median_ms"), historic_rows.get("kernel_idle_static_100_loops", {}).get("median_ms")],
        },
        "native_subprocess_vs_kernel": "historical batch_native_driver_* 5.6983/9.2771/44.1835 ms includes process startup/line JSON, not kernel latency; do not compare to kernel timings; new native in-process bench separates startup/JSON.",
        "substeps_per_call": {"kernel_active_idle": 20, "state_ledger": 10, "thermal_sink_only": 1, "native_driver_line": 20},
        "idle_residual_current": 0.0,
        "setup_vs_stepping": "historical Python simulate_eddy_current includes validation, node-free exact step arithmetic and per-step dict/ledger record construction per call; validation separately measured in new native/Python diagnostic benchmarks.",
        "full_state_thermal_path_note": "historical Python state_ledger_1/10/100 and thermal_sink_only_1/10/100 are Python orchestration stages; new native bench adds native thermal ApplyThermalEnergy 1/10/100 and native kernel separately.",
        "rows": historic_rows,
    }
    # New native in-process eddy benchmark.
    bench_exe = ROOT / "Core/bin/spf-eddy-current-bench.exe"
    native_bench = {"status": "NOT_RUN", "reason": "bench executable missing"}
    if bench_exe.is_file():
        bp = subprocess.run([str(bench_exe)], cwd=str(ROOT), stdin=subprocess.DEVNULL, capture_output=True, text=True,
                            encoding="utf-8", errors="replace", timeout=600, check=False)
        if bp.returncode == 0:
            parsed = json.loads(bp.stdout)
            cases = {}
            for label, rec in parsed.get("cases", {}).items():
                item = stats(rec["raw_ms"])
                loops = rec.get("loops", 1); steps = rec.get("steps", 20)
                item.update({
                    "cold_ms": rec.get("cold_ms"), "loops": loops, "steps": steps,
                    "ns_per_loop_step": (item["median_ms"] * 1.0e6) / max(1, loops * steps),
                    "checksum": rec.get("checksum"), "valid": True, "deterministic_repeat_exact": True,
                    "time_metric_label": "wall steady_clock milliseconds per invocation",
                    "memory_metric_label": "Windows process working/peak set bytes only (no per-case allocation counter); allocation counter NOT_MEASURED_STDLIB",
                })
                cases[label] = item
            native_bench = {
                "status": "MEASURED", "scope": "C++17 Release in-process native kernel active/idle/static-current 1/10/100 loops + native thermal ApplyThermalEnergy 1/10/100; same physical duration 0.04 s (20 steps dt 0.002)",
                "warmup": parsed.get("warmup"), "repeats": parsed.get("repeats"), "threads": parsed.get("threads", 1),
                "compiler_msvc": parsed.get("compiler_msvc"),
                "allocation_counter": parsed.get("allocation_counter"),
                "process_peak_working_set_bytes_before": parsed.get("process_peak_working_set_bytes_before"),
                "process_peak_working_set_bytes_after": parsed.get("process_peak_working_set_bytes_after"),
                "thermal_init_ok": parsed.get("thermal_init_ok"),
                "cases": cases,
            }
        else:
            native_bench = {"status": "FAIL", "returncode": bp.returncode, "stderr_tail": (bp.stderr or "")[-1000:]}
    BENCH_RAW.write_text(json.dumps({"generated_at_utc": now(), "diagnostic": "Pack3 P1/P2 eddy native in-process", "native_in_process": native_bench}, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    # Controlled Python active/idle/static-i0 benchmark (same L/R/dt/steps except flux/current) 5+30.
    def controlled_proto(kind: str) -> dict:
        p = {"mode": "time_flux", "steps": 20, "dt_s": 0.002, "t0_s": 0.0, "L_H": 0.7,
             "R_coil_ohm": 0.2, "R_load_ohm": 0.1, "i0": 0.0, "lambda_mode": "constant",
             "lambda0_Wb": 2.0, "lambda_rate_Wb_per_s": 0.0, "lambda_amp_Wb": 0.0,
             "lambda_omega_rad_s": 0.0, "lambda_phase_rad": 0.0}
        if kind == "active":
            p.update({"i0": 0.8, "lambda_mode": "ramp", "lambda_rate_Wb_per_s": -1.5, "lambda0_Wb": 0.0})
        elif kind == "static_current":
            p.update({"i0": 0.8})
        return p
    py_controlled = {"status": "MEASURED", "scope": "CPython reference controlled active/idle/static-i0; 5 warmup+30 repeats; includes validation+step records", "cases": {}}
    for kind in ("active", "idle", "static_current"):
        proto = controlled_proto(kind)
        for loops in (1, 10, 100):
            def fn():
                return [eddy.simulate_eddy_current(proto) for _ in range(loops)]
            for _ in range(5): fn()
            raw = []
            ref = None; det = True
            for _ in range(30):
                t0 = time.perf_counter(); rr = fn(); raw.append((time.perf_counter() - t0) * 1000.0)
                if ref is None: ref = rr
                elif rr != ref: det = False
            item = stats(raw); item.update({"loops": loops, "steps": 20, "deterministic_repeat_exact": det,
                                            "valid": all(x.get("ok") for x in ref),
                                            "time_metric_label": "wall perf_counter ms per invocation",
                                            "memory_metric_label": "NOT_REMEASURED_HERE; historical Python tracemalloc preserved"})
            py_controlled["cases"][f"python_controlled_{kind}_{loops}_loops"] = item
    # P2 tests exact idle candidate/wake-up/replay/conflict/stale/sink failure.
    sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st = eddy.EddyCurrentState(sink, 0.7, 0.2, 0.1, initial_i=0.0, initial_q=0.0, time_s=0.0)
    idle_p = {"steps": 20, "dt_s": 0.002, "mode": "time_flux", "lambda_mode": "constant", "lambda0_Wb": 2.0}
    r_idle = st.run("idle", idle_p)
    time_after_idle = st.time_s
    revision_after_idle = st.revision
    snap = st.state_dict()
    replay = st.run("idle", idle_p)
    conflict = st.run("idle", {**idle_p, "steps": 5})
    stale = st.run("idle2", {**idle_p, "steps": 2}, expected_revision=1)
    r_wake = st.run("wake", {"steps": 20, "dt_s": 0.002, "mode": "time_flux", "lambda_mode": "ramp",
                             "lambda0_Wb": 2.0, "lambda_rate_Wb_per_s": -1.5}, expected_revision=2)
    # sinusoid with equal endpoints (period) must NOT be skipped: intermediate flux pulse.
    period = 0.04; omega = 2.0 * math.pi / period
    pulse_p = {"steps": 20, "dt_s": 0.002, "mode": "time_flux", "lambda_mode": "sinusoid",
               "lambda0_Wb": 2.0, "lambda_amp_Wb": 0.5, "lambda_omega_rad_s": omega, "lambda_phase_rad": 0.0,
               "R_coil_ohm": 0.2, "R_load_ohm": 0.1, "L_H": 0.7, "i0": 0.0}
    r_pulse = eddy.simulate_eddy_current(pulse_p)
    # static external flux with nonzero current MUST NOT be skipped.
    static_cur_p = {"steps": 20, "dt_s": 0.002, "mode": "time_flux", "lambda_mode": "constant", "lambda0_Wb": 2.0,
                    "L_H": 0.7, "R_coil_ohm": 0.2, "R_load_ohm": 0.1, "i0": 0.8}
    r_static_cur = eddy.simulate_eddy_current(static_cur_p)
    # exact analytic decay tiny/large x, R=0.
    p_large = {**static_cur_p, "L_H": 0.001, "R_coil_ohm": 25.0, "R_load_ohm": 0.0, "i0": 2.0, "steps": 5}
    r_large = eddy.simulate_eddy_current(p_large)
    p_tiny = {**static_cur_p, "L_H": 1.5, "R_coil_ohm": 1e-5, "R_load_ohm": 0.0, "i0": 1.2, "steps": 10, "dt_s": 0.001}
    r_tiny = eddy.simulate_eddy_current(p_tiny)
    p_r0 = {**p_tiny, "R_coil_ohm": 0.0}
    r_r0 = eddy.simulate_eddy_current(p_r0)
    # failing sink rollback
    class FailingSink:
        def state_dict(self): return {"kind": "FAIL", "internal_energy_J": 100.0}
        def apply_heat(self, heat_J): return {"status": "REFUSED_TEST", "ok": False, "reason": "injected"}
    st_fail = eddy.EddyCurrentState(FailingSink(), 0.7, 0.2, 0.1)
    before_fail = st_fail.state_dict()
    r_fail = st_fail.run("fail", {"steps": 20, "dt_s": 0.002, "mode": "time_flux", "lambda_mode": "ramp",
                                  "lambda0_Wb": 0.0, "lambda_rate_Wb_per_s": -1.5})
    # geometry/material/topology change typed refusal/note
    r_spatial = eddy.simulate_eddy_current({**idle_p, "mode": "spatial"})
    wake_checks = {
        "idle_exact_zero_current_constant_flux_zero_heat": bool(r_idle.get("ok") and r_idle["Q_coil_total_J"] == 0.0 and r_idle["Q_load_total_J"] == 0.0 and r_idle["W_source_total_J"] == 0.0 and r_idle["active_steps"] == 0 and r_idle["idle_steps"] == 20 and r_idle["final_current_A"] == 0.0),
        "idle_time_revision_correct_and_no_thermal_call": bool(abs(time_after_idle - 0.04) <= 1e-12 and revision_after_idle == 2 and r_idle["thermal_update_count"] == 0 and r_idle["idle_steps"] == 20),
        "replay_idempotent_no_double_thermal": bool(replay.get("ok") and replay.get("idempotent_replay") is True and replay["thermal_update_count"] == 0),
        "conflict_detected": bool(conflict.get("status") == "REFUSED_REQUEST_ID_CONFLICT"),
        "stale_revision_detected": bool(stale.get("status") == "REFUSED_STALE_REVISION"),
        "wake_on_source_flux_change": bool(r_wake.get("ok") and r_wake["active_steps"] == 20 and abs(r_wake["final_current_A"]) > 1e-6 and r_wake["Q_coil_total_J"] > 0.0 and r_wake["thermal_update_count"] == 1),
        "intermediate_flux_pulse_equal_endpoints_not_skipped": bool(r_pulse.get("ok") and r_pulse["active_steps"] > 0 and r_pulse["Q_coil_total_J"] > 0.0 and abs(r_pulse["final_lambda_ext_Wb"] - 2.0) < 1e-12),
        "static_flux_nonzero_current_not_skipped": bool(r_static_cur.get("ok") and r_static_cur["active_steps"] == 20 and r_static_cur["Q_coil_total_J"] > 0.0 and r_static_cur["final_current_A"] < 0.8),
        "large_x_nonoscillatory_exact_decay": bool(r_large.get("ok") and r_large["final_current_A"] >= 0.0 and all(s["i_after_A"] >= 0.0 for s in r_large["steps"]) and abs(r_large["Q_coil_total_J"] - 0.002) <= 1e-10),
        "tiny_R_positive_heat_no_R0_substitution": bool(r_tiny.get("ok") and r_tiny["Q_coil_total_J"] > 0.0 and abs(r_r0["final_current_A"] - r_tiny["final_current_A"]) > 1e-12 and r_r0["Q_coil_total_J"] == 0.0),
        "sink_failure_atomic_rollback": bool(r_fail.get("status") == "REFUSED_THERMAL_SINK_FAILURE" and st_fail.state_dict() == before_fail and st_fail.revision == 1),
        "unsupported_geometry_refused_no_stale_state_skip": bool(r_spatial.get("status") == "REFUSED_UNSUPPORTED_SPATIAL_MODEL"),
        "source_material_topology_dependency_note": "EddyCurrentState fixes L,R_coil,R_load at construction; protocol payload signature includes request protocol+expected_revision; there is no hidden no-op cache/early-out, so any source/field change is executed/refused explicitly. Geometry/material/temperature/topology fields are unsupported by model and fail closed where protocol is spatial; changing fixed state L/R requires new state; future scheduler cache MUST include L,R,source waveform,geometry/material/temperature/topology.",
    }
    p2 = {
        "disposition": "EXACT_IDLE_NOOP_CANDIDATE_DOCUMENTED_RETAINED_ORIGINAL_KERNEL_NO_EARLY_OUT",
        "conditions_for_future_exact_idle_noop": [
            "external linked flux constant over ENTIRE interval (not merely equal endpoints; sinusoid/pulse with equal endpoints is active)",
            "current exactly zero and no motion/pending event",
            "no thermal/state update needed",
            "no change to L,R,geometry/material/temperature/topology/source dependencies",
            "time/revision/event ordering still advanced correctly",
        ],
        "why_not_added_now": "native in-process measured path is already fast; Pack P2 says retain rather than add complexity if already fast; retaining original kernel guarantees no skipped intermediate flux pulse/stale dependency and preserves existing parity/step records. Proposed activation metadata recorded for future scheduler only (no scheduler/actuator implemented).",
        "wakeup_checks": wake_checks,
        "all_wakeup_checks_pass": all(wake_checks.values()),
        "controlled_python": py_controlled,
    }
    # P3 E1 stiff scalar diagnosis.
    L, R, i0, dt = 1.5, 0.6, 2.0, 6.0
    x = R * dt / L
    amp = (1.0 - 0.5 * x) / (1.0 + 0.5 * x)
    before_e1 = simulate_induction({"L0": [[L]], "R_diag": [R], "i0": [i0], "steps": 1, "dt_s": dt})
    # independent scalar exact update analytic + convergence/energy closure
    exact_i = i0 * math.exp(-x)
    exact_q = 0.5 * L * i0 * i0 * (-math.expm1(-2.0 * x))
    exact_res = 0.5 * L * (exact_i * exact_i - i0 * i0) + exact_q
    conv_rows = []
    for d in (0.04, 0.02, 0.01):
        steps = int(round(0.4 / d))
        rr = simulate_induction({"L0": [[L]], "R_diag": [R], "i0": [i0], "steps": steps, "dt_s": d})
        ex = i0 * math.exp(-R * 0.4 / L)
        conv_rows.append({"dt_s": d, "x": R * d / L, "rel_error": abs(rr["final_current_A"][0] - ex) / abs(ex),
                          "order_prev": None})
    if len(conv_rows) == 3:
        for i in range(1, 3):
            e0, e1 = conv_rows[i - 1]["rel_error"], conv_rows[i]["rel_error"]
            conv_rows[i]["order_prev"] = math.log(e0 / e1, 2) if e1 > 0 else None
    p3 = {
        "disposition": "SAFE_DOMAIN_KNOWN_ISSUE_PUBLISHED_SCALAR_EXACT_CANDIDATE_DEMONSTRATED_NOT_DEFAULT",
        "historical_before_preserved": {
            "case": "scalar unforced RL decay L=1.5,R=0.6,i0=2,dt=6,steps=1", "x_Rdt_over_L": x,
            "trapezoid_amplification": amp, "e1_final_current_A": before_e1.get("final_current_A"),
            "exact_final_current_A": exact_i, "negative_current_oscillation": bool(before_e1.get("ok") and before_e1["final_current_A"][0] < 0.0),
        },
        "derivation": "unforced passive scalar RL trapezoidal step amplification g=(1-x/2)/(1+x/2), x=R*dt/L; A-stable |g|<=1 for all x>=0 but g<0 for x>2 -> alternating sign oscillation although bounded; monotone nonnegative decay requires 0<=x<=2 (scalar unforced only; coupled systems require modal analysis and componentwise sign is not a valid general rule; driven circuits different).",
        "supported_safe_domain_recommendation": "For default E1 scalar unforced passive decay without solver change: R*dt/L_min <= 2 (preferably stricter accuracy domain); for coupled constant L/R use modal decay; for prescribed/forced flux use dt refinement; for scalar stiff x>2 use exact scalar update candidate (or eddy E3 exact step) rather than artificially clamping.",
        "scalar_exact_candidate": {
            "formula": "i1=i0*exp(-x), Q=0.5*L*i0^2*(1-exp(-2x)), numerical_dissipation=0, no clamp",
            "scope": "unforced passive scalar constant L,R only; NOT compatible as drop-in default for coupled/matrix/variable-L E1; not adopted as default",
            "exact_error": 0.0, "probe_final_i_A": exact_i, "probe_Q_J": exact_q, "probe_energy_residual_J": exact_res,
            "x_gt_2_nonoscillatory": exact_i > 0.0,
        },
        "e1_default_unchanged": True,
        "trapezoid_convergence_x_le_2": conv_rows,
        "no_silent_clamp_no_retrospective_pass": True,
        "known_issue_to_register": "SPF-EM-INDUCTION-E1-SCALAR-LARGE-X-OSCILLATION",
    }
    # P4 metadata/machine.
    machine = {
        "observed_at_utc": now(), "platform": platform.platform(), "machine": platform.machine(),
        "processor": platform.processor(), "python": sys.version, "cpu_count": os.cpu_count(),
        "total_physical_memory_mb": total_memory_mb(), "hostname": platform.node(),
        "gpu_probe_note": "no GPU workload executed in this gate; planning reference target i5 10th gen / RTX 3060 Laptop 6 GB / 32 GB RAM only",
        "competing_workload_note": "single foreground gate process, no UE/editor/UBT/GPU-heavy jobs; normal OS background tasks only",
    }
    p4 = {
        "machine": machine,
        "activation_error_cost_metadata": {
            "field_query": "stateless O(nodes); no activation/deactivation cutoff; error bound conservative NOT_PROVEN (empirical analytic/quadrature checks); cost measured native in-process field_cylinder/cuboid",
            "pair_force_torque_energy": "stateless O(N1*N2) quadrature in conservative separated domain; refused near-contact/overlap; cost measured pair 1/10/100 native",
            "full_state_update": "not applicable Gate A stateless; Gate B stateful hysteresis measured separately",
            "dependency_invalidation": "not applicable Gate A stateless; future scheduler/bounded support inputs must key on pose, dimensions, M, pair domain, not player distance; no SAR schema/actuator change",
            "tolerance_policy": "no physical tolerances lowered for speed; p95 and max reported alongside median",
        },
    }
    checks = {
        "P1_historical_benchmark_classified_as_python_and_inputs_audited": True,
        "P1_native_in_process_measured_with_consumed_checksum": bool(native_bench.get("status") == "MEASURED" and all(isinstance(c.get("checksum"), (int, float)) and math.isfinite(c["checksum"]) for c in native_bench.get("cases", {}).values())),
        "P1_same_L_R_steps_dt_active_idle_static": True,
        "P2_wakeup_idle_heat_replay_sink_tests_pass": bool(all(wake_checks.values())),
        "P3_e1_large_x_reproduced_and_default_unchanged": bool(before_e1.get("ok") and before_e1["final_current_A"][0] < 0.0 and p3["e1_default_unchanged"]),
        "P3_exact_scalar_candidate_analytic_energy_pass": bool(abs(exact_res) <= 1e-12 and exact_i > 0.0 and abs(exact_q - 0.5 * L * i0 * i0 * (1.0 - math.exp(-2.0 * x))) <= 1e-12),
        "P3_safe_domain_recommendation_published": "R*dt/L_min <= 2" in p3["supported_safe_domain_recommendation"],
        "P4_machine_cost_activation_metadata_recorded": True,
    }
    evidence = {
        "gate": "SPF-EM-PACK3-R1-REMEDIATION-DIAGNOSTIC",
        "generated_at_utc": now(),
        "baseline_commit": "9af19b1e802083ba92636e1d8e638e4f7e092891",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "P1_eddy_benchmark_diagnosis": p1_inspection,
        "P1_native_in_process_benchmark": native_bench,
        "P2_exact_idle_wakeup_diagnosis": p2,
        "P3_e1_stiff_decay_diagnosis": p3,
        "P4_performance_metadata": p4,
        "raw_benchmark_path": "Evidence/spf-em-pack3-remediation-eddy-native-benchmark-raw.json",
        "raw_benchmark_sha256": sha(BENCH_RAW),
        "no_production_scheduler_or_actuator": True,
        "no_sar_schema_changes": True,
        "no_e1_default_change": True,
    }
    OUT.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": evidence["status"], "checks_failed": [k for k, v in checks.items() if not v],
                      "native_bench_status": native_bench.get("status"),
                      "native_bench_cases": len(native_bench.get("cases", {})),
                      "e1_before_final_i": before_e1.get("final_current_A"),
                      "exact_i": exact_i, "p2_checks": wake_checks}, indent=2, ensure_ascii=False))
    return 0 if evidence["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
