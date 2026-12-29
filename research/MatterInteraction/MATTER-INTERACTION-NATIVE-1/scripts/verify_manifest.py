#!/usr/bin/env python3
"""Verify MATTER-INTERACTION-NATIVE-1 manifest integrity and completeness."""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
DOC_DIR = ROOT / "Game" / "docs" / "MATTER-INTERACTION-NATIVE-1"
SRC_DIR = ROOT / "Game" / "Source" / "Game" / "Materials" / "Matter"
MANIFEST = DOC_DIR / "manifest.json"


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(f"blob {len(data)}\0".encode("ascii") + data).hexdigest()


def actual_paths() -> set[str]:
    out: set[str] = set()
    for base in (SRC_DIR, DOC_DIR):
        if not base.exists():
            continue
        for p in base.rglob("*"):
            if p.is_file() and p.resolve() != MANIFEST.resolve() and "__pycache__" not in p.parts:
                out.add(p.relative_to(ROOT).as_posix())
    return out


def main() -> int:
    errors: list[str] = []
    try:
        manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001
        print(f"RESULT=FAIL cannot read manifest: {exc}")
        return 1
    entries = manifest.get("entries", [])
    listed = set()
    if manifest.get("file_count") != len(entries):
        errors.append("file_count mismatch")
    for entry in entries:
        rel = entry.get("path", "")
        listed.add(rel)
        path = ROOT / rel
        if not path.is_file():
            errors.append(f"missing {rel}")
            continue
        data = path.read_bytes()
        if len(data) != entry.get("bytes"):
            errors.append(f"size mismatch {rel}")
        if git_blob_sha1(data) != entry.get("git_blob_sha1"):
            errors.append(f"git_blob_sha1 mismatch {rel}")
        if hashlib.sha256(data).hexdigest() != entry.get("sha256"):
            errors.append(f"sha256 mismatch {rel}")
    actual = actual_paths()
    for rel in sorted(actual - listed):
        errors.append(f"unlisted file {rel}")
    for rel in sorted(listed - actual):
        errors.append(f"stale entry {rel}")
    if errors:
        print("RESULT=FAIL")
        for e in errors:
            print(" -", e)
        return 1
    print(f"RESULT=PASS entries={len(entries)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
