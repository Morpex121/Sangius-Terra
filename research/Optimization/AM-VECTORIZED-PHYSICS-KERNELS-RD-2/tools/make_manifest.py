"""Build manifest.json with raw/LF SHA-256 and git blob IDs for package files."""
from __future__ import annotations
import hashlib
import json
import pathlib
import subprocess
import sys
import time

PKG = pathlib.Path(__file__).resolve().parent.parent
WORKTREE = PKG.parents[3]

def lf_norm(b: bytes) -> bytes:
    return b.replace(b"\r\n", b"\n")

def git_blob_id(lf: bytes) -> str:
    h = hashlib.sha1()
    h.update(f"blob {len(lf)}\0".encode())
    h.update(lf)
    return h.hexdigest()

def main():
    content_sha = None
    if "--content-sha" in sys.argv:
        content_sha = sys.argv[sys.argv.index("--content-sha") + 1]
    else:
        content_sha = subprocess.check_output(["git", "-C", str(WORKTREE), "rev-parse", "HEAD"], text=True).strip()
    rel_pkg = (PKG / "SPEC.md").relative_to(WORKTREE).parent
    log = subprocess.check_output(["git", "-C", str(WORKTREE), "log", "--format=%H", "--", str(rel_pkg / "SPEC.md")], text=True).strip().splitlines()
    spec_freeze = log[-1] if log else None
    files = {}
    for p in sorted(PKG.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(PKG).as_posix()
        if rel == "manifest.json" or rel.startswith("tools/bin/") or "__pycache__" in p.parts or rel.endswith(".pyc"):
            continue
        raw = p.read_bytes()
        lf = lf_norm(raw)
        files[rel] = {
            "bytes": len(raw), "lf_bytes": len(lf),
            "raw_sha256": hashlib.sha256(raw).hexdigest(),
            "lf_sha256": hashlib.sha256(lf).hexdigest(),
            "git_blob_sha1": git_blob_id(lf),
            "binary": b"\0" in raw[:4096],
        }
    manifest = {
        "package": "AM-VECTORIZED-PHYSICS-KERNELS-RD-2",
        "status": "REVIEW_PENDING",
        "spec_revision": 1,
        "base_sha": "c00b302de2224acecd61588c2a16800b48f67149",
        "spec_freeze_commit": spec_freeze,
        "content_commit_at_manifest_generation": content_sha,
        "manifest_note": "manifest commit cannot contain its own SHA; HANDOFF-COMMIT.txt records content/manifest/final HEAD SHAs",
        "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "files": files,
        "file_count": len(files),
    }
    (PKG / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print("manifest files", len(files), "spec_freeze", spec_freeze, "content", content_sha)

if __name__ == "__main__":
    main()

