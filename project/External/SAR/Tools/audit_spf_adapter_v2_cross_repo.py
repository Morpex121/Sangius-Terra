#!/usr/bin/env python3
"""Cross-repository read-only audit for SAR-ADAPTER-V2-MIGRATION-1.

Verifies:
- vendored SPF-SAR-2.0 snapshot against pinned SPF commit blobs via git show;
- migration packet pinned SAR baseline blob hashes via git show (read-only);
- SAR baseline provenance (expected base vs actual preflight/current head);
- read-only observation of Game (or NOT_INSPECTED if unavailable).
Writes nothing to SPF/Game. Optionally writes Evidence/spf-adapter-v2-cross-repo.json.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
from sar import spf_contract_v2 as v2  # noqa: E402

SPF = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
GAME = Path("C:/Users/Hasee/Desktop/projekt/Game")
EXPECTED_SAR_BASE = "bbed321a4012885e7138f7a50497f9ff4a917856"
PREFLIGHT_SAR_HEAD = "f822eda663edc728846c8dfdcb0d162921fb3ad4"


def _git(repo: Path, *args: str) -> tuple[int, str]:
    p = subprocess.run(["git", "-C", str(repo), *args], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
    return p.returncode, p.stdout.strip()


def _git_blob(repo: Path, commit: str, path: str) -> bytes | None:
    p = subprocess.run(["git", "-C", str(repo), "show", f"{commit}:{path}"],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    return p.stdout if p.returncode == 0 else None


def audit(spf_path: Path = SPF, game_path: Path = GAME) -> dict[str, Any]:
    manifest = v2.provenance_audit(cross_repo=False)
    packet = v2._load(v2.MIGRATION_PATH)

    # 1. Vendored snapshot vs pinned SPF git objects (read-only).
    spf_commit = None
    spf_check: dict[str, Any] = {"available": False, "status": "NOT_INSPECTED"}
    if (spf_path / ".git").exists():
        rc, out = _git(spf_path, "rev-parse", f"{v2.PINNED_SPF_COMMIT_SHORT}^{{commit}}")
        spf_commit = out if rc == 0 else None
        entries = []
        mismatches = []
        prov = v2._load(v2.PROVENANCE_PATH)
        for e in prov.get("entries", []):
            data = _git_blob(spf_path, v2.PINNED_SPF_COMMIT, e["source_path"])
            if data is None:
                mismatches.append({"source_path": e["source_path"], "error": "missing_in_git_object"})
                continue
            h = hashlib.sha256(data).hexdigest()
            ok = h == e["sha256"]
            entries.append({"source_path": e["source_path"], "sha256": h, "match": ok})
            if not ok:
                mismatches.append({"source_path": e["source_path"], "expected": e["sha256"], "actual": h})
        rc_head, live_head = _git(spf_path, "rev-parse", "HEAD")
        rc_status, live_status = _git(spf_path, "status", "--porcelain")
        spf_check = {
            "available": True,
            "status": "PASS" if spf_commit == v2.PINNED_SPF_COMMIT and not mismatches else "FAIL",
            "pinned_commit": v2.PINNED_SPF_COMMIT,
            "pinned_short": v2.PINNED_SPF_COMMIT_SHORT,
            "resolved_commit": spf_commit,
            "commit_resolves_uniquely": spf_commit == v2.PINNED_SPF_COMMIT,
            "entries_checked": len(entries),
            "mismatches": mismatches,
            "live_head_read_only": live_head if rc_head == 0 else None,
            "working_tree_dirty_entries_observed_without_write": len(live_status.splitlines()) if rc_status == 0 and live_status else 0,
            "note": "SAR read only pinned git objects via git show; parallel SPF working-tree changes are external and not used for vendoring.",
        }

    # 2. Migration packet pinned SAR baseline blob hashes via git show (read-only).
    sar_pinned = packet.get("sar_observed", {}).get("file_sha256_at_pinned_commit", {})
    baseline_rows = []
    base_bad = []
    for path, expected in sar_pinned.items():
        data = _git_blob(ROOT, EXPECTED_SAR_BASE, path)
        actual = hashlib.sha256(data).hexdigest() if data is not None else None
        ok = actual == expected
        baseline_rows.append({"path": path, "expected_sha256": expected, "git_show_sha256": actual, "match": ok})
        if not ok:
            base_bad.append(path)
    rc_anc, _ = _git(ROOT, "merge-base", "--is-ancestor", EXPECTED_SAR_BASE, PREFLIGHT_SAR_HEAD)
    rc_log, changed = _git(ROOT, "diff", "--name-only", f"{EXPECTED_SAR_BASE}..{PREFLIGHT_SAR_HEAD}")
    rc_cur, current_head = _git(ROOT, "rev-parse", "HEAD")
    rc_cur_status, cur_status = _git(ROOT, "status", "--porcelain")
    sar_baseline = {
        "status": "PASS" if not base_bad else "FAIL",
        "expected_base_commit": EXPECTED_SAR_BASE,
        "actual_preflight_head": PREFLIGHT_SAR_HEAD,
        "head_at_audit": current_head if rc_cur == 0 else None,
        "expected_base_is_ancestor_of_preflight": rc_anc == 0,
        "provenance_note": "Expected base bbed321 is a linear ancestor of actual SAR preflight head f822eda (SAR-UE-SHADOW-RHI-1 continuation); no reset/stash performed.",
        "changed_paths_expected_base_to_preflight": changed.splitlines() if rc_log == 0 and changed else [],
        "pinned_baseline_blob_hashes": baseline_rows,
        "pinned_baseline_hash_mismatches": base_bad,
        "note": "Migration packet SAR mock hashes are historical baseline blobs at bbed321; migrated adapter files intentionally differ after this gate.",
        "current_worktree_dirty_entries_count": len(cur_status.splitlines()) if rc_cur_status == 0 and cur_status else 0,
    }

    # 3. Game read-only observation (never enter for implementation).
    game_obs: dict[str, Any] = {"status": "NOT_INSPECTED", "read_only": True}
    if (game_path / ".git").exists():
        rc_h, head = _git(game_path, "rev-parse", "HEAD")
        rc_s, status = _git(game_path, "status", "--porcelain")
        game_obs = {
            "status": "OBSERVED_READ_ONLY",
            "path": str(game_path).replace("\\", "/"),
            "head": head if rc_h == 0 else None,
            "working_tree_dirty_entries_count": len(status.splitlines()) if rc_s == 0 and status else 0,
            "note": "Read-only git observation only; SAR wrote nothing to Game.",
        }

    checks = {
        "vendored_provenance_self_audit": manifest["status"] == "PASS",
        "spf_cross_repo_audit": spf_check.get("status") == "PASS",
        "sar_pinned_baseline_hashes": sar_baseline["status"] == "PASS",
        "expected_base_ancestor": sar_baseline["expected_base_is_ancestor_of_preflight"],
    }
    return {
        "gate": "SAR-ADAPTER-V2-MIGRATION-1-CROSS-REPO-AUDIT",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "pinned_spf_commit": v2.PINNED_SPF_COMMIT,
        "vendored_provenance": manifest,
        "spf_cross_repo": spf_check,
        "sar_baseline": sar_baseline,
        "game_read_only_observation": game_obs,
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    }


def main() -> int:
    result = audit()
    if "--write" in sys.argv:
        out = ROOT / "Evidence" / "spf-adapter-v2-cross-repo.json"
        out.parent.mkdir(exist_ok=True)
        out.write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if result["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
