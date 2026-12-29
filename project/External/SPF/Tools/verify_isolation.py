#!/usr/bin/env python3
"""Read-only isolation check: no links to source, source repo observed read-only."""
from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = Path(r"C:/Users/Hasee/Desktop/projekt/Game")


def git_readonly(*args: str) -> tuple[int, str, str]:
    proc = subprocess.run(
        ["git", "-C", str(SRC), *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=30,
        check=False,
    )
    return proc.returncode, proc.stdout, proc.stderr


def run(write: bool = False) -> dict:
    baseline = json.loads((ROOT / "Evidence" / "isolation-baseline.json").read_text(encoding="utf-8"))
    symlinks = []
    multilink = []
    files_checked = 0
    for p in ROOT.rglob("*"):
        if ".git" in p.parts:
            continue
        if p.is_symlink():
            symlinks.append(str(p.relative_to(ROOT)).replace("\\", "/"))
            continue
        if not p.is_file():
            continue
        files_checked += 1
        try:
            st = p.stat()
            # Windows NTFS hard link count is 1 for regular copied files.
            if getattr(st, "st_nlink", 1) > 1:
                multilink.append(
                    {
                        "path": str(p.relative_to(ROOT)).replace("\\", "/"),
                        "st_nlink": st.st_nlink,
                    }
                )
        except OSError:
            pass
    rc_head, out_head, _ = git_readonly("rev-parse", "HEAD")
    head_now = out_head.strip() if rc_head == 0 else None
    rc_status, out_status, _ = git_readonly("status", "--porcelain=v1", "--untracked-files=no")
    tracked_status = out_status if rc_status == 0 else ""
    rc_tree, out_tree, _ = git_readonly("rev-parse", baseline["requested_snapshot_commit"] + "^{tree}")
    snapshot_tree_now = out_tree.strip() if rc_tree == 0 else None
    rc_obj, _, _ = git_readonly("cat-file", "-e", baseline["requested_snapshot_commit"] + "^{commit}")
    result = {
        "status": "PASS" if (not symlinks and not multilink and snapshot_tree_now == baseline["commit_tree"] and rc_obj == 0) else "FAIL",
        "checked_at_utc": datetime.now(timezone.utc).isoformat(),
        "spf_repo_files_checked_for_links": files_checked,
        "symlinks_found": symlinks,
        "hardlink_candidates_found": multilink,
        "source_repository": baseline["source_repo"],
        "baseline_source_head": baseline["source_head_at_copy"],
        "source_head_observed_readonly": head_now,
        "source_head_changed_by_parallel_work": head_now != baseline["source_head_at_copy"],
        "snapshot_commit": baseline["requested_snapshot_commit"],
        "snapshot_commit_object_exists": rc_obj == 0,
        "snapshot_tree_expected": baseline["commit_tree"],
        "snapshot_tree_observed": snapshot_tree_now,
        "source_tracked_worktree_status_observed": tracked_status.splitlines(),
        "source_policy_executed": [
            "git ls-tree/cat-file/rev-parse/status (read-only)",
            "no checkout/reset/clean/stash/snapshot/commit on source",
            "no writes to source tree",
        ],
        "parallel_changes_note": "Other agents may legitimately continue working in source; tracked status/HEAD changes are reported, not treated as SPF modifications.",
    }
    if write:
        out = ROOT / "Evidence" / "isolation-check.json"
        out.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return result


if __name__ == "__main__":
    res = run(write="--write" in sys.argv)
    print(json.dumps(res, indent=2, ensure_ascii=True))
    sys.exit(0 if res["status"] == "PASS" else 1)
