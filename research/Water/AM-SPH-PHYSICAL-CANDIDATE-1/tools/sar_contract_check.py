"""SAR-AM read-only telemetry + budget proposal contract v1 tests (proposal only)."""
from __future__ import annotations
import argparse, copy, json, os, math
import jsonschema

HERE = os.path.dirname(os.path.abspath(__file__))
CONTRACT_DIR = os.path.normpath(os.path.join(HERE, "..", "contracts"))
SCHEMA_PATH = os.path.join(CONTRACT_DIR, "sar_am_telemetry_budget.v1.schema.json")
FIXTURE_PATH = os.path.join(CONTRACT_DIR, "sar_am_fixtures.json")


def epoch(ep=1, gen=1, rev=1):
    return {"epoch": ep, "generation": gen, "state_revision": rev,
            "material_revision": "water.catalog_v1:7fafe21522f0290a7088177a547a04e612b2ffce5cae31b6fba5e6bfcf82eec9",
            "solver_revision": "am_sph_candidate.v1"}


def resource(kind, unit, status, env, value, conf, age):
    return {"kind": kind, "unit": unit, "status": status, "environment": env,
            "value": value, "confidence": conf, "sample_age_s": age}


def telemetry():
    return {
        "contract_version": "sar-am-telemetry-budget.v1", "provider": "AM_WATER",
        "authority": {"physical_authority": "AM_SPF", "budget_authority": "SAR",
                      "automatic_actuator": False, "actuator_grant": "NONE_IN_THIS_GATE"},
        "epoch": epoch(),
        "telemetry": {
            "cfl_state": {"safety_factor": 0.8, "acoustic_coeff": 0.4, "advective_coeff": 0.4,
                          "viscous_coeff": 0.125, "accel_coeff": 0.25, "max_substeps": 4096,
                          "max_pair_visits": 0, "read_only": True},
            "caps": {"active_cap_local": 512, "active_cap_global": 4096,
                     "hard_particle_limit": 4096, "read_only_physical_cap": True},
            "governor": {"frame_budget_ms": 33.3, "calm_p95_ms": 28.0, "levels": 4,
                         "cap_scales": [1.0, 0.5, 0.25], "eval_interval_s": 0.25},
            "counters": {"grains": 27, "substeps": 1, "pair_visits": 1755, "cfl_refusals": 0,
                         "work_exhausted": 0},
            "resource_vector": [
                resource("MEMORY", "MB", "MEASURED_STANDALONE", "STANDALONE", 12.5, 1.0, 0.0),
                resource("CPU_TIME", "ms", "MEASURED_STANDALONE", "STANDALONE", 0.2, 0.9, 0.0),
                resource("GPU_TIME", "ms", "NOT_MEASURED", "UE_RUNTIME", None, None, None),
                resource("IO", "MB", "NOT_APPLICABLE", "UNKNOWN", None, None, None),
                resource("WORK_UNITS", "pair_visits", "MEASURED_STANDALONE", "STANDALONE", 1755, 1.0, 0.0),
            ],
        },
    }


def proposal(**over):
    p = {"proposal_id": "prop-1", "epoch": epoch(),
         "locality": {"world_id": "TerraLab", "zone_id": "lake_01", "body_id": "lake_01_water"},
         "requested_level": 1,
         "soft_target": {"kind": "MEMORY", "unit": "MB", "value_mb": 8.0, "is_hard_limit": False},
         "cfl_override": False, "physical_caps_modified": False, "protected_support_released": False,
         "automatic_actuator": False, "actuator_grant": "NONE_IN_THIS_GATE", "decision": "REQUESTED"}
    p.update(over)
    return p


