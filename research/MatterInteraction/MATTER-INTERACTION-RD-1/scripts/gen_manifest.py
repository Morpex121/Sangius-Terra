#!/usr/bin/env python3
"""Generate manifest.json bound to staged Git blob bytes (run after git add)."""

from __future__ import annotations

import hashlib
import json
import subprocess
from pathlib import Path

PKG = Path(__file__).resolve().parents[1]
REPO = Path(subprocess.check_output(["git", "-C", str(PKG), "rev-parse", "--show-toplevel"], text=True).strip())
PKG_REL = PKG.resolve().relative_to(REPO.resolve()).as_posix()
EXCLUDED = {"manifest.json"}


def git(*args: str) -> bytes:
    return subprocess.check_output(["git", "-C", str(REPO), *args])


def main() -> int:
    entries = []
    for path in sorted(p for p in PKG.rglob("*") if p.is_file()):
        rel = path.relative_to(PKG).as_posix()
        if rel in EXCLUDED or "__pycache__" in path.parts or path.suffix == ".pyc":
            continue
        repo_rel = f"{PKG_REL}/{rel}"
        out = git("ls-files", "-s", "--", repo_rel).decode("utf-8").strip()
        if not out:
            raise SystemExit(f"not staged: {rel}")
        oid = out.split(None, 3)[1]
        blob = git("cat-file", "blob", f":{repo_rel}")
        entries.append({
            "path": rel,
            "size_bytes": len(blob),
            "git_blob_oid": oid,
            "sha256_git_blob": hashlib.sha256(blob).hexdigest(),
        })
    required = [
        "REPORT.md", "SOURCE_MAP.md", "LICENSE_MATRIX.md", "SPEC.json",
        "ACCEPTANCE_MATRIX.json", "OPEN_BLOCKERS.json", "INTEGRATION_HANDOFF.md",
        "scripts/run_all", "tests/test_matter_rd.py", "raw/gate-c-results.json",
    ]
    paths = {e["path"] for e in entries}
    missing = [r for r in required if r not in paths]
    if missing:
        raise SystemExit(f"missing required in manifest: {missing}")
    manifest = {
        "schema": "matter-interaction-rd-1.manifest.v1",
        "gate": "E",
        "baseline_sha": "edf378e7f6949f5e3a51b5ea863ffaf34461367d",
        "package_root": PKG_REL,
        "format": "Git blob bytes: git_blob_oid=SHA-1 object id, sha256_git_blob=SHA-256 of exact git cat-file blob content",
        "self_excluded": ["manifest.json"],
        "required_files": required,
        "file_count": len(entries),
        "files": entries,
    }
    (PKG / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"manifest files={len(entries)} required_ok={not missing}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
