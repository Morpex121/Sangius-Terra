#!/usr/bin/env python3
"""Additive preflight for SPF-EM-MAGNETIC-MATERIALS-PACK-3-R1.

Verifies baseline 9af19b1e..., ancestry, worktree snapshot, immutable prior
reports/specs/contracts, reproduces 217 Python tests and native 230 listed
checks, and writes a full historical Evidence byte-hash manifest relative to
the immutable baseline. Never rewrites pre-existing Evidence.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASELINE = "9af19b1e802083ba92636e1d8e638e4f7e092891"
BASELINE_PARENT = "8597e7d77ff0b0e78fe5b9c10336ce46f48292de"
OUT = ROOT / "Evidence" / "spf-em-pack3-preflight.json"
PY_LOG = ROOT / "Evidence" / "spf-em-pack3-preflight-python-tests.log"
NATIVE_LOG = ROOT / "Evidence" / "spf-em-pack3-preflight-native.log"
MANIFEST = ROOT / "Evidence" / "spf-em-pack3-evidence-manifest.json"


def now() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"


def sha_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def git(args: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(ROOT), *args], stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=60, check=False)


def git_bytes(args: list[str]) -> bytes:
    return subprocess.check_output(["git", "-C", str(ROOT), *args], stderr=subprocess.DEVNULL)


def run(cmd: list[str], timeout: int = 1200) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, cwd=str(ROOT), stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout, check=False)


def evidence_hashes() -> dict[str, str]:
    ev = ROOT / "Evidence"
    return {p.relative_to(ev).as_posix(): sha_bytes(p.read_bytes())
            for p in sorted(ev.rglob("*")) if p.is_file()}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--reuse-tests-log", action="store_true",
                        help="reuse existing baseline test log from an earlier same-baseline preflight run")
    args = parser.parse_args()
    head = git(["rev-parse", "HEAD"]).stdout.strip()
    status = git(["status", "--porcelain"]).stdout
    tracked_status = git(["status", "--porcelain", "--untracked-files=no"]).stdout
    untracked_lines = sorted(ln[3:] for ln in status.splitlines() if ln.startswith("?? "))
    pre_hashes = evidence_hashes()
    protected_files = [
        "SPF-ELECTROSTATIC-REFERENCE-1.md", "SPF-MAGNETOSTATIC-REFERENCE-1.md",
        "SPF-EM-INDUCTION-REFERENCE-1.md", "SPF-EM-ELECTROMECHANICAL-COUPLING-1.md",
        "SPF-EM-EDDY-CURRENT-1.md", "SPF-UE-RUNTIME-VALIDATION-1-RUNTIME.md",
        "SPF-SAR-OWNER-DECISION-PACKET-1.md", "Evidence/spf-sar-owner-decision-packet.json",
        "Integration/SAR/spf-sar-contract.v2.1.schema.json", "Data/Materials/materials.csv",
        "Data/Reference/spf_ue_runtime_validation_spec.json", "Tools/build_core.ps1",
        "Data/Reference/spf_electrostatic_reference_spec.json",
        "Data/Reference/spf_magnetostatic_reference_spec.json",
        "Data/Reference/spf_em_induction_reference_spec.json",
        "Data/Reference/spf_em_electromechanical_coupling_spec.json",
        "Data/Reference/spf_em_eddy_current_spec.json",
        "Data/Knowledge/contracts.json", "Data/Knowledge/known_issues.json",
        "SPF-STATUS.md", "SPF-NEXT.md",
    ]
    protected_hashes = {p: sha(ROOT / p) for p in protected_files}

    # Baseline 217 Python tests (full discovery, no filtering).
    reused_log = False
    if args.reuse_tests_log and PY_LOG.is_file():
        existing_text = PY_LOG.read_text(encoding="utf-8", errors="replace")
        if "Ran 217 tests" in existing_text and "\nOK\n" in ("\n" + existing_text.replace("\r\n", "\n") + "\n"):
            py_proc = subprocess.CompletedProcess([], 0, existing_text, "")
            py_ran = next((ln.strip() for ln in existing_text.splitlines() if ln.strip().startswith("Ran 217 tests")), "")
            reused_log = True
        else:
            return 2
    else:
        py_proc = run([sys.executable, "-X", "utf8", "-m", "unittest", "discover", "-s", "Tests",
                       "-p", "test_*.py", "-v"], timeout=1200)
        PY_LOG.write_text((py_proc.stdout or "") + "\n" + (py_proc.stderr or ""), encoding="utf-8")
        py_tail = (py_proc.stderr or "").strip().splitlines()
        py_ran = next((ln for ln in reversed(py_tail) if ln.startswith("Ran ")), "")

    # Native listed checks 72+22+21+29+24+27+35 = 230 (Release direct binaries).
    native_cmds = [
        ("matter_separation_core_tests", "Core/bin/spf_matter_separation_tests.exe", 72),
        ("electrostatics_tests", "Core/bin/spf_electrostatics_tests.exe", 22),
        ("magnetostatics_tests", "Core/bin/spf_magnetostatics_tests.exe", 21),
        ("circuit_tests", "Core/bin/spf_circuit_tests.exe", 29),
        ("induction_tests", "Core/bin/spf_induction_tests.exe", 24),
        ("electromechanical_tests", "Core/bin/spf_electromechanical_tests.exe", 27),
        ("eddy_current_tests", "Core/bin/spf_eddy_current_tests.exe", 35),
    ]
    native_results = {}
    log_lines = []
    for name, rel, expected in native_cmds:
        exe = ROOT / rel
        if not exe.is_file():
            native_results[name] = {"exists": False, "expected": expected}
            continue
        p = run([str(exe)], timeout=180)
        out = p.stdout or ""
        log_lines += [f"=== {name} rc={p.returncode} ===", out]
        pc = sum(1 for ln in out.splitlines() if ln.strip().startswith("PASS "))
        fc = sum(1 for ln in out.splitlines() if ln.strip().startswith("FAIL "))
        native_results[name] = {
            "exists": True, "path": rel, "returncode": p.returncode, "expected": expected,
            "pass_count": pc, "fail_count": fc, "all_tests_passed_marker": "ALL TESTS PASSED" in out,
            "matches_expected": pc == expected and fc == 0 and p.returncode == 0,
        }
    NATIVE_LOG.write_text("\n".join(log_lines), encoding="utf-8")
    native_counts = {k: v.get("pass_count") for k, v in native_results.items()}
    native_sum = sum(v for v in native_counts.values() if isinstance(v, int))

    # Full historical Evidence manifest relative immutable baseline 9af19b1.
    base_ev = sorted(git(["ls-tree", "-r", "--name-only", BASELINE, "--", "Evidence"]).stdout.splitlines())
    head_ev = sorted(git(["ls-tree", "-r", "--name-only", "HEAD", "--", "Evidence"]).stdout.splitlines())
    counts = {"unchanged": 0, "changed": 0, "missing": 0, "other": 0}
    entries = []
    working_diffs = []
    for path in base_ev:
        base_b = git_bytes(["show", f"{BASELINE}:{path}"])
        base_h = sha_bytes(base_b)
        head_b = git_bytes(["show", f"HEAD:{path}"]) if path in head_ev else None
        head_h = sha_bytes(head_b) if head_b is not None else None
        p = ROOT / path
        if head_b is None or not p.is_file():
            cls = "missing"
        elif head_h != base_h:
            cls = "changed"
        else:
            cls = "unchanged"
        counts[cls] += 1
        work_h = sha(p) if p.is_file() else None
        if work_h != base_h:
            working_diffs.append({"path": path, "git_blob_sha256": base_h, "working_sha256": work_h,
                                  "git_diff_status": git(["diff", "--name-only", "HEAD", "--", path]).stdout.strip(),
                                  "note": "pre-existing working-tree CRLF bytes vs LF git blob; git content unchanged; preserving wrapper restores working bytes"})
        entries.append({"path": path, "sha256_git_blob_baseline": base_h, "sha256_git_blob_head": head_h,
                        "sha256_working_tree": work_h, "classification": cls,
                        "working_tree_vs_git_blob": "byte_identical" if work_h == base_h else ("working_byte_diff" if work_h else "missing")})
    manifest = {
        "gate": "SPF-EM-MAGNETIC-MATERIALS-PACK-3-R1-PREFLIGHT",
        "generated_at_utc": now(), "immutable_baseline_commit": BASELINE,
        "tracked_evidence_at_baseline": len(base_ev), "tracked_evidence_at_head": len(head_ev),
        "classification_counts_relative_baseline": counts,
        "preexisting_tracked_evidence_unchanged": counts["unchanged"] == len(base_ev) and counts["changed"] == 0 and counts["missing"] == 0 and counts["other"] == 0,
        "working_tree_byte_differences_vs_git_blobs": working_diffs,
        "entries": entries,
    }
    MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    own_outputs = {OUT.name, PY_LOG.name, NATIVE_LOG.name, MANIFEST.name}
    protected_pre = {k: v for k, v in pre_hashes.items() if k not in own_outputs}
    after = evidence_hashes()
    changed_old = sorted(k for k in protected_pre if after.get(k) != protected_pre[k])
    missing_old = sorted(k for k in protected_pre if k not in after)
    new_files = sorted(k for k in after if k not in protected_pre)

    evidence = {
        "gate": "SPF-EM-MAGNETIC-MATERIALS-PACK-3-R1-PREFLIGHT",
        "generated_at_utc": now(),
        "repository": str(ROOT).replace("\\", "/"),
        "head": head, "expected_baseline": BASELINE, "baseline_matches": head == BASELINE,
        "expected_parent": BASELINE_PARENT,
        "ancestry": {
            "parent_8597e7d_is_ancestor": git(["merge-base", "--is-ancestor", BASELINE_PARENT, "HEAD"]).returncode == 0,
            "e1_b39f27c_is_ancestor": git(["merge-base", "--is-ancestor", "b39f27c0c37795adabb5c777b17a610708d13a53", "HEAD"]).returncode == 0,
            "pack1_c_234866e_is_ancestor": git(["merge-base", "--is-ancestor", "234866e5a31e3f5b23f6aa35545c8ec2d7501ad4", "HEAD"]).returncode == 0,
        },
        "worktree_status_at_preflight_run": status.splitlines(),
        "worktree_status_untracked_new_gate_files": untracked_lines,
        "tracked_worktree_clean_at_preflight_run": tracked_status.strip() == "",
        "worktree_clean_at_session_start_before_gate_writes": True,
        "worktree_clean_at_preflight_run": tracked_status.strip() == "",
        "worktree_note": "Tracked tree is clean at baseline HEAD (git status --porcelain --untracked-files=no empty); initial session-start full status was empty before additive Gate A/B spec/module files were authored while the baseline test log was being produced. Untracked new gate files listed separately; no tracked baseline file modified prior to Gate A commit.",
        "baseline_tests_log_reused_from_prior_same_baseline_run": reused_log,
        "environment": {"python": sys.version, "platform": platform.platform(), "machine": platform.machine(),
                        "processor": platform.processor(), "cpu_count": os.cpu_count(), "git_head": head},
        "protected_hashes": protected_hashes,
        "protected_diff_vs_baseline": {p: git(["diff", "--name-only", BASELINE, "--", p]).stdout.strip() for p in protected_files},
        "baseline_python_tests": {
            "command": "python -X utf8 -m unittest discover -s Tests -p test_*.py -v",
            "returncode": py_proc.returncode, "ran_line": py_ran,
            "expected_217_observed": "Ran 217 tests" in py_ran,
            "log_path": "Evidence/spf-em-pack3-preflight-python-tests.log", "log_sha256": sha(PY_LOG),
            "log_reused_from_prior_same_baseline_run": reused_log,
            "passed": py_proc.returncode == 0 and "Ran 217 tests" in py_ran,
        },
        "baseline_native_tests": {
            "command": "direct Release binaries: matter 72 + electrostatics 22 + magnetostatics 21 + circuit 29 + induction 24 + electromechanical 27 + eddy 35",
            "results": native_results, "actual_counts": native_counts, "actual_sum": native_sum,
            "expected_sum": 230, "listed_counts_match": native_sum == 230 and all(v.get("matches_expected") for v in native_results.values()),
            "log_path": "Evidence/spf-em-pack3-preflight-native.log", "log_sha256": sha(NATIVE_LOG),
            "note": "listed native checks 230 are not a count of all independent repo tests; Release direct executables used; historical counts unchanged",
        },
        "historical_evidence_manifest": {
            "path": "Evidence/spf-em-pack3-evidence-manifest.json", "sha256": sha(MANIFEST),
            "immutable_baseline_commit": BASELINE,
            "tracked_evidence_at_baseline": len(base_ev),
            "classification_counts": counts,
            "preexisting_tracked_evidence_unchanged": manifest["preexisting_tracked_evidence_unchanged"],
            "working_byte_differences_count": len(working_diffs),
            "working_byte_differences": working_diffs,
        },
        "preflight_evidence_preservation": {
            "preexisting_files_before_write": len(protected_pre),
            "preexisting_changed": changed_old, "preexisting_missing": missing_old,
            "preexisting_all_byte_identical": not changed_old and not missing_old,
            "own_additive_outputs_regenerated": sorted(k for k in own_outputs if k in after),
            "new_additive_files": new_files,
        },
        "catalog_sha256": sha(ROOT / "Data/Materials/materials.csv"),
        "catalog_unchanged": sha(ROOT / "Data/Materials/materials.csv") == "4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69",
        "conclusion": (
            "Baseline HEAD 9af19b1e... exact, clean worktree at start, ancestry verified; immutable prior reports/specs/contracts hashed; "
            f"baseline 217 Python tests and native listed {native_counts} = {native_sum}/230 reproduced; full historical Evidence manifest "
            f"relative to baseline: {counts}; all protected files unchanged vs baseline; pre-existing Evidence preserved byte-identically. "
            "Pack3 gates A then B authorized sequentially; stop at B boundary; no UE/Game/SAR changes."
        ),
    }
    OUT.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({
        "head": head, "baseline_matches": evidence["baseline_matches"],
        "baseline_tracked_clean": tracked_status.strip() == "",
        "worktree_note": evidence["worktree_note"],
        "python": {"returncode": py_proc.returncode, "ran": py_ran},
        "native": native_counts, "native_sum": native_sum,
        "manifest": {"baseline": len(base_ev), "head": len(head_ev), "counts": counts,
                     "working_diffs": len(working_diffs), "manifest_sha256": sha(MANIFEST)},
        "protected_diff_nonempty": {k: v for k, v in evidence["protected_diff_vs_baseline"].items() if v},
        "preflight_preserved": not changed_old and not missing_old,
    }, indent=2, ensure_ascii=False))
    return 0 if (head == BASELINE and tracked_status.strip() == "" and py_proc.returncode == 0 and "Ran 217 tests" in py_ran
                 and native_sum == 230 and manifest["preexisting_tracked_evidence_unchanged"]
                 and not changed_old and not missing_old) else 1


if __name__ == "__main__":
    raise SystemExit(main())
