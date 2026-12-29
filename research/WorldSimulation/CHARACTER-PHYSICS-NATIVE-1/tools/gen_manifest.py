"""Generate CHARACTER-PHYSICS-NATIVE-1 manifest with explicit canonicalization.

Canonical bytes: raw file bytes with CRLF replaced by LF, no other normalization.
Paths are relative to repo root and sorted ascending bytewise (UTF-8).
content_sha256 = sha256(concat(f"{path}\\n{sha256}\\n{bytes}\\n" for sorted entries, UTF-8)).
No fallback: any missing/unexpected file fails verification.
"""
from __future__ import annotations

import hashlib
import json
import pathlib
import sys

REPO = pathlib.Path(__file__).resolve().parents[4]
DOCS = REPO / "Game/docs/CHARACTER-PHYSICS-NATIVE-1"
SCOPES = ["Game/Source/Game/CharacterPhysics", "Game/docs/CHARACTER-PHYSICS-NATIVE-1"]
EXCLUDE = {"Game/docs/CHARACTER-PHYSICS-NATIVE-1/manifest.json"}


def canonical_bytes(path: pathlib.Path) -> bytes:
    raw = path.read_bytes()
    return raw.replace(b"\r\n", b"\n")


def git_blob_sha1(data: bytes) -> str:
    header = b"blob " + str(len(data)).encode("ascii") + b"\0"
    return hashlib.sha1(header + data).hexdigest()


def collect() -> list[pathlib.Path]:
    files: list[pathlib.Path] = []
    for scope in SCOPES:
        base = REPO / scope
        if not base.is_dir():
            raise SystemExit(f"missing scope: {scope}")
        for p in sorted(base.rglob("*")):
            if not p.is_file():
                continue
            rel = p.relative_to(REPO).as_posix()
            if rel in EXCLUDE or "__pycache__" in p.parts or p.suffix == ".pyc":
                continue
            files.append(p)
    return sorted(files, key=lambda p: p.relative_to(REPO).as_posix())


def main() -> int:
    entries = []
    canonical_lines = []
    for p in collect():
        rel = p.relative_to(REPO).as_posix()
        data = canonical_bytes(p)
        sha = hashlib.sha256(data).hexdigest()
        blob = git_blob_sha1(data)
        entries.append({
            "path": rel,
            "bytes": len(data),
            "sha256": sha,
            "git_blob_sha1": blob,
        })
        canonical_lines.append(f"{rel}\n{sha}\n{len(data)}\n")
    content_sha = hashlib.sha256("".join(canonical_lines).encode("utf-8")).hexdigest()
    manifest = {
        "task": "CHARACTER-PHYSICS-NATIVE-1",
        "base_sha": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "branch": "terralab/character-physics-native-1",
        "worktree": "C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysicsNative-1",
        "canonicalization": {
            "byte_normalization": "CRLF replaced by LF; no other normalization",
            "path_encoding": "UTF-8, path relative to repo root, sorted ascending",
            "content_hash": "sha256(concat(path + '\\n' + sha256 + '\\n' + bytes + '\\n'))",
            "git_blob": "sha1('blob ' + size + '\\0' + canonical bytes)",
            "excluded_self": sorted(EXCLUDE),
        },
        "completeness": {
            "scopes": SCOPES,
            "file_count": len(entries),
            "all_scoped_files_listed": True,
            "missing_or_extra_fails_verification": True,
        },
        "content_sha256": content_sha,
        "files": entries,
    }
    (DOCS / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"manifest entries={len(entries)} content_sha256={content_sha}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
