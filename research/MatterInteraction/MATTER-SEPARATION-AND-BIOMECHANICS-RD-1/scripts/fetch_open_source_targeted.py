#!/usr/bin/env python3
"""Second pass: fetch targeted algorithm source files by raw URL at the pinned SHA.

raw.githubusercontent.com is not API-rate-limited.  Paths that do not exist are
recorded as missing and a small fallback list is tried.
"""
import hashlib
import json
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EV = ROOT / "raw" / "open_source_evidence.json"
UA = {"User-Agent": "matter-separation-rd-1-source-audit"}

TARGETS = {
    "sofa-framework/sofa": [
        "applications/plugins/SofaCarving/src/sofa/carving/SofaCarving.h",
        "applications/plugins/SofaCarving/CMakeLists.txt",
        "examples/Demos/TriangleSurfaceCutting.scn",
        "Sofa/framework/Topology/src/sofa/topology/TopologyChangeListener.h",
        "Sofa/framework/Topology/src/sofa/topology/TopologyHandler.h",
        "Sofa/framework/Config/CMakeLists.txt",
    ],
    "Kitware/iMSTK": [
        "iMSTK/Geometry/CutGeometry.h",
        "iMSTK/Geometry/Geometry.h",
        "iMSTK/Modeling/PbdModel.h",
        "iMSTK/Modeling/XPBDModel.h",
        "iMSTK/Geometry/MeshToMeshMap.h",
        "iMSTK/Collision/CollisionDetectionAlgorithm.h",
        "Docs/Cutting.md",
        "LICENSE",
    ],
    "febiosoftware/FEBio": [
        "FEBioMech/FENeoHookean.h",
        "FEBioMech/FENeoHookean.cpp",
        "FEBioMech/FEFiberPow.h",
        "FEBioMech/FEMaterial.h",
        "FEBioMech/FECohesiveInterface.h",
        "FEBioMech/FEContactInterface.h",
        "LICENSE",
    ],
    "opensim-org/opensim-core": [
        "OpenSim/Simulation/Model/Muscle.h",
        "OpenSim/Simulation/Model/PathActuator.h",
        "OpenSim/Simulation/SimbodyEngine/Joint.h",
        "OpenSim/Simulation/Model/Model.h",
        "LICENSE",
    ],
    "projectchrono/chrono": [
        "src/chrono/physics/ChLinkLock.h",
        "src/chrono/physics/ChContactContainer.h",
        "src/chrono/fea/ChElementCableANCF.h",
        "src/chrono/fea/ChElementHexaCorot_8.h",
        "src/chrono/fea/ChMesh.h",
        "LICENSE",
    ],
    "WolfireGames/overgrowth": [
        "README.md",
        "LICENSE",
    ],
    "CleverRaven/Cataclysm-DDA": [
        "src/bodypart.h",
        "src/bodypart.cpp",
        "LICENSE.txt",
    ],
    "CGAL/cgal": [
        "Polygon_mesh_processing/include/CGAL/Polygon_mesh_processing/corefinement.h",
        "Polygon_mesh_processing/include/CGAL/Polygon_mesh_processing/clip.h",
        "Polygon_mesh_processing/include/CGAL/Polygon_mesh_processing/remesh.h",
        "Polygon_mesh_processing/package_info/Polygon_mesh_processing/license.txt",
        "Installation/LICENSE",
        "LICENSES/GPL-3.0-or-later.txt",
        "LICENSES/LGPL-3.0-or-later.txt",
    ],
    "libigl/libigl": [
        "include/igl/copyleft/cgal/mesh_boolean.h",
        "include/igl/copyleft/cgal/mesh_boolean.cpp",
        "include/igl/boolean/mesh_boolean.h",
        "LICENSE.MPL2",
        "LICENSE.GPL",
    ],
    "elalish/manifold": [
        "src/manifold.cpp",
        "src/boolean3.cpp",
        "src/impl.h",
        "LICENSE",
    ],
}

KEY = ("cut", "carv", "incis", "fracture", "topolog", "remesh", "boolean", "cuttable",
       "NeoHook", "neo_hook", "anisotrop", "cohesive", "license", "License", "LICENSE",
       "Copyright", "joint", "muscle", "contact", "deform", "XPBD", "Pbd", "voxel",
       "bodypart", "limb", "structure", "element", "embedding", "mapping", "predicate")


def fetch(url):
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def main():
    data = json.loads(EV.read_text(encoding="utf-8"))
    by = {r["repo"]: r for r in data["repos"]}
    for slug, paths in TARGETS.items():
        rec = by.get(slug)
        if not rec or not rec.get("commit_sha"):
            continue
        sha_ = rec["commit_sha"]
        out = []
        for path in paths:
            url = f"https://raw.githubusercontent.com/{slug}/{sha_}/{path}"
            try:
                raw = fetch(url)
            except Exception as exc:
                out.append({"path": path, "url": url, "status": "MISSING", "error": str(exc)})
                continue
            text = raw[:220000].decode("utf-8", errors="replace")
            lines = text.splitlines()
            hits = [i + 1 for i, l in enumerate(lines)
                    if any(k.lower() in l.lower() for k in KEY)][:30]
            out.append({
                "path": path, "url": url, "status": "FETCHED", "bytes": len(raw),
                "truncated_for_record": len(raw) > 220000,
                "sha256": hashlib.sha256(raw).hexdigest(), "line_count": len(lines),
                "matched_lines": hits,
                "excerpt": [{"line": i, "text": lines[i - 1][:260]} for i in hits],
            })
        rec["targeted_files"] = out
        ok = sum(1 for x in out if x["status"] == "FETCHED")
        print(slug, "targeted", ok, "/", len(out))
    EV.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
