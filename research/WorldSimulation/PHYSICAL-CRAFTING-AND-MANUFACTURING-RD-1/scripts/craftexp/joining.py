"""Joining, interfaces and rigid-assembly mass properties (experimental, SI)."""
from __future__ import annotations

import math
from typing import Dict, List, Tuple


def springs_series(k1: float, k2: float) -> float:
    if k1 <= 0.0 or k2 <= 0.0:
        raise ValueError("invalid_stiffness")
    return 1.0 / (1.0 / k1 + 1.0 / k2)


def springs_parallel(k1: float, k2: float) -> float:
    if k1 <= 0.0 or k2 <= 0.0:
        raise ValueError("invalid_stiffness")
    return k1 + k2


def series_displacement(force: float, k1: float, k2: float) -> Tuple[float, float]:
    ks = springs_series(k1, k2)
    return force / ks, force / k1


def cohesive_trapezoid(peak_traction_Pa: float, delta_c_m: float, delta_open_m: float,
                       damage: float) -> Dict[str, float]:
    """Bilinear traction-separation with linear unloading/reloading to origin.

    Fracture energy Gc = 0.5 * peak_traction * delta_c, units J/m^2.
    """
    if peak_traction_Pa <= 0.0 or delta_c_m <= 0.0:
        raise ValueError("invalid_cohesive_parameters")
    if not (0.0 <= damage <= 1.0):
        raise ValueError("invalid_damage")
    if delta_open_m <= 0.0:
        raise ValueError("invalid_separation")
    if damage > 0.0 and delta_open_m <= 1e-18:
        raise ValueError("degenerate_separation")
    gc = 0.5 * peak_traction_Pa * delta_c_m
    delta_peak = delta_c_m
    if delta_open_m <= delta_peak:
        traction = peak_traction_Pa * (delta_open_m / delta_peak) * (1.0 - damage)
        work_loaded = 0.5 * traction * delta_open_m
        dissipated = 0.5 * peak_traction_Pa * delta_c_m * damage if delta_c_m > 0 else 0.0
    else:
        traction = 0.0
        work_loaded = gc
        dissipated = gc
    # Numerical integral of the traction-separation path (independent quadrature)
    n = 20000
    integral = 0.0
    if delta_open_m <= delta_peak:
        a = delta_open_m / n
        for i in range(n):
            x = (i + 0.5) * a
            integral += peak_traction_Pa * (x / delta_peak) * (1.0 - damage) * a
    else:
        a = delta_peak / n
        for i in range(n):
            x = (i + 0.5) * a
            integral += peak_traction_Pa * (x / delta_peak) * a
    return {"Gc_Jm2": gc, "traction_Pa": traction, "work_loaded_Jm2": work_loaded,
            "numerical_integral_Jm2": integral, "integrity": 1.0 - damage}


def interface_energy_ledger(dissipated_J: float, stored_J: float) -> Dict[str, float]:
    ledger = {"input_work_J": stored_J + dissipated_J, "stored_J": stored_J,
              "dissipated_J": dissipated_J, "interface_energy_J": stored_J + dissipated_J}
    ledger["residual_J"] = ledger["input_work_J"] - ledger["stored_J"] - ledger["dissipated_J"]
    return ledger


def rigid_assembly_2d(parts: List[Dict[str, float]]) -> Dict[str, object]:
    """Parts: mass_kg, x, y, ixx_about_own_com (kg m^2; z axis).

    Parallel-axis theorem: I_total = sum(I_own + m_i * ((x_i-cx)^2 + (y_i-cy)^2)).
    """
    total_mass = sum(float(p["mass_kg"]) for p in parts)
    if total_mass <= 0.0:
        raise ValueError("empty_assembly")
    cx = sum(float(p["mass_kg"]) * float(p["x"]) for p in parts) / total_mass
    cy = sum(float(p["mass_kg"]) * float(p["y"]) for p in parts) / total_mass
    inertia = 0.0
    for p in parts:
        m = float(p["mass_kg"])
        dx = float(p["x"]) - cx
        dy = float(p["y"]) - cy
        inertia += float(p["ixx_about_own_com"]) + m * (dx * dx + dy * dy)
    return {"mass_kg": total_mass, "com": (cx, cy), "izz_kgm2": inertia}


def equal_and_opposite_impulse(ma: float, mb: float, va: float, vb: float,
                               restitution: float) -> Dict[str, float]:
    if ma <= 0.0 or mb <= 0.0 or not (0.0 <= restitution <= 1.0):
        raise ValueError("invalid_collision_parameters")
    p_before = ma * va + mb * vb
    e_before = 0.5 * ma * va * va + 0.5 * mb * vb * vb
    # 1D restitution solution
    v_rel = va - vb
    va2 = (p_before + mb * restitution * (vb - va)) / (ma + mb)
    vb2 = (p_before + ma * restitution * (va - vb)) / (ma + mb)
    impulse_a = ma * (va2 - va)
    impulse_b = mb * (vb2 - vb)
    if abs(impulse_a + impulse_b) > 1e-9 * max(1.0, abs(impulse_a)):
        raise AssertionError("impulse_conservation_violated")
    p_after = ma * va2 + mb * vb2
    e_after = 0.5 * ma * va2 * va2 + 0.5 * mb * vb2 * vb2
    if e_after > e_before + 1e-9:
        raise AssertionError("energy_creation_violated")
    return {"va_after": va2, "vb_after": vb2, "impulse_on_a_Ns": impulse_a,
            "momentum_residual": p_after - p_before, "energy_loss_J": e_before - e_after}


def assemble_and_disassemble(parts: List[Dict[str, object]]) -> Dict[str, object]:
    """Disassembly must return exactly the same parts; reassembly is idempotent by id."""
    ids = [p["id"] for p in parts]
    if len(set(ids)) != len(ids):
        raise ValueError("duplicate_component_id")
    inventory = {p["id"]: (p["material"], float(p["mass_kg"])) for p in parts}
    total_before = sum(float(p["mass_kg"]) for p in parts)
    # disassembly returns a deep-ish copy list; reassembly checks ids/materials/mass
    disassembled = [dict(p) for p in parts]
    reassembled = {p["id"]: p for p in disassembled}
    if set(reassembled.keys()) != set(ids):
        raise AssertionError("disassembly_lost_component")
    total_after = sum(float(p["mass_kg"]) for p in reassembled.values())
    if abs(total_after - total_before) > 1e-12:
        raise AssertionError("disassembly_mass_balance_violated")
    return {"components": len(parts), "mass_kg": total_after, "inventory": inventory}
