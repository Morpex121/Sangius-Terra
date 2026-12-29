from __future__ import annotations

from typing import Any

from .catalog import get_catalog
from .knowledge import (
    SpfError,
    contracts_data,
    evidence_data,
    experiments_data,
    known_issues_data,
    processes_data,
)


def _evidence_map() -> dict[str, dict[str, Any]]:
    return {e["id"]: e for e in evidence_data().get("entries", [])}


def _issue_map() -> dict[str, dict[str, Any]]:
    return {i["id"]: i for i in known_issues_data().get("issues", [])}


def _missing_required(rec: dict[str, Any], required: list[str]) -> list[str]:
    missing = []
    for field in required:
        spec_val = rec["numeric"].get(field)
        if field in rec["missing_parameters"]:
            missing.append(field)
        elif field in rec["numeric"] and spec_val is None:
            missing.append(field)
        elif field in rec["numeric"] and spec_val is not None and spec_val <= 0.0:
            missing.append(field)
        elif field not in rec["numeric"]:
            raw = rec["raw"].get(field, "")
            if not raw.strip() or raw.strip() == "0":
                missing.append(field)
    return sorted(set(missing))


def _evidence_refs(ids: list[str], ev_map: dict[str, dict[str, Any]]) -> list[dict[str, Any]]:
    refs = []
    for eid in ids:
        e = ev_map.get(eid)
        if e:
            refs.append(
                {
                    "id": eid,
                    "kind": e.get("kind"),
                    "status": e.get("status"),
                    "subsystem": e.get("subsystem"),
                    "transferable_to_spf": e.get("transferable_to_spf", False),
                    "evidence_paths": e.get("evidence_paths", []),
                }
            )
    return refs


def _process_capability(
    rec: dict[str, Any],
    proc: dict[str, Any],
    *,
    representation: str | None,
    environment: str | None,
    ev_map: dict[str, dict[str, Any]],
    issue_map: dict[str, dict[str, Any]],
    procs: dict[str, Any],
) -> dict[str, Any]:
    required = proc.get("required_fields", [])
    missing = _missing_required(rec, required)
    uncertain_fields = proc.get("uncertain_fields", [])
    if uncertain_fields:
        data_status = "DATA_UNCERTAIN"
    elif missing:
        data_status = "DATA_MISSING"
    else:
        data_status = "DATA_PRESENT"
    flags = set(rec["flags"])
    model = proc.get("model_applicability", {}) or {}
    forbidden_present = [f for f in model.get("requires_flags_absent", []) if f in flags]
    qualifiers = [
        {"flag": f, "note": note}
        for f, note in (model.get("flag_qualifiers", {}) or {}).items()
        if f in flags
    ]
    reps = proc.get("representations", [])
    target_reps = [representation] if representation else reps
    envs = [environment] if environment else list(proc.get("implementations", {}).keys())
    blockers = [issue_map[i] for i in proc.get("blocker_issue_ids", []) if i in issue_map]
    combinations: list[dict[str, Any]] = []
    for rep in target_reps:
        rep_supported = rep in reps
        for env in envs:
            impl = (proc.get("implementations", {}) or {}).get(env)
            if impl is None:
                combinations.append(
                    {
                        "representation": rep,
                        "execution_environment": env,
                        "data_status": data_status,
                        "implementation_status": "NOT_IMPLEMENTED",
                        "verification_status": "NOT_PROVEN",
                        "availability": "BLOCKED",
                        "reasons": [f"execution_environment_not_defined: {env}"],
                        "missing_fields": missing,
                        "blockers": [
                            {"id": b["id"], "category": b["category"], "status": b["status"]}
                            for b in blockers
                        ],
                        "evidence_ids": [],
                        "historical_evidence_ids": proc.get("historical_evidence_ids", []),
                    }
                )
                continue
            reasons: list[str] = []
            impl_status = impl.get("status", "NOT_IMPLEMENTED")
            verification = impl.get("verification", "NOT_PROVEN") if impl_status == "IMPLEMENTED" else "NOT_PROVEN"
            if not rep_supported:
                reasons.append(f"representation_not_supported_for_process: {rep}")
            if data_status == "DATA_MISSING":
                reasons.append("missing_required_material_data: " + ", ".join(missing))
            if data_status == "DATA_UNCERTAIN":
                reasons.append("uncertain_required_material_data")
            if forbidden_present:
                reasons.append("material_flag_unsupported_by_model: " + ", ".join(forbidden_present))
            if impl_status != "IMPLEMENTED":
                reasons.append("algorithm_not_implemented_in_environment")
            if blockers:
                reasons.append("known_blocker: " + ", ".join(b["id"] for b in blockers))
            for q in qualifiers:
                reasons.append(f"qualifier_{q['flag']}: {q['note']}")
            if (
                not rep_supported
                or data_status == "DATA_MISSING"
                or forbidden_present
                or impl_status != "IMPLEMENTED"
                or blockers
            ):
                availability = "BLOCKED"
            elif verification == "NOT_PROVEN":
                availability = "CONDITIONALLY_AVAILABLE"
                reasons.append("algorithm_exists_but_not_verified")
            elif qualifiers:
                availability = "CONDITIONALLY_AVAILABLE"
            else:
                availability = "AVAILABLE"
            if verification == "NOT_PROVEN" and impl_status == "IMPLEMENTED":
                reasons.append("verification_not_proven")
            eids = impl.get("evidence_ids", [])
            combinations.append(
                {
                    "representation": rep,
                    "execution_environment": env,
                    "data_status": data_status,
                    "implementation_status": impl_status,
                    "verification_status": verification,
                    "availability": availability,
                    "verification_scope": impl.get("verification_scope"),
                    "reasons": reasons,
                    "missing_fields": missing,
                    "required_fields": required,
                    "blockers": [
                        {
                            "id": b["id"],
                            "category": b["category"],
                            "status": b["status"],
                            "title": b["title"],
                        }
                        for b in blockers
                    ],
                    "evidence_ids": eids,
                    "evidence_refs": _evidence_refs(eids, ev_map),
                    "historical_evidence_ids": proc.get("historical_evidence_ids", []),
                    "historical_evidence_refs": _evidence_refs(
                        proc.get("historical_evidence_ids", []), ev_map
                    ),
                    "applicable_contracts": proc.get("applicable_contracts", []),
                }
            )
    return {
        "process_id": proc["id"],
        "name": proc["name"],
        "description": proc["description"],
        "required_fields": required,
        "missing_fields": missing,
        "data_status": data_status,
        "qualifiers": qualifiers,
        "forbidden_flags_present": forbidden_present,
        "supported_representations": reps,
        "applicable_contracts": proc.get("applicable_contracts", []),
        "next_gates": proc.get("open_gates", []),
        "combinations": combinations,
    }


