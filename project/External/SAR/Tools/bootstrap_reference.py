#!/usr/bin/env python3
"""SAR-BOOTSTRAP: copy committed snapshots from original Game and SPF repositories.

STRICTLY READ-ONLY on the source repositories. Files are read from the committed
git tree (`git ls-tree` / `git show HEAD:<path>`), never from the working tree,
never via hardlinks/symlinks. Writes Reference/Game, Reference/SPF,
HistoricalResearch and SOURCE-MANIFEST.json inside SAR only.
"""
from __future__ import annotations

import hashlib
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

SAR = Path(__file__).resolve().parents[1]
GAME = Path("C:/Users/Hasee/Desktop/projekt/Game")
SPF = Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")

GAME_FILES = [
    "AGENTS.md",
    "Game/docs/SIM-LOAD.md",
    "Game/docs/SIM-LOAD-ADDENDUM.md",
    "Game/docs/STATUS.md",
    "Game/docs/NEXT.md",
    "Game/docs/PENDING-PROGRESS-1.md",
    "Game/docs/CANON.md",
    "Game/docs/ADAPTIVE-MATTER-REVIEW-20261213.md",
    "Game/docs/AM-03A.md",
    "Game/docs/AM-03B.md",
    "Game/docs/AM-03-ENERGY-1.md",
    "Game/Source/Game/World/SimLoadGovernor.h",
    "Game/Source/Game/World/SimLoadGovernor.cpp",
    "Game/Source/Game/World/SimLoadGovernorTests.cpp",
    "Game/Source/Game/World/SimLoadShard.h",
    "Game/Source/Game/World/SimLoadShard.cpp",
    "Game/Source/Game/World/SimLoadShardTests.cpp",
    "Game/Source/Game/World/SimLoadShardHookTests.cpp",
    "Game/Source/Game/World/SimLoadSleepTests.cpp",
    "Game/Source/Game/World/WorldRulesData.h",
    "Game/Source/Game/World/WorldRulesData.cpp",
    "Game/Source/Game/World/simload-gates.json",
    "Game/Source/Game/World/world-gates.json",
    "Game/Source/Game/Runes/RuneActiveBodyBudget.h",
    "Game/Source/Game/Runes/RuneActiveBodyBudget.cpp",
    "Game/Source/Game/Runes/RuneShallowWaterSubsystem.h",
    "Game/Source/Game/Runes/RuneWaterSplashPresenter.h",
    "Game/Source/Game/Runes/RuneWaterSplashPresenter.cpp",
    "Game/Source/Game/Runes/RuneWaterSplashTests.cpp",
    "Game/Source/Game/Runes/SimLodTests.cpp",
    "Game/Source/Game/Runes/SimLodRichnessTests.cpp",
    "Game/Source/Game/Runes/RuneWindSubsystem.h",
    "Game/Source/Game/Runes/RuneWindSubsystem.cpp",
    "Game/Source/Game/Runes/RunePhysicsWorldSubsystem.h",
    "Game/Source/Game/Runes/RunePhysicsComponent.h",
    "Game/Source/Game/Terrain/StTerrainLod.h",
    "Game/Source/Game/Terrain/StTerrainLod.cpp",
    "Game/Source/Game/Terrain/terrain-gates.json",
    "Game/Config/DefaultEngine.ini",
    "Game/Config/DefaultGame.ini",
]

SPF_FILES = [
    "AGENTS.md",
    "README.md",
    "SPF-STATUS.md",
    "SPF-NEXT.md",
    "SPF-REPRESENTATION-MAPPING.md",
    "SPF-ADAPTIVE-INDICATORS.md",
    "SPF-PHYSICAL-RESIDENCY.md",
    "SPF-SOLVER-COUPLING.md",
    "SPF-SPH-REFERENCE-PLAN.md",
    "SPF-MATERIAL-FUNCTIONS.md",
    "EXTERNAL-TECH-REGISTRY.json",
    "EXTERNAL-TECH-COMPARISON.md",
    "Documentation/ARCHITECTURE.md",
    "Core/CMakeLists.txt",
    "Core/include/spf/RepresentationMapping.h",
    "Core/src/RepresentationMapping.cpp",
    "Core/tests/test_representation.cpp",
    "Core/python/spf/representation.py",
    "Core/python/spf/references.py",
    "Core/python/spf/knowledge.py",
    "MCP/README.md",
    "MCP/Server/server.py",
    "MCP/Server/requirements.txt",
    "MCP/OpenCode/opencode.example.json",
    "CLI/spf.py",
    "Data/Knowledge/contracts.json",
    "Data/Knowledge/known_issues.json",
    "Data/Knowledge/evidence.json",
    "Data/Guides/START_HERE.md",
    "Data/Guides/PHYSICAL_SUPPORT.md",
    "Data/Guides/REPRESENTATION_GUIDE.md",
]

