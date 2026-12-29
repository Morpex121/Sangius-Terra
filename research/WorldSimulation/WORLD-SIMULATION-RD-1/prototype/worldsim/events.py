"""Event-sourced journal, snapshot/replay, idempotency, schema migration."""
from __future__ import annotations

import copy
from typing import Any

from .canonical import canonical_json, sha256_hex, stable_id, state_hash
from . import faults

GENESIS_HASH = "0" * 64
CURRENT_SNAPSHOT_SCHEMA = 2


class EventError(ValueError):
    pass


class ConflictError(EventError):
    pass


class OutOfOrderError(EventError):
    pass


class ChainError(EventError):
    pass


class UnsupportedSchemaVersion(EventError):
    pass


class SchemaError(EventError):
    pass


def event_digest(event_type: str, payload: Any) -> str:
    return sha256_hex(canonical_json({"type": event_type, "payload": payload}))


def make_event(event_type: str, payload: dict, time_s: float, idempotency_key: str | None = None,
               stream: str = "world") -> dict:
    if not isinstance(payload, dict):
        raise EventError("payload must be a dict")
    key = idempotency_key or ("body:" + event_digest(event_type, payload))
    event_id = stable_id("evt", "worldsim/event/v1", {"stream": stream, "idempotency_key": key})
    return {
        "schema": 1,
        "stream": stream,
        "event_id": event_id,
        "idempotency_key": key,
        "time_s": float(time_s),
        "type": event_type,
        "payload": copy.deepcopy(payload),
    }


def _event_hash(prev_hash: str, stored_without_hash: dict) -> str:
    if faults.is_fault("event_skip_hash_chain"):
        return "0" * 64
    return sha256_hex(prev_hash + "|" + canonical_json(stored_without_hash))


def _body_without_hash(stored: dict) -> dict:
    return {k: v for k, v in stored.items() if k not in ("prev_hash", "event_hash")}


class EventLog:
    def __init__(self, stream: str = "world"):
        self.stream = stream
        self.events: list[dict] = []
        self.head_hash = GENESIS_HASH
        self.seen: dict[str, dict] = {}
        self.key_index: dict[str, tuple[str, str]] = {}

    @property
    def next_seq(self) -> int:
        return len(self.events) + 1

    def append(self, event: dict, expected_seq: int | None = None) -> dict:
        if event.get("schema") != 1:
            raise UnsupportedSchemaVersion(f"unsupported event schema: {event.get('schema')!r}")
        if event.get("stream") != self.stream:
            raise EventError("event stream mismatch")
        etype = event["type"]
        payload = event["payload"]
        key = event.get("idempotency_key") or ("body:" + event_digest(etype, payload))
        eid = event.get("event_id") or stable_id("evt", "worldsim/event/v1", {"stream": self.stream, "idempotency_key": key})
        digest = event_digest(etype, payload)
        if not faults.is_fault("event_no_dedupe"):
            if eid in self.seen:
                old = self.seen[eid]
                if old["digest"] != digest:
                    raise ConflictError(f"event_id {eid} reused with different payload")
                return {"status": "duplicate_noop", "seq": old["seq"], "event_id": eid}
            if key in self.key_index:
                old_eid, old_digest = self.key_index[key]
                if old_digest != digest:
                    raise ConflictError(f"idempotency_key {key} reused with different payload")
                return {"status": "duplicate_noop", "seq": self.seen[old_eid]["seq"], "event_id": old_eid}
            if expected_seq is not None and expected_seq != self.next_seq:
                raise OutOfOrderError(f"expected seq {expected_seq}, next is {self.next_seq}")
            if event.get("seq") is not None and event["seq"] != self.next_seq:
                raise OutOfOrderError(f"event seq {event['seq']} != expected {self.next_seq}")
        seq = self.next_seq
        stored = {
            "schema": 1,
            "stream": self.stream,
            "seq": seq,
            "event_id": eid,
            "idempotency_key": key,
            "time_s": float(event["time_s"]),
            "type": etype,
            "payload": copy.deepcopy(payload),
            "prev_hash": self.head_hash,
        }
        stored["event_hash"] = _event_hash(self.head_hash, _body_without_hash(stored))
        self.events.append(stored)
        self.head_hash = stored["event_hash"]
        self.seen.setdefault(eid, {"digest": digest, "seq": seq})
        self.key_index.setdefault(key, (eid, digest))
        return {"status": "appended", "seq": seq, "event_id": eid, "event_hash": stored["event_hash"]}

    def verify(self) -> str:
        return verify_chain(self.events, expected_first_seq=1, expected_prev=GENESIS_HASH)

    def tail_after(self, seq: int) -> list[dict]:
        return [e for e in self.events if e["seq"] > seq]

    def to_dict(self) -> dict:
        return {"schema": 1, "stream": self.stream, "head_hash": self.head_hash, "events": copy.deepcopy(self.events)}


