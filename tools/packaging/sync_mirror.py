#!/usr/bin/env python3
"""Gate J: sync the cloud-lab mirror from the current local project.

- dry-run by DEFAULT; --apply writes changes into the mirror working tree.
- explicit allowlist of source paths (same mapping as build_mirror.py).
- forbidden extensions blocked; secret scan on changed content.
- detects changed/added/removed files via PROVENANCE.csv sha256.
- updates manifests/SOURCE-BASELINE.json (new alpha SHA).
- research packages stay pinned to their recorded branch SHAs unless
  --refresh-research is given (provenance preserved).
- size control; report; NO automatic push; re-runnable; Windows-compatible.

Usage:
  python tools/packaging/sync_mirror.py                 # dry-run
  python tools/packaging/sync_mirror.py --apply         # write changes
  python tools/packaging/sync_mirror.py --apply --commit  # + local commit (no push)
"""
import argparse
import csv
import hashlib
import io
import json
import re
import subprocess
import sys
import tarfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROJEKT = ROOT.parent
GAME = PROJEKT / "Game"
R3A_WT = PROJEKT / "Game-R3A"
SPF = PROJEKT / "SangiusPhysicsFramework"
SAR = PROJEKT / "SangiusAdaptiveRuntime"
ALPHA_BRANCH = "codex/r3-alpha1-integration"
NOW = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")

# allowlist: (repo, ref_kind, source_path, mirror_dir)
ALLOWLIST = [
    (GAME, "alpha", "Game/Source", "project/Source"),
    (GAME, "alpha", "Game/Config", "project/Config"),
    (GAME, "alpha", "Game/Game.uproject", "project/Config"),
    (GAME, "alpha", "Game/docs/specs", "project/Contracts/specs"),
    (GAME, "alpha", "Game/Source/Game/R3Contracts", "project/Contracts/R3Contracts"),
    (GAME, "alpha", "Game/docs", "project/Documentation"),
    (GAME, "alpha", "AGENTS.md", "project/BuildMetadata"),
    (GAME, "alpha", ".gitattributes", "project/BuildMetadata"),
    (GAME, "alpha", ".gitignore", "project/BuildMetadata"),
    (GAME, "alpha", "tools", "tools/ue-reference"),
    (GAME, "alpha", "tools/central", "tests/standalone/central-harness"),
    (SPF, "head", ".", "project/External/SPF"),
    (SAR, "head", ".", "project/External/SAR"),
]
SUPPLEMENTS = [
    ("Game/docs/TERRALAB-PACKAGE-STATUS.md", "project/Documentation/TERRALAB-PACKAGE-STATUS.md"),
    ("Game/docs/TERRALAB-INTEGRATION-QUEUE.md", "project/Documentation/TERRALAB-INTEGRATION-QUEUE.md"),
    ("Game/Config/DefaultGame.ini", "project/Config/DefaultGame.ini"),
    ("Game/docs/R&D/AM-PHYSICS-ATLAS-1", "project/Documentation/R&D/AM-PHYSICS-ATLAS-1"),
]
ALLOWED_EXT = {".cpp", ".h", ".hpp", ".inl", ".cs", ".py", ".md", ".txt", ".csv", ".json",
               ".ini", ".ps1", ".cmd", ".sh", ".yml", ".yaml", ".cmake", ".hlsl", ".usf",
               ".ush", ".toml", ".cfg", ".uproject", ".uplugin", ".sha256", ".html",
               ".gitignore", ".gitattributes", ".editorconfig", ""}
FORBIDDEN = {".exe", ".dll", ".pyd", ".obj", ".lib", ".pdb", ".uasset", ".umap", ".png",
             ".jpg", ".jpeg", ".gif", ".bmp", ".blend", ".fbx", ".wav", ".mp4", ".pyc",
             ".log", ".jsonl", ".ndjson", ".backup", ".glb", ".npy", ".zip", ".7z",
             ".pak", ".ucas", ".utoc", ".so", ".a", ".bak"}
MAX_FILE = 2_000_000
MAX_TOTAL = 100_000_000
SECRET_RX = re.compile(
    r"-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----|\bsk-[A-Za-z0-9_\-]{20,}|"
    r"\bghp_[A-Za-z0-9]{30,}|\bgithub_pat_[A-Za-z0-9_]{30,}|\bAKIA[0-9A-Z]{16}|"
    r"(?i:\b(api[_-]?key|secret[_-]?key|access[_-]?token|password)\b\s*[:=]\s*[\"'][^\"'\s]{12,}[\"'])")


def git(repo, *a):
    p = subprocess.run(["git", "-C", str(repo), *a], capture_output=True,
                       text=True, encoding="utf-8", errors="replace")
    return p.stdout.strip() if p.returncode == 0 else None


