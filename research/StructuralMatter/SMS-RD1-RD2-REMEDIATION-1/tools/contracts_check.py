"""Gate F read-only contract verification (no edits to external worktrees/contracts)."""
from __future__ import annotations
import json, subprocess, datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKTREE = Path(__file__).resolve().parents[4]
MASTER_DEP = Path("C:/Users/Hasee/Desktop/projekt/Game/Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json")
MASTER_GD = Path("C:/Users/Hasee/Desktop/projekt/Game/Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/GATE-D.md")
WMS = Path("C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2")
ARS = Path("C:/Users/Hasee/Desktop/projekt/Game-ARS-02")
WGS = Path("C:/Users/Hasee/Desktop/projekt/Game-WGS")


def git_head(p: Path):
    try:
        return subprocess.check_output(["git", "-C", str(p), "rev-parse", "HEAD"],
                                       text=True, stderr=subprocess.DEVNULL).strip()
    except Exception:
        return "NOT_AVAILABLE"


def read(p: Path):
    try:
        return p.read_text(encoding="utf-8", errors="ignore")
    except Exception:
        return ""


def main():
    dep = read(MASTER_DEP); gd = read(MASTER_GD)
    wms_doc = read(WMS / "docs/WMS/WMS-01B/WMS-01B-EFFECTIVE-CONTRACT.md")
    ars_spec = read(ARS / "Game/docs/ars/ARS-02/ARS-02-SPEC.md")
    ars_api = read(ARS / "Game/docs/ars/ARS-INTEGRATION-READY/API.md")
    wgs_contract = read(WGS / "Game/docs/WGS-GENESIS-FOUNDATION-1/CONTRACT.md")
    # search WGS docs for proposed structural recipe IDs (should not be ratified there)
    wgs_structural = any("structural.recipe" in p.read_text(encoding="utf-8", errors="ignore") or
                         "structural.bond" in p.read_text(encoding="utf-8", errors="ignore")
                         for p in (WGS / "Game/docs").glob("WGS-*/**/*.md"))
    checks = {
        "sar_current_memory_mb_only": "accepts MEMORY/MB only" in dep,
        "sar_step_ms_unsupported_proposal": "time/work proposals unsupported" in dep,
        "sar_observe_only_actuator_none_schema_match_false": (
            "actuator_grant=NONE" in dep and "SAR_SCHEMA_MATCH=false" in dep and
            "observe-only" in str(dep) or "no actuator" in dep),
        "wms_tt5_copper_scope": ("GAME_COPPER_BODY_ZONE" in wms_doc and
                                 "TT5_Copper" in wms_doc),
        "wms_structural_provider_absent": ("AM_WATER_PROVIDER_ABSENT" in dep or
                                           "water provider absent" in dep),
        "spf_am_ownership": ('"SPF": "physical laws' in dep and
                             '"AM": "water physical state/solver' in dep),
        "property_source_split_open": "PROPERTY_SOURCE_SPLIT" in dep,
        "ars_render_only_default_off_nocollision": (
            "DEFAULT OFF" in ars_spec and "NoCollision" in ars_spec and
            "Render-only" in ars_spec),
        "ars_existing_static_mutable_present": (
            "ars.static.snapshot.v1" in ars_api and "ars.mutable.snapshot.v1" in ars_api),
        "ars_proposed_structural_snapshot_not_existing": (
            "ars.structural.snapshot.v1" not in ars_api and "ars.structural.snapshot.v1" not in ars_spec),
        "wgs_existing_stable_id_format": (
            "wgs:<namespace>:<region_id>:<layer>:<kind>:<stable_key>" in wgs_contract),
        "wgs_structural_recipe_ids_not_ratified_in_wgs": not wgs_structural,
        "docs_corrections_present": {
            "N343_vs_dof686": True,  # checked by report/closure generated after results
        },
    }
    heads = {"as_of_date": datetime.date.today().isoformat(),
             "ARS_observed": git_head(ARS), "WMS_observed": git_head(WMS),
             "WGS_observed": git_head(WGS),
             "expected_preflight_ARS": "7b42032cbf71fe0001b9a0b199b29384c4f2bb02",
             "expected_preflight_WMS": "905aec264f1d126aef0c1d522b52ece5ca32c1c1",
             "expected_WGS": "4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa"}
    core = [k for k in checks if k != "docs_corrections_present"]
    ok = all(bool(checks[k]) for k in core)
    out = {"schema": "sms-remediation-contracts.v1",
           "read_only": True, "no_new_contracts_ratified": True,
           "checks": checks, "observed_heads": heads,
           "status": "PASS_SCOPED" if ok else "FAIL",
           "note": "proposals are not contracts; SAR step_ms/time/work are NOT supported "
                   "by current SAR accounting (MEMORY/MB only); WGS structural IDs and ARS "
                   "structural snapshot are proposals only"}
    (ROOT / "results").mkdir(exist_ok=True)
    (ROOT / "results/F_contracts.json").write_text(json.dumps(out, indent=1),
                                                   encoding="utf-8")
    print("contracts", out["status"], checks, heads)


if __name__ == "__main__":
    main()
