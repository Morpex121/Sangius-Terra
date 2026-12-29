#!/usr/bin/env python3
"""Generate manifest.json binding every deliverable to Git blob SHA-1 and SHA-256."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
MANIFEST = os.path.join(ROOT, "manifest.json")
EXCLUDE_DIRS = {"__pycache__", ".git"}


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(f"blob {len(data)}\0".encode("ascii") + data).hexdigest()


def walk_files():
    out = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = sorted(d for d in dirnames if d not in EXCLUDE_DIRS)
        for name in sorted(filenames):
            if name.endswith(".pyc"):
                continue
            full = os.path.join(dirpath, name)
            rel = os.path.relpath(full, ROOT).replace("\\", "/")
            if rel == "manifest.json":
                continue
            out.append(rel)
    return sorted(out)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--candidate-sha", default=None, help="explicit frozen/reviewed candidate commit SHA")
    args = ap.parse_args(argv)
    files = []
    for rel in walk_files():
        full = os.path.join(ROOT, rel)
        with open(full, "rb") as f:
            data = f.read()
        files.append({
            "path": rel,
            "size": len(data),
            "git_blob_sha1": git_blob_sha1(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        })
    try:
        head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    except Exception:
        head = None
    manifest = {
        "gate": "WORLD-SIMULATION-RD-1",
        "manifest_format": "worldsim-rd-manifest/v1",
        "hash_algorithms": {"git_blob_sha1": "sha1('blob %d\\0' % len + bytes)", "sha256": "sha256(bytes)"},
        "note": "manifest.json cannot include its own hash; all other files are bound by raw bytes",
        "candidate_head_at_generation": head,
        "reviewed_candidate_commit": args.candidate_sha if args.candidate_sha else head,
        "file_count": len(files),
        "files": files,
    }
    with open(MANIFEST, "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(manifest, ensure_ascii=True, indent=2, sort_keys=True) + "\n")
    print(f"wrote manifest.json with {len(files)} files")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