EXCLUDE_NAMES = {"DefaultEditorPerProjectUserSettings.ini"}  # contains API keys (Gate I)
EXCLUDE_PATH_SUBSTR = ("Monolith-v0.24.0-UE5.8", "DccMcpUnreal")  # third-party vendor plugins


def file_ok(name, size):
    p = Path(name)
    norm = name.replace("\\", "/")
    if p.name in EXCLUDE_NAMES or any(s in norm for s in EXCLUDE_PATH_SUBSTR):
        return False
    if p.name in {"CMakeLists.txt", "SHA256SUMS", "LICENSE", "Makefile"}:
        return size <= MAX_FILE
    ext = p.suffix.lower()
    if ext == ".json" and "/Data/Reference/" in "/" + norm:
        return size <= 5_000_000
    if ext == ".ndjson":
        return size <= 1_000_000
    if ext == ".log":
        return size <= 1_000_000 and any(s in "/" + norm for s in ("/evidence/", "/raw/", "/results/", "/Evidence/"))
    if ext in FORBIDDEN:
        return False
    if ext == "" and not p.name.startswith("run_"):
        return False
    if ext == ".html":
        return size <= 500_000
    return ext in ALLOWED_EXT and size <= MAX_FILE


def sha(b):
    return hashlib.sha256(b).hexdigest()


def archive_files(repo, ref, src_path):
    p = subprocess.run(["git", "-C", str(repo), "-c", "core.autocrlf=false", "-c", "core.eol=lf",
                        "archive", "--format=tar", ref, "--", src_path],
                       capture_output=True)
    if p.returncode != 0:
        return {}
    out = {}
    with tarfile.open(fileobj=io.BytesIO(p.stdout)) as tf:
        for m in tf.getmembers():
            if not m.isfile():
                continue
            rel = m.name
            if rel.startswith(src_path + "/"):
                rel = rel[len(src_path) + 1:]
            elif rel == src_path:
                rel = Path(src_path).name
            if file_ok(rel, m.size):
                out[rel] = tf.extractfile(m).read()
    return out


