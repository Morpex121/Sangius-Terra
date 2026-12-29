#!/usr/bin/env python3
"""Independent read-only verification of manifest.json (recomputes Git blob SHA-1 and SHA-256)."""
from __future__ import annotations

import hashlib
import json
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
MANIFEST = os.path.join(ROOT, "manifest.json")


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(f"blob {len(data)}\0".encode("ascii") + data).hexdigest()


def main() -> int:
    with open(MANIFEST, encoding="utf-8") as f:
        manifest = json.load(f)
    ok = 0
    bad = []
    listed = set()
    for entry in manifest["files"]:
        rel = entry["path"]
        listed.add(rel)
        full = os.path.join(ROOT, rel)
        if not os.path.isfile(full):
            bad.append((rel, "missing"))
            continue
        with open(full, "rb") as f:
            data = f.read()
        if len(data) != entry["size"]:
            bad.append((rel, f"size {len(data)} != {entry['size']}"))
            continue
        if git_blob_sha1(data) != entry["git_blob_sha1"]:
            bad.append((rel, "git_blob_sha1 mismatch"))
            continue
        if hashlib.sha256(data).hexdigest() != entry["sha256"]:
            bad.append((rel, "sha256 mismatch"))
            continue
        ok += 1
    # Detect unlisted deliverables (excluding manifest and caches).
    actual = set()
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d != "__pycache__"]
        for name in filenames:
            if name.endswith(".pyc"):
                continue
            rel = os.path.relpath(os.path.join(dirpath, name), ROOT).replace("\\", "/")
            if rel != "manifest.json":
                actual.add(rel)
    unlisted = sorted(actual - listed)
    missing_from_disk = sorted(listed - actual)
    summary = {"manifest_file_count": manifest["file_count"], "verified": ok,
               "bad": bad, "unlisted": unlisted, "listed_missing": missing_from_disk,
               "ok": not bad and not unlisted and not missing_from_disk and ok == manifest["file_count"]}
    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0 if summary["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
