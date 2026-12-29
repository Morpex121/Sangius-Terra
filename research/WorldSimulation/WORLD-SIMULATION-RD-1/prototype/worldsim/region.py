"""Region save/load with a moving object crossing a region boundary exactly once."""
from __future__ import annotations

import copy
import json
from typing import Any

from .canonical import canonical_bytes, stable_id, state_hash
from . import faults

OBJECT_ID = stable_id("ent", "worldsim/moving-object/v1", {"name": "caravan_0"})


def new_world(object_id: str = OBJECT_ID) -> dict:
    return {
        "schema_version": 1,
        "time_s": 0.0,
        "object": {
            "id": object_id,
            "x_m": -50.0,
            "v_m_s": 20.0,
            "mass_kg": 100.0,
            "cargo_kg": 50.0,
            "region": "R_A",
        },
        "regions": {
            "R_A": {"objects": {object_id: {"x_m": -50.0, "mass_kg": 100.0, "cargo_kg": 50.0}}, "cargo_kg": 50.0},
            "R_B": {"objects": {}, "cargo_kg": 0.0},
        },
        "transfers": [],
    }


def region_of_x(x_m: float) -> str:
    return "R_A" if x_m < 0.0 else "R_B"


def _do_transfer(state: dict, src: str, dst: str, crossing_time: float) -> None:
    obj = state["object"]
    oid = obj["id"]
    cargo = float(obj["cargo_kg"])
    src_reg = state["regions"][src]
    dst_reg = state["regions"][dst]
    src_obj = src_reg["objects"].pop(oid, None)
    if src_obj is None:
        return
    dst_reg["objects"][oid] = copy.deepcopy(src_obj)
    src_reg["cargo_kg"] = float(src_reg["cargo_kg"]) - cargo
    dst_reg["cargo_kg"] = float(dst_reg["cargo_kg"]) + cargo
    if faults.is_fault("region_cross_duplicate"):
        # Mutant: cargo credited twice and a duplicate transfer record is emitted.
        dst_reg["cargo_kg"] = float(dst_reg["cargo_kg"]) + cargo
    obj["region"] = dst
    for _ in range(2 if faults.is_fault("region_cross_duplicate") else 1):
        state["transfers"].append({
            "event_id": stable_id("rgt", "worldsim/region-transfer/v1",
                                  {"object": oid, "from": src, "to": dst, "time_s": round(crossing_time, 9)}),
            "object_id": oid,
            "from": src,
            "to": dst,
            "time_s": crossing_time,
            "cargo_kg": cargo,
        })


def advance_to(state: dict, t_target: float) -> dict:
    """Advance moving object analytically to absolute time t_target."""
    t0 = float(state["time_s"])
    if t_target < t0 - 1e-12:
        raise ValueError("time must not go backwards")
    obj = state["object"]
    v = float(obj["v_m_s"])
    x0 = float(obj["x_m"])
    x1 = x0 + v * (t_target - t0)
    if x0 < 0.0 <= x1:
        tc = t0 + (-x0) / v
        _do_transfer(state, "R_A", "R_B", tc)
    elif x0 >= 0.0 > x1:
        tc = t0 + x0 / (-v)
        _do_transfer(state, "R_B", "R_A", tc)
    obj["x_m"] = x1
    obj["region"] = region_of_x(x1)
    # Keep per-region object position synchronized for the region that owns it.
    reg = state["regions"][obj["region"]]
    if obj["id"] in reg["objects"]:
        reg["objects"][obj["id"]]["x_m"] = x1
    else:
        # Defensive repair: ensure membership matches region_of_x (only meaningful outside mutant paths).
        for rid, r in state["regions"].items():
            if obj["id"] in r["objects"]:
                r["objects"].pop(obj["id"])
        reg["objects"][obj["id"]] = {"x_m": x1, "mass_kg": obj["mass_kg"], "cargo_kg": obj["cargo_kg"]}
    state["time_s"] = float(t_target)
    return state


def serialize_state(state: dict) -> bytes:
    return canonical_bytes(state)


def deserialize_state(data: bytes | str) -> dict:
    if isinstance(data, bytes):
        data = data.decode("utf-8")
    return json.loads(data)


def snapshot_view(state: dict) -> dict:
    return {"schema_version": state["schema_version"], "time_s": state["time_s"],
            "object": copy.deepcopy(state["object"]), "regions": copy.deepcopy(state["regions"]),
            "transfers": copy.deepcopy(state["transfers"])}


def world_hash(state: dict) -> str:
    return state_hash(state)


def total_cargo(state: dict) -> float:
    return sum(float(r["cargo_kg"]) for r in state["regions"].values())


def object_membership_count(state: dict) -> int:
    oid = state["object"]["id"]
    return sum(1 for r in state["regions"].values() if oid in r["objects"])
