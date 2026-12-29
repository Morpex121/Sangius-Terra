"""Process graph (DAG) and shared operation semantics across manual/auto/rune."""
from __future__ import annotations

import copy
import hashlib
import json
from dataclasses import dataclass, field
from typing import Dict, List, Set, Tuple, Callable


class UnsupportedOperation(Exception):
    pass


class ProcessGraphError(Exception):
    pass


@dataclass
class ProcessOp:
    op_id: str
    kind: str
    inputs: List[str]
    outputs: List[str]
    params: Dict[str, object] = field(default_factory=dict)


@dataclass
class ProcessGraph:
    ops: Dict[str, ProcessOp] = field(default_factory=dict)

    def add(self, op: ProcessOp) -> None:
        if op.op_id in self.ops:
            raise ProcessGraphError("duplicate_op_id")
        self.ops[op.op_id] = op

    def validate(self) -> List[str]:
        # Kahn topological sort; detects cycles and unknown dependencies.
        indeg: Dict[str, int] = {k: 0 for k in self.ops}
        adj: Dict[str, List[str]] = {k: [] for k in self.ops}
        for op in self.ops.values():
            for dep in op.inputs:
                if dep not in self.ops:
                    # input may be a raw resource key; only graph edges are checked
                    continue
                adj[dep].append(op.op_id)
                indeg[op.op_id] += 1
        queue = sorted([k for k, d in indeg.items() if d == 0])
        order: List[str] = []
        while queue:
            cur = queue.pop(0)
            order.append(cur)
            for nxt in adj[cur]:
                indeg[nxt] -= 1
                if indeg[nxt] == 0:
                    queue.append(nxt)
                    queue.sort()
        if len(order) != len(self.ops):
            raise ProcessGraphError("process_graph_cycle")
        return order


def canonical_hash(obj: object) -> str:
    payload = json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True, allow_nan=False)
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


def execute_operation(state: Dict[str, object], kind: str, params: Dict[str, object]) -> Dict[str, object]:
    """Single physical operation semantics; every caller (manual/auto/rune) lands here."""
    st = copy.deepcopy(state)
    if kind == "heat":
        q = float(params["energy_J"])
        mass = float(st["mass_kg"])
        if mass <= 0.0:
            raise ProcessGraphError("non_positive_mass")
        if q != q or abs(q) == float("inf"):
            raise ProcessGraphError("non_finite_energy")
        st["enthalpy_J"] = float(st.get("enthalpy_J", 0.0)) + q
        st.setdefault("history", []).append({"kind": "heat", "energy_J": q})
        st["generation"] = int(st.get("generation", 0)) + 1
        return st
    if kind == "remove":
        removed = float(params["removed_mass_kg"])
        if removed < 0.0 or removed > float(st["mass_kg"]) + 1e-12:
            raise ProcessGraphError("removal_exceeds_stock")
        st["mass_kg"] = float(st["mass_kg"]) - removed
        st.setdefault("chips_kg", 0.0)
        st["chips_kg"] = float(st["chips_kg"]) + removed
        st.setdefault("history", []).append({"kind": "remove", "removed_mass_kg": removed})
        st["generation"] = int(st.get("generation", 0)) + 1
        return st
    if kind == "shape":
        de = float(params.get("equivalent_plastic_strain", 0.0))
        if de < 0.0:
            raise ProcessGraphError("negative_plastic_strain")
        st["alpha_plastic"] = float(st.get("alpha_plastic", 0.0)) + de
        st.setdefault("history", []).append({"kind": "shape", "d_alpha": de})
        st["generation"] = int(st.get("generation", 0)) + 1
        return st
    if kind == "mix":
        other = copy.deepcopy(params["other"])
        m1 = float(st["mass_kg"]); m2 = float(other["mass_kg"])
        if m1 <= 0 or m2 <= 0:
            raise ProcessGraphError("non_positive_mass")
        sp1 = st["species"]; sp2 = other["species"]
        for k, v in sp2.items():
            sp1[k] = float(sp1.get(k, 0.0)) * m1 / (m1 + m2) + float(v) * m2 / (m1 + m2)
        # renormalize composition
        tot = sum(float(v) for v in sp1.values())
        st["species"] = {k: float(v) / tot for k, v in sp1.items()}
        st["mass_kg"] = m1 + m2
        st["enthalpy_J"] = float(st.get("enthalpy_J", 0.0)) + float(other.get("enthalpy_J", 0.0))
        st.setdefault("history", []).append({"kind": "mix", "other_id": params.get("other_id", "?")})
        st["generation"] = int(st.get("generation", 0)) + 1
        return st
    if kind == "join":
        other_id = str(params["other_id"])
        st.setdefault("joints", []).append(other_id)
        st.setdefault("history", []).append({"kind": "join", "other_id": other_id})
        st["generation"] = int(st.get("generation", 0)) + 1
        return st
    if kind == "spherical_sph_cast":
        raise UnsupportedOperation("sph_stepping_disabled")
    raise UnsupportedOperation("unknown_operation:" + kind)


def run_graph(graph: ProcessGraph, initial_state: Dict[str, object],
              adapter: str = "manual") -> Dict[str, object]:
    """All adapters share execute_operation; the adapter only labels provenance."""
    if adapter not in ("manual", "automation", "rune"):
        raise ProcessGraphError("unknown_adapter")
    order = graph.validate()
    state = copy.deepcopy(initial_state)
    trace = []
    executed: Dict[str, str] = {}
    for op_id in order:
        op = graph.ops[op_id]
        before = canonical_hash(state)
        for inp in op.inputs:
            if inp in graph.ops:
                if inp not in executed:
                    raise ProcessGraphError("order_violation_missing_" + inp)
            elif inp.startswith("res:"):
                key = inp[4:]
                if float(state.get("resources", {}).get(key, 0.0)) <= 0.0:
                    raise ProcessGraphError("missing_resource:" + key)
        state = execute_operation(state, op.kind, op.params)
        after = canonical_hash(state)
        executed[op_id] = after
        trace.append({"op_id": op_id, "adapter": adapter, "before": before, "after": after})
    return {"state": state, "final_hash": canonical_hash(state), "trace": trace,
            "executed": executed, "adapter": adapter}


def repeat_operation_idempotent(op_id: str, state: Dict[str, object], kind: str,
                                params: Dict[str, object], seen: Set[str]) -> Tuple[Dict[str, object], bool]:
    if op_id in seen:
        return state, False
    seen.add(op_id)
    return execute_operation(state, kind, params), True
