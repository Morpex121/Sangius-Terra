#!/usr/bin/env python3
"""Build SPF-THERMAL-BRIDGE-1 parity corpus/evidence across CLI, MCP, Python API and oracle.

Outputs:
- Data/Reference/thermal_bridge_parity_cases.json
- Data/Reference/thermal_bridge_parity_cases.tsv (consumed by UE native automation)
- Data/Reference/thermal_bridge_stale_revision_snapshot.json (stale revision fixture)
- Evidence/thermal-bridge-parity.json (actual outputs/residuals/timings for CLI/MCP/Python/oracle)
"""
from __future__ import annotations

import copy
import json
import math
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
sys.path.insert(0, str(ROOT / "Tests"))

from _mcp_client import RawMcpClient  # noqa: E402
from spf.catalog import get_catalog  # noqa: E402
from spf.experiments import (  # noqa: E402
    _fnv1a64,
    core_binary,
    restore_thermal_snapshot,
    snapshot_canonical,
    thermal_snapshot,
    verify_snapshot_checksum,
)
from spf.knowledge import SpfError  # noqa: E402
from spf.oracle import continue_thermal_from_snapshot_state, simulate_thermal  # noqa: E402
from spf.paths import MATERIALS_CSV  # noqa: E402

FLOAT_TOL = {
    "temperature_K": "max(0.05 K, 1e-5 * max(|T|, 1))",
    "solid_fraction": "1e-3 absolute",
    "internal_energy_J": "1e-4 relative",
    "ledger_energy_J": "1e-4 relative to transaction energy scale max(1, |requested|, |internal_energy_before/after|)",
    "error_codes": "exact structured code parity after canonical normalization; MCP NaN/Inf use string sentinel wire tokens",
}


def close_rel(a: float, b: float, rel: float = 1.0e-4) -> bool:
    return abs(float(a) - float(b)) <= rel * max(1.0, abs(float(a)), abs(float(b)))


def state_checks(core_state: dict[str, Any], oracle_state: dict[str, Any]) -> dict[str, bool]:
    if not core_state or not oracle_state:
        return {"state_present": False}
    t_tol = max(0.05, 1.0e-5 * max(abs(float(oracle_state["temperature_K"])), 1.0))
    return {
        "phase_matches": core_state.get("phase") == oracle_state.get("phase"),
        "temperature_within_tolerance": abs(float(core_state["temperature_K"]) - float(oracle_state["temperature_K"])) <= t_tol,
        "solid_fraction_within_tolerance": abs(float(core_state["solid_fraction"]) - float(oracle_state["solid_fraction"])) <= 1.0e-3,
        "internal_energy_relative_within_tolerance": close_rel(
            core_state["internal_energy_J"], oracle_state["internal_energy_J"], 1.0e-4
        ),
        "facts_are_finite": all(
            math.isfinite(float(core_state[k])) for k in ("temperature_K", "solid_fraction", "internal_energy_J")
        ),
    }


def ledger_checks(core_ledger: dict[str, Any], oracle_ledger: dict[str, Any]) -> dict[str, bool]:
    if not core_ledger or not oracle_ledger:
        return {"ledger_present": False}
    checks = {
        "ledger_status_matches": core_ledger.get("ledger_status") == oracle_ledger.get("ledger_status"),
        "rejection_reason_matches": core_ledger.get("rejection_reason") == oracle_ledger.get("rejection_reason"),
        "energy_conserved_matches": core_ledger.get("energy_conserved") == oracle_ledger.get("energy_conserved"),
        "requested_energy_conserved_matches": core_ledger.get("requested_energy_conserved") == oracle_ledger.get("requested_energy_conserved"),
        "clamped_matches": core_ledger.get("clamped") == oracle_ledger.get("clamped"),
    }
    energy_scale = max(
        1.0,
        abs(float(oracle_ledger.get("requested_heat_J", 0.0))),
        abs(float(oracle_ledger.get("signed_energy_input_J", 0.0))),
        abs(float(oracle_ledger.get("internal_energy_before_J", 0.0))),
        abs(float(oracle_ledger.get("internal_energy_after_J", 0.0))),
        abs(float(core_ledger.get("internal_energy_after_J", 0.0))),
    )
    tol = 1.0e-4 * energy_scale
    for key in (
        "requested_heat_J", "signed_energy_input_J", "applied_heat_J", "unapplied_energy_J",
        "rejected_energy_J", "residual_J", "applied_residual_J", "requested_residual_J", "clamped_heat_J",
    ):
        if key in oracle_ledger and key in core_ledger:
            checks[f"{key}_within_tolerance"] = abs(float(core_ledger[key]) - float(oracle_ledger[key])) <= tol
        elif key in oracle_ledger and key not in {"signed_energy_input_J", "requested_residual_J", "clamped_heat_J"}:
            checks[f"{key}_present"] = False
    return checks


