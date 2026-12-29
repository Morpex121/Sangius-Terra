"""Verify canonical manifest.json against working tree blobs/clean checkout rules."""
from __future__ import annotations
import hashlib, json, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
WT = ROOT.parents[2]


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    m = json.loads((ROOT / "manifest.json").read_text(encoding="utf-8"))
    bad = []
    for a in m["artifacts"]:
        p = ROOT / a["path"]
        if not p.exists():
            bad.append((a["path"], "MISSING")); continue
        b = p.read_bytes()
        if a["binary"]:
            ok = len(b) == a["bytes_raw"] and sha(b) == a["sha256_raw"]
        else:
            lf = b.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
            ok = len(lf) == a["bytes_lf"] and sha(lf) == a["sha256_lf"]
        if not ok:
            bad.append((a["path"], "MISMATCH"))
    # content SHA must be ancestor of current HEAD (manifest commit on top)
    content = m["final_sha_content"]
    head = subprocess.check_output(["git", "-C", str(WT), "rev-parse", "HEAD"], text=True).strip()
    anc = subprocess.run(["git", "-C", str(WT), "merge-base", "--is-ancestor", content, head]).returncode == 0
    status = subprocess.check_output(["git", "-C", str(WT), "status", "--porcelain"], text=True).strip()
    out = {"artifacts": len(m["artifacts"]), "bad": bad,
           "content_sha": content, "head": head, "content_is_ancestor_of_head": bool(anc),
           "worktree_clean": not bool(status), "status": "PASS" if not bad and anc and not status else "FAIL"}
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
