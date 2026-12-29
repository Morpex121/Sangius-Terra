"""Generate manifest.json for the package.

LF policy: writes manifest.json with LF only; raw SHA-256 + git blob SHA-1 per file.
Self-exclusion: manifest.json is explicitly NOT listed in its own file list.
"""
from __future__ import annotations

import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
MANIFEST = PKG / "manifest.json"
EXCLUDE_SELF = {"manifest.json"}
EXCLUDE_DIRS = {"__pycache__", ".pytest_cache"}


def git_blob_sha1(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\x00")
    h.update(data)
    return h.hexdigest()


def main() -> int:
    files = []
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(PKG).as_posix()
        if rel in EXCLUDE_SELF:
            continue
        if any(part in EXCLUDE_DIRS for part in p.relative_to(PKG).parts):
            continue
        data = p.read_bytes()
        if b"\r\n" in data:
            raise SystemExit(f"CRLF found in {rel}; convert to LF before manifest")
        files.append({
            "path": rel,
            "size_bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
            "git_blob_sha1": git_blob_sha1(data),
            "eol": "LF",
        })
    manifest = {
        "id": "SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1",
        "base_commit": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "branch": "terralab/spacetime-and-gravitational-fields-rd-1",
        "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "self_exclusion": ["manifest.json"],
        "note": "manifest.json does not hash itself; verify_manifest.py checks completeness and hashes of all listed files",
        "file_count": len(files),
        "files": files,
    }
    text = json.dumps(manifest, indent=2, sort_keys=True, ensure_ascii=False) + "\n"
    MANIFEST.write_bytes(text.replace("\r\n", "\n").encode("utf-8"))
    print(f"manifest written: {len(files)} files")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
