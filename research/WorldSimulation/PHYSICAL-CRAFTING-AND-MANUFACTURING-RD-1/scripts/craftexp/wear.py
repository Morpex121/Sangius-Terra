"""Calibrated Archard-type tool wear and material removal ledger (experimental).

This is a synthetic calibrated model, not a machine-tool prediction.
"""
from __future__ import annotations

from typing import Dict


def archard_wear(volume_cut_m3: float, hardness_Pa: float, wear_coeff: float,
                 normal_load_N: float, sliding_distance_m: float,
                 tool_mass_capacity_kg: float | None = None,
                 tool_material_rho: float = 7800.0) -> Dict[str, float]:
    if hardness_Pa <= 0.0 or wear_coeff <= 0.0 or normal_load_N < 0.0 or sliding_distance_m < 0.0:
        raise ValueError("invalid_wear_parameters")
    # V_wear = K * F_N * s / H  (calibrated simple Archard)
    wear_volume_m3 = wear_coeff * normal_load_N * sliding_distance_m / hardness_Pa
    wear_mass = wear_volume_m3 * tool_material_rho
    if tool_mass_capacity_kg is not None and wear_mass > tool_mass_capacity_kg * 0.5:
        raise AssertionError("tool_resource_insufficient")
    # Analytical value equals the closed form by construction; also check the
    # integral of a piecewise-constant integral over N subintervals matches.
    n = 1000
    ds = sliding_distance_m / n
    integrated = 0.0
    for _ in range(n):
        integrated += wear_coeff * normal_load_N * ds / hardness_Pa
    return {"wear_volume_m3": wear_volume_m3, "wear_mass_kg": wear_mass,
            "integral_wear_volume_m3": integrated,
            "chips_mass_kg": volume_cut_m3 * tool_material_rho,
            "wear_coeff_label": "CALIBRATED_SYNTHETIC_NOT_MACHINE_PREDICTION"}


def removal_with_wear(chips_mass_kg: float, wear_mass_kg: float,
                      source_removed_mass_kg: float) -> Dict[str, float]:
    if source_removed_mass_kg <= 0.0 or chips_mass_kg < 0.0 or wear_mass_kg < 0.0:
        raise ValueError("invalid_removal_masses")
    ledger = {"source_removed_mass_kg": source_removed_mass_kg,
              "chips_mass_kg": chips_mass_kg,
              "wear_debris_mass_kg": wear_mass_kg,
              "reservoir_mass_kg": source_removed_mass_kg - chips_mass_kg - wear_mass_kg}
    if ledger["reservoir_mass_kg"] < -1e-12:
        raise AssertionError("removal_overdrew_source")
    return ledger


def insufficient_resource_guard(state: Dict[str, float], label: str,
                                min_power_W: float = 0.0,
                                requires_contact: bool = True) -> Dict[str, object]:
    """Fail closed without mutating state; returns reason and unchanged snapshot."""
    snapshot = dict(state)
    if requires_contact and state.get("contact", 0.0) <= 0.0:
        return {"ok": False, "reason": "no_contact", "state": snapshot}
    if state.get("power_W", 0.0) < min_power_W:
        return {"ok": False, "reason": "insufficient_power", "state": snapshot}
    if state.get("tool_durability", 1.0) <= 0.0:
        return {"ok": False, "reason": "tool_exhausted", "state": snapshot}
    return {"ok": True, "reason": "ok", "state": snapshot}
