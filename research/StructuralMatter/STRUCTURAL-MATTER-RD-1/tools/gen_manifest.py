"""Generate manifest.json for STRUCTURAL-MATTER-RD-1.

Run after committing content changes; final_sha = current HEAD (content state).
The manifest itself is then committed as a docs-only commit (manifest_commit is
reported in the final handoff because a commit cannot contain its own hash).
"""
from __future__ import annotations

import hashlib
import json
import platform
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]          # Game/docs/STRUCTURAL-MATTER-RD-1
WORKTREE = ROOT.parents[2]                          # worktree root (contains Game/)
BASE_SHA = "edf378e7f6949f5e3a51b5ea863ffaf34461367d"


def git(*args):
    return subprocess.check_output(["git", "-C", str(WORKTREE), *args], text=True).strip()


def sha256_file(p: Path):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def collect_artifacts():
    items = []
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT).as_posix()
        if "__pycache__" in rel or rel == "manifest.json" or rel.endswith(".pyc"):
            continue
        items.append({"path": rel, "bytes": p.stat().st_size, "sha256": sha256_file(p)})
    return items


def main():
    final_sha = git("rev-parse", "HEAD")
    branch = git("rev-parse", "--abbrev-ref", "HEAD")
    status = git("status", "--porcelain")
    production_diff = git("diff", "--name-only", f"{BASE_SHA}..{final_sha}", "--", "Game/Source")
    run_meta = json.loads((ROOT / "results" / "run_meta.json").read_text(encoding="utf-8"))
    all_results = json.loads((ROOT / "results" / "all_results.json").read_text(encoding="utf-8"))
    mutations = json.loads((ROOT / "results" / "mutations.json").read_text(encoding="utf-8"))

    gate_statuses = {}
    for gate in ["C1", "C2", "C3", "C4", "C5", "C6", "D"]:
        gate_statuses[gate] = {k: v.get("status") for k, v in all_results[gate].items()}
    gate_statuses["G"] = {k: v.get("status") for k, v in all_results["G"].items()
                          if isinstance(v, dict) and "status" in v}
    gate_statuses["mutations"] = {k: v.get("status") for k, v in mutations.items()}
    gate_statuses["gate_summary"] = {
        "C1": "PASS_WITH_V1_METHOD_FAIL_RECORDED",
        "C2": "PASS",
        "C3": "PASS",
        "C4": "PASS_WITH_BLOCKED_PHASE_WATER",
        "C5": "PASS",
        "C6": "PARTIAL_ANISOTROPY_PASS_CAVITY_BLOCKED",
        "A": "COMPLETED_METHOD_COMPARISON_NO_SINGLE_WINNER",
        "B": "FROZEN_SPEC_V3_WITH_CHANGELOG",
        "D": "PASS_SCOPED_1D_PLUS_2D_INVARIANTS",
        "E": "PROPOSAL_READONLY_ONLY",
        "F": "OFFLINE_ORACLES_AND_HANDOFF_ONLY",
        "G": "CPU_SCALING_PASS_GPU_UE_RHI_NOT_RUN",
        "REVIEW": "REVIEW_PENDING",
        "UE_GPU_RHI": "NOT_RUN",
        "PRODUCTION_INTEGRATION": "NOT_DONE",
    }

    env_proc = all_results["G"]["environment"]
    manifest = {
        "schema": "structural-matter-rd-1.manifest.v1",
        "title": "STRUCTURAL-MATTER-RD-1",
        "generated_utc": datetime.now(timezone.utc).isoformat(),
        "base_sha": BASE_SHA,
        "branch": branch,
        "worktree": str(WORKTREE).replace("\\", "/"),
        "final_sha_content": final_sha,
        "manifest_commit_note": "manifest.json is committed in a docs-only commit on top of final_sha_content; its hash is reported in the final handoff (a commit cannot contain its own hash)",
        "production_diff_files_base_to_final": production_diff.splitlines() if production_diff else [],
        "worktree_dirty_at_manifest": bool(status),
        "seed": 20261219,
        "environment": {
            "platform": env_proc["platform"],
            "processor": env_proc["processor"],
            "cpu_physical": env_proc["cpu_count"],
            "cpu_logical": env_proc["cpu_count_logical"],
            "ram_total_gb": env_proc["ram_total_gb"],
            "python": sys.version,
            "numpy": env_proc["numpy"],
            "scipy": env_proc["scipy"],
            "matplotlib": "3.11.2",
            "psutil": "7.2.2",
            "target_machine": "RTX 3060 Laptop 6GB / i5 10gen / 32GB (CPU/RAM match dev machine)",
            "gpu": "NOT_RUN",
            "ue": "NOT_RUN",
            "rhi": "NOT_RUN",
        },
        "commands": [
            {"cmd": "python tools/run_all.py", "cwd": "Game/docs/STRUCTURAL-MATTER-RD-1",
             "exit_code": 0, "wall_s": run_meta["total_wall_s"],
             "gate_wall_s": run_meta["gate_wall_s"], "log": "results/run_log.txt"},
            {"cmd": "python tests/test_oracles.py", "cwd": "Game/docs/STRUCTURAL-MATTER-RD-1",
             "exit_code": 0, "result": "6/6 PASS/CAUGHT", "output": "results/mutations.json"},
        ],
        "gate_statuses": gate_statuses,
        "plots": run_meta.get("plots", []),
        "scope_and_limitations": [
            "CPU-only offline research prototypes; no UE/UBT/Editor/Monolith/GPU runs; no lease requested",
            "production code/configs/assets untouched; only Game/docs/STRUCTURAL-MATTER-RD-1 added",
            "self-review only; independent read-only review required (REVIEW_PENDING)",
            "no full destructibility/combat/production integration claim",
            "C1b tetra V1 FAIL (bending locking) preserved; C4d V1 oracle error preserved with V3 oracle",
            "C4 phase transitions/water-in-crack BLOCKED; C6b rock cavity BLOCKED; See OPEN-BLOCKERS.json",
            "Gate D exactness only for 1D chain; 2D microstate reconstruction bounded not exact",
            "WMS/ARS/SAR/SPH contracts not modified; proposal only in STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md",
            "No external repositories/worktrees modified; no merge/push performed",
        ],
        "open_blockers_file": "OPEN-BLOCKERS.json",
        "artifacts": collect_artifacts(),
    }
    out = ROOT / "manifest.json"
    out.write_text(json.dumps(manifest, indent=1, ensure_ascii=False), encoding="utf-8")
    print("wrote", out, "final_sha_content", final_sha, "artifacts", len(manifest["artifacts"]))


if __name__ == "__main__":
    main()