def verify_chain(events: list[dict], expected_first_seq: int = 1, expected_prev: str = GENESIS_HASH) -> str:
    prev = expected_prev
    seq = expected_first_seq
    skip_hash = faults.is_fault("event_skip_hash_chain")
    seen_ids: set[str] = set()
    for ev in events:
        if ev.get("schema") != 1:
            raise UnsupportedSchemaVersion(f"unsupported event schema {ev.get('schema')!r}")
        if ev.get("seq") != seq:
            raise OutOfOrderError(f"out-of-order event: expected seq {seq}, got {ev.get('seq')}")
        if not skip_hash:
            if ev.get("prev_hash") != prev:
                raise ChainError(f"prev_hash mismatch at seq {seq}")
            if ev.get("event_id") in seen_ids:
                raise ConflictError(f"duplicate event_id in log at seq {seq}")
            body = _body_without_hash(ev)
            expected_hash = sha256_hex(prev + "|" + canonical_json(body))
            if ev.get("event_hash") != expected_hash:
                raise ChainError(f"event hash mismatch at seq {seq} (tampered payload or hash)")
            expected_id = stable_id("evt", "worldsim/event/v1",
                                    {"stream": ev.get("stream"), "idempotency_key": ev.get("idempotency_key")})
            if ev.get("event_id") != expected_id:
                raise ChainError(f"event_id mismatch at seq {seq} (tampered payload)")
        else:
            # Mutant: validation accepts anything in contiguous sequence.
            body = _body_without_hash(ev)
            _ = body
        seen_ids.add(ev.get("event_id"))
        prev = ev.get("event_hash", prev)
        seq += 1
    return prev


def new_state() -> dict:
    return {"time_s": 0.0, "entities": {}, "stocks": {}, "applied": []}


def apply_event(state: dict, event: dict) -> dict:
    """Apply one event idempotently by event_id."""
    eid = event["event_id"]
    if not faults.is_fault("event_no_dedupe"):
        if eid in state["applied"]:
            return state
    t = event["type"]
    p = event["payload"]
    if t == "entity.created":
        state["entities"][p["id"]] = {"x_m": float(p["x_m"]), "region": p["region"]}
    elif t == "entity.moved":
        if p["id"] not in state["entities"]:
            raise EventError(f"unknown entity {p['id']}")
        state["entities"][p["id"]]["x_m"] = float(p["x_m"])
        state["entities"][p["id"]]["region"] = p["region"]
    elif t == "stock.transferred":
        mat = p["material"]
        amt = float(p["amount_kg"])
        if amt < 0:
            raise EventError("negative transfer")
        state["stocks"][mat] = float(state["stocks"].get(mat, 0.0)) + amt
    elif t == "clock.advanced":
        state["time_s"] = float(state["time_s"]) + float(p["seconds"])
    else:
        raise EventError(f"unknown event type {t!r}")
    state["applied"].append(eid)
    return state


