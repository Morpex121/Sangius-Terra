#!/usr/bin/env python3
"""CLOUD-LAB-SYNC-1 Gate D/E: build the lightweight engineering mirror.

Read-only against owner repos (git archive / file reads). Writes only into the
staging directory. Run with --dry-run to measure planned sizes first.

Usage:
  python build_mirror.py --dry-run
  python build_mirror.py --build
"""
import argparse
import csv
import hashlib
import io
import json
import re
import shutil
import subprocess
import sys
import tarfile
from datetime import datetime, timezone
from pathlib import Path

PROJEKT = Path(r"C:\Users\Hasee\Desktop\projekt")
GAME_REPO = PROJEKT / "Game"
R3A_WT = PROJEKT / "Game-R3A"
SPF_REPO = PROJEKT / "SangiusPhysicsFramework"
SAR_REPO = PROJEKT / "SangiusAdaptiveRuntime"
STAGING = PROJEKT / "CLOUD-LAB-MIRROR"
RESULTS = PROJEKT / "CLOUD-LAB-SYNC-1" / "results"
R3A_BRANCH = "codex/r3-alpha1-integration"

ALLOWED_EXT = {
    ".cpp", ".h", ".hpp", ".inl", ".cs", ".py", ".md", ".txt", ".csv", ".json",
    ".ini", ".ps1", ".cmd", ".sh", ".yml", ".yaml", ".cmake", ".hlsl", ".usf",
    ".ush", ".gitignore", ".gitattributes", ".editorconfig", ".toml", ".cfg",
    ".uproject", ".uplugin", ".sha256",
}
ALLOWED_NAMES = {"CMakeLists.txt", "SHA256SUMS", "LICENSE", "Makefile", ".gitignore", ".gitattributes"}
FORBIDDEN_EXT = {
    ".exe", ".dll", ".pyd", ".obj", ".lib", ".pdb", ".exp", ".uasset", ".umap",
    ".png", ".jpg", ".jpeg", ".gif", ".bmp", ".ico", ".blend", ".fbx", ".wav",
    ".mp4", ".pyc", ".log", ".jsonl", ".backup", ".rsp", ".sarif", ".res",
    ".zip", ".7z", ".tar", ".gz", ".bin", ".dat", ".db", ".sqlite", ".so",
    ".a", ".o", ".class", ".jar", ".nupkg", ".pak", ".ucas", ".utoc", ".pdb",
}
MAX_FILE = 2_000_000          # 2 MB per file
MAX_HTML = 500_000            # html only if small
MAX_PACKAGE = 20_000_000      # 20 MB per research package
MAX_SOURCE_DELTA_BRANCH = 5_000_000
MAX_SOURCE_DELTA_TOTAL = 30_000_000

