"""Isolated prototype persistence / ownership transactions (MOCK, not WMS native).

Schema `awc.water.snapshot.v1` is a candidate only. WMS v1 copper scope and WMS
tree fragment IDs are untouched. Errors fail closed (raise ValueError).
"""
from __future__ import annotations

import copy
import hashlib
import json
from pathlib import Path
from typing import Dict, Optional


SCHEMA = "awc.water.snapshot.v1"

# Gate G mutation toggles (default OFF; test harness only)
MUT_ALLOW_STALE = False
MUT_ALLOW_DOUBLE_OWNER = False


def canonical_bytes(obj) -> bytes:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True).encode("utf-8")


def sha256_obj(obj) -> str:
    return hashlib.sha256(canonical_bytes(obj)).hexdigest()


def state_hash(state: dict) -> str:
    return sha256_obj(state)


def make_snapshot(state: dict, volume_id: str, revision: int, epoch: int = 0,
                  extra: Optional[dict] = None) -> dict:
    payload = dict(
        schema=SCHEMA,
        volume_id=volume_id,
        revision=int(revision),
        epoch=int(epoch),
        state=state,
    )
    if extra:
        payload["extra"] = extra
    return payload


def write_snapshot(path, payload: dict) -> dict:
    # minimal payload validation before write
    validate_payload(payload, current_revision=None)
    digest = sha256_obj(payload)
    envelope = dict(payload=payload, sha256=digest)
    p = Path(path)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(canonical_bytes(envelope))
    return dict(path=str(p), sha256=digest, bytes=p.stat().st_size)


def validate_payload(payload: dict, current_revision: Optional[int]) -> None:
    if not isinstance(payload, dict):
        raise ValueError("CORRUPT: payload not object")
    if payload.get("schema") != SCHEMA:
        raise ValueError("SCHEMA_MISMATCH")
    for k in ("volume_id", "revision", "epoch", "state"):
        if k not in payload:
            raise ValueError(f"CORRUPT: missing {k}")
    rev = payload["revision"]
    if not isinstance(rev, int) or rev < 0:
        raise ValueError("CORRUPT: bad revision")
    if (not MUT_ALLOW_STALE) and current_revision is not None and rev < int(current_revision):
        raise ValueError("STALE_REVISION")
    state = payload["state"]
    zones = state.get("zones", {})
    owners = state.get("owner", {})
    # single-owner check: zone owner map must reference known zones and each
    # particle/entity id may appear in at most one zone representation.
    for ent, own in owners.items():
        if own not in zones:
            raise ValueError(f"OWNERSHIP_UNKNOWN_ZONE:{ent}->{own}")
    seen = set()
    for zid, z in zones.items():
        p = z.get("particles")
        if p:
            for pid in p.get("ids", []):
                if (not MUT_ALLOW_DOUBLE_OWNER) and pid in seen:
                    raise ValueError(f"DOUBLE_OWNER_PARTICLE:{pid}")
                seen.add(pid)


def read_snapshot(path, current_revision: Optional[int] = None) -> dict:
    raw = Path(path).read_bytes()
    try:
        envelope = json.loads(raw.decode("utf-8"))
    except Exception as e:
        raise ValueError(f"CORRUPT: json decode: {e}")
    if not isinstance(envelope, dict) or "payload" not in envelope or "sha256" not in envelope:
        raise ValueError("CORRUPT: envelope")
    payload = envelope["payload"]
    digest = sha256_obj(payload)
    if digest != envelope["sha256"]:
        raise ValueError("CORRUPT: sha256 mismatch")
    validate_payload(payload, current_revision)
    return payload


class OwnershipRegistry:
    """Single-owner transactional registry with idempotent tx ids."""

    def __init__(self, owners: Optional[Dict[str, str]] = None, revision: int = 0):
        self.owners: Dict[str, str] = dict(owners or {})
        self.revision = int(revision)
        self.receipts: Dict[str, dict] = {}

    def transfer(self, tx_id: str, entity: str, from_owner: Optional[str],
                 to_owner: str, payload: Optional[dict] = None) -> dict:
        if not tx_id:
            raise ValueError("empty tx id")
        psha = sha256_obj(payload or {"entity": entity, "from": from_owner, "to": to_owner})
        if tx_id in self.receipts:
            old = self.receipts[tx_id]
            if old["payload_sha"] != psha:
                raise ValueError("TX_CONFLICT")
            out = dict(old)
            out["replayed"] = True
            return out
        cur = self.owners.get(entity)
        if cur != from_owner:
            raise ValueError(f"OWNERSHIP_CONFLICT: {entity} current={cur} expected={from_owner}")
        if to_owner == from_owner:
            raise ValueError("NOOP_TRANSFER")
        self.owners[entity] = to_owner
        self.revision += 1
        receipt = dict(tx_id=tx_id, entity=entity, from_owner=from_owner,
                       to_owner=to_owner, revision=self.revision,
                       payload_sha=psha,
                       receipt_sha=sha256_obj(dict(tx_id=tx_id, entity=entity,
                                                   from_owner=from_owner, to_owner=to_owner,
                                                   revision=self.revision, payload_sha=psha)),
                       replayed=False)
        self.receipts[tx_id] = receipt
        return receipt

    def owners_list(self, entity: str):
        return [owner for e, owner in self.owners.items() if e == entity]

    def check_single_owner(self, entity: str) -> bool:
        return len(self.owners_list(entity)) <= 1
