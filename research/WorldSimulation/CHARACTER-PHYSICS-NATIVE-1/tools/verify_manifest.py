"""Independent verifier for CHARACTER-PHYSICS-NATIVE-1 manifest.

No fallback: mismatch, missing file, extra scoped file, bad hash or bad content hash fails.
"""
from __future__ import annotations

import hashlib
import json
import pathlib
import sys

REPO = pathlib.Path(__file__).resolve().parents[4]
MANIFEST = REPO / "Game/docs/CHARACTER-PHYSICS-NATIVE-1/manifest.json"


def canonical_bytes(path: pathlib.Path) -> bytes:
    return path.read_bytes().replace(b"\r\n", b"\n")


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(b"blob " + str(len(data)).encode("ascii") + b"\0" + data).hexdigest()


def main() -> int:
    if not MANIFEST.is_file():
        print("FAIL missing manifest")
        return 1
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    errors: list[str] = []
    listed = {}
    for entry in manifest.get("files", []):
        rel = entry["path"]
        if rel in listed:
            errors.append(f"duplicate entry {rel}")
        listed[rel] = entry
    scopes = manifest["completeness"]["scopes"]
    excluded = set(manifest["canonicalization"].get("excluded_self", []))
    actual = set()
    for scope in scopes:
        base = REPO / scope
        if not base.is_dir():
            errors.append(f"missing scope {scope}")
            continue
        for p in sorted(base.rglob("*")):
            if not p.is_file() or "__pycache__" in p.parts or p.suffix == ".pyc":
                continue
            rel = p.relative_to(REPO).as_posix()
            if rel in excluded:
                continue
            actual.add(rel)
    for rel in sorted(actual - set(listed)):
        errors.append(f"unlisted scoped file {rel}")
    for rel in sorted(set(listed) - actual):
        errors.append(f"listed but missing {rel}")
    canonical_lines = []
    for rel in sorted(listed):
        path = REPO / rel
        if not path.is_file():
            continue
        data = canonical_bytes(path)
        sha = hashlib.sha256(data).hexdigest()
        entry = listed[rel]
        if entry.get("bytes") != len(data):
            errors.append(f"bytes mismatch {rel}")
        if entry.get("sha256") != sha:
            errors.append(f"sha256 mismatch {rel}")
        if entry.get("git_blob_sha1") != git_blob_sha1(data):
            errors.append(f"git blob mismatch {rel}")
        canonical_lines.append(f"{rel}\n{sha}\n{len(data)}\n")
    content_sha = hashlib.sha256("".join(canonical_lines).encode("utf-8")).hexdigest()
    if manifest.get("content_sha256") != content_sha:
        errors.append("content_sha256 mismatch")
    if manifest.get("completeness", {}).get("file_count") != len(manifest.get("files", [])):
        errors.append("file_count mismatch")
    if errors:
        for e in errors:
            print("FAIL", e)
        return 1
    print(f"PASS_STATIC manifest verified: {len(listed)} files content_sha256={content_sha}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
