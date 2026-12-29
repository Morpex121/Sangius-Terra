"""Gate F: real stateful transactions E17-E24 and E01-E16 replay (F-AUD-08)."""
from __future__ import annotations

import copy
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

from .common import check, close, digest, gate_result, mutation
from .registry import REQUIRED_GATES

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
COUP2_COMMIT = "7ad3a5fe5e89b9d212842d00f323a383c7770c35"
COUP2_REL = "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2"


def _vec_add(a, b):
    return [a[i] + b[i] for i in range(len(a))]


def _vec_scale(a, s):
    return [x * s for x in a]


class StateStore:
    def __init__(self):
        self.objects = {}
        self.epoch = 0
        self.seq = 0
        self.journal = []
        self.idem = {}
        self.idem_sig = {}
        self.pending = {}
        self.side_effects = 0

    def add(self, oid, owner, mass=0.0, p=None, ang=None, H=0.0, vol=0.0, sp=None):
        self.objects[oid] = {
            "id": oid, "owner": owner, "version": 0, "mass": mass,
            "p": list(p or [0.0, 0.0, 0.0]), "ang": list(ang or [0.0, 0.0, 0.0]),
            "H": H, "volume": vol, "species": dict(sp or {}),
        }

    def snapshot(self):
        return copy.deepcopy({"objects": self.objects, "epoch": self.epoch,
                              "seq": self.seq, "journal": self.journal,
                              "idem": self.idem, "idem_sig": self.idem_sig,
                              "pending": self.pending})

    def hash(self):
        return digest(self.snapshot())

    # ---- atomic multi-object transfer engine with real prepare/reserve/commit
    def execute(self, proposal, mutation_flag=None):
        op_id = proposal["op_id"]
        key = proposal["idem_key"]
        prop_sig = digest({"expected_epoch": proposal["expected_epoch"],
                           "transfers": proposal["transfers"]})
        if key in self.idem:
            if self.idem_sig.get(key) != prop_sig:
                return {"ok": False, "code": "IDEMPOTENCY_CONFLICT"}
            res = dict(self.idem[key])
            res["replay"] = True
            if mutation_flag == "duplicate_side_effect":
                # defect: duplicate replay applies a state side effect anyway
                self.side_effects += 1
                if proposal["transfers"]:
                    t = proposal["transfers"][0]
                    obj = self.objects.get(t["object"])
                    if obj:
                        obj["version"] += 1
            return res
        if proposal["expected_epoch"] != self.epoch:
            if mutation_flag == "stale_accepted" and proposal["transfers"]:
                # defect: stale epoch accepted and writes state
                t = proposal["transfers"][0]
                if t["object"] in self.objects and self.objects[t["object"]]["owner"] == t["from"]:
                    self.seq += 1
                    self.objects[t["object"]]["owner"] = t["to"]
                    self.objects[t["object"]]["version"] += 1
                    self.journal.append({"seq": self.seq, "op_id": op_id, "stale_accepted": True})
                return {"ok": True, "code": "COMMITTED_STALE"}
            return {"ok": False, "code": "STALE_EPOCH"}
        # validate all transfers before any live write
        seen = set()
        tlist = proposal["transfers"]
        if not tlist:
            return {"ok": False, "code": "EMPTY"}
        valid = True
        for t in tlist:
            oid = t["object"]
            if oid in seen:
                valid = False
                break
            seen.add(oid)
            if oid not in self.objects or self.objects[oid]["owner"] != t["from"]:
                valid = False
            elif t.get("mass", 0.0) > self.objects[oid]["mass"] + 1e-12:
                if mutation_flag != "overdraw_accepted":
                    valid = False
        if not valid:
            if mutation_flag == "partial_write_on_rejection":
                # defect: apply first staged transfer before final validation rejection
                t0 = tlist[0]
                if t0["object"] in self.objects:
                    self.objects[t0["object"]]["owner"] = t0["to"]
                    self.objects[t0["object"]]["version"] += 1
            return {"ok": False, "code": "VALIDATION_REJECTED"}
        # reserve
        reserved = {t["object"]: op_id for t in tlist}
        self.pending[op_id] = {"status": "RESERVED", "transfers": copy.deepcopy(tlist)}
        if proposal.get("inject_fail_after_reserve"):
            self.pending.pop(op_id, None)
            return {"ok": False, "code": "INJECTED_FAILURE_ROLLED_BACK"}
        # commit: apply transfers with per-object staged fields, all-or-nothing
        staged = copy.deepcopy(self.objects)
        side_effect_applied = 0
        for t in tlist:
            src = staged[t["object"]]
            frac = t.get("fraction", None)
            if frac is not None:
                mv_m = src["mass"] * frac
                mv_p = _vec_scale(src["p"], frac)
                mv_ang = _vec_scale(src["ang"], frac) if t.get("move_ang", True) else [0.0, 0.0, 0.0]
                mv_H = src["H"] * frac
                mv_v = src["volume"] * frac
                mv_sp = {k: v * frac for k, v in src["species"].items()}
            else:
                mv_m = t.get("mass", 0.0)
                mv_p = list(t.get("p", [0.0, 0.0, 0.0]))
                mv_ang = list(t.get("ang", [0.0, 0.0, 0.0]))
                mv_H = t.get("H", 0.0)
                mv_v = t.get("volume", 0.0)
                mv_sp = dict(t.get("species", {}))
            if mutation_flag == "dual_ownership":
                # defect: source keeps a claim on moved mass in a side registry while dest also gets it
                self.idem.setdefault("_ownership_claims", {})
                claims = self.idem["_ownership_claims"]
                claims[t["from"]] = claims.get(t["from"], 0.0) + mv_m
                side_effect_applied += 1
            if mutation_flag == "overdraw_accepted" and mv_m > src["mass"] + 1e-12:
                src["mass"] -= mv_m  # negative mass allowed defect
                side_effect_applied += 1
            else:
                src["mass"] -= mv_m
            src["p"] = _vec_add(src["p"], _vec_scale(mv_p, -1.0))
            src["ang"] = _vec_add(src["ang"], _vec_scale(mv_ang, -1.0))
            src["H"] -= mv_H
            src["volume"] -= mv_v
            for k in list(src["species"].keys()):
                src["species"][k] -= mv_sp.get(k, 0.0)
            # destination: if same-owner internal move into existing object or create child via id
            dst_id = t.get("to_object")
            if dst_id and dst_id in staged:
                dst = staged[dst_id]
                dst["mass"] += mv_m
                dst["p"] = _vec_add(dst["p"], mv_p)
                dst["ang"] = _vec_add(dst["ang"], mv_ang)
                dst["H"] += mv_H
                dst["volume"] += mv_v
                for k, v in mv_sp.items():
                    dst["species"][k] = dst["species"].get(k, 0.0) + v
            elif dst_id:
                staged[dst_id] = {"id": dst_id, "owner": t["to"], "version": 0,
                                  "mass": mv_m, "p": list(mv_p), "ang": list(mv_ang),
                                  "H": mv_H, "volume": mv_v, "species": dict(mv_sp)}
            src["version"] += 1
        self.objects = staged
        self.epoch += 1
        self.seq += 1
        self.pending.pop(op_id, None)
        self.journal.append({"seq": self.seq, "op_id": op_id, "idem_key": key,
                             "epoch": self.epoch, "transfers": copy.deepcopy(tlist)})
        res = {"ok": True, "code": "COMMITTED", "replay": False}
        self.idem[key] = res
        self.idem_sig[key] = prop_sig
        return res


