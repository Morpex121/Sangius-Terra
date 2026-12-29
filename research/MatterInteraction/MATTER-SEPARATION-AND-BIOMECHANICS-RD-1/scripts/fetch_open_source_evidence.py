#!/usr/bin/env python3
"""Fetch read-only public GitHub evidence for Gate B.

Saves repo metadata, resolved commit SHA, selected source file excerpts with
line numbers and SHA-256 into raw/open_source_evidence.json.  Network is only
needed to regenerate this file; the cached raw JSON is the provenance record.
No repository code is copied into src/.
"""
import hashlib
import json
import re
import sys
import urllib.request
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "raw" / "open_source_evidence.json"
UA = {"User-Agent": "matter-separation-rd-1-source-audit"}

REPOS = [
    ("sofa-framework/sofa", r"(cut|carv|incis|topolog|fracture|remesher|Carving|Cutting)"),
    ("Kitware/iMSTK", r"(cut|Cut|Geometry|Pbd|PBD|Xpbd|XPBD|Embedding|Mapping|Collision)"),
    ("febiosoftware/FEBio", r"(neo|Neo|hyper|Hyper|anisotropic|Anisotropic|fiber|Fiber|fracture|cohesive)"),
    ("opensim-org/opensim-core", r"(Joint|Muscle|Coordinate|PathActuator|Body)"),
    ("projectchrono/chrono", r"(ChLink|ChContact|ChDeformable|ChElement|fea)"),
    ("WolfireGames/overgrowth", r"(LICENSE|README|Source/|Game/|IK|ragdoll|Ragdoll|Physical)"),
    ("CleverRaven/Cataclysm-DDA", r"(src/bodypart|src/character\.(cpp|h)|LICENSE|limb|bleed)"),
    ("CGAL/cgal", r"(LICENSE|Polygon_mesh_processing/.*(boolean|corefine|remesh|clip)|Robust|packages/.*LICENSE)"),
    ("libigl/libigl", r"(LICENSE|include/igl/.*(boolean|tet|remesh|predicates|ambient)\.h)"),
    ("geometry-central/geometry-central", r"(LICENSE|src/surface/.*(cut|remesh|boolean)|src/mesh/.*(mutation|io))"),
    ("elalish/manifold", r"(LICENSE|src/.*(boolean|manifold|cut|sort)\.(cpp|h))"),
]

MAX_FILES_PER_REPO = 6
MAX_FILE_BYTES = 180_000


def get(url, raw=False):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=30) as r:
        data = r.read()
    return data if raw else json.loads(data.decode("utf-8"))


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    result = {"schema": "open_source_evidence.v1", "repos": []}
    for slug, pat in REPOS:
        rec = {"repo": slug, "url": f"https://github.com/{slug}", "status": "UNVERIFIED"}
        try:
            meta = get(f"https://api.github.com/repos/{slug}")
            branch = meta["default_branch"]
            commit = get(f"https://api.github.com/repos/{slug}/commits/{branch}")
            sha_ = commit["sha"]
            rec.update({
                "default_branch": branch,
                "commit_sha": sha_,
                "commit_date": commit["commit"]["committer"]["date"],
                "api_license": (meta.get("license") or {}).get("spdx_id"),
                "status": "SOURCE_VERIFIED",
            })
            tree = get(f"https://api.github.com/repos/{slug}/git/trees/{sha_}?recursive=1")
            paths = [e["path"] for e in tree.get("tree", []) if e.get("type") == "blob"]
            rec["tree_truncated"] = bool(tree.get("truncated"))
            rec["tree_paths_scanned"] = len(paths)
            rx = re.compile(pat)
            cand = [p for p in paths if rx.search(p)]
            priority = sorted(cand, key=lambda p: (
                0 if re.search(r"LICENSE|COPYING", p, re.I) else
                1 if re.search(r"README", p, re.I) else 2,
                len(p)))[:MAX_FILES_PER_REPO]
            files = []
            for path in priority:
                raw_url = f"https://raw.githubusercontent.com/{slug}/{sha_}/{path}"
                try:
                    data = get(raw_url, raw=True)
                except Exception as exc:  # noqa
                    files.append({"path": path, "error": str(exc)})
                    continue
                text = data[:MAX_FILE_BYTES].decode("utf-8", errors="replace")
                lines = text.splitlines()
                key_rx = re.compile(
                    r"(cut|carv|incis|fracture|topolog|remesh|boolean|cuttable|"
                    r"NeoHook|neo_hook|anisotrop|cohesive|license|License|LICENSE|"
                    r"Copyright|joint|muscle|contact|deform|XPBD|Pbd|voxel|"
                    r"bodypart|limb|structure|element)", re.I)
                hits = [i + 1 for i, l in enumerate(lines) if key_rx.search(l)][:25]
                files.append({
                    "path": path,
                    "raw_url": raw_url,
                    "bytes": len(data),
                    "truncated_for_record": len(data) > MAX_FILE_BYTES,
                    "sha256": sha(data),
                    "line_count": len(lines),
                    "matched_lines": hits,
                    "excerpt": [{"line": i, "text": lines[i - 1][:240]} for i in hits],
                })
            rec["files"] = files
        except Exception as exc:  # noqa
            rec["error"] = str(exc)
        result["repos"].append(rec)
        print(f"{rec['repo']}: {rec['status']} {rec.get('commit_sha','')[:12]} files={len(rec.get('files',[]))}")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(result, indent=1, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print("WROTE", OUT)


if __name__ == "__main__":
    sys.exit(main())
