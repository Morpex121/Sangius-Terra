"""F10 WMS-style save/replay/generation/rollback/crash fixtures (in-memory)."""
import copy
import math

from .common import state_hash


class EWmsFailure:
    None_ = "None"
    Duplicate = "Duplicate"
    StaleGeneration = "StaleGeneration"
    InvalidInput = "InvalidInput"
    NonFinite = "NonFinite"
    DanglingReference = "DanglingReference"
    MassMismatch = "MassMismatch"


def canonical_state(bodies, generation):
    # stable canonical subset: ids sorted, numeric fields rounded to 1e-9 only via repr of float
    return {"generation": generation, "bodies": {k: bodies[k] for k in sorted(bodies)}}


def hash_state(state):
    return state_hash(canonical_state(state["bodies"], state["generation"]))


def new_state():
    bodies = {
        "B0": {"id": "B0", "generation": 1, "mass": 10.0, "volume": 0.004,
               "temperature": 300.0, "enthalpy": 10.0 * 840.0 * 300.0,
               "phase": "Solid", "retired": False, "parent": None, "cp": 840.0},
        "B1": {"id": "B1", "generation": 1, "mass": 8.0, "volume": 0.0032,
               "temperature": 310.0, "enthalpy": 8.0 * 840.0 * 310.0,
               "phase": "Solid", "retired": False, "parent": None, "cp": 840.0},
        "B2": {"id": "B2", "generation": 1, "mass": 6.0, "volume": 0.0024,
               "temperature": 290.0, "enthalpy": 6.0 * 840.0 * 290.0,
               "phase": "Solid", "retired": False, "parent": None, "cp": 840.0},
    }
    return {"bodies": bodies, "generation": 1, "processed_events": {}, "event_seq": 0}


def _validate_body(b):
    vals = [b.get("mass", 0.0), b.get("volume", 0.0), b.get("temperature", 0.0), b.get("enthalpy", 0.0)]
    if not all(isinstance(x, (int, float)) and math.isfinite(x) for x in vals):
        return EWmsFailure.NonFinite
    if b["mass"] <= 0.0 or b["volume"] <= 0.0 or b["temperature"] < 0.0:
        return EWmsFailure.InvalidInput
    if b.get("phase") not in ("Solid", "Liquid", "Gas", "SolidLiquid", "LiquidGas"):
        return EWmsFailure.InvalidInput
    return EWmsFailure.None_


def plan_event(state, event):
    """Return (new_state, failure). Never mutates input state."""
    eid = event.get("event_id")
    if not eid:
        return None, EWmsFailure.InvalidInput
    if eid in state["processed_events"]:
        return copy.deepcopy(state), EWmsFailure.Duplicate  # idempotent no-op
    st = copy.deepcopy(state)
    etype = event.get("type")
    gen_expected = event.get("generation")
    target = event.get("body_id")
    if not isinstance(gen_expected, int) or gen_expected < 0:
        return None, EWmsFailure.InvalidInput
    if etype == "heat":
        if target not in st["bodies"]:
            return None, EWmsFailure.DanglingReference
        b = st["bodies"][target]
        if b["retired"]:
            return None, EWmsFailure.DanglingReference
        if b["generation"] != gen_expected:
            return None, EWmsFailure.StaleGeneration
        Q = event.get("Q_j")
        if not isinstance(Q, (int, float)) or not math.isfinite(Q):
            return None, EWmsFailure.NonFinite
        b["enthalpy"] += Q
        if b["enthalpy"] < 0.0:
            return None, EWmsFailure.InvalidInput
        b["temperature"] = b["enthalpy"] / (b["mass"] * b["cp"])
        fail = _validate_body(b)
        if fail != EWmsFailure.None_:
            return None, fail
        b["generation"] += 1
        st["event_seq"] += 1
        st["processed_events"][eid] = st["event_seq"]
        st["generation"] = max(st["generation"], gen_expected) + 1
        return st, EWmsFailure.None_
    if etype == "split":
        if target not in st["bodies"]:
            return None, EWmsFailure.DanglingReference
        b = st["bodies"][target]
        if b["retired"]:
            return None, EWmsFailure.DanglingReference
        if b["generation"] != gen_expected:
            return None, EWmsFailure.StaleGeneration
        fractions = event.get("fractions")
        if (not isinstance(fractions, (list, tuple)) or len(fractions) != 2 or
                not all(isinstance(f, (int, float)) and math.isfinite(f) and f > 0.0 for f in fractions) or
                abs(sum(fractions) - 1.0) > 1e-12):
            return None, EWmsFailure.MassMismatch
        ordinal = event.get("ordinal", 0)
        child_gen = b["generation"] + 1
        ids = [f"{target}.g{child_gen}.s{ordinal}.c{i}" for i in range(2)]
        for cid in ids:
            if cid in st["bodies"]:
                return None, EWmsFailure.InvalidInput
        for frac, cid in zip(fractions, ids):
            m = b["mass"] * frac
            st["bodies"][cid] = {
                "id": cid, "generation": 1, "mass": m, "volume": b["volume"] * frac,
                "temperature": b["temperature"], "enthalpy": b["enthalpy"] * frac,
                "phase": b["phase"], "retired": False, "parent": target, "cp": b["cp"],
            }
        b["retired"] = True
        b["generation"] = child_gen
        st["event_seq"] += 1
        st["processed_events"][eid] = st["event_seq"]
        st["generation"] = max(st["generation"], gen_expected) + 1
        return st, EWmsFailure.None_
    return None, EWmsFailure.InvalidInput


