"""Generate manifest.json for STRUCTURAL-MATTER-RD-3 (run after content commit;
manifest committed separately to avoid self-hash cycle)."""
from __future__ import annotations

import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKTREE = ROOT.parents[2]
BASE_RD2 = "cd4ef79000e6faf0c218873d0d374866a318cf06"
RD2_CONTENT = "87a038b01454a0c0fd018088235ed67cfcc5816f"


def git(*a):
    return subprocess.check_output(["git", "-C", str(WORKTREE), *a], text=True).strip()


def sha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    return h.hexdigest()


def artifacts():
    out = []
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT).as_posix()
        if "__pycache__" in rel or rel == "manifest.json" or rel.endswith(".pyc"):
            continue
        out.append({"path": rel, "bytes": p.stat().st_size, "sha256": sha(p)})
    return out


def main():
    final_sha = git("rev-parse", "HEAD")
    branch = git("rev-parse", "--abbrev-ref", "HEAD")
    status = git("status", "--porcelain")
    changed = git("diff", "--name-only", f"{BASE_RD2}..{final_sha}").splitlines()
    foreign = [x for x in changed if not x.startswith("Game/docs/STRUCTURAL-MATTER-RD-3/")]
    allr = json.loads((ROOT / "results" / "all_results.json").read_text(encoding="utf-8"))
    mut = json.loads((ROOT / "results" / "mutations_rd3.json").read_text(encoding="utf-8"))
    rep = json.loads((ROOT / "results" / "rd2_reproduction.json").read_text(encoding="utf-8"))
    meta = json.loads((ROOT / "results" / "run_meta.json").read_text(encoding="utf-8"))
    st = {}
    for g in ["A", "B", "C", "D", "E", "F", "G"]:
        st[g] = {k: v.get("status") for k, v in allr.get(g, {}).items()
                 if isinstance(v, dict) and "status" in v}
    st["mutations_rd3"] = {k: v.get("status") for k, v in mut.items()}
    st["rd2_reproduction"] = {k: v.get("status") for k, v in rep.get("checks", {}).items()}
    st["gate_summary"] = {
        "A": "PASS",
        "B": "FAIL (both candidates; peak/G_f/simultaneous calibration; SB-PD diffuse/partial; bending BLOCKED)",
        "C": "BLOCKED (2D hybrid not implemented; 1D not substituted)",
        "D": "D1 PASS / D2 BLOCKED / D3 PARTIAL (collapse contact energy dt-dependent)",
        "E": "PASS scoped (portable core/vectors/benchmark; bridges blocked)",
        "F": "PASS (M13-M18 CAUGHT + core vectors)",
        "G": "PASS CPU environment; GPU/UE/RHI NOT_RUN",
        "REVIEW": "REVIEW_PENDING",
        "RD1_RD2_ACCEPTANCE": "NOT_PERFORMED",
        "PRODUCTION_INTEGRATION": "NOT_DONE",
    }
    manifest = {
        "schema": "structural-matter-rd-3.manifest.v1",
        "title": "STRUCTURAL-MATTER-RD-3",
        "generated_utc": datetime.now(timezone.utc).isoformat(),
        "base_rd2_manifest_commit": BASE_RD2,
        "base_rd2_content_sha": RD2_CONTENT,
        "branch": branch,
        "worktree": str(WORKTREE).replace("\\", "/"),
        "final_sha_content": final_sha,
        "manifest_commit_note": "manifest.json is committed in a separate docs-only commit on top of final_sha_content; manifest hash reported in final handoff",
        "changed_files_base_to_final": changed,
        "foreign_files_changed": foreign,
        "worktree_dirty_at_manifest": bool(status),
        "spec_version": "V2 (+V1 base); history in SPEC.md",
        "seed": 20261219,
        "environment": {
            "platform": sys.platform, "python": sys.version,
            "numpy": __import__("numpy").__version__,
            "scipy": __import__("scipy").__version__,
            "gpu": "NOT_RUN", "ue": "NOT_RUN", "rhi": "NOT_RUN",
        },
        "commands": [
            {"cmd": "python tools/reproduce_rd2.py",
             "cwd": "Game/docs/STRUCTURAL-MATTER-RD-3", "exit_code": 0,
             "output": "results/rd2_reproduction.json",
             "status": {k: v.get("status") for k, v in rep.get("checks", {}).items()}},
            {"cmd": "python tests/test_rd3.py", "cwd": "Game/docs/STRUCTURAL-MATTER-RD-3",
             "exit_code": 0, "outputs": ["results/mutations_rd3.json", "results/core_test_vectors.json"]},
            {"cmd": "python tools/run_all.py", "cwd": "Game/docs/STRUCTURAL-MATTER-RD-3",
             "exit_code": 0, "wall_s": meta.get("total_wall_s"),
             "gate_wall_s": meta.get("gate_wall_s"), "log": "results/run_log.txt"},
        ],
        "gate_statuses": st,
        "plots": meta.get("plots", []),
        "scope_and_limitations": [
            "CPU-only offline research; UE/UBT/Editor/Monolith/GPU/RHI NOT_RUN; lease Codex not taken",
            "All changes in Game/docs/STRUCTURAL-MATTER-RD-3/ only; RD-1/RD-2/production/configs/assets/canon untouched",
            "Self-review only; independent review required (REVIEW_PENDING); RD-1/RD-2 not accepted",
            "Gate B FAIL preserved; RD-2 FAIL B preserved (PD 31.1%/+87%, FEM 12.8%/+65%)",
            "Gate C BLOCKED; Gate D D2 BLOCKED, D3 PARTIAL; Gates B bending BLOCKED; SB-PD partial",
            "Gc=300 kJ/m2 is synthetic target, not universal; A_plane one-plane convention; A_actual only extent-based",
            "No production readiness; no 2D hybrid crack crossing; no 2D adaptive crack growth; AM/SPH/PROPERTY_SOURCE_SPLIT/WMS/ARS/SAR blocked/scoped",
        ],
        "open_blockers_file": "OPEN-BLOCKERS.json",
        "artifacts": artifacts(),
    }
    out = ROOT / "manifest.json"
    out.write_text(json.dumps(manifest, indent=1, ensure_ascii=False), encoding="utf-8")
    print("wrote", out, "final", final_sha, "artifacts", len(manifest["artifacts"]),
          "foreign", foreign, "dirty", bool(status))


if __name__ == "__main__":
    main()
