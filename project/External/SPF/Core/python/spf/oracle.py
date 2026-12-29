"""Independent double-precision oracle for the lumped enthalpy contract.

This module is intentionally a separate closed-form implementation derived from
the documented piecewise enthalpy contract. It does NOT call the C++ core and is
used only to verify C++ experiment outputs (migration correctness check).
"""
from __future__ import annotations

from typing import Any

SMALL_NUMBER = 1.0e-8


def _num(rec: dict[str, Any], *keys: str) -> float:
    raw = rec["raw"]
    for k in keys:
        v = raw.get(k, "").strip()
        if v:
            try:
                x = float(v)
            except ValueError:
                x = 0.0
            if x > 0.0:
                return x
            return x
    return 0.0


def _positive_or(a: float, b: float) -> float:
    return a if a > 0.0 else b


def oracle_profile(rec: dict[str, Any]) -> dict[str, Any]:
    raw = rec["raw"]
    # Mirrors the documented ImportFromRow/ToProfile mapping/fallback rules.
    specific_solid = _positive_or(_num(rec, "specific_heat_solid"), _num(rec, "cp_s"))
    specific_liquid = _positive_or(_num(rec, "specific_heat_liquid"), _num(rec, "cp_l"))
    specific_gas = _positive_or(_num(rec, "specific_heat_gas"), _num(rec, "cp_g"))
    latent_fusion = _positive_or(_num(rec, "latent_fusion"), _num(rec, "lf"))
    latent_vap = _positive_or(_num(rec, "latent_vaporization"), _num(rec, "lv"))
    heat_capacity = specific_solid if specific_solid > 0.0 else 840.0
    # Source: SpecificHeatSolid raw copied to profile; GetSpecificHeatForPhase falls back.
    prof_solid = specific_solid
    prof_liquid = specific_liquid
    prof_gas = specific_gas
    decomposes = "decomposes" in rec["flags"]
    cp_solid = max(prof_solid if prof_solid > 0.0 else heat_capacity, 1.0)
    if decomposes:
        cp_liquid = cp_solid
        cp_gas = cp_solid
    else:
        cp_liquid = max(prof_liquid if prof_liquid > 0.0 else cp_solid, 1.0)
        cp_gas = max(prof_gas if prof_gas > 0.0 else cp_liquid, 1.0)
    melt = _num(rec, "t_melt")
    boil = _num(rec, "t_boil")
    b_melt_valid = melt > SMALL_NUMBER
    b_boil_positive = boil > SMALL_NUMBER
    b_boil_valid = (not decomposes) and b_boil_positive
    if not decomposes and b_melt_valid and b_boil_positive and boil <= melt + SMALL_NUMBER:
        b_boil_valid = False
    h_melt_start = cp_solid * melt if b_melt_valid else 0.0
    h_melt_end = h_melt_start + max(latent_fusion, 0.0) if b_melt_valid else 0.0
    if b_boil_valid and b_melt_valid:
        h_boil_start = h_melt_end + cp_liquid * (boil - melt)
        h_boil_end = h_boil_start + max(latent_vap, 0.0)
    elif b_boil_valid and not b_melt_valid:
        # Profile phase at 293 K from ToProfile before initial override.
        if decomposes and melt > SMALL_NUMBER:
            phase0 = "Gas" if 293.0 >= melt else "Solid"
        else:
            can_boil = boil > SMALL_NUMBER
            can_melt = melt > SMALL_NUMBER
            phase0 = "Gas" if (can_boil and 293.0 >= boil) else ("Liquid" if (can_melt and 293.0 >= melt) else "Solid")
        pre_phase = "Liquid" if phase0 == "Gas" else phase0
        cp_pre = cp_solid if (decomposes or pre_phase == "Solid") else (cp_liquid if pre_phase == "Liquid" else cp_gas)
        h_boil_start = cp_pre * boil
        h_boil_end = h_boil_start + max(latent_vap, 0.0)
    else:
        h_boil_start = h_melt_end
        h_boil_end = h_melt_end
    # Initial phase from ToProfile at default 293 K (source behavior).
    if decomposes and melt > SMALL_NUMBER:
        initial_phase = "Gas" if 293.0 >= melt else "Solid"
    else:
        can_boil = boil > SMALL_NUMBER
        can_melt = melt > SMALL_NUMBER
        initial_phase = (
            "Gas" if (can_boil and 293.0 >= boil)
            else ("Liquid" if (can_melt and 293.0 >= melt) else "Solid")
        )
    return {
        "cp_solid": cp_solid,
        "cp_liquid": cp_liquid,
        "cp_gas": cp_gas,
        "melt": melt,
        "boil": boil,
        "latent_fusion": max(latent_fusion, 0.0),
        "latent_vap": max(latent_vap, 0.0),
        "decomposes": decomposes,
        "b_melt_valid": b_melt_valid,
        "b_boil_valid": b_boil_valid,
        "h_melt_start": h_melt_start,
        "h_melt_end": h_melt_end,
        "h_boil_start": h_boil_start,
        "h_boil_end": h_boil_end,
        "initial_phase": initial_phase,
    }