def load_provenance():
    prov = {}
    f = ROOT / "manifests/PROVENANCE.csv"
    if f.exists():
        with f.open(encoding="utf-8") as fh:
            for row in csv.DictReader(fh):
                prov[row["mirror_path"]] = row
    return prov


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--commit", action="store_true")
    ap.add_argument("--refresh-research", action="store_true")
    a = ap.parse_args()

    alpha = git(GAME, "rev-parse", ALPHA_BRANCH)
    heads = {GAME: alpha, SPF: git(SPF, "rev-parse", "HEAD"), SAR: git(SAR, "rev-parse", "HEAD")}
    prov = load_provenance()
    changed, added, removed, blocked, secrets = [], [], [], [], []
    planned = {}   # mirror_rel -> bytes

    for repo, kind, src, mirror_dir in ALLOWLIST:
        ref = heads[repo]
        for rel, data in archive_files(repo, ref, src).items():
            mrel = f"{mirror_dir}/{rel}"
            if SECRET_RX.search(data.decode("utf-8", errors="replace")):
                secrets.append(mrel)
                blocked.append((mrel, "secret_candidate"))
                continue
            planned[mrel] = data
            old = prov.get(mrel)
            if old is None:
                added.append(mrel)
            elif old["sha256"] != sha(data):
                changed.append(mrel)

    # supplements from working tree (marked)
    for src_rel, target in SUPPLEMENTS:
        s = R3A_WT / src_rel
        paths = [s] if s.is_file() else sorted(s.rglob("*")) if s.is_dir() else []
        for f in paths:
            if not f.is_file():
                continue
            rel = f.name if s.is_file() else f.relative_to(s).as_posix()
            mrel = f"{target}/{rel}" if s.is_dir() else target
            size = f.stat().st_size
            if not file_ok(rel, size):
                continue
            data = f.read_bytes()
            if SECRET_RX.search(data.decode("utf-8", errors="replace")):
                secrets.append(mrel)
                blocked.append((mrel, "secret_candidate"))
                continue
            planned[mrel] = data
            old = prov.get(mrel)
            if old is None:
                added.append(mrel)
            elif old["sha256"] != sha(data):
                changed.append(mrel)

    # removals: provenance entries under synced dirs no longer present
    synced_dirs = tuple(m for _, _, _, m in ALLOWLIST) + tuple(t for _, t in SUPPLEMENTS)
    for mrel in prov:
        if mrel.startswith(synced_dirs) and mrel not in planned and not mrel.startswith("research/"):
            removed.append(mrel)

    total = sum(len(d) for d in planned.values())
    research_bytes = sum(p.stat().st_size for p in (ROOT / "research").rglob("*") if p.is_file())
    over_budget = total + research_bytes > MAX_TOTAL

    report = {
        "generated_utc": NOW, "mode": "APPLY" if a.apply else "DRY-RUN",
        "alpha_sha": alpha, "spf_head": heads[SPF], "sar_head": heads[SAR],
        "changed": sorted(changed), "added": sorted(added), "removed": sorted(removed),
        "blocked": blocked, "secret_candidates": secrets,
        "planned_files": len(planned), "planned_bytes": total,
        "research_bytes": research_bytes, "over_budget": over_budget,
        "refresh_research": a.refresh_research,
        "push": "NEVER automatic; owner confirmation required",
    }
    outdir = ROOT / "tools/packaging/results"
    outdir.mkdir(parents=True, exist_ok=True)
    (outdir / "sync-report.json").write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"mode={report['mode']} alpha={alpha[:12]}")
    print(f"changed={len(changed)} added={len(added)} removed={len(removed)} blocked={len(blocked)}")
    print(f"planned={len(planned)} files {total/1e6:.2f} MB; research={research_bytes/1e6:.2f} MB; over_budget={over_budget}")
    for c in sorted(changed)[:30]:
        print("  M", c)
    for c in sorted(added)[:30]:
        print("  A", c)
    for c in sorted(removed)[:30]:
        print("  D", c)
    if secrets:
        print("SECRET CANDIDATES (masked, review required):", secrets[:10])

    if not a.apply:
        print("dry-run: nothing written. Use --apply to update the mirror.")
        return 0
    if over_budget:
        print("BUDGET EXCEEDED: split into per-subsystem packages; aborting apply.")
        return 1
    if secrets:
        print("SECRET CANDIDATES BLOCK APPLY: review tools/validation/results/secret-scan.json")
        return 1

    # apply
    new_prov = []
    for mrel, data in planned.items():
        dest = ROOT / mrel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
    for mrel in removed:
        p = ROOT / mrel
        if p.exists():
            p.unlink()
    # rebuild provenance for synced files (keep research rows)
    keep = [r for r in prov.values() if r["mirror_path"].startswith("research/")]
    for repo, kind, src, mirror_dir in ALLOWLIST:
        ref = heads[repo]
        for rel, data in archive_files(repo, ref, src).items():
            mrel = f"{mirror_dir}/{rel}"
            if mrel in planned:
                keep.append({"mirror_path": mrel, "source_repo": repo.name, "source_ref": ref,
                             "source_path": f"{src}/{rel}" if src != "." else rel,
                             "sha256": sha(data), "bytes": len(data)})
    for src_rel, target in SUPPLEMENTS:
        s = R3A_WT / src_rel
        paths = [s] if s.is_file() else sorted(s.rglob("*")) if s.is_dir() else []
        for f in paths:
            if not f.is_file():
                continue
            rel = f.name if s.is_file() else f.relative_to(s).as_posix()
            mrel = f"{target}/{rel}" if s.is_dir() else target
            if mrel in planned:
                keep.append({"mirror_path": mrel, "source_repo": "Game-R3A",
                             "source_ref": f"WORKING_TREE_UNCOMMITTED@{NOW[:10]}",
                             "source_path": src_rel if s.is_file() else f"{src_rel}/{rel}",
                             "sha256": sha(planned[mrel]), "bytes": len(planned[mrel])})
    with (ROOT / "manifests/PROVENANCE.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["mirror_path", "source_repo", "source_ref", "source_path", "sha256", "bytes"])
        w.writeheader()
        seen = set()
        for r in keep:
            if r["mirror_path"] in seen:
                continue
            seen.add(r["mirror_path"])
            w.writerow(r)
    # update baseline
    bl_path = ROOT / "manifests/SOURCE-BASELINE.json"
    bl = json.loads(bl_path.read_text(encoding="utf-8"))
    bl["generated_utc"] = NOW
    bl["game_repo"]["alpha_sha"] = alpha
    bl["game_repo"]["alpha_date"] = git(GAME, "log", "-1", "--format=%ad", "--date=iso", alpha)
    bl["game_repo"]["master_sha"] = git(GAME, "rev-parse", "master")
    bl["spf_repo"]["head"] = heads[SPF]
    bl["sar_repo"]["head"] = heads[SAR]
    bl["last_sync"] = {"utc": NOW, "changed": len(changed), "added": len(added), "removed": len(removed)}
    bl_path.write_text(json.dumps(bl, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"applied: {len(planned)} files written, {len(removed)} removed; baseline updated.")
    if a.commit:
        subprocess.run(["git", "-C", str(ROOT), "add", "-A"], check=True)
        msg = f"sync: alpha {alpha[:12]} (+{len(added)} ~{len(changed)} -{len(removed)})"
        subprocess.run(["git", "-C", str(ROOT), "commit", "-m", msg], check=True)
        print("local commit created. NO push performed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