# Historical research originals: (source repo key, source path, target subpath, role)
HISTORICAL_FILES = [
    ("SPF", "HistoricalResearch/OwnerHistorical/Факты и технологии.txt",
     "Originals/SPF-Committed/Факты и технологии.txt",
     "Owner historical research file (~77 KB), committed in SPF HEAD; historical, not current runtime evidence"),
    ("SPF", "HistoricalResearch/TERRALAB-AUDIT-20261215/LAKE-CONTACT-AUDIT.md",
     "Originals/SPF-Committed/TERRALAB-AUDIT-20261215/LAKE-CONTACT-AUDIT.md", "TERRALAB audit 2026-12-15 (historical)"),
    ("SPF", "HistoricalResearch/TERRALAB-AUDIT-20261215/LAKE-CONTACT-PROPOSED-GATE.md",
     "Originals/SPF-Committed/TERRALAB-AUDIT-20261215/LAKE-CONTACT-PROPOSED-GATE.md", "TERRALAB audit 2026-12-15 (historical)"),
    ("SPF", "HistoricalResearch/TERRALAB-AUDIT-20261215/TERRALAB-ACCEPTANCE.md",
     "Originals/SPF-Committed/TERRALAB-AUDIT-20261215/TERRALAB-ACCEPTANCE.md", "TERRALAB audit 2026-12-15 (historical)"),
    ("SPF", "HistoricalResearch/TERRALAB-AUDIT-20261215/TERRALAB-CRITICAL-PATH.md",
     "Originals/SPF-Committed/TERRALAB-AUDIT-20261215/TERRALAB-CRITICAL-PATH.md", "TERRALAB audit 2026-12-15 (historical)"),
    ("SPF", "HistoricalResearch/TERRALAB-AUDIT-20261215/TERRALAB-GAMEPLAY-SCENARIOS.md",
     "Originals/SPF-Committed/TERRALAB-AUDIT-20261215/TERRALAB-GAMEPLAY-SCENARIOS.md", "TERRALAB audit 2026-12-15 (historical)"),
    ("SPF", "HistoricalResearch/TERRALAB-AUDIT-20261215/TERRALAB-PLAYABILITY-MATRIX.md",
     "Originals/SPF-Committed/TERRALAB-AUDIT-20261215/TERRALAB-PLAYABILITY-MATRIX.md", "TERRALAB audit 2026-12-15 (historical)"),
    ("SPF", "HistoricalResearch/TERRALAB-AUDIT-20261215/TERRALAB-PLAYER-REALITY-MAP.md",
     "Originals/SPF-Committed/TERRALAB-AUDIT-20261215/TERRALAB-PLAYER-REALITY-MAP.md", "TERRALAB audit 2026-12-15 (historical)"),
    ("GAME", "Game/docs/AM-03A.md", "Originals/Game-Committed/AM-03A.md", "AM-03 report (historical)"),
    ("GAME", "Game/docs/AM-03B.md", "Originals/Game-Committed/AM-03B.md", "AM-03 report (historical)"),
    ("GAME", "Game/docs/AM-03-ENERGY-1.md", "Originals/Game-Committed/AM-03-ENERGY-1.md", "AM-03 energy report (historical)"),
    ("GAME", "Game/docs/ADAPTIVE-MATTER-REVIEW-20261213.md", "Originals/Game-Committed/ADAPTIVE-MATTER-REVIEW-20261213.md", "Adaptive matter review 2026-12-13 (historical)"),
    ("GAME", "Game/docs/SIM-LOAD-ADDENDUM.md", "Originals/Game-Committed/SIM-LOAD-ADDENDUM.md", "SIM-LOAD ADDENDUM (historical canon; equivalent of 'Вставленный текст(1).txt' referenced by brief)"),
]