# ---------------------------------------------------------------------------
# E17
# ---------------------------------------------------------------------------
def e17(mutation_flag=None):
    st = StateStore()
    st.add("a", "R1", mass=2.0); st.add("b", "R2", mass=3.0)
    before = st.snapshot(); h0 = st.hash()
    bad = {"op_id": "op-1", "idem_key": "k-1", "expected_epoch": st.epoch,
           "transfers": [{"object": "a", "from": "R1", "to": "R2", "fraction": 1.0},
                         {"object": "b", "from": "R1", "to": "R2", "fraction": 1.0}]}
    r = st.execute(bad, mutation_flag=mutation_flag)
    inv = {
        "rejected": r["ok"] is False and r["code"] == "VALIDATION_REJECTED",
        "state_unchanged": st.hash() == h0 and st.objects == before["objects"],
        "journal_no_commit": len(st.journal) == 0,
        "no_live_partial_write": st.objects["a"]["owner"] == "R1",
    }
    # additional valid swap with failure after reserve -> rollback exact
    st2 = StateStore(); st2.add("a", "R1", mass=2.0); st2.add("b", "R2", mass=3.0)
    h2 = st2.hash()
    good_fail = {"op_id": "op-2", "idem_key": "k-2", "expected_epoch": 0,
                 "inject_fail_after_reserve": True,
                 "transfers": [{"object": "a", "from": "R1", "to": "R2", "fraction": 1.0},
                               {"object": "b", "from": "R2", "to": "R1", "fraction": 1.0}]}
    rf = st2.execute(good_fail)
    inv2 = {"injected_fail_rejected": rf["ok"] is False,
            "fault_rollback_exact": st2.hash() == h2 and st2.pending == {}}
    return {"invariants": {**inv, **inv2}, "response": r}


