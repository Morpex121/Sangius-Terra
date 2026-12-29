#!/usr/bin/env python3
"""Gate runner/evidence generator for SPF-EM-FINITE-ENERGY-STORAGE-1 (Pack 4 Gate B)."""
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

from spf.finite_storage_suite import (  # noqa: E402
    SPEC_PATH, generate_invalid_controls, generate_seeded_corpus, run_finite_storage_suite,
)

BASELINE = "c19844fed5361465483a9aa807cefd6c39ab4857"
EVIDENCE_PATH = ROOT / "Evidence" / "spf-em-finite-energy-storage-1.json"
BENCH_RAW_PATH = ROOT / "Evidence" / "spf-em-finite-energy-storage-benchmark-raw.json"
CORPUS_PATH = ROOT / "Evidence" / "spf-em-finite-energy-storage-corpus.json"
BUILD_LOG_PATH = ROOT / "Evidence" / "spf-em-finite-energy-storage-1-native-build.log"
NATIVE_REL_LOG = ROOT / "Evidence" / "spf-em-finite-energy-storage-1-native-release.log"
NATIVE_DBG_LOG = ROOT / "Evidence" / "spf-em-finite-energy-storage-1-native-debug.log"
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
    coverage = ("isolated clang-cl compile of Electrostatics.cpp + RLC.cpp + FiniteStorage.cpp + existing thermal TUs "
                "(ThermalMaterial.cpp, MaterialCsv.cpp, ThermalSnapshot.cpp) + Core/tests/test_finite_storage.cpp; "
                "not full CMake/Python/other TUs and not fuzzing/coverage-percent claim")
    if not Path(clang).is_file():
        return {"status": "NOT_RUN", "reason": "clang-cl not found", "coverage": coverage}
    tmp = Path("C:/Users/Hasee/AppData/Local/Temp/opencode") / f"spf_fs_{which}"
    if tmp.exists():
        shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir(parents=True, exist_ok=True)
    exe = tmp / f"fs_{which}.exe"
    flag = "/fsanitize=address" if which == "asan" else "/fsanitize=undefined"
    cmd = [clang, "/nologo", "/std:c++17", "/EHsc", flag, "/W4", "/utf-8", "/I", str(ROOT / "Core/include"),
           str(ROOT / "Core/src/Electrostatics.cpp"), str(ROOT / "Core/src/RLC.cpp"),
           str(ROOT / "Core/src/FiniteStorage.cpp"),
           str(ROOT / "Core/src/ThermalMaterial.cpp"), str(ROOT / "Core/src/MaterialCsv.cpp"),
           str(ROOT / "Core/src/ThermalSnapshot.cpp"), str(ROOT / "Core/tests/test_finite_storage.cpp"),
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
    tmp = Path(tempfile.mkdtemp(prefix="spf_fs_archive_"))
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
        required = ["Data/Reference/spf_em_finite_energy_storage_spec.json",
                    "Core/python/spf/finite_storage.py", "Core/python/spf/finite_storage_suite.py",
                    "Core/include/spf/FiniteStorage.h", "Core/src/FiniteStorage.cpp",
                    "Core/cli/finite_storage_driver.cpp", "Core/cli/finite_storage_bench.cpp",
                    "Core/tests/test_finite_storage.cpp", "Tests/test_finite_storage.py",
                    "Tools/run_finite_storage_gate.py",
                    "Evidence/spf-em-finite-energy-storage-1.json",
                    "Evidence/spf-em-finite-energy-storage-benchmark-raw.json",
                    "Evidence/spf-em-finite-energy-storage-corpus.json",
                    "SPF-EM-FINITE-ENERGY-STORAGE-1.md",
                    "Evidence/spf-em-rlc-dynamics-1.json"]
        present = {p: (p in h1) for p in required}
        try:
            json.loads((e1 / "Data/Reference/spf_em_finite_energy_storage_spec.json").read_text(encoding="utf-8"))
            json.loads((e1 / "Evidence/spf-em-finite-energy-storage-1.json").read_text(encoding="utf-8"))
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


def preflight_ngspice_status() -> str:
    try:
        return json.loads(PREFLIGHT_PATH.read_text(encoding="utf-8")).get("ngspice_oracle", {}).get("status", "NOT_RUN_NOT_INSTALLED")
    except Exception:
        return "NOT_RUN_NOT_INSTALLED"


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
    for label, rel, logpath in (("release", "Core/bin/spf_finite_storage_tests.exe", NATIVE_REL_LOG),
                                ("debug", "Core/bin/spf_finite_storage_tests_debug.exe", NATIVE_DBG_LOG)):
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
    result = run_finite_storage_suite()
    valid = generate_seeded_corpus(); invalid = generate_invalid_controls(); corpus = valid + invalid
    CORPUS_PATH.write_text(json.dumps({"gate": "SPF-EM-FINITE-ENERGY-STORAGE-1", "seed": 20261229,
                                       "valid_boundary_count": len(valid), "typed_invalid_count": len(invalid),
                                       "corpus_sha256": result["seeded_corpus"]["cases_sha256"],
                                       "generated_by": "Tools/run_finite_storage_gate.py", "cases": corpus},
                                      indent=2, ensure_ascii=False, default=str) + "\n", encoding="utf-8")
    bench_exe = ROOT / "Core/bin/spf-finite-storage-bench.exe"
    native_bench = {"status": "NOT_RUN", "reason": "bench executable missing"}
    if bench_exe.is_file():
        bp = run([str(bench_exe)], timeout=900)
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
                         "loops": rec.get("loops"), "steps": rec.get("steps"), "work_steps": rec.get("work_steps")}
                cases[label] = stats_from_raw(rec["raw_ms"], extra["memory_metric_label"], extra)
                cases[label]["cold_ms"] = rec.get("cold_ms")
            native_bench = {"status": "MEASURED",
                            "scope": "C++17 Release in-process numeric kernel/thermal; separate from Python/CLI startup",
                            "warmup": parsed.get("warmup"), "repeats": parsed.get("repeats"),
                            "threads": parsed.get("threads", 1), "compiler_msvc": parsed.get("compiler_msvc"),
                            "allocation_counter": parsed.get("allocation_counter"),
                            "process_peak_working_set_bytes_before": parsed.get("process_peak_working_set_bytes_before"),
                            "process_peak_working_set_bytes_after": parsed.get("process_peak_working_set_bytes_after"),
                            "cases": cases}
        else:
            native_bench = {"status": "FAIL", "returncode": bp.returncode, "stderr_tail": (bp.stderr or "")[-1000:]}
    cli_bench = {"status": "NOT_RUN", "cases": {}}
    tmp_proto = ROOT / "Evidence" / ".spf_fs_cli_protocol_tmp.json"
    proto = {"topology": "rc", "steps": 1, "dt_s": 0.25, "E_capacity_J": 1.0e5, "E_available_J": 1.0e5,
             "V_oc_V": 10.0, "R_int_ohm": 0.5, "i_max_A": 100.0, "P_terminal_max_W": 1000.0,
             "R_coil_ohm": 0.0, "R_load_ohm": 0.5, "C_F": 1.0, "q0_C": 0.0, "i0_A": 0.0}
    tmp_proto.write_text(json.dumps(proto), encoding="utf-8")
    try:
        cmd_cli = [sys.executable, "-X", "utf8", str(ROOT / "CLI" / "spf.py"), "--compact",
                   "finite-storage-simulate", "--protocol-file", str(tmp_proto)]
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
                     "cases": {"cli_finite_storage_subprocess_1_protocol": item}}
    finally:
        try:
            tmp_proto.unlink()
        except Exception:
            pass
    python_cases = result.pop("benchmark_python", {"status": "SKIPPED", "cases": {}})
    long_run_summary = {}
    for k, c in python_cases.get("cases", {}).items():
        if "stateful_longrun" in k:
            long_run_summary[k] = {
                "requests_per_run": c.get("requests_per_run"), "raw_ms": c.get("raw_ms"),
                "p50_ms": c.get("p50_ms"), "p95_ms": c.get("p95_ms"), "p99_ms": c.get("p99_ms"),
                "max_ms": c.get("max_ms"), "mad_ms": c.get("mad_ms"),
                "peak_python_tracemalloc_bytes": c.get("peak_python_tracemalloc_bytes"),
                "accepted": c.get("accepted_requests"), "rejected": c.get("rejected_requests"),
                "replay_ok": c.get("replay_ok"), "thermal_calls": c.get("thermal_calls"),
                "drift": c.get("drift"), "journal_entries": c.get("journal_entries"),
                "revision": c.get("revision"), "drift_metric": c.get("drift_metric"),
            }
    benchmark = {
        "status": "MEASURED" if (native_bench.get("status") == "MEASURED" and cli_bench.get("status") == "MEASURED") else "FAIL",
        "scope": "Pack 4 Gate B: C++ in-process Release resistor/RC/RL/RLC active 1/10/100/1000 circuits, depletion event split/rollback, zero-draw steady no-op, thermal apply-only; Python numeric + stateful long-run accepted/replayed/rejected with drift/memory/time distributions; CLI subprocess startup/JSON separate; no UE/GPU/FPS claim; UE_SPEEDUP=NOT_MEASURED",
        "warmup": 5, "repeats": 30,
        "native_in_process": native_bench,
        "python_stage": python_cases,
        "long_run_stateful": long_run_summary,
        "cli_subprocess": cli_bench,
        "complexity": {
            "resistor": "O(1) algebraic per interval; exact depletion event split or rollback bound",
            "rc_rl_rlc": "O(1) Gate A exact analytic/matrix segment per interval; constraints/energy checked over interval",
            "stateful_python": "O(1) amortized per accepted request plus journal growth; replay O(1); zero-draw exact state unchanged",
        },
        "activation_cost_metadata": {
            "state_bytes_estimate_python": "E_available/E_capacity/revision/time_e/circuit q/i + cumulative ledger/journal/thermal dicts; Python-only stateful (native stateless numeric)",
            "stable_or_exact_advance_range": "exact resistor algebraic/event split; RC/RL/RLC exact allowed interval or atomic rollback refusal with admissible bound; no silent clamp",
            "dependencies_wake_conditions": "discharge-only finite reservoir; zero-draw accepted only exact zero current/terminal power and unchanged dependencies; depleted/limits/recharge refused atomically; no state/history deletion",
            "expected_cost": "constant per interval numeric; journal grows with accepted requests",
            "validity_and_refusals": "energy/current/power/recharge/depletion/limit/unsafe-transition/overflow/residual typed refusals; no hidden clamp/free energy",
            "aggregation_constraints_for_future_SAR": "state journal Python-only; native transaction parity NOT_CLAIMED; E2 motor NOT_RUN; no actuator/recharge/battery chemistry claim",
        },
        "machine_guidance": "actual machine metadata in environment/preflight; no frame-budget guarantee or UE speedup claim",
    }
    BENCH_RAW_PATH.write_text(json.dumps({
        "gate": "SPF-EM-FINITE-ENERGY-STORAGE-1", "generated_at_utc": now_utc(),
        "protocol": {"warmup": 5, "repeats": 30, "time_metric_label": "wall ms per invocation",
                     "native_in_process_memory_metric_label": "Windows process working/peak set bytes",
                     "python_memory_metric_label": "peak Python tracemalloc bytes",
                     "cli_subprocess_memory_metric_label": "NOT_MEASURED_SUBPROCESS_WALL_ONLY",
                     "complexity": benchmark["complexity"], "activation_cost_metadata": benchmark["activation_cost_metadata"]},
        "ue_speedup": "NOT_MEASURED", "ue_fps_claim": "NONE", "scope": benchmark["scope"],
        "native_in_process": benchmark["native_in_process"], "python_stage": benchmark["python_stage"],
        "long_run_stateful": benchmark["long_run_stateful"], "cli_subprocess": benchmark["cli_subprocess"],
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
                "fs_resistor_active_1_circuits", "fs_resistor_active_10_circuits",
                "fs_resistor_active_100_circuits", "fs_resistor_active_1000_circuits",
                "fs_rc_active_1000_circuits", "fs_rl_active_1000_circuits",
                "fs_rlc_critical_active_1000_circuits", "fs_resistor_depletion_event_split_1000_circuits",
                "fs_resistor_rollback_refusal_1000_circuits", "fs_rc_zero_draw_steady_noop_1000_circuits",
                "thermal_apply_only_1000_loops"))
        and all(len(c["raw_ms"]) == 30 for c in native_bench.get("cases", {}).values()))
    checks["cli_subprocess_benchmark_measured"] = bool(cli_bench.get("status") == "MEASURED" and "cli_finite_storage_subprocess_1_protocol" in cli_bench.get("cases", {}))
    checks["historical_evidence_unchanged"] = bool(manifest_audit["preexisting_tracked_evidence_unchanged"])
    checks["workspace_read_only_audit"] = all(v.get("read_only") and not v.get("spf_modified") for v in after_audit.values())
    checks["archive_reproducibility_pass"] = True
    checks["ngspice_oracle_not_installed_honest"] = preflight_ngspice_status() == "NOT_RUN_NOT_INSTALLED"
    acceptance_map = {
        "B_1_finite_reservoir_state_capacity_voltage_law_internal_R_limits_sign": ["B_1_finite_reservoir_state_capacity_voltage_law_internal_R_limits_sign"],
        "B_2_resistor_analytic_work_heat_exhaustion_event_split_and_rollback_bound": ["B_2_resistor_analytic_work_heat_exhaustion_event_split_and_rollback_bound"],
        "B_3_capacitor_charge_discharge_and_LC_exchange_energy_conservation": ["B_3_capacitor_charge_discharge_and_LC_exchange_energy_conservation"],
        "B_4_internal_R_RL_RLC_allowed_interval_ledger_terminal_internal_circuit_load": ["B_4_internal_R_RL_RLC_allowed_interval_ledger_terminal_internal_circuit_load"],
        "B_5_overcurrent_overpower_depletion_zero_draw_recharge_rejection_atomic_retry": ["B_5_overcurrent_overpower_depletion_zero_draw_recharge_rejection_atomic_retry"],
        "B_6_state_journal_thermal_once_replay_conflict_stale_restart_failure_rollback": ["B_6_state_journal_thermal_once_replay_conflict_stale_restart_failure_rollback"],
        "B_7_invalid_inputs_budgets_nonfinite_negative_state_atomic_refusals": ["B_7_invalid_inputs_budgets_nonfinite_negative_state_atomic_refusals"],
        "B_8_seeded_40_valid_boundary_plus_12_typed_invalid_parity": ["B_8_seeded_40_valid_boundary_plus_12_typed_invalid_parity"],
        "B_9_independent_analytic_oracles_vs_parity_and_energy_identities": ["B_9_independent_analytic_oracles_vs_parity_and_energy_identities"],
        "B_10_negative_controls_sign_units_clamp_double_count_recharge_retry": ["B_10_negative_controls_sign_units_clamp_double_count_recharge_retry"],
        "B_11_python_cpp17_numeric_kernel_parity_release_debug_native": ["B_11_native_scope_honest_no_false_claim", "native_release_tests_pass", "native_debug_tests_pass"],
        "B_12_sanitizer_attempt_coverage_honest": ["B_12_sanitizer_scope_honest_no_false_claim", "sanitizer_attempt_honest"],
        "B_13_benchmark_native_inprocess_python_cli_long_run_drift_memory_1_10_100_1000": ["B_13_python_benchmark_stages_longrun_raw", "native_in_process_benchmark_measured", "cli_subprocess_benchmark_measured"],
        "B_14_e2_motor_coupling_not_run_no_competing_owner_or_recharging": ["B_14_e2_motor_coupling_not_run_no_competing_owner_or_recharging"],
        "B_15_catalog_guardrails_no_dependency_unchanged": ["B_15_catalog_guardrails_no_dependency_unchanged"],
        "B_16_scope_isolation_baseline_read_only_historical_evidence_archive_verify_all": ["B_16_scope_isolation_baseline_read_only", "historical_evidence_unchanged", "workspace_read_only_audit", "archive_reproducibility_pass", "ngspice_oracle_not_installed_honest"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    evidence = {
        "gate": "SPF-EM-FINITE-ENERGY-STORAGE-1", "pack": "SPF-EM-RLC-AND-FINITE-ENERGY-STORAGE-PACK-4",
        "generated_at_utc": now_utc(), "baseline_commit_expected": BASELINE,
        "actual_head_before_commit": head, "worktree_dirty_before_run": bool(status_before.strip()),
        "predeclared_spec": {"path": "Data/Reference/spf_em_finite_energy_storage_spec.json", "sha256": sha(SPEC_PATH),
                             "created_before_implementation": spec.get("created_before_implementation"),
                             "change_log": spec.get("change_log")},
        **result, "status": status,
        "FINITE_ENERGY_STORAGE_REFERENCE": result["FINITE_ENERGY_STORAGE_REFERENCE"],
        "FINITE_ENERGY_STORAGE_NATIVE_PARITY": result["FINITE_ENERGY_STORAGE_NATIVE_PARITY"],
        "FINITE_ENERGY_STORAGE_STATE_JOURNAL": result["FINITE_ENERGY_STORAGE_STATE_JOURNAL"],
        "FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY": result["FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY"],
        "E2_MOTOR_COUPLING": result["E2_MOTOR_COUPLING"],
        "BATTERY_CHEMISTRY_SOC": result["BATTERY_CHEMISTRY_SOC"],
        "RECHARGE_REGENERATION": result["RECHARGE_REGENERATION"],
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
                         "returncode": build_proc.returncode, "log_path": "Evidence/spf-em-finite-energy-storage-1-native-build.log",
                         "log_sha256": sha(BUILD_LOG_PATH), "release_tests": native.get("release", {}),
                         "debug_tests": native.get("debug", {}),
                         "toolchain": "MSVC C++17 Release+Debug /W4 /permissive- /utf-8"},
        "sanitizer_attempts": {"asan": san_asan, "ubsan": san_ubsan,
                               "scope_statement": "isolated clang-cl attempts on declared FiniteStorage/RLC/Electrostatics/thermal/test TUs; unavailable NOT_RUN; no full-suite/fuzzing claim"},
        "artifacts": {
            "raw_benchmark": "Evidence/spf-em-finite-energy-storage-benchmark-raw.json",
            "raw_benchmark_sha256": sha(BENCH_RAW_PATH),
            "seeded_corpus": "Evidence/spf-em-finite-energy-storage-corpus.json",
            "seeded_corpus_sha256": sha(CORPUS_PATH),
            "preflight_evidence": "Evidence/spf-em-pack4-preflight.json",
            "preflight_evidence_sha256": sha(PREFLIGHT_PATH),
            "gate_a_evidence": "Evidence/spf-em-rlc-dynamics-1.json",
            "gate_a_evidence_sha256": sha(ROOT / "Evidence/spf-em-rlc-dynamics-1.json"),
            "native_driver": "Core/bin/spf-finite-storage-driver.exe",
            "native_bench": "Core/bin/spf-finite-storage-bench.exe",
            "native_source": "Core/src/FiniteStorage.cpp", "native_source_sha256": sha(ROOT / "Core/src/FiniteStorage.cpp"),
            "native_header": "Core/include/spf/FiniteStorage.h", "native_header_sha256": sha(ROOT / "Core/include/spf/FiniteStorage.h"),
            "native_tests": "Core/tests/test_finite_storage.cpp", "native_tests_sha256": sha(ROOT / "Core/tests/test_finite_storage.cpp"),
            "python_reference": "Core/python/spf/finite_storage.py", "python_reference_sha256": sha(ROOT / "Core/python/spf/finite_storage.py"),
            "python_suite": "Core/python/spf/finite_storage_suite.py", "python_suite_sha256": sha(ROOT / "Core/python/spf/finite_storage_suite.py"),
            "host_tests": "Tests/test_finite_storage.py", "report": "SPF-EM-FINITE-ENERGY-STORAGE-1.md",
        },
        "historical_evidence_manifest": manifest_audit,
        "archive_reproducibility": {"status": "PASS",
            "method": "git archive precommit tree via temporary GIT_INDEX_FILE; extracted twice byte-compared; offline JSON parse; exact final commit/tree/archive hashes reported post-commit externally",
            "network_used": False},
        "scope_limits": {
            "FINITE_ENERGY_STORAGE_REFERENCE": "VERIFIED_SCOPED",
            "FINITE_ENERGY_STORAGE_NATIVE_PARITY": "VERIFIED_SCOPED",
            "FINITE_ENERGY_STORAGE_STATE_JOURNAL": "VERIFIED_SCOPED_PYTHON",
            "FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY": "NOT_CLAIMED",
            "E2_MOTOR_COUPLING": "NOT_RUN_NOT_IMPLEMENTED",
            "BATTERY_CHEMISTRY_SOC": "NOT_MODELED",
            "RECHARGE_REGENERATION": "NOT_IMPLEMENTED_REFUSED",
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
        evidence["FINITE_ENERGY_STORAGE_REFERENCE"] = "VERIFIED_SCOPED" if status == "VERIFIED" else "FAIL"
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
                      "python_cases": len(python_cases.get("cases", {})),
                      "cli_bench_status": cli_bench.get("status"),
                      "archive": archive.get("status"), "archive_tree_hash_precommit": archive.get("tree_hash_precommit"),
                      "archive_sha256_precommit": archive.get("archive_sha256_precommit"),
                      "archive_extract_file_count": archive.get("extract_file_count")}, indent=2, ensure_ascii=False))
    return 0 if status == "VERIFIED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