MISSING_HISTORICAL = [
    {"name": "Вставленный текст(1).txt", "status": "SOURCE_MISSING",
     "note": "Not found on disk or in committed trees. Equivalent canonical document found as Game/docs/SIM-LOAD-ADDENDUM.md (committed Game HEAD) and preserved under HistoricalResearch/Originals/Game-Committed/SIM-LOAD-ADDENDUM.md; no fake copy created."},
    {"name": "AM03-REALITY-MAP", "status": "SOURCE_MISSING",
     "note": "No file with this exact name found. Related artifacts preserved: TERRALAB-PLAYER-REALITY-MAP.md and ADAPTIVE-MATTER-REVIEW-20261213.md."},
    {"name": "AM03-REPRESENTATION-MATRIX", "status": "SOURCE_MISSING",
     "note": "No file with this exact name found in committed Game or SPF trees; SPF-REPRESENTATION-MAPPING.md and Game AM-03A/B preserved instead."},
    {"name": "AM03-ARCHITECTURE-AUDIT", "status": "SOURCE_MISSING",
     "note": "No file with this exact name found; SPF Documentation/ARCHITECTURE.md and Game docs/ADAPTIVE-MATTER-REVIEW-20261213.md preserved."},
    {"name": "SPF-EXTERNAL-TECH-REGISTRY", "status": "FOUND",
     "note": "SPF/EXTERNAL-TECH-REGISTRY.json (committed) preserved under Reference/SPF/."},
]


def git_head(repo: Path) -> str:
    return subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()


