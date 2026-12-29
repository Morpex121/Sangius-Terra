#!/usr/bin/env python3
"""Replay locked remediation/successor packages in disposable copies extracted
from exact git commits; preserve original and regenerated raw separately;
diff deterministic fields vs timing fields. Audit-only, writes only raw/replay."""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
import zipfile

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAWOUT = os.path.join(PKG, "raw", "replay")
TMPBASE = r"C:\Users\Hasee\AppData\Local\Temp\opencode\audit-replay-exact"
COMMITS = {
    "MASTER-REMEDIATION-1": "7016de187604435bdc189cac953cd2180f09c3b6",
    "CROSS-SYSTEM-COUPLING-NATIVE-2": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
}
TIMING_KEYS = {"elapsed_s", "wall_s", "python", "time_s"}


def sha256_bytes(b):
    return hashlib.sha256(b).hexdigest()


def extract_commit(commit, pkgname, dest_root):
    z = os.path.join(dest_root, pkgname + ".zip")
    rel = "Game/docs/" + pkgname
    subprocess.run(["git", "archive", "--format=zip", "-o", z, commit, "--", rel],
                   cwd=REPO, check=True)
    with zipfile.ZipFile(z) as zf:
        zf.extractall(dest_root)
    return os.path.join(dest_root, rel)


def walk_files(root):
    out = {}
    for r, _, names in os.walk(root):
        for n in names:
            if n.endswith(".pyc"):
                continue
            p = os.path.join(r, n)
            rel = os.path.relpath(p, root).replace("\\", "/")
            out[rel] = p
    return out


def strip_timing(obj, drops):
    if isinstance(obj, dict):
        for k in list(obj.keys()):
            if k in TIMING_KEYS:
                drops.add(k)
                obj.pop(k)
        for k in list(obj.keys()):
            strip_timing(obj[k], drops)
    elif isinstance(obj, list):
        for v in obj:
            strip_timing(v, drops)
    return obj


def compare_json_dirs(orig_dir, new_dir):
    orig_files = walk_files(orig_dir)
    new_files = walk_files(new_dir)
    rows = []
    for rel in sorted(set(orig_files) | set(new_files)):
        if rel not in orig_files or rel not in new_files:
            rows.append({"file": rel, "status": "MISSING_SIDE"})
            continue
        a = open(orig_files[rel], "rb").read()
        b = open(new_files[rel], "rb").read()
        row = {"file": rel, "raw_sha256_original": sha256_bytes(a),
               "raw_sha256_regenerated": sha256_bytes(b),
               "raw_identical": a == b}
        if not row["raw_identical"] and rel.endswith(".json"):
            ja = json.loads(a.decode("utf-8"))
            jb = json.loads(b.decode("utf-8"))
            drops = set()
            da = strip_timing(json.loads(a.decode("utf-8")), drops)
            db = strip_timing(json.loads(b.decode("utf-8")), drops)
            row["timing_keys_excluded"] = sorted(drops)
            row["deterministic_equal"] = da == db
            if not row["deterministic_equal"]:
                row["status"] = "DETERMINISTIC_DIFF"
            else:
                row["status"] = "TIMING_ONLY_DIFF"
        elif not row["raw_identical"]:
            row["status"] = "NON_JSON_RAW_DIFF"
        else:
            row["status"] = "IDENTICAL"
        rows.append(row)
    return rows


def run(cmd, cwd):
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return {"cmd": cmd, "cwd": cwd, "exit": p.returncode, "tail": p.stdout.splitlines()[-15:]}


def main():
    if os.path.exists(TMPBASE):
        shutil.rmtree(TMPBASE)
    os.makedirs(TMPBASE, exist_ok=True)
    os.makedirs(RAWOUT, exist_ok=True)
    roots = {}
    for pkgname, commit in COMMITS.items():
        roots[pkgname] = extract_commit(commit, pkgname, TMPBASE)
    # preserve originals from exact commit extraction, run in same copies, keep originals copy
    orig_roots = {}
    for pkgname in COMMITS:
        oroot = os.path.join(TMPBASE, "orig_" + pkgname)
        shutil.copytree(roots[pkgname], oroot)
        orig_roots[pkgname] = oroot
    out = {
        "schema": "master-independent-audit-1.replay.v1",
        "extracted_from_commits": COMMITS,
        "excluded_nondeterministic_fields": sorted(TIMING_KEYS - {"python"}),
        "excluded_reason": "wall-clock elapsed timing fields; numeric state fields compared exactly",
        "packages": {},
    }
    rem = roots["MASTER-REMEDIATION-1"]
    suc = roots["CROSS-SYSTEM-COUPLING-NATIVE-2"]
    out["packages"]["MASTER-REMEDIATION-1"] = {
        "verify_manifest_before": run([sys.executable, "-B", "scripts/verify_manifest.py"], rem),
        "replay": run([sys.executable, "-B", "scripts/run_remediation.py"], rem),
        "verify_manifest_after": run([sys.executable, "-B", "scripts/verify_manifest.py"], rem),
        "raw_compare": compare_json_dirs(os.path.join(orig_roots["MASTER-REMEDIATION-1"], "raw"),
                                         os.path.join(rem, "raw")),
    }
    out["packages"]["CROSS-SYSTEM-COUPLING-NATIVE-2"] = {
        "verify_manifest_before": run([sys.executable, "-B", "scripts/verify_manifest.py"], suc),
        "replay_all": run([sys.executable, "-B", "scripts/run_all.py"], suc),
        "replay_mutations": run([sys.executable, "-B", "scripts/run_mutations.py"], suc),
        "verify_manifest_after": run([sys.executable, "-B", "scripts/verify_manifest.py"], suc),
        "raw_compare": compare_json_dirs(os.path.join(orig_roots["CROSS-SYSTEM-COUPLING-NATIVE-2"], "raw"),
                                         os.path.join(suc, "raw")),
    }
    p = os.path.join(RAWOUT, "replay_compare.json")
    with open(p, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    for name, blk in out["packages"].items():
        statuses = {}
        for r in blk["raw_compare"]:
            statuses[r["status"]] = statuses.get(r["status"], 0) + 1
        print(name, "manifest_before_exit=", blk["verify_manifest_before"]["exit"],
              "manifest_after_exit=", blk["verify_manifest_after"]["exit"],
              "raw_statuses=", statuses)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
