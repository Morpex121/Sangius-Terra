"""SPF-DC-CIRCUIT-ELECTROTHERMAL-1 standalone Python reference.

Scope: explicit lumped DC graph of passive linear resistors and ideal voltage/current
sources solved by dense MNA with one deterministic reference per independent component;
explicit conductor R = rho_e L/A and linear R(T) fixtures; Joule heating coupled via
explicit energy transfer to the existing verified thermal API (cumulative adapter over
spf-core run_thermal) or to a clearly separate pure constant-heat-capacity fixture;
request-id journal/rollback; reference-only sever/revision event.

Excluded: automatic mesh contact extraction, AC/full Maxwell, RLC, motors/generators,
arcs/semiconductors/breakdown/electrochemistry, finite source storage model, production
topology integration. Ideal sources are explicit external authority.
"""
from __future__ import annotations

import copy
import csv
import hashlib
import json
import math
from typing import Any

DEFAULT_MAX_NODES = 512
DEFAULT_MAX_ELEMENTS = 1024
RESISTANCE_MIN_OHM = 1.0e-12
RESISTANCE_MAX_OHM = 1.0e12
SINGULAR_PIVOT_REL_TOL = 1.0e-12
RHS_CONSISTENCY_TOL = 1.0e-9
KCL_RESIDUAL_ABS_TOL_A = 1.0e-9
KVL_RESIDUAL_ABS_TOL_V = 1.0e-9
POWER_BALANCE_REL_TOL = 1.0e-9
POWER_BALANCE_ABS_TOL_W = 1.0e-12
COUPLING_STABILITY_INDEX_MAX = 1.0


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def conductor_resistance(resistivity_ohm_m: float, length_m: float, area_m2: float) -> dict[str, Any]:
    if not all(_finite(x) for x in (resistivity_ohm_m, length_m, area_m2)):
        return _refuse("REFUSED_NONFINITE", "resistivity/length/area must be finite")
    if resistivity_ohm_m <= 0.0 or length_m <= 0.0 or area_m2 <= 0.0:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "resistivity, length and area must be > 0")
    R = float(resistivity_ohm_m) * float(length_m) / float(area_m2)
    if not math.isfinite(R):
        return _refuse("REFUSED_NONFINITE", "resistance overflowed")
    if R < RESISTANCE_MIN_OHM or R > RESISTANCE_MAX_OHM:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "resistance outside declared numeric domain")
    return {"status": "OK", "ok": True, "resistance_ohm": R,
            "formula": "R = rho_e * L / A (uniform isotropic explicit geometry fixture)"}


def linear_resistance_at_temperature(
    rho_ref_ohm_m: float,
    length_m: float,
    area_m2: float,
    alpha_per_K: float,
    T_ref_K: float,
    temperature_K: float,
    valid_min_K: float,
    valid_max_K: float,
) -> dict[str, Any]:
    vals = (rho_ref_ohm_m, length_m, area_m2, alpha_per_K, T_ref_K, temperature_K, valid_min_K, valid_max_K)
    if not all(_finite(x) for x in vals):
        return _refuse("REFUSED_NONFINITE", "temperature/resistance arguments must be finite")
    if valid_min_K > valid_max_K:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "valid temperature range min > max")
    if temperature_K < valid_min_K or temperature_K > valid_max_K:
        return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "temperature outside explicit material fixture range")
    if rho_ref_ohm_m <= 0.0 or length_m <= 0.0 or area_m2 <= 0.0:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "rho_ref, length and area must be > 0")
    factor = 1.0 + float(alpha_per_K) * (float(temperature_K) - float(T_ref_K))
    if factor <= 0.0:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "linear R(T) factor nonpositive")
    R = float(rho_ref_ohm_m) * float(length_m) / float(area_m2) * factor
    if not math.isfinite(R):
        return _refuse("REFUSED_NONFINITE", "resistance overflowed")
    if R < RESISTANCE_MIN_OHM or R > RESISTANCE_MAX_OHM:
        return _refuse("REFUSED_NUMERIC_DOMAIN", "resistance outside declared numeric domain")
    return {
        "status": "OK", "ok": True, "resistance_ohm": R,
        "temperature_factor": factor,
        "linear_R_T_fixture_only": True,
        "valid_temperature_range_K": [float(valid_min_K), float(valid_max_K)],
    }


def resolve_material_fixture_resistance(
    fixture: Any, length_m: Any, area_m2: Any, temperature_K: Any
) -> dict[str, Any]:
    """Resolve conductor resistance only from explicit fixture data; never from catalogue inference."""
    if not isinstance(fixture, dict):
        return _refuse("REFUSED_MATERIAL_ELECTRICAL_PROPERTY_UNKNOWN", "explicit material electrical fixture required")
    rho = fixture.get("rho_ref_ohm_m", fixture.get("resistivity_ohm_m"))
    alpha = fixture.get("alpha_per_K", fixture.get("temperature_coefficient_per_K"))
    Tref = fixture.get("reference_temperature_K")
    trange = fixture.get("valid_temperature_range_K")
    if rho is None or alpha is None or Tref is None or not isinstance(trange, (list, tuple)) or len(trange) != 2:
        return _refuse("REFUSED_MATERIAL_ELECTRICAL_PROPERTY_UNKNOWN",
                       "fixture missing explicit rho_ref/alpha/Tref/valid_temperature_range; catalogue elec is not SI")
    return linear_resistance_at_temperature(
        rho, length_m, area_m2, alpha, Tref, temperature_K, trange[0], trange[1]
    )


