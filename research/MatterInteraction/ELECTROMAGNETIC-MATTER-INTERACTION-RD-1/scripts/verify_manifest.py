"""Verify manifest.json: completeness, SHA256, git blob SHA1, LF-only policy (no CR fallback).

Writes raw/verify_output.json (excluding itself and manifest.json from completeness check as
declared in manifest.self_exclusion). Exit code 0 = PASS, 1 = FAIL.
"""
from __future__ import annotations
import hashlib
import json
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent


def git_blob_sha1(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\0")
    h.update(data)
    return h.hexdigest()


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def main():
    out_path = PKG / "raw" / "verify_output.json"
    manifest = json.loads((PKG / "manifest.json").read_text(encoding="utf-8"))
    excluded = set(manifest["self_exclusion"]["excluded_paths"])
    errors = []
    listed = {}
    for e in manifest["files"]:
        listed[e["path"]] = e
    # completeness: every actual file except excluded must be listed, and every listed exists
    actual = set()
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(PKG).as_posix()
        if rel in excluded:
            continue
        if "__pycache__" in rel or rel.endswith(".pyc"):
            errors.append(f"cache file present: {rel}")
            continue
        actual.add(rel)
        if rel not in listed:
            errors.append(f"unlisted file present: {rel}")
    for rel in listed:
        if rel not in actual and rel not in excluded:
            errors.append(f"listed file missing: {rel}")
    checked = 0
    for rel, e in sorted(listed.items()):
        p = PKG / rel
        if not p.exists():
            continue
        data = p.read_bytes()
        if sha256(data) != e["sha256"]:
            errors.append(f"sha256 mismatch: {rel}")
        if git_blob_sha1(data) != e["git_blob_sha1"]:
            errors.append(f"git blob sha1 mismatch: {rel}")
        if len(data) != e["size"]:
            errors.append(f"size mismatch: {rel}")
        if b"\r" in data:
            errors.append(f"CR/CRLF found (LF policy, no fallback): {rel}")
        checked += 1
    if manifest.get("file_count") != len(listed):
        errors.append("file_count mismatch")
    result = {
        "id": manifest.get("id"),
        "manifest": "manifest.json",
        "self_exclusion": manifest.get("self_exclusion"),
        "files_checked": checked,
        "files_expected": len(listed),
        "actual_non_excluded_files": len(actual),
        "lf_policy": "LF only, no CR bytes; no fallback",
        "status": "PASS" if not errors else "FAIL",
        "errors": errors,
    }
    out_path.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n",
                        encoding="utf-8", newline="\n")
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if not errors else 1


if __name__ == "__main__":
    raise SystemExit(main())
