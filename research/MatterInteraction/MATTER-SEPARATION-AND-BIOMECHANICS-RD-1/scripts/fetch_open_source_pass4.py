#!/usr/bin/env python3
"""Fourth pass: resolve iMSTK cutting sources and Overgrowth source evidence."""
import hashlib
import json
import re
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EV = ROOT / "raw" / "open_source_evidence.json"
UA = {"User-Agent": "matter-separation-rd-1-source-audit"}


def fetch(url, raw=False):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=30) as r:
        data = r.read()
    return data if raw else json.loads(data.decode("utf-8"))


def tree(slug, sha):
    t = fetch(f"https://api.github.com/repos/{slug}/git/trees/{sha}?recursive=1")
    return [e["path"] for e in t["tree"] if e.get("type") == "blob"]


def grab(slug, sha, path):
    raw = fetch(f"https://raw.githubusercontent.com/{slug}/{sha}/{path}", raw=True)
    text = raw[:240000].decode("utf-8", errors="replace")
    lines = text.splitlines()
    rx = re.compile(r"(cut|fracture|split|topolog|remesh|boolean|IK|ragdoll|ragdoll|"
                    r"physical|mesh|contact|collision|limb|muscle|license|License|LICENSE)", re.I)
    hits = [i + 1 for i, l in enumerate(lines) if rx.search(l)][:25]
    return {"path": path,
            "url": f"https://raw.githubusercontent.com/{slug}/{sha}/{path}",
            "status": "FETCHED", "bytes": len(raw),
            "truncated_for_record": len(raw) > 240000,
            "sha256": hashlib.sha256(raw).hexdigest(), "line_count": len(lines),
            "matched_lines": hits,
            "excerpt": [{"line": i, "text": lines[i - 1][:260]} for i in hits]}


def main():
    data = json.loads(EV.read_text(encoding="utf-8"))
    repos = {r["repo"]: r for r in data["repos"]}
    # iMSTK cutting files
    slug = "Kitware/iMSTK"
    rec = repos[slug]
    sha = rec["commit_sha"]
    paths = tree(slug, sha)
    rec["cut_candidate_paths"] = [p for p in paths if re.search(r"Cutting|Cut", p) and
                                  re.search(r"\.(h|cpp)$", p)][:30]
    picks = [p for p in rec["cut_candidate_paths"]
             if re.search(r"(PbdObjectCutting|CutGeometry|ConstraintCutting|SkeletalCut)", p)][:6]
    rec["pass4_files"] = [grab(slug, sha, p) for p in picks]
    print("iMSTK", rec["cut_candidate_paths"][:12], "picked", picks)
    # Overgrowth source
    slug = "WolfireGames/overgrowth"
    rec = repos[slug]
    sha = rec["commit_sha"]
    paths = tree(slug, sha)
    src = [p for p in paths if p.startswith("Source/")]
    rec["source_file_count"] = len(src)
    rec["source_sample_paths"] = src[:40]
    picks = [p for p in src if re.search(r"(README|COMPILING)", p, re.I)][:1]
    for kw in ("physical", "ragdoll", "ik", "character", "actor"):
        c = [p for p in src if re.search(kw, p, re.I) and p.endswith((".h", ".cpp"))][:1]
        picks += c
    picks = list(dict.fromkeys(picks))[:6]
    rec["pass4_files"] = [grab(slug, sha, p) for p in picks]
    print("Overgrowth src", len(src), "sample", src[:10], "picked", picks)
    EV.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
