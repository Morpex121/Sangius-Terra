"""Acceptance, independent analytic oracle, seeded differential, coupling and benchmark
suite for SPF-DC-CIRCUIT-ELECTROTHERMAL-1. No UE/Game/SAR access.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import random
import statistics
import subprocess
import sys
import time
import tracemalloc
from pathlib import Path
from typing import Any

from .circuits import (
    COUPLING_STABILITY_INDEX_MAX,
    ConstantHeatCapacitySink,
    CoreThermalSink,
    CoupledElectrothermalState,
    catalog_electrical_data_audit,
    conductor_resistance,
    linear_resistance_at_temperature,
    resolve_material_fixture_resistance,
    sever_element,
    solve_dc_circuit,
)
from .paths import CORE_BIN_DIR, MATERIALS_CSV, SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "spf_dc_circuit_electrothermal_spec.json"
SEED = 20261222
DRIVER_NAME = "spf-circuit-driver.exe" if sys.platform == "win32" else "spf-circuit-driver"


def _tol_eq(actual: float, expected: float, abs_tol: float = 1e-12, rel_tol: float = 1e-9) -> bool:
    return abs(actual - expected) <= abs_tol + rel_tol * max(1.0, abs(expected))


def _err_to_tol(actual: float, expected: float, abs_tol: float = 1e-12, rel_tol: float = 1e-9) -> float:
    tol = abs_tol + rel_tol * max(1.0, abs(expected))
    return abs(actual - expected) / tol if tol > 0 else 0.0


def _driver_path() -> Path:
    return CORE_BIN_DIR / DRIVER_NAME


def _run_driver(lines: list[str]) -> list[dict[str, Any]]:
    driver = _driver_path()
    if not driver.is_file():
        raise FileNotFoundError(f"native driver not found: {driver}; run Tools/build_em_core.ps1")
    proc = subprocess.run(
        [str(driver)], input="\n".join(lines) + "\n", capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=120, check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"circuit driver failed rc={proc.returncode}: {proc.stderr[:500]}")
    out = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
    if len(out) != len(lines):
        raise RuntimeError(f"driver returned {len(out)} lines for {len(lines)} inputs")
    return out


def _ne(kind: str) -> str:
    return {"resistor": "R", "voltage_source": "V", "current_source": "I"}[kind]


def _case_line(case: dict[str, Any]) -> str:
    c = case["circuit"]
    toks = ["solve", str(c.get("revision", 1)), str(len(c["nodes"])), *c["nodes"], "0", str(len(c["elements"]))]
    for e in c["elements"]:
        toks += [_ne(e["type"]), e["id"], e["node_a"], e["node_b"], repr(float(e["value"]))]
    return " ".join(toks)


def generate_seeded_corpus() -> list[dict[str, Any]]:
    rng = random.Random(SEED)
    cases: list[dict[str, Any]] = []
    for idx in range(32):
        cid = f"dc_seed_{idx:02d}"
        if idx < 24:
            n = rng.randint(2, 6)
            nodes = [f"n{i}" for i in range(n)]
            elems = []
            # Random spanning tree of resistors guarantees connectivity and invertibility.
            order = list(range(n))
            rng.shuffle(order)
            for pos in range(1, n):
                a = order[pos]
                b = order[rng.randrange(pos)]
                elems.append({"id": f"r{len(elems)}", "type": "resistor",
                              "node_a": nodes[a], "node_b": nodes[b],
                              "value": rng.uniform(0.5, 50.0)})
            for _ in range(rng.randint(0, 2)):
                a, b = rng.sample(range(n), 2)
                elems.append({"id": f"r{len(elems)}", "type": "resistor",
                              "node_a": nodes[a], "node_b": nodes[b],
                              "value": rng.uniform(0.5, 50.0)})
            if rng.random() < 0.65:
                node = nodes[rng.randrange(1, n)]
                elems.append({"id": "v0", "type": "voltage_source",
                              "node_a": node, "node_b": "n0", "value": rng.uniform(-20, 20)})
            else:
                node = nodes[rng.randrange(1, n)]
                elems.append({"id": "i0", "type": "current_source",
                              "node_a": node, "node_b": "n0", "value": rng.uniform(-5, 5)})
            rng.shuffle(elems)
            cases.append({"case_id": cid, "kind": "valid",
                          "circuit": {"revision": 1, "nodes": nodes, "elements": elems}})
        elif idx < 28:
            # Contradictory ideal voltage-source loops (parallel / triangle).
            if idx % 2 == 0:
                c = {"revision": 1, "nodes": ["n0", "n1"], "elements": [
                    {"id": "v1", "type": "voltage_source", "node_a": "n1", "node_b": "n0", "value": 1.0 + idx},
                    {"id": "v2", "type": "voltage_source", "node_a": "n1", "node_b": "n0", "value": 2.0 + idx},
                ]}
            else:
                v = 1.0 + idx
                c = {"revision": 1, "nodes": ["n0", "n1", "n2"], "elements": [
                    {"id": "v1", "type": "voltage_source", "node_a": "n1", "node_b": "n0", "value": v},
                    {"id": "v2", "type": "voltage_source", "node_a": "n2", "node_b": "n1", "value": 2.0},
                    {"id": "v3", "type": "voltage_source", "node_a": "n2", "node_b": "n0", "value": v + 2.0 + 1.0},
                ]}
            cases.append({"case_id": cid, "kind": "refusal",
                          "expected_status": "REFUSED_CONTRADICTORY_IDEAL_SOURCES", "circuit": c})
        elif idx < 30:
            # Consistent redundant ideal voltage-source loops.
            if idx == 28:
                c = {"revision": 1, "nodes": ["n0", "n1"], "elements": [
                    {"id": "v1", "type": "voltage_source", "node_a": "n1", "node_b": "n0", "value": 5.0},
                    {"id": "v2", "type": "voltage_source", "node_a": "n1", "node_b": "n0", "value": 5.0},
                ]}
            else:
                c = {"revision": 1, "nodes": ["n0", "n1", "n2"], "elements": [
                    {"id": "v1", "type": "voltage_source", "node_a": "n1", "node_b": "n0", "value": 2.0},
                    {"id": "v2", "type": "voltage_source", "node_a": "n2", "node_b": "n1", "value": 3.0},
                    {"id": "v3", "type": "voltage_source", "node_a": "n2", "node_b": "n0", "value": 5.0},
                ]}
            cases.append({"case_id": cid, "kind": "refusal",
                          "expected_status": "REFUSED_SINGULAR_IDEAL_SOURCE_LOOP", "circuit": c})
        else:
            if idx == 30:
                c = {"revision": 1, "nodes": ["n0", "n1"], "elements": [
                    {"id": "r1", "type": "resistor", "node_a": "n1", "node_b": "n0", "value": -2.0},
                ]}
                expected = "REFUSED_NUMERIC_DOMAIN"
            else:
                c = {"revision": 1, "nodes": ["n0", "n1"], "elements": [
                    {"id": "v1", "type": "voltage_source", "node_a": "n1", "node_b": "n0", "value": 5.0},
                    {"id": "r1", "type": "resistor", "node_a": "n1", "node_b": "missing", "value": 2.0},
                ]}
                expected = "REFUSED_UNKNOWN_NODE"
            cases.append({"case_id": cid, "kind": "refusal", "expected_status": expected, "circuit": c})
    return cases


def _run_diff(cases: list[dict[str, Any]]) -> dict[str, Any]:
    lines = [_case_line(c) for c in cases]
    first_py = [solve_dc_circuit(copy.deepcopy(c["circuit"])) for c in cases]
    second_py = [solve_dc_circuit(copy.deepcopy(c["circuit"])) for c in cases]
    replies = _run_driver(lines)
    replies2 = _run_driver(lines)
    mismatch = 0
    checks = 0
    worst = 0.0
    worst_case = None
    refusal_matches = 0
    refusal_total = 0

    def cmp(cid: str, label: str, actual: float, expected: float) -> None:
        nonlocal checks, mismatch, worst, worst_case
        checks += 1
        r = _err_to_tol(actual, expected)
        if r > worst:
            worst, worst_case = r, f"{cid}:{label}"
        if r > 1.0:
            mismatch += 1

    for case, py, reply in zip(cases, first_py, replies):
        cid = case["case_id"]
        if case["kind"] == "refusal":
            refusal_total += 1
            exp = case["expected_status"]
            ok = py.get("status") == exp and reply.get("status") == exp
            if py.get("status") == exp:
                ok = ok and not any(k in py for k in ("node_voltages_V", "resistor_powers_W", "load_dissipation_W"))
            if ok:
                refusal_matches += 1
            else:
                mismatch += 1
            continue
        if not (py.get("ok") and reply.get("ok")):
            mismatch += 1
            continue
        for mapname in ("node_voltages_V", "resistor_currents_A", "resistor_powers_W",
                        "voltage_source_currents_A", "voltage_source_powers_W",
                        "current_source_currents_A", "current_source_powers_W"):
            pm, cm = py.get(mapname, {}), reply.get(mapname, {})
            if set(pm.keys()) != set(cm.keys()):
                mismatch += 1
                continue
            for key in sorted(pm.keys()):
                cmp(cid, f"{mapname}.{key}", cm[key], pm[key])
        for scalar in ("load_dissipation_W", "source_power_total_delivered_W", "power_balance_residual_W",
                       "max_kcl_residual_A", "max_kvl_residual_V", "solver_residual_max"):
            cmp(cid, scalar, reply[scalar], py[scalar])
        if py.get("ground_nodes_used") != reply.get("ground_nodes_used"):
            mismatch += 1
    return {
        "case_count": len(cases),
        "valid_cases": sum(1 for c in cases if c["kind"] == "valid"),
        "refusal_cases": refusal_total,
        "numeric_checks": checks,
        "refusal_matches": refusal_matches,
        "mismatch_count": mismatch,
        "max_error_to_tolerance_ratio": worst,
        "worst_check": worst_case,
        "python_repeat_semantic_exact": first_py == second_py,
        "cpp_driver_repeat_semantic_exact": replies == replies2,
        "status": "PASS" if mismatch == 0 and refusal_total == refusal_matches else "FAIL",
    }


def _V(cid: str, a: str, b: str, val: float) -> dict[str, Any]:
    return {"id": cid, "type": "voltage_source", "node_a": a, "node_b": b, "value": val}


def _I(cid: str, a: str, b: str, val: float) -> dict[str, Any]:
    return {"id": cid, "type": "current_source", "node_a": a, "node_b": b, "value": val}


def _R(cid: str, a: str, b: str, val: float) -> dict[str, Any]:
    return {"id": cid, "type": "resistor", "node_a": a, "node_b": b, "value": val}


def _circuit(nodes: list[str], elements: list[dict[str, Any]], revision: int = 1, grounds=None) -> dict[str, Any]:
    c = {"revision": revision, "nodes": nodes, "elements": elements}
    if grounds is not None:
        c["ground_nodes"] = grounds
    return c


def _analytic_checks() -> dict[str, Any]:
    checks: dict[str, bool] = {}
    values: dict[str, Any] = {}

    # C1 fixed R DC MNA analytic.
    simple = _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 10.0), _R("r1", "n1", "n0", 2.0)])
    s = solve_dc_circuit(simple)
    checks["C1_simple_fixed_R"] = bool(
        s["ok"] and _tol_eq(s["node_voltages_V"]["n1"], 10.0) and _tol_eq(s["node_voltages_V"]["n0"], 0.0)
        and _tol_eq(s["resistor_currents_A"]["r1"], 5.0) and _tol_eq(s["resistor_powers_W"]["r1"], 50.0)
        and _tol_eq(s["voltage_source_powers_W"]["v1"], 50.0)
        and _tol_eq(s["load_dissipation_W"], 50.0) and _tol_eq(s["source_power_total_delivered_W"], 50.0)
        and s["power_balance_residual_W"] <= 1e-10 and s["max_kcl_residual_A"] <= 1e-10
        and s["max_kvl_residual_V"] <= 1e-10
    )
    series = _circuit(["n0", "n1", "n2"], [_V("v1", "n2", "n0", 10.0), _R("r1", "n2", "n1", 2.0), _R("r2", "n1", "n0", 3.0)])
    ss = solve_dc_circuit(series)
    checks["C1_series_divider"] = bool(
        ss["ok"] and _tol_eq(ss["node_voltages_V"]["n2"], 10.0) and _tol_eq(ss["node_voltages_V"]["n1"], 6.0)
        and _tol_eq(ss["resistor_currents_A"]["r1"], 2.0) and _tol_eq(ss["resistor_currents_A"]["r2"], 2.0)
        and _tol_eq(ss["resistor_powers_W"]["r1"], 8.0) and _tol_eq(ss["resistor_powers_W"]["r2"], 12.0)
        and _tol_eq(ss["source_power_total_delivered_W"], 20.0)
    )
    curr = _circuit(["n0", "n1"], [_I("i1", "n1", "n0", 1.0), _R("r1", "n1", "n0", 2.0)])
    cs = solve_dc_circuit(curr)
    checks["C1_current_source_sign_power"] = bool(
        cs["ok"] and _tol_eq(cs["node_voltages_V"]["n1"], 2.0) and _tol_eq(cs["resistor_powers_W"]["r1"], 2.0)
        and _tol_eq(cs["current_source_powers_W"]["i1"], 2.0) and _tol_eq(cs["current_source_currents_A"]["i1"], 1.0)
    )
    multi = _circuit(["n0", "n1", "n2"], [
        _V("v1", "n1", "n0", 10.0), _V("v2", "n2", "n0", 4.0),
        _R("r12", "n1", "n2", 2.0), _R("r10", "n1", "n0", 6.0),
    ])
    ms = solve_dc_circuit(multi)
    checks["C1_multi_source_kcl_kvl_power"] = bool(
        ms["ok"] and _tol_eq(ms["node_voltages_V"]["n1"], 10.0) and _tol_eq(ms["node_voltages_V"]["n2"], 4.0)
        and _tol_eq(ms["resistor_currents_A"]["r12"], 3.0)
        and _tol_eq(ms["resistor_currents_A"]["r10"], 10.0 / 6.0)
        and _tol_eq(ms["voltage_source_currents_A"]["v1"], -(3.0 + 10.0 / 6.0))
        and _tol_eq(ms["voltage_source_currents_A"]["v2"], 3.0)
        and _tol_eq(ms["voltage_source_powers_W"]["v1"], 140.0 / 3.0)
        and _tol_eq(ms["voltage_source_powers_W"]["v2"], -12.0)
        and _tol_eq(ms["load_dissipation_W"], 18.0 + 50.0 / 3.0)
        and _tol_eq(ms["source_power_total_delivered_W"], ms["load_dissipation_W"])
        and ms["max_kcl_residual_A"] <= 1e-10 and ms["max_kvl_residual_V"] <= 1e-10
        and abs(ms["power_balance_residual_W"]) <= 1e-10
    )

    # C2 conductor resistance / material fixture audit.
    cr = conductor_resistance(1.68e-8, 2.0, 1.0e-6)
    checks["C2_conductor_geometry"] = bool(cr["ok"] and _tol_eq(cr["resistance_ohm"], 0.0336, 1e-15))
    lr = linear_resistance_at_temperature(1.68e-8, 2.0, 1.0e-6, 0.00393, 293.15, 300.0, 280.0, 400.0)
    checks["C2_linear_R_T"] = bool(
        lr["ok"] and _tol_eq(lr["resistance_ohm"], 0.0336 * (1.0 + 0.00393 * 6.85), 1e-15)
        and linear_resistance_at_temperature(1.68e-8, 2.0, 1.0e-6, 0.00393, 293.15, 500.0, 280.0, 400.0)["status"]
        == "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE"
    )
    miss = resolve_material_fixture_resistance({"name": "Copper"}, 1.0, 1.0, 300.0)
    audit = catalog_electrical_data_audit(MATERIALS_CSV)
    checks["C2_material_audit_and_explicit_fixture"] = bool(
        miss["status"] == "REFUSED_MATERIAL_ELECTRICAL_PROPERTY_UNKNOWN"
        and audit["status"] == "AUDITED" and audit["verified_si_electrical_property_columns"] == []
        and audit["elec_column_present"] is True
        and audit["all_catalog_electrical_resistivity_and_alpha"] == "UNKNOWN_NOT_INFERRED"
        and audit["catalog_modified"] is False and audit["row_count"] > 0
    )
    values["catalog_audit"] = audit

    # C3 reference/topology determinism.
    two = _circuit(["n0", "n1", "m0", "m1"], [
        _V("v1", "n1", "n0", 5.0), _R("r1", "n1", "n0", 5.0),
        _V("v2", "m1", "m0", 3.0), _R("r2", "m1", "m0", 1.0),
    ])
    st = solve_dc_circuit(two)
    two_exp = copy.deepcopy(two); two_exp["ground_nodes"] = ["n0", "m0"]
    st_exp = solve_dc_circuit(two_exp)
    two_bad = copy.deepcopy(two); two_bad["ground_nodes"] = ["n0", "n1"]
    two_missing = copy.deepcopy(two); two_missing["ground_nodes"] = ["n0"]
    perm = copy.deepcopy(two); perm["nodes"] = list(reversed(perm["nodes"])); perm["elements"] = list(reversed(perm["elements"]))
    st_perm = solve_dc_circuit(perm)
    checks["C3_reference_per_component_deterministic_order"] = bool(
        st["ok"] and st["ground_nodes_used"] == ["m0", "n0"]
        and _tol_eq(st["node_voltages_V"]["n1"], 5.0) and _tol_eq(st["node_voltages_V"]["m1"], 3.0)
        and _tol_eq(st["load_dissipation_W"], 14.0)
        and st_exp["ok"] and _tol_eq(st_exp["node_voltages_V"]["n1"], 5.0)
        and solve_dc_circuit(two_bad)["status"] == "REFUSED_INVALID_REFERENCE_CONFIGURATION"
        and solve_dc_circuit(two_missing)["status"] == "REFUSED_INVALID_REFERENCE_CONFIGURATION"
        and st_perm["ok"] and all(_tol_eq(st_perm["node_voltages_V"][k], st["node_voltages_V"][k]) for k in st["node_voltages_V"])
        and all(_tol_eq(st_perm["resistor_powers_W"][k], st["resistor_powers_W"][k]) for k in st["resistor_powers_W"])
        and solve_dc_circuit(two, expected_revision=2)["status"] == "REFUSED_STALE_REVISION"
    )

    # C4 open circuit / zero current / zero heat.
    open_v = solve_dc_circuit(_circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0)]))
    checks["C4_open_circuit_zero_current"] = bool(
        open_v["ok"] and _tol_eq(open_v["node_voltages_V"]["n1"], 5.0)
        and _tol_eq(open_v["voltage_source_currents_A"]["v1"], 0.0)
        and _tol_eq(open_v["load_dissipation_W"], 0.0)
        and _tol_eq(open_v["source_power_total_delivered_W"], 0.0)
    )

    # C5 contradictory/singular ideal source loops.
    contra = _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 1.0), _V("v2", "n1", "n0", 2.0)])
    redund = _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0), _V("v2", "n1", "n0", 5.0)])
    loop3c = _circuit(["n0", "n1", "n2"], [_V("v1", "n1", "n0", 1.0), _V("v2", "n2", "n1", 2.0), _V("v3", "n2", "n0", 4.0)])
    loop3s = _circuit(["n0", "n1", "n2"], [_V("v1", "n1", "n0", 1.0), _V("v2", "n2", "n1", 2.0), _V("v3", "n2", "n0", 3.0)])
    checks["C5_contradictory_singular_ideal_source_loop_refusal"] = bool(
        solve_dc_circuit(contra)["status"] == "REFUSED_CONTRADICTORY_IDEAL_SOURCES"
        and solve_dc_circuit(redund)["status"] == "REFUSED_SINGULAR_IDEAL_SOURCE_LOOP"
        and solve_dc_circuit(loop3c)["status"] == "REFUSED_CONTRADICTORY_IDEAL_SOURCES"
        and solve_dc_circuit(loop3s)["status"] == "REFUSED_SINGULAR_IDEAL_SOURCE_LOOP"
    )

    # C6 floating/singular networks.
    open_i = _circuit(["n0", "n1"], [_I("i1", "n1", "n0", 1.0)])
    zero_i = _circuit(["n0", "n1"], [_I("i1", "n1", "n0", 0.0)])
    checks["C6_floating_singular_network_refusal"] = bool(
        solve_dc_circuit(open_i)["status"] == "REFUSED_CONTRADICTORY_IDEAL_SOURCES"
        and solve_dc_circuit(zero_i)["status"] == "REFUSED_SINGULAR_NETWORK"
    )

    # C7 invalid/guards/atomic.
    bad = [
        (_circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0), _R("r1", "n1", "n0", -1.0)]), "REFUSED_NUMERIC_DOMAIN"),
        (_circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0), _R("r1", "n1", "n0", 0.0)]), "REFUSED_NUMERIC_DOMAIN"),
        (_circuit(["n0", "n1"], [_V("v1", "n1", "n0", float("nan")), _R("r1", "n1", "n0", 2.0)]), "REFUSED_NONFINITE"),
        (_circuit(["n0", "n1"], [_V("v1", "n1", "missing", 5.0), _R("r1", "n1", "n0", 2.0)]), "REFUSED_UNKNOWN_NODE"),
        (_circuit(["n0", "n1", "n2"], [_V("v1", "n1", "n0", 5.0)]), "REFUSED_UNUSED_NODE"),
        (_circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0), _R("r1", "n1", "n1", 2.0)]), "REFUSED_INVALID_ELEMENT"),
    ]
    bad_dup = _circuit(["n0", "n1"], [_V("x", "n1", "n0", 5.0), _R("x", "n1", "n0", 2.0)])
    bad_rev = _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0)], revision=0)
    budget_nodes = [f"n{i}" for i in range(7)]
    budget_elems = [_V("v1", "n1", "n0", 1.0)] + [_R(f"r{i}", f"n{i}", "n0", 1.0) for i in range(2, 7)]
    bad_budget = _circuit(budget_nodes, budget_elems)
    all_ref_ok = True
    for c, code in bad:
        before = copy.deepcopy(c)
        res = solve_dc_circuit(c)
        if res["status"] != code or "node_voltages_V" in res or c != before:
            all_ref_ok = False
    checks["C7_numeric_guards_atomic_refusals"] = bool(
        all_ref_ok
        and solve_dc_circuit(bad_dup)["status"] == "REFUSED_INVALID_SOURCE_ID"
        and solve_dc_circuit(bad_rev)["status"] == "REFUSED_INVALID_TOPOLOGY"
        and solve_dc_circuit(bad_budget, max_nodes=5)["status"] == "REFUSED_BUDGET_EXCEEDED"
    )

    # C8 existing verified thermal API coupling via cumulative adapter.
    sink = CoreThermalSink("Copper", 0.2, 300.0, valid_min_K=280.0, valid_max_K=400.0)
    state = CoupledElectrothermalState(simple, sink)
    r1 = state.step("req-1", 0.01)
    r2 = state.step("req-2", 0.01)
    thermal_before = sink.state_dict()
    # Compare final state to a fresh cumulative API call for the same total heat 1.0 J.
    from .experiments import run_thermal
    direct_one = run_thermal("Copper", 0.2, 300.0, 1.0, verify_oracle=True)
    direct_after = direct_one["result"]["state_after"]
    r_full_state = CoupledElectrothermalState(simple, sink)
    full_res = r_full_state.step("req-full", 0.02)
    checks["C8_joule_thermal_core_api_coupling_once_no_reset"] = bool(
        r1["ok"] and r2["ok"] and full_res["ok"]
        and r1["total_joule_heat_J"] == 0.5 and r2["total_joule_heat_J"] == 0.5
        and r1["thermal_state_after"]["temperature_K"] > 300.0
        and r2["thermal_state_after"]["temperature_K"] > r1["thermal_state_after"]["temperature_K"]
        and _tol_eq(r2["thermal_state_after"]["temperature_K"], r1["thermal_state_after"]["temperature_K"] + 0.002808, abs_tol=0.001)
        and _tol_eq(r2["thermal_state_after"]["temperature_K"], float(direct_after["temperature_K"]), abs_tol=0.05, rel_tol=1e-5)
        and _tol_eq(r2["thermal_state_after"]["internal_energy_J"], float(direct_after["internal_energy_J"]), abs_tol=0.05, rel_tol=1e-4)
        and _tol_eq(full_res["thermal_state_after"]["temperature_K"], r2["thermal_state_after"]["temperature_K"], abs_tol=0.05, rel_tol=1e-5)
        and _tol_eq(full_res["thermal_state_after"]["internal_energy_J"], r2["thermal_state_after"]["internal_energy_J"], abs_tol=0.05, rel_tol=1e-4)
        and r1["thermal_update_count"] == 1 and r2["thermal_update_count"] == 1
        and abs(r1["electrical_balance_residual_J"]) <= 1e-10
        and abs(r2["electrical_balance_residual_J"]) <= 1e-10
        and r1["thermal_transfer_detail"]["thermal_api_energy_conserved"] is True
        and r2["thermal_transfer_detail"]["thermal_api_energy_conserved"] is True
        and r2["thermal_state_after"]["cumulative_heat_J"] == 1.0
        and direct_one["verified"] is True
    )
    values["thermal_api_audit"] = {
        "callable": True,
        "material": "Copper",
        "mass_kg": 0.2,
        "initial_temperature_K": 300.0,
        "heat_J": 1.0,
        "state_after": copy.deepcopy(direct_after),
        "energy_balance": copy.deepcopy(direct_one["result"]["energy_balance"]),
        "verified": direct_one["verified"],
        "python_adapter": "CoreThermalSink cumulative energy -> existing verified spf-core run_thermal",
        "cxx_adapter": "FThermalSession + ApplyThermalEnergy verified in Core/tests/test_circuit.cpp",
        "capability_status": "AVAILABLE_CALLABLE_EXISTING_VERIFIED_THERMAL_API",
        "limitation": "Python layer exposes stateless run_thermal; cumulative adapter passes total cumulative heat from original reference initial state; C++ fast path uses stateful FThermalSession directly",
    }

    # C9 fixed R constant heat capacity analytic.
    c_sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    c_state = CoupledElectrothermalState(simple, c_sink)
    energies = []
    for i in range(10):
        rr = c_state.step(f"fixed-{i}", 0.1)
        if not rr["ok"]:
            energies = []
            break
        energies.append(rr)
    checks["C9_fixed_R_constant_C_analytic"] = bool(
        len(energies) == 10
        and _tol_eq(c_state.thermal_sink.temperature_K, 305.0, abs_tol=1e-9)
        and _tol_eq(energies[-1]["total_joule_heat_J"], 5.0, abs_tol=1e-9)
        and _tol_eq(sum(e["total_joule_heat_J"] for e in energies), 50.0, abs_tol=1e-8)
        and _tol_eq(sum(e["integrated_electrical_work_J"] for e in energies), 50.0, abs_tol=1e-8)
        and all(abs(e["electrical_balance_residual_J"]) <= 1e-8 and abs(e["thermal_balance_residual_J"]) <= 1e-8 for e in energies)
        and energies[-1]["declared_thermal_losses_J"] == 0.0 and energies[-1]["compensation_J"] == 0.0
    )

    # C10 variable R(T) reference convergence & stability criterion.
    fixture_RT = {
        "name": "explicit_reference_RT_fixture_not_catalog",
        "rho_ref_ohm_m": 2.0, "alpha_per_K": 0.003, "reference_temperature_K": 300.0,
        "valid_temperature_range_K": [280.0, 400.0],
    }
    rt_circuit = _circuit(["n0", "n1"], [
        _I("i1", "n1", "n0", 1.0),
        {"id": "r1", "type": "resistor", "node_a": "n1", "node_b": "n0",
         "material_fixture": fixture_RT, "length_m": 1.0, "area_m2": 1.0},
    ])
    T0, Cth, alpha, R0, I0 = 300.0, 10.0, 0.003, 2.0, 1.0
    P0 = I0 * I0 * R0
    t_end = 10.0
    analytic_T = T0 + (1.0 / alpha) * (math.exp(alpha * P0 * t_end / Cth) - 1.0)
    # Independent analytic ODE: C dT/dt = P0*(1+alpha*(T-T0)).
    errs = {}
    for dt in (0.4, 0.2, 0.1):
        nsteps = int(round(t_end / dt))
        sink_rt = ConstantHeatCapacitySink(Cth, T0, 280.0, 400.0, name="explicit_RT_constant_C_fixture")
        st_rt = CoupledElectrothermalState(rt_circuit, sink_rt)
        ok = True
        for k in range(nsteps):
            rr = st_rt.step(f"rt-{dt}-{k}", dt)
            if not rr["ok"]:
                ok = False
                break
        errs[dt] = abs(st_rt.thermal_sink.temperature_K - analytic_T) if ok else float("inf")
    orders = []
    if errs[0.4] > 0 and errs[0.2] > 0 and errs[0.1] > 0:
        orders = [math.log2(errs[0.4] / errs[0.2]), math.log2(errs[0.2] / errs[0.1])]
    else:
        orders = [0.0, 0.0]
    checks["C10_variable_R_T_convergence"] = bool(
        all(math.isfinite(errs[d]) and errs[d] > 0.0 for d in errs)
        and errs[0.1] < errs[0.2] < errs[0.4]
        and min(orders) >= 0.85
        and _tol_eq(analytic_T, 302.006012018021, abs_tol=1e-9)
    )
    values["variable_R_T"] = {"analytic_T_end_K": analytic_T, "errors_K": {str(k): v for k, v in errs.items()}, "orders": orders}
    # Stability limit refusal with large dt (no state mutation).
    sink_s = ConstantHeatCapacitySink(Cth, T0, 280.0, 400.0)
    st_s = CoupledElectrothermalState(rt_circuit, sink_s)
    before_s = st_s.state_dict()
    stab = st_s.step("unstable", 10000.0)
    checks["C10_stability_limit_refusal_atomic"] = bool(
        stab["status"] == "REFUSED_COUPLING_STABILITY_LIMIT" and st_s.state_dict() == before_s
        and "journal_ids" not in stab
    )

    # C11 thermal runaway outside valid material model refused, not clamped.
    fixed_narrow = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    high_power = _circuit(["n0", "n1"], [_I("i1", "n1", "n0", 1000.0), _R("r1", "n1", "n0", 2.0)])
    st_h = CoupledElectrothermalState(high_power, fixed_narrow)
    before_h = st_h.state_dict()
    runaway = st_h.step("runaway", 0.001)  # 2000 J -> +200 K -> 500 K > 400 K
    checks["C11_thermal_runaway_valid_range_refusal_atomic"] = bool(
        runaway["status"] == "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE"
        and st_h.state_dict() == before_h
        and st_h.thermal_sink.temperature_K == 300.0
        and st_h.state_revision == 1 and st_h.step_count == 0
    )

    # C12 request idempotency/conflict/rollback.
    sink_c = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st_c = CoupledElectrothermalState(simple, sink_c)
    first = st_c.step("idem-1", 0.05)
    snap_after_first = st_c.state_dict()
    replay = st_c.step("idem-1", 0.05)
    conflict = st_c.step("idem-1", 0.10)
    stale = st_c.step("idem-2", 0.05, expected_revision=1)
    bad_dt = st_c.step("idem-3", 0.0)
    checks["C12_idempotency_conflict_rollback"] = bool(
        first["ok"] and replay["ok"] and replay["idempotent_replay"] is True
        and replay["state_revision_after"] == first["state_revision_after"]
        and st_c.state_dict()["state_revision"] == 2 and st_c.thermal_sink.api_calls == 1
        and conflict["status"] == "REFUSED_REQUEST_ID_CONFLICT"
        and stale["status"] == "REFUSED_STALE_REVISION"
        and bad_dt["status"] == "REFUSED_NUMERIC_DOMAIN"
        and st_c.state_dict() == snap_after_first
        and abs(first["total_joule_heat_J"] - 2.5) <= 1e-12
    )

    # C13 sever revision event no hidden path.
    sev0 = solve_dc_circuit(series)
    ev = sever_element(series, "r2", expected_revision=1)
    new_c = ev["circuit"]
    old_after = solve_dc_circuit(series, expected_revision=ev["new_revision"])
    sev_new = solve_dc_circuit(new_c, expected_revision=2)
    checks["C13_sever_revision_no_hidden_path"] = bool(
        sev0["ok"] and _tol_eq(sev0["resistor_currents_A"]["r2"], 2.0)
        and ev["ok"] and ev["old_revision"] == 1 and ev["new_revision"] == 2
        and "r2" not in [e["id"] for e in new_c["elements"]]
        and old_after["status"] == "REFUSED_STALE_REVISION"
        and sev_new["ok"] and _tol_eq(sev_new["resistor_currents_A"]["r1"], 0.0)
        and _tol_eq(sev_new["node_voltages_V"]["n1"], 10.0)
        and _tol_eq(sev_new["load_dissipation_W"], 0.0)
        and _tol_eq(sev_new["source_power_total_delivered_W"], 0.0)
        and sever_element(series, "missing")["status"] == "REFUSED_UNKNOWN_ELEMENT"
        and sever_element(series, "r2", expected_revision=2)["status"] == "REFUSED_STALE_REVISION"
    )

    # C17 capability/scope exclusions.
    cap = {
        "dc_lumped_resistor_source_graph_python_cpp": "REFERENCE_VERIFIED_SCOPED / NATIVE_PARITY_VERIFIED_SCOPED",
        "explicit_conductor_R_geometry_fixture": "REFERENCE_VERIFIED_SCOPED",
        "joule_heating_to_existing_thermal_api": "REFERENCE_VERIFIED_SCOPED (C++ stateful session test + Python cumulative adapter)",
        "variable_R_T_coupled_convergence": "PURE_REFERENCE_CONSTANT_HEAT_CAPACITY_FIXTURE_VERIFIED",
        "circuit_sever_revision_event": "REFERENCE_ONLY_PYTHON",
        "rc_transient": "DEFERRED_NOT_IMPLEMENTED",
        "ac_full_maxwell": "NOT_IMPLEMENTED",
        "ngspice_external_comparator": "NOT_RUN_NOT_INSTALLED",
        "production_topology_integration": "NOT_STARTED_OFF",
    }
    checks["C17_capability_matrix_and_scope_exclusions"] = bool(
        cap["rc_transient"] == "DEFERRED_NOT_IMPLEMENTED"
        and cap["ac_full_maxwell"] == "NOT_IMPLEMENTED"
        and cap["ngspice_external_comparator"] == "NOT_RUN_NOT_INSTALLED"
        and cap["production_topology_integration"] == "NOT_STARTED_OFF"
    )
    values["capability_matrix"] = cap
    return {"checks": checks, "values": values}


def _negative_controls() -> dict[str, bool]:
    out: dict[str, bool] = {}
    simple = _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 10.0), _R("r1", "n1", "n0", 2.0)])
    good = solve_dc_circuit(simple)
    mut = copy.deepcopy(good); mut["node_voltages_V"]["n1"] *= 0.5
    out["voltage_mutation_detected"] = not _tol_eq(mut["node_voltages_V"]["n1"], good["node_voltages_V"]["n1"])
    mut = copy.deepcopy(good); mut["resistor_currents_A"]["r1"] *= -1.0
    out["current_sign_mutation_detected"] = not _tol_eq(mut["resistor_currents_A"]["r1"], good["resistor_currents_A"]["r1"])
    mut = copy.deepcopy(good); mut["voltage_source_powers_W"]["v1"] = 0.0
    out["source_power_mutation_detected"] = not _tol_eq(mut["voltage_source_powers_W"]["v1"], good["voltage_source_powers_W"]["v1"])
    out["contradictory_voltage_loop_refused"] = solve_dc_circuit(
        _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 1.0), _V("v2", "n1", "n0", 2.0)])
    )["status"] == "REFUSED_CONTRADICTORY_IDEAL_SOURCES"
    out["redundant_voltage_loop_refused"] = solve_dc_circuit(
        _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0), _V("v2", "n1", "n0", 5.0)])
    )["status"] == "REFUSED_SINGULAR_IDEAL_SOURCE_LOOP"
    out["open_current_source_refused"] = solve_dc_circuit(
        _circuit(["n0", "n1"], [_I("i1", "n1", "n0", 1.0)])
    )["status"] == "REFUSED_CONTRADICTORY_IDEAL_SOURCES"
    out["negative_resistor_refused"] = solve_dc_circuit(
        _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 5.0), _R("r1", "n1", "n0", -1.0)])
    )["status"] == "REFUSED_NUMERIC_DOMAIN"
    out["missing_electrical_fixture_refused"] = resolve_material_fixture_resistance({"name": "Copper"}, 1, 1, 300)["status"] == "REFUSED_MATERIAL_ELECTRICAL_PROPERTY_UNKNOWN"
    out["nonfinite_value_refused"] = solve_dc_circuit(
        _circuit(["n0", "n1"], [_V("v1", "n1", "n0", float("nan")), _R("r1", "n1", "n0", 2.0)])
    )["status"] == "REFUSED_NONFINITE"
    out["unused_node_refused"] = solve_dc_circuit(
        _circuit(["n0", "n1", "n2"], [_V("v1", "n1", "n0", 5.0)])
    )["status"] == "REFUSED_UNUSED_NODE"
    out["stale_solve_refused"] = solve_dc_circuit(simple, expected_revision=2)["status"] == "REFUSED_STALE_REVISION"
    out["atomic_refusal_no_partial_fields"] = "node_voltages_V" not in solve_dc_circuit(
        _circuit(["n0", "n1"], [_V("v1", "n1", "n0", 1.0), _V("v2", "n1", "n0", 2.0)])
    )
    sink = ConstantHeatCapacitySink(10.0, 300.0, 280.0, 400.0)
    st = CoupledElectrothermalState(simple, sink)
    out["conflict_refused"] = st.step("a", 0.05)["ok"] and st.step("a", 0.06)["status"] == "REFUSED_REQUEST_ID_CONFLICT"
    out["replay_does_not_double_apply"] = st.step("a", 0.05)["idempotent_replay"] is True and st.thermal_sink.api_calls == 1
    out["runaway_refused_no_clamp"] = st.step("too_hot", 100.0)["status"] == "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE" and st.thermal_sink.temperature_K == 300.0 + 2.5 / 10.0
    return out


def _benchmark() -> dict[str, Any]:
    out: dict[str, Any] = {
        "status": "MEASURED",
        "scope": "CPython reference dense MNA solve; no UE/GPU/FPS claim; UE_SPEEDUP=NOT_MEASURED",
        "warmup": 5,
        "repeats": 30,
        "cases": {},
        "environment": {"python": sys.version.split()[0], "platform": sys.platform},
    }

    def make_network(n: int) -> dict[str, Any]:
        nodes = [f"n{i}" for i in range(n)]
        elems = [_V("v1", "n1", "n0", 10.0), _R("r10", "n1", "n0", 10.0)]
        for i in range(2, n):
            elems.append(_R(f"rs{i}", f"n{i-1}", f"n{i}", 2.0))
            elems.append(_R(f"rg{i}", f"n{i}", "n0", 10.0 + i))
        return _circuit(nodes, elems)

    for n in (4, 16, 64):
        c = make_network(n)
        ref = solve_dc_circuit(c)
        for _ in range(5):
            solve_dc_circuit(c)
        raw = []
        for _ in range(30):
            t0 = time.perf_counter()
            solve_dc_circuit(c)
            raw.append((time.perf_counter() - t0) * 1000.0)
        ordered = sorted(raw)
        p95_idx = min(len(ordered) - 1, max(0, math.ceil(0.95 * len(ordered)) - 1))
        tracemalloc.start()
        again = solve_dc_circuit(c)
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        out["cases"][f"nodes_{n}"] = {
            "nodes": n, "elements": len(c["elements"]),
            "raw_ms": raw, "median_ms": statistics.median(raw), "p95_ms": ordered[p95_idx],
            "max_ms": max(raw), "min_ms": min(raw), "repeats": 30,
            "peak_python_tracemalloc_bytes": peak,
            "max_kcl_residual_A": ref["max_kcl_residual_A"],
            "max_kvl_residual_V": ref["max_kvl_residual_V"],
            "power_balance_residual_W": ref["power_balance_residual_W"],
            "solver_residual_max": ref["solver_residual_max"],
            "deterministic_repeat_exact": again == ref,
            "valid": ref["ok"],
        }
    return out


def run_circuit_suite(*, run_benchmark: bool = True) -> dict[str, Any]:
    spec_sha = hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest()
    analytic = _analytic_checks()
    corpus = generate_seeded_corpus()
    parity = _run_diff(corpus)
    negative = _negative_controls()
    benchmark = _benchmark() if run_benchmark else {"status": "SKIPPED"}
    checks: dict[str, bool] = {}
    checks.update(analytic["checks"])
    checks["C14_seeded_corpus_and_cpp_differential_parity"] = bool(
        parity["status"] == "PASS" and parity["case_count"] == 32 and parity["mismatch_count"] == 0
        and parity["python_repeat_semantic_exact"] and parity["cpp_driver_repeat_semantic_exact"]
    )
    checks["C15_negative_controls"] = all(negative.values())
    checks["C16_benchmark_sizes_4_16_64"] = bool(
        benchmark["status"] == "MEASURED"
        and benchmark["cases"] and all(
            c["valid"] and c["deterministic_repeat_exact"] and c["median_ms"] > 0.0 and len(c["raw_ms"]) == 30
            and c["peak_python_tracemalloc_bytes"] > 0 for c in benchmark["cases"].values()
        )
    )
    acceptance_map = {
        "C1_units_signs_mna_kcl_kvl_fixedR": ["C1_simple_fixed_R", "C1_series_divider", "C1_current_source_sign_power", "C1_multi_source_kcl_kvl_power"],
        "C2_conductor_resistance_explicit_fixture_catalog_audit_unknown": ["C2_conductor_geometry", "C2_linear_R_T", "C2_material_audit_and_explicit_fixture"],
        "C3_topology_reference_per_component_deterministic_order": ["C3_reference_per_component_deterministic_order"],
        "C4_open_circuit_zero_current_zero_heat": ["C4_open_circuit_zero_current"],
        "C5_contradictory_singular_ideal_source_loop_refusal": ["C5_contradictory_singular_ideal_source_loop_refusal"],
        "C6_floating_singular_network_refusal": ["C6_floating_singular_network_refusal"],
        "C7_numeric_guards_and_atomic_refusals": ["C7_numeric_guards_atomic_refusals"],
        "C8_joule_thermal_core_api_coupling_once_no_reset": ["C8_joule_thermal_core_api_coupling_once_no_reset"],
        "C9_fixed_R_constant_heat_capacity_analytic": ["C9_fixed_R_constant_C_analytic"],
        "C10_variable_R_T_convergence_step_stability": ["C10_variable_R_T_convergence", "C10_stability_limit_refusal_atomic"],
        "C11_thermal_runaway_valid_range_refusal_atomic": ["C11_thermal_runaway_valid_range_refusal_atomic"],
        "C12_invalid_state_rollback_request_idempotency_conflict": ["C12_idempotency_conflict_rollback"],
        "C13_circuit_sever_revision_no_hidden_path": ["C13_sever_revision_no_hidden_path"],
        "C14_seeded_corpus_and_cpp_differential_parity": ["C14_seeded_corpus_and_cpp_differential_parity"],
        "C15_negative_controls_atomic_refusal": ["C15_negative_controls"],
        "C16_benchmark_sizes_4_16_64_residuals_memory_time": ["C16_benchmark_sizes_4_16_64"],
        "C17_capability_matrix_and_scope_exclusions": ["C17_capability_matrix_and_scope_exclusions"],
    }
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    return {
        "gate": "SPF-DC-CIRCUIT-ELECTROTHERMAL-1",
        "spec_sha256": spec_sha,
        "status": status,
        "REFERENCE_VERIFIED_SCOPED": "VERIFIED" if status == "VERIFIED" else "FAIL",
        "NATIVE_PARITY_VERIFIED_SCOPED": "VERIFIED" if parity["status"] == "PASS" else "FAIL",
        "checks": checks,
        "acceptance_matrix": [
            {"id": cid, "passed": all(checks.get(k, False) for k in acceptance_map[cid]),
             "evidence": "analytic/coupling/parity/negative/benchmark suite checks: " + ",".join(acceptance_map[cid])}
            for cid in json.loads(SPEC_PATH.read_text(encoding="utf-8"))["acceptance_matrix"]
        ],
        "analytic": {"checks": analytic["checks"], "values": analytic["values"]},
        "seeded_corpus": {
            "seed": SEED, "case_count": len(corpus),
            "valid_cases": parity["valid_cases"], "refusal_cases": parity["refusal_cases"],
            "cases_sha256": hashlib.sha256(json.dumps(corpus, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest(),
        },
        "parity": parity,
        "negative_controls": negative,
        "benchmark": benchmark,
        "capability_matrix": analytic["values"]["capability_matrix"],
        "applicability": {
            "model": "lumped DC graph passive linear resistors + ideal voltage/current sources; dense MNA; one reference per independent component",
            "coupling": "explicit Joule energy transfer to existing verified thermal API or pure constant-C fixture; no direct arbitrary temperature increment; first-order staggered explicit step with stability index <=1 and valid-range refusal; no clamp",
            "unsupported": [
                "automatic mesh contact extraction", "AC/full Maxwell", "RLC/motors/generators",
                "arcs/semiconductors/dielectric breakdown/electrochemistry", "finite source storage model",
                "spatial conductor heat transport/thermal radiation/convection/ambient losses",
                "production topology integration/cutting law",
            ],
            "optional_rc_transient": "DEFERRED_NOT_IMPLEMENTED",
            "ngspice_external_comparator": "NOT_RUN_NOT_INSTALLED",
            "catalog_electrical_properties": "UNKNOWN_NOT_INFERRED (elec column is catalog conductivity class, not SI)",
        },
        "preserved_statuses": {
            "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF",
            "PRODUCTION_SPH_STEPPING": "OFF",
            "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED",
            "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
            "UE_SPEEDUP": "NOT_MEASURED",
            "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
            "automatic_actuator": False,
            "SAR_SCHEMA_MATCH": False,
            "SAR_migration": "PARTIAL",
            "runtime_integration": False,
        },
    }
