"""Reduced-order casting / mold filling ledger (experimental, SI).

No SPH, no DFSPH, no hydrodynamics claim. Only volume bookkeeping and enthalpy
balance with an explicit density model for shrinkage.
"""
from __future__ import annotations

from typing import Dict


def fill_mold(mold_volume: float, inflow_rate: float, duration: float,
              ladle_mass_kg: float, rho_liquid: float,
              rho_solid: float | None = None,
              overflow_capacity: float | None = None) -> Dict[str, object]:
    if mold_volume <= 0.0 or inflow_rate <= 0.0 or duration <= 0.0 or ladle_mass_kg <= 0.0 or rho_liquid <= 0.0:
        raise ValueError("invalid_casting_parameters")
    if rho_solid is not None and rho_solid <= 0.0:
        raise ValueError("invalid_density")
    pour_volume = inflow_rate * duration
    fill_volume = min(pour_volume, mold_volume)
    excess = pour_volume - fill_volume
    overflow = 0.0
    if overflow_capacity is not None:
        overflow = min(excess, overflow_capacity)
    # Explicit remainder: excess that does not fit in overflow stays in the ladle.
    ladle_remainder = excess - overflow
    poured_mass = fill_volume * rho_liquid
    if poured_mass > ladle_mass_kg + 1e-9:
        raise AssertionError("ladle_mass_overdrawn")
    ladle_final_mass = ladle_mass_kg - (fill_volume + ladle_remainder + overflow) * rho_liquid
    # closure: initial ladle mass = final ladle + filled mold + overflow + ladle remainder
    mass_balance = (ladle_mass_kg - ladle_final_mass
                    - poured_mass - (ladle_remainder + overflow) * rho_liquid)
    if abs(mass_balance) > 1e-9 * max(1.0, ladle_mass_kg):
        raise AssertionError("casting_mass_balance_violated")
    result: Dict[str, object] = {
        "pour_volume_m3": pour_volume,
        "fill_volume_m3": fill_volume,
        "fill_fraction": fill_volume / mold_volume,
        "overflow_volume_m3": overflow,
        "ladle_remainder_m3": ladle_remainder,
        "poured_mass_kg": poured_mass,
        "ladle_initial_mass_kg": ladle_mass_kg,
        "ladle_final_mass_kg": ladle_final_mass,
        "ledger_residual_kg": mass_balance,
    }
    if rho_solid is not None:
        # Shrinkage only when a density model is supplied explicitly.
        solid_volume = fill_volume * rho_liquid / rho_solid
        result["solid_volume_m3"] = solid_volume
        result["shrinkage_volume_m3"] = fill_volume - solid_volume
        result["mass_preserved_on_solidification"] = abs(poured_mass - solid_volume * rho_solid) <= 1e-9 * poured_mass
    return result


def solidification_enthalpy(mass_kg: float, cp_solid: float, cp_liquid: float,
                            latent: float, t_pour: float, t_melt: float,
                            solid_fraction: float) -> Dict[str, float]:
    if mass_kg <= 0.0 or cp_solid <= 0.0 or cp_liquid <= 0.0 or latent < 0.0:
        raise ValueError("invalid_enthalpy_parameters")
    if not (0.0 <= solid_fraction <= 1.0):
        raise ValueError("invalid_solid_fraction")
    # Reference state: solid at t_melt has h = 0; fully liquid at t_melt h = latent.
    # Poured liquid is superheated to t_pour; final state is at t_melt with solid_fraction.
    h_liquid = cp_liquid * (t_pour - t_melt) + latent
    h_at_state = latent * (1.0 - solid_fraction)
    removed = mass_kg * (h_liquid - h_at_state)
    ledger = {"initial_enthalpy_J": mass_kg * h_liquid,
              "final_enthalpy_J": mass_kg * h_at_state,
              "removed_heat_J": removed}
    ledger["residual_J"] = ledger["initial_enthalpy_J"] - ledger["final_enthalpy_J"] - ledger["removed_heat_J"]
    if abs(ledger["residual_J"]) > 1e-9 * max(1.0, abs(ledger["initial_enthalpy_J"])):
        raise AssertionError("enthalpy_balance_violated")
    return {"raw_melting_enthalpy_J": mass_kg * latent, "ledger": ledger,
            "solid_fraction": solid_fraction}
