#!/usr/bin/env python3
"""Add a NEW versioned SPF committed snapshot for SAR-UE-SHADOW-1 contract alignment.

Never overwrites the base Reference/SPF snapshot. Source repo is READ-ONLY
(git show at pinned commit). Records exact blob SHA-256 in a separate manifest.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

SAR = Path(__file__).resolve().parents[1]
SPF = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
PINNED = "14141044b42d0a6eda2624c422c681e3a8d4e615"  # fresh committed SPF HEAD observed for this gate
TARGET = SAR / "Reference" / "SPF-14141044"

FILES = [
    "SPF-STATUS.md", "SPF-NEXT.md", "SPF-REPRESENTATION-MAPPING.md",
    "SPF-ADAPTIVE-INDICATORS.md", "SPF-PHYSICAL-RESIDENCY.md", "SPF-SOLVER-COUPLING.md",
    "SPF-REPRESENTATION-3D-RESEARCH.md",
    "Data/Knowledge/contracts.json", "Data/Knowledge/known_issues.json",
    "Data/Guides/MATTER_CONTRACT.md", "Data/Guides/ENERGY_CONTRACT.md",
    "Data/Guides/REPRESENTATION_GUIDE.md", "Data/Guides/PHYSICAL_SUPPORT.md",
    "Documentation/ARCHITECTURE.md",
    "Core/include/spf/ThermalMaterial.h", "Core/include/spf/RepresentationMapping.h",
    "Evidence/thermal-snapshot.json", "Evidence/representation-prototype.json",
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
            entries.append({"source_path": path, "audit": "SOURCE_MISSING", "note": "absent at pinned SPF commit"})
            continue
        dst = TARGET / path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        entries.append({
            "target_path": str(dst.relative_to(SAR)).replace("\\", "/"),
            "source_repository": str(SPF).replace("\\", "/"),
            "source_commit": PINNED, "source_path": path,
            "sha256": hashlib.sha256(data).hexdigest(), "size_bytes": len(data),
            "audit": "SOURCE_SNAPSHOT_VERIFIED",
            "provenance_class": "REFERENCE_SPF_COMMITTED_SNAPSHOT_VERSIONED_SHADOW1",
        })
    manifest = {
        "schema_version": "1.0",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "purpose": "SAR-UE-SHADOW-1 fresh committed SPF public contract alignment; added as a NEW versioned snapshot; base Reference/SPF untouched.",
        "source_repository": str(SPF).replace("\\", "/"),
        "pinned_commit": PINNED,
        "live_head_at_capture": live_head,
        "read_only": True,
        "entries": entries,
        "notes": [
            "SPF-THERMAL-BRIDGE-1 was requested for contract alignment but no file or symbol with that exact name exists in SPF committed HEAD 14141044; nearest committed contracts are thermal_enthalpy/thermal_phase_change in contracts.json and Evidence/thermal-snapshot.json (SPF-THERMAL-SNAPSHOT-1). Recorded as discrepancy, SPF not modified.",
            "SPF authoritative status still marks production SPH/REST/fields/UE physics bridges blocked or unimplemented; SAR mock does not integrate SPF solvers.",
        ],
    }
    mpath = TARGET / "SNAPSHOT-MANIFEST.json"
    mpath.write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")

    # Add a top-level versioned_snapshots note to SOURCE-MANIFEST without touching base entries.
    src_manifest_path = SAR / "SOURCE-MANIFEST.json"
    src_manifest = json.loads(src_manifest_path.read_text(encoding="utf-8"))
    snaps = src_manifest.setdefault("versioned_snapshots", [])
    snaps = [s for s in snaps if s.get("target") != "Reference/SPF-14141044"]
    snaps.append({"target": "Reference/SPF-14141044", "source": "SPF", "commit": PINNED,
                  "manifest": "Reference/SPF-14141044/SNAPSHOT-MANIFEST.json",
                  "note": "New versioned snapshot for SAR-UE-SHADOW-1; base Reference/SPF immutable and untouched"})
    src_manifest["versioned_snapshots"] = snaps
    src_manifest_path.write_text(json.dumps(src_manifest, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({"copied": sum(1 for e in entries if e.get("audit") == "SOURCE_SNAPSHOT_VERIFIED"),
                      "missing": sum(1 for e in entries if e.get("audit") == "SOURCE_MISSING"),
                      "target": "Reference/SPF-14141044"}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