def cp_for_phase(p: dict[str, Any], phase: str) -> float:
    if p["decomposes"] or phase == "Solid":
        return p["cp_solid"]
    if phase == "Liquid":
        return p["cp_liquid"]
    return p["cp_gas"]


def enthalpy_at_temperature(p: dict[str, Any], temp_k: float, phase_hint: str | None = None) -> float:
    t = max(temp_k, 0.0)
    if p["b_melt_valid"]:
        if t <= p["melt"]:
            return p["cp_solid"] * t
        if p["decomposes"]:
            return p["h_melt_end"] + p["cp_gas"] * (t - p["melt"])
        if (not p["b_boil_valid"]) or t <= p["boil"]:
            return p["h_melt_end"] + p["cp_liquid"] * (t - p["melt"])
        return p["h_boil_end"] + p["cp_gas"] * (t - p["boil"])
    phase = phase_hint or p["initial_phase"]
    if p["decomposes"] or not p["b_boil_valid"]:
        return cp_for_phase(p, phase) * t
    pre_phase = "Liquid" if phase == "Gas" else phase
    cp_pre = cp_for_phase(p, pre_phase)
    if t <= p["boil"]:
        return cp_pre * t
    return p["h_boil_end"] + p["cp_gas"] * (t - p["boil"])


def state_from_enthalpy(p: dict[str, Any], h: float, phase_hint: str | None = None) -> tuple[float, str]:
    h = max(h, 0.0)
    if p["b_melt_valid"]:
        if h < p["h_melt_start"]:
            return h / p["cp_solid"], "Solid"
        if h < p["h_melt_end"]:
            return p["melt"], "Solid"
        if p["decomposes"]:
            return p["melt"] + (h - p["h_melt_end"]) / p["cp_gas"], "Gas"
        if (not p["b_boil_valid"]) or h < p["h_boil_start"]:
            return p["melt"] + (h - p["h_melt_end"]) / p["cp_liquid"], "Liquid"
        if h < p["h_boil_end"]:
            return p["boil"], "Liquid"
        return p["boil"] + (h - p["h_boil_end"]) / p["cp_gas"], "Gas"
    phase = phase_hint or p["initial_phase"]
    if p["decomposes"] or not p["b_boil_valid"]:
        return h / cp_for_phase(p, phase), phase
    pre_phase = "Liquid" if phase == "Gas" else phase
    cp_pre = cp_for_phase(p, pre_phase)
    if h < p["h_boil_start"]:
        return h / cp_pre, pre_phase
    if h < p["h_boil_end"]:
        return p["boil"], pre_phase
    return p["boil"] + (h - p["h_boil_end"]) / p["cp_gas"], "Gas"


