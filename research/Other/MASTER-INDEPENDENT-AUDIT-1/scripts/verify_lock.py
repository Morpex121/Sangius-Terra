#!/usr/bin/env python3
"""Independent lock / ancestry / manifest check for MASTER-INDEPENDENT-AUDIT-1.

Read-only against all candidate worktrees. Writes only under this audit package.
"""
from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(PKG, "raw")
LOCK2 = os.path.join(
    PROJECT, "Game-CrossSystemCouplingNative-2", "Game", "docs",
    "CROSS-SYSTEM-COUPLING-NATIVE-2", "INPUT_LOCK.json")

BASELINE = "7abb51be6d543091abc9835c6a63f0f2b225ccae"
LOCK = {
    "remediation": ("terralab/master-remediation-1",
                    "7016de187604435bdc189cac953cd2180f09c3b6",
                    "ca49a8b7b7cafe372bc7dc6d412b109415dceff6"),
    "successor": ("terralab/cross-system-coupling-native-2",
                  "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
                  "7016de187604435bdc189cac953cd2180f09c3b6"),
    "predecessor": ("terralab/cross-system-coupling-native-1",
                    "ca49a8b7b7cafe372bc7dc6d412b109415dceff6",
                    BASELINE),
}


def run(args, cwd=None):
    p = subprocess.run(args, cwd=cwd, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True)
    return p.returncode, p.stdout.strip(), p.stderr.strip()


def worktrees():
    rc, out, _ = run(["git", "worktree", "list", "--porcelain"], cwd=REPO)
    mapping = {}
    cur = None
    for line in out.splitlines():
        if line.startswith("worktree "):
            cur = line[len("worktree "):].strip()
        elif line.startswith("branch refs/heads/"):
            mapping[line[len("branch refs/heads/"):].strip()] = cur
    return mapping


def git_blob(data: bytes) -> str:
    h = hashlib.sha1()
    h.update(b"blob " + str(len(data)).encode("ascii") + b"\x00")
    h.update(data)
    return h.hexdigest()


def verify_manifest(wt, manifest_rel):
    mp = os.path.join(wt, manifest_rel.replace("/", os.sep))
    if not os.path.exists(mp):
        return {"exists": False, "path": mp}
    raw = open(mp, "rb").read()
    res = {"exists": True, "manifest_sha256": hashlib.sha256(raw).hexdigest(),
           "manifest_bytes": len(raw), "manifest_has_cr": b"\r" in raw}
    try:
        m = json.loads(raw.decode("utf-8"))
    except Exception as e:
        res["parse_error"] = str(e)
        return res
    entries = m.get("files")
    if entries is None and isinstance(m.get("entries"), list):
        entries = m["entries"]
    if entries is None and isinstance(m.get("artifacts"), list):
        entries = m["artifacts"]
    res["entry_count"] = len(entries) if isinstance(entries, list) else None
    res["declared_count"] = m.get("file_count", m.get("count"))
    res["schema"] = m.get("schema")
    if not isinstance(entries, list):
        keys = [k for k in m.keys() if isinstance(m[k], list)]
        res["list_keys"] = keys
        return res
    checked = 0
    missing = []
    mismatches = []
    crlf_flagged = 0
    for e in entries:
        if not isinstance(e, dict) or "path" not in e:
            continue
        rel = e["path"]
        # manifest path fields are repo-relative (Game/...) or package-relative
        pkgdir = os.path.dirname(mp)
        cand = [os.path.join(pkgdir, rel.replace("/", os.sep)),
                os.path.join(wt, rel.replace("/", os.sep))]
        full = next((c for c in cand if os.path.exists(c)), None)
        if full is None:
            missing.append(rel)
            continue
        data = open(full, "rb").read()
        checked += 1
        if b"\r" in data:
            crlf_flagged += 1
        exp_sha = (e.get("sha256") or e.get("raw_sha256") or e.get("sha256_raw")
                   or e.get("sha256_canonical") or e.get("sha256_git_blob"))
        exp_size = e.get("size", e.get("bytes", e.get("size_bytes", e.get("raw_bytes",
                   e.get("bytes_raw", e.get("bytes_canonical"))))))
        exp_blob = e.get("git_blob") or e.get("git_blob_sha1") or e.get("git_blob_oid")
        if "raw_sha256" in e and "raw_bytes" in e and "sha256_canonical" in e:
            exp_sha = e["raw_sha256"]
        lf = data.replace(b"\r\n", b"\n")
        if exp_size is not None:
            n = int(exp_size)
            if n != len(data) and n != len(lf):
                mismatches.append({"path": rel, "kind": "size", "expected": exp_size,
                                   "actual": len(data), "lf_len": len(lf)})
        if exp_sha is not None:
            ok = (hashlib.sha256(data).hexdigest() == exp_sha
                  or hashlib.sha256(lf).hexdigest() == exp_sha)
            if not ok and e.get("lf_sha256"):
                ok = hashlib.sha256(lf).hexdigest() == e.get("lf_sha256")
            if not ok:
                mismatches.append({"path": rel, "kind": "sha256", "expected": exp_sha})
        if exp_blob is not None:
            if git_blob(data) != exp_blob and git_blob(lf) != exp_blob:
                mismatches.append({"path": rel, "kind": "git_blob", "expected": exp_blob})
    res.update({"checked": checked, "missing": missing[:20], "missing_count": len(missing),
                "mismatches": mismatches[:20], "mismatch_count": len(mismatches),
                "files_with_cr": crlf_flagged})
    res["ok"] = (not missing and not mismatches and checked == len(entries))
    return res