def catalog_electrical_data_audit(csv_path: Any) -> dict[str, Any]:
    path = str(csv_path)
    with open(path, "r", encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f)
        fields = list(reader.fieldnames or [])
        rows = list(reader)
    forbidden_cols = [c for c in fields if c.lower() in {
        "rho_e", "resistivity", "electrical_resistivity", "resistivity_ohm_m",
        "temperature_coefficient", "alpha_per_k", "electrical_conductivity_s_per_m"}]
    elec_present = "elec" in fields
    return {
        "status": "AUDITED",
        "catalog_path": path,
        "row_count": len(rows),
        "columns_present": fields,
        "verified_si_electrical_property_columns": forbidden_cols,
        "elec_column_present": elec_present,
        "elec_column_semantics": "catalog conductivity class (not SI S/m or ohm m); UNKNOWN/not used as SI resistivity",
        "dielectric_strength_semantics": "catalog unit (not used for DC resistance); insufficient for breakdown model",
        "all_catalog_electrical_resistivity_and_alpha": "UNKNOWN_NOT_INFERRED",
        "explicit_fixture_values_allowed_separately": True,
        "catalog_modified": False,
    }


# ---------------- deterministic dense DC MNA solver ----------------

def _find(parent: list[int], x: int) -> int:
    while parent[x] != x:
        parent[x] = parent[parent[x]]
        x = parent[x]
    return x


def _union(parent: list[int], a: int, b: int) -> None:
    ra, rb = _find(parent, a), _find(parent, b)
    if ra != rb:
        parent[rb] = ra


def _resolve_resistor_value(e: dict[str, Any]) -> tuple[float | None, dict[str, Any] | None]:
    if "value" in e and e.get("value") is not None:
        val = e.get("value")
        if not _finite(val):
            return None, _refuse("REFUSED_NONFINITE", "element value must be finite")
        if val <= 0.0 or val < RESISTANCE_MIN_OHM or val > RESISTANCE_MAX_OHM:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "resistor must satisfy 0 < R within numeric domain")
        return float(val), None
    if "material_fixture" in e:
        temp = e.get("temperature_K")
        fixture = e.get("material_fixture")
        if temp is None and isinstance(fixture, dict):
            temp = fixture.get("reference_temperature_K")
        res = resolve_material_fixture_resistance(fixture, e.get("length_m"), e.get("area_m2"), temp)
        if not res.get("ok"):
            return None, res
        return float(res["resistance_ohm"]), None
    return None, _refuse("REFUSED_NONFINITE", "resistor value must be finite")


