#!/usr/bin/env python3
"""Write manifest.json with SHA-256 of every package file (except manifest itself)."""
import datetime
import hashlib
import json
import os

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE_SHA = "edf378e7f6949f5e3a51b5ea863ffaf34461367d"
BRANCH = "terralab/simulation-optimization-rd-2"

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    files = []
    for root, dirs, names in os.walk(BASE):
        dirs[:] = [d for d in dirs if d not in ("__pycache__", ".git")]
        for name in sorted(names):
            if name == "manifest.json" and root == BASE:
                continue
            p = os.path.join(root, name)
            rel = os.path.relpath(p, BASE).replace("\\", "/")
            files.append({"path": rel, "bytes": os.path.getsize(p), "sha256": sha256(p)})
    files.sort(key=lambda x: x["path"])
    with open(os.path.join(BASE, "BENCHMARKS.json"), encoding="utf-8") as f:
        bench = json.load(f)
    with open(os.path.join(BASE, "OPEN-BLOCKERS.json"), encoding="utf-8") as f:
        blockers = json.load(f)
    manifest = {
        "schema": "SIMULATION-OPTIMIZATION-RD-2-MANIFEST-1",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "base_sha": BASE_SHA,
        "branch": BRANCH,
        "package_dir": "Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2",
        "production_source_modified": False,
        "status": {
            "cpu_rd": "PASS",
            "ue_integration": "NOT_RUN",
            "gpu_rhi": "NOT_RUN",
            "production_readiness": "PARTIAL",
            "independent_review": "BLOCKED_REVIEW",
        },
        "tests": {
            "golden_brute_density_bitwise": bench["golden_brute_parity"]["density_fields_bitwise"],
            "golden_brute_forces_bitwise": bench["golden_brute_parity"]["forces_fields_bitwise"],
            "static_layouts_parity_all": all(r["parity"] for grp in bench["static_layouts"].values() for r in grp.values()),
            "dynamic_scenarios_parity_all": all(r["parity"] for grp in bench["dynamic_scenarios"].values() for r in grp.values()),
            "mutation_total": bench["mutation_summary"]["total_mutants"],
            "mutation_detected": bench["mutation_summary"]["detected"],
            "mutation_all_detected": bench["mutation_summary"]["all_detected"],
            "controls_pass": bench["mutation_summary"]["controls_pass"],
        },
        "deliverables": {
            "report_en": "REPORT.md",
            "report_ru": "REPORT-RU.md",
            "baseline": "BASELINE.md",
            "algorithm_matrix": "ALGORITHM-MATRIX.md",
            "reference_map": "REFERENCE-MAP.md",
            "benchmarks_json": "BENCHMARKS.json",
            "benchmarks_csv": "BENCHMARKS.csv",
            "physical_contracts": "PHYSICAL-CONTRACTS.md",
            "cross_system_profile": "CROSS-SYSTEM-PROFILE.md",
            "open_blockers": "OPEN-BLOCKERS.json",
            "integration_handoff": "INTEGRATION-HANDOFF.md",
            "reproduce": "REPRODUCE.md",
            "tests": "tests/test_package.py",
            "prototype_sources": [
                "tools/sph_math.hpp", "tools/sph_baseline.hpp", "tools/sph_csr.hpp",
                "tools/sph_verlet.hpp", "tools/sph_scenarios.hpp",
                "tools/sph_opt_bench.cpp", "tools/sph_mutations.cpp",
                "tools/analyze_bench.py", "tools/make_manifest.py",
            ],
            "evidence": [
                "evidence/sph-opt-raw.ndjson", "evidence/sph-mutations-raw.ndjson",
                "evidence/analysis-summary.json",
            ],
        },
        "artifacts": {
            "raw_bench_ndjson_sha256": bench["raw_files"]["bench_ndjson_sha256"],
            "raw_mutations_ndjson_sha256": bench["raw_files"]["mutations_ndjson_sha256"],
            "hardware": bench["meta"],
        },
        "overall_verdicts": {
            "C1_C2_csr_half_pairs": "ADOPT_WITH_CONDITIONS",
            "C3_verlet_skin": "ADOPT_WITH_CONDITIONS",
            "refresh_contacts_stamp_dedup": "DEFER",
            "simload_governor_p95_scratch": "DEFER",
            "matter_interaction_cvg": "DEFER",
            "sms_continuum": "DEFER_UNTIL_PHYSICS",
            "gpu_simd": "DEFER_NOT_RUN",
            "central_manager": "REJECT",
            "existing_simload_shard_zone_thermal": "ALREADY_IMPLEMENTED",
        },
        "open_blockers_count": len(blockers.get("blockers", [])),
        "files": files,
    }
    with open(os.path.join(BASE, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    print(f"manifest.json: {len(files)} files, base={BASE_SHA}")

if __name__ == "__main__":
    main()