def fmt_float(v: Any) -> str:
    if isinstance(v, str):
        return v
    x = float(v)
    if math.isnan(x):
        return "NaN"
    if math.isinf(x):
        return "Inf" if x > 0 else "-Inf"
    return repr(x)


def parse_error_output(obj: dict[str, Any]) -> tuple[str, str, str]:
    if obj.get("status") == "ERROR":
        err = obj.get("error") or {}
        return "ERROR", str(err.get("code") or ""), str(err.get("message") or "")
    return "OK", "", ""


def run_cli(args: list[str], timeout: float = 30.0) -> tuple[int, dict[str, Any] | None, str]:
    proc = subprocess.run(
        [str(core_binary()), *args],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=timeout,
        check=False,
    )
    stdout = proc.stdout.strip()
    try:
        parsed = json.loads(stdout) if stdout else None
    except json.JSONDecodeError:
        parsed = None
    return proc.returncode, parsed, proc.stderr[-1000:]


def cli_snapshot(scenario: dict[str, Any]) -> tuple[dict[str, Any], float]:
    args = [
        "snapshot", "--material", scenario.get("material_id", ""),
        "--mass", fmt_float(scenario["mass_kg"]),
        "--t0", fmt_float(scenario["t0_K"]),
        "--heat", fmt_float(scenario["heat1_J"]),
        "--csv", str(MATERIALS_CSV),
    ]
    t0 = time.perf_counter()
    rc, parsed, _ = run_cli(args)
    ms = (time.perf_counter() - t0) * 1000.0
    assert parsed is not None, (scenario["id"], rc, args)
    return parsed, ms


def cli_restore(snapshot: dict[str, Any], delta: float, replay: bool = True) -> tuple[dict[str, Any], float]:
    with tempfile.TemporaryDirectory(prefix="spf-parity-") as td:
        p = Path(td) / "snapshot.json"
        p.write_text(json.dumps(snapshot), encoding="utf-8")
        args = ["snapshot-restore", "--snapshot", str(p), "--csv", str(MATERIALS_CSV)]
        if replay:
            args.append("--replay")
        args += ["--heat", fmt_float(delta)]
        t0 = time.perf_counter()
        rc, parsed, _ = run_cli(args)
        ms = (time.perf_counter() - t0) * 1000.0
    assert parsed is not None, (rc, args)
    return parsed, ms


def mcp_payload(call_result: dict[str, Any]) -> dict[str, Any]:
    sc = call_result.get("structuredContent")
    if isinstance(sc, dict):
        return sc
    for item in call_result.get("content") or []:
        if item.get("type") == "text":
            try:
                return json.loads(item.get("text", "{}"))
            except Exception:
                pass
    return {}


def catalog_values() -> tuple[dict[str, Any], dict[str, Any]]:
    cat = get_catalog()
    return cat.get("Water"), cat.get("Copper")


