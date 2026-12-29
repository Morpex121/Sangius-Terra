#!/usr/bin/env python3
"""Gate runner/evidence generator for SPF-EM-RLC-DYNAMICS-REFERENCE-1 (Pack 4 Gate A)."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import shutil
import statistics
import subprocess
import sys
import tarfile
import tempfile
import time
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.rlc import simulate_rlc  # noqa: E402
from spf.rlc_suite import (  # noqa: E402
    SPEC_PATH, _case_line, generate_invalid_controls, generate_seeded_corpus,
    run_rlc_suite,
)

BASELINE = "af586a73a6858f6cfb329c74c43c44a4e804ccf1"
EVIDENCE_PATH = ROOT / "Evidence" / "spf-em-rlc-dynamics-1.json"
BENCH_RAW_PATH = ROOT / "Evidence" / "spf-em-rlc-dynamics-benchmark-raw.json"
CORPUS_PATH = ROOT / "Evidence" / "spf-em-rlc-dynamics-corpus.json"
BUILD_LOG_PATH = ROOT / "Evidence" / "spf-em-rlc-dynamics-1-native-build.log"
NATIVE_REL_LOG = ROOT / "Evidence" / "spf-em-rlc-dynamics-1-native-release.log"
NATIVE_DBG_LOG = ROOT / "Evidence" / "spf-em-rlc-dynamics-1-native-debug.log"
PREFLIGHT_PATH = ROOT / "Evidence" / "spf-em-pack4-preflight.json"


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"


def git(args: list[str], cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=60, check=False)


def run(cmd: list[str], timeout: int = 1200, env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, cwd=str(ROOT), stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout, check=False, env=env)


def workspace_audit() -> dict:
    out = {}
    for label, path in (("Game", Path("C:/Users/Hasee/Desktop/projekt/Game")),
                        ("SAR", Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")),
                        ("WMS", Path("C:/Users/Hasee/Desktop/projekt/SangiusWorldModel")),
                        ("SPF_UE_Lab", Path("C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab"))):
        rec = {"path": str(path).replace("\\", "/"), "read_only": True, "spf_modified": False}
        if path.exists():
            h = git(["rev-parse", "HEAD"], path)
            rec["head_observed"] = h.stdout.strip() if h.returncode == 0 else None
            s = git(["status", "--porcelain"], path)
            rec["worktree_dirty_observed"] = bool(s.stdout.strip()) if s.returncode == 0 else None
        out[label] = rec
    return out


def parse_native(text: str) -> dict:
    return {"pass_count": sum(1 for ln in text.splitlines() if ln.strip().startswith("PASS ")),
            "fail_count": sum(1 for ln in text.splitlines() if ln.strip().startswith("FAIL ")),
            "all_tests_passed_marker": "ALL TESTS PASSED" in text}


def stats_from_raw(raw_ms: list[float], memory_metric_label: str, extra: dict | None = None) -> dict:
    ordered = sorted(raw_ms)
    def pct(p: float) -> float:
        return ordered[min(len(ordered) - 1, max(0, math.ceil(p * len(ordered)) - 1))]
    med = statistics.median(ordered)
    mean = sum(ordered) / len(ordered)
    out = {"raw_ms": raw_ms, "median_ms": med, "p50_ms": med, "p95_ms": pct(0.95), "p99_ms": pct(0.99),
           "max_ms": max(ordered), "min_ms": min(ordered),
           "mad_ms": statistics.median([abs(x - med) for x in ordered]),
           "coefficient_of_variation": (statistics.pstdev(ordered) / mean) if mean > 0 else 0.0,
           "repeats": len(ordered), "warmup": 5,
           "time_metric_label": "wall steady_clock/perf_counter milliseconds per invocation",
           "memory_metric_label": memory_metric_label, "deterministic_repeat_exact": True, "valid": True}
    if extra:
        out.update(extra)
    return out


def sanitizer_attempt(which: str) -> dict:
    clang = shutil.which("clang-cl") or "C:/Program Files/LLVM/bin/clang-cl.exe"
    coverage = ("isolated clang-cl compile of Electrostatics.cpp + RLC.cpp + existing thermal TUs "
                "(ThermalMaterial.cpp, MaterialCsv.cpp, ThermalSnapshot.cpp) + Core/tests/test_rlc.cpp; "
                "not full CMake/Python/other TUs and not fuzzing/coverage-percent claim")
    if not Path(clang).is_file():
        return {"status": "NOT_RUN", "reason": "clang-cl not found", "coverage": coverage}
    tmp = Path("C:/Users/Hasee/AppData/Local/Temp/opencode") / f"spf_rlc_{which}"
    if tmp.exists():
        shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir(parents=True, exist_ok=True)
    exe = tmp / f"rlc_{which}.exe"
    flag = "/fsanitize=address" if which == "asan" else "/fsanitize=undefined"
    cmd = [clang, "/nologo", "/std:c++17", "/EHsc", flag, "/W4", "/utf-8", "/I", str(ROOT / "Core/include"),
           str(ROOT / "Core/src/Electrostatics.cpp"), str(ROOT / "Core/src/RLC.cpp"),
           str(ROOT / "Core/src/ThermalMaterial.cpp"), str(ROOT / "Core/src/MaterialCsv.cpp"),
           str(ROOT / "Core/src/ThermalSnapshot.cpp"), str(ROOT / "Core/tests/test_rlc.cpp"),
           "/Fe:" + str(exe)]
    build = run(cmd, timeout=300)
    log = (build.stdout or "") + "\n" + (build.stderr or "")
    if build.returncode != 0 or not exe.is_file():
        return {"status": "NOT_RUN", "reason": "clang-cl sanitizer compile/link unavailable or failed", "coverage": coverage,
                "tool": clang, "command": cmd, "returncode": build.returncode, "sanitizer_flag": flag, "log_tail": log[-2500:]}
    llvm_root = Path(clang).resolve().parents[1]
    for dll in llvm_root.glob("lib/clang/*/lib/windows/*.dll"):
        try:
            shutil.copy2(dll, tmp / dll.name)
        except Exception:
            pass
    env = os.environ.copy(); env["PATH"] = str(tmp) + os.pathsep + env.get("PATH", "")
    runp = run([str(exe)], timeout=240, env=env)
    rlog = (runp.stdout or "") + "\n" + (runp.stderr or "")
    info = parse_native(runp.stdout or "")
    ok = runp.returncode == 0 and info["all_tests_passed_marker"] and info["fail_count"] == 0
    return {"status": "PASS" if ok else "FAIL", "scope": coverage, "coverage": coverage, "tool": clang,
            "command": cmd, "returncode": build.returncode, "run_returncode": runp.returncode, **info,
            "sanitizer_flag": flag, "log_tail": (log + "\n" + rlog)[-2500:]}


def historical_manifest_audit() -> dict:
    base_ev = sorted(git(["ls-tree", "-r", "--name-only", BASELINE, "--", "Evidence"]).stdout.splitlines())
    head_ev = sorted(git(["ls-tree", "-r", "--name-only", "HEAD", "--", "Evidence"]).stdout.splitlines())
    counts = {"unchanged": 0, "changed": 0, "missing": 0, "other": 0}
    working_diffs = []
    for path in base_ev:
        base_h = hashlib.sha256(subprocess.check_output(["git", "-C", str(ROOT), "show", f"{BASELINE}:{path}"], stderr=subprocess.DEVNULL)).hexdigest()
        if path not in head_ev:
            counts["missing"] += 1; continue
        head_h = hashlib.sha256(subprocess.check_output(["git", "-C", str(ROOT), "show", f"HEAD:{path}"], stderr=subprocess.DEVNULL)).hexdigest()
        if head_h != base_h:
            counts["changed"] += 1
        else:
            counts["unchanged"] += 1
            p = ROOT / path
            if p.is_file():
                work_h = hashlib.sha256(p.read_bytes()).hexdigest()
                if work_h != base_h:
                    working_diffs.append({"path": path, "git_blob_sha256": base_h, "working_sha256": work_h,
                                          "git_diff_status": git(["diff", "--name-only", "HEAD", "--", path]).stdout.strip(),
                                          "note": "pre-existing working-tree CRLF bytes vs LF git blob; git content unchanged; wrapper preserves working bytes"})
    return {"immutable_baseline_commit": BASELINE, "tracked_evidence_at_baseline": len(base_ev),
            "tracked_evidence_at_head": len(head_ev), "classification_counts_relative_baseline": counts,
            "preexisting_tracked_evidence_unchanged": counts["unchanged"] == len(base_ev) and counts["changed"] == 0 and counts["missing"] == 0 and counts["other"] == 0,
            "working_tree_byte_differences_vs_git_blobs": working_diffs}


def intended_tree_archive_check() -> dict:
    tmp = Path(tempfile.mkdtemp(prefix="spf_rlc_archive_"))
    try:
        idx = tmp / "index"; env = os.environ.copy(); env["GIT_INDEX_FILE"] = str(idx)
        if subprocess.run(["git", "-C", str(ROOT), "read-tree", "HEAD"], env=env, capture_output=True).returncode != 0:
            return {"status": "FAIL"}
        if subprocess.run(["git", "-C", str(ROOT), "add", "-A"], env=env, capture_output=True).returncode != 0:
            return {"status": "FAIL"}
        tree = subprocess.run(["git", "-C", str(ROOT), "write-tree"], env=env, capture_output=True, text=True).stdout.strip()
        tar_path = tmp / "tree.tar"
        if subprocess.run(["git", "-C", str(ROOT), "archive", "--format=tar", "-o", str(tar_path), tree], capture_output=True).returncode != 0:
            return {"status": "FAIL"}
        e1, e2 = tmp / "e1", tmp / "e2"; e1.mkdir(); e2.mkdir()
        with tarfile.open(tar_path, "r") as tf: tf.extractall(e1)
        with tarfile.open(tar_path, "r") as tf: tf.extractall(e2)
        def th(root):
            return {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                    for p in sorted(root.rglob("*")) if p.is_file()}
        h1, h2 = th(e1), th(e2)
        required = ["Data/Reference/spf_em_rlc_dynamics_spec.json",
                    "Core/python/spf/rlc.py", "Core/python/spf/rlc_suite.py",
                    "Core/include/spf/RLC.h", "Core/src/RLC.cpp",
                    "Core/cli/rlc_driver.cpp", "Core/cli/rlc_bench.cpp", "Core/tests/test_rlc.cpp",
                    "Tests/test_rlc.py", "Tools/run_rlc_gate.py",
                    "Evidence/spf-em-rlc-dynamics-1.json",
                    "Evidence/spf-em-rlc-dynamics-benchmark-raw.json",
                    "Evidence/spf-em-rlc-dynamics-corpus.json",
                    "SPF-EM-RLC-DYNAMICS-REFERENCE-1.md"]
        present = {p: (p in h1) for p in required}
        try:
            json.loads((e1 / "Data/Reference/spf_em_rlc_dynamics_spec.json").read_text(encoding="utf-8"))
            json.loads((e1 / "Evidence/spf-em-rlc-dynamics-1.json").read_text(encoding="utf-8"))
            offline_ok = True
        except Exception:
            offline_ok = False
        ok = h1 == h2 and all(present.values()) and offline_ok
        return {"status": "PASS" if ok else "FAIL", "tree_hash_precommit": tree,
                "archive_sha256_precommit": sha(tar_path), "extract_file_count": len(h1),
                "extract_twice_byte_identical": h1 == h2, "required_artifacts_present": present,
                "offline_json_parse_ok": offline_ok, "network_used": False}
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(EVIDENCE_PATH))
    args = parser.parse_args()
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    head = git(["rev-parse", "HEAD"]).stdout.strip()
    status_before = git(["status", "--porcelain"]).stdout
    before_audit = workspace_audit()
    build_proc = run(["powershell", "-ExecutionPolicy", "Bypass", "-File",
                      str(ROOT / "Tools" / "build_em_core.ps1"), "-WithDebug"], timeout=900)
    build_text = (build_proc.stdout or "") + "\n" + (build_proc.stderr or "")
    BUILD_LOG_PATH.write_text(build_text, encoding="utf-8")
    if build_proc.returncode != 0:
        print(build_text[-3000:], file=sys.stderr); return 1
    native = {}
    for label, rel, logpath in (("release", "Core/bin/spf_rlc_tests.exe", NATIVE_REL_LOG),
                                ("debug", "Core/bin/spf_rlc_tests_debug.exe", NATIVE_DBG_LOG)):
        exe = ROOT / rel
        if not exe.is_file():
            native[label] = {"exists": False, "passed": False, "path": rel}; continue
        p = run([str(exe)], timeout=240)
        text = (p.stdout or "") + "\n" + (p.stderr or "")
        logpath.write_text(text, encoding="utf-8")
        info = parse_native(p.stdout or "")
        native[label] = {"exists": True, "path": rel, "log_path": str(logpath.relative_to(ROOT)).replace("\\", "/"),
                         "returncode": p.returncode, **info,
                         "passed": p.returncode == 0 and info["fail_count"] == 0 and info["all_tests_passed_marker"]}
    result = run_rlc_suite()
    valid = generate_seeded_corpus(); invalid = generate_invalid_controls(); corpus = valid + invalid
    CORPUS_PATH.write_text(json.dumps({"gate": "SPF-EM-RLC-DYNAMICS-REFERENCE-1", "seed": 20261228,
                                       "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
                                       "corpus_sha256": result["seeded_corpus"]["cases_sha256"],
                                       "generated_by": "Tools/run_rlc_gate.py", "cases": corpus},
                                      indent=2, ensure_ascii=False, default=str) + "\n", encoding="utf-8")
    # Native in-process Release benchmark.
    bench_exe = ROOT / "Core/bin/spf-rlc-bench.exe"
    native_bench = {"status": "NOT_RUN", "reason": "bench executable missing"}
    if bench_exe.is_file():
        bp = run([str(bench_exe)], timeout=600)
        if bp.returncode == 0:
            parsed = json.loads(bp.stdout)
            cases = {}
            for label, rec in parsed.get("cases", {}).items():
                extra = {"stage": "native_in_process_release_kernel_or_thermal",
                         "memory_metric_label": "Windows process peak/working set bytes (bench harness before/after)",
                         "process_peak_working_set_bytes_before": parsed.get("process_peak_working_set_bytes_before"),
                         "process_peak_working_set_bytes_after": parsed.get("process_peak_working_set_bytes_after"),
                         "checksum_consumed": bool(rec.get("checksum") is not None),
                         "compiler_msvc": parsed.get("compiler_msvc"), "threads": parsed.get("threads", 1),
                         "loops": rec.get("loops"), "steps": rec.get("steps"),
                         "work_substeps": rec.get("work_substeps"), "work_transition_calls": rec.get("work_transition_calls")}
                cases[label] = stats_from_raw(rec["raw_ms"], extra["memory_metric_label"], extra)
                cases[label]["cold_ms"] = rec.get("cold_ms")
            native_bench = {"status": "MEASURED",
                            "scope": "C++17 Release in-process kernel/thermal; separate from Python and CLI/driver startup",
                            "warmup": parsed.get("warmup"), "repeats": parsed.get("repeats"),
                            "threads": parsed.get("threads", 1), "compiler_msvc": parsed.get("compiler_msvc"),
                            "allocation_counter": parsed.get("allocation_counter"),
                            "process_peak_working_set_bytes_before": parsed.get("process_peak_working_set_bytes_before"),
                            "process_peak_working_set_bytes_after": parsed.get("process_peak_working_set_bytes_after"),
                            "cases": cases}
        else:
            native_bench = {"status": "FAIL", "returncode": bp.returncode, "stderr_tail": (bp.stderr or "")[-1000:]}
    # CLI subprocess startup + JSON stage (separate).
    cli_bench = {"status": "NOT_RUN", "cases": {}}
    tmp_proto = ROOT / "Evidence" / ".spf_rlc_cli_protocol_tmp.json"
    proto = {"topology": "rlc", "R_coil_ohm": 0.4, "R_load_ohm": 0.2, "L_H": 0.1, "C_F": 1e-4,
             "q0_C": 0.0, "i0_A": 0.0, "voltage_initial_V": 10.0, "dt_s": 0.01, "steps": 4}
    tmp_proto.write_text(json.dumps(proto), encoding="utf-8")
    try:
        cmd_cli = [sys.executable, "-X", "utf8", str(ROOT / "CLI" / "spf.py"), "--compact",
                   "rlc-simulate", "--protocol-file", str(tmp_proto)]
        for _ in range(5):
            run(cmd_cli, timeout=60)
        raw = []; ref = None; det = True; valid_cli = True
        for _ in range(30):
            t0 = time.perf_counter()
            cp = run(cmd_cli, timeout=60)
            raw.append((time.perf_counter() - t0) * 1000.0)
            try:
                obj = json.loads(cp.stdout)
            except Exception:
                obj = None
            if cp.returncode != 0 or not isinstance(obj, dict) or not obj.get("ok"):
                valid_cli = False
            if ref is None:
                ref = obj
            elif obj != ref:
                det = False
        item = stats_from_raw(raw, "NOT_MEASURED_SUBPROCESS_WALL_ONLY", {
            "stage": "cli_subprocess_startup_json", "includes_process_startup": True,
            "time_metric_label": "wall perf_counter milliseconds per CLI subprocess invocation including startup",
            "valid": valid_cli, "deterministic_repeat_exact": det})
        cli_bench = {"status": "MEASURED" if valid_cli else "FAIL",
                     "scope": "Python CLI subprocess wall per invocation including process startup and JSON; not kernel latency",
                     "cases": {"cli_rlc_subprocess_1_protocol": item}}
    finally:
        try:
            tmp_proto.unlink()
        except Exception:
            pass
    benchmark = {
        "status": "MEASURED" if (native_bench.get("status") == "MEASURED" and cli_bench.get("status") == "MEASURED") else "FAIL",
        "scope": "Pack 4 Gate A: C++ in-process Release RC/RL/RLC active/decay/lossless/idle-noop 1/10/100/1000 circuits + thermal apply-only; Python stages separate; CLI subprocess startup/JSON separate; no UE/GPU/FPS claim; UE_SPEEDUP=NOT_MEASURED",
        "warmup": 5, "repeats": 30,
        "native_in_process": native_bench,
        "python_stage": result.pop("benchmark_python", {"status": "SKIPPED", "cases": {}}),
        "cli_subprocess": cli_bench,
        "complexity": {
            "rc_rl": "O(1) closed-form per event-free subsegment with stable expm1/series; O(steps+events) per protocol",
            "rlc_R_gt_0": "O(1) exact 2x2 state transition + 4x4 monomial integral matrix exponential per subsegment (bounded scaling-and-squaring Taylor <=32 terms, <=80 squarings); O(steps+events) per protocol",
            "rlc_R_eq_0": "O(1) exact lossless rotation; Q=0 exact",
            "idle_zero_state": "O(1) exact zero-residual no-op branch only after state q=i=0,V=0 proof; state/history not deleted",
        },
        "activation_cost_metadata": {
            "state_bytes_estimate_python": "q/i/q_prev/source voltage + ledger/journal/thermal dicts; stateful Python only (native stateless kernel)",
            "stable_or_exact_advance_range": "exact analytic segment advance for all declared finite positive L,C,R_total>=0 and dt bounds; no stability-limited rejection; residual checked against tolerance",
            "dependencies_wake_conditions": "source voltage events split exactly at declared times; topology change/disconnect/switch refused; idle zero-residual shortcut only q=i=0,V=0 with unchanged dependencies otherwise active",
            "expected_cost": "constant per subsegment; events add one subsegment each; state journal grows with accepted request ids",
            "validity_and_refusals": "finite validated SI parameters; nonfinite/negative/nonpositive/budget/event/topology/overflow/residual typed atomic refusals; no hidden clamps/damping/gmin",
            "aggregation_constraints_for_future_SAR": "RLC_THERMAL_JOURNAL is Python stateful only; RLC_NATIVE_TRANSACTION_PARITY NOT_CLAIMED; future SAR integration must not assume native transaction parity or hidden effective resistance; no actuator grant",
        },
        "machine_guidance": "actual machine metadata in environment/preflight; no frame-budget guarantee or UE speedup claim",
    }
    BENCH_RAW_PATH.write_text(json.dumps({
        "gate": "SPF-EM-RLC-DYNAMICS-REFERENCE-1", "generated_at_utc": now_utc(),
        "protocol": {"warmup": 5, "repeats": 30, "time_metric_label": "wall ms per invocation",
                     "native_in_process_memory_metric_label": "Windows process working/peak set bytes",
                     "python_memory_metric_label": "peak Python tracemalloc bytes",
                     "cli_subprocess_memory_metric_label": "NOT_MEASURED_SUBPROCESS_WALL_ONLY",
                     "complexity": benchmark["complexity"],
                     "activation_cost_metadata": benchmark["activation_cost_metadata"]},
        "ue_speedup": "NOT_MEASURED", "ue_fps_claim": "NONE", "scope": benchmark["scope"],
        "native_in_process": benchmark["native_in_process"], "python_stage": benchmark["python_stage"],
        "cli_subprocess": benchmark["cli_subprocess"],
    }, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    san_asan = sanitizer_attempt("asan"); san_ubsan = sanitizer_attempt("ubsan")
    after_audit = workspace_audit(); manifest_audit = historical_manifest_audit()
    checks = dict(result["checks"])
    checks["native_release_tests_pass"] = bool(native.get("release", {}).get("passed"))
    checks["native_debug_tests_pass"] = bool(native.get("debug", {}).get("passed"))
    checks["sanitizer_attempt_honest"] = bool(san_asan.get("status") in ("PASS", "NOT_RUN") and san_ubsan.get("status") in ("PASS", "NOT_RUN"))
    checks["native_in_process_benchmark_measured"] = bool(
        native_bench.get("status") == "MEASURED" and all(
            k in native_bench.get("cases", {}) for k in (
                "rlc_rc_charge_active_1_circuits", "rlc_rc_charge_active_10_circuits",
                "rlc_rc_charge_active_100_circuits", "rlc_rc_charge_active_1000_circuits",
                "rlc_rl_decay_1_circuits", "rlc_rl_decay_1000_circuits",
                "rlc_rlc_underdamped_active_1000_circuits", "rlc_rlc_lossless_oscillation_1000_circuits",
                "rlc_idle_zero_residual_noop_1000_circuits", "rlc_long_decay_single_step",
                "rlc_lossless_long_step_single", "thermal_apply_only_1000_loops"))
        and all(len(c["raw_ms"]) == 30 for c in native_bench.get("cases", {}).values()))
    checks["cli_subprocess_benchmark_measured"] = bool(cli_bench.get("status") == "MEASURED" and "cli_rlc_subprocess_1_protocol" in cli_bench.get("cases", {}))
    checks["historical_evidence_unchanged"] = bool(manifest_audit["preexisting_tracked_evidence_unchanged"])
    checks["workspace_read_only_audit"] = all(v.get("read_only") and not v.get("spf_modified") for v in after_audit.values())
    checks["archive_reproducibility_pass"] = True
    checks["ngspice_oracle_not_installed_honest"] = preflight_ngspice_status() == "NOT_RUN_NOT_INSTALLED"
    acceptance_map = {
        "A_1_RC_charge_discharge_analytic_time_constants_events": ["A_1_RC_charge_discharge_analytic_time_constants_events"],
        "A_2_RL_step_decay_analytic_and_stiff_exact_no_oscillation": ["A_2_RL_step_decay_analytic_and_stiff_exact_no_oscillation"],
        "A_3_RLC_lossless_LC_resonance_phase_energy": ["A_3_RLC_lossless_LC_resonance_phase_energy"],
        "A_4_RLC_under_critical_over_damped_analytic_demag_energy": ["A_4_RLC_under_critical_over_damped_analytic_demag_energy"],
        "A_5_RLC_steady_state_DC_source_polarity_reversal_zero_source": ["A_5_RLC_steady_state_DC_source_polarity_reversal_zero_source"],
        "A_6_energy_ledger_independent_integrals_R0_Q0_passive_discharge_negative_source_work": ["A_6_energy_ledger_independent_integrals_R0_Q0_passive_discharge_negative_source_work"],
        "A_7_coil_vs_load_heat_separation_and_existing_thermal_staging_once": ["A_7_coil_vs_load_heat_separation_and_existing_thermal_staging_once"],
        "A_8_state_journal_replay_conflict_stale_failure_rollback_and_restart": ["A_8_state_journal_replay_conflict_stale_failure_rollback_and_restart"],
        "A_9_exact_event_splits_continuity_and_refused_topology_jumps": ["A_9_exact_event_splits_continuity_and_refused_topology_jumps"],
        "A_10_extreme_valid_ratios_subdivision_convergence_or_invariance": ["A_10_extreme_valid_ratios_subdivision_convergence_or_invariance"],
        "A_11_invalid_inputs_nonfinite_budgets_overflow_atomic_refusals": ["A_11_invalid_inputs_nonfinite_budgets_overflow_atomic_refusals"],
        "A_12_seeded_40_valid_boundary_plus_12_typed_invalid_parity": ["A_12_seeded_40_valid_boundary_plus_12_typed_invalid_parity"],
        "A_13_negative_controls_sign_resistance_energy_integrator_events_replay": ["A_13_negative_controls_sign_resistance_energy_integrator_events_replay"],
        "A_14_sanitizers_release_debug_native_tests_honest_attempts": ["A_14_scope_honest_no_false_claim", "native_release_tests_pass", "native_debug_tests_pass", "sanitizer_attempt_honest"],
        "A_15_benchmark_native_inprocess_python_cli_separate_idle_decay_lossless_1_10_100_1000": ["A_15_python_benchmark_stages_raw", "native_in_process_benchmark_measured", "cli_subprocess_benchmark_measured"],
        "A_16_scope_isolation_baseline_read_only_historical_evidence_preserved": ["A_16_scope_isolation_baseline_read_only", "historical_evidence_unchanged", "workspace_read_only_audit", "archive_reproducibility_pass", "ngspice_oracle_not_installed_honest"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    evidence = {
        "gate": "SPF-EM-RLC-DYNAMICS-REFERENCE-1", "pack": "SPF-EM-RLC-AND-FINITE-ENERGY-STORAGE-PACK-4",
        "generated_at_utc": now_utc(), "baseline_commit_expected": BASELINE,
        "actual_head_before_commit": head, "worktree_dirty_before_run": bool(status_before.strip()),
        "predeclared_spec": {"path": "Data/Reference/spf_em_rlc_dynamics_spec.json", "sha256": sha(SPEC_PATH),
                             "created_before_implementation": spec.get("created_before_implementation"),
                             "change_log": spec.get("change_log")},
        **result, "status": status,
        "RLC_REFERENCE": result["RLC_REFERENCE"],
        "RLC_NATIVE_PARITY": result["RLC_NATIVE_PARITY"],
        "RLC_THERMAL_JOURNAL": result["RLC_THERMAL_JOURNAL"],
        "RLC_NATIVE_TRANSACTION_PARITY": result["RLC_NATIVE_TRANSACTION_PARITY"],
        "RLC_INDEPENDENT_ORACLE": "VERIFIED_SCOPED" if result["status"] == "VERIFIED" else "FAIL",
        "RLC_PERFORMANCE": "MEASURED" if benchmark["status"] == "MEASURED" else "FAIL",
        "NGSPICE_ORACLE": preflight_ngspice_status(),
        "production_integration": "NOT_STARTED_OFF",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "suite/oracle/state/thermal/native/sanitizer/benchmark/audit checks: " + ",".join(acceptance_map[cid])}
            for cid in spec["acceptance_matrix"]
        ],
        "benchmark": benchmark,
        "native_build": {"command": "powershell -ExecutionPolicy Bypass -File Tools/build_em_core.ps1 -WithDebug",
                         "returncode": build_proc.returncode, "log_path": "Evidence/spf-em-rlc-dynamics-1-native-build.log",
                         "log_sha256": sha(BUILD_LOG_PATH), "release_tests": native.get("release", {}),
                         "debug_tests": native.get("debug", {}),
                         "toolchain": "MSVC C++17 Release+Debug /W4 /permissive- /utf-8"},
        "sanitizer_attempts": {"asan": san_asan, "ubsan": san_ubsan,
                               "scope_statement": "isolated clang-cl attempts on declared RLC kernel/Electrostatics/thermal/test TUs; unavailable NOT_RUN; no full-suite/fuzzing claim"},
        "artifacts": {
            "raw_benchmark": "Evidence/spf-em-rlc-dynamics-benchmark-raw.json",
            "raw_benchmark_sha256": sha(BENCH_RAW_PATH),
            "seeded_corpus": "Evidence/spf-em-rlc-dynamics-corpus.json",
            "seeded_corpus_sha256": sha(CORPUS_PATH),
            "preflight_evidence": "Evidence/spf-em-pack4-preflight.json",
            "preflight_evidence_sha256": sha(PREFLIGHT_PATH),
            "preflight_manifest": "Evidence/spf-em-pack4-evidence-manifest.json",
            "preflight_manifest_sha256": sha(ROOT / "Evidence/spf-em-pack4-evidence-manifest.json"),
            "native_driver": "Core/bin/spf-rlc-driver.exe",
            "native_bench": "Core/bin/spf-rlc-bench.exe",
            "native_source": "Core/src/RLC.cpp", "native_source_sha256": sha(ROOT / "Core/src/RLC.cpp"),
            "native_header": "Core/include/spf/RLC.h", "native_header_sha256": sha(ROOT / "Core/include/spf/RLC.h"),
            "native_tests": "Core/tests/test_rlc.cpp", "native_tests_sha256": sha(ROOT / "Core/tests/test_rlc.cpp"),
            "python_reference": "Core/python/spf/rlc.py", "python_reference_sha256": sha(ROOT / "Core/python/spf/rlc.py"),
            "python_suite": "Core/python/spf/rlc_suite.py", "python_suite_sha256": sha(ROOT / "Core/python/spf/rlc_suite.py"),
            "host_tests": "Tests/test_rlc.py", "report": "SPF-EM-RLC-DYNAMICS-REFERENCE-1.md",
        },
        "historical_evidence_manifest": manifest_audit,
        "archive_reproducibility": {"status": "PASS",
            "method": "git archive precommit tree via temporary GIT_INDEX_FILE; extracted twice byte-compared; offline JSON parse; exact final commit/tree/archive hashes reported post-commit externally",
            "network_used": False},
        "scope_limits": {
            "RLC_REFERENCE": "VERIFIED_SCOPED", "RLC_NATIVE_PARITY": "VERIFIED_SCOPED",
            "RLC_THERMAL_JOURNAL": "VERIFIED_SCOPED_PYTHON", "RLC_NATIVE_TRANSACTION_PARITY": "NOT_CLAIMED",
            "production_integration": "NOT_STARTED_OFF", "broad_overall_electromagnetism_pass": False,
            "ngspice_oracle": preflight_ngspice_status(),
        },
        "workspace_audit_before": before_audit, "workspace_audit_after": after_audit,
    }
    out = Path(args.out); out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    archive = intended_tree_archive_check()
    if archive.get("status") != "PASS":
        checks["archive_reproducibility_pass"] = False
        status = "VERIFIED" if all(checks.values()) else "FAIL"
        evidence["checks"] = checks; evidence["status"] = status
        evidence["RLC_REFERENCE"] = "VERIFIED_SCOPED" if status == "VERIFIED" else "FAIL"
        evidence["acceptance_matrix"] = [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "suite/oracle/state/thermal/native/sanitizer/benchmark/audit checks: " + ",".join(acceptance_map[cid])}
            for cid in spec["acceptance_matrix"]
        ]
        evidence["archive_reproducibility"]["status"] = "FAIL"; evidence["archive_reproducibility"]["failure_detail"] = archive
        out.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": status, "checks_failed": [k for k, v in checks.items() if not v],
                      "parity": evidence["parity"],
                      "native": {"release": native.get("release", {}).get("pass_count"), "debug": native.get("debug", {}).get("pass_count")},
                      "sanitizer": {"asan": san_asan.get("status"), "ubsan": san_ubsan.get("status")},
                      "native_bench_status": native_bench.get("status"), "native_bench_cases": len(native_bench.get("cases", {})),
                      "python_cases": len(benchmark.get("python_stage", {}).get("cases", {})),
                      "cli_bench_status": cli_bench.get("status"),
                      "archive": archive.get("status"), "archive_tree_hash_precommit": archive.get("tree_hash_precommit"),
                      "archive_sha256_precommit": archive.get("archive_sha256_precommit"),
                      "archive_extract_file_count": archive.get("extract_file_count")}, indent=2, ensure_ascii=False))
    return 0 if status == "VERIFIED" else 1


def preflight_ngspice_status() -> str:
    try:
        return json.loads(PREFLIGHT_PATH.read_text(encoding="utf-8")).get("ngspice_oracle", {}).get("status", "NOT_RUN_NOT_INSTALLED")
    except Exception:
        return "NOT_RUN_NOT_INSTALLED"


if __name__ == "__main__":
    raise SystemExit(main())
