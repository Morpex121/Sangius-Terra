"""Adaptive fine/coarse representation experiments (SI, mass/composition/enthalpy).

Coarse operations are allowed only when equivalence is proven; otherwise the
request fails closed with refinement required. E3 (cut persistence) and
mixed-resolution water blockers remain open and are not hidden here.
"""
from __future__ import annotations

import copy
import math
from typing import Dict, List


class UnsupportedCoarse(Exception):
    pass


def make_fine_cells(n: int, total_mass: float, species: Dict[str, float],
                    total_enthalpy: float, volume_total: float) -> List[Dict[str, float]]:
    if n <= 0 or total_mass <= 0.0 or volume_total <= 0.0:
        raise ValueError("invalid_fine_stock")
    if not species or abs(sum(species.values()) - 1.0) > 1e-9:
        raise ValueError("invalid_composition")
    cell = {"mass_kg": total_mass / n, "volume_m3": volume_total / n,
            "enthalpy_J": total_enthalpy / n,
            "species": dict(species), "internal_var": 0.0}
    return [copy.deepcopy(cell) for _ in range(n)]


def totals(cells: List[Dict[str, object]]) -> Dict[str, object]:
    mass = sum(float(c["mass_kg"]) for c in cells)
    vol = sum(float(c["volume_m3"]) for c in cells)
    ent = sum(float(c["enthalpy_J"]) for c in cells)
    species: Dict[str, float] = {}
    for c in cells:
        m = float(c["mass_kg"])
        for k, w in c["species"].items():
            species[k] = species.get(k, 0.0) + m * float(w)
    for k in species:
        species[k] /= mass if mass > 0 else 1.0
    return {"mass_kg": mass, "volume_m3": vol, "enthalpy_J": ent, "species": species}


def coarsen(cells: List[Dict[str, object]], mode: str = "merge") -> Dict[str, object]:
    """Merge fine cells into one coarse region.

    Critical invariant: record the number of merged fine cells and keep the
    internal variables in a history digest; dropping history is a mutation.
    """
    if not cells:
        raise ValueError("empty_cells")
    t = totals(cells)
    internal_before = [float(c.get("internal_var", 0.0)) for c in cells]
    coarse: Dict[str, object] = {
        "mass_kg": t["mass_kg"], "volume_m3": t["volume_m3"],
        "enthalpy_J": t["enthalpy_J"], "species": dict(t["species"]),
        "internal_var": sum(internal_before) / len(internal_before),
        "history": {"merged_cells": len(cells),
                    "internal_var_min": min(internal_before),
                    "internal_var_max": max(internal_before),
                    "fine_cells": copy.deepcopy(cells)},
        "equivalence_reference": [float(c.get("internal_var", 0.0)) for c in cells],
    }
    if mode == "drop_history":
        raise AssertionError("coarse_history_loss")
    return coarse


def refine(coarse: Dict[str, object], n: int = None) -> List[Dict[str, object]]:
    hist = coarse.get("history", {})
    fine_src = hist.get("fine_cells") if isinstance(hist, dict) else None
    if fine_src:
        return copy.deepcopy(fine_src)
    n = n or int(hist.get("merged_cells", 0)) if isinstance(hist, dict) else n
    if not n:
        raise UnsupportedCoarse("no_refinement_record")
    m = float(coarse["mass_kg"]) / n
    v = float(coarse["volume_m3"]) / n
    h = float(coarse["enthalpy_J"]) / n
    return [{"mass_kg": m, "volume_m3": v, "enthalpy_J": h,
             "species": dict(coarse["species"]),
             "internal_var": float(coarse.get("internal_var", 0.0))} for _ in range(n)]


def coarse_operation(coarse: Dict[str, object], kind: str, params: Dict[str, object],
                     equivalence_proven: bool = False) -> Dict[str, object]:
    if not equivalence_proven:
        raise UnsupportedCoarse("coarse_equivalence_not_proven_request_refinement")
    out = copy.deepcopy(coarse)
    if kind == "remove_uniform":
        frac = float(params["mass_fraction"])
        if not (0.0 <= frac < 1.0):
            raise ValueError("invalid_removal_fraction")
        removed = float(out["mass_kg"]) * frac
        out["mass_kg"] = float(out["mass_kg"]) - removed
        out["volume_m3"] = float(out["volume_m3"]) * (1.0 - frac)
        out["enthalpy_J"] = float(out["enthalpy_J"]) * (1.0 - frac)
        out["chips_kg"] = float(out.get("chips_kg", 0.0)) + removed
        hist = out.get("history", {})
        if isinstance(hist, dict):
            hist["removed_mass_kg"] = float(hist.get("removed_mass_kg", 0.0)) + removed
        return out
    raise UnsupportedCoarse("unsupported_coarse_operation:" + kind)


def adaptive_lod_controller(events: List[Dict[str, object]]) -> Dict[str, object]:
    """Hysteresis + budget + continuation with physical time tracking.

    Events: {t_s, load_fraction, action_weight}. LOD rises (coarsens) above 0.8,
    falls (refines) below 0.5; transitions are bounded by budget; when the
    budget is exhausted the level stays but physical time still advances.
    """
    level = 0
    max_level = 2
    budget = 3
    used = 0
    transitions = 0
    physical_time = 0.0
    skipped_time = 0.0
    prev_t = 0.0
    history = []
    for ev in events:
        t = float(ev["t_s"])
        if t < prev_t:
            raise ValueError("non_monotonic_physical_time")
        dt = t - prev_t
        physical_time += dt
        prev_t = t
        load = float(ev["load_fraction"])
        want = level
        if load > 0.8 and level < max_level:
            want = level + 1
        elif load < 0.5 and level > 0:
            want = level - 1
        if want != level:
            if used < budget:
                level = want
                used += 1
                transitions += 1
            # else budget exhausted: keep level, still advance physical time
        history.append({"t_s": t, "level": level, "physical_time_s": physical_time})
        if dt < 0.0:
            skipped_time += -dt
    expected_time = float(events[-1]["t_s"]) if events else 0.0
    if abs(physical_time - expected_time) > 1e-12:
        raise AssertionError("physical_time_skip")
    return {"final_level": level, "transitions": transitions,
            "budget_used": used, "budget_exhausted": used >= budget,
            "physical_time_s": physical_time, "skipped_time_s": skipped_time,
            "history": history}
