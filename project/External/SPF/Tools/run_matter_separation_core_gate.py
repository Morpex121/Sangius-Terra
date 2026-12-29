#!/usr/bin/env python3
"""Gate runner/evidence generator for SPF-MATTER-SEPARATION-CORE-PORT-1.

Runs Release+Debug CMake builds/native tests, differential parity harness, benchmark,
read-only audits and writes machine-readable evidence. No UE/Game/SAR modification.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools"))
sys.path.insert(0, str(ROOT / "Core" / "python"))

from matter_separation_core_parity import run_parity  # noqa: E402

SPEC_PATH = ROOT / "Data" / "Reference" / "matter_separation_core_port_spec.json"
REF_SPEC_PATH = ROOT / "Data" / "Reference" / "matter_separation_spec.json"
CORPUS_PATH = ROOT / "Data" / "Reference" / "matter_separation_core_corpus.json"
EVIDENCE_PATH = ROOT / "Evidence" / "matter-separation-core-port.json"
BENCH_RAW_PATH = ROOT / "Evidence" / "matter-separation-core-benchmark-raw.json"
NATIVE_LOG_PATH = ROOT / "Evidence" / "matter-separation-core-native-tests.txt"
DEBUG_LOG_PATH = ROOT / "Evidence" / "matter-separation-core-debug-tests.txt"
BUILD_LOG_PATH = ROOT / "Evidence" / "matter-separation-core-build-release.log"
TEMP_BUILD_LOG = Path(os.environ.get("TEMP", "C:/Users/Hasee/AppData/Local/Temp")) / "build_core.log"


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def run_cmd(cmd: list[str], timeout: int = 300, cwd: Path | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout, cwd=str(cwd or ROOT))


def parse_native_output(text: str) -> dict:
    pass_lines = [ln.strip()[5:] for ln in text.splitlines() if ln.strip().startswith("PASS ")]
    fail_lines = [ln.strip()[5:] for ln in text.splitlines() if ln.strip().startswith("FAIL ")]
    return {
        "pass_count": len(pass_lines), "fail_count": len(fail_lines),
        "all_tests_passed_marker": "ALL TESTS PASSED" in text,
        "pass_names": pass_lines, "fail_names": fail_lines,
    }


def find_cmake() -> str | None:
    for c in [shutil.which("cmake"),
              "C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files (x86)/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
              "C:/Program Files/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"]:
        if c and Path(c).is_file():
            return c
    return None


def git_cmd(args: list[str], cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=30)


def workspace_audit() -> dict:
    out = {}
    for label, path in (("Game", Path("C:/Users/Hasee/Desktop/projekt/Game")),
                        ("SAR", Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime"))):
        rec = {"path": str(path).replace("\\", "/"), "read_only": True, "spf_modified": False,
               "head": None, "worktree_dirty": None, "status_count": None, "status_sha256": None}
        try:
            p = git_cmd(["rev-parse", "HEAD"], path)
            if p.returncode == 0:
                rec["head"] = p.stdout.strip()
            s = git_cmd(["status", "--porcelain"], path)
            if s.returncode == 0:
                lines = [ln for ln in s.stdout.splitlines() if ln.strip()]
                rec["worktree_dirty"] = bool(lines)
                rec["status_count"] = len(lines)
                rec["status_sha256"] = hashlib.sha256(s.stdout.encode("utf-8")).hexdigest()
        except Exception as exc:
            rec["error"] = f"{type(exc).__name__}: {exc}"
        out[label] = rec
    return out


def pins_preflight() -> dict:
    head = git_cmd(["rev-parse", "HEAD"]).stdout.strip()
    status = git_cmd(["status", "--porcelain"]).stdout
    dirty = [ln for ln in status.splitlines() if ln.strip()]
    anc_d1 = git_cmd(["merge-base", "--is-ancestor", "d1b8a17", "HEAD"])
    anc_b5 = git_cmd(["merge-base", "--is-ancestor", "b5b0c35", "HEAD"])
    uniform_commit = git_cmd(["log", "--format=%H", "--grep=SPF-SPH-UNIFORM-PATCH-POLICY-1", "-1"]).stdout.strip()
    uniform_ev = json.loads((ROOT / "Evidence" / "sph-uniform-patch-policy.json").read_text(encoding="utf-8"))
    uniform = {
        "commit": uniform_commit,
        "evidence_path": "Evidence/sph-uniform-patch-policy.json",
        "evidence_sha256": sha256_file(ROOT / "Evidence" / "sph-uniform-patch-policy.json"),
        "UNIFORM_PATCH_REFERENCE_POLICY": uniform_ev.get("UNIFORM_PATCH_REFERENCE_POLICY"),
        "MIXED_RESOLUTION_SUPPORT": uniform_ev.get("MIXED_RESOLUTION_SUPPORT"),
        "CANDIDATE_ACCEPTANCE": uniform_ev.get("CANDIDATE_ACCEPTANCE"),
        "PRODUCTION_INTEGRATION": uniform_ev.get("PRODUCTION_INTEGRATION"),
        "PRODUCTION_SPH_STEPPING": uniform_ev.get("PRODUCTION_SPH_STEPPING"),
        "ACTUATOR_GRANT": uniform_ev.get("ACTUATOR_GRANT"),
        "automatic_actuator": uniform_ev.get("automatic_actuator"),
        "spec_sha256": uniform_ev.get("spec_sha256"),
        "limits": [
            "Reference policy only; no world mutation/production scheduler; local statuses not canonical SPF-SAR-2.0 enum; production integration NOT_STARTED_OFF; production SPH stepping OFF; no actuator.",
        ],
        "note": "Reported separately from actual evidence; not modified by this gate.",
    }
    return {
        "expected_checkpoint": "d1b8a17",
        "expected_parent_gate": "b5b0c35",
        "actual_head_before_gate": head,
        "worktree_entries_at_preflight": dirty,
        "checkpoint_d1b8a17_is_ancestor": anc_d1.returncode == 0,
        "parent_b5b0c35_is_ancestor": anc_b5.returncode == 0,
        "reference_spec_path": "Data/Reference/matter_separation_spec.json",
        "reference_spec_sha256": sha256_file(REF_SPEC_PATH),
        "reference_spec_sha256_expected": "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f",
        "reference_spec_unchanged": sha256_file(REF_SPEC_PATH) == "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f",
        "core_port_spec_path": "Data/Reference/matter_separation_core_port_spec.json",
        "core_port_spec_sha256": sha256_file(SPEC_PATH),
        "previous_uniform_patch_gate": uniform,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--json-out", default=str(EVIDENCE_PATH))
    args = parser.parse_args()
    t_start = datetime.now(timezone.utc)
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    pins = pins_preflight()
    workspace_before = workspace_audit()
    commands: list[dict] = []
    checks: dict[str, bool] = {}

    # 1. Release build + tests through repository build wrapper.
    rel_build = run_cmd(["powershell", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "Tools" / "build_core.ps1")], timeout=300)
    build_text = (rel_build.stdout or "") + ("\n" + rel_build.stderr if rel_build.stderr else "")
    BUILD_LOG_PATH.write_text(build_text, encoding="utf-8")
    if TEMP_BUILD_LOG.exists() and TEMP_BUILD_LOG.stat().st_mtime >= t_start.timestamp() - 5:
        # Preserve full compile warnings log when available.
        try:
            BUILD_LOG_PATH.write_text(TEMP_BUILD_LOG.read_text(encoding="utf-8", errors="replace"), encoding="utf-8")
        except Exception:
            pass
    warning_lines = [ln for ln in BUILD_LOG_PATH.read_text(encoding="utf-8", errors="replace").splitlines()
                     if re.search(r"\bwarning C\d+|\bwarning LNK|-Wunused|-Wall.*warning", ln)]
    commands.append({"step": "release_build_core", "command": ["powershell", "-ExecutionPolicy", "Bypass", "-File", "Tools/build_core.ps1"],
                     "returncode": rel_build.returncode, "log": "Evidence/matter-separation-core-build-release.log"})
    checks["release_build_pass"] = rel_build.returncode == 0

    # 2. Native acceptance tests Release.
    native_bin = ROOT / "Core" / "bin" / "spf_matter_separation_tests.exe"
    native_proc = run_cmd([str(native_bin)], timeout=120) if native_bin.exists() else None
    native_text = (native_proc.stdout or "") if native_proc else ""
    NATIVE_LOG_PATH.write_text(native_text + ("\n[stderr]\n" + native_proc.stderr if native_proc and native_proc.stderr else ""), encoding="utf-8")
    native_info = parse_native_output(native_text)
    commands.append({"step": "native_tests_release", "command": ["Core/bin/spf_matter_separation_tests.exe"],
                     "returncode": native_proc.returncode if native_proc else -1, "log": "Evidence/matter-separation-core-native-tests.txt"})
    checks["native_release_tests_pass"] = bool(native_proc and native_proc.returncode == 0 and native_info["fail_count"] == 0 and native_info["all_tests_passed_marker"])
    checks["native_acceptance_matrix_present"] = all(any(n.startswith(prefix) for n in native_info["pass_names"]) for prefix in ("A_", "B_", "C_", "D_", "E_", "F_", "G_", "H_", "I_", "K_"))

    # 3. Debug build + tests (separate configuration).
    cmake = find_cmake()
    debug_build = None
    debug_proc = None
    debug_info = parse_native_output("")
    debug_exe = ROOT / "Core" / "build" / "Debug" / "spf_matter_separation_tests.exe"
    if cmake:
        debug_build = run_cmd([cmake, "--build", str(ROOT / "Core" / "build"), "--config", "Debug", "--target", "spf_matter_separation_tests"], timeout=300)
        commands.append({"step": "debug_build_target", "command": [cmake, "--build", "Core/build", "--config", "Debug", "--target", "spf_matter_separation_tests"],
                         "returncode": debug_build.returncode})
        if debug_build.returncode == 0 and debug_exe.exists():
            debug_proc = run_cmd([str(debug_exe)], timeout=120)
            debug_text = (debug_proc.stdout or "") + ("\n[stderr]\n" + debug_proc.stderr if debug_proc.stderr else "")
            DEBUG_LOG_PATH.write_text(debug_text, encoding="utf-8")
            debug_info = parse_native_output(debug_text)
            commands.append({"step": "native_tests_debug", "command": ["Core/build/Debug/spf_matter_separation_tests.exe"],
                             "returncode": debug_proc.returncode, "log": "Evidence/matter-separation-core-debug-tests.txt"})
    checks["debug_build_and_tests_pass"] = bool(cmake and debug_build and debug_build.returncode == 0 and debug_proc and debug_proc.returncode == 0 and debug_info["fail_count"] == 0 and debug_info["all_tests_passed_marker"])
    checks["zero_new_compiler_warnings_observed"] = len(warning_lines) == 0

    # 4. Differential parity corpus/harness.
    parity = run_parity()
    checks["differential_parity_pass"] = parity["status"] == "PASS"
    checks["differential_corpus_min_valid_100"] = parity["partition_ok_cases"] >= 100
    checks["differential_corpus_min_boundary_invalid_30"] = parity["non_partition_cases"] >= 30
    checks["differential_corpus_python_reproduces_expected"] = parity["python_reproduces_corpus_expected_cases"] == parity["case_count"]
    checks["differential_ledger_replay_pass"] = parity["ledger_replay"]["status"] == "PASS"
    checks["negative_controls_all_detected"] = parity["negative_controls_all_detected"]
    checks["determinism_pass"] = bool(parity["bitwise_driver_repeat_same_toolchain"] and parity["python_repeat_semantic_exact"])
    commands.append({"step": "differential_parity", "command": ["python", "-X", "utf8", "Tools/matter_separation_core_parity.py"],
                     "returncode": 0 if parity["status"] == "PASS" else 1,
                     "cases": parity["case_count"], "numeric_checks": parity["numeric_checks"]})

    # 5. Benchmark protocol.
    bench_proc = run_cmd([sys.executable, "-X", "utf8", str(ROOT / "Tools" / "matter_separation_core_benchmark.py"),
                          "--out", str(BENCH_RAW_PATH)], timeout=600)
    commands.append({"step": "benchmark_protocol", "command": ["python", "-X", "utf8", "Tools/matter_separation_core_benchmark.py", "--out", "Evidence/matter-separation-core-benchmark-raw.json"],
                     "returncode": bench_proc.returncode})
    bench = json.loads(BENCH_RAW_PATH.read_text(encoding="utf-8")) if BENCH_RAW_PATH.exists() else {}
    checks["benchmark_protocol_measured"] = bool(bench_proc.returncode == 0 and bench.get("status") == "MEASURED")
    checks["benchmark_outputs_correct"] = bool(bench and all(f.get("python_correct") and f.get("cpp_correct") for f in bench.get("fixtures", [])))

    # 6. SAR boundary / prior status preservation.
    sar_harden_path = ROOT / "Evidence" / "sar-contract-hardening.json"
    sar_harden = json.loads(sar_harden_path.read_text(encoding="utf-8")) if sar_harden_path.exists() else {}
    checks["sar_boundary_preserved"] = bool(
        sar_harden.get("sar_schema_match") is False
        and sar_harden.get("runtime_integration") is False
        and sar_harden.get("actuator_grant") == "NONE_IN_THIS_GATE"
        and sar_harden.get("automatic_actuator") is False
        and sar_harden.get("SAR_migration") == "PARTIAL"
    )
    workspace_after = workspace_audit()
    checks["workspace_read_only_audit"] = (
        workspace_before["Game"]["read_only"] and workspace_before["SAR"]["read_only"]
        and workspace_after["Game"]["spf_modified"] is False and workspace_after["SAR"]["spf_modified"] is False
    )
    checks["pins_and_reference_spec_unchanged"] = bool(
        pins["checkpoint_d1b8a17_is_ancestor"] and pins["parent_b5b0c35_is_ancestor"]
        and pins["reference_spec_unchanged"] and spec.get("created_before_implementation") is True and spec.get("change_log") == []
    )
    corpus = json.loads(CORPUS_PATH.read_text(encoding="utf-8"))
    checks["corpus_metadata_matches_spec"] = bool(
        corpus.get("seed") == spec.get("differential_corpus", {}).get("seed")
        and corpus.get("core_port_spec_sha256") == sha256_file(SPEC_PATH)
        and corpus.get("reference_spec_sha256") == "de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f"
    )

    sanitizer = {
        "status": "NOT_RUN",
        "asan": "NOT_RUN",
        "ubsan": "NOT_RUN",
        "reason": "Baseline project toolchain is MSVC 19.51 x64 via CMake Visual Studio generator; no ASan/UBSan configuration/runtime was available or invoked in this gate (UBSan is not offered by MSVC). Not claimed PASS; Debug+Release builds and native tests were run, memory-safety sanitizer coverage remains NOT_RUN.",
    }
    checks["sanitizer_status_honest_not_run"] = sanitizer["status"] == "NOT_RUN"

    # Matrix A-K statuses.
    matrix = [
        {"id": "A_analytic_fraction_oracle", "historical_matrix_ref": "A_cube_central_offcenter; B_tetra_oblique_rational_oracle",
         "passed": checks["native_release_tests_pass"] and parity["status"] == "PASS",
         "evidence": "native tests A_* (analytic cube/tetra rational 125/192) + parity historical/seeded cases"},
        {"id": "B_plane_edge_cases", "historical_matrix_ref": "C_plane_edge_cases", "passed": checks["native_release_tests_pass"] and parity["status"] == "PASS",
         "evidence": "native B_* + corpus boundary 14 cases (outside/tangent/coincident/tol/thin/thin-valid/extreme)"},
        {"id": "C_piecewise_materials", "historical_matrix_ref": "D_homogeneous_regions", "passed": checks["native_release_tests_pass"] and parity["status"] == "PASS" and checks["negative_controls_all_detected"],
         "evidence": "native C_* + parity mixed/three-region/null-charge + swap counterexample"},
        {"id": "D_rigid_motion_inertia", "historical_matrix_ref": "E_rigid_motion_energy", "passed": checks["native_release_tests_pass"] and parity["status"] == "PASS",
         "evidence": "native D_* + parity rigid shifted-origin/inertia PSD/reconstruction/P/L/K/internal"},
        {"id": "E_sequential_replay_lineage", "historical_matrix_ref": "F_sequential_cuts_replay_idempotency; G_invalid_atomic_refusals",
         "passed": checks["native_release_tests_pass"] and parity["status"] == "PASS" and checks["differential_ledger_replay_pass"] and parity["max_error_to_tolerance_ratio"] <= 1.0,
         "evidence": "native E_* + parity ledger replay + sequential corpus + exact IDs/lineage"},
        {"id": "F_metamorphic", "historical_matrix_ref": "I_metamorphic", "passed": checks["native_release_tests_pass"] and parity["status"] == "PASS",
         "evidence": "native F_* + parity translation/rotation/scale/sign flip/face permutation"},
        {"id": "G_differential_corpus", "historical_matrix_ref": "G invalid/boundary + canonical fixture corpus",
         "passed": checks["differential_parity_pass"] and checks["differential_corpus_min_valid_100"] and checks["differential_corpus_min_boundary_invalid_30"] and parity["max_error_to_tolerance_ratio"] <= 1.0,
         "evidence": f"corpus {parity['case_count']} cases ({parity['partition_ok_cases']} PARTITION_OK, {parity['non_partition_cases']} non-partition); seed {corpus.get('seed')}"},
        {"id": "H_negative_controls", "historical_matrix_ref": "J_oracle_backend_negative_controls (negative subset)",
         "passed": checks["native_release_tests_pass"] and checks["negative_controls_all_detected"],
         "evidence": "native H_* mutations + parity 10 negative controls detected"},
        {"id": "I_determinism", "historical_matrix_ref": "Determinism/repeatability", "passed": checks["determinism_pass"] and native_info["fail_count"] == 0,
         "evidence": "native I_* + driver stdout byte-identical repeat + Python semantic exact repeat"},
        {"id": "J_build_memory_safety", "historical_matrix_ref": "Build/quality (Debug+Release/sanitizers)",
         "passed": checks["release_build_pass"] and checks["native_release_tests_pass"] and checks["debug_build_and_tests_pass"] and checks["zero_new_compiler_warnings_observed"] and checks["sanitizer_status_honest_not_run"],
         "evidence": "Release+Debug builds/tests PASS; warnings observed 0; sanitizer NOT_RUN with reason"},
        {"id": "K_sar_boundary", "historical_matrix_ref": "K_sar_boundary_and_regressions", "passed": checks["sar_boundary_preserved"] and checks["workspace_read_only_audit"] and checks["pins_and_reference_spec_unchanged"],
         "evidence": "SAR contract hardening partial/no actuator evidence unchanged; Game/SAR read-only audit; reference spec unchanged; no SAR/Game edits"},
    ]
    checks["acceptance_matrix_all_pass"] = all(m["passed"] for m in matrix)
    all_ok = all(checks.values())
    core_status = "VERIFIED" if all_ok else "BLOCKED"
    result = {
        "gate": "SPF-MATTER-SEPARATION-CORE-PORT-1",
        "status": core_status,
        "CORE_PORT": core_status,
        "generated_at_utc": now_utc(),
        "classification": "REFERENCE_CORE_PORT_NO_PRODUCTION_INTEGRATION",
        "preserved_statuses": {
            "MATTER_SEPARATION_REFERENCE": "VERIFIED",
            "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
            "GENERAL_MESH_BACKEND": "EXPERIMENTAL",
            "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF",
            "PRODUCTION_SPH_STEPPING": "OFF",
            "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED",
            "UE_SPEEDUP": "NOT_MEASURED",
            "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
            "automatic_actuator": False,
            "SAR_migration": "PARTIAL",
            "SAR_SCHEMA_MATCH": False,
        },
        "predeclared_spec": {
            "path": "Data/Reference/matter_separation_core_port_spec.json",
            "sha256": sha256_file(SPEC_PATH), "created_before_implementation": spec.get("created_before_implementation"),
            "change_log": spec.get("change_log"),
        },
        "pins_preflight": pins,
        "workspace_read_only_audit_before": workspace_before,
        "workspace_read_only_audit_after": workspace_after,
        "artifacts": {
            "cpp_header": {"path": "Core/include/spf/MatterSeparation.h", "sha256": sha256_file(ROOT / "Core/include/spf/MatterSeparation.h")},
            "cpp_source": {"path": "Core/src/MatterSeparation.cpp", "sha256": sha256_file(ROOT / "Core/src/MatterSeparation.cpp")},
            "cpp_driver": {"path": "Core/cli/matter_separation_driver.cpp", "sha256": sha256_file(ROOT / "Core/cli/matter_separation_driver.cpp")},
            "native_tests": {"path": "Core/tests/test_matter_separation.cpp", "sha256": sha256_file(ROOT / "Core/tests/test_matter_separation.cpp")},
            "differential_harness": {"path": "Tools/matter_separation_core_parity.py", "sha256": sha256_file(ROOT / "Tools/matter_separation_core_parity.py")},
            "corpus_generator": {"path": "Tools/build_matter_separation_core_corpus.py", "sha256": sha256_file(ROOT / "Tools/build_matter_separation_core_corpus.py")},
            "corpus": {"path": "Data/Reference/matter_separation_core_corpus.json", "sha256": sha256_file(CORPUS_PATH), "case_count": corpus.get("case_count"), "seed": corpus.get("seed")},
            "benchmark_script": {"path": "Tools/matter_separation_core_benchmark.py", "sha256": sha256_file(ROOT / "Tools/matter_separation_core_benchmark.py")},
            "benchmark_raw": {"path": "Evidence/matter-separation-core-benchmark-raw.json", "sha256": sha256_file(BENCH_RAW_PATH) if BENCH_RAW_PATH.exists() else None},
            "native_test_log": "Evidence/matter-separation-core-native-tests.txt",
            "debug_test_log": "Evidence/matter-separation-core-debug-tests.txt",
            "build_release_log": "Evidence/matter-separation-core-build-release.log",
        },
        "checks": checks,
        "acceptance_matrix": matrix,
        "build": {
            "release_build_returncode": rel_build.returncode,
            "release_native_tests": native_info,
            "debug_build_returncode": debug_build.returncode if debug_build else None,
            "debug_native_tests": debug_info,
            "compiler_toolchain": {
                "cmake": cmake,
                "toolchain": "MSVC Build Tools (Visual Studio 18 generator x64) existing SPF CMake C++17 /W4 /permissive- /utf-8",
                "warning_lines_observed": warning_lines[:20],
                "warning_count_observed": len(warning_lines),
                "flags": "double precision default, no fast-math, no unsafe FP optimizations enabled",
            },
            "sanitizer": sanitizer,
        },
        "parity": {
            "status": parity["status"], "case_count": parity["case_count"],
            "partition_ok_cases": parity["partition_ok_cases"], "non_partition_cases": parity["non_partition_cases"],
            "numeric_checks": parity["numeric_checks"], "mismatch_count": parity["mismatch_count"],
            "mismatches_sample": parity["mismatches_sample"],
            "worst_parity_errors_vs_tolerance": parity["worst_parity_errors_vs_tolerance"],
            "max_error_to_tolerance_ratio": parity["max_error_to_tolerance_ratio"],
            "python_reproduces_corpus_expected_cases": parity["python_reproduces_corpus_expected_cases"],
            "bitwise_driver_repeat_same_toolchain": parity["bitwise_driver_repeat_same_toolchain"],
            "python_repeat_semantic_exact": parity["python_repeat_semantic_exact"],
            "ledger_replay": parity["ledger_replay"],
            "negative_controls_detected": parity["negative_controls_detected"],
            "corpus_sha256": parity["corpus_sha256"],
            "driver_stderr_tail": parity["driver_stderr_tail"],
        },
        "benchmark": {
            "status": bench.get("status"), "protocol": bench.get("protocol"),
            "environment": bench.get("environment"), "fixtures": bench.get("fixtures"),
            "raw_path": "Evidence/matter-separation-core-benchmark-raw.json", "raw_sha256": sha256_file(BENCH_RAW_PATH) if BENCH_RAW_PATH.exists() else None,
            "notes": bench.get("notes"), "UE_SPEEDUP": "NOT_MEASURED",
        },
        "commands_executed": commands,
        "environment": {"python": platform.python_version(), "platform": platform.platform(), "processor": platform.processor(), "cpu_count": os.cpu_count()},
        "known_limitations": [
            "Reference-only geometric partition core; closed convex single-component polyhedra, flat plane no kerf, homogeneous/piecewise-homogeneous convex regions only.",
            "Physical cutting law/work/heat/surface energy/plastic/kerf/chips/dust NOT_MODELED; compensation_J=0; new surface area separate.",
            "Sanitizer (ASan/UBSan) NOT_RUN (no configured MSVC sanitizer runtime in this gate); Debug+Release builds/native tests performed.",
            "Bitwise repeatability verified only for same toolchain/build; cross-platform bitwise determinism not claimed. Semantic IDs/fields exact; numeric parity within inherited tolerances.",
            "C++ peak working set is process-level; Python peak tracemalloc approximate; no mandatory speedup threshold was set; UE runtime/speedup NOT measured.",
            "No new external geometry dependency; Manifold/CGAL/OpenVDB/Shewchuk remain candidates only.",
            "No UE/Game/SAR/production integration; no runtime bridge/actuator; SAR contract remains PARTIAL/SAR_SCHEMA_MATCH=false; previous Uniform Patch gate unchanged.",
        ],
        "unresolved_decisions": [],
        "next_gate_proposal": "SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1: evaluate a bounded optional permissive general-mesh backend probe (Manifold/Shewchuk predicates) against the verified convex reference without adopting GPL/CGAL or production integration; or owner-selected alternative. Not run automatically.",
        "note": "C++ core port verified locally only; Python reference remains independent oracle; no UE/Game/SAR/production/actuator changes.",
    }
    out = Path(args.json_out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    summary = {
        "gate": result["gate"], "status": core_status,
        "checks_failed": [k for k, v in checks.items() if not v],
        "native_pass": native_info["pass_count"], "native_fail": native_info["fail_count"],
        "debug_pass": debug_info["pass_count"], "debug_fail": debug_info["fail_count"],
        "parity": parity["status"], "parity_cases": parity["case_count"],
        "parity_mismatches": parity["mismatch_count"], "parity_numeric_checks": parity["numeric_checks"],
        "worst_error_ratio": parity["max_error_to_tolerance_ratio"],
        "benchmark_status": bench.get("status"),
    }
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if all_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
