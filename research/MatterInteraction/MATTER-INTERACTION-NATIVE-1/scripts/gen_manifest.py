#!/usr/bin/env python3
"""Generate MATTER-INTERACTION-NATIVE-1 manifest (stdlib only, no build/test run)."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]  # .../Game-MatterInteraction-Native-1
DOC_DIR = ROOT / "Game" / "docs" / "MATTER-INTERACTION-NATIVE-1"
SRC_DIR = ROOT / "Game" / "Source" / "Game" / "Materials" / "Matter"
MANIFEST = DOC_DIR / "manifest.json"


def git_blob_sha1(data: bytes) -> str:
    hdr = f"blob {len(data)}\0".encode("ascii")
    return hashlib.sha1(hdr + data).hexdigest()


def collect() -> list[Path]:
    files: list[Path] = []
    for base in (SRC_DIR, DOC_DIR):
        if not base.exists():
            continue
        for p in sorted(base.rglob("*")):
            if p.is_file() and p.resolve() != MANIFEST.resolve() and "__pycache__" not in p.parts:
                files.append(p)
    return sorted(files, key=lambda p: p.relative_to(ROOT).as_posix())


def main() -> None:
    entries = []
    for path in collect():
        data = path.read_bytes()
        entries.append({
            "path": path.relative_to(ROOT).as_posix(),
            "bytes": len(data),
            "git_blob_sha1": git_blob_sha1(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        })
    manifest = {
        "schema": "matter-interaction-native-1.manifest.v1",
        "baseline_sha": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "rd_source_sha": "becf3ed7768305ee001b4a19493574fd937ed30e",
        "branch": "terralab/matter-interaction-native-1",
        "verdict": "NATIVE_SOURCE_CANDIDATE_UNVERIFIED",
        "flags": {
            "INDEPENDENT_REVIEW_PENDING": True,
            "BUILD": "NOT_RUN",
            "TEST_EXECUTION": "NOT_RUN",
            "RUNTIME": "NOT_RUN",
            "GPU_RHI": "NOT_RUN",
            "PRODUCTION_ACCEPTANCE": False,
            "PASS_STATIC": True,
        },
        "hash_algorithms": {
            "git_blob_sha1": "sha1(b'blob ' + ascii(len bytes) + b'\\0' + file_bytes)",
            "sha256": "sha256(file_bytes)",
        },
        "excluded": ["Game/docs/MATTER-INTERACTION-NATIVE-1/manifest.json"],
        "file_count": len(entries),
        "entries": entries,
    }
    MANIFEST.write_text(json.dumps(manifest, indent=2, sort_keys=False) + "\n", encoding="utf-8")
    print(f"wrote {MANIFEST} entries={len(entries)}")


if __name__ == "__main__":
    main()