def material_capabilities(
    material_id: str,
    *,
    process: str | None = None,
    representation: str | None = None,
    execution_environment: str | None = None,
) -> dict[str, Any]:
    catalog = get_catalog()
    rec = catalog.get(material_id)
    if rec is None:
        raise SpfError("MATERIAL_NOT_FOUND", f"material not found: {material_id}")
    procs = processes_data()
    environments = procs.get("environments", {})
    if execution_environment is not None and execution_environment not in environments:
        raise SpfError(
            "ENVIRONMENT_NOT_FOUND",
            f"unknown execution environment: {execution_environment}",
            {"available_environments": sorted(environments.keys())},
        )
    process_defs = procs.get("processes", [])
    if process is not None:
        process_defs = [p for p in process_defs if p["id"] == process]
        if not process_defs:
            raise SpfError(
                "PROCESS_NOT_FOUND",
                f"unknown process: {process}",
                {"available_processes": [p["id"] for p in procs.get("processes", [])]},
            )
    ev_map = _evidence_map()
    issue_map = _issue_map()
    result_processes = [
        _process_capability(
            rec,
            p,
            representation=representation,
            environment=execution_environment,
            ev_map=ev_map,
            issue_map=issue_map,
            procs=procs,
        )
        for p in process_defs
    ]
    return {
        "status": "OK",
        "material": {
            "id": rec["id"],
            "name": rec["name"],
            "category": rec["category"],
            "phystype": rec["phystype"],
            "flags": rec["flags"],
            "missing_parameters": rec["missing_parameters"],
        },
        "catalog": {
            "source_commit": catalog.metadata["source_commit"],
            "source_path": catalog.metadata["source_path"],
            "sha256": catalog.metadata["sha256"],
        },
        "status_dimensions": {
            "data_status": ["DATA_PRESENT", "DATA_MISSING", "DATA_UNCERTAIN"],
            "implementation_status": ["IMPLEMENTED", "NOT_IMPLEMENTED"],
            "verification_status": [
                "CORE_VERIFIED",
                "INTEGRATION_VERIFIED",
                "RUNTIME_VERIFIED",
                "NOT_PROVEN",
            ],
            "availability": ["AVAILABLE", "BLOCKED", "CONDITIONALLY_AVAILABLE"],
            "note": "Independent dimensions; never collapse into one linear scale.",
        },
        "representations": procs.get("representations", {}),
        "execution_environments": environments,
        "process_count": len(result_processes),
        "processes": result_processes,
    }


_THERMAL_PROCESSES = {
    "thermal_single_phase_heating",
    "thermal_phase_transition_fusion",
    "thermal_phase_transition_boiling",
}