def solve_dc_circuit(
    circuit: dict[str, Any],
    *,
    expected_revision: int | None = None,
    max_nodes: int = DEFAULT_MAX_NODES,
    max_elements: int = DEFAULT_MAX_ELEMENTS,
) -> dict[str, Any]:
    if not isinstance(circuit, dict):
        return _refuse("REFUSED_INVALID_TOPOLOGY", "circuit must be an object")
    rev = circuit.get("revision", 1)
    if not isinstance(rev, int) or isinstance(rev, bool) or rev < 1:
        return _refuse("REFUSED_INVALID_TOPOLOGY", "revision must be >= 1")
    if expected_revision is not None and expected_revision != rev:
        return _refuse("REFUSED_STALE_REVISION", f"expected revision {expected_revision}, circuit has {rev}")
    nodes = circuit.get("nodes")
    elements = circuit.get("elements")
    grounds = circuit.get("ground_nodes") or []
    if not isinstance(nodes, (list, tuple)) or not isinstance(elements, (list, tuple)):
        return _refuse("REFUSED_INVALID_TOPOLOGY", "nodes and elements must be sequences")
    if len(nodes) == 0 or len(elements) == 0:
        return _refuse("REFUSED_INVALID_TOPOLOGY", "circuit requires nodes and elements")
    if len(nodes) > max_nodes or len(elements) > max_elements:
        return _refuse("REFUSED_BUDGET_EXCEEDED", "circuit size exceeds node/element budget")
    node_index: dict[str, int] = {}
    for n in nodes:
        if not isinstance(n, str) or not n or n in node_index:
            return _refuse("REFUSED_INVALID_TOPOLOGY", "node IDs must be unique nonempty strings")
        node_index[n] = len(node_index)
    n_nodes = len(nodes)
    node_use = [0] * n_nodes
    seen_ids: set[str] = set()
    normalized_elements: list[dict[str, Any]] = []
    for e in elements:
        if not isinstance(e, dict):
            return _refuse("REFUSED_INVALID_ELEMENT", "element must be object")
        eid = e.get("id")
        if not isinstance(eid, str) or not eid or eid in seen_ids:
            return _refuse("REFUSED_INVALID_SOURCE_ID", "element IDs must be unique nonempty strings")
        seen_ids.add(eid)
        a = e.get("node_a")
        b = e.get("node_b")
        if a not in node_index or b not in node_index:
            return _refuse("REFUSED_UNKNOWN_NODE", "element references unknown node")
        if a == b:
            return _refuse("REFUSED_INVALID_ELEMENT", "element endpoints must be distinct")
        node_use[node_index[a]] += 1
        node_use[node_index[b]] += 1
        etype = e.get("type")
        if etype not in ("resistor", "voltage_source", "current_source"):
            return _refuse("REFUSED_INVALID_ELEMENT", "unknown element type")
        if etype == "resistor":
            val, err = _resolve_resistor_value(e)
            if err:
                return err
            assert val is not None
        else:
            val = e.get("value")
            if not _finite(val):
                return _refuse("REFUSED_NONFINITE", "element value must be finite")
            val = float(val)
        ne = dict(e)
        ne["_resolved_value"] = float(val)
        normalized_elements.append(ne)
    for used in node_use:
        if used == 0:
            return _refuse("REFUSED_UNUSED_NODE", "every node must be used by at least one element")

    parent = list(range(n_nodes))
    for e in normalized_elements:
        _union(parent, node_index[e["node_a"]], node_index[e["node_b"]])
    components: dict[int, list[int]] = {}
    for i in range(n_nodes):
        components.setdefault(_find(parent, i), []).append(i)

    ground_by_component: dict[int, int] = {}
    if grounds:
        if not isinstance(grounds, (list, tuple)):
            return _refuse("REFUSED_INVALID_REFERENCE_CONFIGURATION", "ground_nodes must be sequence")
        seen_g: set[str] = set()
        for g in grounds:
            if not isinstance(g, str) or g not in node_index or g in seen_g:
                return _refuse("REFUSED_INVALID_REFERENCE_CONFIGURATION", "ground nodes must be unique known nodes")
            seen_g.add(g)
            comp = _find(parent, node_index[g])
            if comp in ground_by_component:
                return _refuse("REFUSED_INVALID_REFERENCE_CONFIGURATION", "more than one ground per component")
            ground_by_component[comp] = node_index[g]
        for comp in components:
            if comp not in ground_by_component:
                return _refuse("REFUSED_INVALID_REFERENCE_CONFIGURATION", "explicit ground_nodes must cover every component")
    else:
        for comp, idxs in components.items():
            best = min(idxs, key=lambda i: nodes[i])
            ground_by_component[comp] = best
    grounds_used = sorted(nodes[ground_by_component[c]] for c in components)
    is_ground = [False] * n_nodes
    for g in ground_by_component.values():
        is_ground[g] = True

    # Voltage-source subgraph cycle detection.
    v_edges: list[tuple[int, int, float]] = []
    v_adj: list[list[tuple[int, int]]] = [[] for _ in range(n_nodes)]
    max_abs_v = 0.0
    for e in normalized_elements:
        if e["type"] == "voltage_source":
            idx = len(v_edges)
            a, b = node_index[e["node_a"]], node_index[e["node_b"]]
            v_edges.append((a, b, e["_resolved_value"]))
            v_adj[a].append((b, idx))
            v_adj[b].append((a, idx))
            max_abs_v = max(max_abs_v, abs(e["_resolved_value"]))
    v_tol = 1e-9 * max(1.0, max_abs_v)
    vp = [False] * n_nodes
    vpot = [0.0] * n_nodes
    vvisited = [False] * len(v_edges)
    inconsistent_loop = False
    redundant_loop = False
    for start in range(n_nodes):
        if vp[start] or not v_adj[start]:
            continue
        vp[start] = True
        vpot[start] = 0.0
        stack = [start]
        while stack:
            u = stack.pop()
            for v, eidx in v_adj[u]:
                if vvisited[eidx]:
                    continue
                vvisited[eidx] = True
                a, b, val = v_edges[eidx]
                if u == a and v == b:
                    expected = vpot[u] - val
                elif u == b and v == a:
                    expected = vpot[u] + val
                else:
                    inconsistent_loop = True
                    continue
                if not vp[v]:
                    vp[v] = True
                    vpot[v] = expected
                    stack.append(v)
                else:
                    if abs(vpot[v] - expected) > v_tol:
                        inconsistent_loop = True
                    else:
                        redundant_loop = True
    if inconsistent_loop:
        return _refuse("REFUSED_CONTRADICTORY_IDEAL_SOURCES", "ideal voltage-source loop violates KVL")
    if redundant_loop:
        return _refuse("REFUSED_SINGULAR_IDEAL_SOURCE_LOOP", "redundant ideal voltage-source loop has indeterminate branch current")

    node_col = [-1] * n_nodes
    n_unknown = 0
    for i in range(n_nodes):
        if not is_ground[i]:
            node_col[i] = n_unknown
            n_unknown += 1
    non_ground_count = n_unknown
    for e in normalized_elements:
        if e["type"] == "voltage_source":
            n_unknown += 1
    N = n_unknown
    if N <= 0:
        return _refuse("REFUSED_INVALID_TOPOLOGY", "circuit has no unknown equations")
    A = [[0.0] * (N + 1) for _ in range(N)]
    v_ord = 0
    for e in normalized_elements:
        ia, ib = node_index[e["node_a"]], node_index[e["node_b"]]
        ca, cb = node_col[ia], node_col[ib]
        val = e["_resolved_value"]
        if e["type"] == "resistor":
            g = 1.0 / val
            if ca >= 0:
                A[ca][ca] += g
            if cb >= 0:
                A[cb][cb] += g
            if ca >= 0 and cb >= 0:
                A[ca][cb] -= g
                A[cb][ca] -= g
        elif e["type"] == "current_source":
            if ca >= 0:
                A[ca][N] += val
            if cb >= 0:
                A[cb][N] -= val
        else:
            branch_col = non_ground_count + v_ord
            row = non_ground_count + v_ord
            if ca >= 0:
                A[ca][branch_col] += 1.0
            if cb >= 0:
                A[cb][branch_col] -= 1.0
            if ca >= 0:
                A[row][ca] += 1.0
            if cb >= 0:
                A[row][cb] -= 1.0
            A[row][N] = val
            v_ord += 1
    max_abs_a = max((abs(A[r][c]) for r in range(N) for c in range(N)), default=0.0)
    max_abs_rhs = max((abs(A[r][N]) for r in range(N)), default=0.0)
    pivot_tol = SINGULAR_PIVOT_REL_TOL * max(1.0, max_abs_a)
    original = [row[:] for row in A]
    row = 0
    for col in range(N):
        if row >= N:
            break
        pivot_row = row
        best = abs(A[row][col])
        for r in range(row + 1, N):
            v = abs(A[r][col])
            if v > best:
                best = v
                pivot_row = r
        if best <= pivot_tol:
            continue
        if pivot_row != row:
            A[row], A[pivot_row] = A[pivot_row], A[row]
        piv = A[row][col]
        for r in range(row + 1, N):
            factor = A[r][col] / piv
            if factor == 0.0:
                continue
            for c in range(col, N + 1):
                A[r][c] -= factor * A[row][c]
        row += 1
    rank = row
    if rank < N:
        inconsistent = False
        rhs_tol = RHS_CONSISTENCY_TOL * max(1.0, max_abs_rhs)
        for r in range(rank, N):
            max_coef = max(abs(A[r][c]) for c in range(N))
            if max_coef <= pivot_tol and abs(A[r][N]) > rhs_tol:
                inconsistent = True
        if inconsistent:
            return _refuse("REFUSED_CONTRADICTORY_IDEAL_SOURCES",
                           "singular system with inconsistent constraints (open current source or conflicting ideal sources)")
        return _refuse("REFUSED_SINGULAR_NETWORK", "MNA matrix is singular/floating network")
    x = [0.0] * N
    for r in range(N - 1, -1, -1):
        s = A[r][N]
        for c in range(r + 1, N):
            s -= A[r][c] * x[c]
        x[r] = s / A[r][r]
        if not math.isfinite(x[r]):
            return _refuse("REFUSED_NONFINITE", "solution overflowed finite range")
    solver_res = 0.0
    for r in range(N):
        s = sum(original[r][c] * x[c] for c in range(N))
        solver_res = max(solver_res, abs(s - original[r][N]))
    node_v = [0.0] * n_nodes
    for i in range(n_nodes):
        node_v[i] = 0.0 if is_ground[i] else x[node_col[i]]
    node_voltages = {nodes[i]: node_v[i] for i in sorted(range(n_nodes), key=lambda k: nodes[k])}
    res_currents: dict[str, float] = {}
    res_powers: dict[str, float] = {}
    vs_currents: dict[str, float] = {}
    vs_powers: dict[str, float] = {}
    cs_currents: dict[str, float] = {}
    cs_powers: dict[str, float] = {}
    load_p = 0.0
    source_p = 0.0
    v_ord = 0
    for e in sorted(normalized_elements, key=lambda z: z["id"]):
        ia, ib = node_index[e["node_a"]], node_index[e["node_b"]]
        va, vb = node_v[ia], node_v[ib]
        val = e["_resolved_value"]
        eid = e["id"]
        if e["type"] == "resistor":
            cur = (va - vb) / val
            p = cur * cur * val
            res_currents[eid] = cur
            res_powers[eid] = p
            load_p += p
        elif e["type"] == "voltage_source":
            # Branch currents are assigned in element input order, not ID order.
            pass
        else:
            cs_currents[eid] = val
            p = (va - vb) * val
            cs_powers[eid] = p
            source_p += p
    # Voltage source branch currents in input order.
    v_ord = 0
    for e in normalized_elements:
        if e["type"] == "voltage_source":
            ibranch = x[non_ground_count + v_ord]
            v_ord += 1
            p = -e["_resolved_value"] * ibranch
            vs_currents[e["id"]] = ibranch
            vs_powers[e["id"]] = p
            source_p += p
    max_kcl = 0.0
    for i in range(n_nodes):
        if is_ground[i]:
            continue
        leaving = 0.0
        injection = 0.0
        for e in normalized_elements:
            ia, ib = node_index[e["node_a"]], node_index[e["node_b"]]
            eid = e["id"]
            if e["type"] == "resistor":
                cur = res_currents[eid]
                if ia == i:
                    leaving += cur
                if ib == i:
                    leaving -= cur
            elif e["type"] == "voltage_source":
                cur = vs_currents[eid]
                if ia == i:
                    leaving += cur
                if ib == i:
                    leaving -= cur
            else:
                if ia == i:
                    injection += e["_resolved_value"]
                if ib == i:
                    injection -= e["_resolved_value"]
        max_kcl = max(max_kcl, abs(leaving - injection))
    max_kvl = 0.0
    for e in normalized_elements:
        if e["type"] == "voltage_source":
            va = node_v[node_index[e["node_a"]]]
            vb = node_v[node_index[e["node_b"]]]
            max_kvl = max(max_kvl, abs((va - vb) - e["_resolved_value"]))
    power_res = abs(source_p - load_p)
    power_tol = POWER_BALANCE_ABS_TOL_W + POWER_BALANCE_REL_TOL * max(1.0, load_p)
    result = {
        "status": "OK", "ok": True,
        "revision": rev,
        "unknown_count": N,
        "rank": rank,
        "node_voltages_V": node_voltages,
        "resistor_currents_A": {k: res_currents[k] for k in sorted(res_currents)},
        "resistor_powers_W": {k: res_powers[k] for k in sorted(res_powers)},
        "voltage_source_currents_A": {k: vs_currents[k] for k in sorted(vs_currents)},
        "voltage_source_powers_W": {k: vs_powers[k] for k in sorted(vs_powers)},
        "current_source_currents_A": {k: cs_currents[k] for k in sorted(cs_currents)},
        "current_source_powers_W": {k: cs_powers[k] for k in sorted(cs_powers)},
        "resistor_values_ohm": {e["id"]: e["_resolved_value"] for e in sorted(normalized_elements, key=lambda z: z["id"]) if e["type"] == "resistor"},
        "load_dissipation_W": load_p,
        "source_power_total_delivered_W": source_p,
        "power_balance_residual_W": power_res,
        "max_kcl_residual_A": max_kcl,
        "max_kvl_residual_V": max_kvl,
        "solver_residual_max": solver_res,
        "ground_nodes_used": grounds_used,
        "energy_accounting": {
            "source_authority": "IDEAL_EXTERNAL_DC_SOURCES_OPEN_SYSTEM",
            "closed_system": False,
            "electromagnetic_storage_W": 0.0,
            "declared_losses_W": 0.0,
            "free_energy_from_closed_system": False,
        },
    }
    if not (math.isfinite(load_p) and math.isfinite(source_p) and math.isfinite(solver_res)):
        return _refuse("REFUSED_NONFINITE", "solution power/residual overflowed")
    if (max_kcl > KCL_RESIDUAL_ABS_TOL_A or max_kvl > KVL_RESIDUAL_ABS_TOL_V
            or power_res > power_tol or solver_res > 1e-7 * max(1.0, max_abs_rhs, max_abs_a)):
        return _refuse("REFUSED_NUMERICAL_RESIDUAL", "KCL/KVL/power/solver residual exceeds tolerance")
    return result


