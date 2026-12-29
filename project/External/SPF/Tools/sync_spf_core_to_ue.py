#!/usr/bin/env python3
"""Synchronize canonical SPF thermal Core sources into the UE plugin staging tree.

The staged copies are exact bytes copied from canonical Core; they are compiled
by UBT with the same UE compiler/CRT/RTTI/flags inside SangiusPhysicsRuntime.
`--check` fails on any drift/missing/extra file and is run before every UE build.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STAGING_ROOT = ROOT / "Unreal" / "Plugins" / "SangiusPhysics" / "Source" / "SangiusPhysicsRuntime" / "Private" / "SangiusCoreStaging"
MANIFEST = STAGING_ROOT / "STAGING-MANIFEST.json"

# canonical source (relative to SPF root) -> staged target (relative to staging root)
SOURCES = {
    "Core/include/spf/ThermalMaterial.h": "include/spf/ThermalMaterial.h",
    "Core/include/spf/MaterialCsv.h": "include/spf/MaterialCsv.h",
    "Core/include/spf/ThermalSnapshot.h": "include/spf/ThermalSnapshot.h",
    "Core/include/spf/Version.h": "include/spf/Version.h",
    "Core/src/ThermalMaterial.cpp": "src/ThermalMaterial.cpp",
    "Core/src/MaterialCsv.cpp": "src/MaterialCsv.cpp",
    "Core/src/ThermalSnapshot.cpp": "src/ThermalSnapshot.cpp",
}
SCHEMA_VERSION = "1.0"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def build_manifest() -> dict:
    entries = []
    for src_rel, dst_rel in sorted(SOURCES.items()):
        src_path = ROOT / src_rel
        if not src_path.is_file():
            raise SystemExit(f"canonical source missing: {src_rel}")
        data = src_path.read_bytes()
        entries.append(
            {
                "canonical_source": src_rel,
                "staged_target": dst_rel,
                "canonical_sha256": sha256_bytes(data),
                "staged_sha256": sha256_bytes(data),
                "size_bytes": len(data),
            }
        )
    return {
        "schema_version": SCHEMA_VERSION,
        "generator": "Tools/sync_spf_core_to_ue.py",
        "contract": "Exact-byte generated staging of canonical SPF Core thermal translation units; never edit staged files manually. UBT compiles these same sources; no formula duplication. Fail-on-drift before UE build.",
        "compiled_by": "UnrealBuildTool SangiusPhysicsRuntime module",
        "canonical_root_policy": "relative to SPF repository root; staged paths are relative to this staging directory",
        "entries": entries,
    }


def write_staging() -> int:
    manifest = build_manifest()
    for entry in manifest["entries"]:
        src_path = ROOT / entry["canonical_source"]
        dst_path = STAGING_ROOT / entry["staged_target"]
        dst_path.parent.mkdir(parents=True, exist_ok=True)
        dst_path.write_bytes(src_path.read_bytes())
    STAGING_ROOT.mkdir(parents=True, exist_ok=True)
    MANIFEST.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    try:
        manifest_label = str(MANIFEST.relative_to(ROOT)).replace("\\", "/")
    except ValueError:
        manifest_label = str(MANIFEST)
    print(json.dumps({"synced": len(manifest["entries"]), "manifest": manifest_label}))
    return 0


def check_staging() -> int:
    errors: list[str] = []
    expected = build_manifest()
    if not MANIFEST.is_file():
        print("STAGING_ERROR: STAGING-MANIFEST.json missing; run Tools/sync_spf_core_to_ue.py --write")
        return 1
    try:
        actual_manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    except Exception as exc:
        print(f"STAGING_ERROR: cannot parse manifest: {exc}")
        return 1
    if actual_manifest.get("schema_version") != SCHEMA_VERSION:
        errors.append("manifest schema_version mismatch")
    by_target = {e["staged_target"]: e for e in actual_manifest.get("entries", [])}
    expected_by_target = {e["staged_target"]: e for e in expected["entries"]}
    if set(by_target) != set(expected_by_target):
        errors.append("manifest entry set mismatch")
    for dst_rel, exp in expected_by_target.items():
        target = STAGING_ROOT / dst_rel
        if not target.is_file():
            errors.append(f"staged target missing: {dst_rel}")
            continue
        target_data = target.read_bytes()
        actual_sha = sha256_bytes(target_data)
        if actual_sha != exp["canonical_sha256"]:
            errors.append(f"staged drift from canonical: {dst_rel} ({actual_sha} != {exp['canonical_sha256']})")
        man = by_target.get(dst_rel)
        if not man or man.get("canonical_sha256") != exp["canonical_sha256"] or man.get("staged_sha256") != actual_sha:
            errors.append(f"manifest hash mismatch: {dst_rel}")
    # Any extra files under staging (except manifest) are drift.
    actual_files = {
        str(p.relative_to(STAGING_ROOT)).replace("\\", "/")
        for p in STAGING_ROOT.rglob("*")
        if p.is_file() and p.name != MANIFEST.name
    }
    if actual_files != set(expected_by_target):
        errors.append(f"staged file set mismatch: {sorted(actual_files ^ set(expected_by_target))}")
    if errors:
        for error in errors:
            print("STAGING_ERROR:", error)
        return 1
    try:
        manifest_label = str(MANIFEST.relative_to(ROOT)).replace("\\", "/")
    except ValueError:
        manifest_label = str(MANIFEST)
    print(json.dumps({"status": "OK", "checked": len(expected_by_target), "manifest": manifest_label}))
    return 0


def main() -> int:
    parser = argparse.ArgumentParser()
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--write", action="store_true")
    group.add_argument("--check", action="store_true")
    args = parser.parse_args()
    return write_staging() if args.write else check_staging()


if __name__ == "__main__":
    raise SystemExit(main())
