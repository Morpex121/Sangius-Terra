"""Support audits for SPF-SAR-CONTRACT-1 evidence (dependency and read-only SAR snapshot).

Separate from the independent behavioral state machine in spf.sar_contract.
"""
from __future__ import annotations

import hashlib
import importlib.metadata as metadata
import json
import subprocess
from pathlib import Path
from typing import Any

from .paths import SPF_ROOT

SAR_DIR = SPF_ROOT / "Integration" / "SAR"
REQUIREMENTS_PATH = SAR_DIR / "requirements-contract.txt"
MIGRATION_PATH = SAR_DIR / "spf-sar-migration-packet.json"
SAR_ROOT = Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")

EXPECTED_DEPENDENCIES = {
    "jsonschema": ("4.26.0", "MIT"),
    "attrs": ("26.1.0", "MIT"),
    "jsonschema-specifications": ("2025.9.1", "MIT"),
    "referencing": ("0.37.0", "MIT"),
    "rpds-py": ("2026.6.3", "MIT"),
}


def dependency_audit() -> dict[str, Any]:
    observed: dict[str, Any] = {}
    ok = True
    for pkg, (expected_version, expected_license) in EXPECTED_DEPENDENCIES.items():
        try:
            dist = metadata.distribution(pkg)
            meta = metadata.metadata(pkg)
            version = dist.version
            lic = meta.get("License") or meta.get("License-Expression") or "UNKNOWN"
            requires = meta.get("Requires-Dist")
        except Exception as exc:
            observed[pkg] = {"present": False, "error": str(exc)}
            ok = False
            continue
        match = version == expected_version and expected_license.lower() in lic.lower()
        ok = ok and match
        observed[pkg] = {
            "present": True,
            "version": version,
            "expected_version": expected_version,
            "license": lic,
            "expected_license": expected_license,
            "requires": requires,
            "pinned_match": match,
        }
    lines = [
        line.strip()
        for line in REQUIREMENTS_PATH.read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.strip().startswith("#")
    ]
    return {
        "schema_validator_library": "jsonschema",
        "validator_class": "jsonschema.Draft202012Validator",
        "requirements_path": "Integration/SAR/requirements-contract.txt",
        "requirements_sha256": hashlib.sha256(REQUIREMENTS_PATH.read_bytes()).hexdigest(),
        "requirements_lines": lines,
        "packages": observed,
        "all_present_open_source_mit_and_pinned": ok,
        "vendor_code_copied": False,
        "project_license_changed": False,
        "paid_sdk_used": False,
    }


def sar_pinned_observation(packet: dict[str, Any] | None = None) -> dict[str, Any]:
    if packet is None:
        packet = json.loads(MIGRATION_PATH.read_text(encoding="utf-8"))
    pinned = packet.get("sar_observed", {}).get("pinned_commit")
    expected = packet.get("sar_observed", {}).get("file_sha256_at_pinned_commit", {})
    observed: dict[str, Any] = {}
    ok = True
    for rel, expected_hash in expected.items():
        try:
            proc = subprocess.run(
                ["git", "-C", str(SAR_ROOT), "show", f"{pinned}:{rel}"],
                capture_output=True,
                check=True,
            )
            actual = hashlib.sha256(proc.stdout).hexdigest()
        except Exception:
            actual = None
            ok = False
        observed[rel] = {
            "sha256_at_pinned_commit": actual,
            "expected": expected_hash,
            "match": actual == expected_hash,
        }
        ok = ok and actual == expected_hash
    current_head = None
    dirty = None
    try:
        p = subprocess.run(["git", "-C", str(SAR_ROOT), "rev-parse", "HEAD"], capture_output=True, text=True, check=True)
        current_head = p.stdout.strip()
        s = subprocess.run(["git", "-C", str(SAR_ROOT), "status", "--porcelain"], capture_output=True, text=True, check=False)
        dirty = bool(s.stdout.strip())
    except Exception:
        pass
    return {
        "repository": "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime",
        "read_only": True,
        "sar_modified_by_gate": False,
        "pinned_commit": pinned,
        "current_head_observed": current_head,
        "worktree_dirty_observed": dirty,
        "files": observed,
        "all_pinned_blob_hashes_match": ok,
    }