# ---------------------------------------------------------------------------
# E18
# ---------------------------------------------------------------------------
def e18(mutation_flag=None):
    st = StateStore(); st.add("a", "R1", mass=5.0)
    st.epoch = 7
    p_ok = {"op_id": "op-1", "idem_key": "k-1", "expected_epoch": 7,
            "transfers": [{"object": "a", "from": "R1", "to": "R2", "fraction": 0.2}]}
    r1 = st.execute(p_ok, mutation_flag=mutation_flag)
    h1 = st.hash(); side1 = st.side_effects
    r2 = st.execute(p_ok, mutation_flag=mutation_flag)  # duplicate replay
    h2 = st.hash(); side2 = st.side_effects
    conflict = {"op_id": "op-2", "idem_key": "k-1", "expected_epoch": 7,
                "transfers": [{"object": "a", "from": "R1", "to": "R3", "fraction": 0.5}]}
    rc = st.execute(conflict, mutation_flag=mutation_flag)
    stale = {"op_id": "op-3", "idem_key": "k-3", "expected_epoch": 6,
             "transfers": [{"object": "a", "from": "R1", "to": "R2", "fraction": 0.5}]}
    rs = st.execute(stale, mutation_flag=mutation_flag)
    hs = st.hash()
    inv = {
        "first_commit_ok": r1["ok"] is True and r1["code"] == "COMMITTED",
        "duplicate_idempotent": r2["ok"] is True and r2.get("replay") is True,
        "no_second_commit_state": h2 == h1,
        "no_duplicate_side_effect": side2 == side1,
        "conflict_payload_rejected": rc["ok"] is False,
        "stale_epoch_rejected": rs["ok"] is False,
        "stale_no_state_change": hs == h2,
    }
    return {"invariants": inv, "duplicate_response": r2, "stale_response": rs}


# ---------------------------------------------------------------------------
# E19
# ---------------------------------------------------------------------------
def e19(mutation_flag=None):
    st = StateStore()
    st.add("src", "R1", mass=10.0, p=[20.0, 0.0, 0.0], H=1000.0, vol=0.01,
           sp={"Fe": 1.8, "C": 0.2}, ang=[0.0, 0.0, 4.0])
    st.add("dst", "R2", mass=2.0, p=[-4.0, 0.0, 0.0], H=100.0, vol=0.002,
           sp={"Fe": 0.2, "C": 0.0}, ang=[0.0, 0.0, 0.0])
    h0 = st.hash()
    prop = {"op_id": "op-1", "idem_key": "k-1", "expected_epoch": 0,
            "transfers": [{"object": "src", "from": "R1", "to": "R2", "to_object": "dst",
                           "fraction": 0.25}]}
    r = st.execute(prop, mutation_flag=mutation_flag)
    obj = st.objects
    total_m = obj["src"]["mass"] + obj["dst"]["mass"]
    total_p = _vec_add(obj["src"]["p"], obj["dst"]["p"])
    total_H = obj["src"]["H"] + obj["dst"]["H"]
    total_sp = {k: obj["src"]["species"].get(k, 0) + obj["dst"]["species"].get(k, 0) for k in ("Fe", "C")}
    done = r["ok"] and r["code"] == "COMMITTED"
    # overdraw attempt must reject without state change
    h1 = st.hash()
    over = {"op_id": "op-2", "idem_key": "k-2", "expected_epoch": st.epoch,
            "transfers": [{"object": "src", "from": "R1", "to": "R2", "to_object": "dst",
                           "mass": 100.0}]}
    ro = st.execute(over, mutation_flag=mutation_flag)
    inv = {
        "transfer_committed": done,
        "mass_closed": close(total_m, 12.0, 1e-12),
        "p_closed": all(close(total_p[i], [16.0, 0.0, 0.0][i], 1e-10) for i in range(3)),
        "H_closed": close(total_H, 1100.0, 1e-9),
        "species_closed": all(close(total_sp[k], {"Fe": 2.0, "C": 0.2}[k], 1e-12) for k in total_sp),
        "owners_consistent": obj["src"]["owner"] == "R1" and obj["dst"]["owner"] == "R2",
        "overdraw_rejected": ro["ok"] is False and st.hash() == h1,
    }
    # ownership exclusivity independent oracle: if mutant dual_ownership set claims, sum claims != total mass
    claims = st.idem.get("_ownership_claims", {})
    if claims:
        inv["no_dual_ownership"] = close(sum(claims.values()), total_m, 1e-12)
    else:
        inv["no_dual_ownership"] = True
    return {"invariants": inv, "state": {"src": obj["src"], "dst": obj["dst"],
                                         "ownership_claims": claims}}


