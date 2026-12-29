"""MakeWaterProfile -> SPF material catalog migration contract validator/tests (proposal only)."""
from __future__ import annotations
import argparse, csv, hashlib, io, json, math, os, subprocess, sys

CATALOG_COMMIT = "d737d47a310926d629fcc4bb116c65addcd1e052"
CATALOG_NORM_SHA = "4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69"
CONTRACT_VERSION = "water-profile-contract.v1"
FIELDS = ["density_kg_m3", "cp_solid_JkgK", "cp_liquid_JkgK", "cp_gas_JkgK", "kth_WmK",
          "t_melt_K", "t_boil_K", "latent_fusion_Jkg", "latent_vaporization_Jkg"]


def canonical(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


def fingerprint(values):
    return hashlib.sha256(canonical({k: float(values[k]) for k in FIELDS})).hexdigest()


def load_catalog(spf_repo, game_csv):
    raw_spf = subprocess.check_output(["git", "-C", spf_repo, "show", f"HEAD:Data/Materials/materials.csv"])
    norm_spf = raw_spf.replace(b"\r\n", b"\n")
    norm_game = open(game_csv, "rb").read().replace(b"\r\n", b"\n")
    sha_spf = hashlib.sha256(norm_spf).hexdigest()
    sha_game = hashlib.sha256(norm_game).hexdigest()

    def extract(buf):
        rows = list(csv.reader(io.StringIO(buf.decode("utf-8-sig"))))
        hdr = rows[0]
        for idx, row in enumerate(rows[1:], 2):
            if row and row[0].strip() == "Water":
                return {h: row[hdr.index(h)] for h in hdr}, idx
        return None, None
    r_spf, rec_spf = extract(norm_spf)
    r_game, rec_game = extract(norm_game)
    if not r_spf or not r_game or sha_spf != CATALOG_NORM_SHA or sha_game != CATALOG_NORM_SHA:
        raise RuntimeError("catalog provenance mismatch")
    if r_spf != r_game or rec_spf != rec_game:
        raise RuntimeError("Game/SPF Water row mismatch")
    values = {
        "density_kg_m3": float(r_spf["density"]),
        "cp_solid_JkgK": float(r_spf["specific_heat_solid"]),
        "cp_liquid_JkgK": float(r_spf["specific_heat_liquid"]),
        "cp_gas_JkgK": float(r_spf["specific_heat_gas"]),
        "kth_WmK": float(r_spf["kth"]),
        "t_melt_K": float(r_spf["t_melt"]),
        "t_boil_K": float(r_spf["t_boil"]),
        "latent_fusion_Jkg": float(r_spf["latent_fusion"]),
        "latent_vaporization_Jkg": float(r_spf["latent_vaporization"]),
    }
    return {"values": values, "logical_record": rec_spf, "norm_sha": sha_spf,
            "game_raw_sha": hashlib.sha256(open(game_csv, "rb").read()).hexdigest()}


def legacy_profile():
    values = {
        "density_kg_m3": 1000.0, "cp_solid_JkgK": 2090.0, "cp_liquid_JkgK": 4217.0,
        "cp_gas_JkgK": 2020.0, "kth_WmK": 0.6, "t_melt_K": 273.15, "t_boil_K": 373.15,
        "latent_fusion_Jkg": 334000.0, "latent_vaporization_Jkg": 2260000.0,
    }
    return {"contract_version": CONTRACT_VERSION, "profile_version": "water.legacy_make_v1",
            "values": values, "fingerprint_sha256": fingerprint(values),
            "provenance": {"kind": "HARDCODED_LEGACY_FALLBACK", "row_id": "Water"}}


def catalog_profile(cat):
    values = cat["values"]
    return {"contract_version": CONTRACT_VERSION, "profile_version": "water.catalog_v1",
            "values": values, "fingerprint_sha256": fingerprint(values),
            "provenance": {"kind": "SPF_MATERIAL_CATALOG", "row_id": "Water", "commit": CATALOG_COMMIT,
                           "logical_record": cat["logical_record"], "normalized_sha256": cat["norm_sha"]}}


def resolve_profile(version, cat, provenance_override=None, fingerprint_override=None):
    if version == "water.catalog_v1":
        prof = catalog_profile(cat)
    elif version == "water.legacy_make_v1":
        prof = legacy_profile()
    else:
        return {"status": "REFUSED", "code": "UNSUPPORTED_PROFILE_VERSION"}
    if provenance_override is not None and provenance_override != prof["provenance"]:
        return {"status": "REFUSED", "code": "PROVENANCE_MISMATCH"}
    if fingerprint_override is not None and fingerprint_override != prof["fingerprint_sha256"]:
        return {"status": "REFUSED", "code": "FINGERPRINT_MISMATCH"}
    return {"status": "OK", "profile": prof}


def new_state_profile(version, cat):
    if version == "water.legacy_make_v1":
        return {"status": "REFUSED", "code": "LEGACY_PROFILE_NOT_FOR_NEW_STATE"}
    return resolve_profile(version, cat)


def enthalpy(profile, phase, T):
    v = profile["values"]
    tm = v["t_melt_K"]
    if phase == "Solid":
        return v["cp_solid_JkgK"] * (T - tm)
    if phase == "Liquid":
        return v["latent_fusion_Jkg"] + v["cp_liquid_JkgK"] * (T - tm)
    raise ValueError("contract covers Solid/Liquid water only")


def migrate_legacy(state, cat, accept_energy_shift=False, owner_decision_ref=None,
                   preserve_energy=False, allow_legacy_replay=False, request_migration=False,
                   target="water.catalog_v1"):
    # state: dict with mass_kg, phase, temperature_K, internal_energy_J optional, profile_version optional, profile_fingerprint optional
    old = legacy_profile()
    if state.get("profile_version") is None:
        if allow_legacy_replay and not accept_energy_shift and not preserve_energy and not request_migration:
            return {"status": "LEGACY_REPLAY_ONLY", "action": "REPLAY_WITH_LEGACY_MAKE_V1",
                    "profile_version": "water.legacy_make_v1",
                    "profile_fingerprint": old["fingerprint_sha256"],
                    "note": "historical state read with legacy fingerprint; new states must use water.catalog_v1"}
        if not request_migration and not accept_energy_shift and not preserve_energy:
            return {"status": "REFUSED", "code": "LEGACY_REQUIRES_EXPLICIT_MIGRATION"}
    if target != "water.catalog_v1":
        return {"status": "REFUSED", "code": "UNSUPPORTED_TARGET_VERSION"}
    new = catalog_profile(cat)
    if state.get("profile_version") == "water.legacy_make_v1":
        if state.get("profile_fingerprint") not in (None, old["fingerprint_sha256"]):
            return {"status": "REFUSED", "code": "FINGERPRINT_MISMATCH"}
    if state.get("profile_version") == "water.catalog_v1":
        if state.get("profile_fingerprint") not in (None, new["fingerprint_sha256"]):
            return {"status": "REFUSED", "code": "FINGERPRINT_MISMATCH"}
        return {"status": "UNCHANGED_IDEMPOTENT", "profile_version": "water.catalog_v1",
                "profile_fingerprint": new["fingerprint_sha256"]}
    phase = state["phase"]; T = float(state["temperature_K"]); m = float(state["mass_kg"])
    h_old = enthalpy(old, phase, T)
    h_new = enthalpy(new, phase, T)
    delta_h = h_new - h_old
    delta_E = m * delta_h
    if preserve_energy and not accept_energy_shift:
        if phase == "Liquid":
            T_new = new["values"]["t_melt_K"] + (h_old - new["values"]["latent_fusion_Jkg"]) / new["values"]["cp_liquid_JkgK"]
            lo, hi = new["values"]["t_melt_K"], new["values"]["t_boil_K"]
        else:
            T_new = new["values"]["t_melt_K"] + h_old / new["values"]["cp_solid_JkgK"]
            lo, hi = 0.0, new["values"]["t_melt_K"]
        if not (lo <= T_new <= hi):
            return {"status": "REFUSED", "code": "MIGRATION_PHASE_BOUNDARY_UNSAFE",
                    "requested_T_K": T_new, "phase_bounds_K": [lo, hi]}
        return {"status": "MIGRATED", "policy": "PRESERVE_ENERGY", "profile_version": "water.catalog_v1",
                "profile_fingerprint": new["fingerprint_sha256"],
                "before": {"phase": phase, "temperature_K": T, "mass_kg": m, "enthalpy_Jkg": h_old},
                "after": {"phase": phase, "temperature_K": T_new, "mass_kg": m, "enthalpy_Jkg": h_old},
                "delta_temperature_K": T_new - T, "delta_enthalpy_J": 0.0,
                "input_mutated": False}
    if not accept_energy_shift:
        return {"status": "REFUSED", "code": "MIGRATION_REQUIRES_ENERGY_SHIFT_DECISION",
                "delta_enthalpy_J": delta_E, "delta_enthalpy_J_per_kg": delta_h,
                "options": ["accept_energy_shift_with_owner_decision_ref", "preserve_energy", "keep_legacy_replay"]}
    if not owner_decision_ref:
        return {"status": "REFUSED", "code": "OWNER_DECISION_REF_REQUIRED"}
    receipt = {"profile_version": "water.catalog_v1", "profile_fingerprint": new["fingerprint_sha256"],
               "before_version": state.get("profile_version") or "LEGACY_UNVERSIONED",
               "before_fingerprint": old["fingerprint_sha256"], "delta_enthalpy_J": delta_E,
               "owner_decision_ref": owner_decision_ref, "phase": phase, "temperature_K": T, "mass_kg": m}
    receipt["receipt_sha256"] = hashlib.sha256(canonical(receipt)).hexdigest()
    return {"status": "MIGRATED", "policy": "ACCEPT_ENERGY_SHIFT", "profile_version": "water.catalog_v1",
            "profile_fingerprint": new["fingerprint_sha256"],
            "before": {"phase": phase, "temperature_K": T, "mass_kg": m, "enthalpy_Jkg": h_old},
            "after": {"phase": phase, "temperature_K": T, "mass_kg": m,
                      "enthalpy_Jkg": h_new, "internal_energy_J": state.get("internal_energy_J", 0.0) + delta_E},
            "delta_enthalpy_J": delta_E,
            "ledger_entry": {"event": "PROFILE_MIGRATION_ENTHALPY_ADJUSTMENT", "delta_J": delta_E},
            "receipt": receipt, "input_mutated": False}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--spf-repo", default=r"C:\Users\Hasee\Desktop\projekt\SangiusPhysicsFramework")
    ap.add_argument("--game-csv", default=os.path.join(os.path.dirname(__file__), "..", "..", "data", "materials.csv"))
    ap.add_argument("--out", required=True)
    ap.add_argument("--schema", default=os.path.join(os.path.dirname(__file__), "..", "contracts", "material_profile_contract.v1.schema.json"))
    args = ap.parse_args()
    import jsonschema
    game_csv = os.path.abspath(args.game_csv)
    cat = load_catalog(args.spf_repo, game_csv)
    prof_leg = legacy_profile(); prof_cat = catalog_profile(cat)
    schema = json.load(open(args.schema, encoding="utf-8"))
    jsonschema.validate(prof_leg, schema); jsonschema.validate(prof_cat, schema)
    tests = {}
    def rec(name, cond, detail):
        tests[name] = {"pass": bool(cond), "detail": detail}
        return cond
    ok = True
    ok &= rec("catalog_provenance", cat["norm_sha"] == CATALOG_NORM_SHA and cat["logical_record"] == 3400,
              {"logical_record": cat["logical_record"], "norm_sha": cat["norm_sha"], "values": cat["values"]})
    r = resolve_profile("water.catalog_v1", cat); ok &= rec("catalog_resolve_ok", r["status"] == "OK", r)
    r = resolve_profile("unknown.v9", cat); ok &= rec("unknown_version_refused", r["code"] == "UNSUPPORTED_PROFILE_VERSION", r)
    r = resolve_profile("water.catalog_v1", cat, provenance_override={"kind": "OTHER"}); ok &= rec("provenance_mismatch_refused", r["code"] == "PROVENANCE_MISMATCH", r)
    r = resolve_profile("water.catalog_v1", cat, fingerprint_override="0" * 64); ok &= rec("fingerprint_mismatch_refused", r["code"] == "FINGERPRINT_MISMATCH", r)
    r = new_state_profile("water.legacy_make_v1", cat); ok &= rec("legacy_new_state_refused", r["code"] == "LEGACY_PROFILE_NOT_FOR_NEW_STATE", r)
    state = {"mass_kg": 10.0, "phase": "Liquid", "temperature_K": 300.0, "internal_energy_J": 1.0e7}
    r = migrate_legacy(state, cat); ok &= rec("unversioned_load_requires_explicit", r["code"] == "LEGACY_REQUIRES_EXPLICIT_MIGRATION", r)
    r = migrate_legacy(state, cat, allow_legacy_replay=True); ok &= rec("legacy_replay_only", r["status"] == "LEGACY_REPLAY_ONLY", r)
    r = migrate_legacy(state, cat, request_migration=True); ok &= rec("migration_default_refuses_energy_shift",
                                              r["status"] == "REFUSED" and r["code"] == "MIGRATION_REQUIRES_ENERGY_SHIFT_DECISION" and abs(r["delta_enthalpy_J"]) > 1.0,
                                              r)
    ok &= rec("migration_delta_expected", r["status"] == "REFUSED" and abs(r.get("delta_enthalpy_J", 0.0)) > 1.0,
              {"delta_enthalpy_J_10kg_300K": r.get("delta_enthalpy_J")})
    r_ref = migrate_legacy(state, cat, accept_energy_shift=True, owner_decision_ref="OWNER-DECISION-TEST")
    ok &= rec("migration_explicit_energy_shift",
              r_ref["status"] == "MIGRATED" and r_ref["profile_version"] == "water.catalog_v1" and
              r_ref["ledger_entry"]["event"] == "PROFILE_MIGRATION_ENTHALPY_ADJUSTMENT" and
              r_ref["receipt"]["receipt_sha256"] and not r_ref["input_mutated"], r_ref)
    r_ref2 = migrate_legacy(r_ref["after"] | {"profile_version": "water.catalog_v1",
                                              "profile_fingerprint": r_ref["profile_fingerprint"]}, cat)
    ok &= rec("migrated_state_idempotent", r_ref2["status"] == "UNCHANGED_IDEMPOTENT", r_ref2)
    r_pe = migrate_legacy(state, cat, preserve_energy=True)
    ok &= rec("preserve_energy_policy", r_pe["status"] == "MIGRATED" and abs(r_pe["delta_temperature_K"]) > 0, r_pe)
    r_boundary = migrate_legacy({"mass_kg": 1.0, "phase": "Liquid", "temperature_K": 273.16}, cat, preserve_energy=True)
    ok &= rec("preserve_energy_boundary_refusal", r_boundary["status"] == "REFUSED" and r_boundary["code"] == "MIGRATION_PHASE_BOUNDARY_UNSAFE", r_boundary)
    out = {"gate": "AM-SPH-PHYSICAL-CANDIDATE-1/MATERIAL-MIGRATION-CONTRACT",
           "classification": "CONTRACT_PROPOSAL_ONLY", "catalog_commit": CATALOG_COMMIT,
           "contract_version": CONTRACT_VERSION,
           "catalog_hashes": {"normalized_lf_sha256": cat["norm_sha"], "game_raw_sha256": cat["game_raw_sha"]},
           "fingerprints": {"water.legacy_make_v1": prof_leg["fingerprint_sha256"],
                            "water.catalog_v1": prof_cat["fingerprint_sha256"]},
           "values": {"legacy": prof_leg["values"], "catalog": prof_cat["values"]},
           "tests": tests, "all_pass": bool(ok)}
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps({"all_pass": bool(ok), "fingerprints": out["fingerprints"],
                      "delta_example_J": tests["migration_default_refuses_energy_shift"]["detail"].get("delta_enthalpy_J")}, indent=2))
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