def main() -> int:
    os.makedirs(os.path.join(RAW, "lock"), exist_ok=True)
    wts = worktrees()
    out = {"locked": {}, "candidates": [], "production_diff_check": {}}
    for key, (branch, head, parent) in LOCK.items():
        wt = wts.get(branch)
        rc_h, actual, _ = run(["git", "rev-parse", "HEAD"], cwd=wt) if wt else (1, None, "")
        rc_st, st, _ = run(["git", "status", "--porcelain"], cwd=wt) if wt else (1, "", "")
        rc_mb, mb, _ = run(["git", "merge-base", "--is-ancestor", parent, head], cwd=REPO)
        out["locked"][key] = {
            "branch": branch, "worktree": wt, "expected_head": head,
            "actual_head": actual, "head_matches": actual == head,
            "clean": (st.strip() == ""), "parent": parent,
            "parent_is_ancestor": rc_mb == 0,
        }
    # candidates from successor INPUT_LOCK (16 packages)
    lock2 = json.load(open(LOCK2, encoding="utf-8"))
    for c in lock2.get("candidates", []):
        branch = c.get("branch")
        wt = wts.get(branch)
        head = c.get("head_sha")
        actual = run(["git", "rev-parse", "HEAD"], cwd=wt)[1] if wt else None
        st = run(["git", "status", "--porcelain"], cwd=wt)[1] if wt else "MISSING"
        row = {
            "id": c.get("id"), "branch": branch, "worktree": wt,
            "expected_head": head, "actual_head": actual,
            "head_matches": actual == head, "clean": st == "",
            "input_lock_manifest_sha256": c.get("manifest_sha256"),
            "input_lock_verified_entries": c.get("verified_manifest_entries"),
        }
        mp = c.get("manifest_path")
        if wt and mp:
            v = verify_manifest(wt, mp)
            row["manifest"] = v
            row["manifest_sha_matches_lock"] = (
                v.get("manifest_sha256") == c.get("manifest_sha256"))
        out["candidates"].append(row)
    # six native candidates clean/unmodified HEAD already checked via candidates list
    # production diff for remediation/successor commits
    for key, (branch, head, parent) in LOCK.items():
        rc, names, _ = run(["git", "diff", "--name-only", parent, head], cwd=REPO)
        files = [x for x in names.splitlines() if x.strip()]
        non_docs = [x for x in files if not x.startswith("Game/docs/")]
        out["production_diff_check"][key] = {
            "changed": len(files), "non_docs_changes": non_docs[:30],
        }
    text = json.dumps(out, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    with open(os.path.join(RAW, "lock", "lock_manifest_verification.json"), "w",
              encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(json.dumps({
        "locked_heads_ok": all(v["head_matches"] for v in out["locked"].values()),
        "candidates": len(out["candidates"]),
        "candidate_heads_ok": sum(1 for r in out["candidates"] if r["head_matches"]),
        "candidate_clean": sum(1 for r in out["candidates"] if r["clean"]),
        "manifests_ok": sum(1 for r in out["candidates"]
                            if isinstance(r.get("manifest"), dict) and r["manifest"].get("ok")),
        "manifest_failures": [r["id"] for r in out["candidates"]
                              if not (isinstance(r.get("manifest"), dict) and r["manifest"].get("ok"))],
        "production_non_docs": {k: v["non_docs_changes"]
                                for k, v in out["production_diff_check"].items()},
    }, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
