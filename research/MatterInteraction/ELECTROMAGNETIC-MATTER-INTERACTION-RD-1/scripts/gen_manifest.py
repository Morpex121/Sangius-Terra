"""Generate manifest.json: SHA256 + git blob SHA1 + size + LF policy for every package file.

Self-exclusion (explicit): manifest.json and raw/verify_output.json are NOT listed in `files`
(manifest cannot hash itself; verify output is produced after manifest). Everything else under
the package directory must be listed. LF policy without fallback: a file containing CR is rejected.
"""
from __future__ import annotations
import hashlib
import json
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
EXCLUDED = ["manifest.json", "raw/verify_output.json"]


def git_blob_sha1(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\0")
    h.update(data)
    return h.hexdigest()


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def collect():
    files = []
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(PKG).as_posix()
        if rel in EXCLUDED:
            continue
        if "__pycache__" in rel or rel.endswith(".pyc"):
            raise SystemExit(f"forbidden cache file in package: {rel}")
        files.append((rel, p))
    return files


def main():
    files = collect()
    entries = []
    errors = []
    for rel, p in files:
        data = p.read_bytes()
        lf = b"\r" not in data
        if not lf:
            errors.append(f"CRLF/CR detected: {rel}")
        entries.append({
            "path": rel,
            "size": len(data),
            "sha256": sha256(data),
            "git_blob_sha1": git_blob_sha1(data),
            "lf_only": lf,
        })
    if errors:
        raise SystemExit("LF policy violated: " + "; ".join(errors))
    manifest = {
        "id": "ELECTROMAGNETIC-MATTER-INTERACTION-RD-1",
        "base_sha": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "branch": "terralab/electromagnetic-matter-interaction-rd-1",
        "worktree": "C:/Users/Hasee/Desktop/projekt/Game-ElectromagneticMatterRD1",
        "hash_algorithms": ["sha256", "git_blob_sha1"],
        "lf_policy": "LF only, no CR, checked by verifier with no fallback",
        "self_exclusion": {
            "excluded_paths": EXCLUDED,
            "reason": "manifest.json cannot contain its own hash; raw/verify_output.json is written after manifest generation by verify_manifest.py",
        },
        "file_count": len(entries),
        "files": entries,
    }
    (PKG / "manifest.json").write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(f"manifest.json written: {len(entries)} files")


if __name__ == "__main__":
    main()