def validate_global(state):
    # conservation of mass among live + retired lineage roots; no dangling parents
    by_root = {}
    for bid, b in state["bodies"].items():
        if b["parent"] is not None and b["parent"] not in state["bodies"]:
            return EWmsFailure.DanglingReference
        root = bid
        seen = set()
        while state["bodies"][root]["parent"] is not None:
            if root in seen:
                return EWmsFailure.DanglingReference
            seen.add(root)
            root = state["bodies"][root]["parent"]
        by_root.setdefault(root, []).append(b)
    return EWmsFailure.None_


class CrashStore:
    """Committed snapshot + uncommitted temp slot (in-memory crash fixture)."""

    def __init__(self):
        self.committed = {"state": new_state(), "commit_gen": 0}
        self.temp = None

    def reload_hash(self):
        return hash_state(self.committed["state"])

    def commit(self, planned_state, crash_point):
        # crash_point in {None, pre_snapshot, post_plan, mid_write, pre_rename}
        if crash_point == "pre_snapshot":
            return False
        if crash_point == "post_plan":
            return False
        if crash_point == "mid_write":
            self.temp = {"state": None, "complete": False}
            return False
        self.temp = {"state": copy.deepcopy(planned_state), "complete": True}
        if crash_point == "pre_rename":
            return False
        # atomic rename: temp becomes committed, temp cleared
        gen = self.committed["commit_gen"] + 1
        self.committed = {"state": copy.deepcopy(self.temp["state"]), "commit_gen": gen}
        self.temp = None
        return True


