"""Core typed contracts: SI units, ledger, transactions, clocks, fields."""
from __future__ import annotations

import contextlib
import hashlib
import json
import math
from dataclasses import dataclass, field
from typing import Any, Dict, Iterable, List, Optional, Tuple

SCHEMA_VERSION = "cross-system-coupling-native-1.schema.v1"

# ---------------------------------------------------------------------------
# Mutation injection. The hook is deliberately explicit: mutations are part of
# the executable model, not a flag that fabricates a FAIL result.
# ---------------------------------------------------------------------------
_ACTIVE_MUT: Optional[str] = None
_APPLIED: List[str] = []


def active_mutation() -> Optional[str]:
    return _ACTIVE_MUT


def mut(name: str) -> bool:
    """Return True and record that the mutated branch was executed."""
    if _ACTIVE_MUT == name:
        _APPLIED.append(name)
        return True
    return False


def set_mutation(name: Optional[str]) -> None:
    global _ACTIVE_MUT
    _ACTIVE_MUT = name


def reset_applied() -> None:
    _APPLIED.clear()


def applied_mutations() -> List[str]:
    return list(_APPLIED)


@contextlib.contextmanager
def mutation_scope(name: Optional[str]):
    old = active_mutation()
    set_mutation(name)
    try:
        yield
    finally:
        set_mutation(old)


class ContractError(Exception):
    def __init__(self, code: str, detail: str = ""):
        super().__init__(f"{code}: {detail}")
        self.code = code
        self.detail = detail


# ---------------------------------------------------------------------------
# Canonical ordering / hashing / schema
# ---------------------------------------------------------------------------
def canonical_json(obj: Any) -> str:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"),
                      ensure_ascii=False, allow_nan=False)


