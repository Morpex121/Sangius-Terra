#!/usr/bin/env python3
"""Copy a reproducible committed snapshot from the READ-ONLY Sangius Terra repo.

This script only reads the original git repository (git ls-tree / cat-file).
It never runs checkout/reset/clean/snapshot or writes to the source tree.
"""
from __future__ import annotations

import hashlib
import json
import pathlib
import subprocess
import sys
from datetime import datetime, timezone

SRC = pathlib.Path(r"C:/Users/Hasee/Desktop/projekt/Game")
DST = pathlib.Path(r"C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework")
COMMIT = "de595b56cc575e41d6549271fbfd3178204b9417"
AUDIT = pathlib.Path(r"C:/Users/Hasee/Desktop/projekt/TERRALAB-AUDIT-20261215")

IMAGE_SUFFIXES = {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".tga", ".exr", ".webp"}


def git_bytes(*args: str) -> bytes:
    return subprocess.check_output(["git", "-C", str(SRC), *args])


def ls_tree() -> list[tuple[str, str, str, int, str]]:
    raw = git_bytes("ls-tree", "-r", "-z", "-l", COMMIT)
    entries = []
    for item in raw.split(b"\0"):
        if not item:
            continue
        meta, path = item.split(b"\t", 1)
        mode, typ, sha, size = meta.decode("utf-8").split()
        entries.append((mode, typ, sha, int(size) if size.isdigit() else 0, path.decode("utf-8")))
    return entries


def should_copy(path: str) -> tuple[bool, str]:
    p = path
    if p.startswith("Game/Source/"):
        return True, "original source + tests + gates"
    if p.startswith("Game/docs/"):
        if pathlib.Path(p).suffix.lower() in IMAGE_SUFFIXES:
            return False, "doc screenshot (bulk image, not physics data)"
        return True, "original contracts, reports, csv data"
    if p.startswith("Game/Config/"):
        return True, "original UE config reference"
    if p.startswith("tools/ue/"):
        return True, "original build/test tooling reference"
    if p.startswith("Game/Plugins/Monolith-v0.24.0-UE5.8/"):
        rest = p[len("Game/Plugins/Monolith-v0.24.0-UE5.8/"):]
        first = rest.split("/", 1)[0]
        if "/" not in rest or first in {"Docs", "MCP", "Skills", "Scripts", "Config"}:
            if pathlib.Path(p).suffix.lower() in IMAGE_SUFFIXES:
                return False, "plugin screenshot"
            return True, "Monolith interface/docs reference (no binaries/intermediate)"
        return False, "Monolith binaries/source bulk excluded from reference"
    if p in {
        "AGENTS.md",
        "Game.uproject",
        "Game/Game.uproject",
    }:
        return True, "original root/project metadata reference"
    if p.startswith("Game/Game/docs/"):
        return False, "duplicate screenshot tree under Game/Game/docs"
    return False, "not physics/reference scope"


