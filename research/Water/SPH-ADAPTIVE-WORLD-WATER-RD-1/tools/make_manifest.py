"""Generate manifest.json with exact SHA-256 and git blob hashes (read-only)."""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
REPO = PKG.parents[2]  # .../Game/docs/SPH-...-1 -> worktree root? verified below
# HERE = .../Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/tools
# PKG = .../Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1
# PKG.parents[0]=docs, [1]=Game, [2]=worktree root
REPO = PKG.parents[2]


def git(args, cwd=REPO):
    p = subprocess.run(["git"] + args, cwd=str(cwd), capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    return p.stdout.strip() if p.returncode == 0 else None


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def blob_hash(path):
    p = subprocess.run(["git", "hash-object", str(path)], cwd=str(REPO),
                       capture_output=True, text=True, encoding="utf-8")
    return p.stdout.strip() if p.returncode == 0 else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--package-commit", default="")
    args = ap.parse_args()
    inv = json.loads((PKG / "evidence" / "audit-current-state.json").read_text(encoding="utf-8"))
    files = []
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(REPO).as_posix()
        if p.name == "manifest.json" or rel.endswith("evidence/final-head.txt"):
            continue
        files.append(dict(path=rel, bytes=p.stat().st_size,
                          sha256=sha256(p), git_blob=blob_hash(p)))
    manifest = dict(
        schema="awc.manifest.v1",
        package="SPH-ADAPTIVE-WORLD-WATER-RD-1",
        worktree=inv["worktree"]["path"],
        branch=inv["worktree"]["branch"],
        base_sha=inv["worktree"]["base_master"],
        package_commit_candidate=args.package_commit or None,
        package_commit_note="commit1 contains this package; final docs-only evidence commit (manifest + final-head) is HEAD after it; final HEAD SHA is reported in CODEX-HANDOFF / final message (a commit cannot embed its own hash)",
        spec_freeze=json.loads((PKG / "evidence" / "spec-freeze.json").read_text(encoding="utf-8")),
        source_pins={k: dict(git_blob=v["git_blob"], sha256=v["sha256"], bytes=v["bytes"])
                     for k, v in inv["source_pins"].items()},
        contract_pins=inv["contract_pins"],
        files=files,
        files_count=len(files),
        status_summary=dict(
            gate_b=json.loads((PKG / "evidence" / "run-rd-summary.json").read_text(encoding="utf-8"))["gates"]["gate_b"]["statuses"],
            gate_c=json.loads((PKG / "evidence" / "run-rd-summary.json").read_text(encoding="utf-8"))["gates"]["gate_c"]["statuses"],
            gate_d=json.loads((PKG / "evidence" / "run-rd-summary.json").read_text(encoding="utf-8"))["gates"]["gate_d"]["statuses"],
            gate_e=json.loads((PKG / "evidence" / "run-rd-summary.json").read_text(encoding="utf-8"))["gates"]["gate_e"]["statuses"],
            gate_f=json.loads((PKG / "evidence" / "run-rd-summary.json").read_text(encoding="utf-8"))["gates"]["gate_f"]["statuses"],
            gate_g=dict(tests_passed=json.loads((PKG / "evidence" / "tests.json").read_text(encoding="utf-8"))["tests_passed"],
                        tests_total=json.loads((PKG / "evidence" / "tests.json").read_text(encoding="utf-8"))["tests_total"],
                        mutations_detected=json.loads((PKG / "evidence" / "tests.json").read_text(encoding="utf-8"))["mutations_detected"],
                        mutations_total=json.loads((PKG / "evidence" / "tests.json").read_text(encoding="utf-8"))["mutations_total"]),
            gpu_rhi="NOT_RUN", ue_automation="NOT_RUN",
            independent_review="REVIEW_PENDING",
            production_integration="NOT_PERFORMED", production_sph_stepping="OFF",
        ),
    )
    (PKG / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print("manifest written", PKG / "manifest.json", "files", len(files))


if __name__ == "__main__":
    main()
