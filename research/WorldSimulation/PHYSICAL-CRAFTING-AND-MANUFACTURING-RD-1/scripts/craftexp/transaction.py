"""Process operation transaction: snapshot -> validate -> propose -> reserve -> commit/rollback.

Deterministic JSON DTO store (no UE UObject, no WMS provider claim). Emulates
transaction semantics for CPU experiments only.
"""
from __future__ import annotations

import copy
import hashlib
import json
from typing import Dict, List, Optional, Tuple


class TransactionError(Exception):
    pass


class ConflictError(TransactionError):
    pass


class StaleGenerationError(TransactionError):
    pass


class DuplicateTransaction(Exception):
    def __init__(self, result):
        super().__init__("duplicate_transaction")
        self.result = result


def canonical_hash(obj) -> str:
    payload = json.dumps(obj, sort_keys=True, separators=(",", ":"), allow_nan=False)
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


class EntityStore:
    def __init__(self):
        self.entities: Dict[str, Dict[str, object]] = {}
        self.fragments: Dict[str, str] = {}  # fragment id -> owner entity id
        self.reserved: Dict[str, float] = {}

    def put(self, eid: str, data: Dict[str, object], generation: int = 0) -> None:
        if eid in self.entities:
            raise TransactionError("duplicate_entity_id")
        self.entities[eid] = {"data": copy.deepcopy(data), "generation": generation, "owner": eid}

    def get(self, eid: str) -> Dict[str, object]:
        return self.entities[eid]

    def snapshot(self) -> Dict[str, object]:
        return copy.deepcopy({"entities": self.entities,
                              "fragments": self.fragments,
                              "reserved": self.reserved})

    def save(self) -> str:
        return json.dumps(self.snapshot(), sort_keys=True, allow_nan=False)

    @staticmethod
    def load(payload: str) -> "EntityStore":
        obj = json.loads(payload)
        st = EntityStore()
        st.entities = obj["entities"]
        st.fragments = obj["fragments"]
        st.reserved = obj["reserved"]
        return st


class TransactionManager:
    def __init__(self, store: Optional[EntityStore] = None):
        self.store = store or EntityStore()
        self.applied: Dict[str, Dict[str, object]] = {}
        self.tx_counter = 0

    def propose(self, tx_id: str, source_id: str, expected_generation: int,
                operations: List[Dict[str, object]]) -> Dict[str, object]:
        if tx_id in self.applied:
            return {"status": "duplicate", "cached": self.applied[tx_id]}
        if source_id not in self.store.entities:
            raise TransactionError("unknown_source_entity")
        ent = self.store.entities[source_id]
        if int(ent["generation"]) != expected_generation:
            raise StaleGenerationError("stale_generation")
        return {"tx_id": tx_id, "source_id": source_id,
                "expected_generation": expected_generation, "ops": copy.deepcopy(operations)}

    def commit(self, proposal: Dict[str, object], fail_after_reserve: bool = False,
               skip_rollback: bool = False) -> Dict[str, object]:
        tx_id = str(proposal["tx_id"])
        if tx_id in self.applied:
            # WMS-01C: repeated event is idempotent by tx id (no double spend).
            return {"status": "duplicate", "result": self.applied[tx_id]}
        snapshot = self.store.snapshot()
        reserved_total = 0.0
        try:
            src_id = str(proposal["source_id"])
            ent = self.store.entities[src_id]
            if int(ent["generation"]) != int(proposal["expected_generation"]):
                raise StaleGenerationError("stale_generation_at_commit")
            self.tx_counter += 1
            for op in proposal["ops"]:  # reserve phase
                kind = op["kind"]
                if kind == "consume":
                    key = str(op["resource"])
                    amount = float(op["amount"])
                    if amount <= 0.0:
                        raise TransactionError("non_positive_consume")
                    available = float(ent["data"].get("resources", {}).get(key, 0.0))
                    already = self.store.reserved.get(key, 0.0)
                    if available - already < amount - 1e-12:
                        raise TransactionError("insufficient_resource")
                    self.store.reserved[key] = already + amount
                    reserved_total += amount
            if fail_after_reserve:
                raise TransactionError("injected_failure_after_reserve")
            # commit phase: validate & apply atomically on a working copy
            work = copy.deepcopy(self.store.entities)
            src = work[src_id]["data"]
            for op in proposal["ops"]:
                kind = op["kind"]
                if kind == "consume":
                    key = str(op["resource"])
                    amount = float(op["amount"])
                    src.setdefault("resources", {})[key] = float(src["resources"].get(key, 0.0)) - amount
                elif kind == "split":
                    new_id = str(op["new_id"])
                    if new_id in work:
                        raise TransactionError("duplicate_entity_id")
                    mass = float(op["mass_kg"])
                    if mass <= 0.0 or mass > float(src["mass_kg"]) + 1e-12:
                        raise TransactionError("invalid_split_mass")
                    src["mass_kg"] = float(src["mass_kg"]) - mass
                    frag = {"mass_kg": mass, "composition": copy.deepcopy(src.get("composition", {})),
                            "enthalpy_J": float(op.get("enthalpy_J", 0.0)),
                            "parent": src_id}
                    work[new_id] = {"data": frag, "generation": 0, "owner": new_id}
                    # one fragment per proposed topology piece; no orphan ownership
                    if new_id in self.store.fragments:
                        raise TransactionError("double_ownership_fragment")
                elif kind == "transform":
                    src["alpha_plastic"] = float(src.get("alpha_plastic", 0.0)) + float(op.get("d_alpha", 0.0))
                elif kind == "join":
                    joint = str(op["other_id"])
                    if joint == src_id or joint in work:
                        if joint == src_id:
                            raise TransactionError("self_join")
                    src.setdefault("joints", []).append(joint)
                else:
                    raise TransactionError("unknown_op:" + kind)
            # advance generation exactly once per committed transaction
            if int(work[src_id]["generation"]) >= (2 ** 63 - 1):
                raise TransactionError("generation_overflow")
            work[src_id]["generation"] = int(work[src_id]["generation"]) + 1
            self.store.entities = work
            self.store.reserved = {}
            result = {"status": "committed", "tx_id": tx_id,
                      "state_hash": canonical_hash(self.store.snapshot()),
                      "generation": int(self.store.entities[src_id]["generation"])}
            self.applied[tx_id] = result
            return result
        except Exception as exc:
            if not skip_rollback:
                self.store.entities = snapshot["entities"]
                self.store.fragments = snapshot["fragments"]
                self.store.reserved = {}
            raise
