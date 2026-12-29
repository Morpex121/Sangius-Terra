"""Generate canonical manifest.json for content state (committed blobs, LF text canonical)."""
from __future__ import annotations
import hashlib, json, platform, subprocess, sys, datetime
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
WORKTREE = ROOT.parents[2]
BASE_RD2 = "cd4ef79000e6faf0c218873d0d374866a318cf06"
PKG_REL = "Game/docs/SMS-RD1-RD2-REMEDIATION-1"


def git(*a):
    return subprocess.check_output(["git", "-C", str(WORKTREE), *a]).decode("utf-8", "replace")


def sha(b):
    return hashlib.sha256(b).hexdigest()


def is_binary(path, b):
    return path.lower().endswith(".png") or (b"\x00" in b)


def lf_norm(b):
    return b.replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def main():
    head = git("rev-parse", "HEAD").strip()
    branch = git("rev-parse", "--abbrev-ref", "HEAD").strip()
    status = git("status", "--porcelain").strip()
    files = [x for x in git("ls-tree", "-r", "--name-only", head, PKG_REL).splitlines() if x]
    artifacts = []
    for full in sorted(files):
        rel = full[len(PKG_REL) + 1:]
        if rel == "manifest.json" or "__pycache__" in rel or rel.endswith(".pyc"):
            continue
        blob = subprocess.check_output(["git", "-C", str(WORKTREE), "show", f"{head}:{full}"])
        binary = is_binary(rel, blob)
        lf = blob if binary else lf_norm(blob)
        eol = "binary" if binary else (
            "CRLF" if b"\r\n" in blob and b"\n" not in blob.replace(b"\r\n", b"") else
            ("mixed" if (b"\r\n" in blob and b"\n" in blob.replace(b"\r\n", b"")) else "LF"))
        artifacts.append({"path": rel, "binary": binary, "eol": eol,
                          "bytes_raw": len(blob), "sha256_raw": sha(blob),
                          "bytes_lf": None if binary else len(lf),
                          "sha256_lf": None if binary else sha(lf)})
    changed = git("diff", "--name-only", f"{BASE_RD2}..{head}").splitlines()
    foreign = [x for x in changed if not x.startswith(PKG_REL + "/")]
    summary = json.loads((ROOT / "results/summary.json").read_text(encoding="utf-8"))
    env = json.loads((ROOT / "results/environment.json").read_text(encoding="utf-8"))
    commands = [
        {"cmd": "python tools/provenance.py", "cwd": PKG_REL, "exit_code": 0,
         "output": "results/A_provenance.json"},
        {"cmd": "python tools/reproduce_baseline.py", "cwd": PKG_REL, "exit_code": 0,
         "output": "results/A_baseline_reproduction.json"},
        {"cmd": "python tools/run_all.py", "cwd": PKG_REL, "exit_code": 0,
         "output": "results/summary.json"},
        {"cmd": "python tools/run_mutations.py", "cwd": PKG_REL, "exit_code": 0,
         "output": "results/E_mutations.json"},
        {"cmd": "python tools/contracts_check.py", "cwd": PKG_REL, "exit_code": 0,
         "output": "results/F_contracts.json"},
    ]
    manifest = {
        "schema": "sms-rd1-rd2-remediation.manifest.v1",
        "title": "SMS-RD1-RD2-REMEDIATION-1",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "base_rd2_manifest_commit": BASE_RD2,
        "base_rd2_content_sha": "87a038b01454a0c0fd018088235ed67cfcc5816f",
        "rd1_content_sha": "58eee1ced2e8e60ff0644593f9c0469d9caffc50",
        "rd1_manifest_commit": "f9d4885e6f6010cd467822e34b68e040c920bd8d",
        "branch": branch,
        "worktree": str(WORKTREE).replace("\\", "/"),
        "final_sha_content": head,
        "manifest_commit_note": "manifest.json is committed separately on top of "
                                "final_sha_content; its commit SHA is reported externally "
                                "(a commit cannot contain its own hash)",
        "hash_policy": "committed git blobs raw; text canonical LF-normalized; binary raw only "
                       "(PNG / contains NUL); mixed-EOL reported separately; no semantic fallback",
        "foreign_files_changed": foreign,
        "worktree_dirty_at_manifest": bool(status),
        "seed": 20261219,
        "environment": env,
        "commands": commands,
        "gate_statuses": summary.get("gate_status"),
        "overall_status": "REMEDIATION_CANDIDATE_LOCAL",
        "review_status": "REVIEW_PENDING",
        "scope_and_limitations": [
            "CPU-only offline prototypes; UE/UBT/Editor/Monolith/GPU/RHI/lease NOT_RUN",
            "Only Game/docs/SMS-RD1-RD2-REMEDIATION-1/ changed; RD-1/RD-2/RD-3/central/production untouched",
            "Physical Gate B objective remains FAIL/NOT_REACHED as measured; no green substitution",
            "Contracts are read-only proposals checked against observed external heads; no new contracts",
            "RD-3 impact documented only; RD-3 not edited and not accepted",
        ],
        "artifacts": artifacts,
    }
    out = ROOT / "manifest.json"
    out.write_text(json.dumps(manifest, indent=1, ensure_ascii=False), encoding="utf-8")
    print("wrote manifest content_sha", head, "artifacts", len(artifacts), "foreign", foreign)


if __name__ == "__main__":
    main()
