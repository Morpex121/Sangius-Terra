"""Gate F: subsystem contracts authority/status verification + state-transfer transaction candidate tests."""
from __future__ import annotations

import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent
sys.path.insert(0, str(HERE))
import matter_core as mc

EXT = {
    "SPF": pathlib.Path("C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework"),
    "SAR": pathlib.Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime"),
    "AM": pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE"),
    "ARS": pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-ARS-02"),
    "SMS": pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-SMS-RD1-RD2-REMEDIATION-1"),
    "WGS": pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-WGS"),
    "WMS": pathlib.Path("C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2"),
}


def rd(p: pathlib.Path) -> str:
    return p.read_text(encoding="utf-8", errors="replace") if p.exists() else ""


def run_gate_f() -> dict:
    out = {"gate": "F", "criteria": {}, "contracts": {}, "transaction_tests": {}}

    # ---- contract/version/status verification from pinned handoff docs (read-only) ----
    spf_sep = rd(EXT["SPF"] / "SPF-MATTER-SEPARATION-1.md")
    spf_state = rd(EXT["SPF"] / "SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1.md")
    am_free = rd(EXT["AM"] / "Game/docs/AM-SPH-FINAL-INTEGRATION-FREEZE-1/REPORT.md")
    ars_rep = rd(EXT["ARS"] / "Game/docs/ars/ARS-INTEGRATION-READY/REPORT.md")
    sms_rep = rd(EXT["SMS"] / "Game/docs/SMS-RD1-RD2-REMEDIATION-1/REPORT.md")
    wgs_rep = rd(EXT["WGS"] / "Game/docs/WGS-INTEGRATION-READY-1/REPORT.md")
    wms_rep = rd(EXT["WMS"] / "docs/WMS/WMS-INTEGRATION-READY-1/REPORT.md")
    sar_status = rd(EXT["SAR"] / "SAR-STATUS.md")
    contracts = {
        "SPF": {"pin": "f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8", "role": "properties/laws within real contract; reference only",
                "status_markers": {
                    "matter_separation_reference_verified": "MATTER_SEPARATION_REFERENCE = VERIFIED" in spf_sep,
                    "production_integration_off": "PRODUCTION_INTEGRATION = NOT_STARTED_OFF" in spf_sep,
                    "native_stateful_facade_scoped": "NATIVE_STATEFUL_FACADE=VERIFIED_SCOPED" in spf_state,
                    "no_ue_production_claim": "no production/UE/Game/SAR integration" in spf_state or "PRODUCTION_INTEGRATION=NOT_STARTED_OFF" in spf_state,
                }},
        "AM": {"pin": "de40b0c4aa66c237bbd8961d499fc17f162c620d", "role": "computational owner candidate only after verification; SPH stepping OFF",
               "status_markers": {
                   "frozen_with_open_blockers": "AM_SPH_FROZEN_FOR_CENTRAL_INTEGRATION_WITH_OPEN_BLOCKERS" in am_free,
                   "production_sph_stepping_off": "production SPH stepping **OFF**" in am_free or "production SPH stepping OFF" in am_free or "production SPH stepping\n**OFF**" in am_free,
                   "not_production_acceptance": "не production acceptance" in am_free or "not production acceptance" in am_free,
                   "mixed_resolution_unsupported": "MIXED_RESOLUTION_UNSUPPORTED" in am_free or "mixed-resolution" in am_free,
               }},
        "ARS": {"pin": "f7a0f5334cdf2386c60c95ef5162bf5f51074d6f", "role": "representation only, not physics source",
                "status_markers": {
                    "partial_lease_blocked": "ARS_INTEGRATION_PARTIAL_LEASE_BLOCKED" in ars_rep,
                    "frozen_with_open_blockers": "ARS_FROZEN_FOR_CENTRAL_INTEGRATION_WITH_OPEN_BLOCKERS" in ars_rep,
                    "external_contracts_not_verified": "external contracts NOT_VERIFIED" in ars_rep or "NOT_VERIFIED" in ars_rep,
                    "owner_visual_acceptance_pending": "owner visual acceptance PENDING" in ars_rep,
                    "no_production_source_changes": "no production source changes" in ars_rep,
                }},
        "SMS": {"pin": "0313e4ebf0d18251c3908dcce2105a9e6d46e231", "role": "structural matter remediation evidence; fracture objectivity open; solver not selected",
                "status_markers": {
                    "review_pending": "REVIEW_PENDING" in sms_rep,
                    "gate_b_fail": "| B физика разрушения | **FAIL** |" in sms_rep,
                    "gate_c_fail": "| C границы/термомеханика | **FAIL** |" in sms_rep,
                    "not_ue": "UE/GPU/RHI NOT_RUN" in sms_rep,
                }},
        "WGS": {"pin": "4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa", "role": "stable entity generation (TEST_ONLY offline candidate)",
                "status_markers": {
                    "candidate_ready_test_only": "WGS_INTEGRATION_CANDIDATE_READY" in wgs_rep and "TEST_ONLY" in wgs_rep,
                    "not_production_acceptance": "not production acceptance" in wgs_rep.replace("*", "").replace("\n", " "),
                    "not_independent_owner_acceptance": "not independent owner acceptance" in wgs_rep.replace("*", "").replace("\n", " "),
                }},
        "WMS": {"pin": "d46865db81fd4430a82ced03110fbd3233087123", "role": "persistence in confirmed scope only (not universal persistence)",
                "status_markers": {
                    "integration_ready_blocked": "WMS_INTEGRATION_READY_BLOCKED" in wms_rep,
                    "not_production_integration": "не production-интеграция" in wms_rep or "not production" in wms_rep,
                    "current_candidate_blocked_review": "WMS_01C_R3_BLOCKED_REVIEW" in wms_rep,
                }},
        "SAR": {"pin": "20b3162ca1ce0ee64bca16523cc376f42d8fab24", "role": "observe-only MEMORY/MB; not actuator",
               "status_markers": {
                   "schema_match_false": "SAR_SCHEMA_MATCH=false" in sar_status,
                   "actuator_none": "actuator_grant=NONE_IN_THIS_GATE" in sar_status,
                   "automatic_actuator_false": "automatic_actuator=false" in sar_status,
                   "memory_mb_only": "MEMORY/MB" in sar_status,
                   "local_not_independent": "NOT independent acceptance" in sar_status,
                   "no_runtime_physics_actuator": "no physics/actuator" in sar_status or "no runtime bridge, no physics/actuator" in sar_status,
               }},
    }
    for k, v in contracts.items():
        v["all_markers_true"] = all(v["status_markers"].values())
    out["contracts"] = contracts
    out["criteria"]["F1_all_subsystem_contract_markers_verified"] = all(v["all_markers_true"] for v in contracts.values())

    # ---- candidate state-transfer transaction tests (prototype semantics) ----
    def validate_envelope(env: dict, current: mc.MatterState) -> None:
        req = ["schema_version", "state_id", "revision", "owner", "units", "components"]
        for k in req:
            if k not in env:
                raise mc.MatterError("ENVELOPE_MISSING_FIELD", k)
        if env["schema_version"] != mc.SCHEMA_VERSION:
            raise mc.MatterError("UNSUPPORTED_SCHEMA_VERSION", str(env["schema_version"]))
        if env["state_id"] != current.state_id:
            raise mc.MatterError("STATE_ID_MISMATCH", env["state_id"])
        if env["revision"] < current.revision:
            raise mc.MatterError("REFUSED_STALE_REVISION", f"envelope {env['revision']} < current {current.revision}")
        if env["owner"] != "single_owner_mc_candidate":
            raise mc.MatterError("REFUSED_OWNER_MISMATCH", str(env["owner"]))
        if env["units"] != "SI":
            raise mc.MatterError("REFUSED_UNIT_MISMATCH", str(env["units"]))
        m = sum(float(c.get("mass_kg", 0.0)) for c in env["components"])
        if not (m > 0 and abs(m - env.get("mass_kg", m)) <= 1e-12 * max(1.0, m)):
            raise mc.MatterError("REFUSED_INVARIANT_MASS", f"m={m} envelope={env.get('mass_kg')}")
        for c in env["components"]:
            if c.get("source") not in ("approved", "legacy"):
                raise mc.MatterError("REFUSED_UNKNOWN_PROPERTY_SOURCE", str(c.get("source")))
            if not (float(c.get("specific_enthalpy_J_per_kg", -1)) >= 0):
                raise mc.MatterError("REFUSED_INVALID_ENTHALPY", str(c.get("specific_enthalpy_J_per_kg")))

    s = mc.MatterState.from_temperature("Water", 1.0, 293.0, state_id="mc:transfer")
    env_ok = {"schema_version": mc.SCHEMA_VERSION, "state_id": "mc:transfer", "revision": 0,
              "owner": "single_owner_mc_candidate", "units": "SI", "mass_kg": 1.0,
              "components": [c.canonical() for c in s.components]}
    try:
        validate_envelope(env_ok, s); ok_accept = True
    except mc.MatterError:
        ok_accept = False
    refuse = {}
    # stale revision
    e = json.loads(json.dumps(env_ok)); e["revision"] = -1
    try: validate_envelope(e, s); refuse["stale"] = False
    except mc.MatterError as ex: refuse["stale"] = ex.code == "REFUSED_STALE_REVISION"
    # wrong unit
    e = json.loads(json.dumps(env_ok)); e["units"] = "cm"
    try: validate_envelope(e, s); refuse["unit"] = False
    except mc.MatterError as ex: refuse["unit"] = ex.code == "REFUSED_UNIT_MISMATCH"
    # wrong owner
    e = json.loads(json.dumps(env_ok)); e["owner"] = "other_owner"
    try: validate_envelope(e, s); refuse["owner"] = False
    except mc.MatterError as ex: refuse["owner"] = ex.code == "REFUSED_OWNER_MISMATCH"
    # mass mismatch
    e = json.loads(json.dumps(env_ok)); e["mass_kg"] = 2.0
    try: validate_envelope(e, s); refuse["mass"] = False
    except mc.MatterError as ex: refuse["mass"] = ex.code == "REFUSED_INVARIANT_MASS"
    # wrong property source
    e = json.loads(json.dumps(env_ok)); e["components"][0]["source"] = "guess"
    try: validate_envelope(e, s); refuse["source"] = False
    except mc.MatterError as ex: refuse["source"] = ex.code == "REFUSED_UNKNOWN_PROPERTY_SOURCE"
    # unsupported schema
    e = json.loads(json.dumps(env_ok)); e["schema_version"] = "v0"
    try: validate_envelope(e, s); refuse["schema"] = False
    except mc.MatterError as ex: refuse["schema"] = ex.code == "UNSUPPORTED_SCHEMA_VERSION"
    # legacy adaptation: explicit unit conversion from UE cm/s -> SI, refused if unit unknown
    def adapt_legacy(rec: dict) -> dict:
        if rec.get("units") not in ("UE_CM",):
            raise mc.MatterError("UNSUPPORTED_LEGACY_UNITS", str(rec.get("units")))
        vel_m_s = [v * 0.01 for v in rec["linear_velocity_cm_s"]]
        return {"schema_version": mc.SCHEMA_VERSION, "state_id": rec["body_id"], "revision": rec["schema_revision"],
                "owner": "single_owner_mc_candidate", "units": "SI", "mass_kg": float(rec["mass_kg"]),
                "components": [{"material_id": rec["material_id"], "mass_kg": float(rec["mass_kg"]),
                                "specific_enthalpy_J_per_kg": mc.enthalpy_of_temperature(float(rec["temperature_K"]), mc.APPROVED_PROPERTIES[rec["material_id"]]),
                                "source": "approved", "damage": 0.0, "plastic_deformation": 0.0}],
                "linear_velocity_m_s": vel_m_s, "adapted_from": "legacy_ue_cm.v0"}
    legacy_rec = {"units": "UE_CM", "body_id": "mc:legacy", "schema_revision": 0, "mass_kg": 1.0, "material_id": "Water",
                  "temperature_K": 293.0, "linear_velocity_cm_s": [100.0, 0.0, 0.0]}
    adapted = adapt_legacy(legacy_rec)
    adapt_ok = adapted["linear_velocity_m_s"] == [1.0, 0.0, 0.0] and abs(adapted["components"][0]["specific_enthalpy_J_per_kg"] - mc.enthalpy_of_temperature(293.0, mc.APPROVED_PROPERTIES["Water"])) <= 1e-9
    try:
        adapt_legacy({"units": "UNKNOWN"}); adapt_refused = False
    except mc.MatterError as ex:
        adapt_refused = ex.code == "UNSUPPORTED_LEGACY_UNITS"
    # replay transaction: prepare/commit/replay state transfer envelope
    store = mc.StateStore()
    base = mc.MatterState.from_temperature("Water", 1.0, 293.0, state_id="mc:txfer")
    store.put_initial(base)
    store.prepare("tx-transfer-1", 0, {"op": "add_heat", "state_id": "mc:txfer", "Q_J": 4217.0 * 10.0, "source": "Cast"})
    c1 = store.commit("tx-transfer-1")
    j1 = store.states["mc:txfer"].to_json()
    store.prepare("tx-transfer-1", 0, {"op": "add_heat", "state_id": "mc:txfer", "Q_J": 4217.0 * 10.0, "source": "Cast"})
    c2 = store.commit("tx-transfer-1")
    replay_ok = c1["status"] == "COMMITTED" and c2["status"] == "NOOP_EXACT_REPLAY" and store.states["mc:txfer"].to_json() == j1
    # refused transfer leaves state untouched (stale revision)
    store.prepare("tx-transfer-stale", 0, {"op": "add_heat", "state_id": "mc:txfer", "Q_J": 1.0, "source": "Cast"})
    before = store.states["mc:txfer"].to_json()
    try:
        store.commit("tx-transfer-stale"); stale_ok = False
    except mc.MatterError as ex:
        stale_ok = ex.code == "REFUSED_STALE_REVISION" and store.states["mc:txfer"].to_json() == before
    out["transaction_tests"] = {"accept_ok": ok_accept, "refusals": refuse, "adaptation_ok": adapt_ok,
                                "adaptation_unknown_unit_refused": adapt_refused, "replay_ok": replay_ok, "stale_rollback_ok": stale_ok}
    out["criteria"]["F2_state_transfer_candidate_invariants_atomic_replay"] = bool(
        ok_accept and all(refuse.values()) and adapt_ok and adapt_refused and replay_ok and stale_ok)
    out["verdict"] = "PASS_SCOPED" if all(out["criteria"].values()) else "PARTIAL"
    return out


if __name__ == "__main__":
    evd = PKG / "evidence"; evd.mkdir(parents=True, exist_ok=True)
    res = run_gate_f()
    (evd / "gate-f.json").write_text(json.dumps(res, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"gate": "F", "verdict": res["verdict"], "criteria": res["criteria"],
                      "markers": {k: v["status_markers"] for k, v in res["contracts"].items()}}, indent=2))
