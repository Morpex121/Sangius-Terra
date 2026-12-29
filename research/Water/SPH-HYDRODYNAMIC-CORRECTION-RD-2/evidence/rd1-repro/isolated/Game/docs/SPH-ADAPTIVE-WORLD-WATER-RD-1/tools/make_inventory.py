"""Read-only inventory for SPH-ADAPTIVE-WORLD-WATER-RD-1 (no writes to foreign trees)."""
from __future__ import annotations

import hashlib
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[3]  # worktree root: .../Game-SPH-ADAPTIVE-WATER-RD-1
OUT = HERE.parent / "evidence"


def git(args, cwd=REPO):
    try:
        p = subprocess.run(["git"] + args, cwd=str(cwd), capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=60)
        return dict(rc=p.returncode, out=p.stdout.strip(), err=p.stderr.strip()[:500])
    except Exception as e:
        return dict(rc=-1, out="", err=repr(e))


def sha256(path: pathlib.Path):
    if not path.exists():
        return None
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    inv = {}
    inv["worktree"] = dict(
        path=REPO.as_posix(),
        branch=git(["rev-parse", "--abbrev-ref", "HEAD"])["out"],
        head=git(["rev-parse", "HEAD"])["out"],
        base_master=git(["rev-parse", "master"])["out"],
        status_short=git(["status", "--short"])["out"].splitlines()[:40],
        status_note="this worktree starts clean at base; files added only under Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/",
    )
    # worktree list (read-only)
    wt = git(["worktree", "list", "--porcelain"])["out"]
    entries = []; cur = {}
    for line in wt.splitlines():
        if line.startswith("worktree "):
            if cur: entries.append(cur)
            cur = {"worktree": line[len("worktree "):]}
        elif line.startswith("HEAD "):
            cur["head"] = line[len("HEAD "):]
        elif line.startswith("branch "):
            cur["branch"] = line[len("branch "):]
        elif line.startswith("locked"):
            cur["locked"] = line
    if cur: entries.append(cur)
    inv["all_worktrees"] = entries
    # key foreign trees: read-only status (never modify)
    key_paths = [
        "C:/Users/Hasee/Desktop/projekt/Game",
        "C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration",
        "C:/Users/Hasee/Desktop/projekt/Game-UnifiedMatterCore",
        "C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE",
        "C:/Users/Hasee/Desktop/projekt/Game-WGS",
        "C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2",
        "C:/Users/Hasee/Desktop/projekt/Game-ARS-02",
        "C:/Users/Hasee/Desktop/projekt/Game-SMS-RD1-RD2-REMEDIATION-1",
    ]
    foreign = {}
    for p in key_paths:
        pp = pathlib.Path(p)
        if not pp.exists():
            foreign[p] = dict(exists=False)
            continue
        st = git(["status", "--short"], cwd=pp)
        lines = st["out"].splitlines()
        foreign[p] = dict(exists=True, head=git(["rev-parse", "HEAD"], cwd=pp)["out"],
                          branch=git(["rev-parse", "--abbrev-ref", "HEAD"], cwd=pp)["out"],
                          status_rc=st["rc"], dirty_count=len(lines),
                          dirty_sample=lines[:25],
                          note="read-only inventory; untracked/working-tree changes of other agents were not touched")
    inv["foreign_trees_readonly"] = foreign
    # source pins (git blob hash + sha256)
    pins = [
        "Game/Source/Game/Runes/WaterSphCore.h",
        "Game/Source/Game/Runes/WaterSphCore.cpp",
        "Game/Source/Game/Runes/WaterSphNeighbors.h",
        "Game/Source/Game/Runes/WaterSphCoarsen.cpp",
        "Game/Source/Game/Runes/WaterIceMotion.cpp",
        "Game/Source/Game/Runes/RuneShallowWaterSubsystem.h",
        "Game/Source/Game/Runes/RuneShallowWaterSubsystem.cpp",
        "Game/Source/Game/Terrain/StTerrainLakePatch.h",
        "Game/Source/Game/Terrain/StTerrainLakePatch.cpp",
        "Game/Source/Game/Terrain/StTerrainLakeVolume.h",
        "Game/Source/Game/Terrain/StTerrainLakeVolume.cpp",
        "Game/Source/Game/Terrain/StTerrainWaterBridge.h",
        "Game/Source/Game/Terrain/StTerrainWaterBridge.cpp",
        "Game/Source/Game/World/SimLoadGovernor.h",
        "Game/Source/Game/World/SimLoadGovernor.cpp",
        "Game/docs/data/materials.csv",
    ]
    inv["source_pins"] = {}
    for rel in pins:
        blob = git(["rev-parse", f"HEAD:{rel}"])["out"]
        p = REPO / rel
        inv["source_pins"][rel] = dict(git_blob=blob, sha256=sha256(p),
                                       bytes=p.stat().st_size if p.exists() else None)
    # handoff/contract docs read-only inventory
    docs = [
        "Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/REPORT.md",
        "Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/INTEGRATION_HANDOFF.md",
        "Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json",
        "Game/docs/AM-03A.md", "Game/docs/AM-03-ENERGY-1.md", "Game/docs/AM-03B.md",
        "Game/docs/SPH-NEIGHBOR-2.md", "Game/docs/SPH-PRESSURE-FORM-1.md",
        "Game/docs/SPH-PRESSURE-SI-1.md",
        "Game/docs/PENDING-PROGRESS-1.md", "Game/docs/SIM-LOAD.md",
        "Game/docs/SIM-LOAD-ADDENDUM.md", "Game/docs/CANON.md",
        "Game/docs/NEXT.md", "Game/docs/STATUS.md",
    ]
    inv["handoff_docs_in_master"] = {
        d: dict(present=(REPO / d).exists(), sha256=sha256(REPO / d)) for d in docs
    }
    inv["foreign_docs_readonly"] = {}
    for label, base in [
        ("WGS", "C:/Users/Hasee/Desktop/projekt/Game-WGS"),
        ("WMS", "C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2"),
        ("ARS", "C:/Users/Hasee/Desktop/projekt/Game-ARS-02"),
        ("SMS", "C:/Users/Hasee/Desktop/projekt/Game-SMS-RD1-RD2-REMEDIATION-1"),
    ]:
        bp = pathlib.Path(base)
        if not bp.exists():
            inv["foreign_docs_readonly"][label] = dict(exists=False)
            continue
        docdir = bp / "Game" / "docs"
        found = []
        if docdir.exists():
            for p in sorted(docdir.rglob("*.md")):
                n = p.name.upper()
                if any(k in n for k in ("WGS", "WMS", "ARS", "SMS", "CONTRACT", "HANDOFF", "PREFLIGHT", "READINESS", "REPORT")):
                    found.append(p.relative_to(bp).as_posix())
        inv["foreign_docs_readonly"][label] = dict(worktree=base,
                                                   head=git(["rev-parse", "HEAD"], cwd=bp)["out"],
                                                   docs_sample=found[:60])
    # stepping / flags audit from source (read-only)
    def grep_count(pattern, path):
        p = REPO / path
        if not p.exists():
            return None
        txt = p.read_text(encoding="utf-8", errors="replace")
        return txt.count(pattern)
    inv["stepping_flags_audit"] = dict(
        production_sph_stepping="OFF (per NEXT/STATUS/water-gates.json; FCore.Step is diagnostic-only; bProbeWorldStep opt-in default false)",
        bProbeWorldStep_decl_count=grep_count("bProbeWorldStep", "Game/Source/Game/Runes/WaterSphCore.h"),
        Step_definition_count=grep_count("void FCore::Step", "Game/Source/Game/Runes/WaterSphCore.cpp"),
        gpu_rhi_note="FCore is CPU C++ array math; RuneShallowWaterSubsystem has GPU shallow-water Niagara grid (defaults 512^2, 2000 cm) but headless -nullrhi does not create it; GPU/RHI NOT_RUN in this RD",
        gpu_grid_defaults_note="RuneShallowWaterSubsystem.cpp:537 comment 512^2 / 2000cm; not executed here",
    )
    # water test files list
    testdir = REPO / "Game/Source/Game/Runes"
    inv["water_test_files"] = sorted(p.name for p in testdir.glob("Water*Test*.cpp"))
    inv["terrain_lake_test_files"] = sorted(p.name for p in (REPO / "Game/Source/Game/Terrain").glob("StTerrainLake*Test*.cpp"))
    # branch head pins for documented foreign contracts (read-only)
    inv["contract_pins"] = {
        "master": inv["worktree"]["base_master"],
        "spf_am_unified_matter_core_1_branch_head": git(["rev-parse", "terralab/spf-am-unified-matter-core-1"])["out"],
        "msph_candidate_branch_head": git(["rev-parse", "terralab/am-sph-physical-candidate-1"])["out"],
        "wgs_branch_head": git(["rev-parse", "terralab/wgs-genesis-foundation-1"])["out"],
        "wms_01c_r2_head": git(["rev-parse", "terralab/wms-01c-r2"])["out"],
        "ars_02_head": git(["rev-parse", "terralab/ars-02-geometry-instancing-lod"])["out"],
    }
    (OUT / "audit-current-state.json").write_text(json.dumps(inv, indent=2), encoding="utf-8")
    print("inventory written", OUT / "audit-current-state.json")
    print("worktree", inv["worktree"]["branch"], inv["worktree"]["head"])
    for p, f in foreign.items():
        print("foreign", p, f.get("exists"), f.get("dirty_count"), f.get("branch"))


if __name__ == "__main__":
    main()
