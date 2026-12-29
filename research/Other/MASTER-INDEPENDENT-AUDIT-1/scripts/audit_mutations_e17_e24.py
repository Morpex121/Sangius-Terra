#!/usr/bin/env python3
"""Audit-only mutation analysis for E17-E24 (S17-S24 duplicate labels).

We replay the exact assertion logic from MASTER-REMEDIATION-1
src/python/remediation_lib.py:run_new_scenarios on audit-only copy models so
that real state transitions and side effects exist; each E17-E24 gets at least
one substantive defect mutation. Original package and tests are not modified.
"""
from __future__ import annotations

import hashlib
import json
import os

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(PKG, "raw")


def canon(x):
    return json.dumps(x, sort_keys=True, separators=(",", ":"), ensure_ascii=False)


def digest(x):
    return hashlib.sha256(canon(x).encode("utf-8")).hexdigest()


def close(a, b, rel=1e-9, abs_=1e-12):
    return abs(a - b) <= max(abs_, rel * max(abs(a), abs(b)))


def e17(mutation=None):
    state = {"a": {"owner": "R1", "m": 2.0}, "b": {"owner": "R2", "m": 3.0}}
    before = json.loads(json.dumps(state))
    snap = digest(state)
    proposal = [{"obj": "a", "from": "R1", "to": "R2"},
                {"obj": "b", "from": "R1", "to": "R2"}]
    ok = all(state[t["obj"]]["owner"] == t["from"] for t in proposal) \
        and len({t["obj"] for t in proposal}) == len(proposal)
    applied_transfers = []
    if not ok:
        if mutation == "partial_write_on_rejection":
            # bug: first transfer written before second validation fails
            state["a"]["owner"] = "R2"
            applied_transfers.append("a")
    atomic_ok = (not ok) and digest(state) == snap   # ORIGINAL check unchanged
    oracle = {"state_before_equals_after": state == before,
              "no_side_effects_on_rejection": applied_transfers == []}
    return {"scenario": "E17", "original_check": {"S17_atomic_rejection": atomic_ok},
            "original_pass": atomic_ok, "mutation": mutation,
            "state_before": before, "state_after": state,
            "side_effects": {"applied_transfers": applied_transfers},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


def e18(mutation=None):
    applied = {}
    side_effect_count = 0
    epoch = 7

    def apply(ev, key, exp):
        nonlocal side_effect_count
        if key in applied:
            if mutation == "duplicate_side_effect":
                side_effect_count += 1       # duplicate re-applies side effect
            return "IDEMPOTENT"
        if exp != epoch:
            if mutation == "stale_accepted":
                applied[key] = ev
                side_effect_count += 1
                return "COMMITTED"
            return "STALE"
        applied[key] = ev
        side_effect_count += 1
        return "COMMITTED"

    stale_ok = apply("e1", "k1", 6) == "STALE"
    first = apply("e2", "k2", 7) == "COMMITTED"
    dup = apply("e2", "k2", 7) == "IDEMPOTENT" and len(applied) == 1
    orig_ok = stale_ok and first and dup               # ORIGINAL check unchanged
    oracle = {"side_effect_applied_once": side_effect_count == 1,
              "stale_not_applied": "k1" not in applied}
    return {"scenario": "E18", "original_check": {"S18_duplicate_stale": orig_ok},
            "original_pass": orig_ok, "mutation": mutation,
            "state_before": {"epoch": epoch, "applied": {}},
            "state_after": {"epoch": epoch, "applied": sorted(applied.keys())},
            "side_effects": {"side_effect_count": side_effect_count},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


def e19(mutation=None):
    src = {"owner": "R1", "m": 10.0, "p": 20.0, "H": 1000.0, "sp": {"Fe": 1.8, "C": 0.2}}
    dst = {"owner": "R2", "m": 2.0, "p": -4.0, "H": 100.0, "sp": {"Fe": 0.2, "C": 0.0}}
    before_owners = {"R1_m": src["m"], "R2_m": dst["m"]}
    frac = 0.25
    moved = {"m": src["m"] * frac, "p": src["p"] * frac, "H": src["H"] * frac,
             "sp": {k: v * frac for k, v in src["sp"].items()}}
    src2 = {"owner": "R1", "m": src["m"] - moved["m"], "p": src["p"] - moved["p"],
            "H": src["H"] - moved["H"],
            "sp": {k: src["sp"][k] - moved["sp"][k] for k in src["sp"]}}
    dst2 = {"owner": "R2", "m": dst["m"] + moved["m"], "p": dst["p"] + moved["p"],
            "H": dst["H"] + moved["H"],
            "sp": {k: dst["sp"].get(k, 0.0) + moved["sp"][k] for k in moved["sp"]}}
    claims = {"R1": src2["m"], "R2": dst2["m"]}
    if mutation == "dual_ownership":
        # defect: destination claims the moved quanta twice / source still claims them
        needs = {"R1": 2.0, "R2": dst2["m"]}
        needs["R2"] = dst2["m"] + moved["m"]      # double-claimed moved mass
        claims = needs
    elif mutation == "mass_leak":
        dst2["m"] = dst["m"]
        claims = {"R1": src2["m"], "R2": dst2["m"]}
    cross_ok = close(src2["m"] + dst2["m"], 12.0) and close(src2["p"] + dst2["p"], 16.0) \
        and close(src2["H"] + dst2["H"], 1100.0) \
        and all(close(src2["sp"][k] + dst2["sp"][k], src["sp"][k] + dst["sp"][k])
                for k in src["sp"])                  # ORIGINAL check unchanged
    total_owner_claims = sum(claims.values())
    total_physical_mass = src2["m"] + dst2["m"]
    oracle = {"single_owner_total_equals_mass": close(total_owner_claims, 12.0),
              "owner_exclusive": close(claims["R1"] + claims["R2"], 12.0)
              and close(claims["R2"], 2.5),
              "mass_conserved": close(total_physical_mass, 12.0)}
    return {"scenario": "E19", "original_check": {"S19_cross_owner_transfer": cross_ok},
            "original_pass": cross_ok, "mutation": mutation,
            "state_before": before_owners,
            "state_after": {"src2_owner_m": claims["R1"], "dst2_owner_m": claims["R2"],
                            "physical_mass_total": total_physical_mass},
            "side_effects": {"ownership_claims": claims},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


def e20(mutation=None):
    epoch = 7
    objects = {"a": {"owner": "R1", "m": 2.0}, "b": {"owner": "R2", "m": 3.0}}
    pending = {"id": "tx-9", "status": "PENDING", "ops": [{"obj": "a", "to": "R2"}]}
    state = {"epoch": epoch, "objects": objects, "next_seq": 42, "pending": pending}
    save_state = dict(state)
    if mutation == "save_drops_pending":
        save_state = {k: v for k, v in state.items() if k != "pending"}
    h = digest(save_state)
    reloaded = json.loads(canon(save_state))
    if mutation == "reload_epoch_corrupt":
        reloaded["epoch"] = 8
    save_ok = digest(reloaded) == h and reloaded["epoch"] == epoch   # ORIGINAL unchanged
    oracle = {"pending_transaction_preserved": reloaded.get("pending") == pending,
              "epoch_preserved": reloaded.get("epoch") == epoch,
              "digest_consistent": digest(reloaded) == h}
    return {"scenario": "E20", "original_check": {"S20_save_reload": save_ok},
            "original_pass": save_ok, "mutation": mutation,
            "state_before": {"epoch": epoch, "pending": pending["id"]},
            "state_after": {"epoch": reloaded.get("epoch"),
                            "pending": (reloaded.get("pending") or {}).get("id")},
            "side_effects": {"saved_keys": sorted(save_state.keys())},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


def e21(mutation=None):
    field_work = 5.0
    entries = []
    seen = set()
    system_energy = 0.0

    def record_work(tag, j):
        nonlocal system_energy
        if tag in seen:
            if mutation == "energy_side_effect_twice":
                system_energy += j           # defect: state energy applied twice
                return False
            if mutation == "energy_ledger_twice":
                entries.append(j)
            return False
        seen.add(tag)
        entries.append(j)
        system_energy += j
        return True

    record_work("wf-1", field_work)
    record_work("wf-1", field_work)
    energy_ok = close(sum(entries), field_work)         # ORIGINAL check unchanged
    oracle = {"system_energy_once": close(system_energy, field_work),
              "ledger_once": close(sum(entries), field_work)}
    return {"scenario": "E21", "original_check": {"S21_energy_double_counting": energy_ok},
            "original_pass": energy_ok, "mutation": mutation,
            "state_before": {"system_energy": 0.0, "entries": []},
            "state_after": {"system_energy": system_energy, "entries": entries},
            "side_effects": {"seen": sorted(seen)},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


def e22(mutation=None):
    rates = {"A": 1.0, "B": 4.0}
    delivered = 10.0 * rates["B"] / rates["A"]
    ext = delivered - 10.0
    clock_ok = close(ext, 30.0)                         # ORIGINAL check unchanged
    portals = set()
    ledger_external_work = 0.0
    transfer_state = {"mass_kg": 10.0, "energy_transferred_J": 0.0}

    def cross(event, cooldown, topology_ok):
        nonlocal ledger_external_work
        if mutation == "portal_double_accept" and event == "p1" and event in portals:
            # returns True again although set size stays 1
            return True
        if not topology_ok or event in portals or cooldown > 0:
            return False
        portals.add(event)
        if mutation == "clock_portal_mismatch":
            ledger_external_work += 0.0   # defect: external work omitted/mismatched
        else:
            ledger_external_work += ext
        return True

    portal_ok = cross("p1", 0, True) and (not cross("p1", 0, True)) \
        and (not cross("p2", 1, True)) and (not cross("p3", 0, False)) \
        and len(portals) == 1                               # ORIGINAL check unchanged
    oracle = {"external_work_matches_clock_oracle": close(ledger_external_work, 30.0),
              "single_portal_transfer": len(portals) == 1}
    return {"scenario": "E22", "original_check": {"S22_clock_portal": clock_ok and portal_ok},
            "original_pass": clock_ok and portal_ok, "mutation": mutation,
            "state_before": {"external_work_J": 0.0, "portals": []},
            "state_after": {"external_work_J": ledger_external_work,
                            "portals": sorted(portals)},
            "side_effects": {"rates": rates, "delivered_J": delivered},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


def e23(mutation=None):
    parent = {"id": "body-1", "gen": 1, "m": 6.0, "sp": {"Fe": 4.5, "C": 0.5},
              "H": 600.0, "p": (12.0, 0.0, 0.0), "L": (0.0, 0.0, 4.0),
              "I": 2.5}
    groups = [["n1", "n2"], ["n3"]]
    frags = []
    for g in groups:
        frac = len(g) / 3.0
        if mutation == "mass_loss" and g == groups[1]:
            frac = 0.2
        fid = "frag_" + digest({"p": parent["id"], "g": parent["gen"],
                                "n": sorted(g)})[:12]
        if mutation == "momentum_L_lost":
            p_frag = (0.0, 0.0, 0.0)
            L_frag = (0.0, 0.0, 0.0)
        else:
            p_frag = tuple(x * frac for x in parent["p"])
            L_frag = tuple(x * frac for x in parent["L"])
        frags.append({"id": fid, "m": parent["m"] * frac,
                      "sp": {k: parent["sp"][k] * frac for k in parent["sp"]},
                      "H": parent["H"] * frac, "p": p_frag, "L": L_frag,
                      "I": parent["I"] * frac})
    topo_ok = all(f["id"] for f in frags) and len({f["id"] for f in frags}) == 2 \
        and close(sum(f["m"] for f in frags), 6.0) \
        and all(close(sum(f["sp"][k] for f in frags), parent["sp"][k])
                for k in parent["sp"]) \
        and close(sum(f["H"] for f in frags), 600.0)   # ORIGINAL check unchanged
    oracle = {"mass_closed": close(sum(f["m"] for f in frags), 6.0),
              "momentum_closed": all(close(sum(f["p"][k] for f in frags), parent["p"][k])
                                     for k in range(3)),
              "angular_momentum_closed": all(
                  close(sum(f["L"][k] for f in frags), parent["L"][k]) for k in range(3)),
              "species_closed": all(
                  close(sum(f["sp"][k] for f in frags), parent["sp"][k]) for k in parent["sp"]),
              "enthalpy_closed": close(sum(f["H"] for f in frags), 600.0)}
    return {"scenario": "E23", "original_check": {"S23_topology_material_split": topo_ok},
            "original_pass": topo_ok, "mutation": mutation,
            "state_before": {"m": 6.0, "p": parent["p"], "L": parent["L"], "H": 600.0},
            "state_after": {"m": sum(f["m"] for f in frags),
                            "p": [sum(f["p"][k] for f in frags) for k in range(3)],
                            "L": [sum(f["L"][k] for f in frags) for k in range(3)],
                            "H": sum(f["H"] for f in frags)},
            "side_effects": {"fragment_count": len(frags)},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


def e24(mutation=None):
    items = sorted([("a", 2), ("b", 2), ("c", 1)], key=lambda x: (-x[1], x[0]))
    budget = 1
    deferred = [it for it in items if it[1] <= budget]
    backlog = [it for it in items if it[1] > budget]
    if mutation == "backlog_drop":
        backlog = backlog[:-1]
    elif mutation == "deferred_duplicate":
        deferred = deferred + [deferred[0]]
    elif mutation == "identity_corruption_same_counts":
        # defect: duplicate 'c' and drop 'a'; same lengths as baseline
        deferred = [items[2]]
        backlog = [items[1], items[2]]
    budget_ok = len(deferred) == 1 and len(backlog) == 2 \
        and len(deferred) + len(backlog) == len(items)      # ORIGINAL check unchanged
    emitted = sorted([x[0] for x in deferred + backlog])
    expected = sorted([x[0] for x in [("a", 2), ("b", 2), ("c", 1)]])
    oracle = {"multiset_conserved": emitted == expected,
              "no_duplicate": len(set(emitted)) == len(emitted),
              "all_events_accounted": len(emitted) == 3,
              "budget_respected": all(it[1] <= budget for it in deferred)}
    return {"scenario": "E24", "original_check": {"S24_budget_deferral": budget_ok},
            "original_pass": budget_ok, "mutation": mutation,
            "state_before": {"items": items, "budget": budget},
            "state_after": {"deferred": deferred, "backlog": backlog},
            "side_effects": {"emitted_ids": emitted},
            "independent_oracle": oracle,
            "oracle_pass": all(oracle.values()),
            "defect_present": not all(oracle.values())}


CASES = [
    ("E17", e17, ["partial_write_on_rejection"]),
    ("E18", e18, ["stale_accepted", "duplicate_side_effect"]),
    ("E19", e19, ["dual_ownership", "mass_leak"]),
    ("E20", e20, ["save_drops_pending", "reload_epoch_corrupt"]),
    ("E21", e21, ["energy_side_effect_twice", "energy_ledger_twice"]),
    ("E22", e22, ["clock_portal_mismatch", "portal_double_accept"]),
    ("E23", e23, ["momentum_L_lost", "mass_loss"]),
    ("E24", e24, ["identity_corruption_same_counts", "backlog_drop", "deferred_duplicate"]),
]


def main():
    os.makedirs(RAW, exist_ok=True)
    out = {"schema": "master-independent-audit-1.e17-e24-mutations.v1",
           "note": ("Audit-only copy of remediation_lib:run_new_scenarios assertion logic "
                    "with explicit state/side-effect models; original tests unmodified. "
                    "SURVIVED = original assertion passes although independent oracle detects defect."),
           "results": []}
    for eid, fn, muts in CASES:
        base = fn(None)
        row = {"scenario": eid, "baseline_original_pass": base["original_pass"],
               "baseline_oracle_pass": base["oracle_pass"], "mutations": []}
        for m in muts:
            r = fn(m)
            killed = base["original_pass"] and not r["original_pass"]
            survived = base["original_pass"] and r["original_pass"] and not r["oracle_pass"]
            row["mutations"].append({
                "mutation": m, "original_check_result": r["original_check"],
                "original_test_pass": r["original_pass"],
                "independent_oracle": r["independent_oracle"],
                "independent_oracle_pass": r["oracle_pass"],
                "state_before": r["state_before"], "state_after": r["state_after"],
                "side_effects": r["side_effects"],
                "killed": killed, "survived": survived,
                "verdict": "KILLED" if killed else ("SURVIVED" if survived else "UNCHANGED"),
            })
        out["results"].append(row)
    summary = {}
    for row in out["results"]:
        summary[row["scenario"]] = {m["mutation"]: m["verdict"] for m in row["mutations"]}
    out["summary"] = summary
    out["survived_count"] = sum(1 for row in out["results"]
                                for m in row["mutations"] if m["survived"])
    p = os.path.join(RAW, "e17_e24_mutations.json")
    with open(p, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    print("wrote", p)
    for k, v in summary.items():
        print(k, v)
    print("SURVIVED_COUNT", out["survived_count"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
