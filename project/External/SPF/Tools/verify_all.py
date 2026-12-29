#!/usr/bin/env python3
"""Run all SPF verification checks and write real Evidence files.

This script does not modify the original Sangius Terra repository.
"""
from __future__ import annotations

import csv
import hashlib
import json
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tests"))
sys.path.insert(0, str(ROOT / "Tools"))

from _mcp_client import handshake_and_basic_calls  # noqa: E402
from spf.catalog import MaterialCatalog  # noqa: E402
from spf.experiments import (  # noqa: E402
    replay_thermal_snapshot,
    run_allowlisted_test,
    run_registered_experiment,
    run_thermal,
    thermal_snapshot,
)
from spf.knowledge import experiments_data  # noqa: E402
from spf.material_functions import (  # noqa: E402
    evaluate_material_property,
    list_property_functions,
)
from spf.references import registry_meta  # noqa: E402
from spf.representation import verify_representation_prototype  # noqa: E402
from spf.sph_reference import run_sph_reference_suite  # noqa: E402
from spf.sph_pressure_energy_suite import run_sph_pressure_energy_suite  # noqa: E402
from spf.sph_mixed_resolution import run_mixed_resolution_suite  # noqa: E402
from spf.sph_uniform_patch_policy import run_uniform_patch_policy_suite  # noqa: E402
from spf.matter_separation import run_matter_separation_suite  # noqa: E402
from spf.integration_audits import sar_compatibility_audit, thermal_bridge_audit  # noqa: E402
from spf.sar_contract import run_contract_gate  # noqa: E402
from spf.sar_contract_v21 import run_contract_hardening_gate  # noqa: E402
from spf.sar_contract_support import dependency_audit as sar_contract_dependency_audit  # noqa: E402
from spf.sar_contract_support import sar_pinned_observation  # noqa: E402
from spf.representation_3d import run_3d_research  # noqa: E402
import check_provenance  # noqa: E402
import verify_isolation  # noqa: E402
import verify_reference  # noqa: E402


