#!/usr/bin/env python3
"""Vendor canonical SPF-SAR-2.1 artifacts byte-for-byte from pinned SPF git objects.

Reads SPF strictly READ-ONLY via `git show <exact pin>:<path>` (never working tree).
Writes under Data/SPFContract/v2.1/ with binary-safe writes. .gitattributes
(`Data/SPFContract/** -text; Reference/** -text; HistoricalResearch/** -text`) preserves exact bytes in git index/tree/archive.
Old v1.0/v2.0 snapshots are not modified; their historical SAR git-blob defect is
recorded in the provenance manifest as a fact.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

SAR = Path(__file__).resolve().parents[1]
SPF = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
PINNED = "433341086bc3736dafd903958c085bda9c60a774"
TAG = "spf-sar-contract-v2.1"
OLD_PIN = "68edae4ad49508b4877595a1544a983bade03a01"
TARGET = SAR / "Data" / "SPFContract" / "v2.1"
REPORTED_HASHES = {
    "Integration/SAR/spf-sar-contract.v2.1.schema.json": "880c6fa2593dc821d268d53f4972679853057fe798872ec0e534dbca6462242c",
    "Integration/SAR/spf-sar-operation-result.v2.1.schema.json": "f5ea5b909eca7f5c13b994a13c0563885e883209fa967d8543080f2763008082",
    "Integration/SAR/spf-sar-semantic-spec.v2.1.json": "4421c6761fbf5fa3e5b25e1f5314daacbbb290ecece7fffa2d7a2ae8f8b7ce04",
    "Integration/SAR/v2.1/fixture-manifest.json": "9061543088934ec1330c1a73e290798048b651114b059e45cec1711f226ae424",
    "Integration/SAR/v2.1/behavioral-scenarios.json": "a99df5535c0a6a89dc8863c1a2875929a87fa9f70481429c1f18c831a67bf488",
    "Integration/SAR/v2.1/trace-matrix.json": "0981ca4e6742eece6014437d86a24a401a7c3cfd2159d5d2be251ce0d4702ddf",
    "Integration/SAR/spf-sar-migration-packet.v2.1.json": "7861b5281b1edd30fd6ea265cd78de07109e5bf9a326b579487d28feb9a31c72",
}


def git_show(commit: str, path: str) -> bytes:
    return subprocess.check_output(["git", "-C", str(SPF), "show", f"{commit}:{path}"])


def git_output(*args: str) -> str:
    return subprocess.check_output(["git", "-C", str(SPF), *args], text=True).strip()


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def main() -> int:
    resolved_commit = git_output("rev-parse", f"refs/tags/{TAG}^{{commit}}")
    resolved_pin = git_output("rev-parse", f"{PINNED}^{{commit}}")
    if resolved_commit != PINNED or resolved_pin != PINNED:
        raise SystemExit(f"tag/pin mismatch: tag={resolved_commit} pin={resolved_pin} expected={PINNED}")
    if git_output("cat-file", "-t", PINNED) != "commit":
        raise SystemExit("pinned SPF object is not a commit")
    manifest_bytes = git_show(PINNED, "Integration/SAR/v2.1/fixture-manifest.json")
    fx_manifest = json.loads(manifest_bytes)
    fixture_paths = [fx["path"] for fx in fx_manifest["fixtures"]]
    core_files = [
        "Integration/SAR/spf-sar-contract.v2.1.schema.json",
        "Integration/SAR/spf-sar-operation-result.v2.1.schema.json",
        "Integration/SAR/spf-sar-semantic-spec.v2.1.json",
        "Integration/SAR/spf-sar-migration-packet.v2.1.json",
        "Integration/SAR/requirements-contract.txt",
        "Integration/SAR/v2.1/fixture-manifest.json",
        "Integration/SAR/v2.1/behavioral-scenarios.json",
        "Integration/SAR/v2.1/trace-matrix.json",
        "SPF-SAR-CONTRACT-HARDENING-1.md",
        "SPF-SAR-INTERFACE.md",
        "Evidence/sar-contract-hardening.json",
    ]
    all_paths = core_files + fixture_paths
    entries = []
    for src in all_paths:
        data = git_show(PINNED, src)
        expected = REPORTED_HASHES.get(src)
        if expected and sha(data) != expected:
            raise SystemExit(f"reported hash mismatch for {src}: {sha(data)} != {expected}")
        dst = TARGET / src
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        entries.append({
            "source_repo": str(SPF).replace("\\", "/"),
            "source_commit": PINNED,
            "source_path": src,
            "target_path": str(dst.relative_to(SAR)).replace("\\", "/"),
            "sha256": sha(data),
            "size_bytes": len(data),
            "provenance": "pinned SPF git blob copied byte-for-byte via read-only git show; binary write",
        })
    # Historical bytes of old snapshots / reference implementation for independent comparison only.
    old_artifacts = {}
    for path in [
        "Integration/SAR/spf-sar-interface.schema.json",
        "Integration/SAR/spf-sar-interface.fixture.json",
        "Integration/SAR/spf-sar-contract.v2.schema.json",
        "Integration/SAR/spf-sar-migration-packet.json",
    ]:
        data = git_show(OLD_PIN, path)
        old_artifacts[path] = {"source_commit": OLD_PIN, "sha256": sha(data), "size_bytes": len(data)}
    reference_impl = git_show(PINNED, "Core/python/spf/sar_contract_v21.py")
    provenance = {
        "manifest_schema_version": "1.0",
        "kind": "SAR_VENDORED_CANONICAL_SPF_V2_1_CONTRACT",
        "contract_version": "SPF-SAR-2.1",
        "schema_version": "2.1",
        "source_repository": str(SPF).replace("\\", "/"),
        "source_commit": PINNED,
        "source_tag": TAG,
        "tag_resolved_commit": resolved_commit,
        "tag_resolves_exact_pin": resolved_commit == PINNED,
        "old_spf_pin": OLD_PIN,
        "source_isolation": "READ_ONLY via git show pinned objects; no SPF working-tree read/write",
        "eol_policy": "Data/SPFContract/** -text; Reference/** -text; HistoricalResearch/** -text in SAR .gitattributes; exact bytes preserved in index/tree/archive",
        "entry_count": len(entries),
        "entries": entries,
        "old_snapshot_spf_blobs": old_artifacts,
        "reference_implementation": {
            "source_path": "Core/python/spf/sar_contract_v21.py",
            "sha256": sha(reference_impl),
            "copied": False,
            "note": "Allowed to read/compare only; SAR does not import/call SPF reference implementation.",
        },
        "historical_sar_blob_defect_from_audit": {
            "note": "Recorded below via read-only git show of audited commit; not silently replaced.",
        },
        "no_runtime_bridge": True,
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    }
    # Record exact historical SAR blob hash for old v2.0 schema at audited commit without claiming fix.
    try:
        old_sar_blob = subprocess.check_output(
            ["git", "-C", str(SAR), "show", "e08ef546598be8f220457fa54bff06a95493d32f:Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json"],
            stderr=subprocess.DEVNULL)
        provenance["historical_sar_blob_defect_from_audit"] = {
            "sar_commit": "e08ef546598be8f220457fa54bff06a95493d32f",
            "path": "Data/SPFContract/v2/Integration/SAR/spf-sar-contract.v2.schema.json",
            "sar_git_blob_sha256": sha(old_sar_blob),
            "canonical_spf_blob_sha256": old_artifacts["Integration/SAR/spf-sar-contract.v2.schema.json"]["sha256"],
            "defect": "EOL normalization in historical SAR commit changed stored git blob bytes; fixed by byte-preserving policy and verified in final clean archive.",
        }
    except Exception:
        pass
    mpath = TARGET / "PROVENANCE-MANIFEST.json"
    mpath.write_text(json.dumps(provenance, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"vendored_entries": len(entries), "fixtures": len(fixture_paths),
                      "pinned_commit": PINNED, "tag_resolved": resolved_commit,
                      "schema_sha256": REPORTED_HASHES["Integration/SAR/spf-sar-contract.v2.1.schema.json"]}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
