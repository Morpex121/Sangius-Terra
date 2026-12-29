#!/usr/bin/env python3
"""Replace CURRENT_SPF_RESULT entries in Data/Knowledge/evidence.json from real Evidence files."""
from __future__ import annotations

import json
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def load(rel: str) -> dict | None:
    p = ROOT / rel
    if not p.exists():
        return None
    return json.loads(p.read_text(encoding="utf-8"))


def main() -> int:
    ev_path = ROOT / "Data" / "Knowledge" / "evidence.json"
    evidence = json.loads(ev_path.read_text(encoding="utf-8"))
    historical = [e for e in evidence["entries"] if e.get("kind") != "CURRENT_SPF_RESULT"]
    now = datetime.now(timezone.utc).isoformat()
    src_commit = "de595b56cc575e41d6549271fbfd3178204b9417"
    current: list[dict] = []

    catalog_int = load("Evidence/catalog-integrity.json") or {}
    catalog_meta = load("Data/Materials/catalog-metadata.json") or {}
    current.append(
        {
            "id": "SPF-CATALOG-INTEGRITY",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Matter/material catalog",
            "status": "PASS" if catalog_int.get("status") == "PASS" else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Python 3.14 stdlib + standalone C++ CSV loader",
            "representations": ["material_catalog"],
            "processes": [],
            "materials": [],
            "test_names": ["Tests/test_catalog.py", "Tests/test_experiment_oracle.py", "spf_core_tests catalog_water_loaded"],
            "run_ids": [catalog_int.get("generated_at_utc", now)],
            "evidence_paths": ["Evidence/catalog-integrity.json", "Data/Materials/catalog-metadata.json", "Tests/test_catalog.py"],
            "decisive": (
                f"rows={catalog_meta.get('row_count')} raw_rows={catalog_meta.get('raw_csv_row_count')} "
                f"unique_ids={catalog_meta.get('unique_id_count')} sha256={catalog_meta.get('sha256')}; "
                "all rows paginated, fields compared to independent CSV reader, no silent loss."
            ),
            "applicability_boundaries": "Catalog data integrity and query behavior only; does not assert physical accuracy of source catalog values.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    core_tests = load("Evidence/cpp-core-tests.json") or {}
    current.append(
        {
            "id": "SPF-CORE-TESTS",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Thermodynamics/material state (C++ core)",
            "status": "PASS" if core_tests.get("pass") else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Windows x64 MSVC 19.51 Release CMake C++17; spf_core_tests.exe",
            "representations": ["lumped_material_state"],
            "processes": ["thermal_single_phase_heating", "thermal_phase_transition_fusion", "thermal_phase_transition_boiling"],
            "materials": ["Water", "Copper", "Granite", "Quartz", "Iron"],
            "test_names": core_tests.get("test_names", []),
            "run_ids": [core_tests.get("generated_at_utc", now)],
            "evidence_paths": ["Evidence/cpp-core-tests.txt", "Evidence/cpp-core-tests.json", "Core/tests/test_thermal.cpp"],
            "decisive": f"passed={core_tests.get('passed')} failed={core_tests.get('failed')}; ALL TESTS PASSED output in Evidence/cpp-core-tests.txt",
            "applicability_boundaries": "Adapted MaterialProfile formulas with UE-independent types; source parity water invariants + catalog rows; not UE runtime verified.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    selftest = load("Evidence/cpp-core-selftest.json") or {}
    st_res = selftest.get("result", {})
    current.append(
        {
            "id": "SPF-CORE-SELFTEST",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Thermodynamics/material state CLI self-test",
            "status": "PASS" if st_res.get("status") == "OK" and st_res.get("failed") == 0 else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "spf-core.exe selftest --csv Data/Materials/materials.csv",
            "representations": ["lumped_material_state"],
            "processes": ["thermal_single_phase_heating", "thermal_phase_transition_fusion"],
            "materials": ["Water"],
            "test_names": [t.get("name") for t in st_res.get("tests", [])],
            "run_ids": [now],
            "evidence_paths": ["Evidence/cpp-core-selftest.json", "Core/cli/main.cpp"],
            "decisive": f"passed={st_res.get('passed')} failed={st_res.get('failed')}",
            "applicability_boundaries": "Lumped thermal core self-test only; not a full physics validation.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    oracle = load("Evidence/oracle-experiments.json") or {}
    experiments = oracle.get("experiments", [])
    all_verified = bool(experiments) and all(e.get("verified") for e in experiments)
    current.append(
        {
            "id": "SPF-ORACLE-REPORT",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Thermodynamics / experiments vs independent oracle",
            "status": "PASS" if all_verified else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "compiled C++ core CLI vs independent double-precision Python closed-form oracle",
            "representations": ["lumped_material_state"],
            "processes": ["thermal_single_phase_heating", "thermal_phase_transition_fusion", "thermal_phase_transition_boiling"],
            "materials": sorted({e["material_id"] for e in experiments}),
            "test_names": [e["experiment_id"] for e in experiments],
            "run_ids": [oracle.get("generated_at_utc", now)],
            "evidence_paths": ["Evidence/oracle-experiments.json", "Core/python/spf/oracle.py", "Tests/test_experiment_oracle.py"],
            "decisive": f"experiments={len(experiments)} verified={sum(1 for e in experiments if e.get('verified'))}; tolerances documented in oracle_check",
            "applicability_boundaries": "Adapted lumped thermal algorithm only; independent oracle uses same documented contract/data mapping; not a claim for unimplemented processes.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    by_id = {e["experiment_id"]: e for e in experiments}
    exp_meta = {
        "SPF-EXP-WATER-FUSION": "thermal_water_fusion_partial",
        "SPF-EXP-WATER-MELT": "thermal_water_melt_full",
        "SPF-EXP-WATER-BOIL": "thermal_water_boiling_plateau",
        "SPF-EXP-COPPER-MELT": "thermal_copper_fusion_partial",
    }
    proc_by_exp = {
        "thermal_water_fusion_partial": "thermal_phase_transition_fusion",
        "thermal_water_melt_full": "thermal_phase_transition_fusion",
        "thermal_water_boiling_plateau": "thermal_phase_transition_boiling",
        "thermal_copper_fusion_partial": "thermal_phase_transition_fusion",
    }
    for eid, exp_id in exp_meta.items():
        e = by_id.get(exp_id)
        if not e:
            continue
        st = e.get("state_after", {})
        oc = e.get("oracle_check", {})
        current.append(
            {
                "id": eid,
                "kind": "CURRENT_SPF_RESULT",
                "subsystem": "Thermodynamics/phase transition experiment",
                "status": "PASS" if e.get("verified") else "FAIL",
                "source_commit": src_commit,
                "spf_version": "0.1.0",
                "configuration": "isolated spf-core experiment + independent oracle",
                "representations": ["lumped_material_state"],
                "processes": [proc_by_exp[exp_id]],
                "materials": [e["material_id"]],
                "test_names": [exp_id],
                "run_ids": [oracle.get("generated_at_utc", now)],
                "evidence_paths": ["Evidence/oracle-experiments.json", "Data/Knowledge/experiments.json"],
                "decisive": (
                    f"T_after={st.get('temperature_K')} K phase={st.get('phase')} "
                    f"solid_fraction={st.get('solid_fraction')} energy_residual_J={e.get('energy_balance', {}).get('residual_J')} "
                    f"oracle_pass={oc.get('pass')}"
                ),
                "applicability_boundaries": "Catalog row values; adapted lumped thermal core; not UE runtime verification; decomposition/boiling omitted behavior documented.",
                "transferable_to_spf": True,
                "generated_at_utc": now,
            }
        )

    mcp = load("Evidence/mcp-protocol.json") or {}
    current.append(
        {
            "id": "SPF-MCP-PROTOCOL",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "MCP transport and tools",
            "status": "PASS" if mcp.get("status") == "PASS" else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Python 3.14 + mcp==1.30.0 stdio server; raw newline JSON-RPC + official SDK client",
            "representations": [],
            "processes": [],
            "materials": ["Water", "Copper"],
            "test_names": ["Tests/test_mcp_protocol.py", "Tests/test_mcp_sdk_client.py"],
            "run_ids": [mcp.get("generated_at_utc", now)],
            "evidence_paths": ["Evidence/mcp-protocol.json", "Evidence/mcp-protocol-transcript.json", "MCP/Server/server.py"],
            "decisive": (
                f"steps={mcp.get('sequence')} exit_code={mcp.get('exit_code')} "
                f"tool_count={mcp.get('tool_count')} required_tools_present={mcp.get('required_tools_present')}"
            ),
            "applicability_boundaries": "Protocol/tool roundtrip verified in raw/SDK and in real OpenCode Desktop CLI v2.4.5 independent session (see Evidence/opencode-client.json); not a GUI session and not a claim for other clients/versions. Tool baseline 18 preserved; current server exposes 21 tools including material_property_evaluate, material_property_list, physics_snapshot.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    iso = load("Evidence/isolation-check.json") or {}
    refver = load("Evidence/reference-verification.json") or {}
    current.append(
        {
            "id": "SPF-ISOLATION",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Provenance/source isolation",
            "status": "PASS" if iso.get("status") == "PASS" and refver.get("status") == "PASS" else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "git ls-tree/cat-file/rev-parse/status read-only + filesystem link check",
            "representations": [],
            "processes": [],
            "materials": [],
            "test_names": ["Tools/verify_reference.py", "Tools/verify_isolation.py", "Tools/check_provenance.py"],
            "run_ids": [now],
            "evidence_paths": ["Evidence/isolation-check.json", "Evidence/reference-verification.json", "Evidence/isolation-baseline.json"],
            "decisive": (
                f"ref_files_verified={refver.get('reference_files_verified')}/{refver.get('reference_files_expected')} "
                f"symlinks={len(iso.get('symlinks_found', []))} hardlinks={len(iso.get('hardlink_candidates_found', []))} "
                f"snapshot_tree_ok={iso.get('snapshot_tree_expected') == iso.get('snapshot_tree_observed')}"
            ),
            "applicability_boundaries": "Isolation/content verification only; parallel agents may legitimately change source HEAD/status.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    rep = load("Evidence/representation-prototype.json") or {}
    rep_metrics = (rep.get("cpp_result", {}) or {}).get("metrics", {})
    current.append(
        {
            "id": "SPF-REPRESENTATION-PROTOTYPE",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Adaptive matter / representation mapping and physical residency prototype",
            "status": "PASS" if rep.get("status") == "PASS" else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone C++17 policy prototype + independent Python region oracle; no UE/Chaos dependency",
            "representations": ["mechanical", "collision", "visual", "thermal", "physical_residency_policy"],
            "processes": ["representation_mapping_control", "physical_residency_planning", "dirty_volume_localization"],
            "materials": ["Copper", "Granite", "Water"],
            "test_names": [c.get("name") for c in (rep.get("cpp_result", {}) or {}).get("checks", [])]
            + ["SPF-REP-INDEPENDENT-PYTHON-REGION-ORACLE"],
            "run_ids": [rep.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/representation-prototype.json",
                "Evidence/representation-prototype-tests.txt",
                "Core/tests/test_representation.cpp",
                "Tests/test_representation_prototype.py",
            ],
            "decisive": (
                f"checks={(rep.get('cpp_result', {}) or {}).get('passed')} oracle={rep.get('oracle', {}).get('pass')} "
                f"visual_change_collider_mutations={rep_metrics.get('visual_change_collider_mutations')} "
                f"peak_support={rep_metrics.get('peak_observed_support_chunks')}/{rep_metrics.get('max_support_limit')} "
                f"predictive_preloads_used={rep_metrics.get('predictive_preloads_used')} "
                f"persistent_hash_stable={rep_metrics.get('persistent_reentry_hash_stable')} "
                f"dirty_first_second={rep_metrics.get('dirty_cells_recomputed_single_tick')}/{rep_metrics.get('dirty_cells_recomputed_second_tick')} "
                f"benchmark_us_per_tick={rep_metrics.get('benchmark_residency_us_per_tick')}"
            ),
            "applicability_boundaries": "Isolated policy/control prototype only; NOT a physics solver; NOT UE/Chaos runtime verification; Chaos collider-swap wake remains engine-level risk; TerraLab 40/45000 limits are project inputs; ~30 us/tick is synthetic C++ benchmark not RHI/FPS.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    ext = load("Evidence/external-tech-research.json") or {}
    ext_summary = (ext.get("registry_meta", {}) or {}).get("summary", {})
    current.append(
        {
            "id": "SPF-EXTERNAL-TECH-RESEARCH",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "External technology research / selective reuse registry",
            "status": "PASS" if ext.get("registry_meta", {}).get("gate") in {"SPF-EXTERNAL-TECH-1", "SPF-EXTERNAL-TECH-EXPAND-1"} else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Read-only web/GitHub/docs/license research on 2026-12-15; no external code/data copied; no commercial SDK connected",
            "representations": [],
            "processes": [],
            "materials": [],
            "test_names": ["Tests/test_references.py", "Tests/test_knowledge.py", "Tests/test_mcp_protocol.py"],
            "run_ids": [ext.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/external-tech-research.json",
                "EXTERNAL-TECH-REGISTRY.json",
                "EXTERNAL-TECH-COMPARISON.md",
                "SPF-REPRESENTATION-MAPPING.md",
                "SPF-SOLVER-COUPLING.md",
                "SPF-PHYSICAL-RESIDENCY.md",
                "SPF-SPH-REFERENCE-PLAN.md",
                "SPF-MATERIAL-FUNCTIONS.md",
                "SPF-ADAPTIVE-INDICATORS.md",
            ],
            "decisive": (
                f"technologies={ext_summary.get('technology_count')} status_counts={ext_summary.get('status_counts')} "
                f"code_copied={ext_summary.get('code_copied_from_external_projects')} "
                f"commercial_sdks_connected={ext_summary.get('commercial_sdks_connected')} "
                f"prototype={(ext.get('registry_meta', {}) or {}).get('prototype', {}).get('id')}"
            ),
            "applicability_boundaries": "Research/registry only; statuses are not blanket endorsements; licenses require owner/legal review before any reuse; GDC talk principles only; no SOFA/Genesis/AGX/PySPH/DualSPHysics/COMSOL/MOOSE/Newton/Noita code copied.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )
    current.append(
        {
            "id": "SPF-REFERENCE-TOOLS",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "MCP/CLI external reference registry tools",
            "status": "PASS" if ext.get("registry_meta", {}).get("gate") in {"SPF-EXTERNAL-TECH-1", "SPF-EXTERNAL-TECH-EXPAND-1"} else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "MCP tools physics_reference_search / physics_reference_inspect + CLI reference search/inspect (category filter added)",
            "representations": [],
            "processes": [],
            "materials": [],
            "test_names": ["Tests/test_references.py", "Tests/test_mcp_protocol.py"],
            "run_ids": [now],
            "evidence_paths": ["Evidence/mcp-protocol.json", "Core/python/spf/references.py", "MCP/Server/server.py"],
            "decisive": "physics_reference_search returns filtered/paginated registry; physics_reference_inspect returns full technology+obligations+prototype link; protocol smoke call verified",
            "applicability_boundaries": "Read-only registry access; no external network calls or arbitrary shell/file access from MCP.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    ue = load("Evidence/ue-plugin.json") or {}
    current.append(
        {
            "id": "SPF-UE-PLUGIN",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Unreal Engine plugin",
            "status": ue.get("level", "SOURCE_CREATED"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "UE 5.8 plugin source + isolated test project",
            "representations": ["material_catalog"],
            "processes": [],
            "materials": [],
            "test_names": ["Tools/build_ue_plugin.ps1"],
            "run_ids": [ue.get("checked_at_utc", now)],
            "evidence_paths": ["Evidence/ue-plugin.json", "Evidence/ue-build-attempts.json", "Unreal/Plugins/SangiusPhysics/SangiusPhysics.uplugin"],
            "decisive": f"level={ue.get('level')}; thermal_solver_bridge={ue.get('thermal_solver_bridge')}; automation_tests={ue.get('automation_tests')}; {ue.get('summary')}",
            "applicability_boundaries": "Catalog loader + canonical staged Core thermal bridge native API runtime-verified in isolated SangiusPhysicsTest nullrhi commandlet automation; no Chaos/SPH/fields bridge, no packaged runtime verification, no Blueprint invocation claim, no editor panel.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    mat = load("Evidence/material-functions.json") or {}
    mat_ext = mat.get("extension", {})
    mat_checks = mat.get("checks", {})
    current.append(
        {
            "id": "SPF-MATERIAL-FUNCTIONS",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Material property-function evaluator (C++ + versioned JSON extension)",
            "status": mat.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone C++17 single evaluator + JSON schema 1.0 extension + independent Python oracle; CLI/MCP tools; catalog untouched",
            "representations": ["lumped_material_state", "material_property_function"],
            "processes": [
                "constant_catalog_property",
                "constant_property",
                "tabulated_property",
                "temperature_dependent_property",
                "piecewise_property",
                "phase_dependent_property",
                "composition_dependent_property",
                "damage_dependent_property",
            ],
            "materials": ["Copper", "Water"],
            "test_names": ["Tests/test_material_functions.py", "Core/tests/test_property_functions.cpp"],
            "run_ids": [mat.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/material-functions.json",
                "Evidence/property-functions-tests.txt",
                "Data/MaterialFunctions/property_functions.json",
                "Core/tests/test_property_functions.cpp",
                "Core/python/spf/material_functions_oracle.py",
            ],
            "decisive": (
                f"cpp_passed={mat.get('cpp_passed')} cpp_failed={mat.get('cpp_failed')} "
                f"extension_version={mat_ext.get('extension_version')} function_count={mat_ext.get('function_count')} "
                f"catalog_unchanged={mat.get('catalog', {}).get('unchanged')} "
                f"production_constant_oracle={mat_checks.get('production_constant', {}).get('oracle_pass')} "
                f"fixture_clamp_oracle={mat_checks.get('fixture_clamp', {}).get('oracle_pass')} "
                f"fixture_composition_oracle={mat_checks.get('fixture_composition', {}).get('oracle_pass')}"
            ),
            "applicability_boundaries": "Core-verified single property evaluator only; production extension is catalog-derived constants/phase table; no invented temperature curves; synthetic families are Tests/fixtures only; no UE runtime or second physics engine claim; catalog 5286 rows/38 columns untouched.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sph = load("Evidence/sph-reference.json") or {}
    current.append(
        {
            "id": "SPF-SPH-REFERENCE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPH reference benchmark corpus and independent analytic oracles",
            "status": sph.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Python reference harness + Data/Reference/sph_reference_cases.json; no production SPH stepping or code changes",
            "representations": ["reference_benchmark_corpus"],
            "processes": ["sph_reference_benchmarks"],
            "materials": ["Water"],
            "test_names": [c.get("id") for c in sph.get("cases", [])],
            "run_ids": [sph.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sph-reference.json",
                "Data/Reference/sph_reference_cases.json",
                "Core/python/spf/sph_reference.py",
                "Tests/test_sph_reference.py",
            ],
            "decisive": (
                f"cases={sph.get('case_count')} passed={sph.get('passed')} failed={sph.get('failed')} "
                f"production_sph_stepping={sph.get('production_sph_stepping')} "
                f"code_changes_to_production_sph={sph.get('code_changes_to_production_sph')} "
                f"clears_blockers={sph.get('clears_blockers')}"
            ),
            "applicability_boundaries": "Reference/research corpus only; reduced 1D/invariant cases are labeled; not full 3D SPH validation; production SPH stepping remains OFF; SPH-PRESSURE-SI-1 BLOCKED and all Terra blockers/known-red REST tests preserved; no claim of resolving SPH-PRESSURE-ENERGY-1.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sph_pe = load("Evidence/sph-pressure-energy-reference.json") or {}
    current.append(
        {
            "id": "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPH pressure-work/energy independent conservative reference solver and benchmark corpus",
            "status": sph_pe.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Independent Python double-precision SI reference solver + predeclared 10-case corpus A-J; no production SPH/C++/Terra changes",
            "representations": ["reference_pressure_energy_corpus"],
            "processes": ["sph_pressure_energy_reference"],
            "materials": ["Water"],
            "test_names": [c.get("id") for c in sph_pe.get("cases", [])] + ["Tests/test_sph_pressure_energy.py"],
            "run_ids": [sph_pe.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sph-pressure-energy-reference.json",
                "Data/Reference/sph_pressure_energy_cases.json",
                "Core/python/spf/sph_pressure_energy.py",
                "Core/python/spf/sph_pressure_energy_suite.py",
                "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md",
                "Tests/test_sph_pressure_energy.py",
            ],
            "decisive": (
                f"cases={sph_pe.get('case_count')} passed={sph_pe.get('passed')} failed={sph_pe.get('failed')} "
                f"classification={sph_pe.get('classification')} "
                f"production_sph_stepping={sph_pe.get('production_sph_stepping')} "
                f"code_changes_to_production_sph={sph_pe.get('code_changes_to_production_sph')} "
                f"clears_blockers={sph_pe.get('clears_blockers')}"
            ),
            "applicability_boundaries": (
                "RESEARCH_ONLY reference/reference run: fixed-H candidate vs legacy/common-H formulation comparison with "
                "predeclared tolerances; reduced hydrostatic/dam-break/contact fixtures labeled; mixed-resolution pressure "
                "continuity remains open; production SPH stepping OFF; SPH-PRESSURE-SI-1/ENERGY-1/CFL/resolution/REST/AM-03B "
                "blockers and known-red REST tests preserved; no production code change."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sph_mix = load("Evidence/sph-mixed-resolution.json") or {}
    current.append(
        {
            "id": "SPF-SPH-MIXED-RESOLUTION-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPH mixed-resolution bounded reference selection (controls + two candidates) and safe uniform-patch policy",
            "status": sph_mix.get("research_execution_status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Independent brute-force double-precision Python reference solver + predeclared spec; production SPH/Terra unchanged",
            "representations": ["mixed_resolution_reference_selection", "uniform_patch_policy_reference"],
            "processes": ["sph_mixed_resolution_reference"],
            "materials": ["Water"],
            "test_names": ["Tests/test_sph_mixed_resolution.py", "CLI/MCP physics_test(suite=sph_mixed_resolution)"],
            "run_ids": [sph_mix.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sph-mixed-resolution.json",
                "Data/Reference/sph_mixed_resolution_spec.json",
                "Core/python/spf/sph_mixed_resolution.py",
                "SPF-SPH-MIXED-RESOLUTION-1.md",
                "Tests/test_sph_mixed_resolution.py",
            ],
            "decisive": (
                f"research_execution_status={sph_mix.get('research_execution_status')} "
                f"mixed_resolution_support={sph_mix.get('mixed_resolution_support')} "
                f"candidate_acceptance={sph_mix.get('candidate_acceptance', {}).get('selected_candidate')} "
                f"production_integration={sph_mix.get('production_integration')} "
                f"production_sph_stepping={sph_mix.get('production_sph_stepping')} "
                f"clears_blockers={sph_mix.get('clears_blockers')} "
                f"candidate_quality={ {k: v.get('quality_status') for k, v in sph_mix.get('candidate_quality_status', {}).items()} }"
            ),
            "applicability_boundaries": (
                "RESEARCH_ONLY bounded reference selection: controls R0/R1 and candidates C1/C2 compared on predeclared corpus; "
                "C1 conservative but fails declared mixed-interface density/pressure/spurious-acceleration thresholds; C2 uniform-patch "
                "policy explicitly refuses mixed-support interaction (PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED); outcome "
                "MIXED_RESOLUTION_UNSUPPORTED + safe uniform-patch policy reference; production integration NOT_STARTED_OFF; "
                "production SPH/Terra unchanged; blockers preserved; brute-force performance not production speed/FPS; no self-accept."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sph_policy = load("Evidence/sph-uniform-patch-policy.json") or {}
    current.append(
        {
            "id": "SPF-SPH-UNIFORM-PATCH-POLICY-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPH uniform-patch reference policy (state, kinematic interval forecast, atomic transition evaluator)",
            "status": sph_policy.get("UNIFORM_PATCH_REFERENCE_POLICY", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Pure deterministic Python reference evaluator + independent brute-force oracle comparison; no world mutation/production scheduler",
            "representations": ["uniform_patch_policy_reference"],
            "processes": ["sph_uniform_patch_policy_reference"],
            "materials": ["Water"],
            "test_names": ["Tests/test_sph_uniform_patch_policy.py", "CLI/MCP physics_test(suite=sph_uniform_patch_policy)"],
            "run_ids": [sph_policy.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sph-uniform-patch-policy.json",
                "Data/Reference/sph_uniform_patch_policy_spec.json",
                "Core/python/spf/sph_uniform_patch_policy.py",
                "SPF-SPH-UNIFORM-PATCH-POLICY-1.md",
                "Tests/test_sph_uniform_patch_policy.py",
            ],
            "decisive": (
                f"UNIFORM_PATCH_REFERENCE_POLICY={sph_policy.get('UNIFORM_PATCH_REFERENCE_POLICY')} "
                f"MIXED_RESOLUTION_SUPPORT={sph_policy.get('MIXED_RESOLUTION_SUPPORT')} "
                f"CANDIDATE_ACCEPTANCE={sph_policy.get('CANDIDATE_ACCEPTANCE')} "
                f"PRODUCTION_INTEGRATION={sph_policy.get('PRODUCTION_INTEGRATION')} "
                f"PRODUCTION_SPH_STEPPING={sph_policy.get('PRODUCTION_SPH_STEPPING')} "
                f"ACTUATOR_GRANT={sph_policy.get('ACTUATOR_GRANT')} "
                f"automatic_actuator={sph_policy.get('automatic_actuator')} "
                f"matrix_passed={sum(1 for x in sph_policy.get('acceptance_matrix', []) if x.get('passed'))}/{len(sph_policy.get('acceptance_matrix', []))}"
            ),
            "applicability_boundaries": (
                "Reference policy only (UNIFORM_PATCH_REFERENCE_POLICY=VERIFIED if all checks pass): physical resolution class derived "
                "from H_i=2r_i, patch ID ignored; strict compact-support overlap d<max(H_i,H_j); exact linear-velocity interval forecast "
                "for constant support and conservative upper-bound for declared linear H(t); fail-closed on insufficient/unsupported data; "
                "atomic transition refusal; split/merge exact M/P/L and separate pressure/energy jump with compensation_J=0 and "
                "safe_for_automatic_adaptation=false (no physical cutting/adaptation law). MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED; "
                "CANDIDATE_ACCEPTANCE=NONE_ACCEPTED; PRODUCTION_INTEGRATION=NOT_STARTED_OFF; production SPH stepping OFF; local statuses not "
                "canonical SPF-SAR-2.0 enum; SAR migration PARTIAL/SAR_SCHEMA_MATCH not claimed; no actuator; no Game/SAR changes."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    matter = load("Evidence/matter-separation.json") or {}
    current.append(
        {
            "id": "SPF-MATTER-SEPARATION-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Reference SLICE partition of closed convex polyhedra + piecewise-homogeneous material/state transfer + technology scout",
            "status": matter.get("MATTER_SEPARATION_REFERENCE", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Pure Python double-precision reference convex half-space clipper + signed-tetrahedra mass/inertia + convex region intersections; no UE/Game/SAR dependency",
            "representations": ["convex_slice_reference", "piecewise_material_regions"],
            "processes": ["matter_separation_reference"],
            "materials": ["Water", "Copper"],
            "test_names": ["Tests/test_matter_separation.py", "CLI/MCP physics_test(suite=matter_separation)"],
            "run_ids": [matter.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/matter-separation.json",
                "Data/Reference/matter_separation_spec.json",
                "Core/python/spf/matter_separation.py",
                "SPF-MATTER-SEPARATION-1.md",
                "Tests/test_matter_separation.py",
                "Tools/matter_separation_tech_probe.py",
            ],
            "decisive": (
                f"MATTER_SEPARATION_REFERENCE={matter.get('MATTER_SEPARATION_REFERENCE')} "
                f"GEOMETRY_SCOPE={matter.get('GEOMETRY_SCOPE')} "
                f"MATERIAL_STATE_TRANSFER={matter.get('MATERIAL_STATE_TRANSFER')} "
                f"PHYSICAL_CUTTING_LAW={matter.get('PHYSICAL_CUTTING_LAW')} "
                f"TECHNOLOGY_SCOUT={matter.get('TECHNOLOGY_SCOUT')} "
                f"GENERAL_MESH_BACKEND={matter.get('GENERAL_MESH_BACKEND')} "
                f"UE_SPEEDUP={matter.get('UE_SPEEDUP')} "
                f"PRODUCTION_INTEGRATION={matter.get('PRODUCTION_INTEGRATION')} "
                f"production_sph_stepping={matter.get('PRODUCTION_SPH_STEPPING')}"
            ),
            "applicability_boundaries": (
                "Reference geometric partition only: closed convex polyhedron flat plane cut no kerf, homogeneous or "
                "piecewise-homogeneous convex regions, exact M/V/COM/full inertia/P/L/K/internal accounting, deterministic IDs/lineage, "
                "atomic refusals. Physical cutting law/heat/surface energy/kerf/plastic deformation NOT_MODELED; concave/multi-component "
                "explicitly unsupported in core with bounded probes only; technology scout executed with rational/component/signed-tetra "
                "probes; Manifold/CGAL/OpenVDB/Shewchuk code not installed/copied, license review recorded; no UE/Game/SAR/production "
                "integration; UE_SPEEDUP NOT_MEASURED; ACTUATOR_GRANT NONE_IN_THIS_GATE."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sar_harden = load("Evidence/sar-contract-hardening.json") or {}
    current.append(
        {
            "id": "SPF-SAR-CONTRACT-HARDENING-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Normative SPF <-> SAR v2.1 contract hardening (strict JSON, authority, locality/epoch, lifecycle, accounting/overcommit, mandatory admission, outputs) + independent semantic reference",
            "status": sar_harden.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "JSON Schema Draft 2020-12 v2.1 + separate typed result schema + strict RFC-compatible JSON parser + independent deterministic Python reference state machine; contract-only no actuator",
            "representations": ["sar_wire_contract_v2_1", "strict_json_domain", "migration_packet_v2_1"],
            "processes": ["sar_contract_hardening_reference"],
            "materials": ["Water"],
            "test_names": ["Tests/test_sar_contract_hardening.py", "CLI/MCP physics_test(suite=sar_contract_hardening)"],
            "run_ids": [sar_harden.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sar-contract-hardening.json",
                "Integration/SAR/spf-sar-contract.v2.1.schema.json",
                "Integration/SAR/spf-sar-operation-result.v2.1.schema.json",
                "Integration/SAR/spf-sar-semantic-spec.v2.1.json",
                "Integration/SAR/spf-sar-migration-packet.v2.1.json",
                "Integration/SAR/v2.1/fixture-manifest.json",
                "Integration/SAR/v2.1/behavioral-scenarios.json",
                "Integration/SAR/v2.1/trace-matrix.json",
                "SPF-SAR-CONTRACT-HARDENING-1.md",
                "Tests/test_sar_contract_hardening.py",
                "Tools/build_sar_contract_v21.py",
            ],
            "decisive": (
                f"status={sar_harden.get('status')} contract_version={sar_harden.get('contract_version')} "
                f"fixtures={sar_harden.get('fixture_validation', {}).get('fixture_count')} "
                f"behavioral={sar_harden.get('behavioral_suite', {}).get('passed')}/{sar_harden.get('behavioral_suite', {}).get('scenario_count')} "
                f"findings={sar_harden.get('behavioral_suite', {}).get('findings_covered')} "
                f"legacy_v1_errors={sar_harden.get('legacy_v1_defect_reproduction', {}).get('error_count')} "
                f"migration={sar_harden.get('migration_packet', {}).get('status')} "
                f"sar_schema_match={sar_harden.get('sar_schema_match')} "
                f"runtime_integration={sar_harden.get('runtime_integration')} "
                f"actuator_grant={sar_harden.get('actuator_grant')}"
            ),
            "applicability_boundaries": (
                "Contract-only local hardening in SPF: v1.0 and pinned v2.0 immutable; v2.1 explicit version with strict UTF-8 JSON parser, "
                "safe integer domain, trusted sender/authority/provider environment table, strict op->message_type, full locality/epoch and "
                "recovery, transaction ID replay/conflict, immutable terminal lifecycle, derived overcommit and truthful actual overcommit, "
                "mandatory wire refusal, MEMORY/MB only accounting, separate result schema and all outputs validated. SAR remediation remains "
                "SAR-owned; no SAR/Game/UE changes, no runtime trust/auth, no concurrency/crash guarantee, no actuator, no SAR_SCHEMA_MATCH claim; "
                "D-01..D-14 trace matrix/handoff provided."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    core_port = load("Evidence/matter-separation-core-port.json") or {}
    current.append(
        {
            "id": "SPF-MATTER-SEPARATION-CORE-PORT-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "C++17 independent SPF core port of verified convex SLICE partition/reference ledger",
            "status": core_port.get("CORE_PORT", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone C++17 spf_core lib + JSON-lines native driver + native acceptance tests + Python differential parity harness/benchmark; no UE/Game/SAR dependency",
            "representations": ["convex_slice_cpp_core", "piecewise_material_regions", "reference_ledger"],
            "processes": ["matter_separation_cpp_core"],
            "materials": ["Water", "Copper"],
            "test_names": ["Core/tests/test_matter_separation.cpp", "Tests/test_matter_separation_core_port.py", "Tools/matter_separation_core_parity.py"],
            "run_ids": [core_port.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/matter-separation-core-port.json",
                "Evidence/matter-separation-core-benchmark-raw.json",
                "Evidence/matter-separation-core-native-tests.txt",
                "Evidence/matter-separation-core-debug-tests.txt",
                "Data/Reference/matter_separation_core_port_spec.json",
                "Data/Reference/matter_separation_core_corpus.json",
                "Core/include/spf/MatterSeparation.h",
                "Core/src/MatterSeparation.cpp",
                "Core/cli/matter_separation_driver.cpp",
                "Core/tests/test_matter_separation.cpp",
                "Tools/build_matter_separation_core_corpus.py",
                "Tools/matter_separation_core_parity.py",
                "Tools/matter_separation_core_benchmark.py",
                "Tools/run_matter_separation_core_gate.py",
                "SPF-MATTER-SEPARATION-CORE-PORT-1.md",
            ],
            "decisive": (
                f"CORE_PORT={core_port.get('CORE_PORT')} "
                f"native_pass={core_port.get('build', {}).get('release_native_tests', {}).get('pass_count')} "
                f"debug_pass={core_port.get('build', {}).get('debug_native_tests', {}).get('pass_count')} "
                f"parity={core_port.get('parity', {}).get('status')} cases={core_port.get('parity', {}).get('case_count')} "
                f"partition_ok={core_port.get('parity', {}).get('partition_ok_cases')} non_partition={core_port.get('parity', {}).get('non_partition_cases')} "
                f"mismatches={core_port.get('parity', {}).get('mismatch_count')} "
                f"max_err_tol_ratio={core_port.get('parity', {}).get('max_error_to_tolerance_ratio')} "
                f"benchmark={core_port.get('benchmark', {}).get('status')} sanitizer={core_port.get('build', {}).get('sanitizer', {}).get('status')}"
            ),
            "applicability_boundaries": (
                "Standalone C++17 reference core port only: closed convex single-component polyhedra flat-plane cut no kerf + "
                "homogeneous/piecewise-homogeneous convex regions; Python reference remains independent oracle; exact IDs/lineage/ledger semantics; "
                "physical cutting law NOT_MODELED; compensation_J=0; sanitizer NOT_RUN (MSVC baseline); no UE/Game/SAR/production integration; "
                "UE_SPEEDUP=NOT_MEASURED; no actuator; reference spec unchanged; prior Uniform Patch gate unchanged."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    elec = load("Evidence/spf-electrostatic-reference-1.json") or {}
    current.append(
        {
            "id": "SPF-ELECTROSTATIC-REFERENCE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic foundation Gate A: stationary point charges in vacuum/homogeneous linear isotropic dielectric",
            "status": elec.get("REFERENCE_VERIFIED_SCOPED", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 fast path/driver; SI units; no UE/Game/SAR/production integration",
            "representations": ["electrostatic_point_charge_model"],
            "processes": ["electrostatic_potential_field_forces_energy_work"],
            "materials": [],
            "test_names": ["Tests/test_electrostatics.py", "Core/tests/test_electrostatics.cpp", "Tools/run_electrostatics_gate.py"],
            "run_ids": [elec.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-electrostatic-reference-1.json",
                "Evidence/spf-electrostatic-benchmark-raw.json",
                "Evidence/spf-electrostatic-corpus.json",
                "Data/Reference/spf_electrostatic_reference_spec.json",
                "SPF-ELECTROSTATIC-REFERENCE-1.md",
                "Core/python/spf/electrostatics.py",
                "Core/python/spf/electrostatics_suite.py",
                "Core/include/spf/Electrostatics.h",
                "Core/src/Electrostatics.cpp",
                "Core/cli/electrostatics_driver.cpp",
                "Core/tests/test_electrostatics.cpp",
            ],
            "decisive": (
                f"status={elec.get('status')} REFERENCE_VERIFIED_SCOPED={elec.get('REFERENCE_VERIFIED_SCOPED')} "
                f"NATIVE_PARITY_VERIFIED_SCOPED={elec.get('NATIVE_PARITY_VERIFIED_SCOPED')} "
                f"parity_cases={elec.get('parity', {}).get('case_count')} mismatch={elec.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={elec.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={elec.get('parity', {}).get('max_error_to_tolerance_ratio')} "
                f"negative_controls={sum(1 for v in elec.get('negative_controls', {}).values() if v)}/{len(elec.get('negative_controls', {}))}"
            ),
            "applicability_boundaries": (
                "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED only for stationary point charges with separated "
                "noncoincident sources (> near_field_radius_m; explicit refusal, no clipping), vacuum or homogeneous linear isotropic "
                "positive epsilon_r, potential gauge phi(inf)=0; self-force/self-energy excluded; no conductors, surface redistribution, "
                "breakdown, ionization, radiation, nonlinear/anisotropic/inhomogeneous media or finite-size regularization; not full "
                "electromagnetism; no production/UE/Game/SAR integration; flags OFF/EXPERIMENTAL preserved."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    mag = load("Evidence/spf-magnetostatic-reference-1.json") or {}
    current.append(
        {
            "id": "SPF-MAGNETOSTATIC-REFERENCE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic foundation Gate B: far-field dipoles, closed polyline loops, weak linear induced dipole, linear inductance convention",
            "status": mag.get("REFERENCE_VERIFIED_SCOPED", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 fast path/driver; SI units; separate capability matrix; no UE/Game/SAR/production integration",
            "representations": ["magnetostatic_dipole_loop_induced_model"],
            "processes": ["magnetostatic_fields_pair_forces_torques_energy_loops", "weak_linear_induced_dipole", "inductance_held_current_held_flux"],
            "materials": [],
            "test_names": ["Tests/test_magnetostatics.py", "Core/tests/test_magnetostatics.cpp", "Tools/run_magnetostatic_gate.py"],
            "run_ids": [mag.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-magnetostatic-reference-1.json",
                "Evidence/spf-magnetostatic-benchmark-raw.json",
                "Evidence/spf-magnetostatic-corpus.json",
                "Evidence/spf-em-technology-scout.json",
                "Data/Reference/spf_magnetostatic_reference_spec.json",
                "SPF-MAGNETOSTATIC-REFERENCE-1.md",
                "Core/python/spf/magnetostatics.py",
                "Core/python/spf/magnetostatics_suite.py",
                "Core/include/spf/Magnetostatics.h",
                "Core/src/Magnetostatics.cpp",
                "Core/cli/magnetostatics_driver.cpp",
                "Core/tests/test_magnetostatics.cpp",
            ],
            "decisive": (
                f"status={mag.get('status')} REFERENCE_VERIFIED_SCOPED={mag.get('REFERENCE_VERIFIED_SCOPED')} "
                f"NATIVE_PARITY_VERIFIED_SCOPED={mag.get('NATIVE_PARITY_VERIFIED_SCOPED')} "
                f"parity_cases={mag.get('parity', {}).get('case_count')} mismatch={mag.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={mag.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={mag.get('parity', {}).get('max_error_to_tolerance_ratio')} "
                f"negative_controls={sum(1 for v in mag.get('negative_controls', {}).values() if v)}/{len(mag.get('negative_controls', {}))}"
            ),
            "applicability_boundaries": (
                "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED only per separate capability matrix: ideal point "
                "dipoles far-field only (r > near_field_radius_m and > 5*characteristic_size_m when size given); closed finite "
                "polyline wire loops analytic Biot-Savart with wire-radius refusal; single weak linear induced dipole in prescribed "
                "field with explicit chi/alpha and linear limit; linear inductance held-current/held-flux source convention; uniform "
                "magnetization/split probes reference-only. Finite magnets, nonlinear/hysteresis/saturation model, mutual induced "
                "moments, magnetic monopoles, blanket magnetic moment/field-energy conservation across cuts, electrodynamics and "
                "production cutting law are unsupported/NOT_MODELED; Magpylib comparison NOT_RUN (not installed); no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    dc = load("Evidence/spf-dc-circuit-electrothermal-1.json") or {}
    current.append(
        {
            "id": "SPF-DC-CIRCUIT-ELECTROTHERMAL-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic foundation Gate C: lumped DC circuit graph + Joule heating/thermal coupling",
            "status": dc.get("REFERENCE_VERIFIED_SCOPED", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 dense MNA fast path/driver/native tests; explicit conductor fixtures; existing verified thermal API cumulative adapter and FThermalSession/ApplyThermalEnergy native coupling; no UE/Game/SAR/production integration",
            "representations": ["lumped_dc_circuit_graph", "conductor_resistance_fixture", "coupled_joule_thermal_ledger"],
            "processes": ["dc_mna_solve", "joule_heating_to_thermal_api", "variable_R_T_coupling", "topology_sever_revision"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_circuits.py", "Core/tests/test_circuit.cpp", "Tools/run_circuit_gate.py"],
            "run_ids": [dc.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-dc-circuit-electrothermal-1.json",
                "Evidence/spf-dc-circuit-benchmark-raw.json",
                "Evidence/spf-dc-circuit-corpus.json",
                "Evidence/spf-em-technology-scout.json",
                "Data/Reference/spf_dc_circuit_electrothermal_spec.json",
                "SPF-DC-CIRCUIT-ELECTROTHERMAL-1.md",
                "Core/python/spf/circuits.py",
                "Core/python/spf/circuits_suite.py",
                "Core/include/spf/Circuits.h",
                "Core/src/Circuits.cpp",
                "Core/cli/circuit_driver.cpp",
                "Core/tests/test_circuit.cpp",
            ],
            "decisive": (
                f"status={dc.get('status')} REFERENCE_VERIFIED_SCOPED={dc.get('REFERENCE_VERIFIED_SCOPED')} "
                f"NATIVE_PARITY_VERIFIED_SCOPED={dc.get('NATIVE_PARITY_VERIFIED_SCOPED')} "
                f"parity_cases={dc.get('parity', {}).get('case_count')} mismatch={dc.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={dc.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={dc.get('parity', {}).get('max_error_to_tolerance_ratio')} "
                f"negative_controls={sum(1 for v in dc.get('negative_controls', {}).values() if v)}/{len(dc.get('negative_controls', {}))}"
            ),
            "applicability_boundaries": (
                "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED only for bounded lumped DC graph of passive linear "
                "resistors and ideal DC voltage/current sources (explicit external authority, no finite source storage), dense MNA, "
                "one deterministic reference per independent component, KCL/KVL/power balance residuals, explicit rho_e/alpha fixtures "
                "only (catalogue elec is catalog class not SI; electrical properties UNKNOWN). Joule heat couples via explicit ledger "
                "to existing verified thermal API (C++ stateful FThermalSession/ApplyThermalEnergy native test; Python cumulative "
                "adapter over spf-core run_thermal), first-order staggered explicit step with stability index <=1 and valid-range "
                "refusal/no clamp, idempotent request journal/conflict/rollback, reference-only sever/revision. RLC/AC/full Maxwell/"
                "motors/arcs/semiconductors/breakdown/electrochemistry/spatial heat transport/soft thermal losses are excluded; "
                "optional RC transient deferred; ngspice comparator NOT_RUN (not installed); no production topology integration/cutting law."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    ind = load("Evidence/spf-em-induction-reference-1.json") or {}
    current.append(
        {
            "id": "SPF-EM-INDUCTION-REFERENCE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic Pack 2 Gate E1: lumped induction, Faraday-Lenz/motional EMF, RL/coupled coils, variable-L energy ledger",
            "status": ind.get("REFERENCE_VERIFIED_SCOPED", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 dense trapezoidal fast path/driver/native tests Release+Debug; SPD L(t), diagonal R>=0, prescribed external flux, staged Joule heat to existing thermal sinks; no UE/Game/SAR/production integration",
            "representations": ["lumped_induction_circuit", "faraday_lenz_open_circuit"],
            "processes": ["induction_faraday_lenz", "rl_step_decay", "coupled_coils_trapezoidal", "variable_L_mechanical_energy"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_induction.py", "Core/tests/test_induction.cpp", "Tools/run_induction_gate.py"],
            "run_ids": [ind.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-em-induction-reference-1.json",
                "Evidence/spf-em-induction-benchmark-raw.json",
                "Evidence/spf-em-induction-corpus.json",
                "Evidence/spf-em-pack2-preflight.json",
                "Data/Reference/spf_em_induction_reference_spec.json",
                "SPF-EM-INDUCTION-REFERENCE-1.md",
                "Core/python/spf/induction.py",
                "Core/python/spf/induction_suite.py",
                "Core/include/spf/Induction.h",
                "Core/src/Induction.cpp",
                "Core/cli/induction_driver.cpp",
                "Core/tests/test_induction.cpp",
            ],
            "decisive": (
                f"status={ind.get('status')} REFERENCE_VERIFIED_SCOPED={ind.get('REFERENCE_VERIFIED_SCOPED')} "
                f"NATIVE_PARITY_VERIFIED_SCOPED={ind.get('NATIVE_PARITY_VERIFIED_SCOPED')} "
                f"parity_cases={ind.get('parity', {}).get('case_count')} valid={ind.get('parity', {}).get('valid_cases')} "
                f"refusals={ind.get('parity', {}).get('refusal_cases')} mismatch={ind.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={ind.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={ind.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED only for lumped linear quasistatic inductive circuits with "
                "SPD L(t), diagonal passive R>=0, prescribed flux linkage, implicit flux-linkage trapezoidal step and explicit energy ledger; "
                "Faraday-Lenz/open-circuit EMF and motional sliding/rotating contour analytic; coupled coils full symmetric eigen validation; "
                "lossless R=0 no fictitious dissipation; variable-L prescribed-motion/external-flux split; staged thermal heat once per request "
                "with existing thermal sink and atomic rollback; revision/idempotency/conflict/stale; no spatial Maxwell/eddy/hysteresis/free "
                "mechanical dynamics (E2 deferred); ngspice comparator NOT_RUN (not installed); no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    em2 = load("Evidence/spf-em-electromechanical-coupling-1.json") or {}
    current.append(
        {
            "id": "SPF-EM-ELECTROMECHANICAL-COUPLING-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic Pack 2 Gate E2: single-loop/one-coordinate reversible motor-generator coupling, prescribed/free RK4, energy/momentum/thermal",
            "status": em2.get("REFERENCE_VERIFIED_SCOPED", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 Release/Debug RK4 fast path/driver/native tests; rotation sinusoidal flux/reluctance and translation linear flux/inductance; free/prescribed modes; staged thermal sink; no UE/Game/SAR/production integration",
            "representations": ["lumped_electromechanical_coupling"],
            "processes": ["motor_generator_electromechanical_coupling", "prescribed_open_circuit_emf"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_electromechanical.py", "Core/tests/test_electromechanical.cpp", "Tools/run_electromechanical_gate.py"],
            "run_ids": [em2.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-em-electromechanical-coupling-1.json",
                "Evidence/spf-em-electromechanical-benchmark-raw.json",
                "Evidence/spf-em-electromechanical-corpus.json",
                "Evidence/spf-em-induction-reference-1.json",
                "Data/Reference/spf_em_electromechanical_coupling_spec.json",
                "SPF-EM-ELECTROMECHANICAL-COUPLING-1.md",
                "Core/python/spf/electromechanical.py",
                "Core/python/spf/electromechanical_suite.py",
                "Core/include/spf/Electromechanical.h",
                "Core/src/Electromechanical.cpp",
                "Core/cli/electromechanical_driver.cpp",
                "Core/tests/test_electromechanical.cpp",
            ],
            "decisive": (
                f"status={em2.get('status')} REFERENCE_VERIFIED_SCOPED={em2.get('REFERENCE_VERIFIED_SCOPED')} "
                f"NATIVE_PARITY_VERIFIED_SCOPED={em2.get('NATIVE_PARITY_VERIFIED_SCOPED')} "
                f"parity_cases={em2.get('parity', {}).get('case_count')} mismatch={em2.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={em2.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={em2.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED only for bounded single lumped electrical loop coupled to "
                "one mechanical coordinate (rotation sinusoidal flux/reluctance or translation linear flux/inductance), free RK4 "
                "rotor/slider or prescribed constant-speed trajectory, explicit static external field reservoir/anchored holder "
                "reaction, finite inertia/mass, bounds/speed/dt/L refusals, energy ledger W_source+external_mechanical_work_input="
                "Delta Wmag+Delta K+Q_coil+Q_load compensation 0, staged thermal coil heat once with existing verified thermal sink "
                "and load heat separate, replay/conflict/stale/atomic rollback; arbitrary machines/gears/field mesh/saturation/"
                "hysteresis/finite battery/spatial Maxwell/eddy/radiation excluded; ngspice NOT_RUN; no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    eddy = load("Evidence/spf-em-eddy-current-1.json") or {}
    current.append(
        {
            "id": "SPF-EM-EDDY-CURRENT-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic bounded engineering gate SPF-EM-EDDY-CURRENT-1: lumped single shorted loop, exact exponential EMF step, induction heating/braking, energy/thermal staging",
            "status": eddy.get("LUMPED_EDDY_CURRENT_REFERENCE", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 Release/Debug exact exponential kernel/driver/native tests; constant L>0, R_coil/R_load>=0; prescribed time flux or prescribed motion; existing verified thermal sink; no UE/Game/SAR/production integration",
            "representations": ["lumped_shorted_loop_eddy_current", "induction_heating_braking"],
            "processes": ["lumped_eddy_current_exact_step", "induction_heating_braking_energy_ledger", "thermal_sink_joule_staging"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_eddy_current.py", "Core/tests/test_eddy_current.cpp", "Tools/run_eddy_current_gate.py"],
            "run_ids": [eddy.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-em-eddy-current-1.json",
                "Evidence/spf-em-eddy-current-benchmark-raw.json",
                "Evidence/spf-em-eddy-current-corpus.json",
                "Evidence/spf-em-eddy-current-preflight.json",
                "Evidence/spf-em-eddy-current-evidence-manifest.json",
                "Data/Reference/spf_em_eddy_current_spec.json",
                "SPF-EM-EDDY-CURRENT-1.md",
                "Core/python/spf/eddy_current.py",
                "Core/python/spf/eddy_current_suite.py",
                "Core/include/spf/EddyCurrent.h",
                "Core/src/EddyCurrent.cpp",
                "Core/cli/eddy_current_driver.cpp",
                "Core/tests/test_eddy_current.cpp",
            ],
            "decisive": (
                f"status={eddy.get('status')} LUMPED_EDDY_CURRENT_REFERENCE={eddy.get('LUMPED_EDDY_CURRENT_REFERENCE')} "
                f"LUMPED_EDDY_CURRENT_NATIVE_PARITY={eddy.get('LUMPED_EDDY_CURRENT_NATIVE_PARITY')} "
                f"INDUCTION_HEATING_BRAKING={eddy.get('INDUCTION_HEATING_BRAKING')} SPATIAL_EDDY_CURRENT={eddy.get('SPATIAL_EDDY_CURRENT')} "
                f"parity_cases={eddy.get('parity', {}).get('case_count')} mismatch={eddy.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={eddy.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={eddy.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "VERIFIED_SCOPED lumped shorted-loop only: constant L>0, R_coil>=0 plus optional separate R_load>=0, prescribed flux "
                "constant/ramp/sinusoid or prescribed constant-speed translation/rotation with explicit lambda_ext(q), exact exponential "
                "piecewise-constant-EMF step, Q_coil staged once to existing verified thermal sink and Q_load separate, energy ledger "
                "compensation 0, replay/conflict/stale/atomic rollback; free coordinate delegated to existing verified E2; spatial eddy/"
                "plate/FEM/skin-depth/proximity/nonlinear material/R(T) feedback/finite battery excluded; SPATIAL_EDDY_CURRENT=NOT_MODELED; "
                "no production/UE/Game/SAR integration, no broad overall eddy-current physics PASS; ngspice NOT_RUN_NOT_INSTALLED."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    fm = load("Evidence/spf-em-finite-magnet-reference-1.json") or {}
    current.append(
        {
            "id": "SPF-EM-FINITE-MAGNET-REFERENCE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic Pack 3 Gate A: bounded uniform prescribed finite cylinder/cuboid magnets field + fixed-M pair energy/force/torque",
            "status": fm.get("FINITE_MAGNET_FIELD_REFERENCE", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 Release/Debug deterministic GL surface-charge quadrature kernel/driver/native tests and in-process bench; explicit proper pose; fixed prescribed-M only; no UE/Game/SAR/production integration",
            "representations": ["finite_uniform_prescribed_magnet_field", "fixed_magnet_pair_interaction_energy_force_torque"],
            "processes": ["finite_magnet_field_query", "finite_magnet_pair_interaction", "pack3_remediation_diagnostics"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_finite_magnet.py", "Tests/test_pack3_remediation.py", "Core/tests/test_finite_magnet.cpp", "Tools/run_finite_magnet_gate.py", "Tools/run_pack3_remediation_diag.py"],
            "run_ids": [fm.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-em-finite-magnet-reference-1.json",
                "Evidence/spf-em-finite-magnet-benchmark-raw.json",
                "Evidence/spf-em-finite-magnet-corpus.json",
                "Evidence/spf-em-pack3-preflight.json",
                "Evidence/spf-em-pack3-evidence-manifest.json",
                "Evidence/spf-em-pack3-remediation-diagnostic.json",
                "Data/Reference/spf_em_finite_magnet_spec.json",
                "SPF-EM-FINITE-MAGNET-REFERENCE-1.md",
                "Core/python/spf/finite_magnet.py",
                "Core/python/spf/finite_magnet_suite.py",
                "Core/include/spf/FiniteMagnet.h",
                "Core/src/FiniteMagnet.cpp",
                "Core/cli/finite_magnet_driver.cpp",
                "Core/tests/test_finite_magnet.cpp",
            ],
            "decisive": (
                f"status={fm.get('status')} FINITE_MAGNET_FIELD_REFERENCE={fm.get('FINITE_MAGNET_FIELD_REFERENCE')} "
                f"FINITE_MAGNET_FIELD_NATIVE_PARITY={fm.get('FINITE_MAGNET_FIELD_NATIVE_PARITY')} "
                f"FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY={fm.get('FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY')} "
                f"INDUCED_RESPONSE={fm.get('INDUCED_RESPONSE')} parity_cases={fm.get('parity', {}).get('case_count')} "
                f"mismatch={fm.get('parity', {}).get('mismatch_count')} numeric_checks={fm.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={fm.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "VERIFIED_SCOPED field + fixed prescribed-M pair energy/force/torque only for uniform cylinder/cuboid magnets in vacuum "
                "with explicit dimensions/M/pose; equivalent surface magnetic-charge quadrature (no physical monopoles), near-boundary band "
                "refused, conservative bounding-sphere separated pair domain, action-reaction/torque balance and energy finite differences; "
                "interior away boundary B=mu0(H+M), exterior B=mu0H; self energy/holder work separated; cut/state transfer refused; forced near-contact "
                "refused; no far-field switch/conservative error bound NOT_PROVEN; induced material response/demagnetization/hysteresis NOT_MODELED "
                "separate Gate B; Magpylib NOT_RUN_NOT_INSTALLED; no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    mm = load("Evidence/spf-em-magnetic-material-response-1.json") or {}
    current.append(
        {
            "id": "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic Pack 3 Gate B: bounded scalar reversible linear/tanh and passive play-stop hysteresis material response with explicit N/V/fixed-T fixture",
            "status": mm.get("REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 Release/Debug scalar constitutive kernel/driver/native tests and in-process bench; explicit fixed-T parameter fixtures; existing verified thermal sink staging Python-only state orchestration; no catalog/Curie/vector/FEM/production integration",
            "representations": ["reversible_scalar_magnetic_material", "passive_play_hysteresis_material_state"],
            "processes": ["reversible_linear_tanh_demag_solve", "passive_play_stop_hysteresis_energy_dissipation", "thermal_staging_hysteresis_dissipation"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_magnetic_materials.py", "Core/tests/test_magnetic_materials.cpp", "Tools/run_magnetic_materials_gate.py"],
            "run_ids": [mm.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-em-magnetic-material-response-1.json",
                "Evidence/spf-em-magnetic-material-response-benchmark-raw.json",
                "Evidence/spf-em-magnetic-material-response-corpus.json",
                "Data/Reference/spf_em_magnetic_material_response_spec.json",
                "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1.md",
                "Core/python/spf/magnetic_materials.py",
                "Core/python/spf/magnetic_materials_suite.py",
                "Core/include/spf/MagneticMaterials.h",
                "Core/src/MagneticMaterials.cpp",
                "Core/cli/magnetic_materials_driver.cpp",
                "Core/tests/test_magnetic_materials.cpp",
            ],
            "decisive": (
                f"status={mm.get('status')} REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE={mm.get('REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE')} "
                f"PASSIVE_PLAY_HYSTERESIS={mm.get('PASSIVE_PLAY_HYSTERESIS')} MAGNETIC_MATERIAL_NATIVE_PARITY={mm.get('MAGNETIC_MATERIAL_NATIVE_PARITY')} "
                f"parity_cases={mm.get('parity', {}).get('case_count')} mismatch={mm.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={mm.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={mm.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "VERIFIED_SCOPED scalar/collinear homogeneous material with explicit N in [0,1], V>0, H_int=H_applied-N*M, B=mu0(H_int+M), "
                "reversible linear/tanh and passive Prandtl-Ishlinskii stop/play hysteresis with exact stored energy 0.5mu0 sum w y^2, "
                "demag energy 0.5mu0 N M^2, nonnegative dissipation mu0 sum w r |dy|, implicit monotone demag solve, energy/work/cycle "
                "H_int dB accounting compensation 0, thermal heat staged once to existing verified thermal sink/replay/conflict/stale/rollback; "
                "fixed explicit temperature range only; catalog magnetic parameters unknown/refused; Curie/temperature-dependent free energy/"
                "magnetocaloric NOT_MODELED; vector/domain/micromagnetic/FEM NOT_IMPLEMENTED; finite magnet coupling/cut/state transfer refused; "
                "Jiles-Atherton/Preisach fitting NOT_ADOPTED; no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    rlc = load("Evidence/spf-em-rlc-dynamics-1.json") or {}
    current.append(
        {
            "id": "SPF-EM-RLC-DYNAMICS-REFERENCE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic Pack 4 Gate A: bounded series RC/RL/RLC lumped transients with exact event splitting, independent work/heat ledger, lossless LC, Python state/thermal staging",
            "status": rlc.get("RLC_REFERENCE", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 Release/Debug numeric kernel/driver/tests/bench; Python-only state journal + existing verified thermal sink staging; no arbitrary topology/MNA/DAE/switches/spatial Maxwell/production integration",
            "representations": ["lumped_rc_rl_rlc_transient"],
            "processes": ["rc_charge_discharge", "rl_step_decay", "series_rlc_transient", "lossless_lc_exchange", "resistive_joule_heat"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_rlc.py", "Core/tests/test_rlc.cpp", "Tools/run_rlc_gate.py"],
            "run_ids": [rlc.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-em-rlc-dynamics-1.json",
                "Evidence/spf-em-rlc-dynamics-benchmark-raw.json",
                "Evidence/spf-em-rlc-dynamics-corpus.json",
                "Data/Reference/spf_em_rlc_dynamics_spec.json",
                "SPF-EM-RLC-DYNAMICS-REFERENCE-1.md",
                "Core/python/spf/rlc.py",
                "Core/python/spf/rlc_suite.py",
                "Core/include/spf/RLC.h",
                "Core/src/RLC.cpp",
                "Core/cli/rlc_driver.cpp",
                "Core/cli/rlc_bench.cpp",
                "Core/tests/test_rlc.cpp",
            ],
            "decisive": (
                f"status={rlc.get('status')} RLC_REFERENCE={rlc.get('RLC_REFERENCE')} "
                f"RLC_NATIVE_PARITY={rlc.get('RLC_NATIVE_PARITY')} RLC_THERMAL_JOURNAL={rlc.get('RLC_THERMAL_JOURNAL')} "
                f"RLC_NATIVE_TRANSACTION_PARITY={rlc.get('RLC_NATIVE_TRANSACTION_PARITY')} "
                f"parity_cases={rlc.get('parity', {}).get('case_count')} mismatch={rlc.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={rlc.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={rlc.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "VERIFIED_SCOPED bounded single-source lumped series RC/RL/RLC with prescribed piecewise-constant voltage source "
                "exact event split, q [C], i [A], flux L*i, exact 2x2/monomial matrix transitions, R=0 lossless exact Q=0, "
                "independent W_source/Q integrals and coil/load split, residual checked compensation 0, Python-only state "
                "journal/replay/conflict/stale/atomic thermal failure rollback and existing verified thermal sink staging; "
                "RLC_NATIVE_TRANSACTION_PARITY NOT_CLAIMED; arbitrary MNA/DAE/switches/semiconductors/topology jumps/spatial "
                "Maxwell not modeled; ngspice NOT_RUN_NOT_INSTALLED; no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    fst = load("Evidence/spf-em-finite-energy-storage-1.json") or {}
    current.append(
        {
            "id": "SPF-EM-FINITE-ENERGY-STORAGE-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Electromagnetic Pack 4 Gate B: bounded discharge-only finite energy reservoir coupled to resistor/RC/RL/RLC, exact depletion event split/atomic rollback, Python state journal/thermal",
            "status": fst.get("FINITE_ENERGY_STORAGE_REFERENCE", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 Release/Debug numeric kernel/driver/tests/bench; Python-only state journal + existing verified thermal sink staging; no battery chemistry/SoC/recharge/E2 motor coupling; no production/UE/Game/SAR integration",
            "representations": ["finite_discharge_only_energy_reservoir", "gate_a_series_rc_rl_rlc_load"],
            "processes": ["finite_reservoir_resistor_discharge", "finite_reservoir_rc_rl_rlc_coupling", "depletion_event_split_or_atomic_rollback", "source_internal_joule_heat"],
            "materials": ["Copper"],
            "test_names": ["Tests/test_finite_storage.py", "Core/tests/test_finite_storage.cpp", "Tools/run_finite_storage_gate.py"],
            "run_ids": [fst.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-em-finite-energy-storage-1.json",
                "Evidence/spf-em-finite-energy-storage-benchmark-raw.json",
                "Evidence/spf-em-finite-energy-storage-corpus.json",
                "Data/Reference/spf_em_finite_energy_storage_spec.json",
                "SPF-EM-FINITE-ENERGY-STORAGE-1.md",
                "Core/python/spf/finite_storage.py",
                "Core/python/spf/finite_storage_suite.py",
                "Core/include/spf/FiniteStorage.h",
                "Core/src/FiniteStorage.cpp",
                "Core/cli/finite_storage_driver.cpp",
                "Core/cli/finite_storage_bench.cpp",
                "Core/tests/test_finite_storage.cpp",
            ],
            "decisive": (
                f"status={fst.get('status')} FINITE_ENERGY_STORAGE_REFERENCE={fst.get('FINITE_ENERGY_STORAGE_REFERENCE')} "
                f"FINITE_ENERGY_STORAGE_NATIVE_PARITY={fst.get('FINITE_ENERGY_STORAGE_NATIVE_PARITY')} "
                f"FINITE_ENERGY_STORAGE_STATE_JOURNAL={fst.get('FINITE_ENERGY_STORAGE_STATE_JOURNAL')} "
                f"FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY={fst.get('FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY')} "
                f"parity_cases={fst.get('parity', {}).get('case_count')} mismatch={fst.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={fst.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={fst.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "VERIFIED_SCOPED bounded discharge-only finite electrical reservoir E_available/E_capacity, constant V_oc + R_int, "
                "i_max/P_terminal limits, coupled resistor/RC/RL/RLC; exact resistor depletion event split with terminal zero state or "
                "atomic rollback refusal with admissible bound; RC/RL/RLC and RLC overdamped/critical zero-initial only; no free clamp; "
                "full closed ledger delta E_res + delta U + Q_internal + Q_coil + Q_load=0 terminal work not double counted compensation 0; "
                "Python-only state journal/thermal sink Q_internal staged once; battery chemistry/SoC/recharge/E2 motor coupling NOT_RUN "
                "or refused; native transaction parity NOT_CLAIMED; ngspice NOT_RUN_NOT_INSTALLED; no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    stg = load("Evidence/spf-spatial-thermal-conduction-1.json") or {}
    current.append(
        {
            "id": "SPF-SPATIAL-THERMAL-CONDUCTION-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Pack 5-7 Gate A: bounded finite control-volume thermal conduction graph (1D slab/small orthogonal 2D), symmetric conductance edges, flux/temp/Dirichlet external reservoir ledger, existing verified enthalpy/phase model, Python state journal",
            "status": stg.get("SPATIAL_THERMAL_CONDUCTION_REFERENCE", "FAIL"),
            "source_commit": "d737d47a310926d629fcc4bb116c65addcd1e052",
            "spf_version": "0.1.0",
            "configuration": "Standalone Python reference + MSVC C++17 Release/Debug typed kernel/driver/tests/bench; explicit constant-C fixture or existing verified enthalpy/phase model; Python-only state journal/topology revision; no arbitrary FEM/CFD/mixed SPH/production/UE integration",
            "representations": ["finite_control_volume_thermal_graph"],
            "processes": ["thermal_conduction_edges", "insulated_flux_prescribed_temperature_dirichlet_boundaries", "phase_enthalpy_plateau"],
            "materials": ["Copper", "Water"],
            "test_names": ["Tests/test_spatial_thermal.py", "Core/tests/test_spatial_thermal.cpp", "Tools/run_spatial_thermal_gate.py"],
            "run_ids": [stg.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-spatial-thermal-conduction-1.json",
                "Evidence/spf-spatial-thermal-conduction-benchmark-raw.json",
                "Evidence/spf-spatial-thermal-conduction-corpus.json",
                "Data/Reference/spf_spatial_thermal_conduction_spec.json",
                "SPF-SPATIAL-THERMAL-CONDUCTION-1.md",
                "Core/python/spf/spatial_thermal.py",
                "Core/python/spf/spatial_thermal_suite.py",
                "Core/include/spf/SpatialThermal.h",
                "Core/src/SpatialThermal.cpp",
                "Core/cli/spatial_thermal_driver.cpp",
                "Core/cli/spatial_thermal_bench.cpp",
                "Core/tests/test_spatial_thermal.cpp",
            ],
            "decisive": (
                f"status={stg.get('status')} SPATIAL_THERMAL_CONDUCTION_REFERENCE={stg.get('SPATIAL_THERMAL_CONDUCTION_REFERENCE')} "
                f"SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY={stg.get('SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY')} "
                f"THERMAL_GRAPH_STATE_JOURNAL={stg.get('THERMAL_GRAPH_STATE_JOURNAL')} "
                f"parity_cases={stg.get('parity', {}).get('case_count')} mismatch={stg.get('parity', {}).get('mismatch_count')} "
                f"numeric_checks={stg.get('parity', {}).get('numeric_checks')} "
                f"max_error_to_tolerance={stg.get('parity', {}).get('max_error_to_tolerance_ratio')}"
            ),
            "applicability_boundaries": (
                "VERIFIED_SCOPED bounded finite control-volume graph only (1D slab/small orthogonal 2D examples, not arbitrary FEM/CFD); "
                "explicit symmetric conductance edges via explicit G or series half-cell geometry/contact/k; zero G insulated; "
                "constant-C explicit fixture or existing verified thermal enthalpy/phase model (no duplicated latent heat; clamp/out-of-range refused); "
                "flux/prescribed-temperature/Dirichlet external reservoir ledger source once residual checked compensation 0; "
                "conservative explicit substep stability estimate/auto substeps/budget refusal; Python-only state journal/topology revision/rollback; "
                "homogeneous conservative split guard only; mixed-resolution SPH MIXED_RESOLUTION_UNSUPPORTED; no production/UE/Game/SAR integration."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sft = load("Evidence/spf-coupled-native-state-transactions-1.json") or {}
    current.append({"id":"SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1","kind":"CURRENT_SPF_RESULT","subsystem":"Pack 5-7 Gate B: native typed stateful facade/coupled finite-source E2 slider/thermal staging/snapshots/hysteresis/RLC/conduction transactions","status":sft.get("NATIVE_STATEFUL_FACADE","FAIL"),"source_commit":"37e777aeda037f182b985b2f0f29a46fe9edd7f3","spf_version":"0.1.0","configuration":"Standalone Python reference + MSVC C++17 Release/Debug native stateful facade; no production/UE/Game/SAR integration","representations":["native_stateful_transaction"],"processes":["prepare_commit_abort_transaction","coupled_finite_source_e2_slider","thermal_joule_staging","snapshot_roundtrip_restart"],"materials":["Copper"],"test_names":["Tests/test_stateful_facade.py","Core/tests/test_stateful_facade.cpp","Tools/run_stateful_facade_gate.py"],"run_ids":[sft.get("generated_at_utc",now)],"evidence_paths":["Evidence/spf-coupled-native-state-transactions-1.json","Evidence/spf-coupled-native-state-transactions-benchmark-raw.json","Evidence/spf-coupled-native-state-transactions-corpus.json","Data/Reference/spf_coupled_native_state_transactions_spec.json","SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1.md"],"decisive":"native stateful facade and coupled finite-source E2 slider parity scoped verified; snapshot roundtrip/restart; no production/UE/Game/SAR","applicability_boundaries":"Bounded facade/conduction constant-C native transaction/coupled translational reluctance slider only; verified-material conduction native stateful NOT_CLAIMED; prescribed external field closed NOT_CLAIMED; Chaos inertia mismatch documented contract only; no production/UE/Game/SAR.","transferable_to_spf":True,"generated_at_utc":now})

    gci = load("Evidence/spf-integration-readiness-1.json") or {}
    current.append({
        "id": "SPF-INTEGRATION-READINESS-1",
        "kind": "CURRENT_SPF_RESULT",
        "subsystem": "Pack 5-7 Gate C: public C++17 consumer/CMake install-export, state/snapshot contracts, TerraLab handoff, boundaries, performance extract, archive/verify freeze",
        "status": gci.get("status", "FAIL"),
        "source_commit": "7b8a8d79edf616a963dea2d266817f728838c3b2",
        "spf_version": "0.1.0",
        "configuration": "Standalone SPF public C++17 spf::core consumer (MSVC Release+Debug), Python reference/tests, no UE/Game/SAR runtime integration",
        "representations": ["native_stateful_transaction", "spf_state_v1_snapshot"],
        "processes": ["public_cmake_consumer", "state_transaction_contract", "archive_reproducibility", "terralab_handoff"],
        "materials": ["Copper", "Water"],
        "test_names": ["Tests/test_integration_readiness.py", "Core/tests/test_integration_contract.cpp", "Integration/TerraLab/consumer/main.cpp", "Tools/run_integration_readiness_gate.py"],
        "run_ids": [gci.get("generated_at_utc", now)],
        "evidence_paths": ["Evidence/spf-integration-readiness-1.json", "Evidence/spf-integration-readiness-consumer-benchmark-raw.json", "Evidence/spf-integration-readiness-gate-c-preflight.json", "Integration/TerraLab/manifest.json", "SPF-INTEGRATION-READINESS-1.md"],
        "decisive": "public consumer Release/Debug 28/28 each; native Release 438 unique (Debug 366 separate); ASan contract+consumer PASS, UBSan NOT_RUN exact link mismatch; archive twice + offline consumer build PASS; local candidate ready pending independent review; no production/UE/Game/SAR integration",
        "applicability_boundaries": "Frozen Gate C handoff only; native constant-C conduction transaction; verified-material native stateful NOT_CLAIMED; external field closed REFUSED; Chaos inertia documented open; SAR 10 decisions unresolved/no v2.2/no actuator; no live integration; independent review PENDING.",
        "transferable_to_spf": True,
        "generated_at_utc": now
    })

    ue_runtime = load("Evidence/spf-ue-runtime-validation-1-runtime.json") or {}
    current.append(
        {
            "id": "SPF-UE-RUNTIME-VALIDATION-1-RUNTIME",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPF-UE-RUNTIME-VALIDATION-1 R1 real UE 5.8.4 / D3D12 isolated runtime validation (PARTIAL scoped)",
            "status": ue_runtime.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Isolated disposable SPF-UE-Lab host (owner slot allocated); real UE 5.8.4 Development Editor build, staged canonical SPF Core exact-byte adapter via spf::ComputeCut/ValidateProposal, 4/4 NullRHI automation, real D3D12 windowed game run on RTX 3060 5944MB, collision/Chaos simulation, 5+30 benchmarks, 600-cycle stability; no production integration",
            "representations": ["ue_spf_matter_lab_adapter", "procedural_mesh_convex_collision", "real_d3d12_interactive_demo"],
            "processes": ["matter_separation_cut_ue_runtime"],
            "materials": ["Water", "Copper", "Granite", "Quartz"],
            "test_names": ["SangiusPhysics.Lab.CoreIdentity", "SangiusPhysics.Lab.CubeCutParity", "SangiusPhysics.Lab.PiecewiseRigidRepeated", "SangiusPhysics.Lab.NegativeControls", "Tests/test_spf_ue_runtime_validation_runtime.py"],
            "run_ids": [ue_runtime.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-ue-runtime-validation-1-runtime.json",
                "Evidence/spf-ue-runtime-validation-benchmark-raw.json",
                "Evidence/spf-ue-runtime-validation-runtime-manifest.json",
                "Evidence/ue-runtime-validation-automation-5.log",
                "Evidence/ue-runtime-validation-rhi-game-4.log",
                "Evidence/ue-runtime-validation-rhi-negcollision.log",
                "Evidence/ue-runtime-validation-rhi-bench.log",
                "Evidence/ue-runtime-validation-rhi-stability.log",
                "Evidence/ue-runtime-validation-before.png",
                "Evidence/ue-runtime-validation-after-cut.png",
                "SPF-UE-RUNTIME-VALIDATION-1-RUNTIME.md",
                "SPF-UE-RUNTIME-VALIDATION-1-R0-RATIFICATION.md",
                "Unreal/SPF-UE-Lab/docs/HOST-BUILD-AND-RUN.md",
                "Tests/test_spf_ue_runtime_validation_runtime.py",
            ],
            "decisive": (
                f"status={ue_runtime.get('status')} overall={ue_runtime.get('overall_verdict', {}).get('status')} "
                f"UE_CORE_RUNTIME_VERIFIED_SCOPED={ue_runtime.get('overall_verdict', {}).get('UE_CORE_RUNTIME_VERIFIED_SCOPED')} "
                f"UE_BUILD={ue_runtime.get('status_matrix', {}).get('UE_BUILD', {}).get('status')} "
                f"UE_REAL_RHI_RUN={ue_runtime.get('status_matrix', {}).get('UE_REAL_RHI_RUN', {}).get('status')} "
                f"UE_COLLISION={ue_runtime.get('status_matrix', {}).get('UE_COLLISION', {}).get('status')} "
                f"UE_MATERIAL_INVARIANTS={ue_runtime.get('status_matrix', {}).get('UE_MATERIAL_INVARIANTS', {}).get('status')} "
                f"UE_STABILITY={ue_runtime.get('status_matrix', {}).get('UE_STABILITY', {}).get('status')} "
                f"UE_OPTIONAL_BACKEND={ue_runtime.get('status_matrix', {}).get('UE_OPTIONAL_BACKEND', {}).get('status')} "
                f"UE_PACKAGE={ue_runtime.get('status_matrix', {}).get('UE_PACKAGE', {}).get('status')}"
            ),
            "applicability_boundaries": (
                "PARTIAL_RUNTIME_VERIFIED_SCOPED only (not UE_CORE_RUNTIME_VERIFIED_SCOPED): real UE 5.8.4 D3D12 run and collision/sim/mass/COM readback work, "
                "but exact full inertia tensor handoff via public Chaos API is unavailable/measured mismatch, full in-UE free-motion conservation readback and complete performance telemetry not measured; "
                "optional backend UE integration, thermal, SPH diagnostic, uniform patch, package, UE adapter sanitizer remain NOT_RUN; owner ratification PENDING; "
                "no production integration/SPH stepping/SAR actuator; GENERAL_MESH_BACKEND=EXPERIMENTAL, PHYSICAL_CUTTING_LAW=NOT_MODELED, UE_SPEEDUP=NOT_MEASURED, "
                "SAR_SCHEMA_MATCH=false, SAR_migration=PARTIAL, runtime_integration=false, ACTUATOR_GRANT=NONE_IN_THIS_GATE, automatic_actuator=false; Game/SAR/WMS read-only untouched."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    ue_prep = load("Evidence/spf-ue-runtime-validation-1.json") or {}
    current.append(
        {
            "id": "SPF-UE-RUNTIME-VALIDATION-1-R0-R1-PREP",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPF-UE-RUNTIME-VALIDATION-1 R0 limited-scope ratification + R1 isolated UE harness preparation (BLOCKED_OWNER_SLOT)",
            "status": ue_prep.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "R0 ratified local bounded optional homogeneous adoption at 5128b6d; R1 light preparation only, isolated SPF-UE-Lab host, no UE build/shader/editor/PIE/D3D12/benchmark executed; owner slot not allocated",
            "representations": ["ue_test_host_template", "native_spf_core_staged_adapter_source_only", "owner_decision_packet"],
            "processes": ["spf_ue_runtime_validation_preparation"],
            "materials": ["Water", "Copper", "Granite", "Quartz"],
            "test_names": ["Tests/test_spf_ue_runtime_validation_prep.py", "Tools/run_spf_ue_runtime_validation_r0_gate.py", "Tools/run_spf_ue_runtime_validation_gate.py"],
            "run_ids": [ue_prep.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/spf-ue-runtime-validation-1.json",
                "Evidence/spf-ue-runtime-validation-manifest.json",
                "Evidence/spf-ue-runtime-validation-r0-ratification.json",
                "Data/Reference/spf_ue_runtime_validation_spec.json",
                "Evidence/spf-sar-owner-decision-packet.json",
                "SPF-SAR-OWNER-DECISION-PACKET-1.md",
                "SPF-UE-RUNTIME-VALIDATION-1.md",
                "SPF-UE-RUNTIME-VALIDATION-1-R0-RATIFICATION.md",
                "Unreal/SPF-UE-Lab/docs/HOST-BUILD-AND-RUN.md",
                "Tests/test_spf_ue_runtime_validation_prep.py",
            ],
            "decisive": (
                f"R0={ue_prep.get('R0_ratification', {}).get('status')} R0_commit={ue_prep.get('R0_ratification', {}).get('commit')} "
                f"R1={ue_prep.get('status')} owner_slot={ue_prep.get('owner_slot_status')} "
                f"UE_CORE_RUNTIME_VERIFIED_SCOPED={ue_prep.get('R1_ue_validation', {}).get('UE_CORE_RUNTIME_VERIFIED_SCOPED')} "
                f"UE_BUILD={ue_prep.get('status_matrix', {}).get('UE_BUILD', {}).get('status')} "
                f"SPF_NATIVE_REGRESSION={ue_prep.get('status_matrix', {}).get('SPF_NATIVE_REGRESSION', {}).get('status')} "
                f"SANITIZERS={ue_prep.get('status_matrix', {}).get('SANITIZERS', {}).get('status')} "
                f"ISOLATION={ue_prep.get('status_matrix', {}).get('ISOLATION', {}).get('status')} "
                f"NEW_SPF_PIN={ue_prep.get('baseline', {}).get('NEW_SPF_PIN')}"
            ),
            "applicability_boundaries": (
                "R0_SCOPE_RATIFIED_LOCAL strict bounded scope at 4ccfd92/5128b6d; R1 BLOCKED_OWNER_SLOT; no UE build/run; "
                "prepared host source-only/uncompiled is NOT UE PASS; no fake screenshots/timings; all UE execution statuses BLOCKED_OWNER_SLOT/NOT_RUN; "
                "owner decision packet read-only from register (10 policy decisions + F-01/03/08 separate), no register change/new pin; "
                "SPF-SAR-2.1 pin 4333410 unchanged; SAR_SCHEMA_MATCH=false, SAR_migration=PARTIAL, runtime_integration=false; "
                "PRODUCTION_INTEGRATION=NOT_STARTED_OFF, PRODUCTION_SPH_STEPPING=OFF, MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED, "
                "PHYSICAL_CUTTING_LAW=NOT_MODELED, UE_SPEEDUP=NOT_MEASURED, ACTUATOR_GRANT=NONE_IN_THIS_GATE, automatic_actuator=false, "
                "GENERAL_MESH_BACKEND=EXPERIMENTAL; Game/SAR/WMS/ARS/WGS read-only untouched."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    adoption = load("Evidence/matter-separation-backend-homogeneous-adoption.json") or {}
    current.append(
        {
            "id": "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Optional homogeneous general-mesh backend adoption readiness (OFF-default C++ adapter/library/driver/tests, pinned Manifold cache, B0 remediation)",
            "status": adoption.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Bounded SPF-only opt-in adoption readiness; parent A blocked commit 24e374c; optional OFF-default Core CMake target with explicit verified local cache; no production/UE/Game/SAR integration; no mandatory dependency",
            "representations": ["functional_geometry_adapter", "homogeneous_constant_state_transfer_boundary", "local_reference_ledger"],
            "processes": ["matter_separation_backend_adoption"],
            "materials": ["Water", "Copper"],
            "test_names": ["Tests/test_matter_separation_backend_homogeneous_adoption.py", "Core/tests/test_matter_separation_backend.cpp",
                           "Tests/test_matter_separation_backend_boundary.py", "Tools/run_matter_separation_backend_adoption_gate.py"],
            "run_ids": [adoption.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/matter-separation-backend-homogeneous-adoption.json",
                "Evidence/matter-separation-backend-adoption-build.json",
                "Evidence/matter-separation-backend-sanitizers.json",
                "Evidence/matter-separation-backend-adoption-benchmark-raw.json",
                "Evidence/matter-separation-backend-adoption-issues.json",
                "Data/Reference/matter_separation_backend_homogeneous_adoption_spec.json",
                "Core/include/spf/MatterSeparationBackend.h",
                "Core/src/MatterSeparationBackend.cpp",
                "Core/cli/matter_separation_backend_driver.cpp",
                "Core/tests/test_matter_separation_backend.cpp",
                "Tools/build_matter_separation_backend_optional.py",
                "Tools/run_matter_separation_backend_sanitizers.py",
                "Tools/matter_separation_backend_adoption_benchmark.py",
                "Tools/run_matter_separation_backend_adoption_gate.py",
                "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1.md",
                "Tests/test_matter_separation_backend_homogeneous_adoption.py",
            ],
            "decisive": (
                f"status={adoption.get('status')} BACKEND_HOMOGENEOUS_ADOPTION_READY_LOCAL={adoption.get('BACKEND_HOMOGENEOUS_ADOPTION_READY_LOCAL')} "
                f"checks_pass={all(adoption.get('checks', {}).values())} failures={adoption.get('checks_failed')} "
                f"build={adoption.get('dependency', {}).get('status')} sanitizers={adoption.get('sanitizers', {}).get('status')} "
                f"benchmark={adoption.get('adoption_benchmark', {}).get('status')} "
                f"integrated_82={adoption.get('integrated_driver_82_corpus', {}).get('status')} "
                f"issue_ids={adoption.get('issue_ledger', {}).get('issue_ids')} "
                f"UE_SPEEDUP={adoption.get('preserved_statuses', {}).get('UE_SPEEDUP')}"
            ),
            "applicability_boundaries": (
                "BOUNDED OPT-IN ADOPTION READINESS LOCAL ONLY; owner scope ratification pending; GENERAL_MESH_BACKEND=EXPERIMENTAL; "
                "optional C++ adapter geometry split only; homogeneous constant-state physical transfer in SPF boundary layer with independent signed-tetra oracle; "
                "heterogeneous non-convex physical transfer refused; geometry-only distinct/no transfer; no production/UE/Game/SAR integration; "
                "PHYSICAL_CUTTING_LAW=NOT_MODELED, compensation_J=0; PRODUCTION_INTEGRATION=NOT_STARTED_OFF; PRODUCTION_SPH_STEPPING=OFF; "
                "MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED; ACTUATOR_GRANT=NONE_IN_THIS_GATE; automatic_actuator=false; "
                "SAR_migration=PARTIAL; SAR_SCHEMA_MATCH=false; runtime_integration=false. Sanitizers ASan/UBSan-trap listed targets/bounded probes only; "
                "upstream C4244 recorded no suppression; historical core memory metric fixed with labeled new evidence; dependency A remains BLOCKED_OWNER_DECISION."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sar_norm2 = load("Evidence/sar-contract-normative-remediation-2.json") or {}
    current.append(
        {
            "id": "SPF-SAR-CONTRACT-NORMATIVE-REMEDIATION-2",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPF <-> SAR normative remediation decision gate (independent re-audit F-01..F-13 / D-01..D-14)",
            "status": sar_norm2.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "SPF-only preflight/reproduction/decision register; audit manifest verified; pinned v2.1 reference; no SAR code executed or modified; no normative publication",
            "representations": ["sar_normative_decision_register", "pinned_spf_sar_2_1_reference"],
            "processes": ["sar_contract_normative_remediation_decision"],
            "materials": [],
            "test_names": ["Tests/test_sar_contract_normative_remediation_2.py", "Tools/run_sar_contract_normative_remediation_gate.py"],
            "run_ids": [sar_norm2.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sar-contract-normative-remediation-2.json",
                "Data/Reference/sar_contract_normative_remediation_spec.json",
                "Integration/SAR/spf-sar-normative-decision-register-2.json",
                "SPF-SAR-CONTRACT-NORMATIVE-REMEDIATION-2.md",
                "Tests/test_sar_contract_normative_remediation_2.py",
                "Tools/run_sar_contract_normative_remediation_gate.py",
            ],
            "decisive": (
                f"status={sar_norm2.get('status')} audit_manifest={sar_norm2.get('audit_inputs', {}).get('manifest_verification', {}).get('status')} "
                f"owner_decisions_required={sar_norm2.get('decision_register', {}).get('owner_decisions_required')} "
                f"NEW_SPF_PIN={sar_norm2.get('new_spf_pin')} NEW_SPF_TAG={sar_norm2.get('new_spf_tag')} "
                f"SAR_SCHEMA_MATCH={sar_norm2.get('preserved_statuses', {}).get('SAR_SCHEMA_MATCH')} "
                f"SAR_migration={sar_norm2.get('preserved_statuses', {}).get('SAR_migration')}"
            ),
            "applicability_boundaries": (
                "BLOCKED_OWNER_DECISION: no v2.2 schema/spec/reference/fixtures/tag published; historical v1/v2/v2.1 immutable; "
                "10 normative decisions require owner resolution (F-02,F-04,F-05,F-06,F-07,F-09,F-10,F-11,F-12,F-13); "
                "F-01/F-03/F-08 are defect/clarification items; SAR implementation and independent re-audit remain separate; "
                "SAR_SCHEMA_MATCH=false, SAR_migration=PARTIAL, runtime_integration=false, actuator_grant=NONE_IN_THIS_GATE, automatic_actuator=false."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    backend = load("Evidence/matter-separation-backend-boundary.json") or {}
    current.append(
        {
            "id": "SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Bounded general-mesh backend boundary research (Manifold v4.0.0 optional probe, Shewchuk orient3d predicate probe, independent Fraction oracles, physical-transfer barrier)",
            "status": backend.get("RESEARCH_EXECUTED", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Standalone research gate; optional isolated Manifold v4.0.0 (Apache-2.0) static probe Release+Debug in temp cache + public-domain Shewchuk predicates.c clang-cl /fp:precise orient3d probe; default SPF build offline/unmodified; no production integration",
            "representations": ["general_closed_oriented_2manifold_mesh", "homogeneous_constant_state_candidate", "shewchuk_orient3d_sign_classification"],
            "processes": ["matter_separation_backend_boundary_research"],
            "materials": ["Water", "Copper"],
            "test_names": ["Tests/test_matter_separation_backend_boundary.py", "Tools/run_matter_separation_backend_gate.py", "Tools/matter_separation_core_parity.py"],
            "run_ids": [backend.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/matter-separation-backend-boundary.json",
                "Evidence/matter-separation-backend-benchmark-raw.json",
                "Evidence/matter-separation-backend-manifold-build.json",
                "Evidence/matter-separation-backend-shewchuk-build.json",
                "Data/Reference/matter_separation_backend_boundary_spec.json",
                "Data/Reference/matter_separation_backend_corpus.json",
                "Experiments/MatterSeparationBackend/PROVENANCE.md",
                "Core/python/spf/matter_separation_backend_boundary.py",
                "Tools/build_matter_separation_backend_corpus.py",
                "Tools/build_manifold_backend_probe.py",
                "Tools/build_shewchuk_backend_probe.py",
                "Tools/run_matter_separation_backend_gate.py",
                "SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1.md",
                "Tests/test_matter_separation_backend_boundary.py",
            ],
            "decisive": (
                f"RESEARCH_EXECUTED={backend.get('RESEARCH_EXECUTED')} "
                f"GEOMETRY_BACKEND_CANDIDATE={backend.get('GEOMETRY_BACKEND_CANDIDATE')} "
                f"MATERIAL_TRANSFER_CANDIDATE={backend.get('MATERIAL_TRANSFER_CANDIDATE')} "
                f"CANDIDATE_ACCEPTANCE={backend.get('CANDIDATE_ACCEPTANCE')} "
                f"corpus={backend.get('corpus_evaluation', {}).get('case_count')} "
                f"mismatches={backend.get('corpus_evaluation', {}).get('mismatch_count')} "
                f"worst_ratio={backend.get('corpus_evaluation', {}).get('max_error_to_tolerance_ratio')} "
                f"shewchuk={backend.get('shewchuk_probe', {}).get('status')} "
                f"asan={backend.get('sanitizers', {}).get('asan', {}).get('status')} "
                f"ubsan={backend.get('sanitizers', {}).get('ubsan', {}).get('status')} "
                f"UE_SPEEDUP={backend.get('preserved_statuses', {}).get('UE_SPEEDUP')}"
            ),
            "applicability_boundaries": (
                "Standalone bounded research only: closed oriented 2-manifold triangle meshes within declared budgets, "
                "geometry-only probe; homogeneous constant-state physical transfer candidate only in local reference ledger; "
                "heterogeneous non-convex physical transfer explicitly REFUSED (geometry-only allowed with unverified/not-transferred provenance); "
                "Manifold vertex properties/faceID/runOriginalID are surface/provenance only not volumetric material regions; "
                "Shewchuk exact predicate only classifies orient3d sign, not construction/caps/volume/transfer; "
                "CGAL comparative-only not copied/embedded, OpenVDB future note only; GENERAL_MESH_BACKEND remains EXPERIMENTAL; "
                "PHYSICAL_CUTTING_LAW=NOT_MODELED; PRODUCTION_INTEGRATION=NOT_STARTED_OFF; PRODUCTION_SPH_STEPPING=OFF; "
                "MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED; ACTUATOR_GRANT=NONE_IN_THIS_GATE; automatic_actuator=false; "
                "SAR_migration=PARTIAL; SAR_SCHEMA_MATCH=false; ASan only isolated Shewchuk probe, UBSan NOT_RUN reason; no UE/FPS claim."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    tb_audit = load("Evidence/thermal-bridge-audit.json") or {}
    sar_audit = load("Evidence/sar-compatibility-audit.json") or {}
    current.append(
        {
            "id": "SPF-INTEGRATION-AUDITS-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Thermal-bridge staging/revision audit + SAR read-only compatibility audit",
            "status": "PASS" if (tb_audit.get("status") == "PASS" and sar_audit.get("status") == "PASS") else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Read-only source/filesystem/git inspection; no bridge or SAR modification",
            "representations": ["thermal_snapshot_contract", "sar_interface_contract"],
            "processes": [],
            "materials": ["Water"],
            "test_names": ["Tests/test_sph_pressure_energy.py::IntegrationAuditTests"],
            "run_ids": [tb_audit.get("generated_at_utc", now), sar_audit.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/thermal-bridge-audit.json",
                "Evidence/sar-compatibility-audit.json",
                "Evidence/core-staging.json",
            ],
            "decisive": (
                f"staged_entries={tb_audit.get('staging', {}).get('entry_count')} "
                f"sync_check={tb_audit.get('staging', {}).get('sync_check_returncode')} "
                f"direct_ubt_bypasses={tb_audit.get('drift_enforcement', {}).get('direct_ubt_bypasses_check')} "
                f"revision={tb_audit.get('material_revision_and_solver', {}).get('revision_format')} "
                f"fnv1a64={tb_audit.get('material_revision_and_solver', {}).get('checksum_algorithm')} "
                f"sar_head={(sar_audit.get('sar_git_observation', {}).get('head') or '')[:12]} "
                f"sar_verdict={sar_audit.get('sar_assessment_file', {}).get('verdict')} "
                f"fixture_enum_errors={len(sar_audit.get('spf_contract_read', {}).get('fixture_schema_cost_errors', []))}"
            ),
            "applicability_boundaries": (
                "Audit only: records direct-UBT staging-check bypass and revision-hash limitations as known issues; SAR observed "
                "read-only (external head recorded in Evidence/sar-compatibility-audit.json; moved during gate) with external "
                "worktree changes; SPF fixture/schema cost-status enum defect registered for separate gate; mandatory support "
                "invariant preserved; no runtime integration or actuator."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    snap = load("Evidence/thermal-snapshot.json") or {}
    current.append(
        {
            "id": "SPF-THERMAL-SNAPSHOT-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Thermal snapshot/replay contract (Model/State/Solver + checksum)",
            "status": snap.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Compiled C++ thermal core snapshot command + independent Python canonicalization/FNV-1a64 check + oracle + MCP tool",
            "representations": ["lumped_material_state"],
            "processes": ["apply_thermal_energy", "snapshot_replay"],
            "materials": ["Water", "Copper"],
            "test_names": ["Tests/test_thermal_contract.py", "Tests/test_mcp_protocol.py"],
            "run_ids": [snap.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/thermal-snapshot.json",
                "Core/cli/main.cpp",
                "Core/python/spf/experiments.py",
                "Tests/test_thermal_contract.py",
            ],
            "decisive": (
                f"schema={snap.get('schema_version')} water_replay_verified={snap.get('water_replay', {}).get('verified')} "
                f"water_checksums={snap.get('water_replay', {}).get('checksums')} "
                f"copper_checksum={snap.get('copper_snapshot', {}).get('checksum', {}).get('value')} "
                f"cooling_clamp={snap.get('edge_audit', {}).get('cooling_clamp_ledger_status')} "
                f"cpp_snapshot_tests={snap.get('cpp_snapshot_tests_passed')}/{snap.get('cpp_snapshot_tests_failed')}"
            ),
            "applicability_boundaries": "Lumped thermal float32 solver contract only; FNV-1a64 is change detection for deterministic recomputation, not cryptographic security or cross-platform bitwise determinism proof; no UE runtime claim.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    oc = load("Evidence/opencode-client.json") or {}
    current.append(
        {
            "id": "SPF-CLIENT-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Real OpenCode MCP client integration",
            "status": "PASS" if oc.get("status") == "PASS" else "FAIL",
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "OpenCode Desktop CLI v2.4.5 --standalone, project-local opencode.json launching isolated venv, model deepseek/deepseek-flash",
            "representations": [],
            "processes": [],
            "materials": ["Water"],
            "test_names": ["independent OpenCode onboarding session", "Tests/test_client_config.py"],
            "run_ids": [oc.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/opencode-client.json",
                "Evidence/opencode-onboarding-session.jsonl",
                "MCP/OpenCode/opencode.json",
            ],
            "decisive": (
                f"tool_calls={oc.get('tool_call_count')} sessions={oc.get('sessions')} "
                f"final={oc.get('parsed_final')} schema_baseline_tools_18={oc.get('checks', {}).get('schema_baseline_tools_18')}"
            ),
            "applicability_boundaries": "Real isolated CLI agent session via project-local config; no global config/credentials modified; 18 baseline tools were visible at capture time before later additive tools; not a GUI test and not a general client compatibility guarantee.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    rep3d = load("Evidence/representation-3d-research.json") or {}
    rep3d_fair = rep3d.get("metrics", {}).get("fairness", {})
    current.append(
        {
            "id": "SPF-REP-3D-RESEARCH",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Representation/residency 3D research (dormant, persistent, multi-body fairness)",
            "status": rep3d.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Independent Python research model; no C++/UE/Chaos integration",
            "representations": ["3d_residency_research", "dormant_body_support", "persistent_material_identity"],
            "processes": ["representation_residency_3d_research", "required_cell_budget_fairness"],
            "materials": [],
            "test_names": ["Tests/test_representation_3d_research.py", "SPF-REP-3D-RESEARCH"],
            "run_ids": [rep3d.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/representation-3d-research.json",
                "Core/python/spf/representation_3d.py",
                "Tests/test_representation_3d_research.py",
                "SPF-REPRESENTATION-3D-RESEARCH.md",
            ],
            "decisive": (
                f"checks_pass={all(rep3d.get('checks', {}).values())} "
                f"scope={rep3d.get('scope')} production_gate_cleared={rep3d.get('production_gate_cleared')} "
                f"protected_invariant={rep3d.get('checks', {}).get('mandatory_support_never_aged_or_rotated')} "
                f"mandatory_over_cap={rep3d_fair.get('mandatory_over_cap', {}).get('admission_status')} "
                f"fifo_optional_max_starvation={rep3d_fair.get('fifo', {}).get('optional_max_consecutive_ungranted_ticks')} "
                f"fifo_optional_granted={rep3d_fair.get('fifo', {}).get('ever_granted_optional_cells')} "
                f"aging_optional_max_starvation={rep3d_fair.get('aging', {}).get('optional_max_consecutive_ungranted_ticks')} "
                f"aging_optional_granted={rep3d_fair.get('aging', {}).get('ever_granted_optional_cells')}"
            ),
            "applicability_boundaries": "Research model only; not integrated into C++ SPF-REP-1, not a solver, not UE/Chaos verification; no production gate cleared; Chaos collider-swap wake/A1 still unverified; no performance claim.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    staging = load("Evidence/core-staging.json") or {}
    current.append(
        {
            "id": "SPF-CORE-STAGING",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Canonical Core -> UE generated staging hash correspondence",
            "status": staging.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Tools/sync_spf_core_to_ue.py --write/--check; UBT compiles exact-byte staged Core thermal TUs in SangiusPhysicsRuntime",
            "representations": ["lumped_material_state"],
            "processes": ["thermal_single_phase_heating", "thermal_phase_transition_fusion", "thermal_phase_transition_boiling"],
            "materials": [],
            "test_names": ["Tools/sync_spf_core_to_ue.py --check", "Tests/test_core_staging.py"],
            "run_ids": [staging.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/core-staging.json",
                "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusCoreStaging/STAGING-MANIFEST.json",
                "Tools/sync_spf_core_to_ue.py",
            ],
            "decisive": (
                f"checked={len(staging.get('entries', []))} returncode={staging.get('returncode')} "
                f"status={staging.get('status')}"
            ),
            "applicability_boundaries": "Build/source-correspondence gate only: exact staged copies of canonical Core thermal TUs are compiled by UBT; fail-on-drift before every build. No formula duplication; no claim for other Core modules or packaged runtime.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    parity = load("Evidence/thermal-bridge-parity.json") or {}
    mcp_tr = parity.get("mcp_transport", {})
    current.append(
        {
            "id": "SPF-THERMAL-BRIDGE-PARITY",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Thermal bridge parity corpus (CLI/MCP/Python API/independent oracle)",
            "status": parity.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Canonical Core CLI snapshot/restore + real MCP stdio server + Python access layer + independent Python closed-form oracle; shared explicit corpus",
            "representations": ["lumped_material_state"],
            "processes": ["thermal_single_phase_heating", "thermal_phase_transition_fusion", "thermal_phase_transition_boiling", "thermal_snapshot_restore_replay"],
            "materials": ["Water", "Copper"],
            "test_names": ["Tools/build_thermal_bridge_parity.py"] + [s.get("id") for s in parity.get("scenarios", [])],
            "run_ids": [parity.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/thermal-bridge-parity.json",
                "Data/Reference/thermal_bridge_parity_cases.json",
                "Data/Reference/thermal_bridge_parity_cases.tsv",
                "Data/Reference/thermal_bridge_stale_revision_snapshot.json",
                "Data/Reference/thermal_bridge_tampered_snapshot.json",
            ],
            "decisive": (
                f"scenarios={parity.get('scenario_count')} passed={parity.get('passed')} failed={parity.get('failed')} "
                f"mcp_tool_calls={mcp_tr.get('tool_calls')} stale_revision_error={parity.get('stale_revision_fixture', {}).get('python_api_error_code')}"
            ),
            "applicability_boundaries": "Parity corpus for lumped thermal state only; tolerances declared (T max 0.05K/1e-5 rel, solid fraction 1e-3 abs, energy 1e-4 rel); NaN/Inf MCP wire uses sentinel strings (JSON has no non-finite numbers); FNV-1a64 is canonical change detection not cryptographic integrity; not UE runtime (separate UE automation evidence).",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    tue = load("Evidence/thermal-bridge-ue.json") or {}
    current.append(
        {
            "id": "SPF-THERMAL-BRIDGE-UE",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "Unreal native thermal bridge parity (isolated SangiusPhysicsTest)",
            "status": tue.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "UE 5.8 UnrealEditor-Cmd -nullrhi commandlet automation over SangiusPhysicsTest project; FSangiusThermalBridge compiled with canonical staged Core TUs",
            "representations": ["lumped_material_state"],
            "processes": ["thermal_single_phase_heating", "thermal_phase_transition_fusion", "thermal_phase_transition_boiling", "thermal_snapshot_restore_replay"],
            "materials": ["Water", "Copper"],
            "test_names": ["SangiusPhysics.ThermalBridge.Parity", "SangiusPhysics.Catalog.CanonicalCsvParity"],
            "run_ids": [tue.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/thermal-bridge-ue.json",
                "Evidence/ue-automation.json",
                "Evidence/logs/ue-automation-20261216-010826.log",
                "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Public/SangiusThermalBridge.h",
                "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusThermalBridge.cpp",
                "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusPhysicsAutomationTests.cpp",
            ],
            "decisive": (
                f"cases={tue.get('thermal_parity_case_count')} passed={tue.get('thermal_parity_passed')} "
                f"elapsed_ms={tue.get('thermal_parity_elapsed_ms')} catalog_test={tue.get('checks', {}).get('catalog_test_success')} "
                f"thermal_test={tue.get('checks', {}).get('thermal_bridge_test_success')} exit_zero={tue.get('checks', {}).get('exit_code_zero')}"
            ),
            "applicability_boundaries": "Isolated nullrhi UE editor/commandlet automation only; native C++ API, not Blueprint invocation, not packaged runtime, not PIE/RHI visual proof, no Chaos/SPH/fields bridge, no editor panel. Parity corpus Water/Copper covers phases/plateau/clamp/roundtrip/snapshot/restore/replay/invalid/stale revision/tamper/instance isolation.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sar = load("Evidence/sar-interface-contract.json") or {}
    current.append(
        {
            "id": "SPF-SAR-INTERFACE-CONTRACT",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPF <-> SAR physical admissibility / safe adaptation contract",
            "status": sar.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "Versioned JSON Schema 1.0 + fixture + protected-support regression invariant; contract only, no actuator",
            "representations": ["residency_policy_contract", "thermal_bridge_operation_contract"],
            "processes": ["sar_physical_admission_contract"],
            "materials": ["Water", "Copper"],
            "test_names": ["Tests/test_sar_interface.py", "protected_support_invariant_fixture"],
            "run_ids": [sar.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sar-interface-contract.json",
                "Integration/SAR/spf-sar-interface.schema.json",
                "Integration/SAR/spf-sar-interface.fixture.json",
                "SPF-SAR-INTERFACE.md",
            ],
            "decisive": (
                f"schema={sar.get('fixture_schema_version')} actuator_grant={sar.get('actuator_grant')} "
                f"mandatory_over_cap={sar.get('protected_support_invariant', {}).get('mandatory_over_cap_admission')} "
                f"reason={sar.get('protected_support_invariant', {}).get('reason')} "
                f"unsatisfied_required={sar.get('protected_support_invariant', {}).get('unsatisfied_required_count')}"
            ),
            "applicability_boundaries": "Legacy v1.0 contract/fixture only; no SAR runtime integration, no automatic physics actuator; SAR observed READ-ONLY (pinned head recorded in Evidence/sar-compatibility-audit.json; external worktree changes) and was not modified; legacy v1.0 fixture cost-status enum defect reproduced and left immutable; canonical v2.0 supersedes in SPF-SAR-CONTRACT-1 (Evidence/sar-contract-v2.json, SAR_SCHEMA_MATCH not claimed); residency policy not duplicated in SAR; protected mandatory support never aged/rotated/released; over-cap mandatory set explicitly REFUSED.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    sar_v2 = load("Evidence/sar-contract-v2.json") or {}
    current.append(
        {
            "id": "SPF-SAR-CONTRACT-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "SPF <-> SAR canonical wire contract v2.0, real JSON-Schema fixtures, behavioral state machine and migration packet",
            "status": sar_v2.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "JSON Schema Draft 2020-12 + jsonschema==4.26.0 (MIT, pinned) real validator + independent Python behavioral state machine; contract-only no actuator",
            "representations": ["sar_wire_contract_v2", "migration_packet"],
            "processes": ["sar_physical_admission_contract_v2"],
            "materials": ["Water", "Copper"],
            "test_names": ["Tests/test_sar_contract.py", "Tests/test_sar_interface.py"],
            "run_ids": [sar_v2.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/sar-contract-v2.json",
                "Integration/SAR/spf-sar-contract.v2.schema.json",
                "Integration/SAR/spf-sar-migration-packet.json",
                "Integration/SAR/v2/fixture-manifest.json",
                "Integration/SAR/v2/behavioral-scenarios.json",
                "SPF-SAR-INTERFACE.md",
                "Core/python/spf/sar_contract.py",
                "Tests/test_sar_contract.py",
            ],
            "decisive": (
                f"status={sar_v2.get('status')} contract_version={sar_v2.get('contract_version')} "
                f"legacy_v1_errors={sar_v2.get('legacy_defect_reproduction', {}).get('error_count')} "
                f"fixtures={sar_v2.get('fixture_validation', {}).get('fixture_count')} "
                f"positive={sar_v2.get('fixture_validation', {}).get('positive_count')} "
                f"negative={sar_v2.get('fixture_validation', {}).get('negative_count')} "
                f"behavioral={sar_v2.get('behavioral_state_machine', {}).get('passed')}/{sar_v2.get('behavioral_state_machine', {}).get('scenario_count')} "
                f"migration={sar_v2.get('migration_packet', {}).get('status')} "
                f"sar_schema_match={sar_v2.get('sar_schema_match')} "
                f"runtime_integration={sar_v2.get('runtime_integration')} "
                f"actuator_grant={sar_v2.get('actuator_grant')}"
            ),
            "applicability_boundaries": (
                "Contract/fixture verification in SPF only (CONTRACT_VERIFIED_IN_SPF); PARTIAL migration packet; "
                "SAR_SCHEMA_MATCH NOT claimed and SAR adapter migration/test remains SAR's own future session; SAR read-only "
                "untouched; legacy v1.0 fixture defect reproduced and left immutable, v2 supersedes; no runtime bridge, no "
                "automatic physics actuator, no Game/UE/SPH solver changes; jsonschema MIT pinned test-only dependency."
            ),
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    full = load("Evidence/opencode-full-onboarding.json") or {}
    current.append(
        {
            "id": "SPF-CLIENT-ONBOARDING-FULL-1",
            "kind": "CURRENT_SPF_RESULT",
            "subsystem": "OpenCode client full onboarding through real 21-tool MCP server",
            "status": full.get("status", "FAIL"),
            "source_commit": src_commit,
            "spf_version": "0.1.0",
            "configuration": "OpenCode Desktop CLI v2.4.5 --standalone, isolated temp project-local config, model deepseek/deepseek-flash",
            "representations": ["lumped_material_state"],
            "processes": ["thermal_single_phase_heating", "thermal_phase_transition_fusion", "thermal_snapshot_restore_replay", "material_property_evaluation"],
            "materials": ["Water", "Copper", "Granite"],
            "test_names": ["independent OpenCode full onboarding session", "Tests/test_mcp_protocol.py", "Tests/test_client_config.py"],
            "run_ids": [full.get("generated_at_utc", now)],
            "evidence_paths": [
                "Evidence/opencode-full-onboarding.json",
                "Evidence/opencode-full-onboarding-session.jsonl",
                "Evidence/opencode-client.json",
            ],
            "decisive": (
                f"sessions={full.get('sessions')} tool_turns={full.get('tool_turn_count')} "
                f"referenced_mcp_tools={full.get('referenced_mcp_tool_count')} "
                f"final={full.get('parsed_final')}"
            ),
            "applicability_boundaries": "Real isolated OpenCode CLI session exercising materials/units/capabilities/contract/experiment/property/snapshot restore+replay/evidence/blockers/registry/describe; not GUI, no credentials copied, no global config modified; protocol tests separately call all 21 advertised tools with valid/structured scenarios. Client availability is not a substitute for UE gate.",
            "transferable_to_spf": True,
            "generated_at_utc": now,
        }
    )

    evidence["entries"] = historical + current
    ev_path.write_text(json.dumps(evidence, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"historical": len(historical), "current": len(current), "total": len(historical) + len(current)}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