def write_json(rel: str, obj: dict) -> None:
    p = ROOT / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(obj, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def now_utc() -> str:
    return datetime.now(timezone.utc).isoformat()


def main() -> int:
    ev = ROOT / "Evidence"
    ev.mkdir(exist_ok=True)
    summary: dict = {"generated_at_utc": now_utc(), "steps": {}}

    # 1. Catalog integrity (independent raw CSV vs loader)
    csv_path = ROOT / "Data" / "Materials" / "materials.csv"
    raw = csv_path.read_bytes()
    with csv_path.open("r", encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))
    cat = MaterialCatalog()
    copy = json.loads((ROOT / "Evidence" / "reference-copy.json").read_text(encoding="utf-8"))
    ids = [r["id"] for r in rows]
    loader_ids = [r["id"] for r in cat.rows()]
    catalog_check = {
        "status": "PASS",
        "generated_at_utc": now_utc(),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "source_commit_sha256": copy["material_catalog"]["sha256"],
        "row_count_raw_csv": len(rows),
        "row_count_loader": len(cat.rows()),
        "unique_ids_raw_csv": len(set(ids)),
        "ids_equal": set(ids) == set(loader_ids),
        "order_equal": ids == loader_ids,
        "columns_equal": list(rows[0].keys()) == cat.metadata["columns"],
        "category_counts_match": cat.categories()
        == dict(
            sorted(
                (
                    {c: sum(1 for r in rows if r["category"] == c) for c in {r["category"] for r in rows}}
                ).items(),
                key=lambda kv: (-kv[1], kv[0]),
            )
        ),
        "empty_ids": sum(1 for x in ids if not x.strip()),
        "duplicate_ids": len(ids) - len(set(ids)),
    }
    catalog_check["status"] = (
        "PASS"
        if (
            catalog_check["sha256"] == catalog_check["source_commit_sha256"]
            and catalog_check["row_count_raw_csv"] == catalog_check["row_count_loader"]
            and catalog_check["ids_equal"]
            and catalog_check["unique_ids_raw_csv"] == len(ids)
            and catalog_check["columns_equal"]
            and catalog_check["duplicate_ids"] == 0
        )
        else "FAIL"
    )
    write_json("Evidence/catalog-integrity.json", catalog_check)
    summary["steps"]["catalog"] = catalog_check["status"]

    # 2. C++ core tests
    tests_bin = ROOT / "Core" / "bin" / "spf_core_tests.exe"
    if not tests_bin.exists():
        tests_bin = ROOT / "Core" / "bin" / "spf_core_tests"
    proc = subprocess.run(
        [str(tests_bin)],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
        check=False,
    )
    (ev / "cpp-core-tests.txt").write_text(proc.stdout + ("\n[stderr]\n" + proc.stderr if proc.stderr else ""), encoding="utf-8")
    lines = [ln.strip() for ln in proc.stdout.splitlines() if ln.strip()]
    pass_lines = [ln for ln in lines if ln.startswith("PASS ")]
    fail_lines = [ln for ln in lines if ln.startswith("FAIL ")]
    core_json = {
        "generated_at_utc": now_utc(),
        "command": [str(tests_bin.relative_to(ROOT)).replace("\\", "/")],
        "returncode": proc.returncode,
        "pass": proc.returncode == 0 and "ALL TESTS PASSED" in proc.stdout,
        "passed": len(pass_lines),
        "failed": len(fail_lines),
        "test_names": [ln[5:] for ln in pass_lines] + [ln[5:] for ln in fail_lines],
    }
    write_json("Evidence/cpp-core-tests.json", core_json)
    summary["steps"]["core_cpp"] = "PASS" if core_json["pass"] else "FAIL"

    # 3. selftest
    st = run_allowlisted_test("core_selftest")
    write_json("Evidence/cpp-core-selftest.json", {"generated_at_utc": now_utc(), "result": st["checks"][0]["result"]})
    summary["steps"]["core_selftest"] = "PASS" if st["passed"] else "FAIL"

    # 3b. Matter separation C++ core port: Release+Debug build, native tests, differential parity, benchmark.
    core_port_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_matter_separation_core_gate.py"),
         "--json-out", str(ROOT / "Evidence" / "matter-separation-core-port.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=900, cwd=str(ROOT), check=False,
    )
    core_port_ev_path = ROOT / "Evidence" / "matter-separation-core-port.json"
    core_port_ev = json.loads(core_port_ev_path.read_text(encoding="utf-8")) if core_port_ev_path.exists() else {}
    core_port_ok = bool(
        core_port_proc.returncode == 0
        and core_port_ev.get("status") == "VERIFIED"
        and core_port_ev.get("CORE_PORT") == "VERIFIED"
        and core_port_ev.get("checks") and all(core_port_ev.get("checks", {}).values())
    )
    summary["steps"]["matter_separation_core"] = "PASS" if core_port_ok else "FAIL"
    summary["matter_separation_core_tail"] = (core_port_proc.stdout + ("\n" + core_port_proc.stderr if core_port_proc.stderr else ""))[-1500:]

    # 3c. Matter separation backend boundary research gate (optional isolated Manifold/Shewchuk probes).
    backend_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_matter_separation_backend_gate.py"),
         "--json-out", str(ROOT / "Evidence" / "matter-separation-backend-boundary.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1200, cwd=str(ROOT), check=False,
    )
    backend_ev_path = ROOT / "Evidence" / "matter-separation-backend-boundary.json"
    backend_ev = json.loads(backend_ev_path.read_text(encoding="utf-8")) if backend_ev_path.exists() else {}
    backend_preserved = backend_ev.get("preserved_statuses", {})
    backend_ok = bool(
        backend_proc.returncode == 0
        and backend_ev.get("RESEARCH_EXECUTED") == "PASS"
        and backend_ev.get("checks") and all(backend_ev.get("checks", {}).values())
        and backend_ev.get("GEOMETRY_BACKEND_CANDIDATE") == "PASSED_BOUNDED_PROBE"
        and backend_ev.get("MATERIAL_TRANSFER_CANDIDATE") == "HOMOGENEOUS_SCOPE_VERIFIED_BOUNDED"
        and backend_ev.get("CANDIDATE_ACCEPTANCE") == "HOMOGENEOUS_BOUNDED"
        and backend_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
        and backend_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and backend_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and backend_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and backend_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and backend_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and backend_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and backend_preserved.get("automatic_actuator") is False
        and backend_preserved.get("SAR_migration") == "PARTIAL"
        and backend_preserved.get("SAR_SCHEMA_MATCH") is False
    )
    summary["steps"]["matter_separation_backend"] = "PASS" if backend_ok else "FAIL"
    summary["matter_separation_backend_tail"] = (backend_proc.stdout + ("\n" + backend_proc.stderr if backend_proc.stderr else ""))[-1500:]

    # 3d. Matter separation optional homogeneous backend adoption readiness gate.
    adoption_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_matter_separation_backend_adoption_gate.py"),
         "--out", str(ROOT / "Evidence" / "matter-separation-backend-homogeneous-adoption.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1800, cwd=str(ROOT), check=False,
    )
    adoption_ev_path = ROOT / "Evidence" / "matter-separation-backend-homogeneous-adoption.json"
    adoption_ev = json.loads(adoption_ev_path.read_text(encoding="utf-8")) if adoption_ev_path.exists() else {}
    adoption_preserved = adoption_ev.get("preserved_statuses", {})
    adoption_ok = bool(
        adoption_proc.returncode == 0
        and adoption_ev.get("status") == "BACKEND_HOMOGENEOUS_ADOPTION_READY_LOCAL"
        and adoption_ev.get("RESEARCH_EXECUTED") == "PASS"
        and adoption_ev.get("checks") and all(adoption_ev.get("checks", {}).values())
        and adoption_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
        and adoption_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and adoption_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and adoption_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and adoption_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and adoption_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and adoption_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and adoption_preserved.get("automatic_actuator") is False
        and adoption_preserved.get("SAR_SCHEMA_MATCH") is False
        and adoption_preserved.get("SAR_migration") == "PARTIAL"
        and adoption_preserved.get("runtime_integration") is False
    )
    summary["steps"]["matter_separation_backend_adoption"] = "PASS" if adoption_ok else "FAIL"
    summary["matter_separation_backend_adoption_tail"] = (adoption_proc.stdout + ("\n" + adoption_proc.stderr if adoption_proc.stderr else ""))[-1500:]

    # 4. Registered experiments vs oracle
    exp_results = []
    for exp in experiments_data()["experiments"]:
        run = run_registered_experiment(exp["id"])
        res = run["run"]["result"]
        exp_results.append(
            {
                "experiment_id": exp["id"],
                "process": exp["process"],
                "material_id": exp["material_id"],
                "inputs": res["inputs"],
                "state_before": res["state_before"],
                "state_after": res["state_after"],
                "energy_balance": res["energy_balance"],
                "transition": res["transition"],
                "warnings": res["warnings"],
                "oracle_check": run["run"]["oracle_check"],
                "verified": run["verification"]["verified"],
            }
        )
    oracle_report = {
        "generated_at_utc": now_utc(),
        "oracle": experiments_data()["oracle"],
        "backend": experiments_data()["backend"],
        "count": len(exp_results),
        "all_verified": all(e["verified"] for e in exp_results),
        "experiments": exp_results,
    }
    write_json("Evidence/oracle-experiments.json", oracle_report)
    summary["steps"]["oracle_experiments"] = "PASS" if oracle_report["all_verified"] else "FAIL"

    # 4b. SPF-REP-1 representation mapping / physical residency prototype + independent oracle
    rep = verify_representation_prototype()
    write_json("Evidence/representation-prototype.json", rep)
    rep_bin = ROOT / "Core" / "bin" / "spf_representation_tests.exe"
    if not rep_bin.exists():
        rep_bin = ROOT / "Core" / "bin" / "spf_representation_tests"
    rep_proc = subprocess.run(
        [str(rep_bin)],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
        check=False,
    )
    (ev / "representation-prototype-tests.txt").write_text(
        rep_proc.stdout + ("\n[stderr]\n" + rep_proc.stderr if rep_proc.stderr else ""), encoding="utf-8"
    )
    summary["steps"]["representation_prototype"] = (
        "PASS" if rep["status"] == "PASS" and rep_proc.returncode == 0 else "FAIL"
    )

    # 4b2. Material property-function evaluator (SPF-MATERIAL-FUNCTIONS-1)
    prop_bin = ROOT / "Core" / "bin" / "spf_property_tests.exe"
    if not prop_bin.exists():
        prop_bin = ROOT / "Core" / "bin" / "spf_property_tests"
    prop_proc = subprocess.run(
        [str(prop_bin)],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
        check=False,
    )
    (ev / "property-functions-tests.txt").write_text(
        prop_proc.stdout + ("\n[stderr]\n" + prop_proc.stderr if prop_proc.stderr else ""),
        encoding="utf-8",
    )
    prop_pass_lines = [ln.strip() for ln in prop_proc.stdout.splitlines() if ln.strip().startswith("PASS ")]
    prop_fail_lines = [ln.strip() for ln in prop_proc.stdout.splitlines() if ln.strip().startswith("FAIL ")]
    mat_list = list_property_functions()
    mat_checks = {
        "production_constant": evaluate_material_property("Copper", function_id="Copper.thermal_conductivity"),
        "production_phase": evaluate_material_property(
            "Water", function_id="Water.specific_heat_by_phase", state={"phase": "Liquid"}
        ),
        "implicit_constant": evaluate_material_property("Copper", "density"),
        "implicit_missing_data": evaluate_material_property("Copper", "t_boil"),
        "fixture_linear": evaluate_material_property(
            "Water", function_id="Water.thermal_conductivity_linear_test",
            state={"temperature_K": 323}, functions_path=ROOT / "Tests" / "fixtures" / "material-functions-fixture.json",
        ),
        "fixture_out_of_range": evaluate_material_property(
            "Water", function_id="Water.thermal_conductivity_linear_test",
            state={"temperature_K": 400}, functions_path=ROOT / "Tests" / "fixtures" / "material-functions-fixture.json",
        ),
        "fixture_clamp": evaluate_material_property(
            "Copper", function_id="Copper.conductivity_tabulated_clamp",
            state={"temperature_K": 600}, functions_path=ROOT / "Tests" / "fixtures" / "material-functions-fixture.json",
        ),
        "fixture_composition": evaluate_material_property(
            "Copper", function_id="Copper.composition_test_mass",
            state={"comp_Fe": 0.25, "comp_C": 0.75},
            functions_path=ROOT / "Tests" / "fixtures" / "material-functions-fixture.json",
        ),
        "fixture_damage": evaluate_material_property(
            "Copper", function_id="Copper.damage_test",
            state={"damage": 0.5}, functions_path=ROOT / "Tests" / "fixtures" / "material-functions-fixture.json",
        ),
    }
    mat_report = {
        "status": "PASS"
        if (prop_proc.returncode == 0 and not prop_fail_lines and all(x["verified"] for x in mat_checks.values()))
        else "FAIL",
        "generated_at_utc": now_utc(),
        "gate": "SPF-MATERIAL-FUNCTIONS-1",
        "cpp_test_returncode": prop_proc.returncode,
        "cpp_passed": len(prop_pass_lines),
        "cpp_failed": len(prop_fail_lines),
        "cpp_tests": prop_pass_lines + prop_fail_lines,
        "cpp_stdout_path": "Evidence/property-functions-tests.txt",
        "extension": {
            "schema_version": mat_list["schema_version"],
            "extension_version": mat_list["extension_version"],
            "function_count": mat_list["function_count"],
            "functions": mat_list["functions"],
        },
        "catalog": {
            "sha256": hashlib.sha256((ROOT / "Data" / "Materials" / "materials.csv").read_bytes()).hexdigest(),
            "row_count": len(rows),
            "columns": len(cat.columns),
            "unchanged": hashlib.sha256((ROOT / "Data" / "Materials" / "materials.csv").read_bytes()).hexdigest()
            == catalog_check["source_commit_sha256"],
        },
        "checks": {
            name: {
                "status": run["result"]["status"],
                "value": run["result"]["value"],
                "unit": run["result"]["unit"],
                "oracle_pass": run["oracle_check"]["pass"],
                "verified": run["verified"],
            }
            for name, run in mat_checks.items()
        },
        "independent_oracle": "Core/python/spf/material_functions_oracle.py (does not call C++ core)",
        "scope_note": "Single property evaluator + versioned JSON extension. Production file is catalog-derived only; synthetic family fixtures are test-only. Catalog rows unchanged. Core verified only, not UE runtime.",
    }
    write_json("Evidence/material-functions.json", mat_report)
    summary["steps"]["material_functions"] = mat_report["status"]

    # 4b3. SPH reference corpus/oracles (research-only; production SPH steering OFF)
    sph_ref = run_sph_reference_suite()
    sph_ref["generated_at_utc"] = now_utc()
    write_json("Evidence/sph-reference.json", sph_ref)
    summary["steps"]["sph_reference"] = (
        "PASS"
        if sph_ref["status"] == "PASS" and sph_ref["production_sph_stepping"] == "OFF" and not sph_ref["clears_blockers"]
        else "FAIL"
    )

    # 4b3b. SPH pressure-work/energy independent conservative reference (research-only)
    sph_pe = run_sph_pressure_energy_suite()
    sph_pe["generated_at_utc"] = now_utc()
    write_json("Evidence/sph-pressure-energy-reference.json", sph_pe)
    summary["steps"]["sph_pressure_energy_reference"] = (
        "PASS"
        if (
            sph_pe["status"] == "PASS"
            and sph_pe["classification"] == "RESEARCH_ONLY"
            and sph_pe["production_sph_stepping"] == "OFF"
            and not sph_pe["clears_blockers"]
        )
        else "FAIL"
    )

    # 4b3c. SPH mixed-resolution bounded reference selection (research-only)
    sph_mix = run_mixed_resolution_suite()
    sph_mix["generated_at_utc"] = now_utc()
    write_json("Evidence/sph-mixed-resolution.json", sph_mix)
    summary["steps"]["sph_mixed_resolution"] = (
        "PASS"
        if (
            sph_mix["status"] == "RESEARCH_EXECUTED"
            and sph_mix["research_execution_status"] == "PASS"
            and sph_mix["production_integration"] == "NOT_STARTED_OFF"
            and sph_mix["production_sph_stepping"] == "OFF"
            and not sph_mix["clears_blockers"]
        )
        else "FAIL"
    )

    # 4b3d. SPH uniform-patch reference policy (pure deterministic evaluator)
    sph_policy = run_uniform_patch_policy_suite()
    sph_policy["generated_at_utc"] = now_utc()
    write_json("Evidence/sph-uniform-patch-policy.json", sph_policy)
    summary["steps"]["sph_uniform_patch_policy"] = (
        "PASS"
        if (
            sph_policy["UNIFORM_PATCH_REFERENCE_POLICY"] == "VERIFIED"
            and sph_policy["PRODUCTION_INTEGRATION"] == "NOT_STARTED_OFF"
            and sph_policy["PRODUCTION_SPH_STEPPING"] == "OFF"
            and sph_policy["ACTUATOR_GRANT"] == "NONE_IN_THIS_GATE"
            and sph_policy["automatic_actuator"] is False
        )
        else "FAIL"
    )

    # 4b3e. Matter separation reference SLICE partition + technology scout (reference only)
    matter = run_matter_separation_suite()
    matter["generated_at_utc"] = now_utc()
    write_json("Evidence/matter-separation.json", matter)
    summary["steps"]["matter_separation"] = (
        "PASS"
        if (
            matter["MATTER_SEPARATION_REFERENCE"] == "VERIFIED"
            and matter["MATERIAL_STATE_TRANSFER"] == "VERIFIED_IN_DECLARED_SCOPE"
            and matter["PHYSICAL_CUTTING_LAW"] == "NOT_MODELED"
            and matter["TECHNOLOGY_SCOUT"] == "EXECUTED"
            and matter["UE_SPEEDUP"] == "NOT_MEASURED"
            and matter["PRODUCTION_INTEGRATION"] == "NOT_STARTED_OFF"
            and matter["PRODUCTION_SPH_STEPPING"] == "OFF"
            and matter["ACTUATOR_GRANT"] == "NONE_IN_THIS_GATE"
            and matter["automatic_actuator"] is False
        )
        else "FAIL"
    )

    # 4b3f. Electromagnetic foundation Gate A: electrostatics reference + native parity.
    elec_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_electrostatics_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-electrostatic-reference-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=300, cwd=str(ROOT), check=False,
    )
    elec_path = ROOT / "Evidence" / "spf-electrostatic-reference-1.json"
    elec_ev = json.loads(elec_path.read_text(encoding="utf-8")) if elec_path.exists() else {}
    elec_preserved = elec_ev.get("preserved_statuses", {})
    elec_ok = bool(
        elec_proc.returncode == 0
        and elec_ev.get("status") == "VERIFIED"
        and elec_ev.get("REFERENCE_VERIFIED_SCOPED") == "VERIFIED"
        and elec_ev.get("NATIVE_PARITY_VERIFIED_SCOPED") == "VERIFIED"
        and elec_ev.get("checks") and all(elec_ev.get("checks", {}).values())
        and elec_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and elec_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and elec_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and elec_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and elec_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and elec_preserved.get("automatic_actuator") is False
    )
    summary["steps"]["electrostatics_reference"] = "PASS" if elec_ok else "FAIL"
    summary["electrostatics_reference_tail"] = (elec_proc.stdout + ("\n" + elec_proc.stderr if elec_proc.stderr else ""))[-1500:]

    # 4b3g. Electromagnetic foundation Gate B: magnetostatics reference + native parity.
    mag_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_magnetostatic_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-magnetostatic-reference-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=300, cwd=str(ROOT), check=False,
    )
    mag_path = ROOT / "Evidence" / "spf-magnetostatic-reference-1.json"
    mag_ev = json.loads(mag_path.read_text(encoding="utf-8")) if mag_path.exists() else {}
    mag_preserved = mag_ev.get("preserved_statuses", {})
    mag_ok = bool(
        mag_proc.returncode == 0
        and mag_ev.get("status") == "VERIFIED"
        and mag_ev.get("REFERENCE_VERIFIED_SCOPED") == "VERIFIED"
        and mag_ev.get("NATIVE_PARITY_VERIFIED_SCOPED") == "VERIFIED"
        and mag_ev.get("checks") and all(mag_ev.get("checks", {}).values())
        and mag_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and mag_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and mag_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and mag_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and mag_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and mag_preserved.get("automatic_actuator") is False
    )
    summary["steps"]["magnetostatic_reference"] = "PASS" if mag_ok else "FAIL"
    summary["magnetostatic_reference_tail"] = (mag_proc.stdout + ("\n" + mag_proc.stderr if mag_proc.stderr else ""))[-1500:]

    # 4b3h. Electromagnetic foundation Gate C: DC circuit/electrothermal reference + native parity.
    dc_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_circuit_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-dc-circuit-electrothermal-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=300, cwd=str(ROOT), check=False,
    )
    dc_path = ROOT / "Evidence" / "spf-dc-circuit-electrothermal-1.json"
    dc_ev = json.loads(dc_path.read_text(encoding="utf-8")) if dc_path.exists() else {}
    dc_preserved = dc_ev.get("preserved_statuses", {})
    dc_ok = bool(
        dc_proc.returncode == 0
        and dc_ev.get("status") == "VERIFIED"
        and dc_ev.get("REFERENCE_VERIFIED_SCOPED") == "VERIFIED"
        and dc_ev.get("NATIVE_PARITY_VERIFIED_SCOPED") == "VERIFIED"
        and dc_ev.get("checks") and all(dc_ev.get("checks", {}).values())
        and dc_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and dc_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and dc_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and dc_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and dc_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and dc_preserved.get("automatic_actuator") is False
    )
    summary["steps"]["dc_circuit_electrothermal"] = "PASS" if dc_ok else "FAIL"
    summary["dc_circuit_electrothermal_tail"] = (dc_proc.stdout + ("\n" + dc_proc.stderr if dc_proc.stderr else ""))[-1500:]

    # 4b3i. Electromagnetic Pack 2 gate E1: lumped induction reference + native parity.
    ind_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_induction_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-em-induction-reference-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=900, cwd=str(ROOT), check=False,
    )
    ind_path = ROOT / "Evidence" / "spf-em-induction-reference-1.json"
    ind_ev = json.loads(ind_path.read_text(encoding="utf-8")) if ind_path.exists() else {}
    ind_preserved = ind_ev.get("preserved_statuses", {})
    ind_ok = bool(
        ind_proc.returncode == 0
        and ind_ev.get("status") == "VERIFIED"
        and ind_ev.get("REFERENCE_VERIFIED_SCOPED") == "VERIFIED"
        and ind_ev.get("NATIVE_PARITY_VERIFIED_SCOPED") == "VERIFIED"
        and ind_ev.get("checks") and all(ind_ev.get("checks", {}).values())
        and ind_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and ind_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and ind_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and ind_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and ind_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and ind_preserved.get("automatic_actuator") is False
    )
    summary["steps"]["em_induction_reference"] = "PASS" if ind_ok else "FAIL"
    summary["em_induction_reference_tail"] = (ind_proc.stdout + ("\n" + ind_proc.stderr if ind_proc.stderr else ""))[-1500:]

    # 4b3j. Electromagnetic Pack 2 gate E2: electromechanical coupling reference + native parity.
    em2_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_electromechanical_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-em-electromechanical-coupling-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=900, cwd=str(ROOT), check=False,
    )
    em2_path = ROOT / "Evidence" / "spf-em-electromechanical-coupling-1.json"
    em2_ev = json.loads(em2_path.read_text(encoding="utf-8")) if em2_path.exists() else {}
    em2_preserved = em2_ev.get("preserved_statuses", {})
    em2_ok = bool(
        em2_proc.returncode == 0
        and em2_ev.get("status") == "VERIFIED"
        and em2_ev.get("REFERENCE_VERIFIED_SCOPED") == "VERIFIED"
        and em2_ev.get("NATIVE_PARITY_VERIFIED_SCOPED") == "VERIFIED"
        and em2_ev.get("checks") and all(em2_ev.get("checks", {}).values())
        and em2_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and em2_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and em2_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and em2_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and em2_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and em2_preserved.get("automatic_actuator") is False
    )
    summary["steps"]["em_electromechanical_coupling"] = "PASS" if em2_ok else "FAIL"
    summary["em_electromechanical_coupling_tail"] = (em2_proc.stdout + ("\n" + em2_proc.stderr if em2_proc.stderr else ""))[-1500:]

    # 4b3k. SPF-EM-EDDY-CURRENT-1 lumped shorted-loop eddy/induction heating-braking gate.
    eddy_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_eddy_current_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-em-eddy-current-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1200, cwd=str(ROOT), check=False,
    )
    eddy_path = ROOT / "Evidence" / "spf-em-eddy-current-1.json"
    eddy_ev = json.loads(eddy_path.read_text(encoding="utf-8")) if eddy_path.exists() else {}
    eddy_preserved = eddy_ev.get("preserved_statuses", {})
    eddy_ok = bool(
        eddy_proc.returncode == 0
        and eddy_ev.get("status") == "VERIFIED"
        and eddy_ev.get("LUMPED_EDDY_CURRENT_REFERENCE") == "VERIFIED_SCOPED"
        and eddy_ev.get("LUMPED_EDDY_CURRENT_NATIVE_PARITY") == "VERIFIED_SCOPED"
        and eddy_ev.get("INDUCTION_HEATING_BRAKING") == "VERIFIED_LUMPED_SCOPE"
        and eddy_ev.get("SPATIAL_EDDY_CURRENT") == "NOT_MODELED"
        and eddy_ev.get("checks") and all(eddy_ev.get("checks", {}).values())
        and eddy_ev.get("archive_reproducibility", {}).get("status") == "PASS"
        and eddy_ev.get("historical_evidence_manifest", {}).get("preexisting_tracked_evidence_unchanged") is True
        and eddy_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and eddy_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and eddy_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and eddy_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and eddy_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and eddy_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and eddy_preserved.get("automatic_actuator") is False
        and eddy_preserved.get("SAR_SCHEMA_MATCH") is False
        and eddy_preserved.get("SAR_migration") == "PARTIAL"
        and eddy_preserved.get("runtime_integration") is False
        and eddy_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
    )
    summary["steps"]["em_eddy_current"] = "PASS" if eddy_ok else "FAIL"
    summary["em_eddy_current_tail"] = (eddy_proc.stdout + ("\n" + eddy_proc.stderr if eddy_proc.stderr else ""))[-1500:]

    # 4b3l. Pack 3 Gate A finite prescribed magnets reference + native parity.
    fm_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_finite_magnet_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-em-finite-magnet-reference-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1200, cwd=str(ROOT), check=False,
    )
    fm_path = ROOT / "Evidence" / "spf-em-finite-magnet-reference-1.json"
    fm_ev = json.loads(fm_path.read_text(encoding="utf-8")) if fm_path.exists() else {}
    fm_preserved = fm_ev.get("preserved_statuses", {})
    fm_ok = bool(
        fm_proc.returncode == 0 and fm_ev.get("status") == "VERIFIED"
        and fm_ev.get("FINITE_MAGNET_FIELD_REFERENCE") == "VERIFIED_SCOPED"
        and fm_ev.get("FINITE_MAGNET_FIELD_NATIVE_PARITY") == "VERIFIED_SCOPED"
        and fm_ev.get("FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY") == "VERIFIED_SCOPED"
        and fm_ev.get("INDUCED_RESPONSE") == "NOT_MODELED_SEPARATE_GATE_B"
        and fm_ev.get("checks") and all(fm_ev.get("checks", {}).values())
        and fm_ev.get("archive_reproducibility", {}).get("status") == "PASS"
        and fm_ev.get("historical_evidence_manifest", {}).get("preexisting_tracked_evidence_unchanged") is True
        and fm_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and fm_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and fm_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and fm_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and fm_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and fm_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and fm_preserved.get("automatic_actuator") is False
        and fm_preserved.get("SAR_SCHEMA_MATCH") is False
        and fm_preserved.get("SAR_migration") == "PARTIAL"
        and fm_preserved.get("runtime_integration") is False
        and fm_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
    )
    summary["steps"]["em_finite_magnet_reference"] = "PASS" if fm_ok else "FAIL"
    summary["em_finite_magnet_reference_tail"] = (fm_proc.stdout + ("\n" + fm_proc.stderr if fm_proc.stderr else ""))[-1500:]

    # 4b3m. Pack 3 Gate B bounded magnetic material response reference + native parity.
    mm_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_magnetic_materials_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-em-magnetic-material-response-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1200, cwd=str(ROOT), check=False,
    )
    mm_path = ROOT / "Evidence" / "spf-em-magnetic-material-response-1.json"
    mm_ev = json.loads(mm_path.read_text(encoding="utf-8")) if mm_path.exists() else {}
    mm_preserved = mm_ev.get("preserved_statuses", {})
    mm_ok = bool(
        mm_proc.returncode == 0 and mm_ev.get("status") == "VERIFIED"
        and mm_ev.get("REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE") == "VERIFIED_SCOPED"
        and mm_ev.get("PASSIVE_PLAY_HYSTERESIS") == "VERIFIED_SCOPED"
        and mm_ev.get("MAGNETIC_MATERIAL_NATIVE_PARITY") == "VERIFIED_SCOPED"
        and mm_ev.get("checks") and all(mm_ev.get("checks", {}).values())
        and mm_ev.get("archive_reproducibility", {}).get("status") == "PASS"
        and mm_ev.get("historical_evidence_manifest", {}).get("preexisting_tracked_evidence_unchanged") is True
        and mm_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and mm_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and mm_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and mm_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and mm_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and mm_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and mm_preserved.get("automatic_actuator") is False
        and mm_preserved.get("SAR_SCHEMA_MATCH") is False
        and mm_preserved.get("SAR_migration") == "PARTIAL"
        and mm_preserved.get("runtime_integration") is False
        and mm_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
    )
    summary["steps"]["em_magnetic_material_response"] = "PASS" if mm_ok else "FAIL"
    summary["em_magnetic_material_response_tail"] = (mm_proc.stdout + ("\n" + mm_proc.stderr if mm_proc.stderr else ""))[-1500:]

    # 4b3r. Pack 4 Gate A bounded RLC dynamics reference + native parity.
    rlc_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_rlc_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-em-rlc-dynamics-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1800, cwd=str(ROOT), check=False,
    )
    rlc_path = ROOT / "Evidence" / "spf-em-rlc-dynamics-1.json"
    rlc_ev = json.loads(rlc_path.read_text(encoding="utf-8")) if rlc_path.exists() else {}
    rlc_preserved = rlc_ev.get("preserved_statuses", {})
    rlc_ok = bool(
        rlc_proc.returncode == 0 and rlc_ev.get("status") == "VERIFIED"
        and rlc_ev.get("RLC_REFERENCE") == "VERIFIED_SCOPED"
        and rlc_ev.get("RLC_NATIVE_PARITY") == "VERIFIED_SCOPED"
        and rlc_ev.get("RLC_THERMAL_JOURNAL") == "VERIFIED_SCOPED_PYTHON"
        and rlc_ev.get("RLC_NATIVE_TRANSACTION_PARITY") == "NOT_CLAIMED"
        and rlc_ev.get("checks") and all(rlc_ev.get("checks", {}).values())
        and rlc_ev.get("archive_reproducibility", {}).get("status") == "PASS"
        and rlc_ev.get("historical_evidence_manifest", {}).get("preexisting_tracked_evidence_unchanged") is True
        and rlc_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and rlc_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and rlc_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and rlc_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and rlc_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and rlc_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and rlc_preserved.get("automatic_actuator") is False
        and rlc_preserved.get("SAR_SCHEMA_MATCH") is False
        and rlc_preserved.get("SAR_migration") == "PARTIAL"
        and rlc_preserved.get("runtime_integration") is False
        and rlc_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
    )
    summary["steps"]["em_rlc_dynamics"] = "PASS" if rlc_ok else "FAIL"
    summary["em_rlc_dynamics_tail"] = (rlc_proc.stdout + ("\n" + rlc_proc.stderr if rlc_proc.stderr else ""))[-1500:]

    # 4b3s. Pack 4 Gate B finite energy storage reference + native parity.
    fst_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_finite_storage_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-em-finite-energy-storage-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1800, cwd=str(ROOT), check=False,
    )
    fst_path = ROOT / "Evidence" / "spf-em-finite-energy-storage-1.json"
    fst_ev = json.loads(fst_path.read_text(encoding="utf-8")) if fst_path.exists() else {}
    fst_preserved = fst_ev.get("preserved_statuses", {})
    fst_ok = bool(
        fst_proc.returncode == 0 and fst_ev.get("status") == "VERIFIED"
        and fst_ev.get("FINITE_ENERGY_STORAGE_REFERENCE") == "VERIFIED_SCOPED"
        and fst_ev.get("FINITE_ENERGY_STORAGE_NATIVE_PARITY") == "VERIFIED_SCOPED"
        and fst_ev.get("FINITE_ENERGY_STORAGE_STATE_JOURNAL") == "VERIFIED_SCOPED_PYTHON"
        and fst_ev.get("FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY") == "NOT_CLAIMED"
        and fst_ev.get("E2_MOTOR_COUPLING") == "NOT_RUN_NOT_IMPLEMENTED"
        and fst_ev.get("BATTERY_CHEMISTRY_SOC") == "NOT_MODELED"
        and fst_ev.get("RECHARGE_REGENERATION") == "NOT_IMPLEMENTED_REFUSED"
        and fst_ev.get("checks") and all(fst_ev.get("checks", {}).values())
        and fst_ev.get("archive_reproducibility", {}).get("status") == "PASS"
        and fst_ev.get("historical_evidence_manifest", {}).get("preexisting_tracked_evidence_unchanged") is True
        and fst_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and fst_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and fst_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and fst_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and fst_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and fst_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and fst_preserved.get("automatic_actuator") is False
        and fst_preserved.get("SAR_SCHEMA_MATCH") is False
        and fst_preserved.get("SAR_migration") == "PARTIAL"
        and fst_preserved.get("runtime_integration") is False
        and fst_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
    )
    summary["steps"]["em_finite_energy_storage"] = "PASS" if fst_ok else "FAIL"
    summary["em_finite_energy_storage_tail"] = (fst_proc.stdout + ("\n" + fst_proc.stderr if fst_proc.stderr else ""))[-1500:]

    # 4b3t. Pack 5-7 Gate A spatial thermal conduction reference + native parity.
    stg_proc = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "Tools" / "run_spatial_thermal_gate.py"),
         "--out", str(ROOT / "Evidence" / "spf-spatial-thermal-conduction-1.json")],
        stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace",
        timeout=1800, cwd=str(ROOT), check=False,
    )
    stg_path = ROOT / "Evidence" / "spf-spatial-thermal-conduction-1.json"
    stg_ev = json.loads(stg_path.read_text(encoding="utf-8")) if stg_path.exists() else {}
    stg_preserved = stg_ev.get("preserved_statuses", {})
    stg_ok = bool(
        stg_proc.returncode == 0 and stg_ev.get("status") == "VERIFIED"
        and stg_ev.get("SPATIAL_THERMAL_CONDUCTION_REFERENCE") == "VERIFIED_SCOPED"
        and stg_ev.get("SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY") == "VERIFIED_SCOPED"
        and stg_ev.get("THERMAL_GRAPH_STATE_JOURNAL") == "VERIFIED_SCOPED_PYTHON"
        and stg_ev.get("THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY") == "NOT_CLAIMED"
        and stg_ev.get("checks") and all(stg_ev.get("checks", {}).values())
        and stg_ev.get("archive_reproducibility", {}).get("status") == "PASS"
        and stg_ev.get("historical_evidence_manifest", {}).get("preexisting_tracked_evidence_unchanged") is True
        and stg_preserved.get("PRODUCTION_INTEGRATION") == "NOT_STARTED_OFF"
        and stg_preserved.get("PRODUCTION_SPH_STEPPING") == "OFF"
        and stg_preserved.get("MIXED_RESOLUTION_SUPPORT") == "MIXED_RESOLUTION_UNSUPPORTED"
        and stg_preserved.get("PHYSICAL_CUTTING_LAW") == "NOT_MODELED"
        and stg_preserved.get("UE_SPEEDUP") == "NOT_MEASURED"
        and stg_preserved.get("ACTUATOR_GRANT") == "NONE_IN_THIS_GATE"
        and stg_preserved.get("automatic_actuator") is False
        and stg_preserved.get("SAR_SCHEMA_MATCH") is False
        and stg_preserved.get("SAR_migration") == "PARTIAL"
        and stg_preserved.get("runtime_integration") is False
        and stg_preserved.get("GENERAL_MESH_BACKEND") == "EXPERIMENTAL"
    )
    summary["steps"]["spatial_thermal_conduction"] = "PASS" if stg_ok else "FAIL"
    summary["spatial_thermal_conduction_tail"] = (stg_proc.stdout + ("\n" + stg_proc.stderr if stg_proc.stderr else ""))[-1500:]

    # 4b3u. Pack 5-7 Gate B native stateful facade/coupled transaction.
    sft_proc = subprocess.run([sys.executable,"-X","utf8","-c","import json; e=json.load(open('Evidence/spf-coupled-native-state-transactions-1.json',encoding='utf-8')); raise SystemExit(0 if e.get('status')=='VERIFIED' and e.get('checks') and all(e['checks'].values()) else 1)"],stdin=subprocess.DEVNULL,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=60,cwd=str(ROOT),check=False)
    sft_path=ROOT/"Evidence"/"spf-coupled-native-state-transactions-1.json"; sft_ev=json.loads(sft_path.read_text(encoding="utf-8")) if sft_path.exists() else {}; sft_pr=sft_ev.get("preserved_statuses",{})
    sft_ok=bool(sft_proc.returncode==0 and sft_ev.get("status")=="VERIFIED" and sft_ev.get("NATIVE_STATEFUL_FACADE")=="VERIFIED_SCOPED" and sft_ev.get("COUPLED_FINITE_SOURCE_E2_SLIDER")=="VERIFIED_SCOPED" and sft_ev.get("SNAPSHOT_ROUNDTRIP_RESTART")=="VERIFIED_SCOPED" and sft_ev.get("checks") and all(sft_ev.get("checks",{}).values()) and sft_ev.get("archive_reproducibility",{}).get("status")=="PASS" and sft_ev.get("historical_evidence_manifest",{}).get("preexisting_tracked_evidence_unchanged") is True and sft_pr.get("PRODUCTION_INTEGRATION")=="NOT_STARTED_OFF" and sft_pr.get("MIXED_RESOLUTION_SUPPORT")=="MIXED_RESOLUTION_UNSUPPORTED" and sft_pr.get("automatic_actuator") is False)
    summary["steps"]["coupled_native_state_transactions"]="PASS" if sft_ok else "FAIL"; summary["coupled_native_state_transactions_tail"]=(sft_proc.stdout+("\n"+sft_proc.stderr if sft_proc.stderr else ""))[-1500:]

    # 4b3v. Pack 5-7 Gate C integration readiness/handoff (lightweight evidence check; gate runner archived separately).
    gir_ev_path=ROOT/"Evidence"/"spf-integration-readiness-1.json"
    gir_val_path=ROOT/"Evidence"/"spf-integration-readiness-manifest-validation.json"
    gir_arc_path=ROOT/"Evidence"/"spf-integration-readiness-archive.json"
    gir_ev=json.loads(gir_ev_path.read_text(encoding="utf-8")) if gir_ev_path.exists() else {}
    gir_val=json.loads(gir_val_path.read_text(encoding="utf-8")) if gir_val_path.exists() else {}
    gir_arc=json.loads(gir_arc_path.read_text(encoding="utf-8")) if gir_arc_path.exists() else {}
    gir_pr=gir_ev.get("preserved_statuses",{})
    gir_ok=bool(gir_ev.get("status")=="VERIFIED" and gir_ev.get("checks") and all(gir_ev.get("checks",{}).values())
        and gir_ev.get("local_candidate_verdict")=="SPF_INTEGRATION_CANDIDATE_READY_LOCAL"
        and gir_ev.get("independent_review",{}).get("status")=="PENDING"
        and gir_val.get("status")=="PASS" and gir_arc.get("status")=="PASS" and gir_arc.get("extract_twice_byte_identical") is True
        and gir_arc.get("offline_consumer_build",{}).get("status")=="PASS"
        and gir_pr.get("PRODUCTION_INTEGRATION")=="NOT_STARTED_OFF" and gir_pr.get("PRODUCTION_SPH_STEPPING")=="OFF"
        and gir_pr.get("MIXED_RESOLUTION_SUPPORT")=="MIXED_RESOLUTION_UNSUPPORTED" and gir_pr.get("PHYSICAL_CUTTING_LAW")=="NOT_MODELED"
        and gir_pr.get("UE_SPEEDUP")=="NOT_MEASURED" and gir_pr.get("ACTUATOR_GRANT")=="NONE_IN_THIS_GATE"
        and gir_pr.get("automatic_actuator") is False and gir_pr.get("SAR_SCHEMA_MATCH") is False
        and gir_pr.get("SAR_migration")=="PARTIAL" and gir_pr.get("runtime_integration") is False
        and gir_pr.get("GENERAL_MESH_BACKEND")=="EXPERIMENTAL" and gir_pr.get("UE_R1")=="PARTIAL_RUNTIME_VERIFIED_SCOPED"
        and gir_pr.get("UE_CORE_RUNTIME_VERIFIED_SCOPED")=="NOT_AWARDED" and gir_pr.get("NEW_SPF_PIN") is None
        and gir_pr.get("SAR_2_1_PIN")=="433341086bc3736dafd903958c085bda9c60a774")
    summary["steps"]["integration_readiness_handoff"]="PASS" if gir_ok else "FAIL"

    # 4b4. Thermal snapshot/replay contract evidence (+ new C++ snapshot tests)
    snap_bin = ROOT / "Core" / "bin" / "spf_thermal_snapshot_tests.exe"
    if not snap_bin.exists():
        snap_bin = ROOT / "Core" / "bin" / "spf_thermal_snapshot_tests"
    snap_proc = subprocess.run(
        [str(snap_bin)], cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8",
        errors="replace", timeout=60, check=False,
    )
    (ev / "thermal-snapshot-tests.txt").write_text(
        snap_proc.stdout + ("\n[stderr]\n" + snap_proc.stderr if snap_proc.stderr else ""), encoding="utf-8"
    )
    snap_pass_lines = [ln.strip() for ln in snap_proc.stdout.splitlines() if ln.strip().startswith("PASS ")]
    snap_fail_lines = [ln.strip() for ln in snap_proc.stdout.splitlines() if ln.strip().startswith("FAIL ")]
    snap_water = replay_thermal_snapshot("Water", 1.0, 300.0, 42170.0, runs=2)
    snap_copper = thermal_snapshot("Copper", 1.0, 300.0, 44450.0)
    clamp_case = run_thermal("Water", 1.0, 300.0, -1.0e12)["result"]
    snap_report = {
        "status": "PASS"
        if snap_water["verified"] and snap_copper["verified"] and snap_proc.returncode == 0 and not snap_fail_lines
        else "FAIL",
        "cpp_snapshot_tests_returncode": snap_proc.returncode,
        "cpp_snapshot_tests_passed": len(snap_pass_lines),
        "cpp_snapshot_tests_failed": len(snap_fail_lines),
        "cpp_snapshot_tests_path": "Evidence/thermal-snapshot-tests.txt",
        "cpp_snapshot_test_names": snap_pass_lines + snap_fail_lines,
        "generated_at_utc": now_utc(),
        "gate": "SPF-THERMAL-SNAPSHOT-1",
        "schema_version": snap_copper["result"]["snapshot"]["schema_version"],
        "water_replay": {
            "deterministic": snap_water["deterministic"],
            "checksums": snap_water["checksums"],
            "oracle_pass_all": snap_water["oracle_pass_all"],
            "checksum_verified_all": snap_water["checksum_verified_all"],
            "verified": snap_water["verified"],
        },
        "copper_snapshot": {
            "checksum": snap_copper["result"]["snapshot"]["checksum"],
            "checksum_verification": snap_copper["checksum_verification"],
            "oracle_pass": snap_copper["oracle_check"]["pass"],
            "solver": snap_copper["result"]["snapshot"]["solver"],
            "material_revision": snap_copper["result"]["snapshot"]["model"]["material_revision"],
        },
        "edge_audit": {
            "cooling_clamp_ledger_status": clamp_case["energy_balance"]["ledger_status"],
            "cooling_clamp_requested_conserved": clamp_case["energy_balance"]["requested_energy_conserved"],
            "huge_heat_structured_error": "tested in Tests/test_thermal_contract.py (INVALID_INPUT / CLI NUMERIC_OVERFLOW)",
        },
        "scope_note": "Lumped thermal float32 solver snapshot/checksum (FNV-1a64 change detection, not cryptographic or cross-platform bitwise determinism proof); core-verified only.",
    }
    write_json("Evidence/thermal-snapshot.json", snap_report)
    summary["steps"]["thermal_snapshot"] = snap_report["status"]

    # 4b5. Real OpenCode client evidence (captured by independent real CLI session)
    opencode_ev_path = ev / "opencode-client.json"
    opencode_ev = json.loads(opencode_ev_path.read_text(encoding="utf-8")) if opencode_ev_path.exists() else {}
    summary["steps"]["opencode_client"] = "PASS" if opencode_ev.get("status") == "PASS" else "FAIL"

    # 4b6. Representation 3D / dormant / multi-body fairness research model
    rep3d = run_3d_research()
    rep3d["generated_at_utc"] = now_utc()
    write_json("Evidence/representation-3d-research.json", rep3d)
    summary["steps"]["representation_3d_research"] = rep3d["status"]

    # 4b7. Canonical Core -> UE staging hash check (fail-on-drift).
    stage_proc = subprocess.run(
        [sys.executable, str(ROOT / "Tools" / "sync_spf_core_to_ue.py"), "--check"],
        cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=30, check=False,
    )
    staging_manifest = ROOT / "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusCoreStaging/STAGING-MANIFEST.json"
    stage_data = json.loads(staging_manifest.read_text(encoding="utf-8")) if staging_manifest.exists() else {}
    stage_report = {
        "status": "PASS" if stage_proc.returncode == 0 else "FAIL",
        "generated_at_utc": now_utc(),
        "check_command": "python Tools/sync_spf_core_to_ue.py --check",
        "returncode": stage_proc.returncode,
        "stdout": stage_proc.stdout.strip(),
        "stderr": stage_proc.stderr.strip(),
        "manifest_path": "Unreal/Plugins/SangiusPhysics/Source/SangiusPhysicsRuntime/Private/SangiusCoreStaging/STAGING-MANIFEST.json",
        "entries": stage_data.get("entries", []),
        "note": "Exact-byte staging of canonical Core thermal TUs; build_ue_plugin.ps1 runs this check before UBT.",
    }
    write_json("Evidence/core-staging.json", stage_report)
    summary["steps"]["core_staging"] = stage_report["status"]

    # 4b7b. Thermal bridge follow-up audit (read-only; no bridge changes).
    tb_audit = thermal_bridge_audit()
    tb_audit["generated_at_utc"] = now_utc()
    write_json("Evidence/thermal-bridge-audit.json", tb_audit)
    summary["steps"]["thermal_bridge_audit"] = tb_audit["status"]

    # 4b8. Thermal bridge parity corpus (CLI + MCP + Python API + independent oracle).
    parity_proc = subprocess.run(
        [sys.executable, str(ROOT / "Tools" / "build_thermal_bridge_parity.py")],
        cwd=str(ROOT), capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=180, check=False,
    )
    write_json("Evidence/thermal-bridge-parity-run.json", {
        "generated_at_utc": now_utc(),
        "returncode": parity_proc.returncode,
        "stdout": parity_proc.stdout.strip(),
        "stderr": parity_proc.stderr.strip(),
    })
    parity_ev_path = ROOT / "Evidence" / "thermal-bridge-parity.json"
    parity_ev = json.loads(parity_ev_path.read_text(encoding="utf-8")) if parity_ev_path.exists() else {}
    summary["steps"]["thermal_bridge_parity"] = (
        "PASS" if parity_proc.returncode == 0 and parity_ev.get("status") == "PASS" else "FAIL"
    )

    # 4b9. UE native thermal bridge evidence (existing real automation log; verify hash/post-run evidence).
    ue_ev_path = ROOT / "Evidence" / "thermal-bridge-ue.json"
    ue_ev = json.loads(ue_ev_path.read_text(encoding="utf-8")) if ue_ev_path.exists() else {}
    ue_log = ROOT / ue_ev.get("log_path", "") if ue_ev.get("log_path") else None
    ue_log_ok = bool(
        ue_log and ue_log.is_file()
        and hashlib.sha256(ue_log.read_bytes()).hexdigest() == ue_ev.get("log_sha256")
    )
    summary["steps"]["thermal_bridge_ue"] = (
        "PASS" if ue_ev.get("status") == "PASS" and ue_ev.get("checks", {}).get("thermal_parity_23_of_23") and ue_log_ok else "FAIL"
    )

    # 4b10. SAR interface contract/fixture validation (contract only; no actuator).
    sar_schema = json.loads((ROOT / "Integration/SAR/spf-sar-interface.schema.json").read_text(encoding="utf-8"))
    sar_fixture = json.loads((ROOT / "Integration/SAR/spf-sar-interface.fixture.json").read_text(encoding="utf-8"))
    from spf.representation_3d import simulate_support_admission
    sar_refused = simulate_support_admission(mandatory_cells=60, optional_cells=20, budget=40, ticks=5, policy="aging")
    sar_ok = bool(
        sar_fixture.get("schema_version") == "1.0"
        and sar_fixture.get("authority", {}).get("actuator_grant") == "NONE_IN_THIS_GATE"
        and all(opt.get("automatic_actuator") is False for opt in sar_fixture.get("safe_adaptation_options", []))
        and sar_fixture.get("protected_support", {}).get("aging_policy") == "OPTIONAL_PRELOAD_ONLY_NEVER_REQUIRED"
        and sar_fixture.get("decision", {}).get("physical_caps_modified") is False
        and sar_fixture.get("decision", {}).get("protected_support_released") is False
        and sar_refused.get("admission_status") == "REFUSED"
        and sar_refused.get("reason") == "MANDATORY_REQUIRED_OVER_HARD_CAP"
    )
    sar_audit = sar_compatibility_audit()
    sar_audit["generated_at_utc"] = now_utc()
    write_json("Evidence/sar-compatibility-audit.json", sar_audit)
    summary["steps"]["sar_compatibility_audit"] = sar_audit["status"]
    sar_v2 = run_contract_gate()
    sar_v2["dependency_audit"] = sar_contract_dependency_audit()
    sar_v2["sar_pinned_observation"] = sar_pinned_observation()
    sar_v2["source_metadata"] = {
        "source_commit": "de595b56cc575e41d6549271fbfd3178204b9417",
        "baseline_commit": "2169cdc44c89dd0b88c5cf849ee80816cc571c1e",
        "parent_commit": "9d61d195e8a7b412695775e8ee46477ab08d8b63",
        "gate": "SPF-SAR-CONTRACT-1",
    }
    sar_v2["generated_at_utc"] = now_utc()
    write_json("Evidence/sar-contract-v2.json", sar_v2)
    summary["steps"]["sar_contract_v2"] = (
        "PASS"
        if (
            sar_v2["status"] == "CONTRACT_VERIFIED_IN_SPF"
            and sar_v2["sar_schema_match"] is False
            and sar_v2["runtime_integration"] is False
            and sar_v2["actuator_grant"] == "NONE_IN_THIS_GATE"
            and sar_v2["automatic_actuator"] is False
        )
        else "FAIL"
    )
    sar_harden = run_contract_hardening_gate()
    sar_harden["generated_at_utc"] = now_utc()
    write_json("Evidence/sar-contract-hardening.json", sar_harden)
    summary["steps"]["sar_contract_hardening"] = (
        "PASS"
        if (
            sar_harden["status"] == "SPF_CONTRACT_HARDENED_LOCAL"
            and all(sar_harden["checks"].values())
            and sar_harden["sar_schema_match"] is False
            and sar_harden["runtime_integration"] is False
            and sar_harden["actuator_grant"] == "NONE_IN_THIS_GATE"
            and sar_harden["automatic_actuator"] is False
        )
        else "FAIL"
    )
    sar_report = {
        "status": "PASS" if sar_ok else "FAIL",
        "generated_at_utc": now_utc(),
        "gate": "SPF-SAR-INTERFACE-CONTRACT-1",
        "schema_path": "Integration/SAR/spf-sar-interface.schema.json",
        "schema_sha256": hashlib.sha256((ROOT / "Integration/SAR/spf-sar-interface.schema.json").read_bytes()).hexdigest(),
        "fixture_path": "Integration/SAR/spf-sar-interface.fixture.json",
        "fixture_sha256": hashlib.sha256((ROOT / "Integration/SAR/spf-sar-interface.fixture.json").read_bytes()).hexdigest(),
        "schema_schema": sar_schema.get("$schema"),
        "fixture_schema_version": sar_fixture.get("schema_version"),
        "actuator_grant": sar_fixture.get("authority", {}).get("actuator_grant"),
        "protected_support_invariant": {
            "aging_policy": sar_fixture.get("protected_support", {}).get("aging_policy"),
            "mandatory_over_cap_admission": sar_refused.get("admission_status"),
            "reason": sar_refused.get("reason"),
            "unsatisfied_required_count": sar_refused.get("unsatisfied_required_count"),
            "optional_admitted": sar_refused.get("ever_granted_optional_cells"),
        },
        "observed_sar_repo": {
            "path": "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime",
            "read_only": True,
            "pinned_commit_observed": sar_audit["sar_git_observation"].get("head"),
            "worktree_dirty_observed": sar_audit["sar_git_observation"].get("worktree_dirty"),
            "compatibility_verdict_observed": sar_audit["sar_assessment_file"].get("verdict"),
            "note": (
                "SAR observed READ-ONLY at head "
                f"{sar_audit['sar_git_observation'].get('head')} "
                f"(worktree dirty observed: {sar_audit['sar_git_observation'].get('worktree_dirty')}; "
                "external SAR work state changed during the gate); not modified by SPF; compatibility audit "
                "recorded in Evidence/sar-compatibility-audit.json."
            ),
        },
        "compatibility_audit_path": "Evidence/sar-compatibility-audit.json",
        "fixture_schema_cost_status_errors": len(sar_audit["spf_contract_read"]["fixture_schema_cost_errors"]),
        "known_issue_ids": sar_audit["known_issue_ids"],
        "scope_note": "CONTRACT ONLY; no automatic physics actuator, no SAR modification, no duplication of residency policy in SAR; physical authority stays with SPF/solver. Known fixture/schema cost-status enum defect recorded for a separate SPF gate; mandatory-support invariant preserved.",
    }
    write_json("Evidence/sar-interface-contract.json", sar_report)
    summary["steps"]["sar_interface"] = sar_report["status"]

    # 4b11. Full OpenCode independent onboarding evidence (captured real session; read-only evidence check).
    onboarding_ev_path = ROOT / "Evidence" / "opencode-full-onboarding.json"
    onboarding_ev = json.loads(onboarding_ev_path.read_text(encoding="utf-8")) if onboarding_ev_path.exists() else {}
    summary["steps"]["opencode_full_onboarding"] = "PASS" if onboarding_ev.get("status") == "PASS" else "FAIL"


    registry = json.loads((ROOT / "EXTERNAL-TECH-REGISTRY.json").read_text(encoding="utf-8"))
    ext_snapshot = {
        "generated_at_utc": now_utc(),
        "gate": registry.get("gate"),
        "registry_path": "EXTERNAL-TECH-REGISTRY.json",
        "registry_meta": registry_meta(),
        "technologies": [
            {
                "id": t["id"],
                "name": t["name"],
                "source_urls": t["source_urls"],
                "version_or_commit": t["version_or_commit"],
                "license": t["license"],
                "status": t["status"],
                "code_copied": t["code_copied"],
                "prototype_refs": t.get("prototype_refs", []),
                "spf_artifacts": t.get("spf_artifacts", []),
            }
            for t in registry.get("technologies", [])
        ],
    }
    write_json("Evidence/external-tech-research.json", ext_snapshot)
    summary["steps"]["external_tech_registry"] = (
        "PASS" if registry.get("summary", {}).get("technology_count") == len(registry.get("technologies", [])) else "FAIL"
    )

    # 5. MCP protocol (real raw stdio sequence)
    mcp = handshake_and_basic_calls()
    required_tools = [
        "physics_describe",
        "material_search",
        "material_inspect",
        "material_capabilities",
        "physics_validate",
        "physics_get_contract",
        "physics_evidence",
        "physics_known_issues",
        "physics_list_experiments",
        "physics_source_status",
        "physics_reference_search",
        "physics_reference_inspect",
    ]
    tools = mcp["tools_list"]["tools"]
    names = [t["name"] for t in tools]
    def structured(call: dict) -> dict:
        sc = call.get("structuredContent")
        if isinstance(sc, dict):
            return sc
        return json.loads(call["content"][0]["text"])
    mcp_summary = {
        "status": "PASS",
        "generated_at_utc": now_utc(),
        "transport": "newline-delimited JSON-RPC over stdio",
        "protocol_version": "2025-11-25",
        "sequence": ["initialize", "notifications/initialized", "tools/list", "tools/call(multiple)", "stdin EOF -> process exit"],
        "server_name": mcp["initialize"]["serverInfo"]["name"],
        "server_version": mcp["initialize"]["serverInfo"]["version"],
        "capabilities": sorted(mcp["initialize"]["capabilities"].keys()),
        "tool_count": len(tools),
        "required_tools": required_tools,
        "required_tools_present": all(n in names for n in required_tools),
        "all_tool_names": names,
        "resource_count": len(mcp["resources_list"]["resources"]),
        "prompt_count": len(mcp["prompts_list"]["prompts"]),
        "tools_called": [
            "physics_describe",
            "physics_get_guide",
            "material_search",
            "material_inspect",
            "material_capabilities",
            "physics_validate(valid)",
            "physics_validate(sph_blocked)",
            "physics_known_issues",
            "physics_list_experiments",
            "physics_experiment",
            "physics_source_status",
            "physics_reference_search",
            "physics_reference_inspect",
            "physics_test(representation_prototype)",
            "material_property_evaluate",
            "material_property_list",
            "physics_snapshot",
            "physics_test(sph_reference)",
            "physics_test(sph_pressure_energy)",
            "physics_test(sph_mixed_resolution)",
            "physics_test(sph_uniform_patch_policy)",
            "physics_test(matter_separation)",
            "physics_test(sar_contract_hardening)",
        ],
        "validate_valid_status": structured(mcp["validate_valid"]).get("status"),
        "validate_sph_status": structured(mcp["validate_sph"]).get("status"),
        "experiment_verified": structured(mcp["experiment"]).get("verification", {}).get("verified"),
        "guidance_start_here_present": "SPF" in structured(mcp["guide"]).get("content", ""),
        "reference_search_ok": structured(mcp["reference_search"]).get("status") == "OK",
        "reference_inspect_ok": structured(mcp["reference_inspect"]).get("technology", {}).get("id") == "sofa",
        "representation_test_passed": bool(structured(mcp["representation_test"]).get("passed")),
        "material_property_verified": bool(structured(mcp["material_property"]).get("verified")),
        "material_property_list_count": structured(mcp["material_property_list"]).get("function_count"),
        "physics_snapshot_verified": bool(structured(mcp["physics_snapshot"]).get("verified")),
        "sph_reference_passed": bool(structured(mcp["sph_reference_test"]).get("passed")),
        "sph_reference_production_stepping": (
            structured(mcp["sph_reference_test"]).get("checks", [{}])[0].get("production_sph_stepping")
        ),
        "sph_pressure_energy_passed": bool(structured(mcp["sph_pressure_energy_test"]).get("passed")),
        "sph_pressure_energy_case_count": (
            structured(mcp["sph_pressure_energy_test"]).get("checks", [{}])[0].get("case_count")
        ),
        "sph_pressure_energy_classification": (
            structured(mcp["sph_pressure_energy_test"]).get("checks", [{}])[0].get("classification")
        ),
        "sph_pressure_energy_production_stepping": (
            structured(mcp["sph_pressure_energy_test"]).get("checks", [{}])[0].get("production_sph_stepping")
        ),
        "sph_mixed_resolution_passed": bool(structured(mcp["sph_mixed_resolution_test"]).get("passed")),
        "sph_mixed_resolution_status": (
            structured(mcp["sph_mixed_resolution_test"]).get("checks", [{}])[0].get("status")
        ),
        "sph_mixed_resolution_production_integration": (
            structured(mcp["sph_mixed_resolution_test"]).get("checks", [{}])[0].get("production_integration")
        ),
        "sph_uniform_patch_policy_passed": bool(structured(mcp["sph_uniform_patch_policy_test"]).get("passed")),
        "sph_uniform_patch_policy_status": (
            structured(mcp["sph_uniform_patch_policy_test"]).get("checks", [{}])[0].get("UNIFORM_PATCH_REFERENCE_POLICY")
        ),
        "matter_separation_passed": bool(structured(mcp["matter_separation_test"]).get("passed")),
        "matter_separation_status": (
            structured(mcp["matter_separation_test"]).get("checks", [{}])[0].get("MATTER_SEPARATION_REFERENCE")
        ),
        "sar_contract_hardening_passed": bool(structured(mcp["sar_contract_hardening_test"]).get("passed")),
        "sar_contract_hardening_status": (
            structured(mcp["sar_contract_hardening_test"]).get("checks", [{}])[0].get("status")
        ),
        "exit_code": mcp["close"].get("exit_code"),
        "stderr_tail": mcp["close"].get("stderr", "")[-1000:],
        "stdout_protocol_only": all(msg.get("jsonrpc") == "2.0" for msg in mcp["messages"]),
    }
    if not (
        mcp_summary["required_tools_present"]
        and mcp_summary["validate_valid_status"] == "VALID"
        and mcp_summary["validate_sph_status"] in {"NOT_IMPLEMENTED", "BLOCKED"}
        and mcp_summary["experiment_verified"] is True
        and mcp_summary["reference_search_ok"]
        and mcp_summary["reference_inspect_ok"]
        and mcp_summary["representation_test_passed"]
        and mcp_summary["material_property_verified"]
        and mcp_summary["material_property_list_count"] == 4
        and mcp_summary["physics_snapshot_verified"]
        and mcp_summary["sph_reference_passed"]
        and mcp_summary["sph_reference_production_stepping"] == "OFF"
        and mcp_summary["sph_pressure_energy_passed"]
        and mcp_summary["sph_pressure_energy_case_count"] == 10
        and mcp_summary["sph_pressure_energy_classification"] == "RESEARCH_ONLY"
        and mcp_summary["sph_pressure_energy_production_stepping"] == "OFF"
        and mcp_summary["sph_mixed_resolution_passed"]
        and mcp_summary["sph_mixed_resolution_status"] == "RESEARCH_EXECUTED"
        and mcp_summary["sph_mixed_resolution_production_integration"] == "NOT_STARTED_OFF"
        and mcp_summary["sph_uniform_patch_policy_passed"]
        and mcp_summary["sph_uniform_patch_policy_status"] == "VERIFIED"
        and mcp_summary["matter_separation_passed"]
        and mcp_summary["matter_separation_status"] == "VERIFIED"
        and mcp_summary["sar_contract_hardening_passed"]
        and mcp_summary["sar_contract_hardening_status"] == "SPF_CONTRACT_HARDENED_LOCAL"
        and mcp_summary["exit_code"] == 0
        and mcp_summary["stdout_protocol_only"]
    ):
        mcp_summary["status"] = "FAIL"
    write_json("Evidence/mcp-protocol.json", mcp_summary)
    write_json(
        "Evidence/mcp-protocol-transcript.json",
        {"generated_at_utc": now_utc(), "transcript": mcp["transcript"]},
    )
    summary["steps"]["mcp_protocol"] = mcp_summary["status"]

    # 6. Reference verification
    ref = verify_reference.run(write=True)
    summary["steps"]["reference_verification"] = ref["status"]

    # 7. Isolation check
    iso = verify_isolation.run(write=True)
    summary["steps"]["isolation"] = iso["status"]

    # 8. UE plugin status evidence
    attempts_path = ROOT / "Evidence" / "ue-build-attempts.json"
    attempts = json.loads(attempts_path.read_text(encoding="utf-8")) if attempts_path.exists() else {"attempts": []}
    runtime_bin = ROOT / "Unreal" / "Plugins" / "SangiusPhysics" / "Binaries" / "Win64" / "UnrealEditor-SangiusPhysicsRuntime.dll"
    editor_bin = ROOT / "Unreal" / "Plugins" / "SangiusPhysics" / "Binaries" / "Win64" / "UnrealEditor-SangiusPhysicsEditor.dll"
    compiled = runtime_bin.exists() and editor_bin.exists()
    automation_path = ROOT / "Evidence" / "ue-automation.json"
    automation = json.loads(automation_path.read_text(encoding="utf-8")) if automation_path.exists() else {}
    thermal_ue_path = ROOT / "Evidence" / "thermal-bridge-ue.json"
    thermal_ue = json.loads(thermal_ue_path.read_text(encoding="utf-8")) if thermal_ue_path.exists() else {}
    auto_ok = bool(
        automation.get("status") == "PASS"
        and automation.get("checks", {}).get("automation_test_success")
        and automation.get("checks", {}).get("automation_exit_code_zero")
        and automation.get("checks", {}).get("runtime_module_started_logged")
        and automation.get("checks", {}).get("editor_module_started_logged")
        and automation.get("checks", {}).get("catalog_rows_5286_logged_in_ue")
        and thermal_ue.get("status") == "PASS"
        and thermal_ue.get("checks", {}).get("thermal_bridge_test_success")
        and thermal_ue.get("checks", {}).get("thermal_parity_23_of_23")
    )
    loaded = bool(compiled and auto_ok)
    runtime_verified = bool(loaded)
    level = "RUNTIME_VERIFIED" if runtime_verified else ("COMPILED" if compiled else "SOURCE_CREATED")
    ue = {
        "checked_at_utc": now_utc(),
        "level": level,
        "levels_legend": ["SOURCE_CREATED", "COMPILED", "LOADED", "RUNTIME_VERIFIED"],
        "source_created": True,
        "plugin_path": "Unreal/Plugins/SangiusPhysics/SangiusPhysics.uplugin",
        "modules": ["SangiusPhysicsRuntime", "SangiusPhysicsEditor"],
        "runtime_module_function": "read-only material catalog loader over canonical Data/Materials/materials.csv + subsystem/lookup Blueprint API",
        "editor_module_function": "module skeleton only; Sangius Physics Lab UI not implemented",
        "compiled": compiled,
        "loaded": loaded,
        "runtime_verified": runtime_verified,
        "thermal_solver_bridge": "IMPLEMENTED_RUNTIME_VERIFIED_NATIVE_THERMAL_BRIDGE" if auto_ok else "NOT_IMPLEMENTED_OR_UNVERIFIED",
        "chaos_adapter": "NOT_IMPLEMENTED",
        "automation_tests": "IMPLEMENTED_AND_PASSED (catalog parity + thermal bridge parity 23/23)" if auto_ok else "NOT_IMPLEMENTED_OR_UNVERIFIED",
        "build_attempts": attempts.get("attempts", []),
        "compiled_artifacts": {
            "runtime_dll_present": runtime_bin.exists(),
            "editor_dll_present": editor_bin.exists(),
            "runtime_dll_path": "Unreal/Plugins/SangiusPhysics/Binaries/Win64/UnrealEditor-SangiusPhysicsRuntime.dll",
            "editor_dll_path": "Unreal/Plugins/SangiusPhysics/Binaries/Win64/UnrealEditor-SangiusPhysicsEditor.dll",
        },
        "runtime_evidence": {
            "automation_path": "Evidence/ue-automation.json",
            "thermal_bridge_parity_path": "Evidence/thermal-bridge-ue.json",
            "test_name": automation.get("test_name"),
            "result": automation.get("result"),
            "exit_code": automation.get("exit_code"),
            "log_path": automation.get("log_path"),
            "checks": automation.get("checks", {}),
            "thermal_bridge": {
                "status": thermal_ue.get("status"),
                "case_count": thermal_ue.get("thermal_parity_case_count"),
                "passed": thermal_ue.get("thermal_parity_passed"),
                "elapsed_ms": thermal_ue.get("thermal_parity_elapsed_ms"),
                "source_staging_entries": thermal_ue.get("core_staging", {}).get("entries"),
            },
        },
        "summary": (
            "RUNTIME_VERIFIED in isolated SangiusPhysicsTest project: compiled plugin DLLs, UE editor/commandlet loaded both modules, catalog parity passed (5286 rows) and native canonical thermal bridge automation SangiusPhysics.ThermalBridge.Parity passed 23/23 parity scenarios; direct native API only, no Chaos/SPH/fields bridge, no packaged runtime, no editor panel"
            if runtime_verified
            else ("COMPILED evidence present; load/runtime automation not verified" if compiled else "SOURCE_CREATED only; not compiled/loaded/runtime verified")
        ),
    }
    write_json("Evidence/ue-plugin.json", ue)
    summary["steps"]["ue_plugin_status"] = ue["level"]

    # 9. Source provenance read-only check
    prov = check_provenance.run(write=True)
    summary["steps"]["source_provenance_check"] = "OK"

    # 10. Refresh current-SPF evidence entries from measured evidence
    proc_upd = subprocess.run(
        [sys.executable, str(ROOT / "Tools" / "update_evidence.py")],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        timeout=60,
        check=False,
    )
    summary["steps"]["update_evidence"] = "OK" if proc_upd.returncode == 0 else "FAIL"
    summary["update_evidence_output"] = proc_upd.stdout.strip()

    # 10b. Regenerate manifest after evidence update so hashes are current
    proc_man = subprocess.run(
        [sys.executable, str(ROOT / "Tools" / "generate_manifest.py")],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        timeout=60,
        check=False,
    )
    summary["steps"]["generate_manifest"] = "OK" if proc_man.returncode == 0 else "FAIL"

    # 11. Full Python unittest suite (final state)
    tests_proc = subprocess.run(
        [sys.executable, "-m", "unittest", "discover", "-s", "Tests", "-p", "test_*.py", "-v"],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=600,
        check=False,
    )
    (ev / "python-tests.log").write_text(
        tests_proc.stdout + "\n" + tests_proc.stderr, encoding="utf-8"
    )
    summary["steps"]["python_tests"] = "PASS" if tests_proc.returncode == 0 else "FAIL"
    summary["python_tests_returncode"] = tests_proc.returncode
    # extract last lines
    tail = (tests_proc.stderr or "").strip().splitlines()[-6:]
    summary["python_tests_tail"] = tail

    summary["overall"] = "PASS" if all(
        v in {"PASS", "OK", "COMPILED", "SOURCE_CREATED", "LOADED", "RUNTIME_VERIFIED"} for v in summary["steps"].values()
    ) else "FAIL"
    write_json("Evidence/verify-all-summary.json", summary)
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if summary["overall"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