def extract_selected(entries) -> tuple[list[dict], dict[str, str]]:
    selected = []
    for mode, typ, sha, size, path in entries:
        if typ != "blob":
            continue
        ok, reason = should_copy(path)
        if ok:
            selected.append((mode, sha, size, path, reason))
    # Batch read blobs to avoid one process per file.
    proc = subprocess.Popen(
        ["git", "-C", str(SRC), "cat-file", "--batch"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
    )
    assert proc.stdin and proc.stdout
    contents: dict[str, bytes] = {}
    try:
        for mode, sha, size, path, reason in selected:
            proc.stdin.write((sha + "\n").encode("ascii"))
            proc.stdin.flush()
            header = proc.stdout.readline().decode("ascii").strip()
            parts = header.split()
            if len(parts) < 3 or parts[1] != "blob":
                raise RuntimeError(f"unexpected cat-file header for {path}: {header}")
            blob_size = int(parts[2])
            data = proc.stdout.read(blob_size)
            proc.stdout.read(1)  # trailing newline
            if len(data) != blob_size:
                raise RuntimeError(f"short blob read for {path}")
            contents[path] = data
    finally:
        proc.stdin.close()
        proc.terminate()
        proc.wait(timeout=10)

    records = []
    total_bytes = 0
    for mode, sha, size, path, reason in selected:
        data = contents[path]
        target = DST / "Reference" / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        digest = hashlib.sha256(data).hexdigest()
        total_bytes += len(data)
        records.append(
            {
                "source_path": path,
                "target_path": f"Reference/{path}",
                "source_git_blob_sha1": sha,
                "size_bytes": len(data),
                "sha256": digest,
                "selection_reason": reason,
            }
        )
    return records, contents


def sha256_file(p: pathlib.Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def copy_external_tree(src: pathlib.Path, dest_root: pathlib.Path, only=None) -> list[dict]:
    records = []
    if not src.exists():
        return records
    for f in sorted(src.rglob("*")):
        if not f.is_file():
            continue
        if only is not None and not only(f):
            continue
        rel = f.relative_to(src)
        target = dest_root / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        data = f.read_bytes()
        target.write_bytes(data)
        records.append(
            {
                "source_path": str(f).replace("\\", "/"),
                "target_path": str(target.relative_to(DST)).replace("\\", "/"),
                "source_kind": "external_research_file",
                "sha256": hashlib.sha256(data).hexdigest(),
                "size_bytes": len(data),
                "selection_reason": "historical/research artifact copied unchanged",
            }
        )
    return records


def main() -> int:
    head = git_bytes("rev-parse", "HEAD").decode().strip()
    status = git_bytes("status", "--porcelain=v1").decode("utf-8", "replace")
    tree = git_bytes("rev-parse", COMMIT + "^{tree}").decode().strip()
    entries = ls_tree()
    ref_records, contents = extract_selected(entries)

    # Canonical material catalog (exact bytes, no transformation).
    material_bytes = contents["Game/docs/data/materials.csv"]
    mat_target = DST / "Data" / "Materials" / "materials.csv"
    mat_target.parent.mkdir(parents=True, exist_ok=True)
    mat_target.write_bytes(material_bytes)

    # Historical research artifacts available in known project directories.
    ext_records: list[dict] = []
    if AUDIT.exists():
        ext_records += copy_external_tree(
            AUDIT, DST / "HistoricalResearch" / "TERRALAB-AUDIT-20261215"
        )
    qwen_skills = SRC / ".qwen" / "skills"
    qwen_names = {
        "ue-async-physics-58.md",
        "ue-gc-authoring-58.md",
        "ue-gc-break-58.md",
        "ue-gc-hierarchy-58.md",
        "ue-test-fixture-idioms.md",
    }
    ext_records += copy_external_tree(
        qwen_skills,
        DST / "HistoricalResearch" / "QwenSkills",
        only=lambda f: f.name in qwen_names,
    )
    orch_reports = [
        "C1-RESTORE-REPORT.md",
        "R0-REPORT.md",
        "R2-REPORT.md",
        "S1-REPORT.md",
        "S4-REPORT.md",
        "S5-REPORT.md",
    ]
    for name in orch_reports:
        f = SRC / ".orch" / name
        if f.exists():
            target = DST / "HistoricalResearch" / "OrchestratorReports" / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(f.read_bytes())
            ext_records.append(
                {
                    "source_path": str(f).replace("\\", "/"),
                    "target_path": str(target.relative_to(DST)).replace("\\", "/"),
                    "source_kind": "untracked_worktree_report",
                    "sha256": sha256_file(target),
                    "size_bytes": target.stat().st_size,
                    "selection_reason": "historical orchestrator/report snapshot",
                }
            )
    docs_orch = SRC / "docs" / "orch_report"
    if docs_orch.exists():
        ext_records += copy_external_tree(
            docs_orch, DST / "HistoricalResearch" / "OrchestratorReports" / "docs-orch_report"
        )

    baseline = {
        "observed_at_utc": datetime.now(timezone.utc).isoformat(),
        "source_repo": str(SRC).replace("\\", "/"),
        "source_head_at_copy": head,
        "requested_snapshot_commit": COMMIT,
        "commit_tree": tree,
        "source_head_equals_snapshot": head == COMMIT,
        "source_status_porcelain_sha256": hashlib.sha256(status.encode("utf-8")).hexdigest(),
        "source_status_porcelain_line_count": len(status.splitlines()),
        "source_status_porcelain": status,
        "policy": "READ-ONLY: only git ls-tree/cat-file/rev-parse/status were executed on source",
        "hardlinks_or_symlinks_created": False,
    }
    (DST / "Evidence").mkdir(parents=True, exist_ok=True)
    (DST / "Evidence" / "isolation-baseline.json").write_text(
        json.dumps(baseline, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )

    ref_total = sum(r["size_bytes"] for r in ref_records)
    copy_report = {
        "source_repo": str(SRC).replace("\\", "/"),
        "source_commit": COMMIT,
        "copied_committed_files": len(ref_records),
        "copied_committed_bytes": ref_total,
        "material_catalog": {
            "source_path": "Game/docs/data/materials.csv",
            "target_path": "Data/Materials/materials.csv",
            "sha256": hashlib.sha256(material_bytes).hexdigest(),
            "bytes": len(material_bytes),
        },
        "external_research_files": len(ext_records),
        "excluded_policy": [
            "Game/Content/** (UE assets, ~487 MB): not source code/physics data",
            "Game/docs/screenshots/** and Game/Game/docs/screenshots/** (images)",
            "Game/Plugins/DccMcpUnreal/** and plugin binaries/intermediate",
            "Game/Saved/**, Game/Intermediate/**, DerivedDataCache/**",
            "credentials/secrets: none copied; no config/token files searched or copied",
        ],
        "reference_files": ref_records,
        "external_files": ext_records,
    }
    (DST / "Evidence" / "reference-copy.json").write_text(
        json.dumps(copy_report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    print(
        json.dumps(
            {
                "commit": COMMIT,
                "head": head,
                "reference_files": len(ref_records),
                "reference_bytes": ref_total,
                "external_files": len(ext_records),
                "materials_sha256": hashlib.sha256(material_bytes).hexdigest(),
            },
            indent=2,
        )
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