def semantic_errors(s):
    errs = []
    for r in s["telemetry"]["resource_vector"]:
        measured = r["status"] in ("MEASURED_STANDALONE", "MEASURED_UE")
        if measured:
            if r["value"] is None or not isinstance(r["value"], (int, float)) or not math.isfinite(r["value"]) or r["value"] < 0:
                errs.append("MEASURED_REQUIRES_FINITE_NONNEGATIVE_VALUE")
            if r["confidence"] is None or not isinstance(r["confidence"], (int, float)):
                errs.append("MEASURED_REQUIRES_CONFIDENCE")
            if r["sample_age_s"] is None:
                errs.append("MEASURED_REQUIRES_SAMPLE_AGE")
        else:
            if r["value"] is not None or r["confidence"] is not None or r["sample_age_s"] is not None:
                errs.append("NON_MEASURED_REQUIRES_NULL_VALUE_CONFIDENCE_AGE")
    if s["authority"]["actuator_grant"] != "NONE_IN_THIS_GATE" or s["authority"]["automatic_actuator"]:
        errs.append("ACTUATOR_FORBIDDEN")
    return errs


def validate_proposal_model(prop, current_epoch):
    if prop["proposal_id"] in current_epoch["seen"]:
        return {"status": "REFUSED", "code": "DUPLICATE_PROPOSAL_ID"}
    if (prop["epoch"]["epoch"] != current_epoch["epoch"] or
            prop["epoch"]["generation"] != current_epoch["generation"] or
            prop["epoch"]["state_revision"] < current_epoch["state_revision"]):
        return {"status": "REFUSED", "code": "STALE_EPOCH"}
    if prop["cfl_override"] or prop["physical_caps_modified"] or prop["protected_support_released"]:
        return {"status": "REFUSED", "code": "CFL_OR_PHYSICAL_OVERRIDE_FORBIDDEN"}
    if prop["automatic_actuator"] or prop["actuator_grant"] != "NONE_IN_THIS_GATE":
        return {"status": "REFUSED", "code": "ACTUATOR_FORBIDDEN"}
    if prop["requested_level"] < 0 or prop["requested_level"] > 3:
        return {"status": "REFUSED", "code": "INVALID_GOVERNOR_LEVEL"}
    if prop["soft_target"]["kind"] != "MEMORY" or prop["soft_target"]["unit"] != "MB" or prop["soft_target"]["is_hard_limit"]:
        return {"status": "REFUSED", "code": "UNSUPPORTED_BUDGET_DIMENSION_OR_HARD_LIMIT"}
    current_epoch["seen"].add(prop["proposal_id"])
    return {"status": "SHADOW_ACCEPTED", "mapped_governor_level": prop["requested_level"],
            "physical_caps_modified": False, "cfl_override": False,
            "actuator_grant": "NONE_IN_THIS_GATE", "automatic_actuator": False,
            "note": "proposal advisory only; actual step dt/caps remain AM/CFL/SimLoadGovernor authority"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--write-fixtures", action="store_true")
    args = ap.parse_args()
    schema = json.load(open(SCHEMA_PATH, encoding="utf-8"))
    validator = jsonschema.Draft202012Validator(schema)
    tel = telemetry()
    props = {
        "valid_level1": proposal(),
        "stale_epoch": proposal(proposal_id="prop-stale", epoch=epoch(ep=0, gen=1, rev=1)),
        "cfl_override_true": proposal(proposal_id="prop-cfl", cfl_override=True),
        "actuator_true": proposal(proposal_id="prop-act", automatic_actuator=True),
        "caps_modified_true": proposal(proposal_id="prop-caps", physical_caps_modified=True),
        "level_4": proposal(proposal_id="prop-l4", requested_level=4),
        "hard_limit_true": proposal(proposal_id="prop-hard", soft_target={"kind": "MEMORY", "unit": "MB", "value_mb": 8.0, "is_hard_limit": True}),
        "cpu_dimension": proposal(proposal_id="prop-cpu", soft_target={"kind": "CPU_TIME", "unit": "ms", "value_mb": 8.0, "is_hard_limit": False}),
    }
    fx = {"telemetry": tel, "proposals": props}
    if args.write_fixtures:
        open(FIXTURE_PATH, "w", encoding="utf-8").write(json.dumps(fx, indent=2))
    tests = {}
    def rec(name, cond, detail=None):
        tests[name] = {"pass": bool(cond), "detail": detail}; return cond
    ok = True
    tel_errs = sorted(e.message for e in validator.iter_errors(tel)); sem = semantic_errors(tel)
    ok &= rec("valid_telemetry_schema_semantic", not tel_errs and not sem, {"schema": tel_errs, "semantic": sem})
    tel_with_prop = copy.deepcopy(tel); tel_with_prop["proposal"] = props["valid_level1"]
    prop_schema_errs = sorted(e.message for e in validator.iter_errors(tel_with_prop))
    ok &= rec("valid_proposal_embedded_schema", not prop_schema_errs, {"schema": prop_schema_errs})
    bad_tel = copy.deepcopy(tel)
    bad_tel["telemetry"]["resource_vector"][2]["status"] = "NOT_MEASURED_UE"  # legacy defect value
    errs = [e.message for e in validator.iter_errors(bad_tel)]
    ok &= rec("legacy_NOT_MEASURED_UE_rejected", len(errs) > 0, {"schema_errors": len(errs)})
    bad_tel2 = copy.deepcopy(tel)
    bad_tel2["telemetry"]["resource_vector"][2]["value"] = 0.0  # NOT_MEASURED with non-null
    sem2 = semantic_errors(bad_tel2)
    ok &= rec("not_measured_nonnull_rejected", sem2 == ["NON_MEASURED_REQUIRES_NULL_VALUE_CONFIDENCE_AGE"], sem2)
    bad_tel3 = copy.deepcopy(tel)
    bad_tel3["telemetry"]["resource_vector"][0]["value"] = None
    sem3 = semantic_errors(bad_tel3)
    ok &= rec("measured_null_value_rejected", "MEASURED_REQUIRES_FINITE_NONNEGATIVE_VALUE" in sem3, sem3)
    # proposal schema/semantic model
    model = {"epoch": 1, "generation": 1, "state_revision": 1, "seen": set()}
    v = validate_proposal_model(props["valid_level1"], model)
    ok &= rec("valid_proposal_shadow_accepted", v["status"] == "SHADOW_ACCEPTED" and v["mapped_governor_level"] == 1 and not v["physical_caps_modified"], v)
    dup = validate_proposal_model(props["valid_level1"], model)
    ok &= rec("duplicate_proposal_id_idempotent_refused", dup["code"] == "DUPLICATE_PROPOSAL_ID", dup)
    r = validate_proposal_model(props["stale_epoch"], model); ok &= rec("stale_epoch_refused", r["code"] == "STALE_EPOCH", r)
    for key, expected in [("cfl_override_true", None), ("actuator_true", None), ("caps_modified_true", None),
                          ("level_4", None), ("hard_limit_true", None), ("cpu_dimension", None)]:
        root_with_prop = copy.deepcopy(tel); root_with_prop["proposal"] = props[key]
        schema_errs = [e.message for e in validator.iter_errors(root_with_prop)]
        model_r = validate_proposal_model(props[key], model)
        # schema validates embedded proposal (closed fields/constraints); semantic model also refuses
        ok &= rec(f"invalid_{key}", len(schema_errs) > 0, {"schema_errors": len(schema_errs), "model": model_r})
    r_level3 = validate_proposal_model(proposal(proposal_id="prop-l3", requested_level=3), model)
    ok &= rec("level3_maps_existing_governor", r_level3["status"] == "SHADOW_ACCEPTED" and r_level3["mapped_governor_level"] == 3, r_level3)
    out = {"gate": "AM-SPH-PHYSICAL-CANDIDATE-1/SAR-CONTRACT", "classification": "CONTRACT_PROPOSAL_ONLY",
           "schema": "contracts/sar_am_telemetry_budget.v1.schema.json", "tests": tests, "all_pass": bool(ok)}
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps({"all_pass": bool(ok), "failed": [k for k, v in tests.items() if not v["pass"]]}, indent=2))
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