def sha256_text(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def digest_state(state: Any) -> str:
    return sha256_text(canonical_json(state))


# ---------------------------------------------------------------------------
# D1: typed quantities, finite validation, explicit SI conversion
# ---------------------------------------------------------------------------
def require_finite(value: Any, name: str) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ContractError("INVALID_TYPE", name)
    f = float(value)
    if not math.isfinite(f):
        raise ContractError("NON_FINITE", name)
    return f


def require_finite_after_op(a: float, b: float, op: str, name: str) -> float:
    if op == "add":
        r = a + b
    elif op == "mul":
        r = a * b
    else:
        raise ContractError("INVALID_OP", op)
    if not math.isfinite(r):
        raise ContractError("OVERFLOW", name)
    return r


def cm_to_m(cm: float) -> float:
    v = require_finite(cm, "cm")
    factor = 100.0 if mut("unit_x100") else 0.01
    return v * factor


def m_to_cm(m: float) -> float:
    v = require_finite(m, "m")
    factor = 0.01 if mut("unit_x100") else 100.0
    return v * factor


def validate_dt(dt: float) -> float:
    d = require_finite(dt, "dt")
    if mut("invalid_clock"):
        # Mutant accepts non-positive dt as a valid step.
        return d
    if d <= 0.0:
        raise ContractError("INVALID_DT", str(d))
    if d > 1.0e6:
        raise ContractError("DT_OUT_OF_RANGE", str(d))
    return d


def validate_object_id(object_id: str) -> str:
    if not isinstance(object_id, str) or not object_id:
        raise ContractError("INVALID_ID", str(object_id))
    if "\x00" in object_id:
        raise ContractError("INVALID_ID", "NUL")
    return object_id


MATERIAL_CATALOG_MINIMAL = {"water": {"rho_kgm3": 1000.0, "cp_jkgk": 4182.0}}


def lookup_material(name: str, catalog: Optional[Dict[str, Dict[str, float]]] = None) -> Dict[str, float]:
    cat = MATERIAL_CATALOG_MINIMAL if catalog is None else catalog
    if name not in cat:
        raise ContractError("UNKNOWN_MATERIAL", str(name))
    return dict(cat[name])


# ---------------------------------------------------------------------------
# D3: unified ledger
# ---------------------------------------------------------------------------
CATEGORIES = ("mechanical", "thermal", "chemical", "em")


@dataclass
class LedgerEntry:
    kind: str          # source | sink | paired_transfer | field_work
    category: str      # mechanical | thermal | chemical | em
    amount: float      # SI J (signed, positive into the system)
    source: str
    sink: str
    tag: str = ""

    def to_dict(self) -> Dict[str, Any]:
        return {"kind": self.kind, "category": self.category,
                "amount_j": self.amount, "source": self.source,
                "sink": self.sink, "tag": self.tag}


class EnergyLedger:
    """Single energy ledger; physical loss, numerical residual and unresolved
    energy are separate buckets and are never silently turned into heat."""

    def __init__(self, e_start: float = 0.0):
        self.e_start = require_finite(e_start, "e_start")
        self.entries: List[LedgerEntry] = []
        self.external_work = 0.0
        self.physical_loss = 0.0
        self.numerical_residual = 0.0
        self.unresolved_energy = 0.0
        self.charge_c = 0.0
        self.records: List[Dict[str, Any]] = []

    def add_flow(self, kind: str, category: str, amount: float, source: str,
                 sink: str, tag: str = "") -> None:
        if category not in CATEGORIES:
            raise ContractError("INVALID_CATEGORY", category)
        amt = require_finite(amount, "amount")
        if kind not in ("source", "sink", "paired_transfer", "field_work"):
            raise ContractError("INVALID_KIND", kind)
        self.entries.append(LedgerEntry(kind, category, amt, source, sink, tag))
        if kind == "source":
            self.external_work += amt
        elif kind == "sink":
            self.physical_loss += -amt
        elif kind == "field_work":
            self.external_work += amt
        else:
            # paired transfers must have an equal and opposite partner
            pass
        self.records.append({"op": "flow", **self.entries[-1].to_dict()})

    def add_heat(self, amount_j: float, source: str, sink: str, tag: str = "") -> None:
        if mut("duplicate_heat"):
            amount_j = amount_j * 2.0
            self.records.append({"op": "mutation", "name": "duplicate_heat", "amount_j": amount_j})
        self.add_flow("paired_transfer", "thermal", amount_j, source, sink, tag)

    def add_external_work(self, amount_j: float, source: str, sink: str, tag: str = "") -> None:
        if mut("missing_external_work"):
            self.records.append({"op": "mutation", "name": "missing_external_work",
                                 "dropped_j": amount_j})
            return
        self.add_flow("field_work", "mechanical", amount_j, source, sink, tag)

    def add_numerical_residual(self, amount_j: float, tag: str) -> None:
        amt = require_finite(amount_j, "numerical_residual")
        self.numerical_residual += amt
        self.records.append({"op": "numerical_residual", "amount_j": amt, "tag": tag})

    def add_unresolved(self, amount_j: float, tag: str) -> None:
        amt = require_finite(amount_j, "unresolved_energy")
        self.unresolved_energy += amt
        self.records.append({"op": "unresolved", "amount_j": amt, "tag": tag})

    def add_charge(self, dq_c: float, tag: str = "") -> None:
        if mut("missing_charge"):
            self.records.append({"op": "mutation", "name": "missing_charge", "dropped_c": dq_c})
            return
        dq = require_finite(dq_c, "dq_c")
        self.charge_c += dq
        self.records.append({"op": "charge", "dq_c": dq, "tag": tag})

    def paired_closure(self) -> float:
        """Sum of paired_transfer entries must close to zero internally; the
        caller also keeps per-pair conservation in its own objects."""
        total = 0.0
        seen: List[float] = []
        for e in self.entries:
            if e.kind == "paired_transfer":
                seen.append(e.amount)
        # The ledger writer records one signed entry per side in systems that
        # call add_paired; this method is complemented by ledger_pair().
        return total + sum(seen)

    def energy_end(self, e_end_actual: float) -> float:
        return require_finite(e_end_actual, "e_end_actual")

    def closure_residual(self, e_end_actual: float, tol: float = 1.0e-6) -> float:
        """expected end = start + external work - physical loss + numerical
        residual + unresolved energy. Charge is tracked separately."""
        expected = (self.e_start + self.external_work - self.physical_loss
                    + self.numerical_residual + self.unresolved_energy)
        return abs(e_end_actual - expected)

    def ledger_hash(self) -> str:
        return digest_state({"start": self.e_start, "records": self.records,
                             "charge_c": self.charge_c})

    def to_dict(self) -> Dict[str, Any]:
        return {"e_start": self.e_start, "external_work_j": self.external_work,
                "physical_loss_j": self.physical_loss,
                "numerical_residual_j": self.numerical_residual,
                "unresolved_energy_j": self.unresolved_energy,
                "charge_c": self.charge_c,
                "entries": [e.to_dict() for e in self.entries],
                "records": self.records}


# ---------------------------------------------------------------------------
# D2: snapshot -> proposal -> validate -> reserve -> commit / rollback
# ---------------------------------------------------------------------------
@dataclass
class TxProposal:
    op_id: str
    idem_key: str
    expected_epoch: int
    transfers: List[Dict[str, str]]   # {object, from_owner, to_owner}


@dataclass
class TxResult:
    ok: bool
    code: str
    committed_hash: str
    idempotent_replay: bool = False


class TransactionEngine:
    def __init__(self, objects: Dict[str, Dict[str, Any]], epoch: int = 0):
        self.objects = {validate_object_id(k): dict(v) for k, v in sorted(objects.items())}
        self.epoch = epoch
        self.reserved: Dict[str, str] = {}
        self.applied: Dict[str, str] = {}
        self.journal: List[Dict[str, Any]] = []

    def snapshot(self) -> Dict[str, Any]:
        return {"epoch": self.epoch,
                "objects": {k: dict(self.objects[k]) for k in sorted(self.objects)},
                "reserved": dict(sorted(self.reserved.items()))}

    def state_hash(self) -> str:
        return digest_state(self.snapshot())

    def validate(self, p: TxProposal) -> Tuple[bool, str]:
        if not isinstance(p.op_id, str) or not p.op_id:
            return False, "INVALID_OP_ID"
        if p.idem_key in self.applied:
            return True, "IDEMPOTENT_REPLAY"
        if p.expected_epoch != self.epoch:
            if mut("stale_epoch") and p.expected_epoch < self.epoch:
                return True, "MUTANT_STALE_ACCEPTED"
            return False, "STALE_EPOCH"
        if not p.transfers:
            return False, "EMPTY_PROPOSAL"
        seen: set = set()
        for t in p.transfers:
            oid = t.get("object", "")
            if oid in seen:
                return False, "DUPLICATE_OBJECT_IN_PROPOSAL"
            seen.add(oid)
            if oid not in self.objects:
                return False, "UNKNOWN_OBJECT"
            cur = self.objects[oid]["owner"]
            if cur != t.get("from_owner"):
                return False, "OWNER_CONFLICT"
            if t.get("to_owner") == "":
                return False, "INVALID_TARGET_OWNER"
            if oid in self.reserved:
                return False, "ALREADY_RESERVED"
        return True, "OK"

    def reserve(self, p: TxProposal) -> Tuple[bool, str]:
        if p.idem_key in self.applied:
            return True, "IDEMPOTENT_REPLAY"
        for t in sorted(p.transfers, key=lambda x: x["object"]):
            self.reserved[t["object"]] = p.op_id
        return True, "RESERVED"

    def rollback(self, p: TxProposal) -> None:
        if mut("invalid_rollback"):
            # Mutant forgets to release one reservation for the last object.
            keys = sorted(self.reserved)
            if keys:
                self.reserved.pop(keys[-1], None)
            self.journal.append({"op": "rollback", "op_id": p.op_id, "mutant": True})
            return
        for t in p.transfers:
            if self.reserved.get(t["object"]) == p.op_id:
                del self.reserved[t["object"]]
        self.journal.append({"op": "rollback", "op_id": p.op_id})

    def commit(self, p: TxProposal) -> TxResult:
        if p.idem_key in self.applied:
            return TxResult(True, "IDEMPOTENT_REPLAY", self.state_hash(), True)
        if self.reserved and any(v == p.op_id for v in self.reserved.values()):
            # commit only what was reserved by this proposal
            pass
        epoch_next = self.epoch + 1
        new_objects = {k: dict(v) for k, v in self.objects.items()}
        for t in sorted(p.transfers, key=lambda x: x["object"]):
            if self.reserved.get(t["object"]) != p.op_id:
                return TxResult(False, "RESERVATION_MISSING", self.state_hash())
            new_objects[t["object"]]["owner"] = t["to_owner"]
            new_objects[t["object"]]["version"] = int(new_objects[t["object"]].get("version", 0)) + 1
        # atomic multi-owner transfer: validate all targets before mutating
        for t in p.transfers:
            if new_objects[t["object"]]["owner"] != t["to_owner"]:
                return TxResult(False, "COMMIT_ATOMIC_FAILURE", self.state_hash())
        self.objects = new_objects
        self.epoch = epoch_next
        for t in p.transfers:
            self.reserved.pop(t["object"], None)
        self.applied[p.idem_key] = self.state_hash()
        self.journal.append({"op": "commit", "op_id": p.op_id, "idem_key": p.idem_key})
        return TxResult(True, "COMMITTED", self.state_hash())

    def execute(self, p: TxProposal, inject_fail_after_reserve: bool = False) -> TxResult:
        ok, code = self.validate(p)
        if code == "IDEMPOTENT_REPLAY":
            return TxResult(True, code, self.state_hash(), True)
        if not ok:
            return TxResult(False, code, self.state_hash())
        ok, code = self.reserve(p)
        if not ok:
            return TxResult(False, code, self.state_hash())
        if inject_fail_after_reserve:
            self.rollback(p)
            return TxResult(False, "INJECTED_FAILURE_ROLLED_BACK", self.state_hash())
        return self.commit(p)


def resolve_conflicts(proposals: Iterable[TxProposal]) -> Tuple[str, str]:
    """Deterministic conflict resolution: smallest op_id wins, independent of
    input traversal order. Returns (winner_op_id, blocked_op_id)."""
    ps = list(proposals)
    if not ps:
        return "", ""
    if mut("nondeterministic_order"):
        # Mutant picks the last submitted proposal instead of canonical order.
        return ps[-1].op_id, ps[0].op_id
    ordered = sorted(ps, key=lambda p: p.op_id)
    return ordered[0].op_id, ordered[1].op_id


# ---------------------------------------------------------------------------
# D4: scheduler, local clocks, pair-clock policies
# ---------------------------------------------------------------------------
class Scheduler:
    """Global monotonic event order with explicit local clocks. All clock
    rates are fictional/test-only policies; no claim of GR time dilation."""

    def __init__(self, clock_rates: Dict[str, float], seed: int = 0):
        self.rates = {k: require_finite(v, f"rate[{k}]") for k, v in clock_rates.items()}
        for k, r in self.rates.items():
            if r < 0.0 and not mut("invalid_clock"):
                raise ContractError("NEGATIVE_RATE", k)
        self.local_time = {k: 0.0 for k in self.rates}
        self.stopped = {k: (self.rates[k] == 0.0 and not mut("invalid_clock"))
                        for k in self.rates}
        self.seq = 0
        self.events: List[Dict[str, Any]] = []
        self.saved = None
        self.seed = seed

    def emit(self, domain: str, event: str, payload: Dict[str, Any]) -> Dict[str, Any]:
        if domain not in self.rates:
            raise ContractError("UNKNOWN_DOMAIN", domain)
        self.seq += 1
        ev = {"seq": self.seq, "domain": domain,
              "local_time": self.local_time[domain], "event": event,
              "payload": payload}
        self.events.append(ev)
        return ev

    def step(self, dt: float) -> Dict[str, Any]:
        d = validate_dt(dt)
        if d <= 0.0 and not mut("invalid_clock"):
            raise ContractError("INVALID_DT", str(d))
        for k in sorted(self.local_time):
            if not self.stopped[k]:
                self.local_time[k] += d * self.rates[k]
            elif mut("invalid_clock"):
                # Mutant advances a stopped domain by a tiny amount and does not
                # reject non-positive dt; this breaks causality invariants.
                self.local_time[k] += abs(d) * 0.000001
        self.seq += 1
        return {"dt": d, "local_time": dict(sorted(self.local_time.items()))}

    def stop(self, domain: str) -> None:
        self.stopped[domain] = True

    def resume(self, domain: str) -> None:
        self.stopped[domain] = False

    def pair_rate(self, a: str, b: str, policy: str = "A") -> float:
        ra, rb = self.rates[a], self.rates[b]
        if self.stopped[a] or self.stopped[b]:
            if mut("invalid_clock"):
                return max(abs(ra), abs(rb)) or 0.000001
            return 0.0
        if policy == "A":
            return min(ra, rb)            # pair-clock min(rA, rB)
        if policy == "B":
            return 0.5 * (ra + rb)        # symmetric arithmetic mean (fictional)
        raise ContractError("UNKNOWN_POLICY", policy)

    def pair_exchange(self, a: str, b: str, energy_j: float, ledger: EnergyLedger,
                      policy: str = "A") -> float:
        r = self.pair_rate(a, b, policy)
        if r <= 0.0:
            return 0.0
        # Fictional clock policy accounting: energy crossing a rate mismatch is
        # accompanied by an explicit external work reservation in the ledger.
        rate_ratio = self.rates[b] / self.rates[a]
        delivered = energy_j * rate_ratio
        ext = delivered - energy_j
        if ext != 0.0:
            ledger.add_external_work(ext, source=f"clock:{b}", sink=f"clock:{a}",
                                     tag="pair_exchange")
        ledger.add_flow("paired_transfer", "mechanical", energy_j,
                        source=f"clock:{a}", sink=f"clock:{b}", tag="pair_exchange")
        self.emit(a, "exchange_out", {"j": energy_j, "policy": policy})
        self.emit(b, "exchange_in", {"j": delivered, "policy": policy})
        return delivered

    def save(self) -> str:
        self.saved = {"rates": dict(self.rates), "local_time": dict(self.local_time),
                      "stopped": dict(self.stopped), "seq": self.seq,
                      "events": [dict(e) for e in self.events]}
        return digest_state(self.saved)

    def load(self, expected_hash: str) -> None:
        if self.saved is None or digest_state(self.saved) != expected_hash:
            raise ContractError("SNAPSHOT_MISMATCH", "clock")
        self.rates = dict(self.saved["rates"])
        self.local_time = dict(self.saved["local_time"])
        self.stopped = dict(self.saved["stopped"])
        self.seq = self.saved["seq"]
        self.events = [dict(e) for e in self.saved["events"]]


# ---------------------------------------------------------------------------
# D5: field sampling / superposition
# ---------------------------------------------------------------------------
@dataclass
class FieldSample:
    field_id: str
    kind: str            # gravity | thermal | em | spacetime | rune
    rho: float           # SI value at sample point
    units: str
    generation: int
    valid_box_lo: Tuple[float, float, float]
    valid_box_hi: Tuple[float, float, float]
    t_start: float
    t_end: float
    linear: bool = True


class FieldRegistry:
    def __init__(self, generation: int = 0):
        self.generation = generation
        self.fields: Dict[str, FieldSample] = {}

    def register(self, sample: FieldSample) -> None:
        if not isinstance(sample.field_id, str) or not sample.field_id:
            raise ContractError("INVALID_FIELD_ID", "")
        require_finite(sample.rho, "rho")
        self.fields[sample.field_id] = sample

    def sample(self, field_id: str, x: Tuple[float, float, float], t: float,
               generation: int) -> Optional[float]:
        f = self.fields.get(field_id)
        if f is None:
            raise ContractError("UNKNOWN_FIELD", field_id)
        if generation != self.generation or f.generation != generation:
            raise ContractError("STALE_GENERATION", f"{field_id}:{generation}")
        if not (f.t_start <= t <= f.t_end):
            return None
        for i in range(3):
            require_finite(x[i], f"x[{i}]")
            if not (f.valid_box_lo[i] <= x[i] <= f.valid_box_hi[i]):
                return None
        return f.rho

    def superposition(self, field_ids: Iterable[str], x: Tuple[float, float, float],
                      t: float, generation: int) -> Dict[str, Any]:
        total = 0.0
        for fid in sorted(field_ids):
            f = self.fields[fid]
            if not f.linear:
                raise ContractError("NONLINEAR_SUPERPOSITION_REFUSED", fid)
            v = self.sample(fid, x, t, generation)
            if v is not None:
                total += v
        return {"total": total, "generation": generation}

    def rune_count(self) -> int:
        # 44 runes are a domain constant, never pairs hardcoded.
        return 44
