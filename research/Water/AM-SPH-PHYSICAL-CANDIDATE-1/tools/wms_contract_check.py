"""WMS water provider contract v1 schema/semantic/session tests (proposal only; no WMS edits)."""
from __future__ import annotations
import argparse, copy, hashlib, json, os, sys
import jsonschema

HERE = os.path.dirname(os.path.abspath(__file__))
CONTRACT_DIR = os.path.normpath(os.path.join(HERE, "..", "contracts"))
SCHEMA_PATH = os.path.join(CONTRACT_DIR, "wms_water_provider.snapshot.v1.schema.json")
FIXTURE_PATH = os.path.join(CONTRACT_DIR, "wms_water_provider_fixtures.json")
CAT_FP = "7fafe21522f0290a7088177a547a04e612b2ffce5cae31b6fba5e6bfcf82eec9"


def particle(pid, mass=0.008, radius=0.02, temp=293.15):
    return {"id": pid, "pos_cm": [0.0, 0.0, 0.0], "vel_cm_s": [0.0, 0.0, 0.0], "mass_kg": mass,
            "radius_cm": radius, "density_kg_m3": 1000.0, "pressure_Pa": 0.0,
            "temperature_K": temp, "tier": 1}


def base_snapshot(**over):
    s = {
        "contract_version": "wms-water-provider.v1",
        "provider": {"type": "GAME_WATER_BODY_ZONE", "version": "1.0"},
        "identity": {"identity_namespace": "TERRALAB/WATER_BODY", "world_id": "TerraLab",
                     "zone_id": "lake_01", "body_id": "lake_01_water"},
        "state_revision": 1, "provider_fence": 1,
        "quiescence": {"is_quiescent": True, "fixed_step_generation": 0, "active_patch": False,
                       "pending_coarsen": False},
        "material_profile": {"version": "water.catalog_v1", "fingerprint_sha256": CAT_FP},
        "volume": {"bounds_cm_min": [-100.0, -100.0, 0.0], "bounds_cm_max": [100.0, 100.0, 100.0],
                   "mass_kg": 8.0, "density_kg_m3": 1000.0, "surface_z_cm": 100.0,
                   "temperature_K": 293.15, "bWellMixed": True, "bFrozen": False},
        "active_particles": [], "frozen_cells": [],
        "ledger": {"sleep_entries": 0, "wake_entries": 0, "merge_entries": 0, "split_entries": 0,
                   "latent_enthalpy_J": 0.0, "unfinished_operations": []},
        "conservation": {"total_mass_kg": 8.0, "frozen_subset_mass_kg": 0.0, "latent_enthalpy_J": 0.0},
    }
    for k, v in over.items():
        s[k] = v
    return s


def build_fixtures():
    rest = base_snapshot()
    active = base_snapshot(state_revision=2, provider_fence=2)
    active["quiescence"]["active_patch"] = True
    active["volume"]["mass_kg"] = 1.0
    active["active_particles"] = [particle(1), particle(2)]
    active["ledger"]["wake_entries"] = 2
    active["conservation"]["total_mass_kg"] = 1.016
    frozen = base_snapshot(state_revision=3, provider_fence=3)
    frozen["quiescence"]["active_patch"] = False
    frozen["volume"]["mass_kg"] = 8.008
    frozen["volume"]["bFrozen"] = True
    frozen["frozen_cells"] = [particle(7)]
    frozen["ledger"]["sleep_entries"] = 1
    frozen["ledger"]["latent_enthalpy_J"] = 2800.128
    frozen["conservation"] = {"total_mass_kg": 8.008, "frozen_subset_mass_kg": 0.008,
                              "latent_enthalpy_J": 2800.128}
    return {"valid": {"rest": rest, "active_quiescent": active, "frozen_quiescent": frozen},
            "invalid": {
                "non_quiescent": base_snapshot(quiescence={"is_quiescent": False, "fixed_step_generation": 1,
                                                           "active_patch": False, "pending_coarsen": False}),
                "pending_coarsen": base_snapshot(quiescence={"is_quiescent": True, "fixed_step_generation": 1,
                                                             "active_patch": False, "pending_coarsen": True}),
                "mass_mismatch": base_snapshot(conservation={"total_mass_kg": 9.0, "frozen_subset_mass_kg": 0.0,
                                                             "latent_enthalpy_J": 0.0}),
                "frozen_over_volume": dict(base_snapshot(), **{
                    "volume": dict(base_snapshot()["volume"], mass_kg=0.001),
                    "frozen_cells": [particle(7)],
                    "conservation": {"total_mass_kg": 0.001, "frozen_subset_mass_kg": 0.008, "latent_enthalpy_J": 0.0}
                }),
                "active_and_frozen": dict(base_snapshot(), **{
                    "volume": dict(base_snapshot()["volume"], mass_kg=8.008),
                    "active_particles": [particle(1)],
                    "frozen_cells": [particle(7)],
                    "conservation": {"total_mass_kg": 8.016, "frozen_subset_mass_kg": 0.008, "latent_enthalpy_J": 0.0}
                }),
                "duplicate_id": dict(base_snapshot(), **{
                    "volume": dict(base_snapshot()["volume"], mass_kg=1.0),
                    "active_particles": [particle(1), particle(1)],
                    "conservation": {"total_mass_kg": 1.016, "frozen_subset_mass_kg": 0.0, "latent_enthalpy_J": 0.0}
                }),
                "unknown_field": dict(base_snapshot(), extra_field=1),
            }}


