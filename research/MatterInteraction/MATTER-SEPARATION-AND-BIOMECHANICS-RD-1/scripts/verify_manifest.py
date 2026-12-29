#!/usr/bin/env python3
"""Verify manifest.json: completeness, raw SHA-256, git blob SHA-1, explicit LF policy."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAN = ROOT / "manifest.json"


def sha256_bytes(b):
    return hashlib.sha256(b).hexdigest()


def git_blob_sha1(b):
    return hashlib.sha1(b"blob " + str(len(b)).encode("ascii") + b"\x00" + b).hexdigest()


def main():
    m = json.loads(MAN.read_text(encoding="utf-8"))
    errors = []
    if not m.get("eol_policy", {}).get("no_silent_fallback"):
        errors.append("no_silent_fallback missing")
    listed = {e["path"]: e for e in m["files"]}
    actual = set()
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT).as_posix()
        if rel == "manifest.json":
            continue
        if "__pycache__" in rel or p.suffix == ".pyc":
            errors.append(f"pycache present: {rel}")
            continue
        actual.add(rel)
    missing = sorted(actual - set(listed))
    extra = sorted(set(listed) - actual)
    for rel in missing:
        errors.append(f"unlisted file: {rel}")
    for rel in extra:
        errors.append(f"listed but absent: {rel}")
    for rel, e in sorted(listed.items()):
        p = ROOT / rel
        if not p.exists():
            continue
        b = p.read_bytes()
        if len(b) != e["bytes"]:
            errors.append(f"size mismatch: {rel}")
        if sha256_bytes(b) != e["sha256"]:
            errors.append(f"sha256 mismatch: {rel}")
        if git_blob_sha1(b) != e["git_blob_sha1"]:
            errors.append(f"git blob mismatch: {rel}")
        if e.get("eol") == "LF" and b"\r\n" in b:
            errors.append(f"CRLF fallback forbidden: {rel}")
        if e.get("eol") != "binary" and b"\r\n" in b:
            errors.append(f"CRLF in non-binary: {rel}")
    out = {"ok": not errors, "entries": len(listed), "actual_files": len(actual),
           "errors": errors, "content_commit": m.get("content_commit")}
    print(f"RESULT={'PASS' if out['ok'] else 'FAIL'} entries={len(listed)} actual={len(actual)} errors={len(errors)}")
    for e in errors[:30]:
        print("  ERROR:", e)
    return 0 if out["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