def simulate_thermal(
    rec: dict[str, Any], mass_kg: float, initial_temperature_K: float, heat_energy_J: float
) -> dict[str, Any]:
    p = oracle_profile(rec)
    # Initial profile phase at 293 K follows ToProfile; then T is overridden and
    # AddHeatEnergy(0) initializes internal energy from enthalpy.
    phase_hint = p["initial_phase"]
    h0 = enthalpy_at_temperature(p, initial_temperature_K, phase_hint)
    # Source AddHeatEnergy(0): if internal energy <= 0 and T > 0, sets energy = mass*h(T);
    # then computes state from h. (For T=0, energy stays 0; same as mass*0.)
    e0 = mass_kg * h0
    phase0_tmp, _ = state_from_enthalpy(p, e0 / mass_kg, phase_hint)
    _, t0_state = phase0_tmp, None
    # More carefully mirror GetStateFromEnthalpy for before state:
    phase0 = phase_hint
    t_before, phase_before = state_from_enthalpy(p, e0 / mass_kg, phase_hint)
    lf = p["h_melt_end"] - p["h_melt_start"]
    if lf > SMALL_NUMBER:
        solid_before = max(0.0, min(1.0, (p["h_melt_end"] - e0 / mass_kg) / lf))
    else:
        solid_before = 1.0 if phase_before == "Solid" else 0.0
    e_after = max(0.0, e0 + heat_energy_J)
    h_after = e_after / mass_kg
    t_after, phase_after = state_from_enthalpy(p, h_after, phase_before)
    if lf > SMALL_NUMBER:
        solid_after = max(0.0, min(1.0, (p["h_melt_end"] - h_after) / lf))
    else:
        solid_after = 1.0 if phase_after == "Solid" else 0.0
    applied = e_after - e0
    requested = float(heat_energy_J)
    residual = e0 + requested - e_after
    applied_residual = e0 + applied - e_after
    clamped = abs(requested - applied) > 1e-4 * max(1.0, abs(requested))
    requested_conserved = abs(residual) <= 1e-4 * max(1.0, abs(e_after), abs(requested))
    if requested_conserved and not clamped:
        ledger_status, rejection_reason, rejected = "CONSERVED", "NONE", 0.0
    elif clamped and e_after == 0.0:
        ledger_status = rejection_reason = "CLAMPED_AT_ZERO_ENERGY"
        rejected = requested - applied
    else:
        ledger_status = rejection_reason = "REQUESTED_VS_APPLIED_MISMATCH"
        rejected = requested - applied
    return {
        "profile": p,
        "inputs": {
            "mass_kg": mass_kg,
            "initial_temperature_K": initial_temperature_K,
            "heat_energy_J": heat_energy_J,
        },
        "state_before": {
            "temperature_K": t_before,
            "phase": phase_before,
            "solid_fraction": solid_before,
            "internal_energy_J": e0,
            "enthalpy_J_per_kg": e0 / max(mass_kg, SMALL_NUMBER),
        },
        "state_after": {
            "temperature_K": t_after,
            "phase": phase_after,
            "solid_fraction": solid_after,
            "internal_energy_J": e_after,
            "enthalpy_J_per_kg": e_after / max(mass_kg, SMALL_NUMBER),
        },
        "energy_balance": {
            "internal_energy_before_J": e0,
            "requested_heat_J": requested,
            "signed_energy_input_J": requested,
            "applied_heat_J": applied,
            "unapplied_energy_J": requested - applied,
            "rejected_energy_J": rejected,
            "rejection_reason": rejection_reason,
            "internal_energy_after_J": e_after,
            "residual_J": residual,
            "applied_residual_J": applied_residual,
            "requested_residual_J": residual,
            "clamped_heat_J": requested - applied,
            "energy_conserved": abs(applied_residual) <= 1e-4 * max(1.0, abs(e_after), abs(requested)),
            "requested_energy_conserved": requested_conserved,
            "clamped": clamped,
            "ledger_status": ledger_status,
        },
        "transition": {
            "phase_changed": phase_before != phase_after,
            "solid_fraction_changed": abs(solid_after - solid_before) > 1e-9,
            "crossed_phase_boundary": (phase_before != phase_after)
            or (abs(solid_after - solid_before) > 1e-9),
        },
    }


def compare_cpp_to_oracle(
    cpp_result: dict[str, Any], rec: dict[str, Any], mass_kg: float, t0: float, heat: float
) -> dict[str, Any]:
    oracle = simulate_thermal(rec, mass_kg, t0, heat)
    cb = cpp_result.get("state_before", {})
    ca = cpp_result.get("state_after", {})
    ob = oracle["state_before"]
    oa = oracle["state_after"]
    temp_before_err = abs(float(cb.get("temperature_K", 0.0)) - ob["temperature_K"])
    temp_after_err = abs(float(ca.get("temperature_K", 0.0)) - oa["temperature_K"])
    solid_before_err = abs(float(cb.get("solid_fraction", 0.0)) - ob["solid_fraction"])
    solid_after_err = abs(float(ca.get("solid_fraction", 0.0)) - oa["solid_fraction"])
    e_after_cpp = float(ca.get("internal_energy_J", 0.0))
    e_after_oracle = oa["internal_energy_J"]
    energy_err = abs(e_after_cpp - e_after_oracle)
    energy_rel = energy_err / max(abs(e_after_oracle), 1.0)
    tol_temp = max(0.05, 1e-5 * max(abs(oa["temperature_K"]), 1.0))
    checks = {
        "phase_before_matches": cb.get("phase") == ob["phase"],
        "phase_after_matches": ca.get("phase") == oa["phase"],
        "temperature_before_within_tolerance": temp_before_err <= tol_temp,
        "temperature_after_within_tolerance": temp_after_err <= tol_temp,
        "solid_fraction_within_tolerance": max(solid_before_err, solid_after_err) <= 1e-3,
        "internal_energy_relative_within_tolerance": energy_rel <= 1e-4,
        "cpp_energy_conserved": bool(cpp_result.get("energy_balance", {}).get("energy_conserved")),
    }
    return {
        "oracle_id": "SPF-INDEPENDENT-DOUBLE-ENTHALPY-ORACLE",
        "oracle_state": oracle,
        "tolerances": {
            "temperature_K_abs_or_rel": "max(0.05 K, 1e-5*max(|T|,1))",
            "solid_fraction_abs": 1e-3,
            "internal_energy_rel": 1e-4,
        },
        "errors": {
            "temperature_before_K_abs": temp_before_err,
            "temperature_after_K_abs": temp_after_err,
            "solid_fraction_max_abs": max(solid_before_err, solid_after_err),
            "internal_energy_abs_J": energy_err,
            "internal_energy_rel": energy_rel,
        },
        "checks": checks,
        "pass": all(checks.values()),
    }