def replay_from_genesis(events: list[dict], state: dict | None = None) -> dict:
    head = verify_chain(events, expected_first_seq=1, expected_prev=GENESIS_HASH)
    st = new_state() if state is None else copy.deepcopy(state)
    for ev in events:
        apply_event(st, ev)
    return {"state": st, "state_hash": state_hash(st), "head_hash": head,
            "last_seq": events[-1]["seq"] if events else 0}


def make_snapshot(state: dict, log: EventLog, schema_version: int = 1) -> dict:
    st = copy.deepcopy(state)
    return {
        "schema_version": schema_version,
        "time_s": float(st.get("time_s", 0.0)),
        "last_seq": log.next_seq - 1,
        "log_head_hash": log.head_hash,
        "state": st,
        "state_hash": state_hash(st),
    }


def replay_from_snapshot(snapshot: dict, events_tail: list[dict]) -> dict:
    snap = snapshot
    if snap.get("schema_version") != CURRENT_SNAPSHOT_SCHEMA and snap.get("schema_version") != 1:
        raise UnsupportedSchemaVersion(f"unsupported snapshot schema {snap.get('schema_version')!r}")
    st = copy.deepcopy(snap["state"]) if snap.get("schema_version") == 1 else copy.deepcopy(snap["state"])
    if state_hash(st) != snap["state_hash"]:
        raise SchemaError("snapshot state_hash mismatch")
    first_seq = snap["last_seq"] + 1
    if events_tail:
        if events_tail[0]["seq"] != first_seq:
            raise OutOfOrderError(f"tail starts at {events_tail[0]['seq']}, expected {first_seq}")
        head = verify_chain(events_tail, expected_first_seq=first_seq, expected_prev=snap["log_head_hash"])
        for ev in events_tail:
            apply_event(st, ev)
        last_seq = events_tail[-1]["seq"]
    else:
        head = snap["log_head_hash"]
        last_seq = snap["last_seq"]
    return {"state": st, "state_hash": state_hash(st), "head_hash": head, "last_seq": last_seq}


def make_legacy_v1_state(state: dict) -> dict:
    """Convert current state shape (stocks) to the legacy v1 shape (stock)."""
    st = copy.deepcopy(state)
    stocks = st.pop("stocks", {})
    st.pop("units", None)
    st["stock"] = stocks
    return st


def make_legacy_v1_snapshot(state: dict, log: EventLog) -> dict:
    legacy = make_legacy_v1_state(state)
    return {
        "schema_version": 1,
        "time_s": float(legacy.get("time_s", 0.0)),
        "last_seq": log.next_seq - 1,
        "log_head_hash": log.head_hash,
        "state": legacy,
        "state_hash": state_hash(legacy),
    }


def migrate_snapshot(snapshot: dict) -> dict:
    if not isinstance(snapshot, dict):
        raise SchemaError("snapshot must be a dict")
    v = snapshot.get("schema_version")
    if v == CURRENT_SNAPSHOT_SCHEMA:
        return copy.deepcopy(snapshot)  # idempotent, no duplicate migration entries
    if v != 1:
        raise UnsupportedSchemaVersion(f"cannot migrate snapshot schema {v!r}")
    if state_hash(snapshot.get("state")) != snapshot.get("state_hash"):
        raise SchemaError("legacy snapshot state hash mismatch")
    snap = copy.deepcopy(snapshot)
    st = snap["state"]
    if "stocks" not in st:
        st["stocks"] = st.pop("stock", {})
    else:
        st.pop("stock", None)
    st["units"] = "SI"
    if faults.is_fault("migration_drop_id"):
        # Mutant: identity is regenerated from insertion order rather than preserved.
        new_entities = {}
        for i, (_, val) in enumerate(st.get("entities", {}).items()):
            new_entities[f"ent_migrated_{i}"] = val
        st["entities"] = new_entities
    snap["schema_version"] = CURRENT_SNAPSHOT_SCHEMA
    snap["state_hash"] = state_hash(st)
    snap["time_s"] = float(st.get("time_s", snap.get("time_s", 0.0)))
    snap["migrations"] = ["v1_to_v2"]
    return snap
