"""Fail-closed aggregator for MASTER-REMEDIATION-2 (F-AUD-01)."""
from __future__ import annotations

from .common import is_finite_value, SCHEMA
from .registry import REQUIRED_GATES, SPEC_VERSION, SCHEMA_VERSION

ALLOWED_MUTATION_FAILURE_KINDS = {
    "check_failed", "invariant_violation", "oracle_mismatch", "postcondition_failed"
}
FORBIDDEN_MUTATION_FAILURE_KINDS = {
    "syntax_error", "import_error", "crash", "traceback", "parse_error"
}


def _validate_check(gate_id, chk, req_ids, errors, criteria_failures, seen):
    if not isinstance(chk, dict):
        errors.append(f"{gate_id}: malformed check entry (not dict)")
        return
    cid = chk.get("id")
    if not isinstance(cid, str) or not cid:
        errors.append(f"{gate_id}: malformed check missing id")
        return
    if cid in seen:
        errors.append(f"{gate_id}: duplicate check id {cid}")
        return
    seen.add(cid)
    for field in ("name", "oracle", "expected", "actual", "passed", "executed"):
        if field not in chk:
            errors.append(f"{gate_id}/{cid}: malformed missing field {field}")
            return
    if not isinstance(chk["passed"], bool):
        errors.append(f"{gate_id}/{cid}: malformed passed not bool")
        return
    if chk["executed"] is not True:
        errors.append(f"{gate_id}/{cid}: skipped/not executed mandatory check")
        return
    if not isinstance(chk["oracle"], str) or not chk["oracle"].strip():
        errors.append(f"{gate_id}/{cid}: missing oracle provenance")
    if chk.get("literal") is True:
        errors.append(f"{gate_id}/{cid}: forbidden literal-True check")
    if not is_finite_value(chk["expected"]) or not is_finite_value(chk["actual"]):
        errors.append(f"{gate_id}/{cid}: NaN/Inf in check values")
    if "timeout" in chk and chk["timeout"]:
        errors.append(f"{gate_id}/{cid}: timeout")
    if not chk["passed"]:
        criteria_failures.append(f"{gate_id}/{cid}")


def _validate_mutation(gate_id, mut, errors, criteria_failures, invalid, seen):
    if not isinstance(mut, dict):
        errors.append(f"{gate_id}: malformed mutation entry (not dict)")
        return
    mid = mut.get("id")
    if not isinstance(mid, str) or not mid:
        errors.append(f"{gate_id}: malformed mutation missing id")
        return
    if mid in seen:
        errors.append(f"{gate_id}: duplicate mutation id {mid}")
        return
    seen.add(mid)
    for field in ("target", "applied", "killed", "executed", "failure_kind", "reason"):
        if field not in mut:
            errors.append(f"{gate_id}/{mid}: malformed mutation missing {field}")
            return
    if not isinstance(mut["applied"], bool) or not isinstance(mut["killed"], bool):
        errors.append(f"{gate_id}/{mid}: malformed mutation bool fields")
        return
    if mut["executed"] is not True:
        errors.append(f"{gate_id}/{mid}: mutation not executed")
        invalid.append(mid)
        return
    fk = str(mut.get("failure_kind", ""))
    if fk in FORBIDDEN_MUTATION_FAILURE_KINDS:
        errors.append(f"{gate_id}/{mid}: invalid mutant failure kind {fk}")
        invalid.append(mid)
        return
    if fk not in ALLOWED_MUTATION_FAILURE_KINDS:
        errors.append(f"{gate_id}/{mid}: unrecognized mutation failure kind {fk}")
        invalid.append(mid)
        return
    if mut["applied"] is not True:
        errors.append(f"{gate_id}/{mid}: invalid mutant (branch not applied)")
        invalid.append(mid)
        return
    if mut["killed"] is not True:
        errors.append(f"{gate_id}/{mid}: survived mutant")
        criteria_failures.append(f"{gate_id}/{mid}")
        return
    if not mut.get("reason"):
        errors.append(f"{gate_id}/{mid}: missing kill reason")


