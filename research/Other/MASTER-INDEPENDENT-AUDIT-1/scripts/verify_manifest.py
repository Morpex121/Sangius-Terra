#!/usr/bin/env python3
"""Strict manifest verifier for MASTER-INDEPENDENT-AUDIT-1: raw SHA256 + git
blob SHA1, LF-only, completeness, self-exclusion, no fallback, no symlinks or
path traversal."""
from __future__ import annotations

import hashlib
import json
import os

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(PKG, "manifest.json")


def git_blob_sha1(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\x00")
    h.update(data)
    return h.hexdigest()


def main() -> int:
    if not os.path.exists(MANIFEST):
        print("FAIL manifest.json missing")
        return 1
    m = json.load(open(MANIFEST, encoding="utf-8"))
    errors = []
    entries = m.get("files", [])
    listed = set()
    for e in entries:
        rel = e["relative_path"]
        if rel.startswith("/") or ".." in rel.split("/") or ":" in rel:
            errors.append(f"BAD_PATH {rel}")
        listed.add(rel)
        full = os.path.join(PKG, rel)
        if os.path.islink(full):
            errors.append(f"SYMLINK {rel}")
        if not os.path.exists(full):
            errors.append(f"MISSING {rel}")
            continue
        data = open(full, "rb").read()
        if len(data) != e["bytes"]:
            errors.append(f"BYTES {rel}: {len(data)} != {e['bytes']}")
        sha = hashlib.sha256(data).hexdigest()
        if sha != e["sha256"]:
            errors.append(f"SHA256 {rel}: {sha} != {e['sha256']}")
        blob = git_blob_sha1(data)
        if blob != e["git_blob_sha1"]:
            errors.append(f"BLOB {rel}: {blob} != {e['git_blob_sha1']}")
        if b"\r" in data:
            errors.append(f"CRLF {rel}")
    actual = set()
    for root, dirs, names in os.walk(PKG):
        dirs[:] = sorted(d for d in dirs if d != "__pycache__")
        for n in sorted(names):
            if n.endswith(".pyc"):
                continue
            rel = os.path.relpath(os.path.join(root, n), PKG).replace("\\", "/")
            if rel == "manifest.json":
                continue
            actual.add(rel)
    for extra in sorted(actual - listed):
        errors.append(f"UNLISTED {extra}")
    for missing in sorted(listed - actual):
        errors.append(f"LISTED_ABSENT {missing}")
    if "manifest.json" in listed:
        errors.append("MANIFEST_NOT_SELF_EXCLUDED")
    if errors:
        for e in errors[:50]:
            print("FAIL", e)
        print(f"VERIFY: FAIL ({len(errors)} errors)")
        return 1
    print(f"VERIFY: OK files={len(entries)} lf_only=true no_fallback=true")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
