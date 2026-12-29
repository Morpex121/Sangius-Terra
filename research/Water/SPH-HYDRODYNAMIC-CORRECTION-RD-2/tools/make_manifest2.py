"""RD-2 manifest: exact SHA-256 + git blob hashes (source pins, outputs, evidence)."""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import subprocess

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
REPO = PKG.parents[2]


def git(args):
    p = subprocess.run(["git"] + args, cwd=str(REPO), capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    return p.stdout.strip() if p.returncode == 0 else None


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def blob(p):
    r = subprocess.run(["git", "hash-object", str(p)], cwd=str(REPO), capture_output=True,
                       text=True, encoding="utf-8")
    return r.stdout.strip() if r.returncode == 0 else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--package-commit", default="")
    args = ap.parse_args()
    pins_rel = [
        "Game/Source/Game/Runes/WaterSphCore.h",
        "Game/Source/Game/Runes/WaterSphCore.cpp",
        "Game/Source/Game/Runes/WaterSphNeighbors.h",
        "Game/Source/Game/Runes/WaterSphCoarsen.cpp",
        "Game/Source/Game/Runes/WaterIceMotion.cpp",
        "Game/Source/Game/Runes/RuneShallowWaterSubsystem.h",
        "Game/Source/Game/Runes/RuneShallowWaterSubsystem.cpp",
        "Game/Source/Game/Terrain/StTerrainLakeVolume.cpp",
        "Game/Source/Game/Terrain/StTerrainWaterBridge.h",
        "Game/Source/Game/Terrain/StTerrainWaterBridge.cpp",
        "Game/Source/Game/World/SimLoadGovernor.h",
        "Game/docs/data/materials.csv",
    ]
    pins = {}
    for rel in pins_rel:
        pins[rel] = dict(git_blob=git(["rev-parse", f"HEAD:{rel}"]), sha256=sha(REPO / rel),
                         bytes=(REPO / rel).stat().st_size)
    files = []
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(REPO).as_posix()
        if p.name == "manifest.json" or rel.endswith("evidence/final-head.txt"):
            continue
        files.append(dict(path=rel, bytes=p.stat().st_size, sha256=sha(p), git_blob=blob(p)))
    rd1 = pathlib.Path("Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/evidence")
    rep = dict(
        schema="awc.rd2.manifest.v1",
        package="SPH-HYDRODYNAMIC-CORRECTION-RD-2",
        worktree=str(REPO).replace("\\", "/"),
        branch=git(["rev-parse", "--abbrev-ref", "HEAD"]),
        base_sha="1d30178d4d621edb0cf54ff137e4eed317d905ba",
        package_commit_candidate=args.package_commit or None,
        package_commit_note="commit1 contains package; final docs-only evidence commit (manifest+final-head) is HEAD after it; final SHA reported in CODEX-HANDOFF/final message",
        spec_freeze=json.loads((PKG / "evidence" / "spec-freeze.json").read_text(encoding="utf-8")),
        rd1_evidence_untouched_note="RD-1 worktree/evidence not modified; baseline reproduced in evidence/rd1-repro via isolated copy",
        source_pins=pins,
        files=files,
        files_count=len(files),
        status_summary=dict(
            gate_a="PASS_SCOPED (baseline reproduced exactly)",
            gate_c="PASS_SCOPED except first-moment gradient PARTIAL (3.47%)",
            gate_h="PARTIAL (N12/N16 PASS_SCOPED; N8 FAIL)",
            gate_d="PARTIAL (front/convergence/CFL/mass PASS; L1 finest 16.6% >10%, holdout L1 23.7% >15%)",
            gate_w="PARTIAL/FAIL (L1 vs SWE 1.006; reflection not observed)",
            gate_o="PASS_SCOPED (obstacle; thin wall swept)",
            gate_c_contact="PASS_SCOPED (C1/C2/C3/C4 closure 0; full floating buoyancy NOT_RUN)",
            gate_l="PARTIAL (mass/leak PASS; 18744 wall-safety corrections)",
            gate_e_fp32="PASS_SCOPED",
            gate_e_adapt="PASS_SCOPED",
            gate_f_tests="18/18 tests, 9/9 mutations (3 repeats)",
            ue_gpu_rhi="NOT_RUN", production_sph_stepping="OFF",
            wgs="BLOCKED", wms_native="NOT_RUN", sms_ice="BLOCKED",
            independent_review="REVIEW_PENDING",
            production_integration="NOT_PERFORMED",
        ),
    )
    (PKG / "manifest.json").write_text(json.dumps(rep, indent=2), encoding="utf-8")
    print("manifest written", PKG / "manifest.json", "files", len(files))


if __name__ == "__main__":
    main()
