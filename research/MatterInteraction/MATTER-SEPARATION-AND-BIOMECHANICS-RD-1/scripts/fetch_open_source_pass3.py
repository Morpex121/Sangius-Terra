#!/usr/bin/env python3
"""Third pass: resolve real SOFA/iMSTK source paths at pinned SHA and cache excerpts."""
import hashlib
import json
import re
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EV = ROOT / "raw" / "open_source_evidence.json"
UA = {"User-Agent": "matter-separation-rd-1-source-audit"}
MORE = {
    "sofa-framework/sofa": [
        "applications/plugins/SofaCarving/src/SofaCarving/CarvingManager.cpp",
        "applications/plugins/SofaCarving/src/SofaCarving/CarvingManager.h",
        "Sofa/GUI/Component/src/sofa/gui/component/performer/InciseAlongPathPerformer.cpp",
        "Sofa/framework/Core/src/sofa/core/topology/TopologyChange.h",
        "Sofa/Component/Topology/Container/Dynamic/src/sofa/component/topology/container/dynamic/TriangleSetGeometryAlgorithms.h",
    ],
    "Kitware/iMSTK": [],
    "CGAL/cgal": [
        "Polygon_mesh_processing/package_info/Polygon_mesh_processing/license.txt",
        "Polygon_mesh_processing/package_info/Polygon_mesh_processing/dependencies",
        "Polygon_mesh_processing/package_info/Polygon_mesh_processing/description.txt",
    ],
}
KEY = re.compile(r"(cut|carv|incise|incis|topolog|fracture|remesh|boolean|license|License|"
                 r"split|intersect|subdivide|removal|element|Physical|PBD|XPBD)", re.I)


def fetch(url):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def main():
    data = json.loads(EV.read_text(encoding="utf-8"))
    repos = {r["repo"]: r for r in data["repos"]}
    # iMSTK: resolve paths from the tree
    slug = "Kitware/iMSTK"
    rec = repos[slug]
    sha_ = rec["commit_sha"]
    req = urllib.request.Request(
        f"https://api.github.com/repos/{slug}/git/trees/{sha_}?recursive=1", headers=UA)
    tree = json.load(urllib.request.urlopen(req, timeout=30))
    paths = [e["path"] for e in tree["tree"] if e.get("type") == "blob"]
    wanted = [p for p in paths if re.search(
        r"(CutGeometry|PbdObjectCutting|PbdModel\.h|XPBD|MeshToMesh|Geometry/Geometry\.h$|"
        r"FemurCutExample|PBDThinTissueCutExample|RenderMaterial|SpatialHash|imstkCut)", p)]
    rec["top_level"] = sorted(set(p.split("/")[0] for p in paths))
    MORE[slug] = wanted[:10]
    for slug, plist in MORE.items():
        rec = repos.get(slug)
        if not rec or not rec.get("commit_sha"):
            continue
        sha_ = rec["commit_sha"]
        out = rec.setdefault("pass3_files", [])
        for path in plist:
            url = f"https://raw.githubusercontent.com/{slug}/{sha_}/{path}"
            try:
                raw = fetch(url)
            except Exception as exc:
                out.append({"path": path, "url": url, "status": "MISSING", "error": str(exc)})
                continue
            text = raw[:240000].decode("utf-8", errors="replace")
            lines = text.splitlines()
            hits = [i + 1 for i, l in enumerate(lines) if KEY.search(l)][:30]
            out.append({
                "path": path, "url": url, "status": "FETCHED", "bytes": len(raw),
                "truncated_for_record": len(raw) > 240000,
                "sha256": hashlib.sha256(raw).hexdigest(), "line_count": len(lines),
                "matched_lines": hits,
                "excerpt": [{"line": i, "text": lines[i - 1][:260]} for i in hits],
            })
        ok = sum(1 for x in out if x["status"] == "FETCHED")
        print(slug, "pass3", ok, "/", len(out))
    EV.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