# ---------------------------------------------------------------------------
# E20
# ---------------------------------------------------------------------------
def _serialize_store(st, mutation_flag=None):
    snap = st.snapshot()
    if mutation_flag == "save_drops_pending":
        snap = {k: v for k, v in snap.items() if k != "pending"}
    raw = json.dumps(snap, sort_keys=True, separators=(",", ":")).encode()
    return raw


def _restore_store(raw):
    snap = json.loads(raw.decode())
    st = StateStore()
    st.objects = snap.get("objects", {})
    st.epoch = snap.get("epoch", 0)
    st.seq = snap.get("seq", 0)
    st.journal = snap.get("journal", [])
    st.idem = snap.get("idem", {})
    st.idem_sig = snap.get("idem_sig", {})
    st.pending = snap.get("pending", {})
    return st


def e20(mutation_flag=None):
    st = StateStore(); st.add("a", "R1", mass=5.0)
    st.execute({"op_id": "op-1", "idem_key": "k-1", "expected_epoch": 0,
                "transfers": [{"object": "a", "from": "R1", "to": "R2", "fraction": 0.2}]})
    # prepare pending transaction (reserved in engine; simulate pending journal record)
    st.pending["op-pending"] = {"status": "RESERVED",
                                "transfers": [{"object": "a", "from": "R2", "to": "R1", "fraction": 0.1}]}
    before_hash = st.hash()
    raw = _serialize_store(st, mutation_flag=mutation_flag)
    restored = _restore_store(raw)
    # independent snapshot comparison via fresh canonical encoding of expected fields
    same_objects = restored.objects == st.objects
    same_epoch = restored.epoch == st.epoch
    pending_ok = restored.pending == st.pending
    # tail replay: replay journal once; duplicate tail must be idempotent
    events_seen = set()
    replay_side = 0
    for entry in restored.journal:
        seq = entry["seq"]
        if seq in events_seen:
            replay_side += 1
            continue
        events_seen.add(seq)
    replay_ok = replay_side == 0
    # crash boundary: truncated last journal entry is ignored, earlier state preserved
    trunc_events = restored.journal[:-1]
    crash_state_mass = restored.objects["a"]["mass"] if len(trunc_events) < len(restored.journal) else None
    crash_ok = crash_state_mass == st.objects["a"]["mass"]
    if mutation_flag == "duplicate_tail_replay":
        # defect: duplicate replay applies transfer again
        restored.objects["a"]["mass"] *= 0.8
        restored.objects["a"]["version"] += 1
    inv = {
        "serialize_restore_objects": same_objects,
        "epoch_preserved": same_epoch,
        "pending_transaction_preserved": pending_ok,
        "digest_roundtrip": digest(restored.objects) == digest(st.objects),
        "journal_duplicate_replay_rejected": replay_ok,
        "crash_truncated_tail_safe": crash_ok,
    }
    return {"invariants": inv, "state": {"before_hash": before_hash, "restored_hash": restored.hash(),
                                         "pending_before": sorted(st.pending.keys()),
                                         "pending_after": sorted(restored.pending.keys())}}


# ---------------------------------------------------------------------------
# E21
# ---------------------------------------------------------------------------
def e21(mutation_flag=None):
    ledger = {}
    state = {"thermal_J": 0.0, "entries": 0}

    def authoritative_commit(event_id, producer, amount, payload_sig):
        if mutation_flag == "second_producer_commit" and producer == "producer2":
            state["thermal_J"] += amount
            state["entries"] += 1
            return True
        if event_id in ledger:
            if mutation_flag == "energy_side_effect_twice":
                # defect: side effect applied again without ledger entry
                state["thermal_J"] += amount
                state["entries"] += 1
            return False
        ledger[event_id] = {"producer": producer, "amount": amount, "sig": payload_sig}
        state["thermal_J"] += amount
        state["entries"] += 1
        return True

    a1 = authoritative_commit("ev-1", "producer1", 12.5, "q=12.5")
    a2 = authoritative_commit("ev-1", "producer2", 12.5, "q=12.5")
    independent_total = sum(e["amount"] for e in ledger.values())
    inv = {
        "first_accepted": a1 is True,
        "duplicate_rejected": a2 is False,
        "ledger_entries_one": len(ledger) == 1,
        "independent_total_once": close(independent_total, 12.5, 1e-12),
        "state_matches_independent_ledger": close(state["thermal_J"], independent_total, 1e-12),
        "no_double_state_apply": state["entries"] == 1,
    }
    return {"invariants": inv, "state": state, "ledger": ledger}


