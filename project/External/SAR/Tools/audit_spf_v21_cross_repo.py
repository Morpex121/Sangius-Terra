#!/usr/bin/env python3
"""Read-only cross-repository provenance audit for SAR-SPF-AUDIT-REMEDIATION-1.

Verifies pinned SPF-SAR-2.1 tag/commit and vendored bytes via git show; old SPF
pin/legacy/v2.0 bytes; pinned SAR baseline hashes at bbed321; historical SAR git
blob defect at audited target e08ef; Game read-only observation. Writes nothing
to SPF/Game; optionally writes Evidence/spf-adapter-v21-cross-repo.json.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
from sar import spf_contract_v21 as v21  # noqa: E402

SPF = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
GAME = Path("C:/Users/Hasee/Desktop/projekt/Game")
EXPECTED_SAR_BASE = "bbed321a4012885e7138f7a50497f9ff4a917856"
PREFLIGHT_SAR_HEAD = "f822eda663edc728846c8dfdcb0d162921fb3ad4"


def _run(repo: Path, args: list[str], text: bool = True):
    p = subprocess.run(["git", "-C", str(repo), *args], stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       text=text, encoding="utf-8" if text else None,
                       errors="replace" if text else None, timeout=60)
    return p


def _blob(repo: Path, commit: str, path: str) -> bytes | None:
    p = _run(repo, ["show", f"{commit}:{path}"], text=False)
    return p.stdout if p.returncode == 0 else None


def audit() -> dict:
    prov = v21.load_json(v21.PROVENANCE_PATH)
    checks: dict[str, bool] = {}
    spf_info: dict = {"available": False, "status": "NOT_INSPECTED"}
    if (SPF / ".git").exists():
        pin_tag = _run(SPF, ["rev-parse", f"refs/tags/{v21.PINNED_SPF_TAG}^{{commit}}"])
        pin_commit = _run(SPF, ["rev-parse", f"{v21.PINNED_SPF_COMMIT}^{{commit}}"])
        pin_type = _run(SPF, ["cat-file", "-t", v21.PINNED_SPF_COMMIT])
        head = _run(SPF, ["rev-parse", "HEAD"])
        status = _run(SPF, ["status", "--porcelain"])
        tag_ok = (pin_tag.returncode == 0 and pin_tag.stdout.strip() == v21.PINNED_SPF_COMMIT
                  and pin_commit.returncode == 0 and pin_commit.stdout.strip() == v21.PINNED_SPF_COMMIT
                  and pin_type.returncode == 0 and pin_type.stdout.strip() == "commit")
        entries_bad = []
        for e in prov.get("entries", []):
            data = _blob(SPF, v21.PINNED_SPF_COMMIT, e["source_path"])
            if data is None or v21.sha256_bytes(data) != e["sha256"]:
                entries_bad.append({"source_path": e["source_path"],
                                    "actual": v21.sha256_bytes(data) if data is not None else None,
                                    "expected": e["sha256"]})
        old_bad = []
        for path, expected in [
            ("Integration/SAR/spf-sar-contract.v2.schema.json", v21.OLD_V2_SCHEMA_SHA),
            ("Integration/SAR/spf-sar-migration-packet.json", v21.OLD_V2_MIGRATION_SHA),
            ("Integration/SAR/spf-sar-interface.schema.json", v21.LEGACY_V1_SCHEMA_SHA),
            ("Integration/SAR/spf-sar-interface.fixture.json", v21.LEGACY_V1_FIXTURE_SHA),
        ]:
            data = _blob(SPF, v21.OLD_SPF_PIN, path)
            if data is None or v21.sha256_bytes(data) != expected:
                old_bad.append({"path": path, "actual": v21.sha256_bytes(data) if data else None,
                                "expected": expected})
        checks["spf_tag_resolves_exact_pin"] = tag_ok
        checks["spf_v21_entries_byte_match_pinned_blobs"] = len(entries_bad) == 0
        checks["spf_old_pin_legacy_and_v20_immutable"] = len(old_bad) == 0
        spf_info = {
            "available": True,
            "status": "PASS" if tag_ok and not entries_bad and not old_bad else "FAIL",
            "tag": v21.PINNED_SPF_TAG,
            "pinned_commit": v21.PINNED_SPF_COMMIT,
            "tag_resolved_commit": pin_tag.stdout.strip() if pin_tag.returncode == 0 else None,
            "tag_resolves_exact_pin": tag_ok,
            "entries_checked": len(prov.get("entries", [])),
            "entry_mismatches": entries_bad,
            "old_pin": v21.OLD_SPF_PIN,
            "old_blob_mismatches": old_bad,
            "live_head_read_only": head.stdout.strip() if head.returncode == 0 else None,
            "working_tree_dirty_entries_observed_without_write": len(status.stdout.splitlines())
                if status.returncode == 0 and status.stdout.strip() else 0,
            "method": "read-only git show <exact pin>:<path>; no SPF writes",
        }
    else:
        checks["spf_tag_resolves_exact_pin"] = False
        checks["spf_v21_entries_byte_match_pinned_blobs"] = False
        checks["spf_old_pin_legacy_and_v20_immutable"] = False

    # SAR baseline / historical defect via read-only git objects.
    packet = v21.load_json(v21.MIGRATION_PATH)
    baseline_rows = []
    baseline_bad = []
    for path, expected in packet.get("sar_observed", {}).get("file_sha256_at_pinned_commit", {}).items():
        data = _blob(ROOT, EXPECTED_SAR_BASE, path)
        actual = v21.sha256_bytes(data) if data is not None else None
        baseline_rows.append({"path": path, "expected": expected, "actual": actual,
                              "match": actual == expected})
        if actual != expected:
            baseline_bad.append(path)
    hist_blob = _blob(ROOT, v21.AUDITED_SAR_COMMIT,
                      "Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json")
    hist_blob_sha = v21.sha256_bytes(hist_blob) if hist_blob is not None else None
    anc_base = _run(ROOT, ["merge-base", "--is-ancestor", EXPECTED_SAR_BASE, PREFLIGHT_SAR_HEAD])
    anc_target = _run(ROOT, ["merge-base", "--is-ancestor", PREFLIGHT_SAR_HEAD, v21.AUDITED_SAR_COMMIT])
    checks["sar_baseline_hashes_match_bbed321"] = len(baseline_bad) == 0
    checks["historical_sar_blob_defect_recorded"] = (
        hist_blob_sha == "c458366b4ddd3ee118ef03b8103e8b9699be84efee4a884aa27c811cc4ace112")
    checks["sar_ancestry_chain"] = anc_base.returncode == 0 and anc_target.returncode == 0

    game_obs = {"status": "NOT_INSPECTED", "read_only": True}
    if (GAME / ".git").exists():
        gh = _run(GAME, ["rev-parse", "HEAD"])
        gs = _run(GAME, ["status", "--porcelain"])
        game_obs = {
            "status": "OBSERVED_READ_ONLY",
            "path": str(GAME).replace("\\", "/"),
            "head": gh.stdout.strip() if gh.returncode == 0 else None,
            "working_tree_dirty_entries_count": len(gs.stdout.splitlines())
                if gs.returncode == 0 and gs.stdout.strip() else 0,
            "note": "Read-only git observation only; SAR writes nothing to Game.",
        }

    return {
        "gate": "SAR-SPF-AUDIT-REMEDIATION-1-CROSS-REPO-AUDIT",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "spf_cross_repo": spf_info,
        "sar_provenance": {
            "expected_base_commit": EXPECTED_SAR_BASE,
            "preflight_head": PREFLIGHT_SAR_HEAD,
            "audited_target_commit": v21.AUDITED_SAR_COMMIT,
            "head_at_audit": "OMITTED_PRE_COMMIT_WORKTREE; final gate commit SHA reported externally after commit",
            "expected_base_is_ancestor_of_preflight": anc_base.returncode == 0,
            "preflight_is_ancestor_of_audited_target": anc_target.returncode == 0,
            "baseline_blob_hash_rows": baseline_rows,
            "baseline_mismatches": baseline_bad,
            "historical_old_v2_schema_sar_git_blob_sha256": hist_blob_sha,
            "historical_defect_note": "SAR commit e08ef stored normalized LF bytes c458... instead of canonical SPF blob 3de6...; retained as historical fact and fixed in final tree via .gitattributes -text.",
        },
        "game_read_only_observation": game_obs,
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    }


def main() -> int:
    res = audit()
    if "--write" in sys.argv:
        out = ROOT / "Evidence" / "spf-adapter-v21-cross-repo.json"
        out.write_text(json.dumps(res, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(res, indent=2, ensure_ascii=False))
    return 0 if res["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