def build_scenarios() -> list[dict[str, Any]]:
    water, copper = catalog_values()
    w = water["numeric"]
    c = copper["numeric"]
    w_cps, w_cpl, w_cpg = float(w["specific_heat_solid"]), float(w["specific_heat_liquid"]), float(w["specific_heat_gas"])
    w_lf, w_lv = float(w["latent_fusion"]), float(w["latent_vaporization"])
    c_cps = float(c["specific_heat_solid"])
    c_lf = float(c["latent_fusion"])
    w_melt, w_boil, c_melt = float(w["t_melt"]), float(w["t_boil"]), float(c["t_melt"])

    scenarios: list[dict[str, Any]] = []

    def add(id: str, kind: str = "single", **kw: Any) -> None:
        base = {
            "id": id, "kind": kind, "material_id": "Water", "mass_kg": 1.0,
            "t0_K": 300.0, "heat1_J": 0.0, "heat2_J": None, "delta_energy_J": None,
            "expected_error_code": None,
        }
        base.update(kw)
        scenarios.append(base)

    # Valid physical scenarios use actual catalog cp/latent values and non-unit masses.
    add("copper_heating_single_phase", material_id="Copper", mass_kg=2.5, t0_K=300.0,
        heat1_J=2.5 * c_cps * 50.0)
    add("water_heating_liquid", material_id="Water", mass_kg=3.25, t0_K=300.0,
        heat1_J=3.25 * w_cpl * 25.0)
    add("water_fusion_plateau_partial", material_id="Water", mass_kg=1.7, t0_K=270.0,
        heat1_J=1.7 * (w_cps * (w_melt - 270.0) + 0.4 * w_lf))
    add("copper_fusion_plateau_partial", material_id="Copper", mass_kg=0.8, t0_K=1350.0,
        heat1_J=0.8 * (c_cps * (c_melt - 1350.0) + 0.35 * c_lf))
    add("water_full_fusion_liquid", material_id="Water", mass_kg=1.2, t0_K=272.0,
        heat1_J=1.2 * (w_cps * (w_melt - 272.0) + w_lf + w_cpl * 10.0))
    add("water_boiling_plateau", material_id="Water", mass_kg=0.9, t0_K=w_boil,
        heat1_J=0.9 * 0.5 * w_lv)
    add("water_vaporization_complete", material_id="Water", mass_kg=0.5, t0_K=w_boil,
        heat1_J=0.5 * (w_lv + w_cpg * 10.0))
    add("copper_cooling_single_phase", material_id="Copper", mass_kg=4.0, t0_K=400.0,
        heat1_J=-4.0 * c_cps * 90.0)
    add("copper_missing_boil_data", material_id="Copper", mass_kg=1.0, t0_K=c_melt,
        heat1_J=0.5 * c_lf)
    add("water_cooling_clamp_excess", material_id="Water", mass_kg=1.0, t0_K=300.0,
        heat1_J=-1.0e12)
    add("water_roundtrip", kind="roundtrip", material_id="Water", mass_kg=1.0, t0_K=300.0,
        heat1_J=1.0 * w_cpl * 10.0, heat2_J=-1.0 * w_cpl * 10.0)
    add("snapshot_water_partial_restore_apply", kind="snapshot_restore", material_id="Water",
        mass_kg=1.0, t0_K=270.0, heat1_J=10000.0, delta_energy_J=10000.0)

    # Invalid/error scenarios.
    for sid, kw, code in [
        ("invalid_mass_zero", {"material_id": "Water", "mass_kg": 0.0, "t0_K": 300.0, "heat1_J": 0.0}, "INVALID_INPUT"),
        ("invalid_mass_negative", {"material_id": "Water", "mass_kg": -1.0, "t0_K": 300.0, "heat1_J": 0.0}, "INVALID_INPUT"),
        ("invalid_mass_nan", {"material_id": "Water", "mass_kg": "NaN", "t0_K": 300.0, "heat1_J": 0.0}, "INVALID_INPUT"),
        ("invalid_mass_inf", {"material_id": "Water", "mass_kg": "Inf", "t0_K": 300.0, "heat1_J": 0.0}, "INVALID_INPUT"),
        ("invalid_mass_too_large", {"material_id": "Water", "mass_kg": 1.0e13, "t0_K": 300.0, "heat1_J": 0.0}, "INVALID_INPUT"),
        ("invalid_t_negative", {"material_id": "Water", "mass_kg": 1.0, "t0_K": -1.0, "heat1_J": 0.0}, "INVALID_INPUT"),
        ("invalid_t_nan", {"material_id": "Water", "mass_kg": 1.0, "t0_K": "NaN", "heat1_J": 0.0}, "INVALID_INPUT"),
        ("invalid_heat_nan", {"material_id": "Water", "mass_kg": 1.0, "t0_K": 300.0, "heat1_J": "NaN"}, "INVALID_INPUT"),
        ("invalid_heat_inf", {"material_id": "Water", "mass_kg": 1.0, "t0_K": 300.0, "heat1_J": "Inf"}, "INVALID_INPUT"),
        ("invalid_heat_overflow", {"material_id": "Water", "mass_kg": 1.0, "t0_K": 300.0, "heat1_J": 1.0e39}, "NUMERIC_OVERFLOW"),
        ("unknown_material", {"material_id": "NoSuchMaterial", "mass_kg": 1.0, "t0_K": 300.0, "heat1_J": 0.0}, "MATERIAL_NOT_FOUND"),
    ]:
        add(sid, kind="invalid", expected_error_code=code, **kw)
    return scenarios


def numeric_value(v: Any) -> float:
    if isinstance(v, str):
        if v == "NaN":
            return float("nan")
        if v == "Inf":
            return float("inf")
        if v == "-Inf":
            return float("-inf")
    return float(v)


def json_safe(v: Any) -> Any:
    if isinstance(v, float):
        if math.isnan(v):
            return "NaN"
        if math.isinf(v):
            return "Inf" if v > 0 else "-Inf"
    if isinstance(v, dict):
        return {k: json_safe(x) for k, x in v.items()}
    if isinstance(v, list):
        return [json_safe(x) for x in v]
    return v