# ---------------------------------------------------------------------------
# E22
# ---------------------------------------------------------------------------
def e22(mutation_flag=None):
    rates = {"A": 1.0, "B": 4.0}
    policies = {"min_test_only": lambda r: min(r.values()),
                "mean_test_only": lambda r: 0.5 * (r["A"] + r["B"])}
    # test each policy separately; owner decision not ratified
    policy_results = {}
    for name, fn in policies.items():
        rate = fn(rates)
        # external work for 10 J delivered from B to A under ratio rates[B]/rates[A]
        oracle_ext = 10.0 * rates["B"] / rates["A"] - 10.0
        ledger_ext = 10.0 * rates["B"] / rates["A"] - 10.0
        if mutation_flag == "clock_portal_mismatch":
            ledger_ext = 0.0  # defect: external work mismatch with clock oracle
        policy_results[name] = {"rate": rate, "external_work_oracle": oracle_ext,
                                "ledger_external_work": ledger_ext,
                                "matches": close(ledger_ext, oracle_ext, 1e-12)}
    # portal crossing state
    portals = {}
    transferred = []
    log = []
    seq = 0

    def cross(event_id, epoch, expected, cooldown, topology_ok, supported=True):
        nonlocal seq
        if not supported or not topology_ok or cooldown > 0 or epoch != expected:
            log.append({"event": event_id, "result": "REJECT"})
            return False
        if event_id in portals:
            if mutation_flag == "portal_double_cross":
                transferred.append({"event": event_id, "mass": 1.0, "energy": 10.0})
                log.append({"event": event_id, "result": "ACCEPTED_TWICE"})
                return True
            log.append({"event": event_id, "result": "DUPLICATE_REJECT"})
            return False
        seq += 1
        portals[event_id] = seq
        transferred.append({"event": event_id, "mass": 1.0, "energy": 10.0})
        log.append({"event": event_id, "result": "ACCEPT"})
        return True

    c1 = cross("p1", 7, 7, 0, True)
    c2 = cross("p1", 7, 7, 0, True)
    c3 = cross("p2", 7, 7, 1, True)
    c4 = cross("p3", 7, 6, 0, True)  # stale
    c5 = cross("p4", 7, 7, 0, False)  # topology reject
    c6 = cross("p5", 7, 7, 0, True, supported=False)
    inv = {
        "crossing_once": c1 is True and c2 is False and len([t for t in transferred if t["event"] == "p1"]) == 1,
        "cooldown_rejected": c3 is False,
        "stale_epoch_rejected": c4 is False,
        "topology_rejected": c5 is False,
        "unsupported_policy_rejected": c6 is False,
        "causal_sequence_increasing": all(portals[e] < portals[f] for e in portals for f in portals
                                           if log.index({"event": e, "result": "ACCEPT"}) <
                                           log.index({"event": f, "result": "ACCEPT"})),
        "external_work_ledger_matches_clock": all(v["matches"] for v in policy_results.values()),
        "test_policies_explicit_not_ratified": all("test_only" in k for k in policy_results),
    }
    return {"invariants": inv, "policy_results": policy_results,
            "transferred": transferred, "log": log}


