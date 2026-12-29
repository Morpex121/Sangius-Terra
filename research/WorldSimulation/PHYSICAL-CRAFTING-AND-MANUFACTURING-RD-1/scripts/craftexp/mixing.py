"""Composition/mixing ledger with species mass and mole fractions (SI)."""
from __future__ import annotations

from typing import Dict, List


def mix_streams(streams: List[Dict[str, object]], partial_fraction: float = 1.0) -> Dict[str, object]:
    """Mix streams {mass_kg, species: {name: mass_fraction}, cp, enthalpy_J}.

    partial_fraction in (0,1] blends only that share of each minor stream into a
    homogeneous product; the unblended share stays segregated and is reported
    separately (mass is never lost). Species balance is checked independently.
    """
    if not streams:
        raise ValueError("empty_streams")
    if not (0.0 < partial_fraction <= 1.0):
        raise ValueError("invalid_partial_fraction")
    total_mass = 0.0
    seg_mass = 0.0
    element_mass: Dict[str, float] = {}
    element_mass_seg: Dict[str, float] = {}
    enthalpy = 0.0
    enthalpy_seg = 0.0
    for idx, s in enumerate(streams):
        m = float(s["mass_kg"])
        if m <= 0.0:
            raise ValueError("non_positive_stream_mass")
        sp = s["species"]
        if not sp:
            raise ValueError("empty_composition")
        frac_sum = sum(float(v) for v in sp.values())
        if abs(frac_sum - 1.0) > 1e-9:
            raise ValueError("composition_not_normalized")
        share = 1.0 if idx == 0 else partial_fraction
        blended_m = m * share
        seg_m = m * (1.0 - share)
        h = float(s.get("enthalpy_J", 0.0))
        for name, w in sp.items():
            element_mass[name] = element_mass.get(name, 0.0) + blended_m * float(w)
            element_mass_seg[name] = element_mass_seg.get(name, 0.0) + seg_m * float(w)
        enthalpy += h * share
        enthalpy_seg += h * (1.0 - share)
        total_mass += blended_m
        seg_mass += seg_m
    # The homogeneous product mass fractions come from blended element masses.
    homogeneous_species: Dict[str, float] = {}
    for name, m in element_mass.items():
        homogeneous_species[name] = m / total_mass
    # Global inventory includes both blended and segregated shares.
    inventory = {}
    for name in element_mass:
        inventory[name] = element_mass[name] + element_mass_seg.get(name, 0.0)
    input_inventory: Dict[str, float] = {}
    for s in streams:
        m = float(s["mass_kg"])
        for name, w in s["species"].items():
            input_inventory[name] = input_inventory.get(name, 0.0) + m * float(w)
    max_inventory_error = max(abs(inventory.get(k, 0.0) - input_inventory.get(k, 0.0)) for k in input_inventory)
    if max_inventory_error > 1e-9:
        raise AssertionError("species_mass_balance_violated")
    source_mass = sum(float(s["mass_kg"]) for s in streams)
    if abs(total_mass + seg_mass - source_mass) > 1e-9:
        raise AssertionError("mixture_mass_balance_violated")
    return {
        "homogeneous_mass_kg": total_mass,
        "segregated_mass_kg": seg_mass,
        "homogeneous_species_mass_fraction": homogeneous_species,
        "input_element_mass_kg": input_inventory,
        "element_balance_max_error_kg": max_inventory_error,
        "enthalpy_homogeneous_J": enthalpy,
        "enthalpy_segregated_J": enthalpy_seg,
        "enthalpy_total_J": enthalpy + enthalpy_seg,
        "provenance": [s.get("id", f"stream{ i }") for i, s in enumerate(streams)],
    }


def mass_to_mole_fractions(mass_fractions: Dict[str, float], molar_masses: Dict[str, float]) -> Dict[str, float]:
    if not mass_fractions:
        raise ValueError("empty_composition")
    moles = {}
    total = 0.0
    for name, w in mass_fractions.items():
        if name not in molar_masses or molar_masses[name] <= 0.0:
            raise ValueError("missing_molar_mass")
        n = float(w) / molar_masses[name]
        moles[name] = n
        total += n
    if total <= 0.0:
        raise ValueError("zero_moles")
    return {k: v / total for k, v in moles.items()}


def linear_mixture_strength(estimate_fraction_a: float, strength_a: float,
                            strength_b: float) -> Dict[str, object]:
    """Explicitly an ESTIMATE rule; not a metallurgical strength model."""
    if not (0.0 <= estimate_fraction_a <= 1.0):
        raise ValueError("invalid_fraction")
    return {"value": strength_a * estimate_fraction_a + strength_b * (1.0 - estimate_fraction_a),
            "label": "ESTIMATE", "physics_claim": "none_linear_rule_of_mixtures_only"}
