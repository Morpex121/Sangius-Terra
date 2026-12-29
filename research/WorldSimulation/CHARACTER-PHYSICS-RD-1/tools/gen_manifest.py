"""Generate manifest.json for CHARACTER-PHYSICS-RD-1.

Manifest format (canonical, explicit):
  - paths are relative to the package root, forward slashes, sorted
  - each entry has: path, size_bytes, sha256 (raw file bytes), git_blob_sha1
    (sha1 of b"blob <size>\\0" + raw bytes, i.e. git hash-object blob)
  - manifest.json itself and ephemeral run logs are excluded
  - independent verification is done by tools/verify_manifest.py
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
EXCLUDE = {
    "manifest.json",
    "raw/run_all.log",
    "raw/results.reproduced.json",
    "raw/unittest.reproduced.log",
    "raw/manifest_verify.reproduced.log",
}


def blob_sha1(data: bytes) -> str:
    return hashlib.sha1(b"blob " + str(len(data)).encode("ascii") + b"\0" + data).hexdigest()


def collect(pkg: Path) -> list[dict]:
    entries = []
    for p in sorted(pkg.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(pkg).as_posix()
        if rel in EXCLUDE or "__pycache__" in p.parts or rel.endswith(".pyc"):
            continue
        data = p.read_bytes()
        entries.append({
            "path": rel,
            "size_bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
            "git_blob_sha1": blob_sha1(data),
        })
    return entries


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(PKG / "manifest.json"))
    args = ap.parse_args()
    entries = collect(PKG)
    manifest = {
        "schema": "CHARACTER-PHYSICS-RD-1-manifest-v1",
        "canonical_format": "paths relative to package root; sha256 over raw bytes; git_blob_sha1 = sha1('blob <size>\\0' + bytes)",
        "base_sha": "edf378e7f6949f5e3a51b5ea863ffaf34461367d",
        "branch": "terralab/character-physics-rd-1",
        "worktree": "C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysics-RD-1",
        "file_count": len(entries),
        "files": entries,
    }
    Path(args.out).write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"manifest entries={len(entries)} -> {args.out}")


if __name__ == "__main__":
    main()
