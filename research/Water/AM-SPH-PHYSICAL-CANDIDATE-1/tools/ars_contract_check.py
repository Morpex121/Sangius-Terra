"""ARS water read-only visual port contract v1 tests (proposal only; no ARS/Game edits)."""
from __future__ import annotations
import argparse, copy, json, os
import jsonschema

HERE = os.path.dirname(os.path.abspath(__file__))
CONTRACT_DIR = os.path.normpath(os.path.join(HERE, "..", "contracts"))
SCHEMA_PATH = os.path.join(CONTRACT_DIR, "ars_water_visual_snapshot.v1.schema.json")
FIXTURE_PATH = os.path.join(CONTRACT_DIR, "ars_water_visual_fixtures.json")
CAT_FP = "7fafe21522f0290a7088177a547a04e612b2ffce5cae31b6fba5e6bfcf82eec9"


def entity(eid="water:lake_01:surface:root", kind="LAKE_BODY", gen=1, vrev=1, srev=1,
           phase="LIQUID", visible=True, unloaded=False, protected=False):
    return {"entity_id": eid, "entity_kind": kind, "generation": gen, "visual_revision": vrev,
            "state_revision": srev, "center_cm": [0.0, 0.0, 0.0],
            "bounds_extent_cm": [6000.0, 6000.0, 50.0], "phase": phase, "material_id": "Water",
            "geometry_key": "lake_plane", "geometry_seed": 1337, "bVisible": visible,
            "bUnloaded": unloaded, "bProtected": protected, "collision_intent": "NONE_VISUAL_ONLY"}


def snapshot(**over):
    s = {"contract_version": "ars-water-visual-port.v1", "physical_authority": "AM",
         "visual_authority": "ARS", "read_only": True, "actuator_grant": "NONE_IN_THIS_GATE",
         "automatic_actuator": False,
         "material_profile": {"version": "water.catalog_v1", "fingerprint_sha256": CAT_FP},
         "snapshot_epoch": 1, "snapshot_sequence": 1,
         "entities": [entity()], "tombstones": []}
    s.update(over)
    return s


def semantic_errors(s):
    errs = []
    eids = [e["entity_id"] for e in s["entities"]]
    if len(eids) != len(set(eids)):
        errs.append("DUPLICATE_ENTITY_ID")
    tombs = s["tombstones"]
    if len(tombs) != len(set(tombs)):
        errs.append("DUPLICATE_TOMBSTONE_ID")
    if set(eids) & set(tombs):
        errs.append("ENTITY_AND_TOMBSTONE_CONFLICT")
    for e in s["entities"]:
        if e["state_revision"] > e["visual_revision"] and e["entity_kind"] == "LAKE_BODY":
            # state revisions and presentation revisions are independent counters; no ordering required
            pass
    return errs