def sever_element(
    circuit: dict[str, Any],
    element_id: str,
    *,
    expected_revision: int | None = None,
) -> dict[str, Any]:
    """Reference-only graph cut event: remove element, increment revision, invalidate stale solves."""
    if not isinstance(circuit, dict):
        return _refuse("REFUSED_INVALID_TOPOLOGY", "circuit must be object")
    rev = circuit.get("revision", 1)
    if not isinstance(rev, int) or isinstance(rev, bool) or rev < 1:
        return _refuse("REFUSED_INVALID_TOPOLOGY", "revision must be >= 1")
    if expected_revision is not None and expected_revision != rev:
        return _refuse("REFUSED_STALE_REVISION", f"expected revision {expected_revision}, circuit has {rev}")
    elems = circuit.get("elements")
    if not isinstance(elems, (list, tuple)):
        return _refuse("REFUSED_INVALID_TOPOLOGY", "elements must be sequence")
    if not any(isinstance(e, dict) and e.get("id") == element_id for e in elems):
        return _refuse("REFUSED_UNKNOWN_ELEMENT", f"unknown element id: {element_id}")
    new_circuit = copy.deepcopy(circuit)
    new_circuit["elements"] = [e for e in new_circuit["elements"] if e.get("id") != element_id]
    new_circuit["revision"] = rev + 1
    return {
        "status": "OK", "ok": True,
        "severed_element_id": element_id,
        "old_revision": rev,
        "new_revision": rev + 1,
        "circuit": new_circuit,
        "event": "REFERENCE_ONLY_TOPOLOGY_SEVER_NEW_REVISION_NO_PRODUCTION_INTEGRATION",
    }


