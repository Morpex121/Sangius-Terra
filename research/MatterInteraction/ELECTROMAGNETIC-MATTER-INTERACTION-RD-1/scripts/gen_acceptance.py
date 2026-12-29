"""Generate ACCEPTANCE_MATRIX.json from raw outputs (no manual number copying)."""
from __future__ import annotations
import json
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent


def main():
    raw = json.loads((PKG / "raw" / "experiment_results.json").read_text(encoding="utf-8"))
    mutants = json.loads((PKG / "raw" / "mutants.json").read_text(encoding="utf-8"))
    neg = json.loads((PKG / "raw" / "negative_controls.json").read_text(encoding="utf-8"))
    bench = json.loads((PKG / "raw" / "benchmarks.json").read_text(encoding="utf-8"))
    exps = []
    for e in raw["experiments"]:
        checks = e["checks"]
        exps.append({
            "id": e["id"], "status": e["status"],
            "checks_total": len(checks),
            "checks_passed": sum(1 for c in checks if c["ok"]),
            "failed_checks": [c["name"] for c in checks if not c["ok"]],
            "evidence": "raw/experiment_results.json#" + e["id"],
            "metrics_excerpt_keys": sorted(list(e.get("metrics", {}).keys()))[:12],
        })
    out = {
        "id": "ELECTROMAGNETIC-MATTER-INTERACTION-RD-1",
        "base_sha": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "spec": "SPEC.json (frozen; corrections documented in CHANGELOG.md, thresholds not weakened)",
        "statuses": {
            "SOURCE_VERIFIED": "PARTIAL",
            "CPU_EXPERIMENT_VERIFIED_SCOPED": "PASS",
            "PASS_STATIC": "PASS_SEE_raw/verify_output.json",
            "NATIVE_SOURCE_CANDIDATE_UNVERIFIED": True,
            "BUILD": "NOT_RUN",
            "TEST_EXECUTION_CPP": "NOT_RUN",
            "UE_NOT_RUN": True,
            "GPU_NOT_MEASURED": True,
            "RUNTIME_NOT_RUN": True,
            "PRODUCTION_ACCEPTANCE": False,
            "INDEPENDENT_REVIEW_PENDING": True,
        },
        "summary": {
            "experiments_total": len(exps),
            "experiments_pass": sum(1 for e in exps if e["status"] == "PASS"),
            "experiments_fail": sum(1 for e in exps if e["status"] == "FAIL"),
            "checks_total": sum(e["checks_total"] for e in exps),
            "checks_passed": sum(e["checks_passed"] for e in exps),
            "mutants_total": mutants["total"],
            "mutants_killed": mutants["killed"],
            "negative_controls_total": neg["total"],
            "negative_controls_ok": neg["ok"],
            "benchmark_blocks": len(bench["benchmarks"]),
            "benchmark_error": bench["error"],
        },
        "experiments": exps,
        "explicit_not_run_open_deferred": {
            "E05e_nonlinear_BH": "NOT_RUN (no validated B-H data; negative controls reject invalid curves)",
            "E10_plasma_realism": "GAMEPLAY_ABSTRACT only; PIC/realistic lightning NOT_RUN",
            "E11_full_MHD": "DEFERRED; low-Rm Hartmann verified only; DFSPH/REST adapter not implemented",
            "E12_FDTD_production": "DEFERRED; 1D reference verified; optics not simulated for alpha",
            "GPU": "NOT_MEASURED (HLSL source-only candidates)",
            "CPP": "BUILD=NOT_RUN, TEST_EXECUTION_CPP=NOT_RUN",
            "UE": "UE_NOT_RUN, RUNTIME_NOT_RUN",
            "external_source_exact_commits": "UNKNOWN for all (HTTP 403/not audited); licenses verified for 5 projects by raw text/metadata; no code copied",
            "production_known_limitations": "preserved and not closed (see OPEN_BLOCKERS.json OB-07)",
        },
        "criteria_provenance": "SPEC.json frozen 2026-12-24; pre-commit corrections in CHANGELOG.md; raw/ is first committed acceptance run",
        "mutant_kill_matrix": [
            {"id": m["id"], "exp": m["target_experiment"], "flag": m["flag"], "killed": m["killed"],
             "failing_checks": m["failing_checks"]}
            for m in mutants["mutants"]
        ],
        "negative_controls": [
            {"name": c["name"], "expected": c["expected"], "got": c["got"], "ok": c["ok"]}
            for c in neg["controls"]
        ],
    }
    (PKG / "ACCEPTANCE_MATRIX.json").write_text(
        json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print("ACCEPTANCE_MATRIX.json written", out["summary"])


if __name__ == "__main__":
    main()
