"""Build manifest.json: raw SHA-256 + git blob SHA-1, explicit LF policy.

Rule: manifest.json excludes itself from its own list (documented self-hash rule:
self hash cannot be stored inside itself without fixed-point ambiguity). __pycache__
and *.pyc are excluded. Every listed file must use LF line endings (no CRLF bytes).
"""
from __future__ import annotations

import hashlib
import json
import os
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)
MANIFEST = os.path.join(PKG, "manifest.json")


def walk_files():
    for root, dirs, files in os.walk(PKG):
        dirs[:] = sorted(d for d in dirs if d != "__pycache__")
        for name in sorted(files):
            if name.endswith(".pyc"):
                continue
            path = os.path.join(root, name)
            rel = os.path.relpath(path, PKG).replace(os.sep, "/")
            if rel == "manifest.json":
                continue
            yield path, rel


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(b"blob " + str(len(data)).encode("ascii") + b"\0" + data).hexdigest()


def main() -> int:
    entries = []
    for path, rel in walk_files():
        with open(path, "rb") as fh:
            data = fh.read()
        crlf = b"\r\n" in data
        entries.append({
            "path": rel,
            "size_bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
            "git_blob_sha1": git_blob_sha1(data),
            "lf_policy": "LF",
            "has_crlf": crlf,
        })
    entries.sort(key=lambda e: e["path"])
    manifest = {
        "schema": "physical-crafting-rd1.manifest.v1",
        "baseline_sha": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "self_exclusion": "manifest.json is excluded from entries (a file cannot contain its own SHA-256 without fixed-point ambiguity); verify_manifest validates every listed entry and reports manifest.json independently.",
        "excluded_patterns": ["manifest.json", "__pycache__/**", "*.pyc"],
        "lf_policy": "all listed text/source/json/cpp/md files must be UTF-8-compatible bytes with LF only; any CRLF is a verification FAIL (no fallback).",
        "count": len(entries),
        "files": entries,
    }
    with open(MANIFEST, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(manifest, fh, indent=1, sort_keys=True, ensure_ascii=True)
        fh.write("\n")
    print(json.dumps({"count": len(entries), "crlf_files": [e["path"] for e in entries if e["has_crlf"]]}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
