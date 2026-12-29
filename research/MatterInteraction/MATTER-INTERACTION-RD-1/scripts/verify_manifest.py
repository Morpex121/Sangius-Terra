#!/usr/bin/env python3
"""Verify manifest.json against frozen Git blob bytes (default HEAD; --index for pre-commit)."""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
from pathlib import Path

PKG = Path(__file__).resolve().parents[1]
REPO = Path(subprocess.check_output(["git", "-C", str(PKG), "rev-parse", "--show-toplevel"], text=True).strip())
PKG_REL = PKG.resolve().relative_to(REPO.resolve()).as_posix()


def _git(*args: str) -> bytes:
    return subprocess.check_output(["git", "-C", str(REPO), *args])


def blob_from_index(repo_rel: str) -> tuple[str, bytes]:
    out = _git("ls-files", "-s", "--", repo_rel).decode("utf-8").strip()
    if not out:
        raise KeyError(f"not staged: {repo_rel}")
    oid = out.split(None, 3)[1]
    return oid, _git("cat-file", "blob", f":{repo_rel}")


def blob_from_head(repo_rel: str) -> tuple[str, bytes]:
    out = _git("ls-tree", "HEAD", "--", repo_rel).decode("utf-8").strip()
    if not out:
        raise KeyError(f"not in HEAD: {repo_rel}")
    oid = out.split()[2]
    return oid, _git("cat-file", "blob", f"HEAD:{repo_rel}")


def tree_files(source: str) -> set[str]:
    if source == "index":
        out = _git("ls-files", "--", PKG_REL).decode("utf-8")
    else:
        out = _git("ls-tree", "-r", "--name-only", "HEAD", "--", PKG_REL).decode("utf-8")
    prefix = PKG_REL.rstrip("/") + "/"
    return {p[len(prefix):] for p in out.splitlines() if p.startswith(prefix)}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--index", action="store_true", help="verify staged index blobs instead of HEAD")
    args = ap.parse_args()
    source = "index" if args.index else "head"
    manifest_path = PKG / "manifest.json"
    if not manifest_path.exists():
        print("RESULT=FAIL missing manifest.json")
        return 1
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    entries = data.get("files", [])
    declared = int(data.get("file_count", -1))
    listed = {e["path"] for e in entries}
    required = data.get("required_files", [])
    bad: list[tuple[str, str]] = []
    ok = 0
    for e in entries:
        rel = e["path"]
        repo_rel = f"{PKG_REL}/{rel}"
        try:
            oid, blob = blob_from_index(repo_rel) if source == "index" else blob_from_head(repo_rel)
        except Exception as exc:
            bad.append((rel, f"missing:{exc}"))
            continue
        sha = hashlib.sha256(blob).hexdigest()
        if oid != e.get("git_blob_oid"):
            bad.append((rel, "git_blob_oid mismatch"))
        elif sha != e.get("sha256_git_blob"):
            bad.append((rel, "sha256_git_blob mismatch"))
        elif len(blob) != e.get("size_bytes"):
            bad.append((rel, "size_bytes mismatch"))
        else:
            ok += 1
    tracked = tree_files(source)
    unlisted = sorted(tracked - listed - {"manifest.json"})
    missing_req = [r for r in required if r not in listed]
    passed = (
        ok == len(entries) and declared == len(entries) and not bad
        and not missing_req and not unlisted
    )
    if passed:
        print("RESULT=PASS")
        return 0
    print(f"RESULT=FAIL source={source} ok={ok} entries={len(entries)} declared={declared}")
    for rel, reason in bad[:20]:
        print(f"BAD {rel}: {reason}")
    if missing_req:
        print("MISSING_REQUIRED", missing_req)
    if unlisted:
        print("UNLISTED_TRACKED", unlisted)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
