"""Build ACCEPTANCE_MATRIX.json and OPEN_BLOCKERS.json from raw results."""
from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RAW = ROOT / "results" / "raw"


def load(name):
    return json.loads((RAW / name).read_text(encoding="utf-8"))


def main() -> int:
    e1 = load("E1_affine.json")
    e2 = load("E2_beam.json")
    e3 = load("E3_fracture_gc.json")
    e4 = load("E4_impact.json")
    e5 = load("E5_fragments_lifecycle.json")
    e6 = load("E6_connectivity.json")
    e7 = load("E7_cost_scaling.json")
    tests = load("tests.json")
    mut = load("mutations.json")
    gate_c_status = "FAIL" if (e1["status"] != "PASS" or e2["status"] != "PASS" or e3["status"] != "PASS" or e4["status"] != "PASS" or e5["status"] != "PASS" or e6["status"] != "PASS") else "PASS"
    matrix = {
        "package": "STRUCTURAL-REFERENCE-RD-1",
        "baseline_sha": "edf378e7f6949f5e3a51b5ea863ffaf34461367d",
        "branch": "terralab/structural-reference-rd-1",
        "overall_status": "RD_COMPLETE_SCOPED_FAIL_PRESERVED_REVIEW_PENDING",
        "independent_review": "REVIEW_PENDING",
        "production_acceptance": "NONE (offline tests are not production acceptance)",
        "gates": [
            {
                "gate": "A_sources_license_project_map",
                "status": "PASS",
                "evidence": ["SOURCE_MAP.md", "LICENSE_MATRIX.md"],
                "notes": "RigsOfRods/CortexCommand SOURCE_VERIFIED at pinned commits; BeamNG/Teardown DOCUMENTED official docs; closed internals UNKNOWN; licenses GPL-3.0/AGPL-3.0/proprietary; no code copied; project interfaces read-only mapped",
            },
            {
                "gate": "B_spec_freeze",
                "status": "PASS",
                "evidence": ["SPEC.md", "SPEC.json", "results/raw/E4_v1_verlet_diagnostic.json"],
                "notes": "V1 frozen at commit 3adc308a158e4ea2dce22be4123a2154ce614af8 before src/results; V2 changelog commit ceb71d2e... changes E4 no-damping integrator to Yoshida composition, criteria unchanged, V1 diagnostic preserved",
            },
            {
                "gate": "C_experiments",
                "status": gate_c_status,
                "evidence": ["results/raw/E1_affine.json", "results/raw/E2_beam.json", "results/raw/E3_fracture_gc.json", "results/raw/E4_impact.json", "results/raw/E5_fragments_lifecycle.json", "results/raw/E6_connectivity.json", "results/raw/E7_cost_scaling.json", "results/summary.csv"],
                "notes": "E1/E2/E4/E5/E6 correctness PASS; E7 MEASURED; E3 FAIL preserved (LAT mechanism, FEM limit-point/snap; no objective Gc demonstrated)",
            },
            {
                "gate": "D_integration_mapping",
                "status": "PASS",
                "evidence": ["INTEGRATION_HANDOFF.md", "SOURCE_MAP.md"],
                "notes": "proposal only; no production changes; ownership/lifecycle/rollback/blockers explicit",
            },
            {
                "gate": "E_handoff",
                "status": "PASS_LOCAL_REVIEW_PENDING",
                "evidence": ["REPORT.md", "manifest.json", "results/raw/tests.json", "results/raw/mutations.json", "ACCEPTANCE_MATRIX.json", "OPEN_BLOCKERS.json", "INTEGRATION_HANDOFF.md", "SOURCE_MAP.md", "LICENSE_MATRIX.md"],
                "notes": "manifest canonical LF hashes verified by tools/verify_manifest.py; 9/9 real-code mutations caught; independent review pending; no self-acceptance",
            },
        ],
        "experiments": {
            "E1_affine_patch": {"status": e1["status"], "criteria": e1["criteria"], "models": {k: {"verdict": v["verdict"], "stress_rel_error": v["stress_rel_error"], "displacement_rel_error": v["displacement_rel_error"]} for k, v in e1["models"].items()}},
            "E2_beam_cantilever": {"status": e2["status"], "oracle_Timoshenko_m": e2["oracle"]["Timoshenko_m"], "models": {k: {"verdict": v["verdict"], "finest_rel_error": v["finest_rel_error"], "coarsest_rel_error": v["coarsest_rel_error"]} for k, v in e2["models"].items()}},
            "E3_fracture_gc": {
                "status": e3["status"], "Gc_J_m2": e3["Gc_J_m2"], "A_nominal_m2": e3["A_nominal_m2"],
                "lattice": {"verdict": e3["lattice"]["verdict"], "spread_rel": e3["lattice"]["spread_rel"], "mean_dev_rel": e3["lattice"]["mean_dev_rel"], "G_f_over_Gc": [s["G_f_over_Gc"] for s in e3["lattice"]["series"]], "through_all": e3["lattice"]["through_all"]},
                "fem_crack_band": {"verdict": e3["fem_crack_band"]["verdict"], "spread_rel": e3["fem_crack_band"]["spread_rel"], "mean_dev_rel": e3["fem_crack_band"]["mean_dev_rel"], "G_f_over_Gc": [s["G_f_over_Gc"] for s in e3["fem_crack_band"]["series"]], "through_all": e3["fem_crack_band"]["through_all"]},
            },
            "E4_impact": {"status": e4["status"], "baseline": {k: e4["baseline_brittle"][k] for k in ("bonds_broken", "fragments", "closure_rel", "E_frac_J", "momentum_rel_error")}, "refinement_half_closure": e4["refinement_dt_half"]["closure_rel"], "refinement_quarter_closure": e4["refinement_dt_quarter"]["closure_rel"], "ductile_E_plast_J": e4["ductile_quarter"]["E_plast_J"], "ductile_closure": e4["ductile_quarter"]["closure_rel"], "damped_E_damp_J": e4["damped_baseline"]["E_damp_J"]},
            "E5_fragments_lifecycle": {"status": e5["status"], "checks": e5["checks"], "n_fragments": e5["conservation"]["n_fragments"], "mass_rel_error": e5["conservation"]["mass_rel_error"], "p_rel_error": e5["conservation"]["p_rel_error"], "L_rel_error": e5["conservation"]["L_rel_error"], "collision_KE_loss_rel_error": e5["collision_identity"]["KE_loss_rel_error"]},
            "E6_connectivity": {"status": e6["status"], "perf_status": e6["perf_status"], "graph_correctness_ok": e6["graph_correctness_ok"], "voxel_correctness_ok": e6["voxel_correctness_ok"], "voxel_typical": [{"shape": v["shape"], "local_p50_ms": v["local_p50_ms"], "full_p50_ms": v["full_p50_ms"], "median_speedup": v["median_speedup"]} for v in e6["voxel_typical_bench"]], "voxel_plane_cut": e6["voxel_plane_cut_bench"], "chain_middle_break": e6["graph_chain_worst"], "graph_random_typical": e6["graph_random_typical"]},
            "E7_cost_scaling": {"status": e7["status"], "node_beam_step_loglog_slope": e7["node_beam_step_loglog_slope"], "node_beam_step_scaling": e7["node_beam_step_scaling"], "static_solve_single_spacing": e7["static_solve_single_spacing"]},
        },
        "tests": {"status": tests["status"], "checks": [{"name": c["name"], "pass": c["pass"]} for c in tests["checks"]]},
        "mutations": {"status": mut["status"], "caught": mut["caught"], "total": mut["total"], "items": [{"id": m["id"], "status": m["status"]} for m in mut["mutations"]]},
        "not_run": ["UE/UBT/Editor/Monolith", "GPU/RHI", "production integration", "WMS provider persistence", "SPF runtime link", "production SPH stepping"],
    }
    (ROOT / "ACCEPTANCE_MATRIX.json").write_text(json.dumps(matrix, indent=2, ensure_ascii=True) + "\n", encoding="utf-8", newline="\n")
    blockers = {
        "package": "STRUCTURAL-REFERENCE-RD-1",
        "status": "REVIEW_PENDING",
        "open_blockers": [
            {"id": "REVIEW-1", "severity": "blocker", "text": "Independent read-only review of frozen candidate not available/performed; REVIEW_PENDING; no self-acceptance", "evidence": "ACCEPTANCE_MATRIX.json gates.E"},
            {"id": "E3-OBJECTIVITY", "severity": "research_fail", "text": "No objective Gc(dx) demonstrated: LAT stops at truss mechanism; FEM V1 stops at limit point/snap; partial G_f/Gc LAT 0.683/0.767/0.812, FEM 0.546/0.387/0.334; no post-hoc normalization", "evidence": "results/raw/E3_fracture_gc.json"},
            {"id": "MODEL-LIMITS", "severity": "limitation", "text": "Axial truss/lattice/PD bond-based fixed nu=1/3 and mechanisms/boundary effects; local scalar FEM damage not regularized for arbitrary materials; voxel connectivity topological only", "evidence": "INTEGRATION_HANDOFF.md"},
            {"id": "UE-LEASE", "severity": "blocked", "text": "UE/UBT/Editor/Monolith/GPU/RHI NOT_RUN (no lease); no engine timing/integration claims", "evidence": "SPEC.md; results/raw/E7_cost_scaling.json"},
            {"id": "CONTRACTS", "severity": "blocked", "text": "SMS contract not ratified; WMS structural provider absent (TT5 Copper only); SPF runtime link absent; PROPERTY_SOURCE_SPLIT open; production SPH stepping OFF", "evidence": "INTEGRATION_HANDOFF.md; Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json"},
        ],
    }
    (ROOT / "OPEN_BLOCKERS.json").write_text(json.dumps(blockers, indent=2, ensure_ascii=True) + "\n", encoding="utf-8", newline="\n")
    print("ACCEPTANCE gate C:", gate_c_status, "mutations:", mut["status"], "tests:", tests["status"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
