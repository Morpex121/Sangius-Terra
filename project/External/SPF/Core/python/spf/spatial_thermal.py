"""SPF-SPATIAL-THERMAL-CONDUCTION-1 Pack 5-7 Gate A Python reference.

Bounded finite control-volume thermal graph (1D slab / small orthogonal 2D
examples, not arbitrary FEM/CFD): explicit cells/geometry/mass/material,
symmetric edge conductance G [W/K], existing verified enthalpy/phase model or
explicit constant-capacity SI fixture, conservative explicit substeps,
insulated/prescribed-flux/prescribed-temperature/Dirichlet external-reservoir
ledger, topology revision and homogeneous-only conservative split guard.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from typing import Any

from .catalog import get_catalog
from .oracle import oracle_profile, enthalpy_at_temperature, state_from_enthalpy

MAX_CELLS = 100000
MAX_EDGES = 500000
MAX_BCS = 100000
MAX_STEPS = 1000
MAX_SUBSTEPS_PER_STEP = 100000
MAX_TOTAL_SUBSTEPS = 1000000
DT_MIN_S = 1.0e-9
DT_MAX_S = 1.0e6
T_MIN_K = 0.0
T_MAX_K = 1.0e7
G_MAX = 1.0e9
ENERGY_MAX_J = 1.0e12
MASS_MAX = 1.0e9
VOLUME_MAX = 1.0e9
SAFETY_FACTOR = 0.5
LEDGER_ABS_TOL_J = 1.0e-3
LEDGER_SCALE_REL_TOL = 1.0e-4


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _material_profile(material_id: str) -> tuple[dict[str, Any] | None, tuple[float, float, float] | None, dict[str, Any] | None]:
    try:
        rec = get_catalog().get(material_id)
    except Exception:
        rec = None
    if rec is None:
        return None, None, _refuse("REFUSED_UNKNOWN_MATERIAL", f"unknown catalog material: {material_id}")
    p = oracle_profile(rec)
    cps = (float(p["cp_solid"]), float(p["cp_liquid"]), float(p["cp_gas"]))
    if not all(math.isfinite(c) and c > 0.0 for c in cps):
        return None, None, _refuse("REFUSED_UNKNOWN_MATERIAL", "material has no positive verified heat capacities")
    return p, cps, None


def _solid_fraction(p: dict[str, Any], enthalpy_j_per_kg: float, phase: str) -> float:
    lf = p["h_melt_end"] - p["h_melt_start"]
    if lf > 1.0e-8:
        return max(0.0, min(1.0, (p["h_melt_end"] - enthalpy_j_per_kg) / lf))
    return 1.0 if phase == "Solid" else 0.0


def _validate(protocol: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(protocol, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    gt = protocol.get("graph_type", "declared_graph")
    if gt not in ("1d_slab", "2d_orthogonal", "declared_graph"):
        return None, _refuse("REFUSED_UNSUPPORTED_GRAPH_TYPE", "graph_type must be 1d_slab/2d_orthogonal/declared_graph")
    steps = protocol.get("steps", 1)
    if not isinstance(steps, int) or isinstance(steps, bool) or steps < 1 or steps > MAX_STEPS:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "steps outside budget [1,1000]")
    dt = protocol.get("dt_s")
    if not _finite(dt):
        return None, _refuse("REFUSED_NONFINITE", "dt_s must be finite")
    dt = float(dt)
    if dt < DT_MIN_S or dt > DT_MAX_S:
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dt_s outside declared range")
    sub_budget = protocol.get("substep_budget", MAX_SUBSTEPS_PER_STEP)
    if not isinstance(sub_budget, int) or isinstance(sub_budget, bool) or sub_budget < 1 or sub_budget > MAX_TOTAL_SUBSTEPS:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "substep_budget outside bound")
    edge_budget = protocol.get("edge_eval_budget", 500000000)
    if not isinstance(edge_budget, int) or isinstance(edge_budget, bool) or edge_budget < 1:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "edge_eval_budget invalid")
    raw_cells = protocol.get("cells")
    raw_edges = protocol.get("edges")
    raw_bcs = protocol.get("boundary_conditions", [])
    if not isinstance(raw_cells, (list, tuple)) or not isinstance(raw_edges, (list, tuple)) or not isinstance(raw_bcs, (list, tuple)):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "cells/edges/boundary_conditions must be lists")
    if len(raw_cells) < 1 or len(raw_cells) > MAX_CELLS or len(raw_edges) > MAX_EDGES or len(raw_bcs) > MAX_BCS:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "graph size exceeds declared budget")
    cells: list[dict[str, Any]] = []
    for idx, c in enumerate(raw_cells):
        if not isinstance(c, dict):
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "cell must be object")
        mass = c.get("mass_kg")
        vol = c.get("volume_m3")
        T0 = c.get("initial_temperature_K")
        if not _finite(mass) or not _finite(vol) or not _finite(T0):
            return None, _refuse("REFUSED_NONFINITE", "cell mass/volume/temperature must be finite")
        mass, vol, T0 = float(mass), float(vol), float(T0)
        if mass <= 0.0 or mass > MASS_MAX or vol <= 0.0 or vol > VOLUME_MAX:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "cell mass/volume must be >0 in bounds")
        if T0 < T_MIN_K or T0 > T_MAX_K:
            return None, _refuse("REFUSED_NUMERIC_DOMAIN", "initial temperature outside absolute bounds")
        tr = c.get("valid_temperature_range_K", [0.0, 1.0e7])
        if not isinstance(tr, (list, tuple)) or len(tr) != 2 or not all(_finite(x) for x in tr):
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "valid_temperature_range_K must be [min,max]")
        Tmin, Tmax = float(tr[0]), float(tr[1])
        if Tmin < 0.0 or Tmin > Tmax or T0 < Tmin or T0 > Tmax:
            return None, _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "initial temperature outside valid range")
        k = c.get("thermal_conductivity_W_per_m_K", None)
        if k is not None:
            if not _finite(k):
                return None, _refuse("REFUSED_NONFINITE", "thermal conductivity must be finite")
            k = float(k)
            if k < 0.0:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "thermal conductivity must be >=0")
        mid = c.get("material_id")
        if mid is not None:
            if not isinstance(mid, str) or not mid.strip():
                return None, _refuse("REFUSED_INVALID_PROTOCOL", "material_id must be nonempty string")
            prof, cps, err = _material_profile(mid)
            if err:
                return None, err
            assert prof is not None and cps is not None
            C_floor = mass * min(cps)
            cells.append({"kind": "verified_material", "material_id": mid, "profile": prof, "cps": cps,
                          "mass_kg": mass, "volume_m3": vol, "Tmin": Tmin, "Tmax": Tmax,
                          "k": k, "C_floor": C_floor,
                          "T0": T0, "U0": mass * enthalpy_at_temperature(prof, T0, prof["initial_phase"]),
                          "phase0": prof["initial_phase"]})
        else:
            C = c.get("heat_capacity_J_per_K")
            if not _finite(C):
                return None, _refuse("REFUSED_NONFINITE", "constant-capacity cell requires explicit heat_capacity_J_per_K")
            C = float(C)
            if C <= 0.0 or C > ENERGY_MAX_J:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "heat_capacity_J_per_K must be >0 in bounds")
            cells.append({"kind": "constant_capacity_fixture", "mass_kg": mass, "volume_m3": vol,
                          "Tmin": Tmin, "Tmax": Tmax, "k": k, "C_floor": C,
                          "T0": T0, "U0": C * T0, "phase0": "ConstantCapacityFixture"})
    edges: list[dict[str, Any]] = []
    seen_pairs: set[tuple[int, int]] = set()
    for e in raw_edges:
        if not isinstance(e, dict):
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "edge must be object")
        i, j = e.get("i"), e.get("j")
        if not isinstance(i, int) or isinstance(i, bool) or not isinstance(j, int) or isinstance(j, bool):
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "edge indices must be integers")
        if i < 0 or j < 0 or i >= len(cells) or j >= len(cells):
            return None, _refuse("REFUSED_UNKNOWN_CELL", "edge references unknown cell")
        if i == j:
            return None, _refuse("REFUSED_SELF_EDGE", "self edge not allowed")
        key = (min(i, j), max(i, j))
        if key in seen_pairs:
            return None, _refuse("REFUSED_DUPLICATE_EDGE", "duplicate undirected edge")
        seen_pairs.add(key)
        if "G_W_per_K" in e and e.get("G_W_per_K") is not None:
            G = e.get("G_W_per_K")
            if not _finite(G):
                return None, _refuse("REFUSED_NONFINITE", "G_W_per_K must be finite")
            G = float(G)
            if G < 0.0 or G > G_MAX:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "G_W_per_K must be in [0,G_MAX]")
            edges.append({"i": i, "j": j, "G": G, "mode": "explicit_G"})
        else:
            area = e.get("area_m2"); li = e.get("length_i_m"); lj = e.get("length_j_m")
            contact = e.get("contact_resistance_m2K_per_W", 0.0)
            if not all(_finite(x) for x in (area, li, lj, contact)):
                return None, _refuse("REFUSED_NONFINITE", "edge geometry/contact must be finite")
            area, li, lj, contact = float(area), float(li), float(lj), float(contact)
            if area <= 0.0 or li <= 0.0 or lj <= 0.0 or contact < 0.0:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "edge geometry requires area>0, lengths>0, contact>=0")
            ki = cells[i]["k"]; kj = cells[j]["k"]
            if ki is None or kj is None:
                return None, _refuse("REFUSED_THERMAL_CONDUCTIVITY_UNKNOWN",
                                     "geometry edge requires explicit cell thermal_conductivity_W_per_m_K or explicit G_W_per_K")
            Ri = li / (2.0 * ki * area) if ki > 0.0 else math.inf
            Rj = lj / (2.0 * kj * area) if kj > 0.0 else math.inf
            Rc = contact / area
            if math.isinf(Ri) or math.isinf(Rj):
                G = 0.0
            else:
                Rtot = Ri + Rj + Rc
                if not math.isfinite(Rtot) or Rtot <= 0.0:
                    return None, _refuse("REFUSED_NUMERIC_DOMAIN", "nonpositive/nonfinite series thermal resistance")
                G = 1.0 / Rtot
                if not math.isfinite(G) or G < 0.0 or G > G_MAX:
                    return None, _refuse("REFUSED_OVERFLOW", "computed conductance outside bounds")
            edges.append({"i": i, "j": j, "G": G, "mode": "series_geometry",
                          "area_m2": area, "length_i_m": li, "length_j_m": lj,
                          "contact_resistance_m2K_per_W": contact,
                          "R_total_K_per_W": None if math.isinf(Ri) or math.isinf(Rj) else Ri + Rj + Rc})
    bcs: list[dict[str, Any]] = []
    bc_cells: set[int] = set()
    dirichlet: set[int] = set()
    for b in raw_bcs:
        if not isinstance(b, dict):
            return None, _refuse("REFUSED_INVALID_BC", "boundary condition must be object")
        typ = b.get("type"); cell = b.get("cell")
        if typ not in ("flux", "prescribed_temperature", "dirichlet"):
            return None, _refuse("REFUSED_INVALID_BC", "BC type must be flux/prescribed_temperature/dirichlet")
        if not isinstance(cell, int) or isinstance(cell, bool) or cell < 0 or cell >= len(cells):
            return None, _refuse("REFUSED_UNKNOWN_CELL", "BC references unknown cell")
        if cell in bc_cells:
            return None, _refuse("REFUSED_INVALID_BC", "at most one BC per cell")
        bc_cells.add(cell)
        if typ == "flux":
            q = b.get("heat_flux_W_per_m2"); area = b.get("area_m2")
            if not _finite(q) or not _finite(area):
                return None, _refuse("REFUSED_NONFINITE", "flux BC requires finite heat_flux_W_per_m2/area_m2")
            q, area = float(q), float(area)
            if area <= 0.0 or abs(q) > 1.0e15:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "flux BC area must be >0 and flux bounded")
            bcs.append({"type": typ, "cell": cell, "heat_flux_W_per_m2": q, "area_m2": area,
                        "sign": "positive_into_cell"})
        elif typ == "prescribed_temperature":
            Tb = b.get("temperature_K"); h = b.get("h_W_per_m2K"); area = b.get("area_m2")
            if not all(_finite(x) for x in (Tb, h, area)):
                return None, _refuse("REFUSED_NONFINITE", "prescribed_temperature BC requires finite T/h/area")
            Tb, h, area = float(Tb), float(h), float(area)
            if Tb < T_MIN_K or Tb > T_MAX_K or h < 0.0 or area <= 0.0:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "prescribed_temperature BC bounds invalid")
            Gbc = h * area
            if not math.isfinite(Gbc) or Gbc > G_MAX:
                return None, _refuse("REFUSED_OVERFLOW", "BC conductance outside bounds")
            bcs.append({"type": typ, "cell": cell, "temperature_K": Tb, "h_W_per_m2K": h,
                        "area_m2": area, "G_W_per_K": Gbc})
        else:
            Tb = b.get("temperature_K")
            if not _finite(Tb):
                return None, _refuse("REFUSED_NONFINITE", "dirichlet BC requires finite temperature_K")
            Tb = float(Tb)
            if Tb < T_MIN_K or Tb > T_MAX_K:
                return None, _refuse("REFUSED_NUMERIC_DOMAIN", "dirichlet temperature out of bounds")
            if abs(Tb - cells[cell]["T0"]) > 1.0e-9:
                return None, _refuse("REFUSED_DIRICHLET_INITIAL_MISMATCH",
                                     "Dirichlet cell initial temperature must match fixed temperature")
            dirichlet.add(cell)
            bcs.append({"type": typ, "cell": cell, "temperature_K": Tb})
    if len(dirichlet) >= 2:
        for e in edges:
            if e["i"] in dirichlet and e["j"] in dirichlet:
                return None, _refuse("REFUSED_DIRICHLET_DIRICHLET_EDGE", "edge between two Dirichlet cells not supported")
    # conservative stability estimate
    S = [0.0] * len(cells)
    for e in edges:
        S[e["i"]] += e["G"]; S[e["j"]] += e["G"]
    for b in bcs:
        if b["type"] == "prescribed_temperature":
            S[b["cell"]] += b["G_W_per_K"]
    stable_h = math.inf
    for i, c in enumerate(cells):
        if i in dirichlet or S[i] <= 0.0:
            continue
        hi = SAFETY_FACTOR * c["C_floor"] / S[i]
        if hi < stable_h:
            stable_h = hi
    if math.isinf(stable_h):
        nsub = 1
    else:
        nsub = max(1, int(math.ceil(dt / stable_h - 1.0e-12)))
    if nsub > sub_budget or nsub * steps > MAX_TOTAL_SUBSTEPS:
        return None, _refuse("REFUSED_DT_STABILITY_BUDGET",
                             f"required substeps per step {nsub} exceeds budget {sub_budget} or total bound")
    if nsub * steps * max(1, len(edges)) > edge_budget:
        return None, _refuse("REFUSED_BUDGET_EXCEEDED", "edge evaluation work budget exceeded")
    p = {"graph_type": gt, "cells": cells, "edges": edges, "bcs": bcs,
         "dirichlet": dirichlet, "steps": steps, "dt_s": dt, "nsub": nsub,
         "stable_dt_estimate_s": stable_h, "substep_budget": sub_budget,
         "edge_eval_budget": edge_budget}
    return p, None


def _initial_states(cells: list[dict[str, Any]]) -> list[dict[str, Any]]:
    st: list[dict[str, Any]] = []
    for c in cells:
        if c["kind"] == "constant_capacity_fixture":
            st.append({"T": c["T0"], "U": c["U0"], "phase": c["phase0"], "solid_fraction": 1.0,
                       "e": 0.0, "h": 0.0})
        else:
            p = c["profile"]; m = c["mass_kg"]
            e = c["U0"]
            T, phase = state_from_enthalpy(p, e / m, c["phase0"])
            st.append({"T": T, "U": e, "phase": phase,
                       "solid_fraction": _solid_fraction(p, e / m, phase),
                       "e": e, "h": e / m})
    return st


def _simulate_segment(p: dict[str, Any], state_in: list[dict[str, Any]], duration: float) -> dict[str, Any]:
    cells = p["cells"]; edges = p["edges"]; bcs = p["bcs"]; dirichlet = p["dirichlet"]
    n = len(cells)
    S = [0.0] * n
    for e in edges:
        S[e["i"]] += e["G"]; S[e["j"]] += e["G"]
    for b in bcs:
        if b["type"] == "prescribed_temperature":
            S[b["cell"]] += b["G_W_per_K"]
    stable_h = math.inf
    for i, c in enumerate(cells):
        if i in dirichlet or S[i] <= 0.0:
            continue
        hi = SAFETY_FACTOR * c["C_floor"] / S[i]
        if hi < stable_h:
            stable_h = hi
    nsub = 1 if math.isinf(stable_h) else max(1, int(math.ceil(duration / stable_h - 1.0e-12)))
    if nsub > p["substep_budget"] or nsub > MAX_TOTAL_SUBSTEPS:
        return _refuse("REFUSED_DT_STABILITY_BUDGET", "required substeps exceed budget")
    if nsub * max(1, len(edges)) > p["edge_eval_budget"]:
        return _refuse("REFUSED_BUDGET_EXCEEDED", "edge evaluation budget exceeded")
    h = duration / float(nsub)
    state = copy.deepcopy(state_in)
    U0_total = sum(s["U"] for s in state)
    ext_change = 0.0; flux_total = 0.0; temp_total = 0.0; dir_total = 0.0
    max_step_res = 0.0; edge_res = 0.0; noop_substeps = 0
    edge_evals = 0; thermal_calls = 0; cell_updates = 0; max_q_abs = 0.0

    def snapshot():
        return copy.deepcopy(state)

    for _sub in range(nsub):
        old_states = snapshot()
        old_U = sum(s["U"] for s in state)
        # exact equilibrium no-op proof: no flux, no boundary temp difference, all edge endpoint T equal
        Tvals = [s["T"] for s in state]
        eq = True
        for b in bcs:
            if b["type"] == "flux":
                if b["heat_flux_W_per_m2"] != 0.0:
                    eq = False; break
            elif b["type"] == "prescribed_temperature":
                if b["G_W_per_K"] != 0.0 and b["temperature_K"] != Tvals[b["cell"]]:
                    eq = False; break
        if eq:
            for e in edges:
                if e["G"] != 0.0 and Tvals[e["i"]] != Tvals[e["j"]]:
                    eq = False; break
        if eq:
            # also Dirichlet/phase no source; no evolution/heat/source events and state unchanged
            noop_substeps += 1
            continue
        Q = [0.0] * n
        sub_ext = 0.0; sub_flux = 0.0; sub_temp = 0.0; sub_dir = 0.0
        for e in edges:
            i, j, G = e["i"], e["j"], e["G"]
            if G == 0.0:
                continue
            edge_evals += 1
            qi = G * (Tvals[j] - Tvals[i]) * h
            qj = -qi
            edge_res += qi + qj
            di = i in dirichlet; dj = j in dirichlet
            if not di:
                Q[i] += qi
            if not dj:
                Q[j] += qj
            if di and not dj:
                sub_ext += qi; sub_dir += qi
            elif dj and not di:
                sub_ext += qj; sub_dir += qj
        for b in bcs:
            typ = b["type"]; ci = b["cell"]
            if typ == "flux":
                qb = b["heat_flux_W_per_m2"] * b["area_m2"] * h
                Q[ci] += qb; sub_ext -= qb; sub_flux += qb
            elif typ == "prescribed_temperature":
                qb = b["G_W_per_K"] * (b["temperature_K"] - Tvals[ci]) * h
                Q[ci] += qb; sub_ext -= qb; sub_temp += qb
        # apply cell updates to candidate state
        for i, c in enumerate(cells):
            if i in dirichlet:
                continue
            q = Q[i]
            if not math.isfinite(q):
                return _refuse("REFUSED_OVERFLOW", "cell heat nonfinite")
            max_q_abs = max(max_q_abs, abs(q))
            s = state[i]
            if c["kind"] == "constant_capacity_fixture":
                Unew = s["U"] + q
                if not math.isfinite(Unew):
                    return _refuse("REFUSED_OVERFLOW", "cell internal energy nonfinite")
                Tnew = Unew / c["C_floor"]
                if Unew < 0.0 or Tnew < c["Tmin"] or Tnew > c["Tmax"]:
                    return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "constant-C cell out of valid range/negative energy")
                state[i] = {"T": Tnew, "U": Unew, "phase": "ConstantCapacityFixture",
                            "solid_fraction": 1.0, "e": 0.0, "h": 0.0}
                cell_updates += 1
            else:
                prof = c["profile"]; m = c["mass_kg"]
                cold = s["e"] + q
                if not math.isfinite(cold):
                    return _refuse("REFUSED_OVERFLOW", "cell enthalpy nonfinite")
                if cold < 0.0:
                    return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "thermal API would clamp negative energy; refused")
                hnew = cold / m
                Tnew, phnew = state_from_enthalpy(prof, hnew, s["phase"])
                if not (math.isfinite(Tnew) and math.isfinite(cold)) or Tnew < c["Tmin"] or Tnew > c["Tmax"]:
                    return _refuse("REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "verified material cell out of valid range")
                state[i] = {"T": Tnew, "U": cold, "phase": phnew,
                            "solid_fraction": _solid_fraction(prof, hnew, phnew),
                            "e": cold, "h": hnew}
                cell_updates += 1
        new_U = sum(s["U"] for s in state)
        step_res = (new_U - old_U) + sub_ext
        scale = max(1.0, abs(new_U), abs(old_U), abs(sub_ext), max_q_abs)
        tol = LEDGER_ABS_TOL_J + LEDGER_SCALE_REL_TOL * scale
        if abs(step_res) > tol:
            state = old_states
            return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", f"substep ledger residual {step_res} exceeds {tol}")
        max_step_res = max(max_step_res, abs(step_res))
        ext_change += sub_ext; flux_total += sub_flux; temp_total += sub_temp; dir_total += sub_dir
    U1_total = sum(s["U"] for s in state)
    total_res = (U1_total - U0_total) + ext_change
    scale = max(1.0, abs(U0_total), abs(U1_total), abs(ext_change))
    tol = LEDGER_ABS_TOL_J + LEDGER_SCALE_REL_TOL * scale
    if abs(total_res) > tol or abs(edge_res) > 1e-12:
        return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "request ledger residual exceeds tolerance")
    return {
        "status": "OK", "ok": True, "graph_type": p["graph_type"],
        "cells": n, "edges": len(edges), "boundary_conditions": len(bcs),
        "dt_s": duration, "substeps_total": nsub, "noop_substeps": noop_substeps,
        "stable_dt_estimate_s": None if math.isinf(stable_h) else stable_h,
        "stability_safety_factor": SAFETY_FACTOR,
        "edge_count_evaluated": edge_evals, "thermal_api_calls": thermal_calls,
        "cell_update_count": cell_updates,
        "initial_total_internal_energy_J": U0_total,
        "total_internal_energy_J": U1_total,
        "delta_total_internal_energy_J": U1_total - U0_total,
        "external_reservoir_energy_change_J": ext_change,
        "external_flux_into_cells_J": flux_total,
        "external_prescribed_temperature_into_cells_J": temp_total,
        "external_dirichlet_reservoir_change_J": dir_total,
        "edge_exchange_residual_J": edge_res,
        "max_step_energy_residual_J": max_step_res,
        "energy_residual_J": total_res,
        "compensation_J": 0.0,
        "final_temperature_K": [s["T"] for s in state],
        "final_internal_energy_J": [s["U"] for s in state],
        "final_phase": [s["phase"] for s in state],
        "final_solid_fraction": [s["solid_fraction"] for s in state],
        "_new_state": state,
    }


def simulate_conduction(protocol: Any) -> dict[str, Any]:
    p, err = _validate(protocol)
    if err:
        return err
    assert p is not None
    state = _initial_states(p["cells"])
    U0_total = sum(s["U"] for s in state)
    totals = {"delta_total_internal_energy_J": 0.0, "external_reservoir_energy_change_J": 0.0,
              "external_flux_into_cells_J": 0.0, "external_prescribed_temperature_into_cells_J": 0.0,
              "external_dirichlet_reservoir_change_J": 0.0, "edge_exchange_residual_J": 0.0,
              "max_step_energy_residual_J": 0.0, "energy_residual_J": 0.0}
    substeps_total = 0; noop_total = 0; edge_evals = 0; cell_updates = 0; max_step = 0.0
    step_records = []
    time_s = 0.0
    for k in range(p["steps"]):
        r = _simulate_segment(p, state, p["dt_s"])
        if not r.get("ok"):
            r = copy.deepcopy(r); r["failed_step"] = k
            return r
        state = r.pop("_new_state")
        for key in ("delta_total_internal_energy_J", "external_reservoir_energy_change_J",
                    "external_flux_into_cells_J", "external_prescribed_temperature_into_cells_J",
                    "external_dirichlet_reservoir_change_J", "edge_exchange_residual_J"):
            totals[key] += float(r[key])
        max_step = max(max_step, abs(r["energy_residual_J"]), abs(r["max_step_energy_residual_J"]))
        totals["max_step_energy_residual_J"] = max_step
        totals["energy_residual_J"] += float(r["energy_residual_J"])
        substeps_total += int(r["substeps_total"]); noop_total += int(r["noop_substeps"])
        edge_evals += int(r["edge_count_evaluated"]); cell_updates += int(r["cell_update_count"])
        step_records.append({"step": k, "t_start_s": time_s, "t_end_s": time_s + p["dt_s"],
                             "substeps": r["substeps_total"], "noop_substeps": r["noop_substeps"],
                             "total_internal_energy_J": r["total_internal_energy_J"],
                             "external_reservoir_energy_change_J": r["external_reservoir_energy_change_J"],
                             "energy_residual_J": r["energy_residual_J"]})
        time_s += p["dt_s"]
    U1_total = sum(s["U"] for s in state)
    total_res = (U1_total - U0_total) + totals["external_reservoir_energy_change_J"]
    scale = max(1.0, abs(U0_total), abs(U1_total), abs(totals["external_reservoir_energy_change_J"]))
    tol = LEDGER_ABS_TOL_J + LEDGER_SCALE_REL_TOL * scale
    if abs(total_res) > tol or abs(totals["edge_exchange_residual_J"]) > 1e-12:
        return _refuse("REFUSED_ENERGY_LEDGER_RESIDUAL", "aggregate ledger residual exceeds tolerance")
    out = {
        "status": "OK", "ok": True, "graph_type": p["graph_type"], "cells": len(p["cells"]),
        "edges": len(p["edges"]), "boundary_conditions": len(p["bcs"]),
        "steps": p["steps"], "dt_s": p["dt_s"], "total_duration_s": time_s,
        "substeps_per_step": p["nsub"], "substeps_total": substeps_total, "noop_substeps": noop_total,
        "stable_dt_estimate_s": None if math.isinf(p["stable_dt_estimate_s"]) else p["stable_dt_estimate_s"],
        "stability_safety_factor": SAFETY_FACTOR,
        "edge_count_evaluated": edge_evals, "thermal_api_calls": 0, "cell_update_count": cell_updates,
        "initial_total_internal_energy_J": U0_total, "total_internal_energy_J": U1_total,
        "delta_total_internal_energy_J": totals["delta_total_internal_energy_J"],
        "external_reservoir_energy_change_J": totals["external_reservoir_energy_change_J"],
        "external_flux_into_cells_J": totals["external_flux_into_cells_J"],
        "external_prescribed_temperature_into_cells_J": totals["external_prescribed_temperature_into_cells_J"],
        "external_dirichlet_reservoir_change_J": totals["external_dirichlet_reservoir_change_J"],
        "edge_exchange_residual_J": totals["edge_exchange_residual_J"],
        "max_step_energy_residual_J": totals["max_step_energy_residual_J"],
        "energy_residual_J": total_res, "compensation_J": 0.0,
        "final_temperature_K": [s["T"] for s in state],
        "final_internal_energy_J": [s["U"] for s in state],
        "final_phase": [s["phase"] for s in state],
        "final_solid_fraction": [s["solid_fraction"] for s in state],
        "steps_detail": step_records,
    }
    return out


class ThermalGraphState:
    """Python-only stateful graph journal with revisions/topology updates/rollback."""

    def __init__(self, protocol: dict[str, Any]) -> None:
        if not isinstance(protocol, dict):
            raise ValueError("protocol must be dict")
        base = copy.deepcopy(protocol)
        base.update({"steps": 1, "dt_s": float(protocol.get("dt_s", 1e-3))})
        p, err = _validate(base)
        if err:
            raise ValueError(f"{err['status']}: {err.get('reason')}")
        assert p is not None
        self.p = p
        self.state = _initial_states(p["cells"])
        self.revision = 1
        self.time_s = 0.0
        self.step_count = 0
        self.journal: dict[str, dict[str, Any]] = {}
        self.cumulative_ledger = {"delta_total_internal_energy_J": 0.0,
                                  "external_reservoir_energy_change_J": 0.0,
                                  "external_flux_into_cells_J": 0.0,
                                  "external_prescribed_temperature_into_cells_J": 0.0,
                                  "external_dirichlet_reservoir_change_J": 0.0,
                                  "energy_residual_J": 0.0}

    def state_dict(self) -> dict[str, Any]:
        return {"revision": self.revision, "time_s": self.time_s, "step_count": self.step_count,
                "cells": len(self.p["cells"]), "edges": len(self.p["edges"]),
                "boundary_conditions": len(self.p["bcs"]),
                "temperatures_K": [s["T"] for s in self.state],
                "internal_energy_J": [s["U"] for s in self.state],
                "phases": [s["phase"] for s in self.state],
                "solid_fractions": [s["solid_fraction"] for s in self.state],
                "cumulative_ledger": copy.deepcopy(self.cumulative_ledger),
                "journal_ids": sorted(self.journal.keys())}

    def set_topology(self, edges: list[dict[str, Any]], boundary_conditions: list[dict[str, Any]],
                     expected_revision: int | None = None) -> dict[str, Any]:
        if expected_revision is not None and expected_revision != self.revision:
            return _refuse("REFUSED_STALE_REVISION", "topology update stale revision")
        old_edges = copy.deepcopy(self.p["edges"]); old_bcs = copy.deepcopy(self.p["bcs"])
        proto = {"graph_type": self.p["graph_type"], "steps": 1, "dt_s": self.p["dt_s"],
                 "substep_budget": self.p["substep_budget"], "cells": [], "edges": edges,
                 "boundary_conditions": boundary_conditions}
        # rebuild cell specs from normalized p + current state (need original specs retained)
        for c, s in zip(self.p["cells"], self.state):
            cc = {"mass_kg": c["mass_kg"], "volume_m3": c["volume_m3"],
                  "initial_temperature_K": s["T"], "thermal_conductivity_W_per_m_K": c["k"],
                  "valid_temperature_range_K": [c["Tmin"], c["Tmax"]]}
            if c["kind"] == "verified_material":
                cc["material_id"] = c["material_id"]
            else:
                cc["heat_capacity_J_per_K"] = c["C_floor"]
            proto["cells"].append(cc)
        pnew, err = _validate(proto)
        if err:
            return dict(err, state_unchanged=True)
        if len(pnew["cells"]) != len(self.p["cells"]):
            return _refuse("REFUSED_INVALID_PROTOCOL", "topology update cannot change cells")
        self.p["edges"] = pnew["edges"]; self.p["bcs"] = pnew["bcs"]; self.p["dirichlet"] = pnew["dirichlet"]
        self.p["nsub"] = pnew["nsub"]; self.p["stable_dt_estimate_s"] = pnew["stable_dt_estimate_s"]
        self.revision += 1
        return {"status": "OK", "ok": True, "revision": self.revision,
                "edges": len(self.p["edges"]), "boundary_conditions": len(self.p["bcs"])}

    def step(self, request_id: str, duration_s: float, *, expected_revision: int | None = None) -> dict[str, Any]:
        if not isinstance(request_id, str) or not request_id.strip():
            return _refuse("REFUSED_INVALID_SOURCE_ID", "request_id must be nonempty string")
        if not _finite(duration_s) or float(duration_s) < DT_MIN_S or float(duration_s) > DT_MAX_S:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "duration_s invalid")
        dur = float(duration_s)
        payload = {"duration_s": dur, "expected_revision": None if expected_revision is None else int(expected_revision)}
        sig = hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
        if request_id in self.journal:
            ent = self.journal[request_id]
            if ent["sig"] != sig:
                return _refuse("REFUSED_REQUEST_ID_CONFLICT", "request_id reused with different payload")
            out = copy.deepcopy(ent["result"]); out["idempotent_replay"] = True; return out
        if expected_revision is not None and expected_revision != self.revision:
            return _refuse("REFUSED_STALE_REVISION", "expected revision mismatch")
        snapshot = copy.deepcopy(self.state)
        r = _simulate_segment(self.p, self.state, dur)
        if not r.get("ok"):
            self.state = snapshot
            out = copy.deepcopy(r); out.update({"state_unchanged": True, "state_revision_before": self.revision,
                                                "state_revision_after": self.revision}); return out
        new_state = r.pop("_new_state")
        self.state = new_state; self.time_s += dur; self.step_count += 1; self.revision += 1
        for key in self.cumulative_ledger:
            if key in r:
                self.cumulative_ledger[key] += float(r[key])
        out = copy.deepcopy(r)
        out.update({"idempotent_replay": False, "request_id": request_id,
                    "state_revision_before": self.revision - 1, "state_revision_after": self.revision,
                    "state_unchanged": False, "cumulative_ledger": copy.deepcopy(self.cumulative_ledger)})
        self.journal[request_id] = {"sig": sig, "result": copy.deepcopy(out)}
        return out


def split_cell_conservative(cell_state: dict[str, Any], children: list[dict[str, Any]]) -> dict[str, Any]:
    """Conservative homogeneous split only when child volumes sum to parent and all children share state/material."""
    try:
        Vp = float(cell_state["volume_m3"]); Tp = float(cell_state["temperature_K"])
        Up = float(cell_state["internal_energy_J"]); Mp = float(cell_state["mass_kg"])
        matp = cell_state.get("material_id")
    except Exception:
        return _refuse("REFUSED_INVALID_PROTOCOL", "parent state requires volume/mass/energy/temperature/material")
    if Vp <= 0.0 or Mp <= 0.0 or not isinstance(children, list) or not children:
        return _refuse("REFUSED_INVALID_PROTOCOL", "invalid parent/children")
    total_v = 0.0; out_children = []
    for ch in children:
        if not isinstance(ch, dict) or not _finite(ch.get("volume_m3")) or not _finite(ch.get("temperature_K")):
            return _refuse("REFUSED_INVALID_PROTOCOL", "child requires explicit volume_m3/temperature_K")
        if ch.get("material_id") != matp:
            return _refuse("REFUSED_HETEROGENEOUS_SPLIT_NOT_SUPPORTED", "child material differs from parent")
        if abs(float(ch["temperature_K"]) - Tp) > 1e-9 * max(1.0, abs(Tp)):
            return _refuse("REFUSED_HETEROGENEOUS_SPLIT_NOT_SUPPORTED", "child state differs from homogeneous parent")
        if float(ch["volume_m3"]) <= 0.0:
            return _refuse("REFUSED_NUMERIC_DOMAIN", "child volume must be >0")
        total_v += float(ch["volume_m3"])
    if abs(total_v - Vp) > 1e-12 * max(1.0, Vp):
        return _refuse("REFUSED_MIXED_SPH_OR_UNKNOWN_INTERSECTION", "child volumes do not sum to parent volume")
    for ch in children:
        frac = float(ch["volume_m3"]) / Vp
        out_children.append({"volume_m3": float(ch["volume_m3"]), "mass_kg": Mp * frac,
                             "internal_energy_J": Up * frac, "temperature_K": Tp,
                             "material_id": matp, "volume_fraction": frac})
    return {"status": "OK", "ok": True, "parent_volume_m3": Vp, "children": out_children,
            "height_or_geometry_uniform_assumed": False,
            "scope": "homogeneous known-volume split only; no mixed-resolution/SPH claim"}
