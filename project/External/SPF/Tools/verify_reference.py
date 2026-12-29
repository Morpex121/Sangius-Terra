#!/usr/bin/env python3
"""Verify Reference/ and Data/Materials copy integrity against git blob hashes."""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(f"blob {len(data)}\0".encode("ascii") + data).hexdigest()


def run(write: bool = False) -> dict:
    copy = json.loads((ROOT / "Evidence" / "reference-copy.json").read_text(encoding="utf-8"))
    mismatches = []
    ref_ok = 0
    ref_bytes = 0
    for rec in copy["reference_files"]:
        p = ROOT / rec["target_path"]
        if not p.exists():
            mismatches.append({"target": rec["target_path"], "error": "missing"})
            continue
        data = p.read_bytes()
        ref_bytes += len(data)
        if len(data) != rec["size_bytes"] or hashlib.sha256(data).hexdigest() != rec["sha256"]:
            mismatches.append({"target": rec["target_path"], "error": "sha256_or_size_mismatch"})
            continue
        if git_blob_sha1(data) != rec["source_git_blob_sha1"]:
            mismatches.append({"target": rec["target_path"], "error": "git_blob_sha1_mismatch"})
            continue
        ref_ok += 1
    ext_ok = 0
    for rec in copy["external_files"]:
        p = ROOT / rec["target_path"]
        if not p.exists():
            mismatches.append({"target": rec["target_path"], "error": "missing_external"})
            continue
        if hashlib.sha256(p.read_bytes()).hexdigest() != rec["sha256"]:
            mismatches.append({"target": rec["target_path"], "error": "external_sha256_mismatch"})
            continue
        ext_ok += 1
    catalog_path = ROOT / "Data" / "Materials" / "materials.csv"
    catalog_sha = hashlib.sha256(catalog_path.read_bytes()).hexdigest()
    catalog_ok = catalog_sha == copy["material_catalog"]["sha256"]
    result = {
        "status": "PASS" if (not mismatches and catalog_ok) else "FAIL",
        "source_commit": copy["source_commit"],
        "reference_files_expected": len(copy["reference_files"]),
        "reference_files_verified": ref_ok,
        "reference_bytes": ref_bytes,
        "external_files_expected": len(copy["external_files"]),
        "external_files_verified": ext_ok,
        "catalog_sha256": catalog_sha,
        "catalog_matches_source_commit": catalog_ok,
        "mismatches": mismatches,
    }
    if write:
        out = ROOT / "Evidence" / "reference-verification.json"
        out.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return result


if __name__ == "__main__":
    res = run(write="--write" in sys.argv)
    print(json.dumps(res, indent=2, ensure_ascii=True))
    sys.exit(0 if res["status"] == "PASS" else 1)