def validate_operation(
    *,
    material_id: str,
    process: str,
    initial_state: dict[str, Any] | None,
    representation: str | None = None,
    execution_environment: str | None = None,
) -> dict[str, Any]:
    """Validate an operation proposal without fabricating PASS.

    Returns status VALID only after static eligibility checks AND, for the
    thermal processes with complete initial state, a real C++ calculation and
    independent oracle agreement. Otherwise NOT_IMPLEMENTED / BLOCKED /
    CONDITIONAL / INVALID_INPUT with reasons.
    """
    initial_state = initial_state or {}
    catalog = get_catalog()
    rec = catalog.get(material_id)
    if rec is None:
        return {
            "status": "INVALID_INPUT",
            "valid": False,
            "reasons": [f"MATERIAL_NOT_FOUND: {material_id}"],
        }
    procs = processes_data()
    process_ids = [p["id"] for p in procs.get("processes", [])]
    if process not in process_ids:
        return {
            "status": "NOT_IMPLEMENTED",
            "valid": False,
            "reasons": [f"PROCESS_UNKNOWN_OR_VALIDATION_NOT_IMPLEMENTED: {process}"],
            "available_processes": process_ids,
        }
    if execution_environment is None:
        execution_environment = "spf_core_cpp"
    if execution_environment not in procs.get("environments", {}):
        return {
            "status": "INVALID_INPUT",
            "valid": False,
            "reasons": [f"ENVIRONMENT_UNKNOWN: {execution_environment}"],
            "available_environments": sorted(procs.get("environments", {}).keys()),
        }
    if representation is None:
        pdef = next(p for p in procs["processes"] if p["id"] == process)
        representation = pdef.get("representations", [None])[0]
    try:
        caps = material_capabilities(
            rec["id"],
            process=process,
            representation=representation,
            execution_environment=execution_environment,
        )
    except SpfError as exc:
        return {"status": "INVALID_INPUT", "valid": False, "reasons": [exc.message]}
    proc_cap = caps["processes"][0]
    combo = next(
        (
            c
            for c in proc_cap["combinations"]
            if c["execution_environment"] == execution_environment
        ),
        proc_cap["combinations"][0],
    )
    reasons = list(combo["reasons"])
    checks: list[dict[str, Any]] = []
    checks.append(
        {
            "name": "material_data",
            "pass": combo["data_status"] == "DATA_PRESENT",
            "status": combo["data_status"],
            "missing_fields": combo["missing_fields"],
        }
    )
    checks.append(
        {
            "name": "representation_support",
            "pass": representation in proc_cap["supported_representations"],
            "representation": representation,
        }
    )
    checks.append(
        {
            "name": "implementation_available",
            "pass": combo["implementation_status"] == "IMPLEMENTED",
            "status": combo["implementation_status"],
            "environment": execution_environment,
        }
    )
    checks.append(
        {
            "name": "availability",
            "pass": combo["availability"] == "AVAILABLE",
            "status": combo["availability"],
        }
    )
    # initial state numeric validation
    mass = initial_state.get("mass_kg")
    t0 = initial_state.get("temperature_K")
    heat = initial_state.get("heat_energy_J")
    state_checks_ok = True
    if mass is not None:
        try:
            ok = float(mass) > 0.0
        except (TypeError, ValueError):
            ok = False
        checks.append({"name": "mass_kg_positive", "pass": ok, "value": mass})
        state_checks_ok = state_checks_ok and ok
    if t0 is not None:
        try:
            ok = float(t0) >= 0.0
        except (TypeError, ValueError):
            ok = False
        checks.append({"name": "temperature_K_nonnegative", "pass": ok, "value": t0})
        state_checks_ok = state_checks_ok and ok
    if not state_checks_ok:
        return {
            "status": "INVALID_INPUT",
            "valid": False,
            "reasons": ["invalid initial_state numeric values"],
            "checks": checks,
            "capability": combo,
            "applicable_contracts": proc_cap["applicable_contracts"],
        }
    contracts = contracts_data()["contracts"]
    contract_summaries = [
        {
            "id": cid,
            "status": contracts.get(cid, {}).get("status"),
            "statement": contracts.get(cid, {}).get("statement"),
        }
        for cid in proc_cap["applicable_contracts"]
    ]
    base = {
        "material": {"id": rec["id"], "name": rec["name"], "category": rec["category"]},
        "process": process,
        "representation": representation,
        "execution_environment": execution_environment,
        "initial_state": initial_state,
        "checks": checks,
        "applicable_contracts": contract_summaries,
        "known_blockers": combo["blockers"],
        "evidence_refs": combo["evidence_refs"],
        "historical_evidence_refs": combo["historical_evidence_refs"],
    }
    if combo["implementation_status"] != "IMPLEMENTED":
        return {
            **base,
            "status": "NOT_IMPLEMENTED",
            "valid": False,
            "reasons": reasons or ["operation implementation not present in SPF"],
        }
    if combo["availability"] == "BLOCKED":
        return {**base, "status": "BLOCKED", "valid": False, "reasons": reasons}
    # Only thermal adapted processes have an execution validator backend.
    if process not in _THERMAL_PROCESSES:
        return {
            **base,
            "status": "NOT_IMPLEMENTED",
            "valid": False,
            "reasons": ["validation backend not implemented for this process"],
        }
    if mass is None or t0 is None or heat is None:
        return {
            **base,
            "status": "CONDITIONAL",
            "valid": False,
            "reasons": [
                "INSUFFICIENT_INITIAL_STATE: provide mass_kg, temperature_K and heat_energy_J for outcome validation"
            ] + reasons,
        }
    if execution_environment == "unreal_runtime":
        return {
            **base,
            "status": "NOT_IMPLEMENTED",
            "valid": False,
            "reasons": [
                "VALIDATION_BACKEND_NOT_AVAILABLE_FROM_MCP_FOR_UNREAL_RUNTIME: UE native parity is verified separately by SangiusPhysics.ThermalBridge.Parity automation; MCP must not substitute standalone core execution for UE runtime validation"
            ],
        }
    from .experiments import run_thermal

    try:
        run = run_thermal(rec["id"], mass, t0, heat, verify_oracle=True)
    except SpfError as exc:
        return {
            **base,
            "status": "NOT_IMPLEMENTED",
            "valid": False,
            "reasons": [f"backend_unavailable_or_error: {exc.code}: {exc.message}"],
        }
    res = run["result"]
    outcome_ok = bool(run["verified"])
    checks.append(
        {
            "name": "core_energy_conservation",
            "pass": bool(res["energy_balance"]["energy_conserved"]),
            "residual_J": res["energy_balance"]["residual_J"],
        }
    )
    checks.append(
        {
            "name": "independent_oracle_agreement",
            "pass": bool(run["oracle_check"]["pass"]),
            "errors": run["oracle_check"]["errors"],
        }
    )
    status = "VALID"
    valid = outcome_ok
    extra_reasons: list[str] = []
    transition = res.get("transition", {})
    sa = res.get("state_after", {})
    if process == "thermal_single_phase_heating" and transition.get("crossed_phase_boundary"):
        status = "CONDITIONAL"
        valid = False
        extra_reasons.append(
            "PHASE_BOUNDARY_CROSSED: requested energy changes phase/latent state; use phase_transition process or confirm intent"
        )
    if process == "thermal_phase_transition_fusion" and sa.get("phase") == "Gas":
        status = "CONDITIONAL"
        valid = False
        extra_reasons.append(
            "ENERGY_ENTERED_GAS/BOILING_REGION: fusion process also crossed beyond liquid region"
        )
    if process == "thermal_phase_transition_boiling":
        tm = res.get("profile", {}).get("t_boil_K", 0.0)
        if not tm or tm <= 0.0:
            status = "BLOCKED"
            valid = False
            extra_reasons.append("NO_BOILING_ANCHOR: t_boil<=0 for material")
        elif sa.get("phase") == "Liquid" and abs(sa.get("temperature_K", 0.0) - tm) <= 0.01:
            # On boiling plateau; require positive energy to demonstrate plateau entry
            if float(heat) <= 0.0:
                status = "CONDITIONAL"
                valid = False
                extra_reasons.append("NO_ENERGY_INPUT: cannot confirm boiling plateau with heat<=0")
        elif sa.get("phase") != "Gas":
            status = "CONDITIONAL"
            valid = False
            extra_reasons.append("RESULT_NOT_ON_BOILING_PLATEAU_OR_GAS")
    if combo["availability"] == "CONDITIONALLY_AVAILABLE":
        status = "CONDITIONAL" if status == "VALID" else status
        valid = False
        extra_reasons.append("CAPABILITY_CONDITIONAL: see qualifiers/reasons")
    return {
        **base,
        "status": status,
        "valid": bool(valid and status == "VALID"),
        "reasons": reasons + extra_reasons,
        "predicted_state": {
            "before": res.get("state_before"),
            "after": res.get("state_after"),
            "transition": transition,
        },
        "energy_balance": res.get("energy_balance"),
        "oracle_check": {
            "pass": run["oracle_check"]["pass"],
            "errors": run["oracle_check"]["errors"],
            "tolerances": run["oracle_check"]["tolerances"],
        },
        "diagnostics": {
            "warnings": res.get("warnings", []),
            "algorithm": res.get("algorithm"),
            "provenance": res.get("provenance"),
        },
    }