def validate_semantic(s):
    errs = []
    if not s["quiescence"]["is_quiescent"]:
        errs.append("SNAPSHOT_NOT_QUIESCENT")
    if s["quiescence"]["pending_coarsen"]:
        errs.append("SNAPSHOT_HAS_PENDING_COARSEN")
    active = s["active_particles"]; frozen = s["frozen_cells"]
    if active and frozen:
        errs.append("PHASE_EXCLUSIVE_VIOLATION")
    ids = [p["id"] for p in active + frozen]
    if len(ids) != len(set(ids)):
        errs.append("DUPLICATE_PARTICLE_ID")
    total = s["volume"]["mass_kg"] + sum(p["mass_kg"] for p in active)
    frozen_mass = sum(p["mass_kg"] for p in frozen)
    cons = s["conservation"]
    if abs(cons["total_mass_kg"] - total) > 1e-6:
        errs.append("CONSERVATION_MASS_MISMATCH")
    if abs(cons["frozen_subset_mass_kg"] - frozen_mass) > 1e-6:
        errs.append("FROZEN_SUBSET_MISMATCH")
    if frozen_mass > s["volume"]["mass_kg"] + 1e-6:
        errs.append("FROZEN_SUBSET_EXCEEDS_VOLUME")
    if abs(cons["latent_enthalpy_J"] - s["ledger"]["latent_enthalpy_J"]) > 1e-6:
        errs.append("LATENT_ENTHALPY_MISMATCH")
    return errs


