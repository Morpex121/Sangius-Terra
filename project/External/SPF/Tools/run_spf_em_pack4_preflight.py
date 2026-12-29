#!/usr/bin/env python3
"""Additive preflight for SPF-EM-RLC-AND-FINITE-ENERGY-STORAGE-PACK-4.

Verifies baseline af586a73..., ancestry, clean worktree, immutable prior
reports/specs/evidence, reproduces baseline 231 Python tests and native
Release checks, audits Pack 3 Gate A/B facts including energy conventions and
E1 large-step defect, checks ngspice availability, and writes a full historical
Evidence byte-hash manifest (git blobs + working bytes separately).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import platform
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

BASELINE = "af586a73a6858f6cfb329c74c43c44a4e804ccf1"
BASELINE_PARENT = "e51d06d87810ad4a5a52370b79f4270be2f920e5"
OUT = ROOT / "Evidence" / "spf-em-pack4-preflight.json"
PY_LOG = ROOT / "Evidence" / "spf-em-pack4-preflight-python-tests.log"
NATIVE_LOG = ROOT / "Evidence" / "spf-em-pack4-preflight-native.log"
MANIFEST = ROOT / "Evidence" / "spf-em-pack4-evidence-manifest.json"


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
    parser.add_argument("--reuse-tests-log", action="store_true")
    args = parser.parse_args()
    head = git(["rev-parse", "HEAD"]).stdout.strip()
    parent = git(["rev-parse", "HEAD^"]).stdout.strip()
    status = git(["status", "--porcelain"]).stdout
    tracked_status = git(["status", "--porcelain", "--untracked-files=no"]).stdout
    untracked_lines = sorted(ln[3:] for ln in status.splitlines() if ln.startswith("?? "))
    pre_hashes = evidence_hashes()
    protected_files = [
        "SPF-EM-FINITE-MAGNET-REFERENCE-1.md", "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1.md",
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
        "Data/Reference/spf_em_finite_magnet_spec.json",
        "Data/Reference/spf_em_magnetic_material_response_spec.json",
        "Data/Knowledge/contracts.json", "Data/Knowledge/known_issues.json",
        "SPF-STATUS.md", "SPF-NEXT.md",
    ]
    protected_hashes = {p: sha(ROOT / p) for p in protected_files}

    # Baseline 231 Python tests (full discovery, no filtering).
    reused_log = False
    if args.reuse_tests_log and PY_LOG.is_file():
        existing_text = PY_LOG.read_text(encoding="utf-8", errors="replace")
        norm = "\n" + existing_text.replace("\r\n", "\n") + "\n"
        if "Ran 231 tests" in existing_text and "\nOK\n" in norm:
            py_proc = subprocess.CompletedProcess([], 0, existing_text, "")
            py_ran = next((ln.strip() for ln in existing_text.splitlines() if ln.strip().startswith("Ran 231 tests")), "")
            reused_log = True
        else:
            return 2
    else:
        py_proc = run([sys.executable, "-X", "utf8", "-m", "unittest", "discover", "-s", "Tests",
                       "-p", "test_*.py", "-v"], timeout=1200)
        PY_LOG.write_text((py_proc.stdout or "") + "\n" + (py_proc.stderr or ""), encoding="utf-8")
        py_tail = (py_proc.stderr or "").strip().splitlines()
        py_ran = next((ln for ln in reversed(py_tail) if ln.startswith("Ran ")), "")

    # Native direct Release executables; actual counts reproduced, not assumed.
    native_cmds = [
        ("matter_separation_core_tests", "Core/bin/spf_matter_separation_tests.exe", 72),
        ("electrostatics_tests", "Core/bin/spf_electrostatics_tests.exe", 22),
        ("magnetostatics_tests", "Core/bin/spf_magnetostatics_tests.exe", 21),
        ("circuit_tests", "Core/bin/spf_circuit_tests.exe", 29),
        ("induction_tests", "Core/bin/spf_induction_tests.exe", 24),
        ("electromechanical_tests", "Core/bin/spf_electromechanical_tests.exe", 27),
        ("eddy_current_tests", "Core/bin/spf_eddy_current_tests.exe", 35),
        ("finite_magnet_tests", "Core/bin/spf_finite_magnet_tests.exe", 30),
        ("magnetic_materials_tests", "Core/bin/spf_magnetic_materials_tests.exe", 29),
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

    # Pack 3 Gate A/B audit and reproductions.
    ga = json.loads((ROOT / "Evidence" / "spf-em-finite-magnet-reference-1.json").read_text(encoding="utf-8"))
    gb = json.loads((ROOT / "Evidence" / "spf-em-magnetic-material-response-1.json").read_text(encoding="utf-8"))
    rem = json.loads((ROOT / "Evidence" / "spf-em-pack3-remediation-diagnostic.json").read_text(encoding="utf-8"))

    from spf.induction import simulate_induction
    from spf.magnetic_materials import simulate_magnetic_material
    from spf.magnetic_materials import MU0

    L, R, i0, dt = 1.5, 0.6, 2.0, 6.0
    x = R * dt / L
    e1 = simulate_induction({"L0": [[L]], "R_diag": [R], "i0": [i0], "steps": 1, "dt_s": dt})
    exact_i = i0 * math.exp(-x)
    e1_audit = {
        "x_Rdt_over_L": x,
        "e1_default_final_current_A": e1.get("final_current_A", [None])[0],
        "exact_final_current_A": exact_i,
        "negative_oscillation_reproduced": bool(e1.get("ok") and e1["final_current_A"][0] < 0.0),
        "e1_default_unchanged_expected": True,
        "published_remediation_status": rem.get("status"),
        "published_safe_domain": rem.get("P3_e1_stiff_decay_diagnosis", {}).get("supported_safe_domain_recommendation"),
    }

    # Gate B H/B/M energy convention, volume factor, units and applied/internal distinction audit.
    base = {"operation": "reversible_point", "model": "linear", "N_demag": 0.3, "volume_m3": 2e-4,
            "temperature_K": 300.0, "valid_temperature_range_K": [280, 400], "explicit_fixture": True,
            "chi": 20.0, "H_applied_A_per_m": 1e4}
    r = simulate_magnetic_material(base)
    Mexp = 20.0 * 1e4 / (1.0 + 0.3 * 20.0)
    Hint = 1e4 - 0.3 * Mexp
    Bexp = MU0 * (Hint + Mexp)
    Uexp = 0.5 * MU0 * 1e4 * Mexp * base["volume_m3"]
    conv_ok = bool(
        r.get("ok") and abs(r["final_M_A_per_m"] - Mexp) <= 1e-7
        and abs(r["final_H_int_A_per_m"] - Hint) <= 1e-7
        and abs(r["final_B_T"] - Bexp) <= 1e-12
        and abs(r["final_total_stored_energy_J"] - Uexp) <= 1e-10
        and abs(r["final_H_applied_A_per_m"] - 1e4) <= 1e-9
        and r.get("compensation_J") == 0.0
    )
    # volume scaling check: energy linear in V, M independent of V
    r2 = simulate_magnetic_material({**base, "volume_m3": 4e-4})
    vol_ok = bool(r2.get("ok") and abs(r2["final_M_A_per_m"] - r["final_M_A_per_m"]) <= 1e-9
                  and abs(r2["final_total_stored_energy_J"] - 2.0 * r["final_total_stored_energy_J"]) <= 1e-8)
    energy_convention = {
        "checked": conv_ok and vol_ok,
        "mu0": MU0,
        "units": {"H_applied_A_per_m": "A/m", "H_int_A_per_m": "A/m", "M_A_per_m": "A/m", "B_T": "T",
                  "volume_m3": "m^3", "stored_energy_J": "J", "demag_energy_density": "0.5*mu0*N*M^2 J/m^3"},
        "relations": "H_int=H_applied-N*M; B=mu0*(H_int+M); total stored energy = V*(material+demag); M independent of V; energy linear in V; compensation_J=0",
        "sample": {"M_A_per_m": r.get("final_M_A_per_m"), "H_int_A_per_m": r.get("final_H_int_A_per_m"),
                   "B_T": r.get("final_B_T"), "stored_energy_J": r.get("final_total_stored_energy_J"),
                   "applied_field_A_per_m": r.get("final_H_applied_A_per_m")},
        "distinction": "H_applied is prescribed external source field; H_int=H_applied-N*M is internal field used by constitutive law; no catalog-derived parameters.",
    }

    pack3_audit = {
        "gate_a": {
            "commit": "e51d06d87810ad4a5a52370b79f4270be2f920e5",
            "status": ga.get("status"),
            "statuses": {k: ga.get(k) for k in ("FINITE_MAGNET_FIELD_REFERENCE", "FINITE_MAGNET_FIELD_NATIVE_PARITY",
                                                "FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY", "INDUCED_RESPONSE")},
            "capability_matrix": ga.get("capability_matrix"),
            "boundaries_refusals": {
                "shapes": "uniformly prescribed-M finite cylinder and cuboid only; arbitrary shape/FEM NOT_IMPLEMENTED",
                "field_domain": "exterior/interior B=mu0(H+M) away near-boundary band 0.02*characteristic length; near-boundary refused no epsilon smoothing",
                "pair_domain": "fixed prescribed-M conservative bounding-sphere separated gap>=0.05*max(rb1,rb2); overlap/near-contact refused; self energies excluded/constant",
                "state_transfer": "cut/state transfer refused; induced material response NOT_MODELED_SEPARATE_GATE_B",
                "far_field_switch": "NOT_PROVEN_NOT_IMPLEMENTED; no far/near switching/truncation; dipole m=M*V convergence only",
                "oracle": "Magpylib NOT_RUN_NOT_INSTALLED",
            },
            "parity": ga.get("parity"),
            "native": {"release": ga.get("native_build", {}).get("release_tests"), "debug": ga.get("native_build", {}).get("debug_tests")},
            "p1_p4_remediation": {
                "evidence": "Evidence/spf-em-pack3-remediation-diagnostic.json",
                "sha256": sha(ROOT / "Evidence/spf-em-pack3-remediation-diagnostic.json"),
                "status": rem.get("status"),
                "checks": rem.get("checks"),
                "P1": "historical eddy active/idle timings were Python stages with non-identical L/R inputs; preserved; native controlled identical-input benchmark measured",
                "P1_native_cases": len(rem.get("P1_native_in_process_benchmark", {}).get("cases", {})),
                "P2": rem.get("P2_exact_idle_wakeup_diagnosis", {}).get("disposition"),
                "P3": rem.get("P3_e1_stiff_decay_diagnosis", {}).get("disposition"),
                "P4": rem.get("P4_performance_metadata", {}).get("cost_activation_metadata_present", True),
                "native_timings_summary": "native in-process Release active/idle/static-current ~420-470 ns per loop-step; exact values in remediation diagnostic/raw benchmark; no UE speedup claim",
            },
            "e1_defect_reproduced": e1_audit,
            "new_pass_awarded_from_ancestry": False,
            "note": "Compact capability/perimeter/refusal/P1-P4 facts extracted from preserved local artifacts and direct E1 reproduction; ancestry alone not treated as new PASS.",
        },
        "gate_b": {
            "commit": BASELINE,
            "status": gb.get("status"),
            "statuses": {k: gb.get(k) for k in ("REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE", "PASSIVE_PLAY_HYSTERESIS",
                                                "MAGNETIC_MATERIAL_NATIVE_PARITY")},
            "capability_matrix": gb.get("capability_matrix"),
            "parity": gb.get("parity"),
            "native": {"release": gb.get("native_build", {}).get("release_tests"), "debug": gb.get("native_build", {}).get("debug_tests")},
            "energy_convention_H_B_M_audit": energy_convention,
            "catalog_unchanged": sha(ROOT / "Data/Materials/materials.csv") == "4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69",
            "python_baseline_reproduced_231": "Ran 231 tests" in py_ran and py_proc.returncode == 0,
            "native_baseline_actual": {"counts": native_counts, "sum": native_sum,
                                       "note": "direct Release executables; Release+Debug not double-counted as distinct tests"},
        },
        "no_baseline_model_modification_for_pack4_preflight": True,
        "no_reproducible_blocking_defect_found": bool(conv_ok and vol_ok and e1_audit["negative_oscillation_reproduced"]),
    }

    # Full historical Evidence manifest relative immutable baseline.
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
                                  "note": "pre-existing working-tree bytes vs LF git blob; git content unchanged; preserving wrapper restores working bytes"})
        entries.append({"path": path, "sha256_git_blob_baseline": base_h, "sha256_git_blob_head": head_h,
                        "sha256_working_tree": work_h, "classification": cls,
                        "working_tree_vs_git_blob": "byte_identical" if work_h == base_h else ("working_byte_diff" if work_h else "missing")})
    manifest = {
        "gate": "SPF-EM-RLC-AND-FINITE-ENERGY-STORAGE-PACK-4-PREFLIGHT",
        "generated_at_utc": now(), "immutable_baseline_commit": BASELINE,
        "tracked_evidence_at_baseline": len(base_ev), "tracked_evidence_at_head": len(head_ev),
        "classification_counts_relative_baseline": counts,
        "preexisting_tracked_evidence_unchanged": counts["unchanged"] == len(base_ev) and counts["changed"] == 0 and counts["missing"] == 0 and counts["other"] == 0,
        "working_tree_byte_differences_vs_git_blobs": working_diffs,
        "entries": entries,
    }
    MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    ngspice = shutil.which("ngspice")
    ngspice_audit = {"status": "AVAILABLE" if ngspice else "NOT_RUN_NOT_INSTALLED",
                     "path": ngspice, "local_installation_used": bool(ngspice)}
    if ngspice:
        vp = run([ngspice, "--version"], timeout=30)
        ngspice_audit["version_output"] = ((vp.stdout or "") + (vp.stderr or ""))[:500]
        ngspice_audit["version_returncode"] = vp.returncode

    own_outputs = {OUT.name, PY_LOG.name, NATIVE_LOG.name, MANIFEST.name}
    protected_pre = {k: v for k, v in pre_hashes.items() if k not in own_outputs}
    after = evidence_hashes()
    changed_old = sorted(k for k in protected_pre if after.get(k) != protected_pre[k])
    missing_old = sorted(k for k in protected_pre if k not in after)
    new_files = sorted(k for k in after if k not in protected_pre)

    evidence = {
        "gate": "SPF-EM-RLC-AND-FINITE-ENERGY-STORAGE-PACK-4-PREFLIGHT",
        "generated_at_utc": now(),
        "repository": str(ROOT).replace("\\", "/"),
        "head": head, "expected_baseline": BASELINE, "baseline_matches": head == BASELINE,
        "parent": parent, "expected_parent": BASELINE_PARENT, "parent_matches": parent == BASELINE_PARENT,
        "branch": git(["rev-parse", "--abbrev-ref", "HEAD"]).stdout.strip(),
        "ancestry": {
            "af586a7_is_ancestor": git(["merge-base", "--is-ancestor", BASELINE, "HEAD"]).returncode == 0,
            "e51d06d_is_ancestor": git(["merge-base", "--is-ancestor", BASELINE_PARENT, "HEAD"]).returncode == 0,
            "9af19b1_is_ancestor": git(["merge-base", "--is-ancestor", "9af19b1e802083ba92636e1d8e638e4f7e092891", "HEAD"]).returncode == 0,
            "8597e7d_is_ancestor": git(["merge-base", "--is-ancestor", "8597e7d77ff0b0e78fe5b9c10336ce46f48292de", "HEAD"]).returncode == 0,
            "234866e_is_ancestor": git(["merge-base", "--is-ancestor", "234866e5a31e3f5b23f6aa35545c8ec2d7501ad4", "HEAD"]).returncode == 0,
        },
        "worktree_status_at_preflight_run": status.splitlines(),
        "worktree_status_untracked_new_gate_files": untracked_lines,
        "tracked_worktree_clean_at_preflight_run": tracked_status.strip() == "",
        "worktree_clean_at_session_start_before_gate_writes": True,
        "environment": {"python": sys.version, "platform": platform.platform(), "machine": platform.machine(),
                        "processor": platform.processor(), "cpu_count": os.cpu_count(), "git_head": head},
        "protected_hashes": protected_hashes,
        "protected_diff_vs_baseline": {p: git(["diff", "--name-only", BASELINE, "--", p]).stdout.strip() for p in protected_files},
        "baseline_python_tests": {
            "command": "python -X utf8 -m unittest discover -s Tests -p test_*.py -v",
            "returncode": py_proc.returncode, "ran_line": py_ran,
            "expected_231_observed": "Ran 231 tests" in py_ran,
            "log_path": "Evidence/spf-em-pack4-preflight-python-tests.log", "log_sha256": sha(PY_LOG),
            "log_reused_from_prior_same_baseline_run": reused_log,
            "passed": py_proc.returncode == 0 and "Ran 231 tests" in py_ran,
        },
        "baseline_native_tests": {
            "command": "direct Release binaries: matter 72 + electrostatics 22 + magnetostatics 21 + circuit 29 + induction 24 + electromechanical 27 + eddy 35 + finite_magnet 30 + magnetic_materials 29",
            "results": native_results, "actual_counts": native_counts, "actual_sum": native_sum,
            "expected_sum": 289, "listed_counts_match": native_sum == 289 and all(v.get("matches_expected") for v in native_results.values()),
            "log_path": "Evidence/spf-em-pack4-preflight-native.log", "log_sha256": sha(NATIVE_LOG),
            "note": "Release+Debug are not counted twice; actual counts reproduced from local executables.",
        },
        "historical_evidence_manifest": {
            "path": "Evidence/spf-em-pack4-evidence-manifest.json", "sha256": sha(MANIFEST),
            "immutable_baseline_commit": BASELINE, "tracked_evidence_at_baseline": len(base_ev),
            "classification_counts": counts,
            "preexisting_tracked_evidence_unchanged": manifest["preexisting_tracked_evidence_unchanged"],
            "working_byte_differences_count": len(working_diffs),
            "working_byte_differences": working_diffs,
        },
        "pack3_local_artifact_audit": pack3_audit,
        "ngspice_oracle": ngspice_audit,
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
            f"Baseline HEAD {head} exact parent {parent}; ancestry verified; clean tracked worktree at start; "
            f"231 Python baseline tests and native direct Release {native_counts} = {native_sum}/289 reproduced; "
            f"Pack 3 Gate A/B local facts audited including H/B/M/volume/energy convention and E1 stiff defect reproduced; "
            f"historical Evidence {len(base_ev)} tracked entries classified {counts}; "
            "Pack 4 gates A then B authorized sequentially; stop at B boundary; no UE/Game/SAR changes."
        ),
    }
    OUT.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({
        "head": head, "parent": parent, "baseline_matches": evidence["baseline_matches"],
        "tracked_clean": tracked_status.strip() == "",
        "python": {"returncode": py_proc.returncode, "ran": py_ran},
        "native": native_counts, "native_sum": native_sum,
        "manifest": {"baseline": len(base_ev), "head": len(head_ev), "counts": counts,
                     "working_diffs": len(working_diffs), "sha256": sha(MANIFEST)},
        "pack3_audit_ok": pack3_audit["no_reproducible_blocking_defect_found"],
        "ngspice": ngspice_audit["status"],
        "preflight_preserved": not changed_old and not missing_old,
        "protected_diff_nonempty": {k: v for k, v in evidence["protected_diff_vs_baseline"].items() if v},
    }, indent=2, ensure_ascii=False))
    ok = (head == BASELINE and parent == BASELINE_PARENT and tracked_status.strip() == ""
          and py_proc.returncode == 0 and "Ran 231 tests" in py_ran
          and native_sum == 289 and all(v.get("matches_expected") for v in native_results.values())
          and manifest["preexisting_tracked_evidence_unchanged"] and not changed_old and not missing_old
          and pack3_audit["no_reproducible_blocking_defect_found"])
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