# ---------------- coupling to existing verified thermal API / pure fixture ----------------

class ConstantHeatCapacitySink:
    """Explicit pure reference fixture (NOT catalogue thermal model): C dT = Q, no latent heat."""

    kind = "PURE_REFERENCE_CONSTANT_HEAT_CAPACITY_FIXTURE"

    def __init__(self, heat_capacity_J_per_K: float, initial_temperature_K: float,
                 valid_min_K: float, valid_max_K: float, name: str = "constant_C_fixture") -> None:
        if not all(_finite(x) for x in (heat_capacity_J_per_K, initial_temperature_K, valid_min_K, valid_max_K)):
            raise ValueError("sink parameters must be finite")
        if heat_capacity_J_per_K <= 0.0 or valid_min_K > valid_max_K:
            raise ValueError("heat capacity must be > 0 and valid range min <= max")
        if not (valid_min_K <= initial_temperature_K <= valid_max_K):
            raise ValueError("initial temperature outside valid range")
        self.name = name
        self.heat_capacity_J_per_K = float(heat_capacity_J_per_K)
        self.temperature_K = float(initial_temperature_K)
        self.initial_temperature_K = float(initial_temperature_K)
        self.internal_energy_J = self.heat_capacity_J_per_K * (self.temperature_K - 0.0)
        self.initial_internal_energy_J = self.internal_energy_J
        self.cumulative_heat_J = 0.0
        self.valid_min_K = float(valid_min_K)
        self.valid_max_K = float(valid_max_K)
        self.api_calls = 0

    def thermal_capacity_J_per_K(self) -> float:
        return self.heat_capacity_J_per_K

    def state_dict(self) -> dict[str, Any]:
        return {
            "kind": self.kind, "name": self.name,
            "temperature_K": self.temperature_K,
            "internal_energy_J": self.internal_energy_J,
            "heat_capacity_J_per_K": self.heat_capacity_J_per_K,
            "cumulative_heat_J": self.cumulative_heat_J,
            "valid_temperature_range_K": [self.valid_min_K, self.valid_max_K],
            "api_calls": self.api_calls,
        }

    def apply_heat(self, heat_J: float) -> dict[str, Any]:
        if not _finite(heat_J):
            return _refuse("REFUSED_NONFINITE", "heat must be finite")
        if heat_J < 0.0:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "Joule heat deposit must be >= 0")
        before_T = self.temperature_K
        before_E = self.internal_energy_J
        candidate_T = before_T + float(heat_J) / self.heat_capacity_J_per_K
        if candidate_T < self.valid_min_K or candidate_T > self.valid_max_K:
            return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE",
                           f"candidate temperature {candidate_T} outside fixture valid range")
        self.temperature_K = candidate_T
        self.internal_energy_J = before_E + float(heat_J)
        self.cumulative_heat_J += float(heat_J)
        self.api_calls += 1
        return {
            "status": "OK", "ok": True,
            "before": {"temperature_K": before_T, "internal_energy_J": before_E},
            "after": {"temperature_K": self.temperature_K, "internal_energy_J": self.internal_energy_J},
            "applied_heat_J": float(heat_J),
            "thermal_internal_energy_change_J": self.internal_energy_J - before_E,
            "declared_thermal_losses_J": 0.0,
            "thermal_api": self.kind,
        }


