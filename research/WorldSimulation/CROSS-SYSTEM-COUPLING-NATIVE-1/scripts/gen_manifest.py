#!/usr/bin/env python3
"""Generate manifest.json with raw SHA256 + git blob SHA1, LF policy enforced.
manifest.json excludes itself by documented rule; __pycache__ is forbidden."""
from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REL_PREFIX = "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-1"
TEXT_EXT = {".md", ".json", ".py", ".cpp", ".h", ".hpp", ".txt", ".lg", ".gitattributes"}


def git_blob_sha1(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\x00")
    h.update(data)
    return h.hexdigest()


def collect():
    files = []
    for root, dirs, names in os.walk(PKG):
        dirs[:] = sorted(d for d in dirs if d != "__pycache__")
        for n in sorted(names):
            if n.endswith(".pyc"):
                continue
            full = os.path.join(root, n)
            rel = os.path.relpath(full, PKG).replace("\\", "/")
            if rel == "manifest.json":
                continue
            files.append((rel, full))
    return sorted(files)


def main() -> int:
    for root, dirs, names in os.walk(PKG):
        if "__pycache__" in dirs:
            print("FORBIDDEN __pycache__ present; remove before manifest", root)
            return 2
    entries = []
    for rel, full in collect():
        data = open(full, "rb").read()
        ext = os.path.splitext(rel)[1].lower()
        if rel.endswith(".gitattributes"):
            ext = ".gitattributes"
        if ext in TEXT_EXT and b"\r" in data:
            print(f"CRLF/CR found in text file {rel}; LF-only policy fails")
            return 3
        entries.append({
            "path": REL_PREFIX + "/" + rel,
            "relative_path": rel,
            "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
            "git_blob_sha1": git_blob_sha1(data),
            "lf_only": b"\r" not in data,
        })
    try:
        head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=PKG).decode().strip()
    except Exception:
        head = "UNKNOWN"
    manifest = {
        "schema": "cross-system-coupling-native-1.manifest.v1",
        "task": "CROSS-SYSTEM-COUPLING-NATIVE-1",
        "generated_utc": "2026-12-24",
        "branch": "terralab/cross-system-coupling-native-1",
        "base_sha": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "head_at_manifest_generation": head,
        "package_root": REL_PREFIX,
        "hash_algorithms": {
            "sha256": "sha256(exact raw file bytes)",
            "git_blob_sha1": "sha1('blob ' + ascii(bytes) + NUL + raw bytes)",
        },
        "lf_policy": "All listed text/source/json/py/md files must contain LF only (no CR). Verification fails hard; no CRLF fallback and no masking.",
        "self_exclusion": ["Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-1/manifest.json"],
        "excluded_dirs": ["__pycache__"],
        "file_count": len(entries),
        "files": entries,
    }
    out = os.path.join(PKG, "manifest.json")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    print(f"manifest written: {len(entries)} files")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