CATEGORIES = {
    "StructuralMatter": [
        "STRUCTURAL-MATTER-RD-1", "STRUCTURAL-MATTER-RD-2", "STRUCTURAL-MATTER-RD-3",
        "STRUCTURAL-MATTER-NATIVE-1", "STRUCTURAL-REFERENCE-RD-1", "SMS-RD1-RD2-REMEDIATION-1"],
    "MatterInteraction": [
        "MATTER-INTERACTION-RD-1", "MATTER-INTERACTION-NATIVE-1",
        "MATTER-SEPARATION-AND-BIOMECHANICS-RD-1", "ELECTROMAGNETIC-MATTER-INTERACTION-RD-1",
        "SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1", "TERRALAB-FIELD-MATTER-COUPLING-RD-2",
        "TERRALAB-RUNE-EMERGENCE-RD-1", "TERRALAB-GAMEPLAY-REFERENCES-RD-3",
        "SPF-AM-UNIFIED-MATTER-CORE-1"],
    "WorldSimulation": [
        "WORLD-SIMULATION-RD-1", "WORLD-SIMULATION-NATIVE-1",
        "WGS-GENESIS-FOUNDATION-1", "WGS-INTEGRATION-READINESS-1", "WGS-INTEGRATION-READY-1",
        "WGS-MATERIALIZATION-CONTRACT-1", "WGS-NATIVE-MATERIALIZATION-SANDBOX-1",
        "WGS-NATIVE-VERIFICATION-1", "WGS-REFERENCE-REMEDIATION-1", "WGS-TERRALAB-READONLY-ADAPTER-1",
        "CHARACTER-PHYSICS-RD-1", "CHARACTER-PHYSICS-NATIVE-1",
        "PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1",
        "CROSS-SYSTEM-COUPLING-NATIVE-1", "CROSS-SYSTEM-COUPLING-NATIVE-2", "CROSS-SYSTEM-COUPLING-NATIVE-3"],
    "SparseFields": ["SPARSE-FIELD-FINAL-RD-1"],
    "AdaptiveTime": ["ADAPTIVE-TIME-CROSS-SYSTEM-RD-1"],
    "Optimization": [
        "SIMULATION-OPTIMIZATION-RD-2", "AM-ARITHMETIC-THROUGHPUT-RD-1",
        "AM-D3D12-PHYSICS-COMPUTE-RD-1", "AM-VECTORIZED-PHYSICS-KERNELS-RD-2",
        "AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1", "AM-NUMERICAL-CORE-NATIVE-1"],
    "Water": [
        "SPH-ADAPTIVE-WORLD-WATER-RD-1", "SPH-HYDRODYNAMIC-CORRECTION-RD-2",
        "WATER-SYSTEM-COMPREHENSIVE-RD-1", "WATER-SYSTEM-COMPREHENSIVE-RD-2",
        "WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3",
        "AM-SPH-PHYSICAL-CANDIDATE-1", "AM-SPH-FINAL-INTEGRATION-FREEZE-1"],
    "Other": [
        "MASTER-INDEPENDENT-AUDIT-1", "MASTER-REMEDIATION-1", "MASTER-REMEDIATION-2",
        "TERRALAB-BLENDER-RD-2", "TERRALAB-VISUAL-MATERIAL-TRIAL-1",
        "TERRALAB-VISUAL-QUALITY-RD-3", "TERRALAB-VISUAL-TREE-1B"],
}
PKG_TO_CAT = {p: c for c, ps in CATEGORIES.items() for p in ps}

# Working-tree supplements (uncommitted as of 2026-12-29, DeepSeek integration).
SUPPLEMENT_FILES = [
    ("Game/docs/TERRALAB-PACKAGE-STATUS.md", "project/Documentation/TERRALAB-PACKAGE-STATUS.md"),
    ("Game/docs/TERRALAB-INTEGRATION-QUEUE.md", "project/Documentation/TERRALAB-INTEGRATION-QUEUE.md"),
    ("Game/Config/DefaultGame.ini", "project/Config/DefaultGame.ini"),
]
SUPPLEMENT_DIRS = [("Game/docs/R&D/AM-PHYSICS-ATLAS-1", "project/Documentation/R&D/AM-PHYSICS-ATLAS-1")]


def git(repo, *args, check=True):
    p = subprocess.run(["git", "-C", str(repo), *args], capture_output=True,
                       text=True, encoding="utf-8", errors="replace")
    if check and p.returncode != 0:
        raise RuntimeError(f"git -C {repo} {' '.join(args[:3])}: {p.stderr.strip()[:200]}")
    return p.returncode, p.stdout


EXCLUDE_NAMES = {"DefaultEditorPerProjectUserSettings.ini"}  # contains API keys (Gate I)
EXCLUDE_PATH_SUBSTR = ("Monolith-v0.24.0-UE5.8", "DccMcpUnreal")  # third-party vendor plugins


