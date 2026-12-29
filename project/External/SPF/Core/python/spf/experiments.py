from __future__ import annotations

import json
import math
import struct
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

from .catalog import get_catalog
from .knowledge import SpfError, experiments_data
from .oracle import compare_cpp_to_oracle
from .paths import CORE_BIN_DIR, MATERIALS_CSV, SPF_ROOT, EVIDENCE_DIR


def core_binary() -> Path:
    return CORE_BIN_DIR / ("spf-core.exe" if sys.platform == "win32" else "spf-core")


def core_tests_binary() -> Path:
    return CORE_BIN_DIR / ("spf_core_tests.exe" if sys.platform == "win32" else "spf_core_tests")


def core_backend_status() -> dict[str, Any]:
    binary = core_binary()
    present = binary.exists()
    opts = {
        "binary": str(binary.relative_to(SPF_ROOT)).replace("\\", "/"),
        "exists": present,
        "catalog": str(MATERIALS_CSV.relative_to(SPF_ROOT)).replace("\\", "/"),
        "catalog_exists": MATERIALS_CSV.exists(),
        "checksum_required": True,
    }
    if not present:
        return {
            "ready": False,
            "reason": f"compiled core binary not found at {opts['binary']}; run Tools/build_core.ps1",
            **opts,
        }
    if not MATERIALS_CSV.exists():
        return {"ready": False, "reason": "catalog materials.csv missing", **opts}
    return {"ready": True, "reason": None, **opts}


