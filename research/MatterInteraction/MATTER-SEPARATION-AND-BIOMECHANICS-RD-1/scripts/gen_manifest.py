#!/usr/bin/env python3
"""Generate manifest.json with exact raw SHA-256 and git blob SHA-1.

LF policy: every text artifact must be LF-only on disk. No silent CRLF fallback:
if CRLF is found in a text file, generation FAILS. Binary files listed in
BINARY_EXT are hashed as-is and carry eol="binary".
"""
import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BINARY_EXT = {".png", ".jpg", ".gif", ".zip", ".bin"}
BASELINE = "7abb51be6d543091abc9835c6a63f0f2b225ccae"
SPEC_FROZEN = "a0cba578f2118c36b43155dc45232d0a1dbf3a23"


def sha256_bytes(b):
    return hashlib.sha256(b).hexdigest()


def git_blob_sha1(b):
    return hashlib.sha1(b"blob " + str(len(b)).encode("ascii") + b"\x00" + b).hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--content-commit", required=True)
    ap.add_argument("--out", default=str(ROOT / "manifest.json"))
    args = ap.parse_args()
    files = []
    errors = []
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(ROOT).as_posix()
        if rel == "manifest.json":
            continue
        if "__pycache__" in rel or p.suffix == ".pyc":
            errors.append(f"pycache present: {rel}")
            continue
        b = p.read_bytes()
        is_bin = p.suffix.lower() in BINARY_EXT
        if not is_bin and b"\r\n" in b:
            errors.append(f"CRLF in text artifact: {rel}")
            continue
        files.append({
            "path": rel,
            "bytes": len(b),
            "sha256": sha256_bytes(b),
            "git_blob_sha1": git_blob_sha1(b),
            "eol": "binary" if is_bin else ("LF" if b.count(b"\n") > 0 else "none"),
            "kind": p.suffix.lower().lstrip(".") or "file",
        })
    if errors:
        for e in errors:
            print("ERROR:", e)
        return 1
    ev_path = ROOT / "raw" / "open_source_evidence.json"
    sources = {}
    if ev_path.exists():
        ev = json.loads(ev_path.read_text(encoding="utf-8"))
        for r in ev.get("repos", []):
            sources[r["repo"]] = {"url": r.get("url"), "commit_sha": r.get("commit_sha"),
                                  "status": r.get("status"), "api_license": r.get("api_license")}
    all_res_path = ROOT / "raw" / "all_results.json"
    statuses = {}
    if all_res_path.exists():
        all_res = json.loads(all_res_path.read_text(encoding="utf-8"))
        statuses = {k: all_res[k]["status"] for k in sorted(all_res)}
    accept_path = ROOT / "ACCEPTANCE_MATRIX.json"
    acceptance = json.loads(accept_path.read_text(encoding="utf-8")) if accept_path.exists() else {}
    manifest = {
        "schema": "matter.separation.manifest.v1",
        "task": "MATTER-SEPARATION-AND-BIOMECHANICS-RD-1",
        "branch": "terralab/matter-separation-and-biomechanics-rd-1",
        "baseline_commit": BASELINE,
        "spec": {"version": "V1", "frozen_commit": SPEC_FROZEN,
                 "frozen_before_implementation": True},
        "content_commit": args.content_commit,
        "source_commits": sources,
        "eol_policy": {
            "canonical": "LF-only for all text artifacts; generation fails on CRLF",
            "no_silent_fallback": True,
            "binary_extensions": sorted(BINARY_EXT),
            "note": "git core.autocrlf=true in repo; hashes are over exact LF bytes on disk; git_blob_sha1 is computed over the same exact bytes",
        },
        "files": files,
        "file_count": len(files),
        "manifest_excludes": ["manifest.json"],
        "completeness": "every file under the package directory except manifest.json must be listed and match raw sha256 + git blob sha1",
        "commands": {
            "cpu_experiments": "python tests/run_experiments.py",
            "oracle_tests": "python tests/test_oracles.py",
            "static_cpp": "python scripts/static_check_cpp.py",
            "manifest": "python scripts/gen_manifest.py --content-commit <sha>",
            "verify": "python scripts/verify_manifest.py",
        },
        "statuses": statuses,
        "acceptance_summary": acceptance.get("statuses", {}),
        "open_blockers_file": "OPEN_BLOCKERS.json",
    }
    out = Path(args.out)
    out.write_text(json.dumps(manifest, indent=1, sort_keys=True, ensure_ascii=False) + "\n",
                   encoding="utf-8", newline="\n")
    print(f"WROTE {out} entries={len(files)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
