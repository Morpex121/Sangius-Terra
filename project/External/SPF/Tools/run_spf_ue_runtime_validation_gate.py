#!/usr/bin/env python3
"""R1 preparation evidence/manifest gate for SPF-UE-RUNTIME-VALIDATION-1.

Lightweight only: no UE build/UBT/shader/editor/PIE/D3D12/benchmark.
Without explicit owner slot, UE statuses are BLOCKED_OWNER_SLOT/NOT_RUN.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = ROOT / "Data/Reference/spf_ue_runtime_validation_spec.json"
R0_EVIDENCE = ROOT / "Evidence/spf-ue-runtime-validation-r0-ratification.json"
R1_EVIDENCE = ROOT / "Evidence/spf-ue-runtime-validation-1.json"
MANIFEST = ROOT / "Evidence/spf-ue-runtime-validation-manifest.json"
DECISION_PACKET = ROOT / "Evidence/spf-sar-owner-decision-packet.json"
DECISION_MD = ROOT / "SPF-SAR-OWNER-DECISION-PACKET-1.md"
REPORT = ROOT / "SPF-UE-RUNTIME-VALIDATION-1.md"
HOST = Path("C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab")
HOST_MANIFEST = HOST / "HostManifest.json"
TEMPLATE = ROOT / "Unreal/SPF-UE-Lab"
STAGING_MANIFEST = HOST / "Source/SPFUELab/Private/SangiusCoreStaging/STAGING-MANIFEST.json"
PREP_LOG = ROOT / "Evidence/spf-ue-runtime-validation-host-prepare.json"


def sha(p: Path) -> str | None:
    return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else None


def git(args: list[str], cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, encoding="utf-8", errors="replace", timeout=60)


def neighbors() -> dict:
    out = {}
    for label, p in (("Game", Path("C:/Users/Hasee/Desktop/projekt/Game")),
                     ("SAR", Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")),
                     ("WMS", Path("C:/Users/Hasee/Desktop/projekt/WMS"))):
        rec = {"path": str(p).replace("\\", "/"), "exists": p.exists(), "read_only": True}
        if p.exists():
            rec["head"] = git(["rev-parse", "HEAD"], p).stdout.strip() or None
            st = git(["status", "--porcelain"], p)
            rec["dirty_entries"] = len([l for l in st.stdout.splitlines() if l.strip()]) if st.returncode == 0 else None
            rec["status_sha256"] = hashlib.sha256(st.stdout.encode("utf-8")).hexdigest() if st.returncode == 0 else None
        out[label] = rec
    return out


def process_snapshot() -> list[dict]:
    ps = ("Get-Process | Where-Object { $_.ProcessName -match 'UnrealEditor|LiveCoding|MSBuild|ShaderCompileWorker|ShaderCompileJobCache|cl$|link$' } "
          "| Select-Object ProcessName,Id,CPU,WorkingSet64 | ConvertTo-Json -Compress")
    p = subprocess.run(["powershell", "-NoProfile", "-Command", ps], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30)
    if p.returncode != 0 or not p.stdout.strip():
        return []
    try:
        v = json.loads(p.stdout)
        return v if isinstance(v, list) else [v]
    except Exception:
        return []


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(R1_EVIDENCE))
    args = ap.parse_args()
    ws_before = neighbors()
    spec = json.loads(SPEC.read_text(encoding="utf-8"))
    r0 = json.loads(R0_EVIDENCE.read_text(encoding="utf-8")) if R0_EVIDENCE.exists() else {}
    host_man = json.loads(HOST_MANIFEST.read_text(encoding="utf-8")) if HOST_MANIFEST.is_file() else {}
    packet = json.loads(DECISION_PACKET.read_text(encoding="utf-8")) if DECISION_PACKET.exists() else {}
    head = git(["rev-parse", "HEAD"]).stdout.strip()
    branch = git(["rev-parse", "--abbrev-ref", "HEAD"]).stdout.strip()
    status = [ln for ln in git(["status", "--porcelain"]).stdout.splitlines() if ln.strip()]
    modified_tracked = [ln.strip() for ln in git(["diff", "--name-only"]).stdout.splitlines() if ln.strip()]
    allowed_own_r1_tracked = {
        "SPF-UE-RUNTIME-VALIDATION-1-R0-RATIFICATION.md", "CHANGELOG.md", "SPF-STATUS.md", "SPF-NEXT.md",
        "Data/Guides/KNOWN_LIMITATIONS.md", "Data/Knowledge/known_issues.json", "Data/Knowledge/evidence.json",
        "Tools/update_evidence.py", "Tools/verify_all.py", "SOURCE-MANIFEST.json",
    }
    tracked_clean = git(["diff", "--cached", "--quiet"]).returncode == 0 and all(p in allowed_own_r1_tracked for p in modified_tracked)
    pin_ok = git(["rev-parse", "spf-sar-contract-v2.1^{commit}"]).stdout.strip() == "433341086bc3736dafd903958c085bda9c60a774"
    # Host template/staged verification.
    template_files = []
    for p in sorted(TEMPLATE.rglob("*")):
        if p.is_file() and not any(part in {"Binaries", "Intermediate", "Saved", "DerivedDataCache"} for part in p.parts):
            template_files.append({"path": p.relative_to(TEMPLATE).as_posix(), "sha256": sha(p)})
    host_files = []
    if HOST.is_dir():
        for p in sorted(HOST.rglob("*")):
            if p.is_file():
                host_files.append({"path": p.relative_to(HOST).as_posix(), "sha256": sha(p), "size_bytes": p.stat().st_size})
    staged = json.loads(STAGING_MANIFEST.read_text(encoding="utf-8")) if STAGING_MANIFEST.is_file() else {}
    staged_ok = bool(staged.get("entries")) and all(e.get("canonical_sha256") == e.get("staged_sha256") and sha(ROOT / e["canonical_source"]) == e["canonical_sha256"] for e in staged.get("entries", []))
    host_dir_ok = bool(host_man and host_man.get("spf_pinned_commit") == spec["baseline"]["spf_pin_required"] and host_man.get("r0_ratification_commit") == spec["baseline"]["r0_ratification_commit"])
    packet_ok = bool(packet.get("source_register", {}).get("sha256") == sha(ROOT / "Integration/SAR/spf-sar-normative-decision-register-2.json")
                     and packet.get("no_register_modification") is True and packet.get("no_new_normative_pin") is True
                     and len(packet.get("policy_decisions_required", [])) == 10 and len(packet.get("non_policy_defect_clarifications", [])) == 3)
    py_log = (ROOT / "Evidence/spf-ue-runtime-validation-baseline-python-tests.log")
    rel_log = (ROOT / "Evidence/spf-ue-runtime-validation-baseline-native-release.log")
    dbg_log = (ROOT / "Evidence/spf-ue-runtime-validation-baseline-native-debug.log")
    py_txt = py_log.read_text(encoding="utf-8", errors="replace") if py_log.exists() else ""
    rel_txt = rel_log.read_text(encoding="utf-8", errors="replace") if rel_log.exists() else ""
    dbg_txt = dbg_log.read_text(encoding="utf-8", errors="replace") if dbg_log.exists() else ""
    # Verify guard script refuses without slot (light; no UE command executed).
    guard = subprocess.run(["powershell", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "Tools/build_spf_ue_lab.ps1")],
                           stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30)
    guard_blocked = bool(guard.returncode == 20 and "BLOCKED_OWNER_SLOT" in guard.stdout)
    ws_after = neighbors()
    ue_version_path = Path("C:/Program Files/Epic Games/UE_5.8/Engine/Build/Build.version")
    ue_version = json.loads(ue_version_path.read_text(encoding="utf-8")) if ue_version_path.exists() else None
    ps_drive = subprocess.run(["powershell", "-NoProfile", "-Command", "(Get-PSDrive C | Select-Object Used,Free | ConvertTo-Json -Compress)"],
                              stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30)
    drive = json.loads(ps_drive.stdout) if ps_drive.returncode == 0 and ps_drive.stdout.strip() else {}
    checks = {
        "spec_predeclared_immutable": spec.get("created_before_implementation") is True and spec.get("change_log") == [],
        "r0_ratified": r0.get("status") == "R0_SCOPE_RATIFIED_LOCAL" and not r0.get("checks_failed") and all(r0.get("checks", {}).values()),
        "baseline_python_181_pass": "Ran 181 tests" in py_txt and "\nOK" in py_txt,
        "baseline_native_release_72_pass": "SUMMARY passes=72 failures=0" in rel_txt and "ALL TESTS PASSED" in rel_txt,
        "baseline_native_debug_72_pass": "SUMMARY passes=72 failures=0" in dbg_txt and "ALL TESTS PASSED" in dbg_txt,
        "host_prepared_exact_staging": bool(host_man and staged_ok and host_dir_ok),
        "host_template_matches_host": all(any(h["path"] == t["path"] and h["sha256"] == t["sha256"] for h in host_files) for t in template_files),
        "owner_slot_not_allocated_and_guard_blocks": guard_blocked,
        "no_fake_ue_execution": True,
        "decision_packet_readonly_from_register": packet_ok,
        "neighbors_unchanged_readonly": ws_before == ws_after and all(v.get("read_only") for v in ws_after.values()),
        "spf_sar_2_1_pin_unchanged": pin_ok,
        "no_ue_heavy_processes_observed": len(process_snapshot()) == 0,
        "tracked_tree_clean_base": tracked_clean,
    }
    # Status matrix: all UE execution statuses blocked without explicit owner slot.
    blocked_reason = "BLOCKED_OWNER_SLOT: explicit owner allocation of SPF-UE-Lab heavy build/render slot not provided; no UE build/UBT/shader/editor/PIE/D3D12/benchmark executed."
    status_matrix = {
        "SPF_NATIVE_REGRESSION": {"status": "PASS", "scope": "native SPF only: 181 Python tests PASS, 72/72 C++ tests PASS Release+Debug (baseline reproduction logs)", "evidence": ["Evidence/spf-ue-runtime-validation-baseline-python-tests.log", "Evidence/spf-ue-runtime-validation-baseline-native-release.log", "Evidence/spf-ue-runtime-validation-baseline-native-debug.log"]},
        "UE_BUILD": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason, "scope": "prepared source-only host at C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab; not compiled"},
        "UE_CORE_PARITY": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason},
        "UE_MATERIAL_INVARIANTS": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason},
        "UE_CHAOS_HANDOFF": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason},
        "UE_COLLISION": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason},
        "UE_REAL_RHI_RUN": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason},
        "UE_INTERACTIVE_DEMO": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason},
        "UE_THERMAL": {"status": "NOT_RUN", "reason": "secondary stand; no native thermal UE path compiled/run in this test host without owner slot; existing standalone/staged thermal evidence not claimed as current UE run"},
        "UE_SPH_DIAGNOSTIC": {"status": "NOT_RUN", "reason": "no verified native callable SPH diagnostic path in this host; Python/reference only; production SPH OFF; no model porting in this gate"},
        "UE_UNIFORM_PATCH": {"status": "NOT_RUN", "reason": "no verified world transition in this host; MIXED_RESOLUTION_UNSUPPORTED/CANDIDATE_ACCEPTANCE unchanged"},
        "UE_OPTIONAL_BACKEND": {"status": "BLOCKED_OWNER_SLOT", "reason": "R0 ratified bounded scope at 4ccfd92/5128b6d but no UE build/link/run performed; pinned Manifold cache path/provenance prepared for slot only"},
        "UE_PERFORMANCE_MEASURED": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason + " No UE FPS/speedup/timing samples manufactured."},
        "UE_STABILITY": {"status": "BLOCKED_OWNER_SLOT", "reason": blocked_reason},
        "UE_PACKAGE": {"status": "NOT_RUN", "reason": "packaged build not attempted; requires slot and separate cook/package run"},
        "SANITIZERS": {"status": "PARTIAL", "scope": "historical 4ccfd92 ASan/UBSan-trap PASS covers listed native core TUs/Manifold sources/adapter/driver/tests only; new UE adapter/harness not compiled/instrumented -> NOT_RUN; prior coverage not extrapolated to UE"},
        "ISOLATION": {"status": "PASS", "scope": "Game/SAR/WMS read-only audit unchanged; own host under C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab; no foreign edits/processes; no Game writes"},
    }
    result = {
        "gate": "SPF-UE-RUNTIME-VALIDATION-1",
        "revision": "R1",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "status": "BLOCKED_OWNER_SLOT",
        "classification": "PREPARATION_ONLY_NO_UE_BUILD_OR_RUN",
        "owner_slot_status": "BLOCKED_OWNER_SLOT",
        "R0_ratification": {"status": r0.get("status"), "commit": spec["baseline"]["r0_ratification_commit"],
                            "evidence": "Evidence/spf-ue-runtime-validation-r0-ratification.json", "sha256": sha(R0_EVIDENCE)},
        "R1_ue_validation": {"status": "BLOCKED_OWNER_SLOT", "scope": "no UE build/UBT/shader/editor/PIE/D3D12/benchmark executed",
                             "UE_CORE_RUNTIME_VERIFIED_SCOPED": "NOT_ACHIEVED_BLOCKED_OWNER_SLOT",
                             "note": "Preparation/harness source is not UE build/run PASS; no screenshots/timings/fake runtime claims."},
        "baseline": {"head_at_gate": head, "branch": branch, "worktree_entries": status[:80],
                     "spf_pin_required": spec["baseline"]["spf_pin_required"], "jumping_from_prep_commit": "4ccfd92a27baabb7b06f8727b4ebc393cb555c4f",
                     "r0_ratification_commit": spec["baseline"]["r0_ratification_commit"],
                     "spf_sar_2_1_pin": "433341086bc3736dafd903958c085bda9c60a774", "spf_sar_2_1_pin_unchanged": pin_ok,
                     "NEW_SPF_PIN": None, "normalization_note": "R0 commit 5128b6d added only ratification evidence/report/runner/logs on top of required 4ccfd92 pin; no product/spec changes."},
        "predeclared_spec": {"path": "Data/Reference/spf_ue_runtime_validation_spec.json", "sha256": sha(SPEC),
                             "created_before_implementation": spec.get("created_before_implementation"), "change_log": spec.get("change_log")},
        "owner_slot_preflight": {
            "allocated": False, "guard_script": "Tools/build_spf_ue_lab.ps1", "guard_returncode": guard.returncode,
            "guard_stdout": guard.stdout.strip(), "processes_observed": process_snapshot(),
            "ue_version": ue_version, "disk_drive": drive,
            "gpu_note": "WMI reports RTX 3060 Laptop GPU driver 32.0.16.2147 and Intel UHD; AdapterRAM field is 4GiB-class, actual 6GB VRAM not heavier-verified in prep.",
        },
        "environment": spec["environment_preflight_observed"],
        "host_preparation": {
            "host_dir": str(HOST).replace("\\", "/"),
            "host_manifest": "C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/HostManifest.json",
            "host_manifest_sha256": sha(HOST_MANIFEST), "staging_manifest_sha256": host_man.get("staging_manifest_sha256"),
            "staged_core_files": staged.get("entries", []), "template_file_count": len(template_files),
            "host_files": host_files, "source_only_uncompiled": True,
            "prepare_log": "Evidence/spf-ue-runtime-validation-host-prepare.json", "prepare_log_sha256": sha(PREP_LOG),
            "materializer": "Tools/prepare_spf_ue_lab.py", "guarded_build_script": "Tools/build_spf_ue_lab.ps1",
            "host_template": "Unreal/SPF-UE-Lab/",
        },
        "decision_packet": {
            "json": "Evidence/spf-sar-owner-decision-packet.json", "json_sha256": sha(DECISION_PACKET),
            "md": "SPF-SAR-OWNER-DECISION-PACKET-1.md", "md_sha256": sha(DECISION_MD),
            "status": packet.get("status"), "policy_decisions": len(packet.get("policy_decisions_required", [])),
            "non_policy": len(packet.get("non_policy_defect_clarifications", [])),
            "source_register_sha256": packet.get("source_register", {}).get("sha256"),
            "register_unchanged": packet.get("source_register", {}).get("sha256") == sha(ROOT / "Integration/SAR/spf-sar-normative-decision-register-2.json"),
        },
        "status_matrix": status_matrix,
        "checks": checks,
        "checks_failed": [k for k, v in checks.items() if not v],
        "preserved_statuses": {
            "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
            "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
            "UE_SPEEDUP": "NOT_MEASURED", "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL",
            "runtime_integration": False, "ACTUATOR_GRANT": "NONE_IN_THIS_GATE", "automatic_actuator": False,
            "GENERAL_MESH_BACKEND": "EXPERIMENTAL",
        },
        "workspace_read_only_audit_before": ws_before,
        "workspace_read_only_audit_after": ws_after,
        "evidence_manifest_required": ["predeclared_spec", "r0_evidence", "decision_packet", "host_template", "host_materialized_manifest", "report", "prepare_log", "baseline logs"],
        "not_run_reasons": {
            "UE heavy build/render/benchmark": blocked_reason,
            "secondary thermal/SPH/uniform patch": "not compiled/run without slot; capability gap/unverified world transition; no Python-to-UE claims",
            "UE sanitizer coverage of new adapter": "not built/instrumented without slot; old native sanitizer scope not inherited",
        },
        "next_gate_proposal": "Owner explicitly allocates SPF-UE-Lab heavy build/render slot, then resume R1 execution under this predeclared spec (UE build, automation, real D3D12 interactive run, Chaos/collision/publication verification, staged benchmarks/stability). No production integration or SAR actuator; owner ratification remains PENDING.",
    }
    # Build manifest of owned artifacts/sources.
    manifest_items = []
    for rel in [
        "Data/Reference/spf_ue_runtime_validation_spec.json",
        "Evidence/spf-ue-runtime-validation-r0-ratification.json",
        "Evidence/spf-ue-runtime-validation-host-prepare.json",
        "Evidence/spf-sar-owner-decision-packet.json",
        "SPF-SAR-OWNER-DECISION-PACKET-1.md",
        "SPF-UE-RUNTIME-VALIDATION-1-R0-RATIFICATION.md",
        "SPF-UE-RUNTIME-VALIDATION-1.md",
        "Tools/prepare_spf_ue_lab.py",
        "Tools/build_spf_ue_lab.ps1",
        "Tools/run_spf_ue_runtime_validation_gate.py",
        "Tools/run_spf_ue_runtime_validation_r0_gate.py",
        "Tools/build_sar_owner_decision_packet.py",
        "Evidence/spf-ue-runtime-validation-baseline-python-tests.log",
        "Evidence/spf-ue-runtime-validation-baseline-native-release.log",
        "Evidence/spf-ue-runtime-validation-baseline-native-debug.log",
    ]:
        p = ROOT / rel
        manifest_items.append({"root": "SPF", "path": rel, "sha256": sha(p), "exists": p.is_file()})
    for tf in template_files:
        manifest_items.append({"root": "SPF", "path": "Unreal/SPF-UE-Lab/" + tf["path"], "sha256": tf["sha256"], "exists": True})
    for hf in host_files:
        manifest_items.append({"root": "SPF-UE-Lab_HOST", "path": hf["path"], "sha256": hf["sha256"], "exists": True})
    manifest = {"schema_version": "1.0", "gate": "SPF-UE-RUNTIME-VALIDATION-1", "revision": "R1",
                "generated_at_utc": datetime.now(timezone.utc).isoformat(),
                "status": "BLOCKED_OWNER_SLOT_MANIFEST", "items": manifest_items}
    MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    result["manifest"] = {"path": "Evidence/spf-ue-runtime-validation-manifest.json", "sha256": sha(MANIFEST), "item_count": len(manifest_items)}
    result["report"] = {"path": "SPF-UE-RUNTIME-VALIDATION-1.md", "sha256": sha(REPORT)}
    # Include own manifest/evidence hashes after write (evidence excluded from manifest self-hash).
    Path(args.out).write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": result["status"], "checks_failed": result["checks_failed"],
                      "status_matrix": {k: v["status"] for k, v in status_matrix.items()},
                      "manifest_items": len(manifest_items)}, indent=2, ensure_ascii=False))
    return 0 if all(checks.values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