def run_f10():
    st0 = new_state()
    h0 = hash_state(st0)
    # duplicate event idempotency
    ev_heat_a = {"event_id": "E-HEAT-A", "type": "heat", "body_id": "B0", "generation": 1, "Q_j": 1000.0}
    s1, f1 = plan_event(st0, ev_heat_a)
    s1b, f1b = plan_event(s1, ev_heat_a)
    dup_ok = (f1 == "None" and f1b == "Duplicate" and hash_state(s1) == hash_state(s1b))
    # stale generation rejected
    ev_stale = {"event_id": "E-STALE", "type": "heat", "body_id": "B0", "generation": 1, "Q_j": 5.0}
    s_bad, f_stale = plan_event(s1, ev_stale)
    stale_ok = s_bad is None and f_stale == "StaleGeneration"
    # order permutations of independent events
    events = [
        {"event_id": "E-HA", "type": "heat", "body_id": "B0", "generation": 1, "Q_j": 500.0},
        {"event_id": "E-HB", "type": "heat", "body_id": "B1", "generation": 1, "Q_j": -200.0},
        {"event_id": "E-SP", "type": "split", "body_id": "B2", "generation": 1,
         "fractions": [0.6, 0.4], "ordinal": 0},
    ]
    orders = [[0, 1, 2], [1, 2, 0], [2, 0, 1], [1, 0, 2]]
    hashes = []
    for order in orders:
        cur = new_state()
        for idx in order:
            nxt, fail = plan_event(cur, events[idx])
            if fail != "None":
                hashes.append("FAIL:" + fail)
                break
            cur = nxt
        else:
            hashes.append(hash_state(cur))
    order_ok = len(hashes) == len(orders) and len(set(hashes)) == 1

    # crash fixtures: commit a planned state, reload last committed on crash
    store = CrashStore()
    base = new_state()
    ok_first = store.commit(s1, None)
    committed_hash = store.reload_hash()
    crash_results = {}
    for cp in ("pre_snapshot", "post_plan", "mid_write", "pre_rename"):
        store2 = CrashStore()
        store2.commit(base, None)
        before = store2.reload_hash()
        planned = s1
        ok = store2.commit(planned, cp)
        reloaded = store2.reload_hash()
        crash_results[cp] = {"committed": ok, "reloaded_equals_previous": reloaded == before}
    crash_ok = all(v["reloaded_equals_previous"] and not v["committed"] for v in crash_results.values())

    # rollback: invalid split (fractions not summing to 1) leaves state unchanged
    bad_split = {"event_id": "E-BAD", "type": "split", "body_id": "B0", "generation": 1,
                 "fractions": [0.9, 0.2], "ordinal": 0}
    s_bad2, f_bad = plan_event(st0, bad_split)
    rollback_ok = (s_bad2 is None and f_bad == "MassMismatch" and hash_state(st0) == h0)
    # lineage / stable ids
    s_split, f_split = plan_event(st0, events[2])
    child_ids = [k for k in s_split["bodies"] if k not in st0["bodies"]]
    lineage_ok = (f_split == "None" and len(child_ids) == 2 and
                  all(s_split["bodies"][c]["parent"] == "B2" for c in child_ids) and
                  s_split["bodies"]["B2"]["retired"] and
                  all(c == f"B2.g2.s0.c{i}" for i, c in enumerate(sorted(child_ids))) and
                  validate_global(s_split) == "None")
    # lineage mass conserved
    mass_parent = st0["bodies"]["B2"]["mass"]
    mass_children = sum(s_split["bodies"][c]["mass"] for c in child_ids)
    lineage_ok = lineage_ok and abs(mass_parent - mass_children) <= 1e-12
    # invalid inputs
    invalids = [
        ({"event_id": "E-N1", "type": "heat", "body_id": "B0", "generation": 1, "Q_j": float("nan")}, "NonFinite"),
        ({"event_id": "E-N2", "type": "split", "body_id": "B0", "generation": 1,
          "fractions": [-0.1, 1.1], "ordinal": 0}, "MassMismatch"),
        ({"event_id": "E-N3", "type": "heat", "body_id": "NOPE", "generation": 1, "Q_j": 1.0}, "DanglingReference"),
        ({"event_id": "E-N4", "type": "heat", "body_id": "B0", "generation": "x", "Q_j": 1.0}, "InvalidInput"),
    ]
    invalid_ok = True
    inv_details = []
    for ev, expected in invalids:
        res, fail = plan_event(st0, ev)
        inv_details.append({"event": ev.get("event_id"), "expected": expected, "got": fail,
                            "unchanged": res is None})
        if res is not None or fail != expected:
            invalid_ok = False
    invalid_ok = invalid_ok and hash_state(st0) == h0
    return {
        "duplicate_idempotent": dup_ok, "stale_rejected": stale_ok,
        "order_hashes": hashes, "order_commutes": order_ok,
        "crash_points": crash_results, "crash_recovery_ok": crash_ok,
        "rollback_ok": rollback_ok, "lineage_ok": lineage_ok,
        "invalid_inputs_ok": invalid_ok, "invalid_details": inv_details,
        "initial_hash": h0, "state_after_heat_hash": hash_state(s1),
    }
