"""Generate manifest.json for STRUCTURAL-MATTER-RD-2. Run after content commit;
records final_sha_content = current HEAD; manifest itself is committed separately
(a commit cannot contain its own hash)."""
from __future__ import annotations

import hashlib
import json
import platform
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKTREE = ROOT.parents[2]
BASE_RD1 = "f9d4885e6f6010cd467822e34b68e040c920bd8d"
RD1_CONTENT = "58eee1ced2e8e60ff0644593f9c0469d9caffc50"


def git(*args):
    return subprocess.check_output(["git", "-C", str(WORKTREE), *args], text=True).strip()


def sha256_file(p: Path):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def artifacts():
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
    changed = git("diff", "--name-only", f"{BASE_RD1}..{final_sha}").splitlines()
    foreign = [x for x in changed if not x.startswith("Game/docs/STRUCTURAL-MATTER-RD-2/")]
    allr = json.loads((ROOT / "results" / "all_results.json").read_text(encoding="utf-8"))
    mut = json.loads((ROOT / "results" / "mutations_rd2.json").read_text(encoding="utf-8"))
    rep = json.loads((ROOT / "results" / "rd1_reproduction.json").read_text(encoding="utf-8"))
    meta = json.loads((ROOT / "results" / "run_meta.json").read_text(encoding="utf-8"))
    statuses = {}
    for gate in ["A", "B", "C", "D", "E", "F", "G"]:
        statuses[gate] = {k: v.get("status") for k, v in allr[gate].items()
                          if isinstance(v, dict) and "status" in v}
    statuses["mutations_rd2"] = {k: v.get("status") for k, v in mut.items()}
    statuses["rd1_reproduction"] = {k: v.get("status") for k, v in rep.get("checks", {}).items()}
    statuses["gate_summary"] = {
        "A": "PASS",
        "B": "FAIL (objectivity goal; bending PARTIAL)",
        "C": "PARTIAL/FAIL strict (full passes thin/thick but locks volumetric; SRI removes locking but non-monotone)",
        "D": "PASS scoped (fracture localization with volume correction) + ghost dynamic BLOCKED",
        "E": "PARTIAL (elastic 1D hybrid interface PASS; crack crossing BLOCKED; adaptation PASS)",
        "F": "PASS scoped (SI synthetic enthalpy) + AM/SPH integration BLOCKED",
        "G": "PASS CPU benchmarks + mutations M6-M12 CAUGHT; GPU/UE/RHI NOT_RUN",
        "REVIEW": "REVIEW_PENDING",
        "RD1_ACCEPTANCE": "NOT_PERFORMED",
        "PRODUCTION_INTEGRATION": "NOT_DONE",
    }
    env = allr["G"]["environment"]
    manifest = {
        "schema": "structural-matter-rd-2.manifest.v1",
        "title": "STRUCTURAL-MATTER-RD-2",
        "generated_utc": datetime.now(timezone.utc).isoformat(),
        "base_rd1_manifest_commit": BASE_RD1,
        "base_rd1_content_sha": RD1_CONTENT,
        "branch": branch,
        "worktree": str(WORKTREE).replace("\\", "/"),
        "final_sha_content": final_sha,
        "manifest_commit_note": "manifest.json is committed in a separate docs-only commit on top of final_sha_content; its hash is reported in the final handoff",
        "changed_files_base_to_final": changed,
        "foreign_files_changed": foreign,
        "worktree_dirty_at_manifest": bool(status),
        "spec_version": "V5 (V1-V5 history in SPEC.md)",
        "seed": 20261219,
        "environment": {
            "platform": env["platform"], "processor": env["processor"],
            "cpu_physical": env["cpu_physical"], "cpu_logical": env["cpu_logical"],
            "ram_total_gb": env["ram_total_gb"], "python": sys.version,
            "numpy": env["numpy"], "scipy": env["scipy"],
            "matplotlib": "3.11.2", "psutil": "7.2.2",
            "target_machine": "RTX 3060 Laptop 6GB / i5 10gen / 32GB (CPU/RAM match dev machine)",
            "gpu": "NOT_RUN", "ue": "NOT_RUN", "rhi": "NOT_RUN",
        },
        "commands": [
            {"cmd": "python tools/reproduce_rd1.py", "cwd": "Game/docs/STRUCTURAL-MATTER-RD-2",
             "exit_code": 0, "wall_s": rep.get("values", {}).get("fresh_wall_s"),
             "output": "results/rd1_reproduction.json",
             "status": {k: v.get("status") for k, v in rep.get("checks", {}).items()}},
            {"cmd": "python tools/run_all.py", "cwd": "Game/docs/STRUCTURAL-MATTER-RD-2",
             "exit_code": 0, "wall_s": meta.get("total_wall_s"),
             "gate_wall_s": meta.get("gate_wall_s"), "log": "results/run_log.txt"},
            {"cmd": "python tests/test_rd2.py", "cwd": "Game/docs/STRUCTURAL-MATTER-RD-2",
             "exit_code": 0, "result": "7/7 CAUGHT", "output": "results/mutations_rd2.json"},
        ],
        "gate_statuses": statuses,
        "plots": meta.get("plots", []),
        "scope_and_limitations": [
            "CPU-only offline research prototypes; UE/UBT/Editor/Monolith/GPU/RHI NOT_RUN; no lease requested",
            "All changes limited to Game/docs/STRUCTURAL-MATTER-RD-2/; RD-1 and production/configs/assets/canon untouched",
            "Self-review only; independent read-only review required (REVIEW_PENDING); RD-1 acceptance not performed",
            "Gate B objective fracture goal FAIL (spread and mean target not met); FAIL preserved, not tuned to PASS",
            "Gate C strict monotonicity SRI FAIL / full volumetric locking recorded; Gate D ghost dynamic BLOCKED; "
            "Gate E crack crossing BLOCKED; Gate F AM/SPH bridge BLOCKED; bending task PARTIAL",
            "Energy ledgers: PD drift_rel ~1e-7-1e-8 on traction series; FEM damage ~1e-3; D initial-velocity loading unstable diagnostic",
            "No production readiness, no full destructibility/combat claim, no single-method winner",
            "No external contracts edited; CONTRACT-DELTA.md is proposal only; WMS TT5 Copper scope respected",
        ],
        "open_blockers_file": "OPEN-BLOCKERS.json",
        "artifacts": artifacts(),
    }
    out = ROOT / "manifest.json"
    out.write_text(json.dumps(manifest, indent=1, ensure_ascii=False), encoding="utf-8")
    print("wrote", out, "final_sha_content", final_sha, "artifacts", len(manifest["artifacts"]),
          "foreign", foreign, "dirty", bool(status))


if __name__ == "__main__":
    main()
