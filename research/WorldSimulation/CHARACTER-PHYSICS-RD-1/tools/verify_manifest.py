"""Independently verify manifest.json against current package files.

Checks raw sha256, size, and git blob sha1 for every listed file; reports missing/extra files.
Exit 0 only if every entry matches and no unlisted non-ephemeral file exists.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--manifest", default=str(PKG / "manifest.json"))
    args = ap.parse_args()
    manifest = json.loads(Path(args.manifest).read_text(encoding="utf-8"))
    errors = []
    listed = set()
    for e in manifest["files"]:
        rel = e["path"]
        listed.add(rel)
        p = PKG / rel
        if not p.is_file():
            errors.append(f"MISSING {rel}")
            continue
        data = p.read_bytes()
        if len(data) != e["size_bytes"]:
            errors.append(f"SIZE {rel}: {len(data)} != {e['size_bytes']}")
        if hashlib.sha256(data).hexdigest() != e["sha256"]:
            errors.append(f"SHA256 {rel}")
        if blob_sha1(data) != e["git_blob_sha1"]:
            errors.append(f"GIT_BLOB {rel}")
    actual = set()
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(PKG).as_posix()
        if rel in EXCLUDE or "__pycache__" in p.parts or rel.endswith(".pyc"):
            continue
        actual.add(rel)
    for rel in sorted(actual - listed):
        errors.append(f"UNLISTED {rel}")
    for rel in sorted(listed - actual):
        errors.append(f"NOT_FOUND {rel}")
    if errors:
        print("MANIFEST_VERIFY: FAIL")
        for err in errors:
            print(" ", err)
        return 2
    print(f"MANIFEST_VERIFY: OK ({len(listed)} files, sha256 + git_blob_sha1 + size)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