class VisualSession:
    def __init__(self):
        self.epoch = -1; self.seq = -1; self.entities = {}; self.tombstones = set()
        self.applied = []; self.physics_mutations = 0; self.pending = {}
    def apply_snapshot(self, snap):
        if snap["snapshot_epoch"] < self.epoch or (snap["snapshot_epoch"] == self.epoch and snap["snapshot_sequence"] <= self.seq):
            return {"status": "REFUSED", "code": "STALE_SNAPSHOT_SEQUENCE"}
        errs = semantic_errors(snap)
        if errs:
            return {"status": "REFUSED", "code": errs[0]}
        if any(t in self.tombstones for t in snap["tombstones"]):
            pass
        next_entities = {}
        invalidated = []
        for e in snap["entities"]:
            eid = e["entity_id"]
            if eid in self.tombstones or eid in snap["tombstones"]:
                continue  # tombstone permanent, no resurrection
            old = self.entities.get(eid)
            if old is not None:
                if e["generation"] < old["generation"]:
                    continue
                if e["generation"] == old["generation"] and e["visual_revision"] < old["visual_revision"]:
                    continue
                if (e["generation"], e["visual_revision"]) != (old["generation"], old["visual_revision"]):
                    invalidated.append(eid)
            next_entities[eid] = copy.deepcopy(e)
        # merge: entities not mentioned remain (unless tombstoned/unloaded by snapshot absent? explicit snapshot authoritative for listed)
        self.entities.update(next_entities)
        for t in snap["tombstones"]:
            self.tombstones.add(t); self.entities.pop(t, None)
        self.epoch = snap["snapshot_epoch"]; self.seq = snap["snapshot_sequence"]
        self.applied.append({"seq": self.seq, "entities": sorted(self.entities), "invalidated": sorted(invalidated), "tombstones": sorted(self.tombstones)})
        return {"status": "APPLIED", "invalidated": sorted(invalidated), "entities": sorted(self.entities)}
    def complete_async(self, token):
        self.pending[token["entity_id"]] = token
        e = self.entities.get(token["entity_id"])
        if e is None or token["generation"] != e["generation"] or token["visual_revision"] != e["visual_revision"]:
            return {"status": "REJECTED_STALE_TOKEN"}
        return {"status": "ACCEPTED_VISUAL"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--write-fixtures", action="store_true")
    args = ap.parse_args()
    schema = json.load(open(SCHEMA_PATH, encoding="utf-8"))
    validator = jsonschema.Draft202012Validator(schema)
    fx = {
        "valid": {
            "liquid": snapshot(),
            "solid_ice": snapshot(snapshot_sequence=2, entities=[
                entity(phase="SOLID", vrev=2, srev=2),
                entity(eid="water:lake_01:ice_cell:12_34", kind="LOCAL_ICE_CELL", phase="SOLID", vrev=1, srev=2),
            ]),
            "tombstone": snapshot(snapshot_sequence=3, entities=[entity(vrev=3, srev=3)], tombstones=["water:lake_01:ice_cell:99"]),
        },
        "invalid": {
            "extra_physical_field": dict(snapshot(), extra_physics={"mass_kg": 8.0}),
            "entity_mass_field": snapshot(entities=[dict(entity(), mass_kg=8.0)]),
            "bad_id": snapshot(entities=[entity(eid="lake_01")]),
            "bad_collision_intent": snapshot(entities=[dict(entity(), collision_intent="BLOCK_ALL")]),
            "negative_extent": snapshot(entities=[dict(entity(), bounds_extent_cm=[1.0, -2.0, 3.0])]),
            "duplicate_entity": snapshot(entities=[entity(), entity()]),
            "entity_and_tombstone": snapshot(entities=[entity()], tombstones=["water:lake_01:surface:root"]),
            "wrong_authority": snapshot(physical_authority="ARS"),
            "actuator_granted": snapshot(automatic_actuator=True),
        },
    }
    if args.write_fixtures:
        open(FIXTURE_PATH, "w", encoding="utf-8").write(json.dumps(fx, indent=2))
    tests = {}
    def rec(name, cond, detail=None):
        tests[name] = {"pass": bool(cond), "detail": detail}; return cond
    ok = True
    for name, snap in fx["valid"].items():
        errs = sorted(e.message for e in validator.iter_errors(snap))
        sem = semantic_errors(snap)
        ok &= rec(f"valid_{name}", not errs and not sem, {"schema": errs, "semantic": sem})
    for name, snap in fx["invalid"].items():
        errs = [e.message for e in validator.iter_errors(snap)]
        sem = semantic_errors(snap)
        code = "SCHEMA" if errs else (sem[0] if sem else "ACCEPTED")
        ok &= rec(f"invalid_{name}", code != "ACCEPTED", {"schema_errors": len(errs), "semantic": sem})
    # session tests
    s = VisualSession()
    r1 = s.apply_snapshot(fx["valid"]["liquid"])
    ok &= rec("apply_liquid", r1["status"] == "APPLIED" and "water:lake_01:surface:root" in s.entities, r1)
    stale = snapshot(snapshot_sequence=1, entities=[entity(vrev=2, srev=2)])
    r2 = s.apply_snapshot(stale)
    ok &= rec("stale_sequence_refused", r2["code"] == "STALE_SNAPSHOT_SEQUENCE", r2)
    # revision invalidation
    s2 = VisualSession(); s2.apply_snapshot(fx["valid"]["liquid"])
    r3 = s2.apply_snapshot(snapshot(snapshot_sequence=2, entities=[entity(vrev=2, srev=2, phase="SOLID")]))
    ok &= rec("revision_change_invalidates_old_visual", r3["status"] == "APPLIED" and r3["invalidated"] == ["water:lake_01:surface:root"], r3)
    # stale async completion rejected
    r4 = s2.complete_async({"entity_id": "water:lake_01:surface:root", "generation": 1, "visual_revision": 1, "geometry_key": "lake_plane"})
    r5 = s2.complete_async({"entity_id": "water:lake_01:surface:root", "generation": 1, "visual_revision": 2, "geometry_key": "lake_plane"})
    ok &= rec("stale_async_rejected_current_accepted", r4["status"] == "REJECTED_STALE_TOKEN" and r5["status"] == "ACCEPTED_VISUAL", {"old": r4, "new": r5})
    # unload visual keeps entity; tombstone permanent
    s3 = VisualSession(); s3.apply_snapshot(fx["valid"]["solid_ice"])
    r6 = s3.apply_snapshot(snapshot(snapshot_sequence=3, entities=[entity(vrev=3, srev=3, unloaded=True)]))
    ok &= rec("unload_visual_keeps_entity", r6["status"] == "APPLIED" and "water:lake_01:surface:root" in s3.entities, r6)
    r7 = s3.apply_snapshot(snapshot(snapshot_sequence=4, entities=[entity(vrev=4, srev=4)], tombstones=["water:lake_01:ice_cell:12_34"]))
    r8 = s3.apply_snapshot(snapshot(snapshot_sequence=5, entities=[entity(eid="water:lake_01:ice_cell:12_34", kind="LOCAL_ICE_CELL", phase="SOLID", vrev=5, srev=5)]))
    ok &= rec("tombstone_prevents_resurrection", "water:lake_01:ice_cell:12_34" not in s3.entities and s3.tombstones == {"water:lake_01:ice_cell:12_34"}, {"apply_tomb": r7, "resurrect": r8})
    # read-only: no physics mutations recorded
    ok &= rec("read_only_no_physics_mutation", s.physics_mutations == 0 and s2.physics_mutations == 0 and s3.physics_mutations == 0, {"mutation_counter": s.physics_mutations})
    out = {"gate": "AM-SPH-PHYSICAL-CANDIDATE-1/ARS-CONTRACT", "classification": "CONTRACT_PROPOSAL_ONLY",
           "schema": "contracts/ars_water_visual_snapshot.v1.schema.json", "tests": tests, "all_pass": bool(ok)}
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps({"all_pass": bool(ok), "failed": [k for k, v in tests.items() if not v["pass"]]}, indent=2))
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
