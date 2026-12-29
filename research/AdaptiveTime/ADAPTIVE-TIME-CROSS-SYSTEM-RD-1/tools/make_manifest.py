#!/usr/bin/env python3
"""Write manifest.json with SHA-256 of every package file (except manifest itself)."""
import datetime
import hashlib
import json
import os

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE_SHA = "edf378e7f6949f5e3a51b5ea863ffaf34461367d"
BRANCH = "terralab/adaptive-time-cross-system-rd-1"

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    files = []
    total = 0
    for root, dirs, names in os.walk(BASE):
        dirs[:] = [d for d in dirs if d not in ("__pycache__", ".git")]
        for name in sorted(names):
            if name == "manifest.json" and root == BASE:
                continue
            p = os.path.join(root, name)
            rel = os.path.relpath(p, BASE).replace("\\", "/")
            sz = os.path.getsize(p)
            total += sz
            files.append({"path": rel, "bytes": sz, "sha256": sha256(p)})
    files.sort(key=lambda x: x["path"])
    with open(os.path.join(BASE, "BENCHMARKS.json"), encoding="utf-8") as f:
        bench = json.load(f)
    with open(os.path.join(BASE, "OPEN-BLOCKERS.json"), encoding="utf-8") as f:
        blockers = json.load(f)
    manifest = {
        "schema": "ADAPTIVE-TIME-CROSS-SYSTEM-RD-1-MANIFEST-1",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "base_sha": BASE_SHA,
        "branch": BRANCH,
        "package_dir": "Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1",
        "production_source_modified": False,
        "package_bytes": total,
        "status": {
            "cpu_rd": "PASS_WITH_RECORDED_NEGATIVES",
            "ue_integration": "NOT_RUN",
            "gpu_rhi": "NOT_RUN",
            "production_readiness": "PARTIAL",
            "independent_review": "BLOCKED_REVIEW",
        },
        "tests": {
            "result_rows": len(bench["results"]),
            "mutation_summary": bench["mutation_summary"],
            "acceptance_summary": {k: v.get("pass", v.get("pass_l2_linear")) for k, v in bench["acceptance"].items()},
            "acceptance_e3_energy_drift_clause": bench["acceptance"]["A5_E3_accuracy"]["pass_energy_bounded"],
            "acceptance_e10_fallback": bench["acceptance"]["A13_E10_adverse"]["pass_fallback"],
        },
        "deliverables": {
            "report_ru": "REPORT-RU.md",
            "report_en": "REPORT.md",
            "baseline": "BASELINE.md",
            "acceptance": "ACCEPTANCE.md",
            "algorithm_matrix": "ALGORITHM-MATRIX.md",
            "time_contracts": "TIME-CONTRACTS.md",
            "cross_system_profile": "CROSS-SYSTEM-PROFILE.md",
            "physical_contracts": "PHYSICAL-CONTRACTS.md",
            "reference_map": "REFERENCE-MAP.md",
            "test_matrix": "TEST-MATRIX.md",
            "open_blockers": "OPEN-BLOCKERS.json",
            "integration_handoff": "INTEGRATION-HANDOFF.md",
            "benchmarks_json": "BENCHMARKS.json",
            "benchmarks_csv": "BENCHMARKS.csv",
            "reproduce": "REPRODUCE.md",
            "manifest": "manifest.json",
            "tests": "tests/test_package.py",
            "prototype_sources": [
                "tools/common.hpp", "tools/event_queue.hpp", "tools/grid_stepper.hpp",
                "tools/thermal_model.hpp", "tools/wave_model.hpp", "tools/reaction_model.hpp",
                "tools/controllers.hpp", "tools/remote_store.hpp", "tools/exp_thermal.hpp",
                "tools/exp_wave.hpp", "tools/exp_reaction.hpp", "tools/exp_queue.hpp",
                "tools/exp_combined.hpp", "tools/bench_report.hpp", "tools/adaptive_bench.cpp",
                "tools/adaptive_mutations.cpp", "tools/analyze_bench.py", "tools/make_manifest.py",
            ],
            "evidence": [
                "evidence/bench-raw.ndjson", "evidence/mutations-raw.ndjson",
                "evidence/analysis-summary.json",
            ],
        },
        "raw_hashes": bench["raw_files"],
        "hardware": bench["meta"],
        "overall_verdicts": {
            "fixed_multirate_integer_multiple": "ADOPT_WITH_CONDITIONS",
            "adaptive_event_sleep_wake_hysteresis": "ADOPT_WITH_CONDITIONS",
            "bounded_event_queue_coalescing_generation_snapshot": "ADOPT_WITH_CONDITIONS",
            "temporal_clock_remainder": "ADOPT_WITH_CONDITIONS",
            "e3_wave_quadratic_energy": "DEFER_FAIL_RECORDED",
            "e2_adaptive_small_n": "DEFER_NEGATIVE",
            "e10_churn_without_fallback": "DEFER_NEGATIVE",
            "existing_simload_sph_sleep_zonedisk_thermal": "ALREADY_IMPLEMENTED",
            "refreshcontacts_simload_p95_matter_cvg": "DEFER",
            "sms_adaptive_gpu_simd": "DEFER_REJECT_NOT_RUN",
            "new_central_manager": "REJECT",
        },
        "open_blockers_count": len(blockers.get("blockers", [])),
        "files": files,
    }
    with open(os.path.join(BASE, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    print(f"manifest.json: {len(files)} files, {total} bytes, base={BASE_SHA}")

if __name__ == "__main__":
    main()