def summarize_state(s: dict[str, Any]) -> dict[str, Any]:
    return {
        "temperature_K": s.get("temperature_K"),
        "phase": s.get("phase"),
        "solid_fraction": s.get("solid_fraction"),
        "internal_energy_J": s.get("internal_energy_J"),
        "enthalpy_J_per_kg": s.get("enthalpy_J_per_kg"),
    }


def summarize_ledger(l: dict[str, Any]) -> dict[str, Any]:
    keys = [
        "signed_energy_input_J", "requested_heat_J", "applied_heat_J", "unapplied_energy_J",
        "rejected_energy_J", "rejection_reason", "residual_J", "applied_residual_J",
        "requested_residual_J", "clamped_heat_J", "energy_conserved",
        "requested_energy_conserved", "clamped", "ledger_status",
    ]
    return {k: l.get(k) for k in keys if k in l}


def main() -> int:
    scenarios = build_scenarios()
    cat = get_catalog()
    ref_dir = ROOT / "Data" / "Reference"
    ref_dir.mkdir(parents=True, exist_ok=True)
    tsv_columns = [
        "id", "kind", "material_id", "mass_kg", "t0_K", "heat1_J", "heat2_J", "delta_energy_J",
        "expected_status", "expected_error_code", "expected_phase", "expected_temperature_K",
        "expected_solid_fraction", "expected_internal_energy_J", "expected_applied_heat_J",
        "expected_unapplied_energy_J", "expected_residual_J", "expected_ledger_status",
        "expected_rejection_reason", "expected_checksum", "base_phase", "base_temperature_K",
        "base_solid_fraction", "base_internal_energy_J",
    ]
    tsv_rows: list[list[str]] = []
    results: list[dict[str, Any]] = []
    mcp = RawMcpClient()
    mcp.start()
    init = mcp.request("initialize", {"protocolVersion": mcp.protocol_version, "capabilities": {}, "clientInfo": {"name": "spf-parity", "version": "0.1.0"}})
    mcp.notify("notifications/initialized")
    stale_snapshot_file = ref_dir / "thermal_bridge_stale_revision_snapshot.json"

    try:
        for sc in scenarios:
            sid = sc["id"]
            kind = sc["kind"]
            material = sc["material_id"]
            mass = numeric_value(sc["mass_kg"])
            t0k = numeric_value(sc["t0_K"])
            heat1 = numeric_value(sc["heat1_J"])
            heat2 = numeric_value(sc["heat2_J"]) if sc.get("heat2_J") is not None else None
            delta = numeric_value(sc["delta_energy_J"]) if sc.get("delta_energy_J") is not None else None
            rec = cat.get(material)
            entry: dict[str, Any] = {
                "id": sid,
                "kind": kind,
                "inputs": {
                    "material_id": material,
                    "mass_kg": sc["mass_kg"],
                    "initial_temperature_K": sc["t0_K"],
                    "heat_energy_J": sc["heat1_J"],
                    "heat2_energy_J": sc.get("heat2_J"),
                    "delta_energy_J": sc.get("delta_energy_J"),
                },
                "units": {"mass": "kg", "temperature": "K", "energy": "J"},
                "tolerances": FLOAT_TOL,
            }
            expected_error = sc.get("expected_error_code")
            base_expected = None
            expected = None
            expected_snapshot = None

            # 1) Independent Python oracle expectation (valid scenarios only).
            if kind in {"single", "roundtrip", "snapshot_restore"}:
                assert rec is not None
                oracle_base = simulate_thermal(rec, mass, t0k, heat1)
                if kind == "single":
                    oracle_final = oracle_base
                    oracle_ledger = oracle_base["energy_balance"]
                    oracle_before = oracle_base["state_before"]
                    oracle_final_state = oracle_base["state_after"]
                elif kind == "roundtrip":
                    assert heat2 is not None
                    oracle_final = continue_thermal_from_snapshot_state(rec, mass, oracle_base["state_after"], heat2)
                    oracle_ledger = oracle_final["energy_ledger"]
                    oracle_before = oracle_base["state_after"]
                    oracle_final_state = oracle_final["state_after"]
                else:
                    assert delta is not None
                    oracle_final = continue_thermal_from_snapshot_state(rec, mass, oracle_base["state_after"], delta)
                    oracle_ledger = oracle_final["energy_ledger"]
                    oracle_before = oracle_base["state_after"]
                    oracle_final_state = oracle_final["state_after"]
                    base_expected = summarize_state(oracle_base["state_after"])
            else:
                oracle_base = None
                oracle_final_state = None
                oracle_ledger = None
                oracle_before = None

            # 2) Canonical Core CLI.
            cli_out, cli_ms = cli_snapshot(sc)
            cli_status, cli_err_code, cli_err_msg = parse_error_output(cli_out)
            cli_record: dict[str, Any] = {"elapsed_ms": cli_ms, "status": cli_status, "error_code": cli_err_code, "error_message": cli_err_msg}
            cli_checks: dict[str, bool] = {}
            cli_snap = cli_out.get("snapshot") if cli_status == "OK" else None
            if cli_snap is not None:
                cli_record["checksum"] = cli_snap["checksum"]["value"]
                cli_record["checksum_independent_verified"] = verify_snapshot_checksum(cli_snap)["pass"]
                if kind == "single":
                    cli_record["state_after"] = summarize_state(cli_snap["state"]["after"])
                    cli_record["ledger"] = summarize_ledger(cli_snap["energy_ledger"])
                    cli_checks.update({f"state_{k}": v for k, v in state_checks(cli_snap["state"]["after"], oracle_final_state).items()})
                    cli_checks.update({f"ledger_{k}": v for k, v in ledger_checks(cli_snap["energy_ledger"], oracle_ledger).items()})
                elif kind in {"roundtrip", "snapshot_restore"}:
                    res_out, res_ms = cli_restore(cli_snap, heat2 if kind == "roundtrip" else delta, replay=True)
                    assert res_out.get("status") == "OK", res_out
                    cli_record["restore_ms"] = res_ms
                    cli_record["restored_state"] = summarize_state(res_out["restored_state"])
                    cli_record["final_state"] = summarize_state(res_out["final_state"])
                    cli_record["applied_step"] = summarize_ledger(res_out["applied_step"])
                    cli_record["replay_checksum"] = (res_out.get("replay") or {}).get("checksum")
                    cli_record["replay_verified"] = bool((res_out.get("replay") or {}).get("verified"))
                    cli_checks.update({f"state_{k}": v for k, v in state_checks(res_out["final_state"], oracle_final_state).items()})
                    cli_checks.update({f"ledger_{k}": v for k, v in ledger_checks(res_out["applied_step"], oracle_ledger).items()})
                    cli_checks["replay_verified"] = cli_record["replay_verified"]
                    cli_checks["restored_base_matches"] = all(state_checks(res_out["restored_state"], oracle_before).values())
                    if kind == "snapshot_restore":
                        cli_record["base_snapshot_checksum"] = cli_snap["checksum"]["value"]
                        cli_record["base_restored_matches"] = all(state_checks(res_out["restored_state"], base_expected).values())
            else:
                cli_checks["expected_error_code_matches"] = cli_err_code == expected_error
            cli_record["checks"] = cli_checks
            cli_record["pass"] = all(cli_checks.values()) if cli_checks else False

            # 3) MCP backend through the real stdio server.
            mcp_t0 = time.perf_counter()
            if expected_error:
                call = mcp.call_tool("physics_snapshot", {
                    "action": "create", "material_id": material, "mass_kg": sc["mass_kg"],
                    "initial_temperature_K": sc["t0_K"], "heat_energy_J": sc["heat1_J"], "runs": 1,
                })
                mcp_ms = (time.perf_counter() - mcp_t0) * 1000.0
                payload = mcp_payload(call)
                mcp_err = ""
                if payload.get("status") == "ERROR":
                    mcp_err = (payload.get("error") or {}).get("code", "")
                elif isinstance(payload.get("error"), dict):
                    mcp_err = payload["error"].get("code", "")
                if not mcp_err:
                    for item in call.get("content") or []:
                        if item.get("type") == "text":
                            try:
                                txt_obj = json.loads(item.get("text", "{}"))
                                if isinstance(txt_obj, dict):
                                    mcp_err = (txt_obj.get("error") or {}).get("code", txt_obj.get("code", "")) or mcp_err
                            except Exception:
                                pass
                mcp_checks = {"expected_error_code_matches": mcp_err == expected_error}
                mcp_record: dict[str, Any] = {"elapsed_ms": mcp_ms, "status": "ERROR" if call.get("isError") or payload.get("status") == "ERROR" else "OK", "error_code": mcp_err, "payload_preview": json.dumps(payload, ensure_ascii=True)[:400]}
            else:
                call = mcp.call_tool("physics_snapshot", {
                    "action": "create", "material_id": material, "mass_kg": sc["mass_kg"],
                    "initial_temperature_K": sc["t0_K"], "heat_energy_J": sc["heat1_J"], "runs": 1,
                })
                payload = mcp_payload(call)
                mcp_ms = (time.perf_counter() - mcp_t0) * 1000.0
                snap_mcp = payload.get("result", {}).get("snapshot")
                assert snap_mcp is not None, (sid, payload)
                mcp_record = {"elapsed_ms": mcp_ms, "status": "OK", "checksum": snap_mcp["checksum"]["value"]}
                mcp_checks = {"checksum_matches_cli": snap_mcp["checksum"]["value"] == cli_record.get("checksum")}
                if kind == "single":
                    mcp_record["state_after"] = summarize_state(snap_mcp["state"]["after"])
                    mcp_record["ledger"] = summarize_ledger(snap_mcp["energy_ledger"])
                    mcp_checks.update({f"state_{k}": v for k, v in state_checks(snap_mcp["state"]["after"], oracle_final_state).items()})
                    mcp_checks.update({f"ledger_{k}": v for k, v in ledger_checks(snap_mcp["energy_ledger"], oracle_ledger).items()})
                else:
                    mcp_t0 = time.perf_counter()
                    rcall = mcp.call_tool("physics_snapshot", {
                        "action": "restore", "snapshot": snap_mcp,
                        "delta_energy_J": heat2 if kind == "roundtrip" else delta, "replay": True,
                    })
                    mcp_record["restore_ms"] = (time.perf_counter() - mcp_t0) * 1000.0
                    rpayload = mcp_payload(rcall)
                    rres = rpayload.get("result") or {}
                    mcp_record["restored_state"] = summarize_state(rres.get("restored_state", {}))
                    mcp_record["final_state"] = summarize_state(rres.get("final_state", {}))
                    mcp_record["applied_step"] = summarize_ledger(rres.get("applied_step", {}))
                    mcp_record["replay_verified"] = bool((rres.get("replay") or {}).get("verified"))
                    mcp_checks.update({f"state_{k}": v for k, v in state_checks(rres["final_state"], oracle_final_state).items()})
                    mcp_checks.update({f"ledger_{k}": v for k, v in ledger_checks(rres["applied_step"], oracle_ledger).items()})
                    mcp_checks["restore_verified"] = bool(rpayload.get("verified"))
                    mcp_checks["replay_verified"] = mcp_record["replay_verified"]
            mcp_record["checks"] = mcp_checks
            mcp_record["pass"] = all(mcp_checks.values())

            # 4) Python API (uses canonical Core + independent oracle).
            py_t0 = time.perf_counter()
            if expected_error:
                try:
                    thermal_snapshot(material, mass, t0k, heat1)
                    py_err = ""
                except SpfError as exc:
                    py_err = exc.code
                py_checks = {"expected_error_code_matches": py_err == expected_error}
                py_record: dict[str, Any] = {
                    "elapsed_ms": (time.perf_counter() - py_t0) * 1000.0,
                    "status": "ERROR" if py_err else "OK", "error_code": py_err,
                }
            else:
                py_res = thermal_snapshot(material, mass, t0k, heat1)
                py_snap = py_res["result"]["snapshot"]
                py_record = {
                    "elapsed_ms": (time.perf_counter() - py_t0) * 1000.0,
                    "status": "OK", "verified": bool(py_res["verified"]),
                    "checksum": py_snap["checksum"]["value"],
                    "checksum_independent_verified": bool(py_res["checksum_verification"]["pass"]),
                }
                py_checks = {
                    "thermal_snapshot_verified": bool(py_res["verified"]),
                    "checksum_matches_cli": py_snap["checksum"]["value"] == cli_record.get("checksum"),
                }
                if kind == "single":
                    py_record["state_after"] = summarize_state(py_snap["state"]["after"])
                    py_record["ledger"] = summarize_ledger(py_snap["energy_ledger"])
                    py_checks.update({f"state_{k}": v for k, v in state_checks(py_snap["state"]["after"], oracle_final_state).items()})
                    py_checks.update({f"ledger_{k}": v for k, v in ledger_checks(py_snap["energy_ledger"], oracle_ledger).items()})
                else:
                    rpy = restore_thermal_snapshot(py_snap, delta_energy_J=(heat2 if kind == "roundtrip" else delta), replay=True)
                    rr = rpy["result"]
                    py_record["restored_state"] = summarize_state(rr["restored_state"])
                    py_record["final_state"] = summarize_state(rr["final_state"])
                    py_record["applied_step"] = summarize_ledger(rr["applied_step"])
                    py_record["replay_verified"] = bool((rr.get("replay") or {}).get("verified"))
                    py_checks["restore_verified"] = bool(rpy["verified"])
                    py_checks["replay_verified"] = py_record["replay_verified"]
                    py_checks.update({f"state_{k}": v for k, v in state_checks(rr["final_state"], oracle_final_state).items()})
                    py_checks.update({f"ledger_{k}": v for k, v in ledger_checks(rr["applied_step"], oracle_ledger).items()})
            py_record["checks"] = py_checks
            py_record["pass"] = all(py_checks.values())

            # 5) Repeatability (second independent CLI process) for valid scenarios.
            if not expected_error:
                cli_out2, cli_ms2 = cli_snapshot(sc)
                snap2 = cli_out2.get("snapshot")
                repeat_ok = bool(snap2 and cli_snap and snap2["checksum"]["value"] == cli_snap["checksum"]["value"])
                if kind == "roundtrip":
                    rr2, _ = cli_restore(snap2, heat2, replay=True)
                    repeat_ok = repeat_ok and summarize_state(rr2.get("final_state", {})) == cli_record.get("final_state")
                elif kind == "snapshot_restore":
                    rr2, _ = cli_restore(snap2, delta, replay=True)
                    repeat_ok = repeat_ok and summarize_state(rr2.get("final_state", {})) == cli_record.get("final_state")
            else:
                repeat_ok = cli_record["pass"]
            entry["repeatability_independent_core_run"] = repeat_ok

            # Assemble expected summary and TSV row.
            expected_status = "ERROR" if expected_error else "OK"
            entry["expected"] = {
                "status": expected_status,
                "error_code": expected_error,
                "state_after": summarize_state(oracle_final_state) if oracle_final_state else None,
                "ledger": summarize_ledger(oracle_ledger) if oracle_ledger else None,
                "base_state": base_expected,
                "checksum": cli_snap["checksum"]["value"] if cli_snap else None,
            }
            entry["layers"] = {"core_cli": cli_record, "mcp": mcp_record, "python_api": py_record, "python_oracle": {
                "status": "ERROR" if expected_error else "OK", "error_code": expected_error,
                "state_after": summarize_state(oracle_final_state) if oracle_final_state else None,
                "ledger": summarize_ledger(oracle_ledger) if oracle_ledger else None,
            }}
            entry["pass"] = bool(cli_record["pass"] and mcp_record["pass"] and py_record["pass"] and repeat_ok)
            results.append(entry)

            st = summarize_state(oracle_final_state) if oracle_final_state else {}
            led = summarize_ledger(oracle_ledger) if oracle_ledger else {}
            base_st = base_expected or {}
            tsv_rows.append([
                sid, kind, material, fmt_float(sc["mass_kg"]), fmt_float(sc["t0_K"]),
                fmt_float(sc["heat1_J"]), fmt_float(sc["heat2_J"]) if sc.get("heat2_J") is not None else "",
                fmt_float(sc["delta_energy_J"]) if sc.get("delta_energy_J") is not None else "",
                expected_status, expected_error or "",
                str(st.get("phase", "")), fmt_float(st.get("temperature_K", "")) if st else "",
                fmt_float(st.get("solid_fraction", "")) if st else "",
                fmt_float(st.get("internal_energy_J", "")) if st else "",
                fmt_float(led.get("applied_heat_J", "")) if led else "",
                fmt_float(led.get("unapplied_energy_J", "")) if led else "",
                fmt_float(led.get("residual_J", "")) if led else "",
                str(led.get("ledger_status", "")), str(led.get("rejection_reason", "")),
                cli_snap["checksum"]["value"] if cli_snap else "",
                str(base_st.get("phase", "")), fmt_float(base_st.get("temperature_K", "")) if base_st else "",
                fmt_float(base_st.get("solid_fraction", "")) if base_st else "",
                fmt_float(base_st.get("internal_energy_J", "")) if base_st else "",
            ])
    finally:
        close = mcp.close()

    # Craft stale material revision snapshot (valid checksum, wrong catalog row/revision).
    valid_snap = thermal_snapshot("Water", 1.0, 270.0, 10000.0)["result"]["snapshot"]
    stale = copy.deepcopy(valid_snap)
    stale["model"]["material_revision"]["catalog_row"] = 999
    stale["model"]["material_revision"]["revision_id"] = "de595b56cc575e41d6549271fbfd3178204b9417:999"
    stale["checksum"]["value"] = _fnv1a64(snapshot_canonical(stale))
    stale_snapshot_file.write_text(json.dumps(stale, indent=2), encoding="utf-8")
    stale_checksum_valid = verify_snapshot_checksum(stale)["pass"]
    tampered = copy.deepcopy(valid_snap)
    tampered["state"]["after"]["temperature_K"] = tampered["state"]["after"]["temperature_K"] + 1.0
    tampered_snapshot_file = ref_dir / "thermal_bridge_tampered_snapshot.json"
    tampered_snapshot_file.write_text(json.dumps(tampered, indent=2), encoding="utf-8")
    try:
        restore_thermal_snapshot(stale)
        stale_cli_code = ""
    except SpfError as exc:
        stale_cli_code = exc.code

    all_pass = all(r["pass"] for r in results) and stale_checksum_valid and stale_cli_code == "STALE_MATERIAL_REVISION"
    report = {
        "status": "PASS" if all_pass else "FAIL",
        "gate": "SPF-THERMAL-BRIDGE-1",
        "scope": "Parity corpus across canonical Core CLI, real MCP backend, Python API and independent Python oracle; UE native automation consumes the TSV separately and is recorded in Evidence/thermal-bridge-ue.json.",
        "catalog": {
            "sha256": cat.metadata["sha256"],
            "row_count": cat.metadata["row_count"],
            "columns": cat.metadata["column_count"],
            "source_commit": cat.metadata["source_commit"],
        },
        "tolerances": FLOAT_TOL,
        "scenario_count": len(results),
        "passed": sum(1 for r in results if r["pass"]),
        "failed": [r["id"] for r in results if not r["pass"]],
        "timings_ms": {
            "core_cli": {
                "median": sorted(r["layers"]["core_cli"]["elapsed_ms"] for r in results)[len(results) // 2],
                "max": max(r["layers"]["core_cli"]["elapsed_ms"] for r in results),
            },
            "mcp_tool_call": {
                "median": sorted(r["layers"]["mcp"]["elapsed_ms"] for r in results)[len(results) // 2],
                "max": max(r["layers"]["mcp"]["elapsed_ms"] for r in results),
            },
            "python_api": {
                "median": sorted(r["layers"]["python_api"]["elapsed_ms"] for r in results)[len(results) // 2],
                "max": max(r["layers"]["python_api"]["elapsed_ms"] for r in results),
            },
            "scope_note": "Real wall-clock per scenario including process spawn/JSON I/O where applicable; not pure kernel or FPS timing. UE native parity timing is recorded separately in Evidence/thermal-bridge-ue.json (thermal_parity_elapsed_ms).",
        },
        "scenarios": results,
        "mcp_transport": {
            "server": init.get("serverInfo", {}).get("name"),
            "version": init.get("serverInfo", {}).get("version"),
            "tool_calls": len(results) + sum(1 for r in results if r["kind"] in {"roundtrip", "snapshot_restore"}),
            "exit": close,
        },
        "stale_revision_fixture": {
            "file": str(stale_snapshot_file.relative_to(ROOT)).replace("\\", "/"),
            "checksum_valid": stale_checksum_valid,
            "python_api_error_code": stale_cli_code,
            "expected_error_code": "STALE_MATERIAL_REVISION",
        },
        "tampered_checksum_fixture": {
            "file": "Data/Reference/thermal_bridge_tampered_snapshot.json",
            "expected_error_code": "CHECKSUM_MISMATCH",
        },
        "single_authority_note": "All valid state transitions in CLI/MCP/Python/UE use the same canonical spf::FMaterialProfile thermal formulas via ThermalSnapshot/ThermalMaterial; Python oracle is independent closed-form double arithmetic.",
    }
    out_json = ref_dir / "thermal_bridge_parity_cases.json"
    deterministic = json_safe(report)
    deterministic.pop("timings_ms", None)
    def _strip(elapsed: Any) -> Any:
        if isinstance(elapsed, dict):
            return {k: _strip(v) for k, v in elapsed.items() if k not in {"elapsed_ms", "restore_ms"}}
        if isinstance(elapsed, list):
            return [_strip(x) for x in elapsed]
        return elapsed
    out_json.write_text(json.dumps(_strip(deterministic), indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    out_tsv = ref_dir / "thermal_bridge_parity_cases.tsv"
    out_tsv.write_text("\n".join(["\t".join(tsv_columns)] + ["\t".join(r) for r in tsv_rows]) + "\n", encoding="utf-8")
    ev = ROOT / "Evidence"
    ev.mkdir(exist_ok=True)
    (ev / "thermal-bridge-parity.json").write_text(json.dumps(json_safe(report), indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps({"status": report["status"], "scenarios": report["scenario_count"], "passed": report["passed"], "failed": report["failed"], "stale": stale_cli_code}, indent=2))
    return 0 if report["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