def file_ok(name, size):
    p = Path(name)
    norm = name.replace("\\", "/")
    if p.name in EXCLUDE_NAMES or any(s in norm for s in EXCLUDE_PATH_SUBSTR):
        return False
    if p.name in ALLOWED_NAMES:
        return size <= MAX_FILE
    ext = p.suffix.lower()
    if ext == "" and p.name.startswith("run_"):
        return size <= MAX_FILE
    # reference test corpora needed by SPF CPU tests
    if ext == ".json" and "/Data/Reference/" in "/" + norm:
        return size <= 5_000_000
    # machine evidence needed by package self-tests (sha256 verification)
    if ext == ".ndjson":
        return size <= 1_000_000
    if ext == ".log":
        return size <= 1_000_000 and any(s in "/" + norm for s in ("/evidence/", "/raw/", "/results/", "/Evidence/"))
    if ext in FORBIDDEN_EXT:
        return False
    if ext == ".html":
        return size <= MAX_HTML
    if ext not in ALLOWED_EXT:
        return False
    return size <= MAX_FILE


class Builder:
    def __init__(self, dry):
        self.dry = dry
        self.provenance = []   # mirror_rel, repo, ref, orig_path, sha256, bytes
        self.skipped = []      # orig_path, reason, bytes
        self.totals = {}
        self.r3a = git(GAME_REPO, "rev-parse", R3A_BRANCH)[1].strip()
        self.master = git(GAME_REPO, "rev-parse", "master")[1].strip()
        self.spf_head = git(SPF_REPO, "rev-parse", "HEAD")[1].strip()
        self.sar_head = git(SAR_REPO, "rev-parse", "HEAD")[1].strip()
        inv = json.loads((RESULTS / "inventory.json").read_text(encoding="utf-8"))
        best = {}
        for p in inv["packages"]:
            n = p["package"]
            if n == "R&D":
                continue
            c = best.get(n)
            if c is None or (p["in_r3a"], p["date"]) > (c["in_r3a"], c["date"]):
                best[n] = p
        self.best = best

    def note(self, target, nbytes, nfiles):
        t = self.totals.setdefault(target, {"bytes": 0, "files": 0})
        t["bytes"] += nbytes
        t["files"] += nfiles

    def archive_extract(self, repo, ref, src_path, mirror_dir, ref_label=None, cap=None,
                        only_files=None, strip_prefix=None):
        """Extract text files from git archive of ref:src_path into STAGING/mirror_dir.

        only_files: optional set of repo-relative paths to keep (source deltas).
        strip_prefix: prefix to strip from member names (default src_path).
        """
        p = subprocess.run(["git", "-C", str(repo), "-c", "core.autocrlf=false", "-c", "core.eol=lf",
                            "archive", "--format=tar", ref, "--", src_path],
                           capture_output=True)
        if p.returncode != 0:
            self.skipped.append((f"{repo.name}:{ref}:{src_path}", "archive_failed", 0))
            return 0, 0
        prefix = strip_prefix if strip_prefix is not None else src_path
        total, count = 0, 0
        with tarfile.open(fileobj=io.BytesIO(p.stdout)) as tf:
            for m in tf.getmembers():
                if not m.isfile():
                    continue
                if only_files is not None and m.name not in only_files:
                    continue
                rel = m.name
                if prefix and rel.startswith(prefix + "/"):
                    rel = rel[len(prefix) + 1:]
                elif prefix and rel == prefix:
                    rel = Path(prefix).name
                if not file_ok(rel, m.size):
                    self.skipped.append((f"{repo.name}:{ref}:{m.name}", "filtered", m.size))
                    continue
                if cap is not None and total + m.size > cap:
                    self.skipped.append((f"{repo.name}:{ref}:{m.name}", "package_cap", m.size))
                    continue
                data = tf.extractfile(m).read()
                digest = hashlib.sha256(data).hexdigest()
                if not self.dry:
                    dest = STAGING / mirror_dir / rel
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    dest.write_bytes(data)
                self.provenance.append([f"{mirror_dir}/{rel}", repo.name,
                                        ref_label or ref, m.name, digest, m.size])
                total += m.size
                count += 1
        self.note(mirror_dir.split("/")[0] + "/" + (mirror_dir.split("/")[1] if "/" in mirror_dir else ""), total, count)
        return total, count

    def copy_worktree(self, src_abs, mirror_dir, ref_label):
        total, count = 0, 0
        files = [src_abs] if src_abs.is_file() else sorted(src_abs.rglob("*"))
        for f in files:
            if not f.is_file():
                continue
            rel = f.name if src_abs.is_file() else str(f.relative_to(src_abs)).replace("\\", "/")
            size = f.stat().st_size
            if not file_ok(rel, size):
                self.skipped.append((str(f), "filtered", size))
                continue
            data = f.read_bytes()
            if not self.dry:
                dest = STAGING / mirror_dir / rel
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(data)
            self.provenance.append([f"{mirror_dir}/{rel}", "Game-R3A", ref_label,
                                    str(f.relative_to(R3A_WT)).replace("\\", "/"),
                                    hashlib.sha256(data).hexdigest(), size])
            total += size
            count += 1
        return total, count

    def run(self, overwrite=False):
        if not self.dry and STAGING.exists() and not overwrite:
            raise SystemExit(f"staging exists: {STAGING} (use --overwrite or remove manually)")
        if not self.dry:
            STAGING.mkdir(parents=True, exist_ok=True)

        # 1. project/Source, Config, Contracts, Documentation from R3A committed HEAD
        self.archive_extract(GAME_REPO, self.r3a, "Game/Source", "project/Source")
        self.archive_extract(GAME_REPO, self.r3a, "Game/Config", "project/Config")
        self.archive_extract(GAME_REPO, self.r3a, "Game/Game.uproject", "project/Config")
        self.archive_extract(GAME_REPO, self.r3a, "Game/docs/specs", "project/Contracts/specs")
        self.archive_extract(GAME_REPO, self.r3a, "Game/Source/Game/R3Contracts", "project/Contracts/R3Contracts")
        self.archive_extract(GAME_REPO, self.r3a, "Game/docs", "project/Documentation")
        # root AGENTS + build discipline
        self.archive_extract(GAME_REPO, self.r3a, "AGENTS.md", "project/BuildMetadata")
        self.archive_extract(GAME_REPO, self.r3a, ".gitattributes", "project/BuildMetadata")
        self.archive_extract(GAME_REPO, self.r3a, ".gitignore", "project/BuildMetadata")
        # UE build/automation scripts (reference, UE_REQUIRED)
        self.archive_extract(GAME_REPO, self.r3a, "tools", "tools/ue-reference")

        # 2. working-tree supplements (current integration docs, uncommitted)
        label = "WORKING_TREE_UNCOMMITTED@2026-12-29"
        for rel, target in SUPPLEMENT_FILES:
            src = R3A_WT / rel
            if src.exists():
                t, c = self.copy_worktree(src, str(Path(target).parent), label)
                self.note("supplements", t, c)
        for rel, target in SUPPLEMENT_DIRS:
            src = R3A_WT / rel
            if src.exists():
                t, c = self.copy_worktree(src, target, label)
                self.note("supplements", t, c)

        # 3. external frameworks SPF / SAR (committed HEADs, clean trees)
        self.archive_extract(SPF_REPO, self.spf_head, ".", "project/External/SPF")
        self.archive_extract(SAR_REPO, self.sar_head, ".", "project/External/SAR")

        # 4. research packages (non-R3A), text-only, 20 MB cap each
        research_pkgs = []
        for name, p in sorted(self.best.items()):
            if p["in_r3a"]:
                continue
            cat = PKG_TO_CAT.get(name, "Other")
            sha = p["sha"]
            # locate package path: R&D subdir first, then docs root
            pkg_path = None
            for cand in (f"Game/docs/R&D/{name}", f"Game/docs/{name}"):
                rc, _ = git(GAME_REPO, "ls-tree", "-d", sha, "--", cand, check=False)
                out = git(GAME_REPO, "ls-tree", "-d", "--name-only", sha, "--", cand)[1]
                if out.strip():
                    pkg_path = cand
                    break
            if not pkg_path:
                self.skipped.append((name, "package_path_not_found", 0))
                continue
            t, c = self.archive_extract(GAME_REPO, sha, pkg_path,
                                        f"research/{cat}/{name}",
                                        ref_label=f"{p['branch']}@{sha[:12]}", cap=MAX_PACKAGE)
            research_pkgs.append({"package": name, "category": cat, "branch": p["branch"],
                                  "sha": sha, "date": p["date"], "source_path": pkg_path,
                                  "files": c, "bytes": t})
            print(f"[research] {cat}/{name} <- {p['branch']} {t/1e6:.2f} MB {c} files", flush=True)

        # 5. research-only C++ source deltas per branch (vs merge-base with R3A)
        branches = sorted({p["branch"] for p in research_pkgs})
        delta_total = 0
        delta_report = []
        for br in branches:
            if delta_total >= MAX_SOURCE_DELTA_TOTAL:
                break
            sha = git(GAME_REPO, "rev-parse", br)[1].strip()
            base = git(GAME_REPO, "merge-base", sha, self.r3a)[1].strip()
            _, names = git(GAME_REPO, "diff", "--name-only", base, sha, "--", "Game/Source")
            files = [n for n in names.splitlines() if n.strip()]
            if not files:
                continue
            slug = br.replace("/", "__")
            t, c = self.archive_extract(GAME_REPO, sha, "Game/Source",
                                        f"research/_source/{slug}",
                                        ref_label=f"{br}@{sha[:12]}",
                                        cap=MAX_SOURCE_DELTA_BRANCH,
                                        only_files=set(files), strip_prefix="Game/Source")
            delta_total += t
            delta_report.append({"branch": br, "sha": sha, "base": base,
                                 "delta_files": files, "extracted_bytes": t})
            print(f"[source-delta] {br}: {len(files)} changed files, {t/1e6:.2f} MB extracted", flush=True)
        self.delta_report = delta_report
        self.research_pkgs = research_pkgs

        # 6. standalone C++ harnesses from tools/central
        self.archive_extract(GAME_REPO, self.r3a, "tools/central", "tests/standalone/central-harness")

        # reports
        mode = "DRY-RUN" if self.dry else "BUILD"
        print(f"\n== {mode} totals ==")
        grand = 0
        for k, v in sorted(self.totals.items()):
            print(f"  {k}: {v['files']} files, {v['bytes']/1e6:.2f} MB")
            grand += v["bytes"]
        print(f"  GRAND (pre-manifest): {grand/1e6:.2f} MB")
        print(f"  skipped entries: {len(self.skipped)}")
        if not self.dry:
            (STAGING / "manifests").mkdir(parents=True, exist_ok=True)
            with open(STAGING / "manifests" / "PROVENANCE.csv", "w", newline="", encoding="utf-8") as f:
                w = csv.writer(f)
                w.writerow(["mirror_path", "source_repo", "source_ref", "source_path", "sha256", "bytes"])
                w.writerows(self.provenance)
            (RESULTS / "build-report.json").write_text(json.dumps({
                "mode": mode, "r3a": self.r3a, "master": self.master,
                "spf_head": self.spf_head, "sar_head": self.sar_head,
                "totals": self.totals, "research_pkgs": research_pkgs,
                "source_delta": delta_report,
                "skipped_count": len(self.skipped),
            }, ensure_ascii=False, indent=1), encoding="utf-8")
            (RESULTS / "build-skipped.csv").write_text(
                "path,reason,bytes\n" + "\n".join(f'"{a}",{b},{c}' for a, b, c in self.skipped),
                encoding="utf-8")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--build", action="store_true")
    ap.add_argument("--overwrite", action="store_true")
    a = ap.parse_args()
    if not a.dry_run and not a.build:
        ap.error("choose --dry-run or --build")
    b = Builder(dry=a.dry_run)
    b.run(overwrite=a.overwrite)


if __name__ == "__main__":
    sys.exit(main())
