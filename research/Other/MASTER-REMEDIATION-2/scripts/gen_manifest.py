#!/usr/bin/env python3
"""Generate strict manifest for MASTER-REMEDIATION-2.

Hashes canonical deterministic evidence and all package sources/docs; excludes
manifest.json itself and raw/telemetry (explicit non-canonical timing storage).
LF-only, raw SHA256 + git blob SHA1, no fallback.
"""
from __future__ import annotations

import hashlib
import json
import os
import subprocess

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REL_PREFIX = "Game/docs/MASTER-REMEDIATION-2"
EXCLUDED_DIRS = ["__pycache__", "raw/telemetry"]
TEXT_EXT = {".md", ".json", ".py", ".cpp", ".h", ".hpp", ".txt", ".lg", ".gitattributes"}


def git_blob_sha1(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\x00")
    h.update(data)
    return h.hexdigest()


def is_excluded(rel: str) -> bool:
    if rel == "manifest.json":
        return True
    for d in EXCLUDED_DIRS:
        if rel == d or rel.startswith(d + "/"):
            return True
    return False


def collect():
    files = []
    for root, dirs, names in os.walk(PKG):
        rel_root = os.path.relpath(root, PKG).replace("\\", "/")
        for n in sorted(names):
            full = os.path.join(root, n)
            rel = os.path.relpath(full, PKG).replace("\\", "/")
            if is_excluded(rel):
                continue
            if n.endswith(".pyc"):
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
            "canonical": not rel.startswith("raw/telemetry"),
        })
    try:
        head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=PKG).decode().strip()
    except Exception:
        head = "UNKNOWN"
    manifest = {
        "schema": "master-remediation-2.manifest.v1",
        "task": "MASTER-REMEDIATION-2",
        "generated_utc": "2026-12-24",
        "branch": "terralab/master-remediation-2",
        "base_sha": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
        "head_at_manifest_generation": head,
        "package_root": REL_PREFIX,
        "hash_algorithms": {
            "sha256": "sha256(exact raw file bytes)",
            "git_blob_sha1": "sha1('blob ' + ascii(bytes) + NUL + raw bytes)",
        },
        "lf_policy": "All listed text/source/json/py/md files must contain LF only (no CR). Verification fails hard; no fallback.",
        "self_exclusion": [REL_PREFIX + "/manifest.json"],
        "excluded_non_canonical_dirs": ["raw/telemetry"],
        "excluded_dirs": ["__pycache__", "raw/telemetry"],
        "timing_policy": "raw/telemetry stores wall-clock timing telemetry with explicit provenance; it is NOT deterministic evidence and is excluded from this manifest.",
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