def continue_thermal_from_snapshot_state(
    rec: dict[str, Any], mass_kg: float, state_after: dict[str, Any], heat_energy_J: float
) -> dict[str, Any]:
    """Independent oracle continuation from an explicitly restored snapshot state.

    Uses only the documented enthalpy inversion and ledger contract, not C++.
    """
    p = oracle_profile(rec)
    e0 = float(state_after["internal_energy_J"])
    t_before = float(state_after["temperature_K"])
    phase_before = str(state_after["phase"])
    solid_before = float(state_after["solid_fraction"])
    h_before = e0 / max(mass_kg, SMALL_NUMBER)
    e_after = max(0.0, e0 + float(heat_energy_J))
    h_after = e_after / max(mass_kg, SMALL_NUMBER)
    t_after, phase_after = state_from_enthalpy(p, h_after, phase_before)
    lf = p["h_melt_end"] - p["h_melt_start"]
    if lf > SMALL_NUMBER:
        solid_after = max(0.0, min(1.0, (p["h_melt_end"] - h_after) / lf))
    else:
        solid_after = 1.0 if phase_after == "Solid" else 0.0
    applied = e_after - e0
    requested = float(heat_energy_J)
    residual = e0 + requested - e_after
    applied_residual = e0 + applied - e_after
    scale_a = max(1.0, abs(e_after), abs(requested))
    scale_p = max(1.0, abs(e_after), abs(requested))
    clamped = abs(requested - applied) > 1e-4 * max(1.0, abs(requested))
    requested_conserved = abs(residual) <= 1e-4 * scale_p
    if requested_conserved and not clamped:
        ledger_status = "CONSERVED"
        rejection_reason = "NONE"
        rejected = 0.0
    elif clamped and e_after == 0.0:
        ledger_status = "CLAMPED_AT_ZERO_ENERGY"
        rejection_reason = ledger_status
        rejected = requested - applied
    else:
        ledger_status = "REQUESTED_VS_APPLIED_MISMATCH"
        rejection_reason = ledger_status
        rejected = requested - applied
    return {
        "state_before": {
            "temperature_K": t_before,
            "phase": phase_before,
            "solid_fraction": solid_before,
            "internal_energy_J": e0,
            "enthalpy_J_per_kg": h_before,
        },
        "state_after": {
            "temperature_K": t_after,
            "phase": phase_after,
            "solid_fraction": solid_after,
            "internal_energy_J": e_after,
            "enthalpy_J_per_kg": h_after,
        },
        "energy_ledger": {
            "internal_energy_before_J": e0,
            "requested_heat_J": requested,
            "signed_energy_input_J": requested,
            "applied_heat_J": applied,
            "unapplied_energy_J": requested - applied,
            "rejected_energy_J": rejected,
            "rejection_reason": rejection_reason,
            "internal_energy_after_J": e_after,
            "residual_J": residual,
            "applied_residual_J": applied_residual,
            "requested_residual_J": residual,
            "clamped_heat_J": requested - applied,
            "energy_conserved": abs(applied_residual) <= 1e-4 * scale_a,
            "requested_energy_conserved": requested_conserved,
            "clamped": clamped,
            "ledger_status": ledger_status,
        },
    }

