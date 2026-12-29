"""Verify manifest: hashes, LF policy, JSON validity, git diff scope. No masking fallback."""
from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.dirname(HERE)


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(b"blob " + str(len(data)).encode("ascii") + b"\0" + data).hexdigest()


def main() -> int:
    manifest_path = os.path.join(PKG, "manifest.json")
    errors = []
    with open(manifest_path, "r", encoding="utf-8") as fh:
        manifest = json.load(fh)
    listed = set()
    for entry in manifest.get("files", []):
        rel = entry["path"]
        listed.add(rel)
        path = os.path.join(PKG, rel)
        if not os.path.isfile(path):
            errors.append(f"missing_file:{rel}")
            continue
        with open(path, "rb") as fh:
            data = fh.read()
        if hashlib.sha256(data).hexdigest() != entry["sha256"]:
            errors.append(f"sha256_mismatch:{rel}")
        if git_blob_sha1(data) != entry["git_blob_sha1"]:
            errors.append(f"git_blob_sha1_mismatch:{rel}")
        if b"\r\n" in data or b"\r" in data:
            errors.append(f"crlf_present:{rel}")
        if entry.get("has_crlf"):
            errors.append(f"manifest_claims_crlf:{rel}")
    # detect unlisted files (excluding manifest and pycache)
    for root, dirs, files in os.walk(PKG):
        dirs[:] = sorted(d for d in dirs if d != "__pycache__")
        for name in sorted(files):
            if name.endswith(".pyc"):
                continue
            rel = os.path.relpath(os.path.join(root, name), PKG).replace(os.sep, "/")
            if rel == "manifest.json":
                continue
            if rel not in listed:
                errors.append(f"unlisted_file:{rel}")
    # JSON validity for all json files in package
    for root, dirs, files in os.walk(PKG):
        dirs[:] = sorted(d for d in dirs if d != "__pycache__")
        for name in files:
            if name.endswith(".json"):
                p = os.path.join(root, name)
                try:
                    with open(p, "r", encoding="utf-8") as fh:
                        json.load(fh)
                except Exception as exc:
                    errors.append(f"invalid_json:{os.path.relpath(p, PKG)}:{exc}")
    # git diff --check and package-only scope
    try:
        repo_root = subprocess.run(["git", "rev-parse", "--show-toplevel"], cwd=PKG,
                                   capture_output=True, text=True, check=True).stdout.strip()
        pkg_rel = os.path.relpath(PKG, repo_root).replace(os.sep, "/")
        diff_check = subprocess.run(["git", "diff", "--check"], cwd=repo_root,
                                    capture_output=True, text=True)
        if diff_check.returncode != 0 and diff_check.stdout.strip():
            errors.append("git_diff_check:" + diff_check.stdout.strip()[:500])
        status = subprocess.run(["git", "status", "--porcelain"], cwd=repo_root,
                                capture_output=True, text=True, check=True).stdout.splitlines()
        for line in status:
            p = line[3:].strip().strip('"')
            if p and not p.startswith(pkg_rel):
                errors.append("outside_package_change:" + p)
    except Exception as exc:
        errors.append("git_check_failed:" + repr(exc))
    report = {"manifest": "manifest.json", "entries_checked": len(manifest.get("files", [])),
              "errors": errors, "status": "PASS" if not errors else "FAIL",
              "manifest_sha256": hashlib.sha256(open(manifest_path, "rb").read()).hexdigest()}
    print(json.dumps(report, indent=1, sort_keys=True))
    return 0 if not errors else 1


if __name__ == "__main__":
    raise SystemExit(main())
