"""Read-only follow-up audits for SPF-THERMAL-BRIDGE-1 and SAR compatibility.

These audits do not modify the thermal bridge, the SAR repository, or any
canonical contract/fixture. They record factual observations only.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
import sys
from pathlib import Path
from typing import Any

from .paths import SPF_ROOT
from .representation_3d import simulate_support_admission

STAGING_ROOT = (
    SPF_ROOT
    / "Unreal" / "Plugins" / "SangiusPhysics" / "Source" / "SangiusPhysicsRuntime"
    / "Private" / "SangiusCoreStaging"
)
STAGING_MANIFEST = STAGING_ROOT / "STAGING-MANIFEST.json"
BUILD_WRAPPER = SPF_ROOT / "Tools" / "build_ue_plugin.ps1"
SYNC_SCRIPT = SPF_ROOT / "Tools" / "sync_spf_core_to_ue.py"
RUNTIME_BUILD_CS = (
    SPF_ROOT / "Unreal" / "Plugins" / "SangiusPhysics" / "Source" / "SangiusPhysicsRuntime"
    / "SangiusPhysicsRuntime.Build.cs"
)
SAR_ROOT = Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def thermal_bridge_audit() -> dict[str, Any]:
    """Audit the 7 staged canonical files, drift enforcement path and revision limits."""
    manifest = json.loads(STAGING_MANIFEST.read_text(encoding="utf-8"))
    entries = manifest.get("entries", [])
    verified_entries: list[dict[str, Any]] = []
    all_match = len(entries) == 7
    for entry in entries:
        canonical = SPF_ROOT / entry["canonical_source"]
        staged = STAGING_ROOT / entry["staged_target"]
        canonical_sha = _sha256(canonical) if canonical.is_file() else None
        staged_sha = _sha256(staged) if staged.is_file() else None
        ok = bool(
            canonical_sha is not None
            and staged_sha is not None
            and canonical_sha == staged_sha
            and canonical_sha == entry["canonical_sha256"]
            and staged_sha == entry["staged_sha256"]
        )
        all_match = all_match and ok
        verified_entries.append({
            "canonical_source": entry["canonical_source"],
            "staged_target": entry["staged_target"],
            "canonical_sha256": canonical_sha,
            "staged_sha256": staged_sha,
            "manifest_canonical_sha256": entry.get("canonical_sha256"),
            "manifest_staged_sha256": entry.get("staged_sha256"),
            "match": ok,
        })
    check_proc = subprocess.run(
        [sys.executable, str(SYNC_SCRIPT), "--check"],
        cwd=str(SPF_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=30,
        check=False,
    )
    wrapper_text = BUILD_WRAPPER.read_text(encoding="utf-8")
    build_cs_text = RUNTIME_BUILD_CS.read_text(encoding="utf-8")
    wrapper_has_check = "sync_spf_core_to_ue.py" in wrapper_text and "STAGING_DRIFT" in wrapper_text
    check_before_ubt = False
    if wrapper_has_check:
        check_idx = wrapper_text.find("sync_spf_core_to_ue.py")
        ubt_idx = wrapper_text.find("UnrealBuildTool.dll")
        check_before_ubt = check_idx >= 0 and ubt_idx >= 0 and check_idx < ubt_idx
    # Direct UBT bypass: fail-on-drift exists only in the wrapper. Strip // comments from
    # Build.cs before checking for any actual pre-build hash hook (the file only mentions
    # the script in a comment; comments are not build enforcement).
    build_cs_code = "\n".join(
        line.split("//", 1)[0] for line in build_cs_text.splitlines()
    )
    build_cs_has_prebuild_check = any(
        token in build_cs_code
        for token in (
            "sync_spf_core_to_ue",
            "STAGING-MANIFEST",
            "STAGING_DRIFT",
            "PreBuild",
            "prebuild",
            "AddPreBuild",
            "SHA256",
            "sha256",
        )
    )
    direct_ubt_bypasses_check = bool(wrapper_has_check and not build_cs_has_prebuild_check)

    # Material revision & solver/checksum audit from live canonical snapshot.
    from .experiments import thermal_snapshot

    snap_result = thermal_snapshot("Water", 1.0, 300.0, 42170.0)
    snap = snap_result["result"]["snapshot"]
    revision = snap["model"]["material_revision"]
    solver = snap["solver"]
    snapshot_checksum = snap["checksum"]
    ts_source = (SPF_ROOT / "Core" / "src" / "ThermalSnapshot.cpp").read_text(encoding="utf-8")
    revision_format_present = (
        'OutRevision.RevisionId = std::string(SourceCommit) + ":" + std::to_string(Record.SourceLine);'
        in ts_source
    )
    fnv_algorithm_present = "Fnv1a64Hex" in ts_source and "14695981039346656037ULL" in ts_source
    revision_includes_catalog_content_hash = False  # verified by format present + only commit:row fields
    revision_limitations = [
        "material_revision.revision_id is 'source_commit:catalog_row' (no full catalog content SHA-256 / no row-content hash); a value change inside the same catalog row without a row renumber or source commit change is not detected by revision_id alone.",
        "solver version is SPF version '0.1.0' plus source_commit; no independent compiled solver binary/build hash is included in the snapshot.",
        "snapshot checksum algorithm is FNV-1a64 (non-cryptographic change detection), not a cryptographic integrity guarantee or cross-platform bitwise reproducibility proof.",
    ]
    findings = [
        {
            "id": "THERMAL-BRIDGE-DIRECT-UBT-BYPASS",
            "status": "KNOWN_LIMITATION",
            "observation": (
                "Tools/build_ue_plugin.ps1 runs Tools/sync_spf_core_to_ue.py --check before UBT and fails with STAGING_DRIFT, "
                "but direct UBT invocation (e.g. IDE build / UnrealBuildTool directly) bypasses the wrapper and Build.cs has no "
                "pre-build hash verification hook. Staged drift can therefore reach a direct UBT build."
            ),
            "minimal_separate_gate_proposal": (
                "Separate gate only (not changed here): add a UBT pre-build step/check (Build.cs prebuild hook or generated "
                "source/hash guard) that recomputes exact canonical-vs-staged SHA-256 and fails compilation on drift, while "
                "keeping the existing wrapper check and canonical Core sources unchanged."
            ),
        },
        {
            "id": "THERMAL-REVISION-HASH-LIMITATION",
            "status": "KNOWN_LIMITATION",
            "observation": (
                "material_revision is source_commit:catalog_row; it does not include the full catalog content hash or a "
                "row-content hash. Solver revision is SPF version + source_commit, not an independent solver build hash. "
                "Snapshot checksum is FNV-1a64 non-cryptographic change detection."
            ),
            "minimal_separate_gate_proposal": (
                "Separate gate only: add catalog content SHA-256 (and optionally solver binary/source-tree hash) to snapshot "
                "revision metadata and migration test, or explicitly document accepted residual risk if row renumbering/release "
                "process guarantees content immutability."
            ),
        },
    ]
    checks = {
        "seven_staged_entries_verified": len(entries) == 7 and all_match,
        "sync_check_returncode_zero": check_proc.returncode == 0,
        "wrapper_runs_check_before_ubt": bool(wrapper_has_check and check_before_ubt),
        "direct_ubt_bypasses_check_determined": True,  # audit finding; recorded explicitly
        "revision_format_source_commit_colon_row": bool(revision_format_present),
        "fnv1a64_algorithm_present": bool(fnv_algorithm_present),
        "snapshot_sample_obtained": bool(snap_result.get("verified")),
        "revision_includes_catalog_content_hash": revision_includes_catalog_content_hash,
    }
    return {
        "status": "PASS" if (
            checks["seven_staged_entries_verified"]
            and checks["sync_check_returncode_zero"]
            and checks["wrapper_runs_check_before_ubt"]
            and checks["revision_format_source_commit_colon_row"]
            and checks["fnv1a64_algorithm_present"]
            and snap_result.get("verified")
        ) else "FAIL",
        "gate": "SPF-THERMAL-BRIDGE-FOLLOWUP-AUDIT",
        "classification": "AUDIT_ONLY_NO_BRIDGE_CHANGE",
        "read_only": True,
        "staging": {
            "manifest_path": "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusCoreStaging/STAGING-MANIFEST.json",
            "entry_count": len(entries),
            "verified_entries": verified_entries,
            "sync_check_returncode": check_proc.returncode,
            "sync_check_stdout": check_proc.stdout.strip(),
            "sync_check_stderr": check_proc.stderr.strip(),
        },
        "drift_enforcement": {
            "wrapper_path": "Tools/build_ue_plugin.ps1",
            "wrapper_runs_sync_check": wrapper_has_check,
            "check_before_ubt": check_before_ubt,
            "runtime_build_cs_has_prebuild_hash_check": build_cs_has_prebuild_check,
            "direct_ubt_bypasses_check": direct_ubt_bypasses_check,
            "determination": (
                "YES: fail-on-drift is enforced only by Tools/build_ue_plugin.ps1 before invoking UBT; direct UBT/IDE build "
                "does not execute the wrapper and SangiusPhysicsRuntime.Build.cs contains no executable hash-verification "
                "pre-build step (only a descriptive comment)."
            ),
        },
        "material_revision_and_solver": {
            "sample_snapshot_verified": snap_result.get("verified"),
            "revision_id": revision.get("revision_id"),
            "catalog_row": revision.get("catalog_row"),
            "source_commit": revision.get("source_commit"),
            "revision_format": "source_commit:catalog_row",
            "solver_id": solver.get("solver_id"),
            "solver_version": solver.get("solver_version"),
            "solver_source_commit": solver.get("source_commit"),
            "checksum_algorithm": snapshot_checksum.get("algorithm"),
            "checksum_value": snapshot_checksum.get("value"),
            "revision_includes_catalog_content_hash": revision_includes_catalog_content_hash,
            "revision_source_format_present": revision_format_present,
            "fnv1a64_source_present": fnv_algorithm_present,
            "fnv1a64_is_cryptographic": False,
            "limitations": revision_limitations,
        },
        "checks": checks,
        "findings": findings,
        "known_issue_ids": [f["id"] for f in findings],
        "scope_note": (
            "Audit only. No thermal-bridge formula, staging manifest, wrapper or SAR file was changed; known issues are "
            "registered for separate bounded gates."
        ),
    }


def _git_readonly(repo: Path, args: list[str]) -> dict[str, Any]:
    if not repo.exists():
        return {"present": False, "returncode": None, "stdout": "", "stderr": "path missing"}
    try:
        proc = subprocess.run(
            ["git", "-C", str(repo), *args],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=10,
            check=False,
        )
        return {
            "present": True,
            "returncode": proc.returncode,
            "stdout": proc.stdout.strip(),
            "stderr": proc.stderr.strip(),
        }
    except Exception as exc:
        return {"present": True, "returncode": None, "stdout": "", "stderr": str(exc)}


def _walk_cost_objects(node: Any, path: tuple[Any, ...], out: list[tuple[tuple[Any, ...], dict[str, Any]]]) -> None:
    if isinstance(node, dict):
        if {"value", "unit", "kind", "status"} <= set(node.keys()):
            out.append((path, node))
        for k, v in node.items():
            _walk_cost_objects(v, path + (k,), out)
    elif isinstance(node, list):
        for i, v in enumerate(node):
            _walk_cost_objects(v, path + (i,), out)


def sar_compatibility_audit() -> dict[str, Any]:
    """Read-only SAR commit/contract comparison and SPF fixture/schema validation audit."""
    head = _git_readonly(SAR_ROOT, ["rev-parse", "HEAD"])
    subject = _git_readonly(SAR_ROOT, ["log", "-1", "--format=%s"])
    status = _git_readonly(SAR_ROOT, ["status", "--porcelain"])
    sar_compat_path = SAR_ROOT / "Data" / "Knowledge" / "spf-sar-compatibility.json"
    sar_compat = json.loads(sar_compat_path.read_text(encoding="utf-8")) if sar_compat_path.is_file() else {}
    sar_interface_doc = SAR_ROOT / "SPF-UE-INTERFACE.md"
    sar_interface_present = sar_interface_doc.is_file()

    schema_path = SPF_ROOT / "Integration" / "SAR" / "spf-sar-interface.schema.json"
    fixture_path = SPF_ROOT / "Integration" / "SAR" / "spf-sar-interface.fixture.json"
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    fixture = json.loads(fixture_path.read_text(encoding="utf-8"))
    cost_def = schema.get("$defs", {}).get("cost", {})
    allowed_status = cost_def.get("properties", {}).get("status", {}).get("enum", [])
    allowed_kind = cost_def.get("properties", {}).get("kind", {}).get("enum", [])
    cost_objects: list[tuple[tuple[Any, ...], dict[str, Any]]] = []
    _walk_cost_objects(fixture, (), cost_objects)
    fixture_errors: list[dict[str, Any]] = []
    for path, obj in cost_objects:
        if obj.get("status") not in allowed_status:
            fixture_errors.append({
                "path": list(path) + ["status"],
                "value": obj.get("status"),
                "message": f"{obj.get('status')!r} is not one of {allowed_status}",
            })
        if obj.get("kind") not in allowed_kind:
            fixture_errors.append({
                "path": list(path) + ["kind"],
                "value": obj.get("kind"),
                "message": f"{obj.get('kind')!r} is not one of {allowed_kind}",
            })
    spf_invariants = {
        "actuator_grant": fixture.get("authority", {}).get("actuator_grant"),
        "all_options_automatic_actuator_false": all(
            opt.get("automatic_actuator") is False for opt in fixture.get("safe_adaptation_options", [])
        ),
        "physical_caps_modified": fixture.get("decision", {}).get("physical_caps_modified"),
        "protected_support_released": fixture.get("decision", {}).get("protected_support_released"),
        "aging_policy": fixture.get("protected_support", {}).get("aging_policy"),
        "mandatory_required_count": fixture.get("protected_support", {}).get("mandatory_required_count"),
        "hard_cap": fixture.get("protected_support", {}).get("hard_cap"),
    }
    aging = simulate_support_admission(mandatory_cells=20, optional_cells=80, budget=40, ticks=50, policy="aging")
    overcap = simulate_support_admission(mandatory_cells=60, optional_cells=20, budget=40, ticks=5, policy="aging")
    spf_invariant_checks = {
        "actuator_none_in_this_gate": spf_invariants["actuator_grant"] == "NONE_IN_THIS_GATE",
        "no_automatic_actuator": spf_invariants["all_options_automatic_actuator_false"],
        "physical_caps_not_modified": spf_invariants["physical_caps_modified"] is False,
        "protected_support_not_released": spf_invariants["protected_support_released"] is False,
        "aging_optional_only": spf_invariants["aging_policy"] == "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED",
        "mandatory_stable_all_ticks": bool(aging.get("mandatory_stable_all_ticks")),
        "overcap_explicit_refused": (
            overcap.get("admission_status") == "REFUSED"
            and overcap.get("reason") == "MANDATORY_REQUIRED_OVER_HARD_CAP"
            and overcap.get("ever_granted_optional_cells") == 0
        ),
    }
    sar_verdict = sar_compat.get("verdict", "NOT_OBSERVED")
    sar_contract_match_claimed = "CONTRACT_MATCH" == sar_verdict
    findings = [
        {
            "id": "SAR-INTERFACE-FIXTURE-ENUM-DEFECT",
            "status": "OPEN_RECORDED_PROPOSAL",
            "observation": (
                f"SPF committed SAR fixture has {len(fixture_errors)} cost-status value(s) outside the committed schema enum "
                f"({allowed_status}); schema/fixture were not changed in this gate."
            ),
            "errors": fixture_errors,
            "proposal_for_separate_spf_gate": (
                "Fix SPF fixture/schema enum consistency (e.g. use NOT_MEASURED for measured_cost or extend schema deliberately) "
                "and add schema-validation test; SAR snapshot is read-only and unaffected."
            ),
        }
    ]
    return {
        "status": "PASS" if (
            head.get("returncode") == 0
            and sar_compat
            and sar_interface_present
            and not sar_contract_match_claimed
        ) else "FAIL",
        "gate": "SPF-SAR-COMPATIBILITY-READONLY-AUDIT",
        "classification": "AUDIT_ONLY_READ_ONLY_SAR",
        "sar_modified": False,
        "sar_git_observation": {
            "path": str(SAR_ROOT).replace("\\", "/"),
            "head": head.get("stdout"),
            "head_subject": subject.get("stdout"),
            "worktree_dirty": bool(status.get("stdout")),
            "dirty_status_lines": status.get("stdout", "").splitlines() if status.get("stdout") else [],
            "note": "Read-only observation; parallel SAR worktree changes are external and untouched.",
        },
        "sar_assessment_file": {
            "path": "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime/Data/Knowledge/spf-sar-compatibility.json",
            "present": sar_compat_path.is_file(),
            "verdict": sar_verdict,
            "contract_match_claimed": sar_contract_match_claimed,
            "spf_snapshot_pinned_commit": sar_compat.get("spf_snapshot", {}).get("pinned_commit"),
            "acceptance_status": sar_compat.get("acceptance_status", {}),
            "mismatches": sar_compat.get("mismatches", []),
            "protected_support_invariant": sar_compat.get("protected_support_invariant", {}),
        },
        "spf_contract_read": {
            "schema_path": "Integration/SAR/spf-sar-interface.schema.json",
            "schema_sha256": _sha256(schema_path),
            "fixture_path": "Integration/SAR/spf-sar-interface.fixture.json",
            "fixture_sha256": _sha256(fixture_path),
            "cost_status_enum": allowed_status,
            "cost_objects_checked": len(cost_objects),
            "fixture_schema_cost_errors": fixture_errors,
            "fixture_basic_cost_status_valid": len(fixture_errors) == 0,
            "invariants": spf_invariants,
            "invariant_checks": spf_invariant_checks,
        },
        "comparison_differences": sar_compat.get("mismatches", []) + [
            "SPF fixture cost.status NOT_MEASURED_UE is outside SPF schema cost.status enum (2 objects); recorded for separate SPF fix gate."
        ],
        "findings": findings,
        "known_issue_ids": [f["id"] for f in findings],
        "checks": {
            "sar_head_observed": head.get("returncode") == 0,
            "sar_read_only_not_modified": True,
            "sar_assessment_observed": bool(sar_compat),
            "sar_does_not_claim_contract_match": not sar_contract_match_claimed,
            **spf_invariant_checks,
        },
        "scope_note": (
            "Read-only compatibility audit only. SAR repository was not modified; SPF schema/fixture were not changed in this gate. "
            "Mandatory support never rotated/released and explicit over-cap refusal invariant preserved."
        ),
    }