def _run_core(args: list[str], timeout: float = 30.0) -> dict[str, Any]:
    status = core_backend_status()
    if not status["ready"]:
        raise SpfError("BACKEND_NOT_AVAILABLE", status["reason"] or "backend not ready", status)
    cmd = [str(core_binary()), *args]
    try:
        proc = subprocess.run(
            cmd,
            cwd=str(SPF_ROOT),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        raise SpfError("BACKEND_TIMEOUT", f"spf-core exceeded {timeout}s", {"args": args}) from exc
    stdout = proc.stdout.strip()
    parsed = None
    if stdout:
        try:
            parsed = json.loads(stdout)
        except json.JSONDecodeError:
            parsed = None
    if proc.returncode != 0 or parsed is None:
        err = SpfError(
            "BACKEND_ERROR",
            f"spf-core failed with exit code {proc.returncode}",
            {
                "args": args,
                "stdout": stdout[:2000],
                "stderr": proc.stderr[-2000:],
                "parsed": parsed,
            },
        )
        raise err
    return {
        "returncode": proc.returncode,
        "stderr": proc.stderr.strip(),
        "result": parsed,
    }


def _validate_thermal_inputs(material_id: str, mass_kg: Any, t0: Any, heat: Any) -> tuple[float, float, float]:
    try:
        mass = float(mass_kg)
        temp = float(t0)
        energy = float(heat)
    except (TypeError, ValueError) as exc:
        raise SpfError("INVALID_INPUT", "mass_kg, initial_temperature_K and heat_energy_J must be numeric") from exc
    if not math.isfinite(mass) or mass <= 0.0 or mass > 1.0e12:
        raise SpfError("INVALID_INPUT", "mass_kg must be finite and > 0")
    if not math.isfinite(temp) or temp < 0.0 or temp > 1.0e7:
        raise SpfError("INVALID_INPUT", "initial_temperature_K must be finite and >= 0")
    if not math.isfinite(energy):
        raise SpfError("INVALID_INPUT", "heat_energy_J must be finite")
    for label, value in (("mass_kg", mass), ("initial_temperature_K", temp), ("heat_energy_J", energy)):
        try:
            packed = struct.pack("<f", value)
        except OverflowError as exc:
            raise SpfError("NUMERIC_OVERFLOW", f"{label} is outside finite float32 solver range") from exc
        if not math.isfinite(struct.unpack("<f", packed)[0]):
            raise SpfError("NUMERIC_OVERFLOW", f"{label} is outside finite float32 solver range")
    catalog = get_catalog()
    if catalog.get(material_id) is None:
        raise SpfError("MATERIAL_NOT_FOUND", f"material not found: {material_id}")
    return mass, temp, energy


def run_thermal(
    material_id: str,
    mass_kg: float,
    initial_temperature_K: float,
    heat_energy_J: float,
    *,
    verify_oracle: bool = True,
) -> dict[str, Any]:
    mass, temp, energy = _validate_thermal_inputs(
        material_id, mass_kg, initial_temperature_K, heat_energy_J
    )
    catalog = get_catalog()
    rec = catalog.get(material_id)
    resolved_id = rec["id"]
    core = _run_core(
        [
            "experiment",
            "--material",
            resolved_id,
            "--mass",
            repr(mass),
            "--t0",
            repr(temp),
            "--heat",
            repr(energy),
            "--csv",
            str(MATERIALS_CSV),
        ]
    )
    result = core["result"]
    if result.get("status") != "OK":
        raise SpfError("CORE_RESULT_ERROR", "core returned non-OK", {"result": result})
    out: dict[str, Any] = {
        "status": "OK",
        "operation": "apply_thermal_energy",
        "result": result,
        "backend": {
            "binary": "Core/bin/spf-core.exe (or platform equivalent)",
            "process_returncode": core["returncode"],
            "stderr": core["stderr"],
        },
        "catalog": {
            "source_commit": catalog.metadata["source_commit"],
            "source_path": catalog.metadata["source_path"],
            "sha256": catalog.metadata["sha256"],
        },
    }
    if verify_oracle:
        oracle_check = compare_cpp_to_oracle(result, rec, mass, temp, energy)
        out["oracle_check"] = oracle_check
        out["verified"] = bool(oracle_check["pass"] and result["energy_balance"]["energy_conserved"])
    else:
        out["oracle_check"] = None
        out["verified"] = bool(result["energy_balance"]["energy_conserved"])
    return out


def run_registered_experiment(experiment_id: str) -> dict[str, Any]:
    exps = {e["id"]: e for e in experiments_data().get("experiments", [])}
    if experiment_id not in exps:
        raise SpfError(
            "EXPERIMENT_NOT_FOUND",
            f"unknown experiment: {experiment_id}",
            {"available_experiments": sorted(exps.keys())},
        )
    e = exps[experiment_id]
    run = run_thermal(e["material_id"], e["mass_kg"], e["initial_temperature_K"], e["heat_energy_J"])
    return {
        "status": "OK",
        "experiment": e,
        "run": run,
        "verification": {
            "backend": "spf_core_cpp",
            "oracle_pass": bool(run.get("oracle_check", {}).get("pass")),
            "energy_conserved": bool(run["result"]["energy_balance"]["energy_conserved"]),
            "verified": bool(run["verified"]),
            "scope_note": "CORE_VERIFIED for adapted lumped thermal algorithm only; not UE runtime/integration verification.",
        },
    }


def run_raw_experiment(
    material_id: str, mass_kg: float, initial_temperature_K: float, heat_energy_J: float
) -> dict[str, Any]:
    return run_thermal(material_id, mass_kg, initial_temperature_K, heat_energy_J, verify_oracle=True)


def predict_thermal(
    material_id: str, mass_kg: float, initial_temperature_K: float, heat_energy_J: float
) -> dict[str, Any]:
    # Prediction uses the real compiled algorithm, not a lookup table.
    return run_thermal(material_id, mass_kg, initial_temperature_K, heat_energy_J, verify_oracle=True)


def benchmark_thermal(
    material_id: str = "Water",
    mass_kg: float = 1.0,
    initial_temperature_K: float = 300.0,
    heat_energy_J: float = 42170.0,
    iterations: int = 10,
) -> dict[str, Any]:
    iterations = int(iterations)
    if iterations < 1 or iterations > 100:
        raise SpfError("INVALID_INPUT", "iterations must be between 1 and 100")
    _validate_thermal_inputs(material_id, mass_kg, initial_temperature_K, heat_energy_J)
    rec = get_catalog().get(material_id)
    resolved = rec["id"]
    args = [
        "experiment",
        "--material",
        resolved,
        "--mass",
        repr(float(mass_kg)),
        "--t0",
        repr(float(initial_temperature_K)),
        "--heat",
        repr(float(heat_energy_J)),
        "--csv",
        str(MATERIALS_CSV),
    ]
    times_ms: list[float] = []
    for _ in range(iterations):
        t_start = time.perf_counter()
        core = _run_core(args)
        elapsed = (time.perf_counter() - t_start) * 1000.0
        if core["result"].get("status") != "OK":
            raise SpfError("CORE_RESULT_ERROR", "benchmark iteration failed")
        times_ms.append(elapsed)
    ordered = sorted(times_ms)
    def pct(p: float) -> float:
        idx = min(len(ordered) - 1, max(0, int(math.ceil(p * len(ordered))) - 1))
        return ordered[idx]
    return {
        "status": "OK",
        "operation": "benchmark_thermal_cli_end_to_end",
        "material_id": resolved,
        "iterations": iterations,
        "wall_ms": {
            "min": min(times_ms),
            "median": ordered[len(ordered) // 2],
            "p95": pct(0.95),
            "max": max(times_ms),
        },
        "scope_note": "Includes process start and JSON I/O; not a pure kernel benchmark and not an RHI/FPS claim.",
    }


def replay_thermal(
    material_id: str,
    mass_kg: float,
    initial_temperature_K: float,
    heat_energy_J: float,
    runs: int = 2,
) -> dict[str, Any]:
    runs = int(runs)
    if runs < 1 or runs > 10:
        raise SpfError("INVALID_INPUT", "runs must be between 1 and 10")
    results = [
        run_thermal(material_id, mass_kg, initial_temperature_K, heat_energy_J) for _ in range(runs)
    ]
    canonical = [
        json.dumps(r["result"]["state_after"], sort_keys=True) for r in results
    ]
    same = len(set(canonical)) == 1
    return {
        "status": "OK",
        "operation": "replay_thermal",
        "runs": runs,
        "deterministic": same,
        "state_after_canonical": canonical,
        "oracle_pass_all": all(bool(r.get("oracle_check", {}).get("pass")) for r in results),
        "verified": same and all(bool(r["verified"]) for r in results),
    }


def _float32_bits(value: Any) -> str:
    packed = struct.pack("<f", float(value))
    return f"{struct.unpack('<I', packed)[0]:08x}"


def _fnv1a64(text: str) -> str:
    h = 14695981039346656037
    for b in text.encode("utf-8"):
        h ^= b
        h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return f"{h:016x}"


_PHASE_CODE = {"Solid": 0, "Liquid": 1, "Gas": 2, "Plasma": 3}


def snapshot_canonical(snapshot: dict[str, Any]) -> str:
    """Independent canonicalization of the thermal snapshot v1 checksum input."""
    model = snapshot["model"]
    rev = model["material_revision"]
    solver = snapshot["solver"]
    inputs = snapshot["inputs"]
    st = snapshot["state"]
    ledger = snapshot["energy_ledger"]
    before = st["before"]
    after = st["after"]
    parts = [
        "spf-thermal-snapshot-v1",
        "model=lumped_material_state",
        f"material={model['material_id']}",
        f"row={rev['catalog_row']}",
        "solver=adapted_material_profile_enthalpy",
        f"solver_version={solver['solver_version']}",
        f"source_commit={solver['source_commit']}",
        f"mass={_float32_bits(inputs['mass_kg'])}",
        f"t0={_float32_bits(inputs['initial_temperature_K'])}",
        f"heat={_float32_bits(inputs['heat_energy_J'])}",
        f"t_before={_float32_bits(before['temperature_K'])}",
        f"e_before={_float32_bits(before['internal_energy_J'])}",
        f"phase_before={_PHASE_CODE[before['phase']]}",
        f"solid_before={_float32_bits(before['solid_fraction'])}",
        f"applied={_float32_bits(ledger['applied_heat_J'])}",
        f"t_after={_float32_bits(after['temperature_K'])}",
        f"e_after={_float32_bits(after['internal_energy_J'])}",
        f"phase_after={_PHASE_CODE[after['phase']]}",
        f"solid_after={_float32_bits(after['solid_fraction'])}",
    ]
    return ";".join(parts)


def verify_snapshot_checksum(snapshot: dict[str, Any]) -> dict[str, Any]:
    canonical = snapshot_canonical(snapshot)
    expected = _fnv1a64(canonical)
    actual = snapshot.get("checksum", {}).get("value")
    return {
        "pass": expected == actual,
        "algorithm": "fnv1a64",
        "expected": expected,
        "actual": actual,
        "canonical": canonical,
    }


def thermal_snapshot(
    material_id: str,
    mass_kg: float,
    initial_temperature_K: float,
    heat_energy_J: float,
) -> dict[str, Any]:
    mass, temp, energy = _validate_thermal_inputs(material_id, mass_kg, initial_temperature_K, heat_energy_J)
    rec = get_catalog().get(material_id)
    resolved_id = rec["id"]
    core = _run_core(
        [
            "snapshot",
            "--material",
            resolved_id,
            "--mass",
            repr(mass),
            "--t0",
            repr(temp),
            "--heat",
            repr(energy),
            "--csv",
            str(MATERIALS_CSV),
        ]
    )
    result = core["result"]
    if result.get("status") != "OK" or "snapshot" not in result:
        raise SpfError("CORE_RESULT_ERROR", "core returned non-OK snapshot", {"result": result})
    snap = result["snapshot"]
    checksum_check = verify_snapshot_checksum(snap)
    pseudo = {
        "state_before": snap["state"]["before"],
        "state_after": snap["state"]["after"],
        "energy_balance": snap["energy_ledger"],
    }
    oracle_check = compare_cpp_to_oracle(pseudo, rec, mass, temp, energy)
    return {
        "status": "OK",
        "operation": "thermal_snapshot",
        "result": result,
        "backend": {
            "binary": "Core/bin/spf-core.exe (or platform equivalent)",
            "process_returncode": core["returncode"],
            "stderr": core["stderr"],
        },
        "catalog": {
            "source_commit": get_catalog().metadata["source_commit"],
            "source_path": get_catalog().metadata["source_path"],
            "sha256": get_catalog().metadata["sha256"],
        },
        "checksum_verification": checksum_check,
        "oracle_check": oracle_check,
        "verified": bool(
            checksum_check["pass"]
            and oracle_check["pass"]
            and snap["energy_ledger"]["energy_conserved"]
        ),
    }


def replay_thermal_snapshot(
    material_id: str,
    mass_kg: float,
    initial_temperature_K: float,
    heat_energy_J: float,
    runs: int = 2,
) -> dict[str, Any]:
    runs = int(runs)
    if runs < 1 or runs > 10:
        raise SpfError("INVALID_INPUT", "runs must be between 1 and 10")
    snapshots = [
        thermal_snapshot(material_id, mass_kg, initial_temperature_K, heat_energy_J)
        for _ in range(runs)
    ]
    checksums = [s["result"]["snapshot"]["checksum"]["value"] for s in snapshots]
    canonical_states = [
        json.dumps(s["result"]["snapshot"]["state"]["after"], sort_keys=True) for s in snapshots
    ]
    checksum_stable = len(set(checksums)) == 1
    state_stable = len(set(canonical_states)) == 1
    all_verified = all(s["verified"] for s in snapshots)
    return {
        "status": "OK",
        "operation": "replay_thermal_snapshot",
        "runs": runs,
        "checksums": checksums,
        "checksum_stable": checksum_stable,
        "state_stable": state_stable,
        "deterministic": bool(checksum_stable and state_stable),
        "oracle_pass_all": all(s["oracle_check"]["pass"] for s in snapshots),
        "checksum_verified_all": all(s["checksum_verification"]["pass"] for s in snapshots),
        "verified": bool(all_verified and checksum_stable and state_stable),
        "snapshot": snapshots[0]["result"]["snapshot"],
    }


def _close_rel(a: float, b: float, rel: float, floor: float = 0.0) -> bool:
    return abs(float(a) - float(b)) <= rel * max(1.0, abs(float(a)), abs(float(b)), floor)


def _state_matches(core_state: dict[str, Any], oracle_state: dict[str, Any]) -> dict[str, bool]:
    t_tol = max(0.05, 1.0e-5 * max(abs(float(oracle_state["temperature_K"])), 1.0))
    return {
        "phase_matches": core_state.get("phase") == oracle_state.get("phase"),
        "temperature_within_tolerance": abs(float(core_state["temperature_K"]) - float(oracle_state["temperature_K"])) <= t_tol,
        "solid_fraction_within_tolerance": abs(float(core_state["solid_fraction"]) - float(oracle_state["solid_fraction"])) <= 1.0e-3,
        "internal_energy_relative_within_tolerance": _close_rel(
            core_state["internal_energy_J"], oracle_state["internal_energy_J"], 1.0e-4
        ),
    }


def restore_thermal_snapshot(
    snapshot: dict[str, Any] | str,
    delta_energy_J: float | None = None,
    *,
    replay: bool = True,
    verify_oracle: bool = True,
) -> dict[str, Any]:
    """Restore a canonical snapshot via compiled C++ core and optionally apply signed energy.

    Verifies checksum, material revision, restored state consistency, optional
    replay, and independent Python oracle agreement (not just checksum equality).
    """
    import tempfile

    if isinstance(snapshot, str):
        obj = json.loads(snapshot)
    elif isinstance(snapshot, dict):
        obj = snapshot
    else:
        raise SpfError("INVALID_INPUT", "snapshot must be a JSON string or object")
    snap = obj.get("snapshot", obj)
    if not isinstance(snap, dict) or "inputs" not in snap or "state" not in snap:
        raise SpfError("INVALID_INPUT", "snapshot object is missing inputs/state")
    if delta_energy_J is not None:
        try:
            delta = float(delta_energy_J)
        except (TypeError, ValueError) as exc:
            raise SpfError("INVALID_INPUT", "delta_energy_J must be numeric") from exc
        if not math.isfinite(delta):
            raise SpfError("INVALID_INPUT", "delta_energy_J must be finite")
    else:
        delta = None
    binary = core_binary()
    if not binary.exists():
        raise SpfError("BACKEND_NOT_AVAILABLE", f"compiled core binary not found at {binary}; run Tools/build_core.ps1")
    with tempfile.TemporaryDirectory(prefix="spf-snapshot-") as td:
        snap_path = Path(td) / "snapshot.json"
        snap_path.write_text(json.dumps(snap, ensure_ascii=False), encoding="utf-8")
        args = [
            str(binary),
            "snapshot-restore",
            "--snapshot",
            str(snap_path),
            "--csv",
            str(MATERIALS_CSV),
        ]
        if replay:
            args.append("--replay")
        if delta is not None:
            args += ["--heat", repr(delta)]
        try:
            proc = subprocess.run(
                args,
                cwd=str(SPF_ROOT),
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=30,
                check=False,
            )
        except Exception as exc:
            raise SpfError("BACKEND_ERROR", f"core snapshot-restore invocation failed: {exc}") from exc
    stdout = proc.stdout.strip()
    parsed = None
    try:
        parsed = json.loads(stdout) if stdout else None
    except json.JSONDecodeError:
        parsed = None
    if proc.returncode != 0 or parsed is None:
        if isinstance(parsed, dict) and parsed.get("status") == "ERROR":
            err = parsed.get("error") or {}
            raise SpfError(err.get("code") or "INVALID_INPUT", err.get("message") or "snapshot-restore failed")
        raise SpfError(
            "BACKEND_ERROR",
            f"core snapshot-restore failed with exit code {proc.returncode}",
            {"stdout": stdout[:1000], "stderr": proc.stderr[-1000:]},
        )
    if parsed.get("status") == "ERROR":
        err = parsed.get("error") or {}
        raise SpfError(err.get("code") or "INVALID_INPUT", err.get("message") or "snapshot-restore failed")

    checksum_check = verify_snapshot_checksum(snap)
    result = {
        "status": "OK",
        "operation": "thermal_snapshot_restore",
        "result": parsed,
        "backend": {
            "binary": "Core/bin/spf-core.exe (or platform equivalent)",
            "process_returncode": proc.returncode,
            "stderr": proc.stderr.strip(),
        },
        "checksum_verification": checksum_check,
    }
    if not verify_oracle:
        result["oracle_check"] = None
        result["verified"] = bool(checksum_check["pass"] and parsed.get("checksum_verified"))
        return result

    catalog = get_catalog()
    rec = catalog.get(snap["model"]["material_id"])
    if rec is None:
        raise SpfError("MATERIAL_NOT_FOUND", f"material not found: {snap['model']['material_id']}")
    inputs = snap["inputs"]
    mass = float(inputs["mass_kg"])
    t0 = float(inputs["initial_temperature_K"])
    heat = float(inputs["heat_energy_J"])
    oracle_snapshot = compare_cpp_to_oracle(
        {
            "state_before": snap["state"]["before"],
            "state_after": snap["state"]["after"],
            "energy_balance": snap["energy_ledger"],
        },
        rec,
        mass,
        t0,
        heat,
    )
    from .oracle import continue_thermal_from_snapshot_state

    restored_checks = _state_matches(parsed["restored_state"], snap["state"]["after"])
    checks: dict[str, bool] = {
        "python_checksum_matches": bool(checksum_check["pass"]),
        "core_checksum_verified": bool(parsed.get("checksum_verified")),
        "core_revision_verified": bool(parsed.get("revision_verified")),
        "oracle_snapshot_pass": bool(oracle_snapshot["pass"]),
        **{f"restored_{k}": v for k, v in restored_checks.items()},
    }
    if replay:
        replay_obj = parsed.get("replay") or {}
        checks["replay_verified"] = bool(replay_obj.get("verified"))
        checks["replay_checksum_matches_snapshot"] = replay_obj.get("checksum") == snap["checksum"]["value"]
    oracle_cont = None
    if delta is not None:
        oracle_cont = continue_thermal_from_snapshot_state(rec, mass, snap["state"]["after"], delta)
        checks["final_state_matches_restored_before_step"] = all(
            _state_matches(parsed["restored_state"], oracle_cont["state_before"]).values()
        )
        final_checks = _state_matches(parsed["final_state"], oracle_cont["state_after"])
        checks.update({f"final_{k}": v for k, v in final_checks.items()})
        ledger = parsed.get("applied_step") or {}
        ol = oracle_cont["energy_ledger"]
        checks["ledger_status_matches"] = ledger.get("ledger_status") == ol["ledger_status"]
        checks["rejection_reason_matches"] = ledger.get("rejection_reason") == ol["rejection_reason"]
        checks["energy_conserved_matches"] = ledger.get("energy_conserved") == ol["energy_conserved"]
        checks["requested_energy_conserved_matches"] = (
            ledger.get("requested_energy_conserved") == ol["requested_energy_conserved"]
        )
        checks["clamped_matches"] = ledger.get("clamped") == ol["clamped"]
        for key in (
            "requested_heat_J",
            "applied_heat_J",
            "unapplied_energy_J",
            "rejected_energy_J",
            "residual_J",
            "applied_residual_J",
        ):
            checks[f"ledger_{key}_within_tolerance"] = _close_rel(ledger.get(key, float("nan")), ol[key], 1.0e-4)
    else:
        checks["final_state_matches_restored"] = all(_state_matches(parsed["final_state"], parsed["restored_state"]).values())
    result["oracle_check"] = {
        "oracle_id": "SPF-INDEPENDENT-PYTHON-THERMAL-CONTINUATION-ORACLE",
        "snapshot_oracle": oracle_snapshot,
        "continuation_oracle": oracle_cont,
        "checks": checks,
        "pass": all(checks.values()),
    }
    result["verified"] = bool(all(checks.values()))
    return result


def run_allowlisted_test(suite: str) -> dict[str, Any]:
    suite = (suite or "").strip()
    allowed = {
        "core_cpp",
        "core_selftest",
        "oracle_selfcheck",
        "python_unit",
        "representation_prototype",
        "sph_reference",
        "sph_pressure_energy",
        "sph_mixed_resolution",
        "sph_uniform_patch_policy",
        "matter_separation",
        "sar_contract_hardening",
        "electrostatic_reference",
        "magnetostatic_reference",
        "dc_circuit_electrothermal",
        "em_induction_reference",
        "em_electromechanical_coupling",
        "em_eddy_current",
        "em_finite_magnet_reference",
        "em_magnetic_material_response",
        "em_rlc_dynamics",
        "em_finite_energy_storage",
        "spatial_thermal_conduction",
        "coupled_native_state_transactions",
    }
    if suite not in allowed:
        raise SpfError(
            "INVALID_INPUT",
            f"unsupported test suite: {suite}",
            {"allowed_suites": sorted(allowed)},
        )
    results: dict[str, Any] = {"status": "OK", "suite": suite, "checks": []}
    if suite == "sph_reference":
        from .sph_reference import run_sph_reference_suite

        ref = run_sph_reference_suite()
        results["checks"].append(
            {
                "name": "SPF-SPH-REFERENCE-1 independent reference corpus/oracles",
                "passed": ref["status"] == "PASS" and ref["production_sph_stepping"] == "OFF",
                "case_count": ref["case_count"],
                "passed_cases": ref["passed"],
                "failed_cases": ref["failed"],
                "production_sph_stepping": ref["production_sph_stepping"],
                "code_changes_to_production_sph": ref["code_changes_to_production_sph"],
                "clears_blockers": ref["clears_blockers"],
                "blockers_preserved": ref["blockers_preserved"],
                "scope": ref["scope"],
            }
        )
    elif suite == "sph_pressure_energy":
        from .sph_pressure_energy_suite import run_sph_pressure_energy_suite

        ref = run_sph_pressure_energy_suite()
        results["checks"].append(
            {
                "name": "SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 independent conservative reference corpus A-J",
                "passed": (
                    ref["status"] == "PASS"
                    and ref["classification"] == "RESEARCH_ONLY"
                    and ref["production_sph_stepping"] == "OFF"
                    and not ref["clears_blockers"]
                ),
                "case_count": ref["case_count"],
                "passed_cases": ref["passed"],
                "failed_cases": ref["failed"],
                "classification": ref["classification"],
                "production_sph_stepping": ref["production_sph_stepping"],
                "code_changes_to_production_sph": ref["code_changes_to_production_sph"],
                "clears_blockers": ref["clears_blockers"],
                "blockers_preserved": ref["blockers_preserved"],
                "scope": ref["scope"],
            }
        )
    elif suite == "sph_mixed_resolution":
        from .sph_mixed_resolution import run_mixed_resolution_suite

        ref = run_mixed_resolution_suite()
        results["checks"].append(
            {
                "name": "SPF-SPH-MIXED-RESOLUTION-1 bounded mixed-resolution reference selection (RESEARCH_ONLY)",
                "passed": (
                    ref["status"] == "RESEARCH_EXECUTED"
                    and ref["research_execution_status"] == "PASS"
                    and ref["production_integration"] == "NOT_STARTED_OFF"
                    and ref["production_sph_stepping"] == "OFF"
                    and not ref["clears_blockers"]
                ),
                "status": ref["status"],
                "research_execution_status": ref["research_execution_status"],
                "mixed_resolution_support": ref["mixed_resolution_support"],
                "candidate_acceptance": ref["candidate_acceptance"],
                "candidate_quality_status": {
                    k: v["quality_status"] for k, v in ref["candidate_quality_status"].items()
                },
                "production_integration": ref["production_integration"],
                "production_sph_stepping": ref["production_sph_stepping"],
                "clears_blockers": ref["clears_blockers"],
                "blockers_preserved": ref["blockers_preserved"],
                "next_engineering_gate_proposal": ref["next_engineering_gate_proposal"],
            }
        )
    elif suite == "sph_uniform_patch_policy":
        from .sph_uniform_patch_policy import run_uniform_patch_policy_suite

        ref = run_uniform_patch_policy_suite()
        results["checks"].append(
            {
                "name": "SPF-SPH-UNIFORM-PATCH-POLICY-1 pure deterministic reference policy (REFERENCE_POLICY_ONLY)",
                "passed": ref["UNIFORM_PATCH_REFERENCE_POLICY"] == "VERIFIED",
                "status": ref["status"],
                "UNIFORM_PATCH_REFERENCE_POLICY": ref["UNIFORM_PATCH_REFERENCE_POLICY"],
                "MIXED_RESOLUTION_SUPPORT": ref["MIXED_RESOLUTION_SUPPORT"],
                "PRODUCTION_INTEGRATION": ref["PRODUCTION_INTEGRATION"],
                "PRODUCTION_SPH_STEPPING": ref["PRODUCTION_SPH_STEPPING"],
                "ACTUATOR_GRANT": ref["ACTUATOR_GRANT"],
                "automatic_actuator": ref["automatic_actuator"],
                "checks": ref["checks"],
                "oracle_checks": ref["oracle_checks"],
                "acceptance_matrix": ref["acceptance_matrix"],
            }
        )
    elif suite == "matter_separation":
        from .matter_separation import run_matter_separation_suite

        ref = run_matter_separation_suite()
        results["checks"].append(
            {
                "name": "SPF-MATTER-SEPARATION-1 reference SLICE partition + technology scout (REFERENCE_ONLY)",
                "passed": ref["MATTER_SEPARATION_REFERENCE"] == "VERIFIED",
                "status": ref["status"],
                "MATTER_SEPARATION_REFERENCE": ref["MATTER_SEPARATION_REFERENCE"],
                "GEOMETRY_SCOPE": ref["GEOMETRY_SCOPE"],
                "MATERIAL_STATE_TRANSFER": ref["MATERIAL_STATE_TRANSFER"],
                "PHYSICAL_CUTTING_LAW": ref["PHYSICAL_CUTTING_LAW"],
                "TECHNOLOGY_SCOPE": ref["TECHNOLOGY_SCOUT"],
                "GENERAL_MESH_BACKEND": ref["GENERAL_MESH_BACKEND"],
                "UE_SPEEDUP": ref["UE_SPEEDUP"],
                "PRODUCTION_INTEGRATION": ref["PRODUCTION_INTEGRATION"],
                "PRODUCTION_SPH_STEPPING": ref["PRODUCTION_SPH_STEPPING"],
                "ACTUATOR_GRANT": ref["ACTUATOR_GRANT"],
                "automatic_actuator": ref["automatic_actuator"],
                "checks": ref["checks"],
                "acceptance_matrix": ref["acceptance_matrix"],
            }
        )
    elif suite == "sar_contract_hardening":
        from .sar_contract_v21 import run_contract_hardening_gate

        gate = run_contract_hardening_gate()
        results["checks"].append(
            {
                "name": "SPF-SAR-CONTRACT-HARDENING-1 normative v2.1 contract + strict parser + semantic reference (CONTRACT_ONLY)",
                "passed": gate["status"] == "SPF_CONTRACT_HARDENED_LOCAL",
                "status": gate["status"],
                "contract_version": gate["contract_version"],
                "schema_version": gate["schema_version"],
                "schema_sha256": gate["schema_sha256"],
                "sar_schema_match": gate["sar_schema_match"],
                "runtime_integration": gate["runtime_integration"],
                "actuator_grant": gate["actuator_grant"],
                "automatic_actuator": gate["automatic_actuator"],
                "production_integration": gate["production_integration"],
                "fixture_count": gate["fixture_validation"]["fixture_count"],
                "scenario_count": gate["behavioral_suite"]["scenario_count"],
                "findings_covered": gate["behavioral_suite"]["findings_covered"],
                "checks": gate["checks"],
            }
        )
    elif suite == "electrostatic_reference":
        from .electrostatics_suite import run_electrostatic_suite

        ref = run_electrostatic_suite()
        results["checks"].append(
            {
                "name": "SPF-ELECTROSTATIC-REFERENCE-1 stationary point charges reference + native parity (REFERENCE_VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "REFERENCE_VERIFIED_SCOPED": ref["REFERENCE_VERIFIED_SCOPED"],
                "NATIVE_PARITY_VERIFIED_SCOPED": ref["NATIVE_PARITY_VERIFIED_SCOPED"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "negative_controls": ref["negative_controls"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "magnetostatic_reference":
        from .magnetostatics_suite import run_magnetostatic_suite

        ref = run_magnetostatic_suite()
        results["checks"].append(
            {
                "name": "SPF-MAGNETOSTATIC-REFERENCE-1 dipoles/loops/weak induced response reference + native parity (REFERENCE_VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "REFERENCE_VERIFIED_SCOPED": ref["REFERENCE_VERIFIED_SCOPED"],
                "NATIVE_PARITY_VERIFIED_SCOPED": ref["NATIVE_PARITY_VERIFIED_SCOPED"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "negative_controls": ref["negative_controls"],
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "dc_circuit_electrothermal":
        from .circuits_suite import run_circuit_suite

        ref = run_circuit_suite()
        results["checks"].append(
            {
                "name": "SPF-DC-CIRCUIT-ELECTROTHERMAL-1 lumped DC MNA + Joule/thermal coupling reference + native parity (REFERENCE_VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "REFERENCE_VERIFIED_SCOPED": ref["REFERENCE_VERIFIED_SCOPED"],
                "NATIVE_PARITY_VERIFIED_SCOPED": ref["NATIVE_PARITY_VERIFIED_SCOPED"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "negative_controls": ref["negative_controls"],
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "em_induction_reference":
        from .induction_suite import run_induction_suite

        ref = run_induction_suite()
        results["checks"].append(
            {
                "name": "SPF-EM-INDUCTION-REFERENCE-1 lumped induction / Faraday-Lenz / RL / coupled coils / energy ledger (REFERENCE_VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "REFERENCE_VERIFIED_SCOPED": ref["REFERENCE_VERIFIED_SCOPED"],
                "NATIVE_PARITY_VERIFIED_SCOPED": ref["NATIVE_PARITY_VERIFIED_SCOPED"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "em_electromechanical_coupling":
        from .electromechanical_suite import run_electromechanical_suite

        ref = run_electromechanical_suite()
        results["checks"].append(
            {
                "name": "SPF-EM-ELECTROMECHANICAL-COUPLING-1 single-loop/one-coordinate motor-generator coupling, RK4, energy/thermal (REFERENCE_VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "REFERENCE_VERIFIED_SCOPED": ref["REFERENCE_VERIFIED_SCOPED"],
                "NATIVE_PARITY_VERIFIED_SCOPED": ref["NATIVE_PARITY_VERIFIED_SCOPED"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "em_eddy_current":
        from .eddy_current_suite import run_eddy_current_suite

        ref = run_eddy_current_suite()
        results["checks"].append(
            {
                "name": "SPF-EM-EDDY-CURRENT-1 lumped shorted loop / exact exponential / induction heating-braking / energy-thermal ledger (VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "LUMPED_EDDY_CURRENT_REFERENCE": ref["LUMPED_EDDY_CURRENT_REFERENCE"],
                "LUMPED_EDDY_CURRENT_NATIVE_PARITY": ref["LUMPED_EDDY_CURRENT_NATIVE_PARITY"],
                "INDUCTION_HEATING_BRAKING": ref["INDUCTION_HEATING_BRAKING"],
                "SPATIAL_EDDY_CURRENT": ref["SPATIAL_EDDY_CURRENT"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "em_finite_magnet_reference":
        from .finite_magnet_suite import run_finite_magnet_suite

        ref = run_finite_magnet_suite()
        results["checks"].append(
            {
                "name": "SPF-EM-FINITE-MAGNET-REFERENCE-1 bounded uniform cylinder/cuboid field + fixed-M pair energy/force/torque (VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "FINITE_MAGNET_FIELD_REFERENCE": ref["FINITE_MAGNET_FIELD_REFERENCE"],
                "FINITE_MAGNET_FIELD_NATIVE_PARITY": ref["FINITE_MAGNET_FIELD_NATIVE_PARITY"],
                "FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY": ref["FINITE_MAGNET_PAIR_FORCE_TORQUE_ENERGY"],
                "INDUCED_RESPONSE": ref["INDUCED_RESPONSE"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "em_magnetic_material_response":
        from .magnetic_materials_suite import run_magnetic_materials_suite

        ref = run_magnetic_materials_suite()
        results["checks"].append(
            {
                "name": "SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1 bounded reversible linear/tanh + passive play hysteresis scalar material response (VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE": ref["REVERSIBLE_MAGNETIC_MATERIAL_RESPONSE"],
                "PASSIVE_PLAY_HYSTERESIS": ref["PASSIVE_PLAY_HYSTERESIS"],
                "MAGNETIC_MATERIAL_NATIVE_PARITY": ref["MAGNETIC_MATERIAL_NATIVE_PARITY"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "em_rlc_dynamics":
        from .rlc_suite import run_rlc_suite

        ref = run_rlc_suite()
        results["checks"].append(
            {
                "name": "SPF-EM-RLC-DYNAMICS-REFERENCE-1 bounded series RC/RL/RLC transients, exact event split, independent work/heat ledger, lossless LC, state/thermal Python (VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "RLC_REFERENCE": ref["RLC_REFERENCE"],
                "RLC_NATIVE_PARITY": ref["RLC_NATIVE_PARITY"],
                "RLC_THERMAL_JOURNAL": ref["RLC_THERMAL_JOURNAL"],
                "RLC_NATIVE_TRANSACTION_PARITY": ref["RLC_NATIVE_TRANSACTION_PARITY"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "em_finite_energy_storage":
        from .finite_storage_suite import run_finite_storage_suite

        ref = run_finite_storage_suite()
        results["checks"].append(
            {
                "name": "SPF-EM-FINITE-ENERGY-STORAGE-1 bounded discharge-only finite energy reservoir coupled to resistor/RC/RL/RLC, exact depletion split/atomic rollback, Python state journal/thermal (VERIFIED_SCOPED); E2 motor NOT_RUN",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "FINITE_ENERGY_STORAGE_REFERENCE": ref["FINITE_ENERGY_STORAGE_REFERENCE"],
                "FINITE_ENERGY_STORAGE_NATIVE_PARITY": ref["FINITE_ENERGY_STORAGE_NATIVE_PARITY"],
                "FINITE_ENERGY_STORAGE_STATE_JOURNAL": ref["FINITE_ENERGY_STORAGE_STATE_JOURNAL"],
                "FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY": ref["FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY"],
                "E2_MOTOR_COUPLING": ref["E2_MOTOR_COUPLING"],
                "BATTERY_CHEMISTRY_SOC": ref["BATTERY_CHEMISTRY_SOC"],
                "RECHARGE_REGENERATION": ref["RECHARGE_REGENERATION"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "spatial_thermal_conduction":
        from .spatial_thermal_suite import run_spatial_thermal_suite

        ref = run_spatial_thermal_suite()
        results["checks"].append(
            {
                "name": "SPF-SPATIAL-THERMAL-CONDUCTION-1 bounded thermal graph conduction, symmetric edges, flux/temp/Dirichlet ledger, phase via existing thermal API, Python state journal (VERIFIED_SCOPED)",
                "passed": ref["status"] == "VERIFIED",
                "status": ref["status"],
                "SPATIAL_THERMAL_CONDUCTION_REFERENCE": ref["SPATIAL_THERMAL_CONDUCTION_REFERENCE"],
                "SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY": ref["SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY"],
                "THERMAL_GRAPH_STATE_JOURNAL": ref["THERMAL_GRAPH_STATE_JOURNAL"],
                "THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY": ref["THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY"],
                "PHASE_COUPLING_EXISTING_THERMAL_API": ref["PHASE_COUPLING_EXISTING_THERMAL_API"],
                "checks": ref["checks"],
                "parity": {
                    "case_count": ref["parity"]["case_count"],
                    "valid_cases": ref["parity"]["valid_cases"],
                    "refusal_cases": ref["parity"]["refusal_cases"],
                    "numeric_checks": ref["parity"]["numeric_checks"],
                    "mismatch_count": ref["parity"]["mismatch_count"],
                    "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"],
                },
                "capability_matrix": ref["capability_matrix"],
                "preserved_statuses": ref["preserved_statuses"],
            }
        )
    elif suite == "coupled_native_state_transactions":
        from .stateful_facade_suite import run_stateful_facade_suite
        ref = run_stateful_facade_suite()
        results["checks"].append({"name": "SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1 native stateful facade/coupled finite-source E2 slider/thermal staging/snapshots (VERIFIED_SCOPED)", "passed": ref["status"] == "VERIFIED", "status": ref["status"], "NATIVE_STATEFUL_FACADE": ref["NATIVE_STATEFUL_FACADE"], "COUPLED_FINITE_SOURCE_E2_SLIDER": ref["COUPLED_FINITE_SOURCE_E2_SLIDER"], "SNAPSHOT_ROUNDTRIP_RESTART": ref["SNAPSHOT_ROUNDTRIP_RESTART"], "CONDUCTION_NATIVE_TRANSACTION": ref["CONDUCTION_NATIVE_TRANSACTION"], "VERIFIED_MATERIAL_CONDUCTION_TRANSACTION": ref["VERIFIED_MATERIAL_CONDUCTION_TRANSACTION"], "checks": ref["checks"], "parity": {"case_count": ref["parity"]["case_count"], "valid_cases": ref["parity"]["valid_cases"], "refusal_cases": ref["parity"]["refusal_cases"], "numeric_checks": ref["parity"]["numeric_checks"], "mismatch_count": ref["parity"]["mismatch_count"], "max_error_to_tolerance_ratio": ref["parity"]["max_error_to_tolerance_ratio"]}, "capability_matrix": ref["capability_matrix"], "preserved_statuses": ref["preserved_statuses"]})
    elif suite == "representation_prototype":
        from .representation import verify_representation_prototype

        rep = verify_representation_prototype()
        results["checks"].append(
            {
                "name": "SPF-REP-1 representation prototype + independent oracle",
                "passed": bool(rep["pass"]),
                "invariants": rep["invariants"],
                "failed_cpp_checks": rep["failed_cpp_checks"],
            }
        )
    elif suite == "core_cpp":
        tests_bin = core_tests_binary()
        if not tests_bin.exists():
            raise SpfError("BACKEND_NOT_AVAILABLE", "spf_core_tests binary not found; run Tools/build_core.ps1")
        proc = subprocess.run(
            [str(tests_bin)],
            cwd=str(SPF_ROOT),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=30,
            check=False,
        )
        results["checks"].append(
            {
                "name": "spf_core_tests",
                "returncode": proc.returncode,
                "passed": proc.returncode == 0 and "ALL TESTS PASSED" in proc.stdout,
                "stdout": proc.stdout[-4000:],
                "stderr": proc.stderr[-1000:],
            }
        )
    elif suite == "core_selftest":
        proc = _run_core(["selftest", "--csv", str(MATERIALS_CSV)])
        res = proc["result"]
        results["checks"].append(
            {
                "name": "spf-core selftest",
                "returncode": proc["returncode"],
                "passed": res.get("status") == "OK" and res.get("failed") == 0,
                "result": res,
            }
        )
    elif suite == "oracle_selfcheck":
        for exp in experiments_data().get("experiments", []):
            run = run_registered_experiment(exp["id"])
            results["checks"].append(
                {
                    "name": exp["id"],
                    "passed": run["verification"]["verified"],
                    "oracle_pass": run["verification"]["oracle_pass"],
                    "energy_conserved": run["verification"]["energy_conserved"],
                }
            )
    elif suite == "python_unit":
        proc = subprocess.run(
            [sys.executable, "-m", "unittest", "discover", "-s", "Tests", "-p", "test_*.py"],
            cwd=str(SPF_ROOT),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=180,
            check=False,
        )
        results["checks"].append(
            {
                "name": "python unittest discover",
                "returncode": proc.returncode,
                "passed": proc.returncode == 0,
                "stdout_tail": proc.stdout[-4000:],
                "stderr_tail": proc.stderr[-2000:],
            }
        )
    results["passed"] = all(c.get("passed") for c in results["checks"]) and bool(results["checks"])
    return results