class CoreThermalSink:
    """Cumulative adapter over the existing verified spf-core thermal API (run_thermal).

    Temperature/internal energy always come from the verified C++ thermal solver using
    cumulative heat from the original initial reference state; no direct arbitrary T
    increment and no duplicated thermodynamics. Each accepted transfer invokes the API once.
    """

    kind = "EXISTING_VERIFIED_THERMAL_API_CUMULATIVE_ADAPTER"

    def __init__(self, material_id: str, mass_kg: float, initial_temperature_K: float,
                 valid_min_K: float | None = None, valid_max_K: float | None = None) -> None:
        from .experiments import run_thermal  # existing verified API layer

        self.material_id = material_id
        self.mass_kg = float(mass_kg)
        self.initial_temperature_K = float(initial_temperature_K)
        self.valid_min_K = None if valid_min_K is None else float(valid_min_K)
        self.valid_max_K = None if valid_max_K is None else float(valid_max_K)
        self.cumulative_heat_J = 0.0
        self.api_calls = 0
        initial = run_thermal(material_id, self.mass_kg, self.initial_temperature_K, 0.0, verify_oracle=True)
        if not initial.get("verified"):
            raise ValueError("existing verified thermal API failed for initial state")
        res = initial["result"]
        self.capability_status = "AVAILABLE_CALLABLE_EXISTING_VERIFIED_THERMAL_API"
        self.temperature_K = float(res["state_after"]["temperature_K"])
        self.internal_energy_J = float(res["state_after"]["internal_energy_J"])
        self.phase = res["state_after"].get("phase")
        self.last_state = copy.deepcopy(res["state_after"])
        prof = res.get("profile", {})
        cp = {"Solid": prof.get("cp_solid_J_per_kgK"), "Liquid": prof.get("cp_liquid_J_per_kgK"),
              "Gas": prof.get("cp_gas_J_per_kgK")}.get(self.phase, prof.get("cp_solid_J_per_kgK"))
        self._heat_capacity_J_per_K = float(cp) * self.mass_kg if cp else None
        self.api_calls = 1

    def thermal_capacity_J_per_K(self) -> float | None:
        return self._heat_capacity_J_per_K

    def state_dict(self) -> dict[str, Any]:
        return {
            "kind": self.kind, "material_id": self.material_id, "mass_kg": self.mass_kg,
            "initial_temperature_K": self.initial_temperature_K,
            "temperature_K": self.temperature_K,
            "internal_energy_J": self.internal_energy_J,
            "phase": self.phase,
            "cumulative_heat_J": self.cumulative_heat_J,
            "valid_temperature_range_K": [
                self.valid_min_K if self.valid_min_K is not None else "UNBOUNDED_BY_CALLER",
                self.valid_max_K if self.valid_max_K is not None else "UNBOUNDED_BY_CALLER",
            ],
            "thermal_capacity_estimate_J_per_K": self._heat_capacity_J_per_K,
            "api_calls": self.api_calls,
            "capability_status": self.capability_status,
        }

    def apply_heat(self, heat_J: float) -> dict[str, Any]:
        if not _finite(heat_J):
            return _refuse("REFUSED_NONFINITE", "heat must be finite")
        if heat_J < 0.0:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "Joule heat deposit must be >= 0")
        candidate_cumulative = self.cumulative_heat_J + float(heat_J)
        before_T = self.temperature_K
        before_E = self.internal_energy_J
        try:
            from .experiments import run_thermal
            run = run_thermal(
                self.material_id, self.mass_kg, self.initial_temperature_K, candidate_cumulative, verify_oracle=True
            )
        except Exception as exc:  # fail closed, no state mutation
            return _refuse("REFUSED_THERMAL_API_ERROR", f"verified thermal API error: {type(exc).__name__}: {exc}")
        if not run.get("verified"):
            return _refuse("REFUSED_THERMAL_API_ERROR", "verified thermal API did not report verified state")
        res = run["result"]
        if res.get("status") != "OK":
            return _refuse("REFUSED_THERMAL_API_ERROR", "verified thermal API returned non-OK")
        after = res["state_after"]
        after_T = float(after["temperature_K"])
        after_E = float(after["internal_energy_J"])
        if not (math.isfinite(after_T) and math.isfinite(after_E)):
            return _refuse("REFUSED_THERMAL_API_ERROR", "thermal API produced nonfinite state")
        if self.valid_min_K is not None and after_T < self.valid_min_K:
            return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "thermal state below valid range")
        if self.valid_max_K is not None and after_T > self.valid_max_K:
            return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "thermal state above valid range")
        self.cumulative_heat_J = candidate_cumulative
        self.api_calls += 1
        self.temperature_K = after_T
        self.internal_energy_J = after_E
        self.phase = after.get("phase")
        self.last_state = copy.deepcopy(after)
        return {
            "status": "OK", "ok": True,
            "before": {"temperature_K": before_T, "internal_energy_J": before_E},
            "after": {"temperature_K": after_T, "internal_energy_J": after_E, "phase": self.phase},
            "applied_heat_J": float(heat_J),
            "thermal_internal_energy_change_J": after_E - before_E,
            "declared_thermal_losses_J": 0.0,
            "thermal_api": self.kind,
            "thermal_api_energy_conserved": bool(res.get("energy_balance", {}).get("energy_conserved")),
            "thermal_api_ledger": copy.deepcopy(res.get("energy_balance", {})),
            "thermal_api_calls_after": self.api_calls,
        }


