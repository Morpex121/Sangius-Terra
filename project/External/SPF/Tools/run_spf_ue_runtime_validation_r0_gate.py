#!/usr/bin/env python3
"""R0 limited-scope ratification preflight for SPF-UE-RUNTIME-VALIDATION-1.

Verifies exact pinned adoption commit/spec/evidence/artifacts and bounded scope;
writes Evidence/spf-ue-runtime-validation-r0-ratification.json. No UE build/run.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ADOPTION_COMMIT = "4ccfd92a27baabb7b06f8727b4ebc393cb555c4f"
PARENT_COMMIT = "24e374c61c820c9981347816f2cad64aa5a8f73e"
ANCESTOR_COMMIT = "1ab0891f5d283de2558ee5433e92333a82b0bde7"
ADOPTION_SPEC = ROOT / "Data/Reference/matter_separation_backend_homogeneous_adoption_spec.json"
ADOPTION_EVIDENCE = ROOT / "Evidence/matter-separation-backend-homogeneous-adoption.json"
ADOPTION_ISSUES = ROOT / "Evidence/matter-separation-backend-adoption-issues.json"
ADOPTION_BUILD = ROOT / "Evidence/matter-separation-backend-adoption-build.json"
ADOPTION_SAN = ROOT / "Evidence/matter-separation-backend-sanitizers.json"
ADOPTION_BENCH = ROOT / "Evidence/matter-separation-backend-adoption-benchmark-raw.json"
OUT_DEFAULT = ROOT / "Evidence/spf-ue-runtime-validation-r0-ratification.json"


def sha(p: Path) -> str | None:
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else None


def git(args: list[str], cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=60)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(OUT_DEFAULT))
    args = ap.parse_args()
    head = git(["rev-parse", "HEAD"]).stdout.strip()
    parent_of_head = git(["rev-parse", f"{head}^"]).stdout.strip() if head else ""
    branch = git(["rev-parse", "--abbrev-ref", "HEAD"]).stdout.strip()
    status = [ln for ln in git(["status", "--porcelain"]).stdout.splitlines() if ln.strip()]
    tracked_clean = git(["diff", "--quiet"]).returncode == 0 and git(["diff", "--cached", "--quiet"]).returncode == 0
    allowed_r0_untracked_prefixes = (
        "?? Evidence/spf-ue-runtime-validation-",
        "?? Tools/run_spf_ue_runtime_validation_r0_gate.py",
    )
    untracked_own_only = all(ln.startswith(allowed_r0_untracked_prefixes) for ln in status)
    ancestor_ok = git(["merge-base", "--is-ancestor", ANCESTOR_COMMIT, "HEAD"]).returncode == 0
    parent_ancestor_ok = git(["merge-base", "--is-ancestor", PARENT_COMMIT, "HEAD"]).returncode == 0
    pin_ok = git(["rev-parse", "spf-sar-contract-v2.1^{commit}"]).stdout.strip() == "433341086bc3736dafd903958c085bda9c60a774"
    spec = json.loads(ADOPTION_SPEC.read_text(encoding="utf-8"))
    ev = json.loads(ADOPTION_EVIDENCE.read_text(encoding="utf-8"))
    issues = json.loads(ADOPTION_ISSUES.read_text(encoding="utf-8")) if ADOPTION_ISSUES.exists() else {}
    # Verify committed provenance hashes vs current files.
    artifact_hashes = ev.get("artifact_hashes", {})
    file_map = {
        "adoption_spec": ADOPTION_SPEC,
        "public_header": ROOT / "Core/include/spf/MatterSeparationBackend.h",
        "backend_cpp": ROOT / "Core/src/MatterSeparationBackend.cpp",
        "driver_cpp": ROOT / "Core/cli/matter_separation_backend_driver.cpp",
        "cpp_tests": ROOT / "Core/tests/test_matter_separation_backend.cpp",
        "core_cmake": ROOT / "Core/CMakeLists.txt",
        "python_boundary": ROOT / "Core/python/spf/matter_separation_boundary.py",
        "optional_build_script": ROOT / "Tools/build_matter_separation_backend_optional.py",
        "sanitizer_script": ROOT / "Tools/run_matter_separation_backend_sanitizers.py",
        "adoption_benchmark_script": ROOT / "Tools/matter_separation_backend_adoption_benchmark.py",
        "core_benchmark_script": ROOT / "Tools/matter_separation_core_benchmark.py",
        "issues": ADOPTION_ISSUES,
        "benchmark_raw": ADOPTION_BENCH,
        "build_evidence": ADOPTION_BUILD,
        "sanitizer_evidence": ADOPTION_SAN,
    }
    # Correct python boundary file path key (actual module)
    file_map["python_boundary"] = ROOT / "Core/python/spf/matter_separation_backend_boundary.py"
    hashes = {}
    for key, p in file_map.items():
        expected = artifact_hashes.get(key)
        actual = sha(p)
        hashes[key] = {"path": str(p.relative_to(ROOT)).replace("\\", "/"), "expected": expected, "actual": actual,
                       "match": bool(expected and actual == expected)}
    # Dependency pins/cache verification (read-only).
    dep = ev.get("dependency", {})
    dep_pins = spec["dependency_pins"]["manifold"]
    cache = Path(dep_pins["cache_dir_expected"])
    dep_files = {
        "archive": cache / "manifold-v4.0.0.tar.gz",
        "source_license": cache / "source/LICENSE",
        "source_authors": cache / "source/AUTHORS",
    }
    dep_hash_checks = {
        "archive": sha(dep_files["archive"]) == dep_pins["archive_sha256"],
        "source_license": sha(dep_files["source_license"]) == dep_pins["license_sha256_lf"],
        "source_authors": sha(dep_files["source_authors"]) == dep_pins["authors_sha256_lf"],
    }
    # Baseline tests logs (must be present and pass).
    py_log = ROOT / "Evidence/spf-ue-runtime-validation-baseline-python-tests.log"
    rel_log = ROOT / "Evidence/spf-ue-runtime-validation-baseline-native-release.log"
    dbg_log = ROOT / "Evidence/spf-ue-runtime-validation-baseline-native-debug.log"
    py_txt = py_log.read_text(encoding="utf-8", errors="replace") if py_log.exists() else ""
    rel_txt = rel_log.read_text(encoding="utf-8", errors="replace") if rel_log.exists() else ""
    dbg_txt = dbg_log.read_text(encoding="utf-8", errors="replace") if dbg_log.exists() else ""
    baseline = {
        "python_reported": {"log": "Evidence/spf-ue-runtime-validation-baseline-python-tests.log", "sha256": sha(py_log),
                            "ran_181_ok": "Ran 181 tests" in py_txt and "\nOK" in py_txt},
        "native_release": {"log": "Evidence/spf-ue-runtime-validation-baseline-native-release.log", "sha256": sha(rel_log),
                           "pass_72": "SUMMARY passes=72 failures=0" in rel_txt and "ALL TESTS PASSED" in rel_txt},
        "native_debug": {"log": "Evidence/spf-ue-runtime-validation-baseline-native-debug.log", "sha256": sha(dbg_log),
                         "pass_72": "SUMMARY passes=72 failures=0" in dbg_txt and "ALL TESTS PASSED" in dbg_txt},
    }
    # Read-only neighbor observations.
    neighbors = {}
    for label, p in (("Game", Path("C:/Users/Hasee/Desktop/projekt/Game")),
                     ("SAR", Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")),
                     ("WMS", Path("C:/Users/Hasee/Desktop/projekt/WMS"))):
        rec = {"path": str(p).replace("\\", "/"), "exists": p.exists(), "read_only": True}
        if p.exists():
            rec["head"] = git(["rev-parse", "HEAD"], p).stdout.strip() or None
            st = git(["status", "--porcelain"], p)
            rec["dirty_entries"] = len([l for l in st.stdout.splitlines() if l.strip()]) if st.returncode == 0 else None
        neighbors[label] = rec
    # Environment (lightweight).
    ue_version_path = Path("C:/Program Files/Epic Games/UE_5.8/Engine/Build/Build.version")
    ue_version = json.loads(ue_version_path.read_text(encoding="utf-8")) if ue_version_path.exists() else None
    checks = {
        "head_exact_pin": head == ADOPTION_COMMIT,
        "parent_exact": parent_of_head == PARENT_COMMIT,
        "required_ancestors": bool(ancestor_ok and parent_ancestor_ok),
        "worktree_clean_base": bool(tracked_clean and untracked_own_only),
        "sar_pin_unchanged": pin_ok,
        "spec_predeclared_immutable": spec.get("created_before_implementation") is True and spec.get("change_log") == [],
        "adoption_evidence_ready": ev.get("status") == "BACKEND_HOMOGENEOUS_ADOPTION_READY_LOCAL" and not ev.get("checks_failed") and all(ev.get("checks", {}).values()),
        "adoption_scope_matches_ratification_limits": (
            ev.get("preserved_statuses", {}).get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
            and ev.get("preserved_statuses", {}).get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
            and ev.get("preserved_statuses", {}).get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
            and ev.get("preserved_statuses", {}).get("PRODUCTION_SPH_STEPPING") == "OFF"
            and ev.get("preserved_statuses", {}).get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
            and ev.get("preserved_statuses", {}).get("automatic_actuator") is False
            and ev.get("preserved_statuses", {}).get("SAR_migration") == "PARTIAL"
            and ev.get("preserved_statuses", {}).get("SAR_SCHEMA_MATCH") is False
            and ev.get("preserved_statuses", {}).get("runtime_integration") is False
            and spec["optional_build_contract"]["default"] == "OFF"
        ),
        "artifact_hashes_match_evidence": all(h["match"] for h in hashes.values()),
        "dependency_cache_pins_verified": all(dep_hash_checks.values()),
        "baseline_181_python_tests_pass": baseline["python_reported"]["ran_181_ok"],
        "baseline_72_native_release_pass": baseline["native_release"]["pass_72"],
        "baseline_72_native_debug_pass": baseline["native_debug"]["pass_72"],
        "issue_ledger_6_items": len(issues.get("issues", [])) == 6,
        "no_ue_heavy_action_in_r0": True,
    }
    ready = all(checks.values())
    out = {
        "gate": "SPF-UE-RUNTIME-VALIDATION-1-R0-RATIFICATION",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "status": "R0_SCOPE_RATIFIED_LOCAL" if ready else "BLOCKED_RATIFICATION",
        "authorized_input": {"file": "C:/Users/Hasee/AppData/Local/Temp/opencode/uploads/d75cbfad-5e1d-45b8-8dad-7eda3367197a/SPF-UE-RUNTIME-VALIDATION-1-R1.txt",
                             "sha256": sha(Path("C:/Users/Hasee/AppData/Local/Temp/opencode/uploads/d75cbfad-5e1d-45b8-8dad-7eda3367197a/SPF-UE-RUNTIME-VALIDATION-1-R1.txt"))},
        "baseline": {"head": head, "branch": branch, "parent": parent_of_head, "worktree_entries": status,
                     "expected_commit": ADOPTION_COMMIT, "parent_expected": PARENT_COMMIT, "required_ancestor": ANCESTOR_COMMIT,
                     "ancestor_is_ancestor": ancestor_ok, "spf_sar_2_1_pin": "433341086bc3736dafd903958c085bda9c60a774",
                     "spf_sar_2_1_pin_unchanged": pin_ok, "NEW_SPF_PIN": None},
        "ratified_scope": {
            "adoption_spec_sha256": sha(ADOPTION_SPEC), "adoption_evidence_sha256": sha(ADOPTION_EVIDENCE),
            "geometry": "closed valid oriented general triangle mesh within predeclared budgets (from pinned adoption spec); convex single-component fast path unchanged; convex piecewise scope preserved",
            "physical": "homogeneous constant-state rigid material only, flat plane no kerf, compensation_J=0, PHYSICAL_CUTTING_LAW=NOT_MODELED; geometry adapter + SPF boundary physical transfer",
            "heterogeneous_nonconvex_physical": "NOT ratified; remains explicitly REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN",
            "backend_policy": "default OFF; offline; pinned verified local cache only; no vendored mandatory dependency; no CGAL/GPL",
            "ratified_for": "isolated UE test-only harness R1 only; not production activation; GENERAL_MESH_BACKEND remains EXPERIMENTAL outside bounded scope",
            "production_integration": "NOT_STARTED_OFF", "production_sph_stepping": "OFF",
            "actuator_grant": "NONE_IN_THIS_GATE", "automatic_actuator": False,
            "sar_contract": "SPF-SAR-2.1 canonical pin unchanged; no normative publication/new pin; SAR remediation not run",
        },
        "artifact_hashes": hashes,
        "dependency_cache_hash_checks": dep_hash_checks,
        "baseline_reproduction": baseline,
        "neighbors_read_only": neighbors,
        "environment": {"ue_version": ue_version, "ue_build_version_path": str(ue_version_path).replace("\\", "/"),
                        "gpu": [{"name": "NVIDIA GeForce RTX 3060 Laptop GPU", "driver": "32.0.16.2147", "reported_adapter_ram_bytes": 4293918720},
                                {"name": "Intel(R) UHD Graphics", "driver": "27.20.100.9365", "reported_adapter_ram_bytes": 1073741824}],
                        "note": "Win32_VideoController AdapterRAM is reported 4 GiB-class value; actual 6 GB VRAM not verified by heavier tool; record honestly."},
        "owner_slot_for_ue_heavy_work": {
            "allocated": False,
            "explicit_slot_required": True,
            "status": "BLOCKED_OWNER_SLOT",
            "note": "No explicit owner allocation of SPF-UE-Lab heavy build/UE Editor/PIE/D3D12/benchmark slot was provided; only light preparation is executed. Absence of foreign processes is not permission.",
        },
        "checks": checks, "checks_failed": [k for k, v in checks.items() if not v],
        "no_normative_change": True,
        "no_ue_build_or_run_performed": True,
    }
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": out["status"], "checks_failed": out["checks_failed"]}, indent=2))
    return 0 if ready else 1


if __name__ == "__main__":
    raise SystemExit(main())