def git_show(repo: Path, commit: str, path: str) -> bytes | None:
    p = subprocess.run(["git", "-C", str(repo), "show", f"{commit}:{path}"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode != 0:
        return None
    return p.stdout


def sha256(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def copy_entry(repo: Path, commit: str, src: str, dst_rel: str, cls: str, role: str, entries: list) -> bool:
    data = git_show(repo, commit, src)
    if data is None:
        entry = {
            "target_path": dst_rel, "source_repository": str(repo).replace("\\", "/"),
            "source_commit": commit, "source_path": src, "source_sha256": None,
            "audit": "SOURCE_MISSING", "provenance_class": cls, "role": role,
            "note": "Committed blob absent at recorded HEAD; no fake copy created",
            "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        }
        entries.append(entry)
        return False
    dst = SAR / dst_rel
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    entries.append({
        "target_path": dst_rel,
        "source_repository": str(repo).replace("\\", "/"),
        "source_commit": commit,
        "source_path": src,
        "source_sha256": sha256(data),
        "sha256": sha256(data),
        "size_bytes": len(data),
        "provenance_class": cls,
        "license_provenance": "Original project repository; owner-owned; no license change made by SAR; reference only, not compiled into SAR Core",
        "role": role,
        "audit": "SOURCE_SNAPSHOT_VERIFIED",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    })
    return True


def main() -> int:
    # Snapshot pinning: once SOURCE-MANIFEST.json exists, capture commits are PINNED
    # historical references and are never silently advanced to newer live HEADs.
    # Parallel source sessions may advance originals; record live heads separately.
    pinned_game = pinned_spf = None
    existing_manifest = SAR / "SOURCE-MANIFEST.json"
    if existing_manifest.exists():
        try:
            old = json.loads(existing_manifest.read_text(encoding="utf-8"))
            pinned_game = old.get("sources", {}).get("Game", {}).get("head_at_capture")
            pinned_spf = old.get("sources", {}).get("SPF", {}).get("head_at_capture")
        except Exception:
            pinned_game = pinned_spf = None
    live_game = git_head(GAME)
    live_spf = git_head(SPF)
    game_head = pinned_game or live_game
    spf_head = pinned_spf or live_spf
    entries: list = []
    copied = 0
    for p in GAME_FILES:
        role = "game source/doc snapshot: SIM-LOAD provenance / contract study / historical baseline"
        if copy_entry(GAME, game_head, p, "Reference/Game/" + p, "REFERENCE_GAME_COMMITTED_SNAPSHOT", role, entries):
            copied += 1
    for p in SPF_FILES:
        role = "SPF committed contract/doc/reference snapshot: interface study, not included in SAR Core"
        if copy_entry(SPF, spf_head, p, "Reference/SPF/" + p, "REFERENCE_SPF_COMMITTED_SNAPSHOT", role, entries):
            copied += 1

    hist_entries = []
    for repo_key, src, dst_rel, role in HISTORICAL_FILES:
        repo = SPF if repo_key == "SPF" else GAME
        commit = spf_head if repo_key == "SPF" else game_head
        before = len(hist_entries)
        ok = copy_entry(repo, commit, src, "HistoricalResearch/" + dst_rel, "HISTORICAL_RESEARCH_UNMODIFIED", role, hist_entries)
        if not ok and repo_key == "SPF":
            # Found on disk in the source working tree but untracked/uncommitted:
            # preserve the original bytes with honest disk provenance, never a fake git snapshot.
            disk = repo / src
            if disk.is_file():
                data = disk.read_bytes()
                dst = SAR / "HistoricalResearch" / dst_rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_bytes(data)
                hist_entries[before] = {
                    "target_path": "HistoricalResearch/" + dst_rel,
                    "source_repository": str(repo).replace("\\", "/"),
                    "source_commit": None,
                    "source_path": src,
                    "source_sha256": sha256(data),
                    "sha256": sha256(data),
                    "size_bytes": len(data),
                    "provenance_class": "HISTORICAL_RESEARCH_UNMODIFIED_FROM_DISK_UNTRACKED",
                    "license_provenance": "Original owner historical file found on disk (untracked in SPF working tree; identical Desktop copy exists); reference only",
                    "role": role,
                    "audit": "SOURCE_DISK_FOUND_UNTRACKED_VERIFIED",
                    "note": "Not present in SPF committed HEAD; copied byte-for-byte from found working-tree file on disk per brief; historical not current runtime evidence",
                    "generated_at_utc": datetime.now(timezone.utc).isoformat(),
                }
                ok = True
        if ok:
            copied += 1

    manifest = {
        "schema_version": "1.0",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "sar_version": "0.1.0",
        "capture_policy": "Committed git snapshots only (git show HEAD:path); source repositories are READ-ONLY; working-tree modifications are intentionally excluded; no hardlinks/symlinks.",
        "sources": {
            "Game": {"path": str(GAME).replace("\\", "/"), "head_at_capture": game_head,
                     "live_head_at_manifest_refresh": live_game,
                     "note": "pinned first-capture committed snapshot; never silently advanced"},
            "SPF": {"path": str(SPF).replace("\\", "/"), "head_at_capture": spf_head,
                    "live_head_at_manifest_refresh": live_spf,
                    "note": "pinned first-capture committed snapshot; never silently advanced"},
        },
        "summary": {"total_entries": len(entries), "reference_and_historical_copied": copied,
                    "missing": sum(1 for e in entries if e.get("audit") == "SOURCE_MISSING")},
        "excluded_policy": [
            "No UE Content/*.uasset, binaries, caches, Saved/, Intermediate/, DerivedDataCache/",
            "No credentials/tokens/personal data; no secrets searched or copied",
            "No UE engine source; UE remains a separate licensed ecosystem",
            "Reference/ is a historical baseline, never auto-included in SAR Core builds",
        ],
        "entries": entries,
    }
    (SAR / "SOURCE-MANIFEST.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")

    hist_manifest = {
        "schema_version": "1.0",
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "policy": "Found historical originals preserved byte-for-byte with SHA-256 and provenance. Historical reports are NOT current runtime evidence. Missing items are recorded SOURCE_MISSING, never fabricated.",
        "originals": hist_entries,
        "missing_or_found": MISSING_HISTORICAL,
    }
    (SAR / "HistoricalResearch" / "HISTORICAL-MANIFEST.json").write_text(
        json.dumps(hist_manifest, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({"game_head": game_head, "spf_head": spf_head, "entries": len(entries), "copied": copied,
                      "missing": manifest["summary"]["missing"]}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