class CoupledElectrothermalState:
    """Atomic partitioned DC Joule -> thermal coupling state with request journal."""

    COUPLING_SCHEME = "STAGGERED_EXPLICIT_FIRST_ORDER_FROZEN_R_DURING_STEP"

    def __init__(self, circuit: dict[str, Any], thermal_sink: Any) -> None:
        if not isinstance(circuit, dict):
            raise ValueError("circuit dict required")
        self.circuit = copy.deepcopy(circuit)
        self.thermal_sink = copy.deepcopy(thermal_sink)
        self.state_revision = 1
        self.journal: dict[str, dict[str, Any]] = {}
        self.step_count = 0
        self.request_seq = 0

    def state_dict(self) -> dict[str, Any]:
        return {
            "state_revision": self.state_revision,
            "circuit_revision": self.circuit.get("revision", 1),
            "thermal_sink": self.thermal_sink.state_dict(),
            "journal_ids": sorted(self.journal.keys()),
            "step_count": self.step_count,
            "coupling_scheme": self.COUPLING_SCHEME,
        }

    def _circuit_at_temperature(self) -> dict[str, Any]:
        c = copy.deepcopy(self.circuit)
        T = float(self.thermal_sink.temperature_K)
        for e in c.get("elements", []):
            if isinstance(e, dict) and e.get("type") == "resistor" and "material_fixture" in e:
                e["temperature_K"] = T
        return c

    def step(
        self, request_id: str, dt_s: float, *, expected_revision: int | None = None,
        valid_temperature_range_K: tuple[float, float] | list[float] | None = None,
    ) -> dict[str, Any]:
        if not isinstance(request_id, str) or not request_id.strip():
            return _refuse("REFUSED_INVALID_SOURCE_ID", "request_id must be nonempty string")
        if not _finite(dt_s) or float(dt_s) <= 0.0:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "dt_s must be finite and > 0")
        payload = {
            "dt_s": float(dt_s),
            "expected_revision": None if expected_revision is None else int(expected_revision),
            "valid_temperature_range_K": None if valid_temperature_range_K is None else [float(x) for x in valid_temperature_range_K],
        }
        payload_sig = hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest()
        if request_id in self.journal:
            entry = self.journal[request_id]
            if entry["payload_signature"] != payload_sig:
                return _refuse("REFUSED_REQUEST_ID_CONFLICT", "request_id already used with different payload")
            replay = copy.deepcopy(entry["result"])
            replay["idempotent_replay"] = True
            return replay
        if expected_revision is not None and expected_revision != self.state_revision:
            return _refuse("REFUSED_STALE_REVISION",
                           f"expected revision {expected_revision}, coupled state has {self.state_revision}")
        if valid_temperature_range_K is not None:
            if (not isinstance(valid_temperature_range_K, (list, tuple)) or len(valid_temperature_range_K) != 2
                    or not all(_finite(x) for x in valid_temperature_range_K)
                    or valid_temperature_range_K[0] > valid_temperature_range_K[1]):
                return _refuse("REFUSED_NUMERIC_DOMAIN", "valid_temperature_range_K must be finite [min,max]")
        # Step 1: solve circuit frozen at current thermal state.
        circuit_at_T = self._circuit_at_temperature()
        solved = solve_dc_circuit(circuit_at_T)
        if not solved.get("ok"):
            return solved
        dt = float(dt_s)
        resistor_heat = {rid: solved["resistor_powers_W"][rid] * dt for rid in solved["resistor_powers_W"]}
        total_heat = sum(resistor_heat.values())
        if not math.isfinite(total_heat) or total_heat < 0.0:
            return _refuse("REFUSED_NONFINITE", "Joule heat overflowed or negative")
        # Stability criterion: dt * max_i |d ln R_i/dT| * P_i / C <= 1.
        C = self.thermal_sink.thermal_capacity_J_per_K()
        if C is None:
            C = 1.0  # alpha=0 fixed-R scope has zero feedback; cannot silently hide if alpha present
        stability_index = 0.0
        for e in circuit_at_T.get("elements", []):
            if not isinstance(e, dict) or e.get("type") != "resistor":
                continue
            if "material_fixture" in e and e.get("material_fixture"):
                fx = e["material_fixture"]
                alpha = fx.get("alpha_per_K", fx.get("temperature_coefficient_per_K")) if isinstance(fx, dict) else None
                if alpha is None:
                    continue
                alb = abs(float(alpha))
                Tref = float(fx.get("reference_temperature_K", self.thermal_sink.temperature_K))
                factor = 1.0 + float(alpha) * (self.thermal_sink.temperature_K - Tref)
                dlnR = alb / abs(factor) if factor != 0.0 else float("inf")
                p = solved["resistor_powers_W"].get(e.get("id"), 0.0)
                if not math.isfinite(dlnR) or not math.isfinite(p):
                    return _refuse("REFUSED_COUPLING_STABILITY_LIMIT", "nonfinite local electrothermal feedback rate")
                stability_index = max(stability_index, dt * dlnR * p / max(abs(C), 1e-300))
        if not math.isfinite(stability_index) or stability_index > COUPLING_STABILITY_INDEX_MAX:
            return _refuse("REFUSED_COUPLING_STABILITY_LIMIT",
                           f"declared explicit coupling stability index {stability_index} > 1")
        # Step 2: apply Joule heat once to a candidate thermal sink; commit atomically.
        candidate_sink = copy.deepcopy(self.thermal_sink)
        thermal_before = candidate_sink.state_dict()
        heat_res = candidate_sink.apply_heat(total_heat)
        if not heat_res.get("ok"):
            return heat_res
        after_T = float(candidate_sink.temperature_K)
        if valid_temperature_range_K is not None:
            if after_T < float(valid_temperature_range_K[0]) or after_T > float(valid_temperature_range_K[1]):
                return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE",
                               "thermal state after step outside explicit valid range; no clamp/commit")
        thermal_after = candidate_sink.state_dict()
        electrical_work = solved["source_power_total_delivered_W"] * dt
        elec_res = electrical_work - (total_heat + 0.0)
        thermal_change = float(heat_res["thermal_internal_energy_change_J"])
        therm_res = total_heat - (thermal_change + 0.0)
        result = {
            "status": "OK", "ok": True,
            "request_id": request_id,
            "idempotent_replay": False,
            "dt_s": dt,
            "state_revision_before": self.state_revision,
            "state_revision_after": self.state_revision + 1,
            "circuit_solution": solved,
            "resistor_heat_J": resistor_heat,
            "total_joule_heat_J": total_heat,
            "integrated_electrical_work_J": electrical_work,
            "electromagnetic_storage_change_J": 0.0,
            "declared_electrical_losses_J": 0.0,
            "electrical_balance_residual_J": elec_res,
            "thermal_state_before": thermal_before,
            "thermal_state_after": thermal_after,
            "thermal_internal_energy_change_J": thermal_change,
            "declared_thermal_losses_J": 0.0,
            "thermal_balance_residual_J": therm_res,
            "thermal_transfer_detail": copy.deepcopy(heat_res),
            "stability_index": stability_index,
            "stability_limit": COUPLING_STABILITY_INDEX_MAX,
            "coupling_scheme": self.COUPLING_SCHEME,
            "declared_local_error_order": "O(dt^2) local, O(dt) global for constant-C first-order explicit staggered step",
            "source_authority": "IDEAL_EXTERNAL_DC_SOURCES_OPEN_SYSTEM",
            "thermal_update_count": 1,
            "compensation_J": 0.0,
        }
        # Commit only after all validations/thermal transfer succeeded.
        self.thermal_sink = candidate_sink
        self.state_revision += 1
        self.step_count += 1
        self.journal[request_id] = {
            "payload": payload,
            "payload_signature": payload_sig,
            "result": copy.deepcopy(result),
        }
        return result