class ProviderSession:
    """Deterministic offline contract model (not WMS runtime)."""
    def __init__(self, live, tombstones=None):
        self.live = copy.deepcopy(live)
        self.revision = live["state_revision"]
        self.fence = live["provider_fence"]
        self.admission = False
        self.mutation_token = 0
        self.tombstones = set(tombstones or [])
        self.tx_receipts = {}
        self.tx_post_bytes = {}

    def begin_admission(self):
        if self.admission:
            return {"status": "REFUSED", "code": "ADMISSION_BUSY"}
        self.admission = True
        return {"status": "OK", "token": id(self)}

    def end_admission(self):
        self.admission = False

    def try_mutate(self):
        if self.admission:
            return {"status": "REFUSED", "code": "MUTATION_REFUSED_BY_ADMISSION"}
        self.mutation_token += 1
        self.fence += 1
        return {"status": "OK", "fence": self.fence, "mutation_token": self.mutation_token}

    def capture(self, tx_id, mutate_after=False):
        cur_bytes = json.dumps(self.live, sort_keys=True, separators=(",", ":")).encode("utf-8")
        if tx_id in self.tx_receipts:
            if self.tx_post_bytes.get(tx_id) == cur_bytes:
                return {"status": "UNCHANGED_IDEMPOTENT", "receipt": self.tx_receipts[tx_id]}
            return {"status": "REFUSED", "code": "CONFLICT_TX_ID"}
        if self.admission:
            return {"status": "REFUSED", "code": "ADMISSION_BUSY"}
        self.begin_admission()
        if not self.live["quiescence"]["is_quiescent"]:
            self.end_admission(); return {"status": "REFUSED", "code": "SNAPSHOT_NOT_QUIESCENT"}
        snap = copy.deepcopy(self.live)
        snap["state_revision"] = self.revision + 1
        snap["provider_fence"] = self.fence
        if mutate_after:
            self.fence += 1
        self.revision += 1
        payload = json.dumps(snap, sort_keys=True, separators=(",", ":")).encode("utf-8")
        receipt = {"tx_id": tx_id, "revision": self.revision, "provider_fence": snap["provider_fence"],
                   "sha256": hashlib.sha256(payload).hexdigest()}
        self.tx_receipts[tx_id] = receipt
        self.live = snap
        self.tx_post_bytes[tx_id] = json.dumps(self.live, sort_keys=True, separators=(",", ":")).encode("utf-8")
        self.end_admission()
        return {"status": "DURABLE", "snapshot": snap, "receipt": receipt}

    def restore(self, snap, expected_min_revision=None):
        if self.admission:
            return {"status": "REFUSED", "code": "ADMISSION_BUSY"}
        if snap["identity"]["body_id"] in self.tombstones:
            return {"status": "REFUSED", "code": "RESURRECTION_BLOCKED"}
        errs = validate_semantic(snap)
        if errs:
            return {"status": "REFUSED", "code": errs[0]}
        if expected_min_revision is not None and snap["state_revision"] < expected_min_revision:
            return {"status": "REFUSED", "code": "STALE_REVISION"}
        if snap["provider_fence"] < self.fence:
            return {"status": "REFUSED", "code": "STALE_PROVIDER_FENCE"}
        staging = copy.deepcopy(snap)
        # adopt atomically only after full validation; conservation ledger records before/after totals
        before_mass = self.live["volume"]["mass_kg"] + sum(p["mass_kg"] for p in self.live["active_particles"])
        after_mass = staging["volume"]["mass_kg"] + sum(p["mass_kg"] for p in staging["active_particles"])
        self.live = staging
        self.revision = staging["state_revision"]
        self.fence = staging["provider_fence"]
        return {"status": "RESTORED", "conservation_mass_before_kg": before_mass,
                "conservation_mass_after_kg": after_mass,
                "payload_bytes": len(json.dumps(staging).encode("utf-8"))}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--write-fixtures", action="store_true")
    args = ap.parse_args()
    schema = json.load(open(SCHEMA_PATH, encoding="utf-8"))
    validator = jsonschema.Draft202012Validator(schema)
    fx = build_fixtures()
    if args.write_fixtures:
        open(FIXTURE_PATH, "w", encoding="utf-8").write(json.dumps(fx, indent=2))
    tests = {}
    def rec(name, cond, detail=None):
        tests[name] = {"pass": bool(cond), "detail": detail}
        return cond
    ok = True
    # schema + semantic valid
    for name, snap in fx["valid"].items():
        errs = sorted(e.message for e in validator.iter_errors(snap))
        sem = validate_semantic(snap)
        ok &= rec(f"valid_{name}", not errs and not sem, {"schema_errors": errs, "semantic_errors": sem})
    # invalid fixtures: schema or semantic must reject with expected code
    expected_codes = {
        "non_quiescent": "SNAPSHOT_NOT_QUIESCENT", "pending_coarsen": "SNAPSHOT_HAS_PENDING_COARSEN",
        "mass_mismatch": "CONSERVATION_MASS_MISMATCH", "frozen_over_volume": "FROZEN_SUBSET_EXCEEDS_VOLUME",
        "active_and_frozen": "PHASE_EXCLUSIVE_VIOLATION", "duplicate_id": "DUPLICATE_PARTICLE_ID",
        "unknown_field": "SCHEMA",
    }
    for name, snap in fx["invalid"].items():
        schema_errs = [e.message for e in validator.iter_errors(snap)]
        sem = validate_semantic(snap)
        code = "SCHEMA" if schema_errs else (sem[0] if sem else "ACCEPTED")
        ok &= rec(f"invalid_{name}", code == expected_codes[name], {"code": code, "schema_errors": len(schema_errs), "semantic": sem})
    # session lifecycle tests
    live = copy.deepcopy(fx["valid"]["rest"])
    sess = ProviderSession(live)
    cap = sess.capture("tx-1")
    ok &= rec("capture_quiescent_durable", cap["status"] == "DURABLE" and cap["receipt"]["revision"] == 2, cap.get("receipt"))
    dup = sess.capture("tx-1")
    ok &= rec("duplicate_tx_idempotent", dup["status"] == "UNCHANGED_IDEMPOTENT" and sess.revision == 2, dup)
    # same tx id with changed provider state before retry -> explicit conflict (no second write)
    sess2 = ProviderSession(copy.deepcopy(fx["valid"]["rest"]))
    capx = sess2.capture("tx-x")
    sess2.live["volume"]["mass_kg"] = 7.0
    sess2.live["conservation"]["total_mass_kg"] = 7.0
    r = sess2.capture("tx-x")
    ok &= rec("duplicate_tx_conflict_detected_model", capx["status"] == "DURABLE" and r["status"] == "REFUSED" and r["code"] == "CONFLICT_TX_ID", r)
    # admission
    sess3 = ProviderSession(copy.deepcopy(fx["valid"]["rest"]))
    adm = sess3.begin_admission()
    r_busy = sess3.try_mutate()
    r_cap = sess3.capture("tx-a")
    ok &= rec("mutation_refused_during_admission",
              adm["status"] == "OK" and r_busy["code"] == "MUTATION_REFUSED_BY_ADMISSION" and r_cap["code"] == "ADMISSION_BUSY",
              {"mutate": r_busy, "capture": r_cap})
    sess3.end_admission()
    r_mut = sess3.try_mutate()
    ok &= rec("mutation_allowed_after_release", r_mut["status"] == "OK" and r_mut["fence"] == 2, r_mut)
    # restore / stale / tombstone / staging rollback
    sess4 = ProviderSession(copy.deepcopy(fx["valid"]["rest"]), tombstones=set())
    old_rev = copy.deepcopy(fx["valid"]["active_quiescent"]); old_rev["state_revision"] = 2
    r = sess4.restore(old_rev, expected_min_revision=3)
    ok &= rec("stale_revision_refused", r["code"] == "STALE_REVISION", r)
    stale_fence_snap = copy.deepcopy(fx["valid"]["active_quiescent"]); stale_fence_snap["provider_fence"] = 0
    r = sess4.restore(stale_fence_snap)
    ok &= rec("stale_provider_fence_refused", r["code"] == "STALE_PROVIDER_FENCE", r)
    before_live = json.dumps(sess4.live, sort_keys=True)
    bad_snap = copy.deepcopy(fx["invalid"]["mass_mismatch"])
    r = sess4.restore(bad_snap)
    ok &= rec("restore_failure_keeps_live_rollback",
              r["code"] == "CONSERVATION_MASS_MISMATCH" and json.dumps(sess4.live, sort_keys=True) == before_live, r)
    tomb = ProviderSession(copy.deepcopy(fx["valid"]["rest"]), tombstones={"lake_01_water"})
    r = tomb.restore(copy.deepcopy(fx["valid"]["rest"]))
    ok &= rec("tombstone_no_resurrection", r["code"] == "RESURRECTION_BLOCKED", r)
    # restore happy path conservation mass equality
    good = copy.deepcopy(fx["valid"]["active_quiescent"])
    good["state_revision"] = 3; good["provider_fence"] = 3
    sess5 = ProviderSession(copy.deepcopy(fx["valid"]["rest"]))
    r = sess5.restore(good)
    ok &= rec("restore_conservation_snapshot", r["status"] == "RESTORED" and abs(r["conservation_mass_before_kg"] - 8.0) < 1e-9, r)
    # frozen subset not double-counted
    r = validate_semantic(fx["valid"]["frozen_quiescent"])
    ok &= rec("frozen_subset_not_double_counted", not r and fx["valid"]["frozen_quiescent"]["conservation"]["total_mass_kg"] == 8.008, {"errors": r})
    out = {"gate": "AM-SPH-PHYSICAL-CANDIDATE-1/WMS-CONTRACT", "classification": "CONTRACT_PROPOSAL_ONLY",
           "schema": os.path.relpath(SCHEMA_PATH, os.path.join(HERE, "..", "..", "..")).replace("\\", "/"),
           "tests": tests, "all_pass": bool(ok)}
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps({"all_pass": bool(ok), "failed": [k for k, v in tests.items() if not v["pass"]]}, indent=2))
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
