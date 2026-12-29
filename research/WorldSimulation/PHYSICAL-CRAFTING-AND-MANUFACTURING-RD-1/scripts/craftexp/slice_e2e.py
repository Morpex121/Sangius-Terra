"""End-to-end offline slice: stock -> heat -> shape -> remove -> cool -> join ->
property check -> disassemble -> save. Offline CPU only; not running TerraLab."""
from __future__ import annotations

import copy
from typing import Dict, List

from . import composite, geometry, plasticity, thermal, joining, transaction
from .graph import UnsupportedOperation, execute_operation


def run_slice(seed: int = 1337) -> Dict[str, object]:
    # 1. Synthetic stock: 0.1 m cube, iron-like synthetic properties.
    stock = geometry.make_box(0.1, 0.1, 0.1)
    density = 7800.0
    rho = density
    props0 = geometry.mass_properties(stock, rho)
    ledger = {"initial_mass_kg": props0["mass"], "steps": []}

    def record(name: str, mass: float, note: str = "") -> None:
        ledger["steps"].append({"step": name, "mass_kg": mass, "note": note})

    record("stock", props0["mass"])

    # 2. Heat with enthalpy contract (synthetic material, ESTIMATE properties).
    mat = thermal.ThermalMaterial(cp_solid=450.0, cp_liquid=600.0, t_melt=1811.0,
                                  latent_fusion=247000.0, t_ref=293.15)
    h0 = mat.enthalpy(293.15)
    h1 = h0 + 600000.0  # J/kg added
    T1, fs1 = mat.state_from_enthalpy(h1)

    # 3. Shape via J2 return mapping (small-strain synthetic candidate).
    eps = [[0.0, 0.02, 0.0], [0.02, 0.0, 0.0], [0.0, 0.0, 0.0]]
    st = plasticity.state_zero()
    E, nu, sy0, H = 210e9, 0.3, 250e6, 1.0e9
    j2 = plasticity.return_mapping(eps, st, E, nu, sy0, H)
    # independent oracle for pure shear
    oracle = plasticity.pure_shear_oracle(0.04, E, nu, sy0, H)
    tau_num = j2["stress"][0][1]
    if abs(tau_num - oracle["tau"]) > 1e-6 * max(1.0, oracle["tau"]):
        raise AssertionError("slice_j2_oracle_mismatch")

    # 4. Remove material with chips ledger.
    rem = geometry.remove_material(stock, rho, ((1.0, 0.0, 0.0), 0.025))
    if abs(rem["ledger"]["closure_residual_kg"]) > 1e-12:
        raise AssertionError("slice_removal_mass_closure_failed")
    record("remove", rem["retained_props"]["mass"] + rem["chips_props"]["mass"],
           "retained+chips")

    # 5. Cool: lumps of material lose enthalpy; ledger check.
    cool = thermal.heat_phase_cycle(mat, rem["retained_props"]["mass"], 50000.0, 30000.0, 20)
    if abs(cool["ledger"]["residual_J"]) > 1e-9:
        raise AssertionError("slice_thermal_ledger_failed")

    # 6. Join two components (tool-like assembly) with interface work.
    handle = composite.box_component("handle", 0.30, 0.03, 0.03, (-0.10, 0.0, 0.0),
                                     700.0, 12e9, 30e6, 0.0)
    head = composite.box_component("head", 0.08, 0.10, 0.04, (0.09, 0.0, 0.0),
                                   7800.0, 210e9, 250e6, 1e9, alpha_plastic=j2["alpha"])
    asm = composite.assembly_properties([handle, head])
    num = composite.numerical_assembly_oracle([handle, head], n=30)
    mass_err = abs(asm["mass_kg"] - num["mass_kg"]) / asm["mass_kg"]
    if mass_err > 0.01:
        raise AssertionError("slice_assembly_mass_oracle_mismatch")
    coh = joining.cohesive_trapezoid(30e6, 2e-5, 0.5e-5, 0.0)
    if abs(coh["Gc_Jm2"] - 0.5 * 30e6 * 2e-5) > 1e-3:
        raise AssertionError("slice_cohesive_oracle_failed")
    func = composite.functional_properties([handle, head], "handle", coh["Gc_Jm2"], 0.003)

    # 7. Persist through transaction store and save/load.
    tm = transaction.TransactionManager()
    tm.store.put("exemplar", {"mass_kg": asm["mass_kg"],
                             "composition": {"Fe": 0.8, "C": 0.2},
                             "enthalpy_J": cool["ledger"]["net_enthalpy_J"],
                             "resources": {"energy": 100.0}})
    prop = tm.propose("slice-tx-1", "exemplar", 0, [
        {"kind": "consume", "resource": "energy", "amount": 25.0},
        {"kind": "split", "new_id": "fragment-a", "mass_kg": asm["mass_kg"] * 0.5,
         "enthalpy_J": cool["ledger"]["net_enthalpy_J"] * 0.5},
        {"kind": "transform", "d_alpha": j2["alpha"]},
    ])
    res = tm.commit(prop)
    saved = tm.store.save()
    restored = transaction.EntityStore.load(saved)
    if transaction.canonical_hash(restored.snapshot()) != transaction.canonical_hash(tm.store.snapshot()):
        raise AssertionError("slice_save_load_hash_mismatch")

    # 8. Unsupported op fails closed (SPH stepping disabled).
    try:
        execute_operation({"mass_kg": 1.0}, "spherical_sph_cast", {})
        raise AssertionError("unsupported_op_did_not_fail")
    except UnsupportedOperation:
        pass

    # 9. Repeatability: run inner deterministic pipeline hash twice.
    def det_hash():
        m = geometry.mass_properties(stock, rho)
        r = geometry.remove_material(stock, rho, ((1.0, 0.0, 0.0), 0.025))
        return transaction.canonical_hash({
            "m": m["mass"], "com": m["com"], "ret": r["retained_props"]["com"],
            "j2": j2["stress"], "func": func})

    h_a = det_hash()
    h_b = det_hash()
    if h_a != h_b:
        raise AssertionError("slice_not_repeatable")

    ledger["final_mass_kg"] = rem["retained_props"]["mass"] + rem["chips_props"]["mass"]
    if abs(ledger["final_mass_kg"] - ledger["initial_mass_kg"]) > 1e-12:
        raise AssertionError("slice_final_mass_closure_failed")
    return {"seed": seed, "T_after_heat": T1, "solid_fraction_after_heat": fs1,
            "j2_alpha": j2["alpha"], "assembly": {"mass_kg": asm["mass_kg"],
            "com": asm["com"], "numerical_mass_kg": num["mass_kg"],
            "mass_rel_error": mass_err},
            "functional": func, "transaction": res,
            "final_hash": h_a, "ledger": ledger}
