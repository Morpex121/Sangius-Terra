"""Standalone bounded technology comparison/probe script for SPF-MATTER-SEPARATION-1.

Runs the pure-Python (stdlib only) technology scout:
- exact rational (fractions.Fraction) cube-cut oracle probe,
- disconnected multi-component union-find + per-component plane clip/cap probe,
- signed-tetrahedra mass/inertia probe vs analytic cube,
- bounded convex plane-cut benchmarks (prism 4/16/64 sides, warmup/repeats,
  median/p95 wall ms, approximate Python tracemalloc peak),
- external dependency availability check (no installs, no imports of missing code).

External backends (Manifold/CGAL/OpenVDB/Shewchuk code) are recorded as
NOT_MEASURED/BLOCKED in the matrix; this script does not download or install any
dependency and does not claim UE speedup (UE_SPEEDUP=NOT_MEASURED).
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))

from spf.matter_separation import run_technology_scout  # noqa: E402


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", default="", help="optional path to write the scout JSON")
    parser.add_argument("--compact", action="store_true", help="print compact summary only")
    args = parser.parse_args()

    scout = run_technology_scout()
    if args.out:
        out_path = Path(args.out)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(json.dumps(scout, indent=2, sort_keys=True), encoding="utf-8")

    if args.compact:
        summary = {
            "status": scout["status"],
            "probes_executed": scout["probes_executed"],
            "probes_blocked_or_not_measured": scout["probes_blocked_or_not_measured"],
            "external_dependencies_added": scout["external_dependencies_added"],
            "dependency_availability": scout["dependency_availability"],
            "GENERAL_MESH_BACKEND": scout["GENERAL_MESH_BACKEND"],
            "UE_SPEEDUP": scout["UE_SPEEDUP"],
            "benchmarks": [
                {k: b[k] for k in (
                    "fixture", "input_vertices", "input_faces", "status",
                    "wall_ms_median", "wall_ms_p95", "peak_python_tracemalloc_bytes_approx",
                )}
                for b in scout["benchmarks"]
            ],
            "matrix": [
                {"candidate": row["candidate"], "status": row["status"], "dependencies_license": row["dependencies_license"]}
                for row in scout["technology_matrix"]
            ],
        }
        print(json.dumps(summary, indent=2, sort_keys=True))
    else:
        print(json.dumps(scout, indent=2, sort_keys=True))

    ok = (
        scout["status"] == "EXECUTED"
        and scout["rational_oracle_probe"]["status"] == "EXECUTED"
        and scout["component_probe"]["status"] == "EXECUTED"
        and scout["mirtich_style_probe"]["status"] == "EXECUTED"
        and scout["external_dependencies_added"] == []
        and scout["UE_SPEEDUP"] == "NOT_MEASURED"
        and len(scout["technology_matrix"]) >= 7
    )
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