def aggregate(results, expected_run_id, expected_spec_version=SPEC_VERSION,
              expected_schema=SCHEMA_VERSION):
    errors = []
    criteria_failures = []
    invalid_mutants = []
    gates = {}
    if not isinstance(results, list):
        return {"overall": "FAIL", "exit_code": 1, "harness_execution_status": "FAIL",
                "physical_verdict": "FAIL", "errors": ["malformed results: not list"],
                "criteria_failures": [], "gates": {}}
    for r in results:
        if not isinstance(r, dict):
            errors.append("malformed gate result (not dict)")
            continue
        gid = r.get("gate_id")
        if not isinstance(gid, str) or gid not in REQUIRED_GATES:
            errors.append(f"unknown/malformed gate_id {gid!r}")
            continue
        if gid in gates:
            errors.append(f"duplicate gate id {gid}")
            continue
        gates[gid] = r
        if r.get("schema") != expected_schema:
            errors.append(f"{gid}: stale/malformed schema {r.get('schema')!r}")
        if r.get("run_id") != expected_run_id:
            errors.append(f"{gid}: stale result run_id {r.get('run_id')!r} != {expected_run_id!r}")
        if r.get("spec_version") != expected_spec_version:
            errors.append(f"{gid}: stale spec_version {r.get('spec_version')!r}")
        estatus = r.get("execution_status")
        if estatus != "OK":
            errors.append(f"{gid}: gate execution_status={estatus!r} (mandatory not completed)")
        if r.get("timeout") or estatus == "TIMEOUT":
            errors.append(f"{gid}: timeout")
        if not isinstance(r.get("errors", []), list):
            errors.append(f"{gid}: malformed errors not list")
        elif r.get("errors"):
            errors.append(f"{gid}: gate errors present: {r.get('errors')[:3]}")
        req = REQUIRED_GATES[gid]
        checks = r.get("checks")
        if not isinstance(checks, list):
            errors.append(f"{gid}: malformed checks not list")
            checks = []
        muts = r.get("mutations")
        if not isinstance(muts, list):
            errors.append(f"{gid}: malformed mutations not list")
            muts = []
        seen_chk = set()
        for chk in checks:
            _validate_check(gid, chk, req["required_checks"], errors, criteria_failures, seen_chk)
        for cid in req["required_checks"]:
            if cid not in seen_chk:
                errors.append(f"{gid}: missing mandatory check {cid}")
        seen_mut = set()
        for m in muts:
            _validate_mutation(gid, m, errors, criteria_failures, invalid_mutants, seen_mut)
        for mid in req["required_mutations"]:
            if mid not in seen_mut:
                errors.append(f"{gid}: missing mandatory mutation {mid}")
        pv = r.get("physical_verdict")
        if pv not in ("PASS", "FAIL", "PARTIAL", "OPEN", "OWNER_DECISION_REQUIRED",
                      "BLOCKED", "NOT_RUN"):
            errors.append(f"{gid}: malformed physical_verdict {pv!r}")
        elif pv != "PASS":
            criteria_failures.append(f"{gid}:physical_verdict={pv}")
    for gid, req in REQUIRED_GATES.items():
        if gid not in gates:
            errors.append(f"missing mandatory gate {gid}")
    # dependency check
    for gid, r in gates.items():
        dep_ok = True
        for d in REQUIRED_GATES[gid]["dependencies"]:
            dr = gates.get(d)
            if not dr or dr.get("execution_status") != "OK" or dr.get("physical_verdict") != "PASS":
                dep_ok = False
                if dr and dr.get("physical_verdict") != "PASS":
                    criteria_failures.append(f"{gid}: dependency {d} not PASS")
                elif not dr:
                    errors.append(f"{gid}: missing dependency {d}")
        r["_dependencies_ok"] = dep_ok
    validation_ok = len(errors) == 0
    criteria_ok = len(criteria_failures) == 0
    overall = "PASS" if (validation_ok and criteria_ok) else "FAIL"
    physical = "PASS"
    if any((gates.get(g, {}).get("physical_verdict") in ("FAIL", "PARTIAL", "OPEN", "OWNER_DECISION_REQUIRED", "BLOCKED", "NOT_RUN"))
           for g in REQUIRED_GATES):
        physical = "PARTIAL"
    if not validation_ok and not gates:
        physical = "FAIL"
    return {
        "overall": overall,
        "exit_code": 0 if overall == "PASS" else 1,
        "harness_execution_status": "PASS" if validation_ok else "FAIL",
        "physical_verdict": physical,
        "criteria_status": "PASS" if criteria_ok else "FAIL",
        "errors": errors,
        "criteria_failures": criteria_failures,
        "invalid_mutants": invalid_mutants,
        "gates": {k: {"execution_status": v.get("execution_status"),
                      "physical_verdict": v.get("physical_verdict"),
                      "checks": len(v.get("checks", [])),
                      "mutations": len(v.get("mutations", []))}
                  for k, v in sorted(gates.items())},
    }