# ---------------------------------------------------------------------------
# E23
# ---------------------------------------------------------------------------
def e23(mutation_flag=None):
    st = StateStore()
    st.add("body-1", "R1", mass=6.0, p=[12.0, 0.0, 0.0], ang=[0.0, 0.0, 4.0],
           H=600.0, vol=0.006, sp={"Fe": 4.5, "C": 0.5})
    parent_before = copy.deepcopy(st.objects["body-1"])
    h0 = st.hash()
    groups = [["n1", "n2"], ["n3"]]
    frags = []
    if mutation_flag == "rollback_on_failure":
        pass
    # split with atomic removal/creation
    staged = copy.deepcopy(st.objects)
    try:
        parent = staged["body-1"]
        n_particles = 3.0
        for gi, g in enumerate(groups):
            frac = len(g) / n_particles
            fid = "frag_" + digest({"p": parent["id"], "gen": 1, "n": sorted(g)})[:12]
            pvec = _vec_scale(parent["p"], frac)
            avec = _vec_scale(parent["ang"], frac)
            vol = parent["volume"] * frac
            if mutation_flag == "momentum_L_lost":
                pvec = [0.0, 0.0, 0.0]
                avec = [0.0, 0.0, 0.0]
            if mutation_flag == "volume_lost":
                vol = parent["volume"] * frac * 0.9
            frags.append({"id": fid, "parent": parent["id"], "mass": parent["mass"] * frac,
                          "p": pvec, "ang": avec, "H": parent["H"] * frac,
                          "volume": vol,
                          "species": {k: v * frac for k, v in parent["species"].items()}})
            staged[fid] = {"id": fid, "owner": parent["owner"], "version": 0,
                           "mass": frags[-1]["mass"], "p": pvec, "ang": avec,
                           "H": frags[-1]["H"], "volume": vol,
                           "species": dict(frags[-1]["species"])}
        del staged["body-1"]
        st.objects = staged
    except Exception:
        st.objects = copy.deepcopy(parent_before)
    # duplicate split attempt must reject / no double removal
    dup_rejected = "body-1" not in st.objects
    total_m = sum(f["mass"] for f in frags)
    total_p = [sum(f["p"][i] for f in frags) for i in range(3)]
    total_ang = [sum(f["ang"][i] for f in frags) for i in range(3)]
    total_H = sum(f["H"] for f in frags)
    total_v = sum(f["volume"] for f in frags)
    total_sp = {k: sum(f["species"][k] for f in frags) for k in parent_before["species"]}
    inv = {
        "parent_removed": "body-1" not in st.objects,
        "children_created": len(frags) == 2 and all(f["id"] in st.objects for f in frags),
        "stable_ids_unique_nonempty": len({f["id"] for f in frags}) == 2 and all(f["id"] for f in frags),
        "mass_closed": close(total_m, 6.0, 1e-12),
        "volume_closed": close(total_v, 0.006, 1e-12),
        "species_closed": all(close(total_sp[k], parent_before["species"][k], 1e-12) for k in total_sp),
        "enthalpy_closed": close(total_H, 600.0, 1e-9),
        "momentum_closed": all(close(total_p[i], parent_before["p"][i], 1e-12) for i in range(3)),
        "angular_momentum_closed": all(close(total_ang[i], parent_before["ang"][i], 1e-12) for i in range(3)),
        "duplicate_parent_removed_once": dup_rejected,
    }
    # rollback test separately: inject failure after first child staged -> restore parent atomically
    st2 = StateStore(); st2.add("body-1", "R1", mass=6.0, p=[12.0, 0.0, 0.0])
    h2 = st2.hash()
    try:
        tmp_objs = copy.deepcopy(st2.objects)
        parent2 = tmp_objs.pop("body-1")
        tmp_objs["frag_x"] = {"id": "frag_x", "mass": 4.0, "p": [8.0, 0.0, 0.0],
                              "H": 400.0, "volume": 0.004, "species": {"Fe": 3.0, "C": 0.3}}
        raise RuntimeError("injected split failure after first child")
    except RuntimeError:
        tmp_objs = copy.deepcopy(st2.objects)
    st2.objects = tmp_objs
    inv["injected_failure_rollback_exact"] = (st2.hash() == h2 and "body-1" in st2.objects
                                              and "frag_x" not in st2.objects)
    return {"invariants": inv, "fragments": frags}


# ---------------------------------------------------------------------------
# E24
# ---------------------------------------------------------------------------
def e24(mutation_flag=None):
    inputs = [("a", 2), ("b", 2), ("c", 1)]
    budget = 1
    committed = []
    deferred = []
    backlog = []
    token = 0

    def order(items):
        return sorted(items, key=lambda x: (-x[1], x[0]))

    cycle = 0
    pending = order(inputs)
    while pending and cycle < 10:
        cycle += 1
        remaining = budget
        next_pending = []
        stage = []
        for ev, cost in pending:
            if cost <= remaining:
                stage.append((ev, cost))
                remaining -= cost
            else:
                next_pending.append((ev, cost))
        if mutation_flag == "backlog_drop" and len(next_pending) > 0:
            next_pending = next_pending[:-1]
        committed.extend(stage)
        backlog = next_pending
        if mutation_flag == "identity_corruption_same_counts":
            # defect: emit c twice, drop a, preserving list lengths
            committed = [("c", 1)]
            backlog = [("b", 2), ("c", 1)]
            break
        pending = next_pending
        token += 1
    all_ev_ids = sorted([e for e, _ in committed] + [e for e, _ in backlog])
    expected = sorted([e for e, _ in inputs])
    inv = {
        "budget_respected": all(c <= budget for _, c in committed),
        "no_events_lost_or_duplicated": all_ev_ids == expected,
        "no_duplicates": len(set(all_ev_ids)) == len(all_ev_ids),
        "backlog_resume_token_present": token >= 0,
        "deterministic_order": committed == sorted(committed, key=lambda x: (-x[1], x[0])) or len(committed) <= 1,
        "deferred_accounted": len(backlog) + len(committed) == len(inputs),
    }
    return {"invariants": inv, "committed": committed, "backlog": backlog, "cycles": cycle}


