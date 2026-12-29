#!/usr/bin/env python3
"""Write manifest.json with SHA-256 of every package file (except manifest itself)."""
import datetime, hashlib, json, os

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE_SHA = "edf378e7f6949f5e3a51b5ea863ffaf34461367d"
BRANCH = "terralab/sparse-field-final-rd-1"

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
            sz = os.path.getsize(p); total += sz
            files.append({"path": rel, "bytes": sz, "sha256": sha256(p)})
    files.sort(key=lambda x: x["path"])
    with open(os.path.join(BASE, "BENCHMARKS.json"), encoding="utf-8") as f:
        bench = json.load(f)
    with open(os.path.join(BASE, "OPEN-BLOCKERS.json"), encoding="utf-8") as f:
        blockers = json.load(f)
    manifest = {
        "schema": "SPARSE-FIELD-FINAL-RD-1-MANIFEST-1",
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "base_sha": BASE_SHA,
        "branch": BRANCH,
        "package_dir": "Game/docs/R&D/SPARSE-FIELD-FINAL-RD-1",
        "production_source_modified": False,
        "package_bytes": total,
        "status": {
            "cpu_rd": "PASS_WITH_CONDITIONS_AND_RECORDED_NEGATIVES",
            "ue_integration": "NOT_RUN",
            "gpu_rhi": "NOT_RUN",
            "production_readiness": "PARTIAL",
            "independent_review": "BLOCKED_REVIEW",
            "review_ready_status": "BLOCKED_REVIEW",
        },
        "not_run": ["UE_UBT_EDITOR", "RHI_PIE", "GPU_COMPUTE", "VRAM_MEASURE", "INDEPENDENT_REVIEW"],
        "tests": {
            "result_rows": len(bench["results"]),
            "mutation_summary": bench["mutation_summary"],
            "acceptance_summary": {k: v.get("pass", v.get("pass_correctness_order")) for k, v in bench["acceptance"].items()},
            "solver_notes": bench["acceptance"].get("S6_elliptic", {}).get("note", ""),
        },
        "deliverables": {
            "report_ru": "REPORT-RU.md", "report_en": "REPORT.md",
            "baseline": "BASELINE.md", "acceptance": "ACCEPTANCE.md",
            "algorithm_matrix": "ALGORITHM-MATRIX.md", "reference_map": "REFERENCE-MAP.md",
            "physical_contracts": "PHYSICAL-CONTRACTS.md", "mutation_results": "MUTATION-RESULTS.md",
            "open_blockers": "OPEN-BLOCKERS.json", "integration_handoff": "INTEGRATION-HANDOFF.md",
            "final_handoff": "FINAL-RD-INTEGRATION-HANDOFF.md", "codex_prompt": "CODEX-INTEGRATION-PROMPT.txt",
            "benchmarks_json": "BENCHMARKS.json", "benchmarks_csv": "BENCHMARKS.csv",
            "reproduce": "REPRODUCE.md", "manifest": "manifest.json", "tests": "tests/test_package.py",
            "prototype_sources": [
                "tools/common.hpp", "tools/event_queue.hpp", "tools/report.hpp", "tools/exp_common.hpp",
                "tools/sparse2d.hpp", "tools/adaptive1d.hpp", "tools/elliptic.hpp", "tools/sparse_snapshot.hpp",
                "tools/exp_sparse.hpp", "tools/exp_adaptive.hpp", "tools/exp_elliptic.hpp",
                "tools/exp_time_adverse.hpp", "tools/sparse_bench.cpp", "tools/sparse_mutations.cpp",
                "tools/analyze_bench.py", "tools/make_mutation_doc.py", "tools/make_manifest.py",
            ],
            "evidence": ["evidence/bench-raw.ndjson", "evidence/mutations-raw.ndjson", "evidence/analysis-summary.json"],
        },
        "raw_hashes": bench["raw_files"],
        "hardware": bench["meta"],
        "candidate_verdicts": {
            "exact_remainder_FLedger": "ADOPT_WITH_CONDITIONS",
            "sph_c1_c2_csr_half_pairs": "ADOPT_WITH_CONDITIONS",
            "sph_c3_verlet_skin": "ADOPT_WITH_CONDITIONS",
            "bounded_queue_generation_snapshot_event_tail": "ADOPT_WITH_CONDITIONS_PATTERN_PRODUCTION_DEFER",
            "fixed_multirate_and_sleep_wake": "ADOPT_WITH_CONDITIONS_OR_DEFER",
            "sparse_tiled_fields": "ADOPT_WITH_CONDITIONS_OR_DEFER",
            "adaptive_1d_refinement": "DEFER",
            "elliptic_cg_reference": "ADOPT_WITH_CONDITIONS",
            "elliptic_mg_production": "DEFER",
            "existing_simload_zonedisk_thermal_watersph": "ALREADY_IMPLEMENTED",
            "refreshcontacts_simload_p95_matter_cvg": "DEFER",
            "sms_continuum_gpu_rhi_new_manager": "REJECT_OR_DEFER_OR_NOT_RUN",
            "ready_for_review": "BLOCKED_REVIEW",
        },
        "open_blockers_count": len(blockers.get("blockers", [])),
        "files": files,
    }
    with open(os.path.join(BASE, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2); f.write("\n")
    print(f"manifest.json: {len(files)} files, {total} bytes, base={BASE_SHA}")

if __name__ == "__main__":
    main()
