#!/usr/bin/env python3
"""Add NEW versioned SPF committed snapshot for SAR-UE-SHADOW-1 continuation.

Reads SPF committed blobs at pinned 2169cdc44c89dd0b88c5cf849ee80816cc571c1e
(read-only git show). Never overwrites earlier Reference snapshots.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

SAR = Path(__file__).resolve().parents[1]
SPF = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
PINNED = "2169cdc44c89dd0b88c5cf849ee80816cc571c1e"
TARGET = SAR / "Reference" / "SPF-2169cdc"

FILES = [
    "SPF-SAR-INTERFACE.md",
    "Integration/SAR/spf-sar-interface.schema.json",
    "Integration/SAR/spf-sar-interface.fixture.json",
    "Evidence/sar-interface-contract.json",
    "Tests/test_sar_interface.py",
    "Data/Knowledge/contracts.json",
    "Data/Knowledge/known_issues.json",
    "Data/Knowledge/evidence.json",
    "SPF-STATUS.md",
    "SPF-NEXT.md",
    "AGENTS.md",
    "README.md",
    "Core/include/spf/Version.h",
    "Core/python/spf/representation_3d.py",
    "Evidence/thermal-snapshot.json",
]


def git_show(commit: str, path: str) -> bytes | None:
    p = subprocess.run(["git", "-C", str(SPF), "show", f"{commit}:{path}"],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    return p.stdout if p.returncode == 0 else None


def main() -> int:
    live_head = subprocess.check_output(["git", "-C", str(SPF), "rev-parse", "HEAD"], text=True).strip()
    entries = []
    for path in FILES:
        data = git_show(PINNED, path)
        if data is None:
            entries.append({"source_path": path, "audit": "SOURCE_MISSING",
                            "note": "absent at pinned SPF commit"})
            continue
        dst = TARGET / path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        entries.append({
            "target_path": str(dst.relative_to(SAR)).replace("\\", "/"),
            "source_repository": str(SPF).replace("\\", "/"),
            "source_commit": PINNED,
            "source_path": path,
            "sha256": hashlib.sha256(data).hexdigest(),
            "size_bytes": len(data),
            "audit": "SOURCE_SNAPSHOT_VERIFIED",
            "provenance_class": "REFERENCE_SPF_COMMITTED_SNAPSHOT_VERSIONED_SHADOW1_CONTINUATION",
        })
    manifest = {
        "schema_version": "1.0",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "purpose": "SAR-UE-SHADOW-1 continuation: SPF-SAR-INTERFACE-CONTRACT-1 schema 1.0 + fixture + contract/evidence alignment.",
        "source_repository": str(SPF).replace("\\", "/"),
        "pinned_commit": PINNED,
        "live_head_at_capture": live_head,
        "read_only": True,
        "entries": entries,
        "notes": [
            "SPF-SAR-INTERFACE.md status CONTRACT ONLY; actuator_grant=NONE_IN_THIS_GATE; automatic_actuator=false; no SPF solvers/actuators linked into SAR.",
            "SPF report observed SAR as uncommitted/untracked because it was captured before SAR initial commit; SAR now has pinned commits and this snapshot aligns the contracts read-only.",
            "Earlier Reference/SPF and Reference/SPF-14141044 remain immutable and untouched.",
            "SPF repository not modified; compatibility findings/proposals recorded only in SAR Data/Knowledge/spf-sar-compatibility.json.",
        ],
    }
    (TARGET / "SNAPSHOT-MANIFEST.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")

    smp = SAR / "SOURCE-MANIFEST.json"
    sm = json.loads(smp.read_text(encoding="utf-8"))
    snaps = [s for s in sm.get("versioned_snapshots", []) if s.get("target") != "Reference/SPF-2169cdc"]
    snaps.append({"target": "Reference/SPF-2169cdc", "source": "SPF", "commit": PINNED,
                  "manifest": "Reference/SPF-2169cdc/SNAPSHOT-MANIFEST.json",
                  "note": "New versioned snapshot for SPF-SAR-INTERFACE schema 1.0 reconciliation; earlier snapshots immutable"})
    sm["versioned_snapshots"] = snaps
    smp.write_text(json.dumps(sm, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({"copied": sum(1 for e in entries if e.get("audit") == "SOURCE_SNAPSHOT_VERIFIED"),
                      "missing": [e["source_path"] for e in entries if e.get("audit") == "SOURCE_MISSING"],
                      "target": "Reference/SPF-2169cdc"}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