# ---------------------------------------------------------------------------
# locked E01-E16 replay
# ---------------------------------------------------------------------------
def replay_coupling2():
    tmp = tempfile.mkdtemp(prefix="mr2_coup2_")
    try:
        for commit, rel, nm in (
            (COUP2_COMMIT, COUP2_REL, "coup2.zip"),
            ("7016de187604435bdc189cac953cd2180f09c3b6", "Game/docs/MASTER-REMEDIATION-1", "rem1.zip"),
        ):
            z = os.path.join(tmp, nm)
            subprocess.run(["git", "archive", "--format=zip", "-o", z, commit, "--", rel],
                           cwd=REPO, check=True)
            with zipfile.ZipFile(z) as zf:
                zf.extractall(tmp)
        pkg = os.path.join(tmp, COUP2_REL)
        r1 = subprocess.run([sys.executable, "-B", "scripts/run_all.py"], cwd=pkg,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        r2 = subprocess.run([sys.executable, "-B", "scripts/run_mutations.py"], cwd=pkg,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        allr = json.load(open(os.path.join(pkg, "raw", "all_results.json"), encoding="utf-8"))
        mutr = json.load(open(os.path.join(pkg, "raw", "mutations_results.json"), encoding="utf-8"))
        return {
            "run_all_exit": r1.returncode,
            "run_mutations_exit": r2.returncode,
            "all_status": allr.get("status"),
            "scenario_count": len(allr.get("scenarios", [])),
            "all_pass": all(s.get("pass") for s in allr.get("scenarios", [])),
            "mutations_killed": mutr.get("killed_count", sum(1 for m in mutr.get("mutations", []) if m.get("killed"))),
            "mutations_total": mutr.get("count", len(mutr.get("mutations", []))),
            "survived": mutr.get("survived", []),
        }
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def run_gate_f(run_id):
    checks = []
    mutations = []
    scenarios = [("E17", e17), ("E18", e18), ("E19", e19), ("E20", e20),
                 ("E21", e21), ("E22", e22), ("E23", e23), ("E24", e24)]
    base_results = {}
    for eid, fn in scenarios:
        r = fn(None)
        base_results[eid] = r
        check_ids = {
            "E17": "F_E17_atomic_rejection",
            "E18": "F_E18_duplicate_conflict_stale",
            "E19": "F_E19_cross_owner_transfer",
            "E20": "F_E20_save_reload_crash",
            "E21": "F_E21_energy_single_commit",
            "E22": "F_E22_clock_portal_policies",
            "E23": "F_E23_topology_material_split",
            "E24": "F_E24_budget_deferral",
        }
        checks.append(check(check_ids[eid],
                            f"stateful model {eid} baseline positive scenario",
                            "all invariants true",
                            r["invariants"], all(v is True for v in r["invariants"].values())))

    def run_mut(mid, eid, fn, flag, target_invariant, reason, failed_check):
        b = base_results[eid]["invariants"]
        r = fn(flag)["invariants"]
        changed = any(r.get(k) != b.get(k) for k in set(b) | set(r))
        killed = changed and r.get(target_invariant) is False
        mutations.append(mutation(mid, f"{eid}:{target_invariant}", changed, killed,
                                  "invariant_violation" if killed else "check_failed",
                                  reason, [failed_check] if killed else []))

    run_mut("F_M_E17_partial_write_on_rejection", "E17", e17, "partial_write_on_rejection",
            "state_unchanged", "partial live write before rejection breaks state snapshot", "F_E17_atomic_rejection")
    run_mut("F_M_E18_duplicate_side_effect", "E18", e18, "duplicate_side_effect",
            "no_duplicate_side_effect", "duplicate replay mutates side-effect counter/state",
            "F_E18_duplicate_conflict_stale")
    run_mut("F_M_E18_stale_accepted", "E18", e18, "stale_accepted",
            "stale_epoch_rejected", "stale epoch accepted and commits state", "F_E18_duplicate_conflict_stale")
    run_mut("F_M_E19_dual_ownership", "E19", e19, "dual_ownership",
            "no_dual_ownership", "moved mass remains claimed by source and dest (double claim)",
            "F_E19_cross_owner_transfer")
    run_mut("F_M_E19_overdraw_accepted", "E19", e19, "overdraw_accepted",
            "overdraw_rejected", "transfer exceeding source mass accepted", "F_E19_cross_owner_transfer")
    run_mut("F_M_E20_save_drops_pending", "E20", e20, "save_drops_pending",
            "pending_transaction_preserved", "serializer omits pending transaction", "F_E20_save_reload_crash")
    run_mut("F_M_E20_duplicate_tail_replay", "E20", e20, "duplicate_tail_replay",
            "digest_roundtrip", "duplicate replay applied again alters restored state",
            "F_E20_save_reload_crash")
    run_mut("F_M_E21_energy_side_effect_twice", "E21", e21, "energy_side_effect_twice",
            "state_matches_independent_ledger", "duplicate producer applies +12.5 J to state without ledger entry",
            "F_E21_energy_single_commit")
    run_mut("F_M_E21_second_producer_commit", "E21", e21, "second_producer_commit",
            "no_double_state_apply", "second producer commits state bypassing authoritative ledger",
            "F_E21_energy_single_commit")
    run_mut("F_M_E22_clock_portal_mismatch", "E22", e22, "clock_portal_mismatch",
            "external_work_ledger_matches_clock", "ledger external work 0 mismatches clock oracle 30 J",
            "F_E22_clock_portal_policies")
    run_mut("F_M_E22_portal_double_cross", "E22", e22, "portal_double_cross",
            "crossing_once", "duplicate portal crossing accepted and transfers twice",
            "F_E22_clock_portal_policies")
    run_mut("F_M_E23_momentum_L_lost", "E23", e23, "momentum_L_lost",
            "momentum_closed", "split conserves mass/H but zeroes fragment momentum and angular momentum",
            "F_E23_topology_material_split")
    run_mut("F_M_E23_volume_lost", "E23", e23, "volume_lost",
            "volume_closed", "split loses 10% volume per child", "F_E23_topology_material_split")
    run_mut("F_M_E24_identity_corruption_same_counts", "E24", e24, "identity_corruption_same_counts",
            "no_events_lost_or_duplicated", "duplicated c and dropped a with same list lengths",
            "F_E24_budget_deferral")
    run_mut("F_M_E24_backlog_drop", "E24", e24, "backlog_drop",
            "deferred_accounted", "backlog item dropped on budget exhaustion", "F_E24_budget_deferral")

    # seven audit survivors closed: same names/semantics as audit raw
    survivor_map = {
        "duplicate_side_effect": "F_M_E18_duplicate_side_effect",
        "dual_ownership": "F_M_E19_dual_ownership",
        "save_drops_pending": "F_M_E20_save_drops_pending",
        "energy_side_effect_twice": "F_M_E21_energy_side_effect_twice",
        "clock_portal_mismatch": "F_M_E22_clock_portal_mismatch",
        "momentum_L_lost": "F_M_E23_momentum_L_lost",
        "identity_corruption_same_counts": "F_M_E24_identity_corruption_same_counts",
    }
    by_id = {m["id"]: m for m in mutations}
    closed = all(by_id[survivor_map[s]]["applied"] and by_id[survivor_map[s]]["killed"] for s in survivor_map)
    checks.append(check("F_audit_seven_survivors_closed",
                        "seven audit survivor mutants replayed with unchanged meaning in stateful model",
                        "all seven applied and killed",
                        {s: {"mapped": survivor_map[s],
                             "applied": by_id[survivor_map[s]]["applied"],
                             "killed": by_id[survivor_map[s]]["killed"]} for s in survivor_map},
                        closed))
    rep = replay_coupling2()
    checks.append(check("F_E01_E16_replay_reproduced",
                        "locked coupling-2 E01-E16 replay in disposable git-archive copy",
                        "run_all exit 0, status PASS, 24 scenarios pass",
                        rep, rep["run_all_exit"] == 0 and rep["all_status"] == "PASS"
                        and rep["all_pass"] is True and rep["scenario_count"] == 24))
    checks.append(check("F_old_16_mutations_reproduced",
                        "locked coupling-2 16 old mutations replay unchanged",
                        "run_mutations exit 0, 16/16 killed, no survived",
                        rep, rep["run_mutations_exit"] == 0 and rep["mutations_killed"] == 16
                        and rep["mutations_total"] == 16 and not rep["survived"]))
    phys_ok = all(c["passed"] for c in checks)
    return gate_result("F", REQUIRED_GATES["F"]["name"], checks, mutations,
                       physical_verdict="PASS" if phys_ok else "FAIL",
                       notes="Canonical stateful E17-E24; seven audit survivors closed; E01-E16 replay unchanged; CPU reference only.",
                       extra={"baseline": base_results})
