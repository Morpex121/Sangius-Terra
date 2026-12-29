"""Verify manifest.json: SHA256, git blob SHA1 (raw), LF policy (no CRLF), completeness,
and explicit self-exclusion of manifest.json.

Usage (from package root):
  python scripts/verify_manifest.py
Exit code 0 = manifest verified.
"""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
MANIFEST = PKG / "manifest.json"
SELF_EXCLUDE = {"manifest.json"}
EXCLUDE_DIRS = {"__pycache__", ".pytest_cache"}


def git_blob_sha1(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\x00")
    h.update(data)
    return h.hexdigest()


def scan_files() -> list:
    files = []
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(PKG).as_posix()
        if rel in SELF_EXCLUDE:
            continue
        if any(part in EXCLUDE_DIRS for part in p.relative_to(PKG).parts):
            continue
        files.append(rel)
    return files


def main() -> int:
    if not MANIFEST.exists():
        print("FAIL: manifest.json missing")
        return 1
    m = json.loads(MANIFEST.read_text(encoding="utf-8"))
    errors = []
    if m.get("self_exclusion") != ["manifest.json"]:
        errors.append("self_exclusion must explicitly list manifest.json")
    if "manifest.json" in {e["path"] for e in m["files"]}:
        errors.append("manifest.json must not list itself")
    entries = {e["path"]: e for e in m["files"]}
    actual = set(scan_files())
    listed = set(entries)
    for rel in sorted(listed - actual):
        errors.append(f"missing file listed in manifest: {rel}")
    for rel in sorted(actual - listed):
        errors.append(f"unlisted file present: {rel}")
    for rel in sorted(actual & listed):
        p = PKG / rel
        data = p.read_bytes()
        e = entries[rel]
        sha256 = hashlib.sha256(data).hexdigest()
        blob = git_blob_sha1(data)
        if sha256 != e.get("sha256"):
            errors.append(f"sha256 mismatch: {rel}")
        if blob != e.get("git_blob_sha1"):
            errors.append(f"git blob sha1 mismatch: {rel}")
        if len(data) != e.get("size_bytes"):
            errors.append(f"size mismatch: {rel}")
        # LF policy: no CRLF anywhere in package (text files are LF-only; binary none)
        if b"\r\n" in data:
            errors.append(f"CRLF found (LF policy violation): {rel}")
        if e.get("eol") != "LF":
            errors.append(f"manifest eol field is not LF: {rel}")
    if errors:
        print("MANIFEST_VERIFY=FAIL")
        for e in errors:
            print(" -", e)
        return 1
    print(f"MANIFEST_VERIFY=PASS files={len(entries)} self_excluded=manifest.json lf_policy=ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
