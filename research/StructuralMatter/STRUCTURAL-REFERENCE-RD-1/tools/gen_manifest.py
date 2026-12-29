"""Generate manifest.json using explicitly canonical LF bytes (text) / raw bytes (binary)."""
from __future__ import annotations

import argparse
import hashlib
import json
import platform
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "manifest.json"
EXCLUDE_NAMES = {"manifest.json"}
EXCLUDE_DIRS = {"__pycache__"}


def canonical_bytes(path: Path):
    raw = path.read_bytes()
    if b"\x00" in raw:
        return raw, "binary_raw", False
    try:
        raw.decode("utf-8")
    except UnicodeDecodeError:
        return raw, "binary_raw", False
    text = raw.decode("utf-8")
    lf = text.replace("\r\n", "\n").replace("\r", "\n").encode("utf-8")
    return lf, "text_canonical_lf", True


def iter_files():
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT)
        if any(part in EXCLUDE_DIRS for part in rel.parts):
            continue
        if rel.as_posix() in EXCLUDE_NAMES:
            continue
        if p.suffix in {".pyc", ".pyo"}:
            continue
        yield p, rel.as_posix()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--content-sha", default=None)
    args = ap.parse_args()
    entries = []
    for p, rel in iter_files():
        raw = p.read_bytes()
        canon, kind, is_text = canonical_bytes(p)
        e = {
            "path": rel,
            "kind": kind,
            "bytes_raw": len(raw),
            "sha256_raw": hashlib.sha256(raw).hexdigest(),
            "bytes_canonical": len(canon),
            "sha256_canonical": hashlib.sha256(canon).hexdigest(),
        }
        entries.append(e)
    meta = {}
    meta_path = ROOT / "results" / "run_meta.json"
    if meta_path.exists():
        meta = json.loads(meta_path.read_text(encoding="utf-8"))
    results = {}
    for p in sorted((ROOT / "results" / "raw").glob("*.json")):
        try:
            d = json.loads(p.read_text(encoding="utf-8"))
            results[p.name] = d.get("status", "INFO")
        except Exception:
            results[p.name] = "UNREADABLE"
    manifest = {
        "package": "STRUCTURAL-REFERENCE-RD-1",
        "manifest_policy": "canonical UTF-8 LF bytes for text (CRLF/CR -> LF); raw bytes for binary (contains NUL or non-UTF8); manifest.json itself excluded; manifest is committed separately from content commit",
        "base_sha": "edf378e7f6949f5e3a51b5ea863ffaf34461367d",
        "branch": "terralab/structural-reference-rd-1",
        "spec_freeze_commits": {
            "V1": "3adc308a158e4ea2dce22be4123a2154ce614af8",
            "V2_changelog": subprocess.check_output(["git", "-C", str(ROOT), "rev-parse", "ceb71d2e"], text=True).strip(),
        },
        "content_sha": args.content_sha,
        "environment": {
            "python": platform.python_version(),
            "numpy": meta.get("numpy"),
            "scipy": meta.get("scipy"),
            "platform": platform.platform(),
            "processor": platform.processor(),
            "cpu_only": True,
            "ue_gpu_rhi": "NOT_RUN",
        },
        "commands": [
            "python tools/run_experiments.py",
            "python tests/test_oracles.py",
            "python tests/run_mutations.py",
            "python tools/make_acceptance.py",
            "python tools/gen_manifest.py --content-sha <content_commit_sha>",
            "python tools/verify_manifest.py",
        ],
        "results_status": results,
        "artifact_count": len(entries),
        "artifacts": entries,
    }
    MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=True) + "\n", encoding="utf-8", newline="\n")
    print("manifest entries:", len(entries), "content_sha:", args.content_sha)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
