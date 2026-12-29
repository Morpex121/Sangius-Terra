#!/usr/bin/env python3
"""Read-only provenance check: detect new source changes without syncing/writing."""
from __future__ import annotations

import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = Path(r"C:/Users/Hasee/Desktop/projekt/Game")
CHECKED_PATHS = [
    "Game/Source/Game/Materials/MaterialProfile.h",
    "Game/Source/Game/Materials/MaterialProfile.cpp",
    "Game/Source/Game/Materials/MaterialStateComponent.cpp",
    "Game/Source/Game/Data/MaterialData.h",
    "Game/Source/Game/Data/MaterialData.cpp",
    "Game/Source/Game/Physics/PhysicalUnits.h",
    "Game/docs/data/materials.csv",
]


def git(*args: str) -> tuple[int, bytes, str]:
    proc = subprocess.run(
        ["git", "-C", str(SRC), *args],
        capture_output=True,
        timeout=30,
        check=False,
    )
    return proc.returncode, proc.stdout, proc.stderr.decode("utf-8", "replace")


def git_text(*args: str) -> str | None:
    rc, out, _ = git(*args)
    return out.decode().strip() if rc == 0 else None


def run(write: bool = False) -> dict:
    mig = json.loads((ROOT / "Data" / "Knowledge" / "source_migration.json").read_text(encoding="utf-8"))
    copied = mig["source_commit_copied"]
    head_now = git_text("rev-parse", "HEAD")
    spf_head = git_text("-C", str(ROOT), "rev-parse", "HEAD") if (ROOT / ".git").exists() else None
    if spf_head is None:
        proc = subprocess.run(
            ["git", "-C", str(ROOT), "rev-parse", "HEAD"],
            capture_output=True,
            text=True,
            timeout=10,
            check=False,
        )
        spf_head = proc.stdout.strip() if proc.returncode == 0 else None
    paths = []
    for path in CHECKED_PATHS:
        ref = ROOT / "Reference" / path
        copied_sha = hashlib.sha256(ref.read_bytes()).hexdigest() if ref.exists() else None
        rc, data, _ = git("show", f"{head_now}:{path}") if head_now else (1, b"", "")
        current_sha = hashlib.sha256(data).hexdigest() if rc == 0 else None
        paths.append(
            {
                "source_path": path,
                "copied_commit_sha256": copied_sha,
                "observed_head_sha256": current_sha,
                "changed_since_copied_commit": copied_sha != current_sha,
            }
        )
    commits_since = []
    if head_now and head_now != copied:
        commits_since = [
            line
            for line in (git_text("log", "--oneline", f"{copied}..{head_now}", "--", "Game/Source/Game", "Game/docs/data/materials.csv") or "").splitlines()
            if line.strip()
        ]
    result = {
        "status": "OK",
        "checked_at_utc": datetime.now(timezone.utc).isoformat(),
        "read_only": True,
        "source_repository": str(SRC).replace("\\", "/"),
        "source_commit_copied": copied,
        "source_head_observed_now_readonly": head_now,
        "spf_git_head": spf_head,
        "source_head_changed": head_now != copied,
        "commits_since_copy": commits_since[:50],
        "checked_source_paths": paths,
        "action": "read-only report only; no automatic sync, overwrite or back-write is performed",
    }
    if write:
        out = ROOT / "Evidence" / "source-check.json"
        out.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return result


if __name__ == "__main__":
    res = run(write="--write" in sys.argv)
    print(json.dumps(res, indent=2, ensure_ascii=True))
    sys.exit(0)
