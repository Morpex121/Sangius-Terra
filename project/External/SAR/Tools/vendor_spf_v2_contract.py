#!/usr/bin/env python3
"""Vendor the canonical SPF-SAR-2.0 contract snapshot into SAR.

Reads SPF strictly READ-ONLY via `git show <pinned>:<path>` (no checkout/cache/
build/evidence writes in SPF). Writes Data/SPFContract/** and provenance manifest.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

SAR = Path(__file__).resolve().parents[1]
SPF = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
PINNED = "68edae4ad49508b4877595a1544a983bade03a01"
BASE = SAR / "Data" / "SPFContract"

CORE_FILES = [
    "Integration/SAR/spf-sar-contract.v2.schema.json",
    "Integration/SAR/spf-sar-migration-packet.json",
    "Integration/SAR/requirements-contract.txt",
    "Integration/SAR/v2/fixture-manifest.json",
    "Integration/SAR/v2/behavioral-scenarios.json",
    "SPF-SAR-INTERFACE.md",
]
LEGACY_FILES = [
    "Integration/SAR/spf-sar-interface.schema.json",
    "Integration/SAR/spf-sar-interface.fixture.json",
]
REFERENCE_HASH_FILES = [
    "Core/python/spf/sar_contract.py",
    "Core/python/spf/sar_contract_support.py",
    "Tests/test_sar_contract.py",
    "Tests/test_sar_interface.py",
    "Evidence/sar-contract-v2.json",
]


def git_show(path: str) -> bytes:
    return subprocess.check_output(["git", "-C", str(SPF), "show", f"{PINNED}:{path}"])


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def main() -> int:
    head = subprocess.check_output(["git", "-C", str(SPF), "rev-parse", PINNED], text=True).strip()
    if head != PINNED:
        raise SystemExit(f"pinned SPF commit mismatch: {head}")
    # Read manifest from pinned git object; never read mutable SPF working tree.
    manifest_bytes = git_show("Integration/SAR/v2/fixture-manifest.json")
    manifest = json.loads(manifest_bytes)
    fixture_paths = [fx["path"] for fx in manifest["fixtures"]]
    entries = []
    for src in CORE_FILES + fixture_paths:
        data = git_show(src)
        dst = BASE / "v2" / src
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        entries.append({
            "source_repo": str(SPF).replace("\\", "/"),
            "source_commit": PINNED,
            "source_path": src,
            "target_path": str(dst.relative_to(SAR)).replace("\\", "/"),
            "sha256": sha(data),
            "size_bytes": len(data),
            "provenance": "SPF committed pinned blob, copied byte-for-byte (read-only git show); no SPF edits",
        })
    for src in LEGACY_FILES:
        data = git_show(src)
        dst = BASE / "legacy-v1" / Path(src).name
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        entries.append({
            "source_repo": str(SPF).replace("\\", "/"),
            "source_commit": PINNED,
            "source_path": src,
            "target_path": str(dst.relative_to(SAR)).replace("\\", "/"),
            "sha256": sha(data),
            "size_bytes": len(data),
            "provenance": "legacy v1.0 published schema/fixture preserved immutable; reproduced defect, superseded by v2",
        })
    ref_hashes = {}
    for src in REFERENCE_HASH_FILES:
        try:
            data = git_show(src)
            ref_hashes[src] = {"sha256": sha(data), "size_bytes": len(data), "copied": False,
                               "note": "SPF reference implementation/evidence inspected read-only; not runtime dependency"}
        except subprocess.CalledProcessError:
            ref_hashes[src] = {"sha256": None, "note": "absent at pinned SPF commit"}
    provenance = {
        "manifest_schema_version": "1.0",
        "kind": "SAR_VENDORED_CANONICAL_SPF_CONTRACT",
        "contract_version": "SPF-SAR-2.0",
        "schema_version": "2.0",
        "source_repository": str(SPF).replace("\\", "/"),
        "source_commit": PINNED,
        "source_commit_short": PINNED[:7],
        "source_isolation": "READ_ONLY via git show; no SPF working-tree files read for vendoring; no SPF caches/build/evidence written",
        "dedup_note": "Fixtures are byte-identical to SPF committed blobs at pinned commit; manifest paths preserved relative to Data/SPFContract/v2",
        "fixture_count": len(manifest["fixtures"]),
        "positive_count": sum(1 for x in manifest["fixtures"] if x["expected_valid"]),
        "negative_count": sum(1 for x in manifest["fixtures"] if not x["expected_valid"]),
        "runtime_validator": "jsonschema==4.26.0 Draft202012Validator+FormatChecker (MIT; pinned in MCP/Server/requirements.lock.txt and Data/SPFContract/requirements-jsonschema.txt)",
        "entries": entries,
        "spf_reference_hashes_not_copied": ref_hashes,
        "no_runtime_integration": True,
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    }
    (BASE / "PROVENANCE-MANIFEST.json").write_text(json.dumps(provenance, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    # Pin validator dependencies for the SAR adapter test/runtime boundary (MIT). Keep separate from C++ Core.
    req = BASE / "requirements-jsonschema.txt"
    req.write_text(
        "# SAR SPF-SAR-2.0 contract validator dependency set (MIT only; test/adapter boundary, not C++ Core).\n"
        "# Same pinned versions as SPF Integration/SAR/requirements-contract.txt (verified metadata).\n"
        "jsonschema==4.26.0\nattrs==26.1.0\njsonschema-specifications==2025.9.1\nreferencing==0.37.0\nrpds-py==2026.6.3\n",
        encoding="utf-8",
    )
    print(json.dumps({"vendored_entries": len(entries), "fixtures": len(fixture_paths),
                      "schema_sha256": next(e["sha256"] for e in entries if e["source_path"].endswith("v2.schema.json"))}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
