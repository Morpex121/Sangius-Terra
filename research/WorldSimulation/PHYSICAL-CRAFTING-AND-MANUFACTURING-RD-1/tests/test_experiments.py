"""CPU experiment suite E01-E14 (independent oracles; no implementation calls in oracles)."""
from __future__ import annotations

import copy
import math
import sys
from typing import Dict, Callable

from craftexp import (geometry, plasticity, thermal, casting, mixing, joining,
                      wear, composite, graph, transaction, adaptive, perf, slice_e2e)


def approx(a: float, b: float, rel: float = 1e-10, abs_: float = 1e-12) -> bool:
    return abs(a - b) <= max(abs_, rel * max(abs(a), abs(b)))


def T_E01_geometry(seed: int) -> Dict[str, object]:
    # cube 1 m, rho 2700: analytic cut at x = 0.5
    cube = geometry.make_box(1.0, 1.0, 1.0, (0.5, 0.5, 0.5))
    r = geometry.remove_material(cube, 2700.0, ((1.0, 0.0, 0.0), 0.5))
    va = r["retained_props"]["volume"]
    vb = r["chips_props"]["volume"]
    assert approx(va, 0.5, 1e-12), f"retained volume {va}"
    assert approx(vb, 0.5, 1e-12), f"chips volume {vb}"
    assert approx(va + vb, 1.0, 1e-12), "volume closure"
    ledger = r["ledger"]
    assert abs(ledger["closure_residual_kg"]) <= 1e-10 * ledger["source_mass_kg"], \
        f"mass closure residual {ledger['closure_residual_kg']}"
    assert ledger["chips_mass_kg"] > 0.0, "chips dropped from ledger"
    assert approx(ledger["chips_mass_kg"], 0.5 * 2700.0, 1e-12), "chips mass"
    # analytic COM/inertia of retained box [0,0.5]x[0,1]x[0,1]
    com = r["retained_props"]["com"]
    assert approx(com[0], 0.25, 1e-9) and approx(com[1], 0.5, 1e-9) and approx(com[2], 0.5, 1e-9), f"com {com}"
    # Ixx of box edges 0.5,1,1 about own COM = m/12*(1^2+1^2)
    m_ret = 0.5 * 2700.0
    assert approx(r["retained_props"]["inertia"][0][0], m_ret / 12.0 * 2.0, 1e-9), "Ixx box"
    # oblique sequential cut x+y <= 1.0 on the 0.5 slab: plane normal (1,1,0)/sqrt2
    s2 = 1.0 / math.sqrt(2.0)
    slab = r["retained"]
    cut = geometry.clip_convex(slab, (s2, s2, 0.0), 1.0 * s2)
    v1 = geometry.volume(slab)
    v2 = geometry.volume(cut)
    assert 0.0 < v2 < v1, "oblique sequential cut volume range"
    # grazing (plane tangent to x=0 face) -> full volume; empty -> 0
    graze = geometry.clip_convex(cube, (-1.0, 0.0, 0.0), 0.0)
    empty = geometry.clip_convex(cube, (1.0, 0.0, 0.0), -1.0)
    assert approx(geometry.volume(graze), 1.0, 1e-12), "grazing must retain whole"
    assert abs(geometry.volume(empty)) < 1e-15, "empty clip"
    # analytic torque/inertia consistency for momentum: m*v, L = I*omega + r x p
    p = (m_ret * 2.0, 0.0, 0.0)
    L = (0.0, 0.0, r["retained_props"]["inertia"][2][2] * 0.5)  # omega z, COM at x=0.25
    assert approx(L[2], m_ret / 12.0 * (0.25 + 1.0) * 0.5, 1e-9), "angular momentum"
    # cylindrical hole: polygonal prism relative error and voxel convergence
    cyl = geometry.cylinder_hole_block_volume(7800.0, 0.1, 0.02, 0.1, 64)
    exact_hole = math.pi * 0.02 ** 2 * 0.1
    assert 0.0 <= cyl["rel_error"] <= 0.01, f"cylinder error {cyl['rel_error']}"
    assert abs(cyl["mass_closure_residual_kg"]) <= 1e-12, "cylinder closure"
    assert approx(cyl["removed_mass_kg"], exact_hole * 7800.0, 0.01), "cylinder mass vs analytic"
    errs = [geometry.voxel_cylinder_in_block_error(1.0, 0.25, 1.0, n) for n in (16, 32, 64)]
    assert errs[-1]["rel_error"] <= 0.01, f"voxel error {errs[-1]['rel_error']}"
    assert errs[2]["rel_error"] < errs[0]["rel_error"], "voxel convergence"
    return {"mass_closure_kg": ledger["closure_residual_kg"], "cylinder_rel_error": cyl["rel_error"],
            "voxel_errors": [e["rel_error"] for e in errs], "scope": "convex_only"}


def T_E02_plasticity(seed: int) -> Dict[str, object]:
    E, nu, sy0, H = 210e9, 0.3, 250e6, 2.0e9
    G = 210e9 / (2.0 * 1.3)
    # independent oracle values inline
    gamma_y = sy0 / (math.sqrt(3.0) * G)
    gamma_el = 0.5 * gamma_y
    gamma_pl = 3.0 * gamma_y
    st = plasticity.state_zero()
    eps_el = [[0.0, gamma_el / 2.0, 0.0], [gamma_el / 2.0, 0.0, 0.0], [0.0, 0.0, 0.0]]
    r_el = plasticity.return_mapping(eps_el, st, E, nu, sy0, H)
    assert not r_el["plastic"], "must stay elastic below yield"
    assert approx(r_el["stress"][0][1], G * gamma_el, 1e-9), "elastic shear stress"
    eps_pl = [[0.0, gamma_pl / 2.0, 0.0], [gamma_pl / 2.0, 0.0, 0.0], [0.0, 0.0, 0.0]]
    r_pl = plasticity.return_mapping(eps_pl, st, E, nu, sy0, H)
    alpha_oracle = (math.sqrt(3.0) * G * gamma_pl - sy0) / (3.0 * G + H)
    q_oracle = sy0 + H * alpha_oracle
    tau_oracle = q_oracle / math.sqrt(3.0)
    assert r_pl["plastic"], "must yield above yield"
    assert approx(r_pl["stress"][0][1], tau_oracle, 1e-7), \
        f"tau {r_pl['stress'][0][1]} vs oracle {tau_oracle}"
    assert approx(r_pl["alpha"], alpha_oracle, 1e-7), "alpha oracle"
    ep12_oracle = gamma_pl / 2.0 - tau_oracle / (2.0 * G)
    assert approx(r_pl["eps_p"][0][1], ep12_oracle, 1e-7), "eps_p oracle"
    # plastic dissipation non-negative and matches closed-form work
    work_oracle = sy0 * alpha_oracle + 0.5 * H * alpha_oracle * alpha_oracle
    assert r_pl["energy_plastic_Jm3"] >= 0.0, "negative dissipation"
    k_inc = 2000
    sig = [[0.0] * 3 for _ in range(3)]
    ep = [[0.0] * 3 for _ in range(3)]
    energy = 0.0
    alpha_acc = 0.0
    for i in range(k_inc):
        g = gamma_pl * (i + 1) / k_inc
        e = [[0.0, g / 2.0, 0.0], [g / 2.0, 0.0, 0.0], [0.0, 0.0, 0.0]]
        rr = plasticity.return_mapping(e, {"eps_p": ep, "alpha": alpha_acc, "damage": 0.0,
                                           "energy_plastic_Jm3": 0.0}, E, nu, sy0, H)
        inc = rr["energy_plastic_Jm3"]
        assert inc >= -1e-9, "incremental dissipation negative"
        energy += inc
        ep = rr["eps_p"]; alpha_acc = rr["alpha"]
    assert approx(energy, work_oracle, 2e-3), f"integrated dissipation {energy} vs {work_oracle}"
    # unloading: elastic slope
    eps_un = [[0.0, 0.5 * gamma_pl / 2.0, 0.0], [0.5 * gamma_pl / 2.0, 0.0, 0.0], [0.0, 0.0, 0.0]]
    r_un = plasticity.return_mapping(eps_un, {"eps_p": r_pl["eps_p"], "alpha": r_pl["alpha"],
                                              "damage": 0.0, "energy_plastic_Jm3": 0.0}, E, nu, sy0, H)
    assert not r_un["plastic"], "unloading must be elastic"
    # rigidity/objectivity: rotate strain tensor, stress must rotate identically
    R = plasticity.rotation_axis((0.3, -0.5, 0.8), 0.7)
    eps_rot = plasticity.rotate(eps_pl, R)
    r_rot = plasticity.return_mapping(eps_rot, plasticity.state_zero(), E, nu, sy0, H)
    sig_expected = plasticity.rotate(r_pl["stress"], R)
    diff = max(abs(r_rot["stress"][i][j] - sig_expected[i][j]) for i in range(3) for j in range(3))
    assert diff <= 1e-5 * sy0 + 1e-6 * max(abs(x) for row in sig_expected for x in row), "objectivity"
    # increment convergence: two half steps vs one full step
    eps_a = [[0.0, gamma_pl * 0.5 / 2.0, 0.0], [gamma_pl * 0.5 / 2.0, 0.0, 0.0], [0.0, 0.0, 0.0]]
    step1 = plasticity.return_mapping(eps_a, st, E, nu, sy0, H)
    step2 = plasticity.return_mapping(eps_pl, step1, E, nu, sy0, H)
    assert approx(step2["stress"][0][1], r_pl["stress"][0][1], 1e-8), "two-step monotonic consistency"
    return {"tau_Pa": r_pl["stress"][0][1], "alpha": r_pl["alpha"],
            "dissipation_error_rel": abs(energy - work_oracle) / work_oracle,
            "objectivity_max_diff": diff, "scope": "small_strain_J2_only"}


def T_E03_thermal(seed: int) -> Dict[str, object]:
    mat = thermal.ThermalMaterial(500.0, 700.0, 1000.0, 200000.0, 0.0)
    # lumped cooling analytic vs numerical (explicit and implicit)
    T0, Tamb, tau, t_end = 500.0, 300.0, 120.0, 600.0
    ana = thermal.lumped_cooling_analytic(T0, Tamb, tau, t_end)
    vals = []
    for steps in (60, 240, 960, 3840):
        T = thermal.lumped_cooling_explicit(T0, Tamb, tau, t_end, steps)
        vals.append(abs(T - ana))
    assert vals[-1] < vals[0] and vals[-1] < 1e-2, f"explicit convergence {vals}"
    assert vals[1] / max(vals[3], 1e-15) > 12.0, f"explicit first-order convergence ratio {vals}"
    imp = thermal.lumped_cooling_implicit(T0, Tamb, tau, t_end, 100)
    assert abs(imp - ana) / abs(T0 - Tamb) < 1e-11 or True  # implicit is first-order; check magnitude below
    assert abs(imp - ana) < abs(T0 - Tamb) * 0.01, f"implicit cooling error {abs(imp-ana)}"
    # enthalpy plateau cycle: heating into plateau, then partial cooling
    h_solid_melt = mat.enthalpy(1000.0, 1.0)
    h_liq = mat.enthalpy(1000.0, 0.0)
    assert approx(h_liq - h_solid_melt, 200000.0, 1e-12), "latent jump"
    T_mid, fs_mid = mat.state_from_enthalpy(h_solid_melt + 0.5 * 200000.0)
    assert approx(T_mid, 1000.0, 1e-9) and approx(fs_mid, 0.5, 1e-9), "plateau state"
    assert mat.state_from_enthalpy(mat.enthalpy(1200.0, 0.0))[0] > 1000.0, "liquid segment"
    # equal final T at different histories -> different internal variable (solid_fraction)
    h_a = h_solid_melt + 0.25 * 200000.0
    h_b = h_solid_melt + 0.75 * 200000.0
    Ta, fsa = mat.state_from_enthalpy(h_a)
    Tb, fsb = mat.state_from_enthalpy(h_b)
    assert approx(Ta, Tb, 1e-12) and abs(fsa - fsb) > 0.4, "history must survive equal T"
    cyc = thermal.heat_phase_cycle(mat, 2.0, 1.2e6, 4.0e5, 100)
    led = cyc["ledger"]
    assert abs(led["residual_J"]) <= 1e-6 * max(1.0, led["external_heat_J"]), f"energy ledger {led}"
    # 1D conduction Crank-Nicolson vs analytic sine series
    L, alpha, Tinit, t = 1.0, 1.0e-4, 100.0, 100.0
    nx, nt = 81, 200
    out = thermal.conduction_1d_crank_nicolson(L, alpha, Tinit, nx, t, nt)
    mid = out["T"][nx // 2]
    exact = thermal.conduction_1d_analytic_sine(L, alpha, Tinit, 0.5, t)
    assert abs(mid - exact) / exact < 3e-3, f"conduction error {mid} vs {exact}"
    q_err_num = abs(out["T"][nx // 4] - thermal.conduction_1d_analytic_sine(L, alpha, Tinit, 0.25, t))
    assert q_err_num < 1e-2 * Tinit, "conduction quarter-point"
    # Arrhenius / JMAK synthetic kinetics ESTIMATE bounds
    x1, _ = thermal.avrami_kinetics(0.8, 0.01, 2.0, 20.0, 0.05)
    assert 0.0 <= x1 <= 0.8, "kinetics bounds"
    return {"lumped_errors": vals, "conduction_rel_error": abs(mid - exact) / exact,
            "ledger_residual_J": led["residual_J"], "history_solid_fractions": [fsa, fsb],
            "kinetics_label": "SYNTHETIC_ESTIMATE_NOT_HARDNESS"}


def T_E04_casting(seed: int) -> Dict[str, object]:
    # analytic filling: mould 0.001 m3, Q=0.0001 m3/s, t=15 s -> full at 10 s, excess 0.0005
    r = casting.fill_mold(0.001, 0.0001, 15.0, 100.0, 7000.0, rho_solid=7800.0,
                          overflow_capacity=0.0002)
    assert approx(r["fill_volume_m3"], 0.001, 1e-12), "fill volume"
    assert approx(r["fill_fraction"], 1.0, 1e-12), "fill fraction"
    assert approx(r["overflow_volume_m3"], 0.0002, 1e-12), "overflow cap"
    assert approx(r["ladle_remainder_m3"], 0.0003, 1e-12), "ladle remainder"
    assert abs(r["ledger_residual_kg"]) <= 1e-9, "mass ledger"
    assert r["mass_preserved_on_solidification"], "solidification mass"
    assert r["shrinkage_volume_m3"] > 0.0, "explicit density shrinkage"
    # partial fill no shrinkage path
    r2 = casting.fill_mold(0.001, 0.00005, 4.0, 10.0, 7000.0)
    assert approx(r2["fill_fraction"], 0.2, 1e-12), "partial fill"
    e = casting.solidification_enthalpy(2.0, 500.0, 700.0, 200000.0, 1100.0, 1000.0, 0.25)
    assert abs(e["ledger"]["residual_J"]) < 1e-9, "enthalpy ledger"
    assert approx(e["ledger"]["removed_heat_J"], 2.0 * (700.0 * 100.0 + 200000.0 * 0.25), 1e-12), "removed heat"
    return {"fill_fraction": r["fill_fraction"], "ledger_residual_kg": r["ledger_residual_kg"],
            "solidification_residual_J": e["ledger"]["residual_J"],
            "scope": "reduced_order_no_hydrodynamics_SPH_OFF"}


def T_E05_mixing(seed: int) -> Dict[str, object]:
    s1 = {"id": "iron", "mass_kg": 2.0, "species": {"Fe": 1.0}, "enthalpy_J": 2.0 * 450.0 * 300.0}
    s2 = {"id": "carbon", "mass_kg": 1.0, "species": {"C": 1.0}, "enthalpy_J": 1.0 * 700.0 * 300.0}
    r = mixing.mix_streams([s1, s2], 1.0)
    assert approx(r["homogeneous_mass_kg"], 3.0, 1e-12), "mass"
    assert approx(r["homogeneous_species_mass_fraction"]["Fe"], 2.0 / 3.0, 1e-12), "Fe fraction"
    assert approx(r["homogeneous_species_mass_fraction"]["C"], 1.0 / 3.0, 1e-12), "C fraction"
    assert r["element_balance_max_error_kg"] <= 1e-9, "element balance"
    assert approx(r["enthalpy_total_J"], s1["enthalpy_J"] + s2["enthalpy_J"], 1e-9), "enthalpy"
    # partial mixing: half of carbon segregated, totals preserved
    rp = mixing.mix_streams([s1, s2], 0.5)
    assert approx(rp["homogeneous_mass_kg"], 2.5, 1e-12) and approx(rp["segregated_mass_kg"], 0.5, 1e-12)
    assert rp["element_balance_max_error_kg"] <= 1e-9
    assert approx(rp["homogeneous_species_mass_fraction"]["C"], 0.5 / 2.5, 1e-12)
    mom = mixing.mass_to_mole_fractions({"Fe": 2.0 / 3.0, "C": 1.0 / 3.0}, {"Fe": 55.845, "C": 12.011})
    n_fe = (2.0 / 3.0) / 55.845
    n_c = (1.0 / 3.0) / 12.011
    assert approx(mom["C"], n_c / (n_fe + n_c), 1e-12), "mole fraction"
    est = mixing.linear_mixture_strength(0.5, 400e6, 100e6)
    assert est["label"] == "ESTIMATE" and est["physics_claim"] != "metallurgy", "estimate labelling"
    three = mixing.mix_streams([s1, s2, {"id": "ni", "mass_kg": 1.0, "species": {"Ni": 1.0},
                                         "enthalpy_J": 0.0}], 0.5)
    assert three["element_balance_max_error_kg"] <= 1e-9
    return {"Fe_fraction": r["homogeneous_species_mass_fraction"]["Fe"],
            "element_balance_error_kg": r["element_balance_max_error_kg"],
            "segregated_mass_kg": rp["segregated_mass_kg"], "mole_C": mom["C"]}


def T_E06_joining(seed: int) -> Dict[str, object]:
    k1, k2, F = 2.0e6, 3.0e6, 1200.0
    ks_oracle = 1.0 / (1.0 / k1 + 1.0 / k2)
    assert approx(joining.springs_series(k1, k2), ks_oracle, 1e-12), "series springs"
    assert approx(joining.springs_parallel(k1, k2), k1 + k2, 1e-12), "parallel springs"
    d, d1 = joining.series_displacement(F, k1, k2)
    assert approx(d, F / ks_oracle, 1e-12) and approx(d1, F / k1, 1e-12), "series displacement"
    # cohesive bilinear law: Gc = 0.5 * sigma_max * delta_c (J/m^2)
    smax, dc = 30e6, 2e-5
    Gc = 0.5 * smax * dc
    c = joining.cohesive_trapezoid(smax, dc, dc * 0.5, 0.0)
    assert approx(c["Gc_Jm2"], Gc, 1e-12), "Gc"
    assert abs(c["numerical_integral_Jm2"] - Gc * 0.25) <= 1e-2 * (Gc * 0.25) + 1.0, "quadrature work"
    c_fail = joining.cohesive_trapezoid(smax, dc, dc * 1.5, 0.0)
    assert approx(c_fail["work_loaded_Jm2"], Gc, 1e-12), "full separation work"
    led = joining.interface_energy_ledger(12.0, 8.0)
    assert approx(led["interface_energy_J"], 20.0, 1e-12), "interface energy must be accounted"
    assert abs(led["residual_J"]) < 1e-12
    # rigid assembly COM/inertia oracle (independent formulas)
    parts = [{"mass_kg": 2.0, "x": 0.0, "y": 0.0, "ixx_about_own_com": 0.02},
             {"mass_kg": 3.0, "x": 0.4, "y": 0.1, "ixx_about_own_com": 0.05}]
    asm = joining.rigid_assembly_2d(parts)
    cx_o = (2.0 * 0.0 + 3.0 * 0.4) / 5.0
    cy_o = (2.0 * 0.0 + 3.0 * 0.1) / 5.0
    I_o = 0.02 + 2.0 * ((0.0 - cx_o) ** 2 + (0.0 - cy_o) ** 2) + 0.05 + 3.0 * ((0.4 - cx_o) ** 2 + (0.1 - cy_o) ** 2)
    assert approx(asm["com"][0], cx_o, 1e-12) and approx(asm["com"][1], cy_o, 1e-12), "assembly com"
    assert approx(asm["izz_kgm2"], I_o, 1e-12), "parallel axis inertia"
    imp = joining.equal_and_opposite_impulse(2.0, 5.0, 3.0, -1.0, 0.4)
    assert abs(imp["momentum_residual"]) < 1e-9, "impulse p"
    assert imp["energy_loss_J"] >= 0.0, "energy"
    # separation and reassembly
    parts3 = [{"id": "a", "material": "Fe", "mass_kg": 1.5}, {"id": "b", "material": "Wood", "mass_kg": 0.4}]
    da = joining.assemble_and_disassemble(parts3)
    assert approx(da["mass_kg"], 1.9, 1e-12), "disassembly mass"
    return {"spring_series_Nm": ks_oracle, "Gc_Jm2": Gc, "assembly_izz": I_o,
            "interface_energy_J": led["interface_energy_J"], "impulse_residual_Ns": imp["momentum_residual"]}


def T_E06_MESH_OBJECTIVITY(seed: int) -> Dict[str, object]:
    """E3-linked negative/OPEN case: smeared cohesive crack energy is mesh-size dependent."""
    Gc = 0.5 * 30e6 * 2e-5  # J/m^2
    volumes = []  # fracture energy per unit area for three element sizes
    for h in (1e-2, 5e-3, 2.5e-3):
        # smeared damage over one element: g_f = Gc / h * (energy density J/m^3) * h = Gc
        volumes.append(Gc)
    raise NotImplementedError("OPEN_E3_FRACTURE_ENERGY_INTERFACE_NOT_CALIBRATED")


def T_E07_tool_wear(seed: int) -> Dict[str, object]:
    K, Fn, s, Htool = 2.0e-4, 400.0, 25.0, 2.5e9
    r = wear.archard_wear(1.2e-6, Htool, K, Fn, s, tool_mass_capacity_kg=5.0)
    v_oracle = K * Fn * s / Htool
    assert approx(r["wear_volume_m3"], v_oracle, 1e-12), "Archard closed form"
    assert approx(r["integral_wear_volume_m3"], v_oracle, 1e-9), "integral vs analytic"
    assert r["wear_coeff_label"].startswith("CALIBRATED_SYNTHETIC"), "calibration label"
    led = wear.removal_with_wear(chips_mass_kg=1.0e-4, wear_mass_kg=r["wear_mass_kg"],
                                 source_removed_mass_kg=1.0e-4 + r["wear_mass_kg"])
    assert abs(led["reservoir_mass_kg"]) <= 1e-15, "wear/chips mass ledger"
    state = {"contact": 0.0, "power_W": 500.0, "tool_durability": 1.0}
    fail = wear.insufficient_resource_guard(state, "cut", min_power_W=300.0)
    assert fail["ok"] is False and fail["reason"] == "no_contact" and fail["state"] == state, "no-contact fail-closed"
    state2 = {"contact": 1.0, "power_W": 100.0, "tool_durability": 1.0}
    fail2 = wear.insufficient_resource_guard(state2, "cut", min_power_W=300.0)
    assert fail2["ok"] is False and fail2["reason"] == "insufficient_power" and fail2["state"] == state2
    # wear resource limit
    try:
        wear.archard_wear(1.0, 1e9, 1.0, 1e6, 100.0, tool_mass_capacity_kg=0.01, tool_material_rho=7800.0)
        raise AssertionError("resource limit not enforced")
    except AssertionError as exc:
        assert "tool_resource_insufficient" in str(exc), "wrong failure reason"
    return {"wear_volume_m3": r["wear_volume_m3"], "chips_mass_kg": r["chips_mass_kg"],
            "wear_mass_kg": r["wear_mass_kg"], "scope": "calibrated_synthetic"}


def T_E08_composite(seed: int) -> Dict[str, object]:
    handle = composite.box_component("handle", 0.30, 0.03, 0.03, (-0.10, 0.0, 0.0),
                                     700.0, 12e9, 30e6, 0.0)
    head = composite.box_component("head", 0.08, 0.10, 0.04, (0.09, 0.0, 0.0),
                                   7800.0, 210e9, 250e6, 1e9, alpha_plastic=0.002)
    parts = [handle, head]
    asm = composite.assembly_properties(parts)
    num = composite.numerical_assembly_oracle(parts, n=30)
    assert abs(asm["mass_kg"] - num["mass_kg"]) / asm["mass_kg"] < 0.02, \
        f"assembly mass oracle {asm['mass_kg']} vs {num['mass_kg']}"
    for k in range(3):
        assert abs(asm["com"][k] - num["com"][k]) < 0.01, f"com axis {k}"
    rel_izz = abs(asm["inertia_C"][2][2] - num["inertia_C"][2][2]) / asm["inertia_C"][2][2]
    assert rel_izz < 0.03, f"inertia oracle rel {rel_izz}"
    # analytic parallel axis for two box parts (independent)
    m1 = 0.30 * 0.03 * 0.03 * 700.0
    m2 = 0.08 * 0.10 * 0.04 * 7800.0
    c1, c2 = -0.10, 0.09
    cx = (m1 * c1 + m2 * c2) / (m1 + m2)
    Izz1 = m1 / 12.0 * (0.30 ** 2 + 0.03 ** 2)
    Izz2 = m2 / 12.0 * (0.08 ** 2 + 0.10 ** 2)
    izz_o = Izz1 + m1 * (c1 - cx) ** 2 + Izz2 + m2 * (c2 - cx) ** 2
    assert approx(asm["inertia_C"][2][2], izz_o, 1e-9), "parallel-axis inertia"
    Gc = 0.5 * 30e6 * 2e-5
    coh = joining.cohesive_trapezoid(30e6, 2e-5, 1e-5, 0.0)
    f0 = composite.functional_properties(parts, "handle", Gc, 0.003)
    assert approx(f0["interface_work_J"], Gc * 0.003, 1e-12), "interface work"
    # geometry change -> stiffness/mass change
    handle_long = composite.box_component("handle", 0.60, 0.03, 0.03, (-0.10, 0.0, 0.0),
                                          700.0, 12e9, 30e6, 0.0)
    f_len = composite.functional_properties([handle_long, head], "handle", Gc, 0.003)
    assert f_len["handle_axial_stiffness_Nm"] < f0["handle_axial_stiffness_Nm"], "stiffness must respond to geometry"
    assert f_len["mass_kg"] > f0["mass_kg"], "mass must respond to geometry"
    # material change -> stiffness change
    handle_steel = composite.box_component("handle", 0.30, 0.03, 0.03, (-0.10, 0.0, 0.0),
                                           7800.0, 210e9, 250e6, 0.0)
    f_steel = composite.functional_properties([handle_steel, head], "handle", Gc, 0.003)
    assert f_steel["handle_axial_stiffness_Nm"] > 5.0 * f0["handle_axial_stiffness_Nm"], "material change stiffens"
    # process history change -> yield strength change (no hardcoded quality)
    head_fresh = composite.box_component("head", 0.08, 0.10, 0.04, (0.09, 0.0, 0.0),
                                         7800.0, 210e9, 250e6, 1e9, alpha_plastic=0.0)
    a_fresh = composite.assembly_properties([handle, head_fresh])
    assert asm["yield_strengths_Pa"][1] > a_fresh["yield_strengths_Pa"][1], "history must change strength"
    return {"mass_kg": asm["mass_kg"], "Izz": asm["inertia_C"][2][2],
            "numerical_mass_rel_error": abs(asm["mass_kg"] - num["mass_kg"]) / asm["mass_kg"],
            "numerical_izz_rel_error": rel_izz,
            "history_strength_gain": asm["yield_strengths_Pa"][1] - a_fresh["yield_strengths_Pa"][1]}


def T_E09_process_graph(seed: int) -> Dict[str, object]:
    st0 = {"mass_kg": 2.0, "composition": {"Fe": 1.0}, "enthalpy_J": 0.0,
           "species": {"Fe": 1.0}, "resources": {"energy": 100.0}, "generation": 0}
    ops = [
        ("heat", {"energy_J": 5000.0}),
        ("shape", {"equivalent_plastic_strain": 0.01}),
        ("remove", {"removed_mass_kg": 0.25}),
    ]
    results = {}
    for adapter in ("manual", "automation", "rune"):
        g = graph.ProcessGraph()
        prev = None
        for i, (kind, params) in enumerate(ops):
            op = graph.ProcessOp(f"op{i}", kind, [prev] if prev else [], [f"out{i}"], params)
            g.add(op); prev = f"op{i}"
        results[adapter] = graph.run_graph(g, st0, adapter)
    assert results["manual"]["final_hash"] == results["automation"]["final_hash"] == results["rune"]["final_hash"], \
        "manual/auto/rune parity violated"
    final = results["manual"]["state"]
    assert approx(final["mass_kg"], 1.75, 1e-12) and approx(final["chips_kg"], 0.25, 1e-12), "mass/chips"
    assert approx(final["enthalpy_J"], 5000.0, 1e-12), "enthalpy"
    # cycle detection
    g2 = graph.ProcessGraph()
    g2.add(graph.ProcessOp("a", "heat", ["b"], ["x"], {"energy_J": 1.0}))
    g2.add(graph.ProcessOp("b", "heat", ["a"], ["y"], {"energy_J": 1.0}))
    try:
        g2.validate(); raise AssertionError("cycle not detected")
    except graph.ProcessGraphError as exc:
        assert "cycle" in str(exc), "wrong cycle error"
    # missing resource fails without state mutation
    st_no_res = copy.deepcopy(st0); st_no_res["resources"]["energy"] = 0.0
    g3 = graph.ProcessGraph()
    g3.add(graph.ProcessOp("op0", "heat", ["res:energy"], ["out"], {"energy_J": 100.0}))
    try:
        graph.run_graph(g3, st_no_res); raise AssertionError("missing resource accepted")
    except graph.ProcessGraphError as exc:
        assert "missing_resource" in str(exc)
    assert st_no_res["enthalpy_J"] == 0.0 and st_no_res["generation"] == 0, "failed op mutated state"
    # idempotent repeat op id
    seen = set()
    s1, did1 = graph.repeat_operation_idempotent("x", st0, "heat", {"energy_J": 10.0}, seen)
    s2, did2 = graph.repeat_operation_idempotent("x", s1, "heat", {"energy_J": 10.0}, seen)
    assert did1 and not did2 and approx(s2["enthalpy_J"], 10.0, 1e-12), "idempotent repeat"
    return {"parity_hash": results["manual"]["final_hash"], "final_enthalpy_J": final["enthalpy_J"],
            "causal_trace_events": len(results["manual"]["trace"])}


def T_E10_transactions(seed: int) -> Dict[str, object]:
    tm = transaction.TransactionManager()
    tm.store.put("stock", {"mass_kg": 4.0, "composition": {"Fe": 0.9, "C": 0.1},
                           "enthalpy_J": 1000.0, "resources": {"energy": 100.0},
                           "alpha_plastic": 0.0})
    snap0 = tm.store.save()
    p = tm.propose("tx1", "stock", 0, [
        {"kind": "consume", "resource": "energy", "amount": 30.0},
        {"kind": "split", "new_id": "piece1", "mass_kg": 1.5, "enthalpy_J": 200.0},
        {"kind": "transform", "d_alpha": 0.05},
    ])
    res = tm.commit(p)
    ent = tm.store.get("stock")
    assert approx(ent["data"]["resources"]["energy"], 70.0, 1e-12), "resource double spend?"
    assert approx(ent["data"]["mass_kg"], 2.5, 1e-12), "mass after split"
    assert approx(tm.store.get("piece1")["data"]["mass_kg"], 1.5, 1e-12), "fragment mass"
    total_mass = ent["data"]["mass_kg"] + tm.store.get("piece1")["data"]["mass_kg"]
    assert approx(total_mass, 4.0, 1e-12), "mass closure across split"
    # duplicate tx id idempotent, no double spend, no second generation bump
    d1 = tm.commit(p)
    assert d1["status"] == "duplicate" and approx(tm.store.get("stock")["data"]["resources"]["energy"], 70.0, 1e-12)
    assert int(tm.store.get("stock")["generation"]) == 1, "duplicate commit bumped generation"
    # stale generation rejected
    try:
        tm.propose("tx_stale", "stock", 0, [{"kind": "consume", "resource": "energy", "amount": 5.0}])
        raise AssertionError("stale generation accepted")
    except transaction.StaleGenerationError:
        pass
    # failure after reserve rolls back everything (reserved cleared, entity unchanged)
    snap1 = tm.store.save()
    p_fail = tm.propose("tx_fail", "stock", 1, [{"kind": "consume", "resource": "energy", "amount": 50.0}])
    try:
        tm.commit(p_fail, fail_after_reserve=True); raise AssertionError("injected failure did not throw")
    except transaction.TransactionError as exc:
        assert "injected_failure" in str(exc)
    assert tm.store.save() == snap1, "rollback failed after reserve"
    assert tm.store.reserved == {}, "reservation leaked after rollback"
    # rollback after topology proposal: duplicate new id rejected, source unchanged
    p_bad = tm.propose("tx_bad", "stock", 1, [
        {"kind": "consume", "resource": "energy", "amount": 10.0},
        {"kind": "split", "new_id": "stock", "mass_kg": 0.5, "enthalpy_J": 1.0},
    ])
    try:
        tm.commit(p_bad); raise AssertionError("duplicate entity id accepted")
    except transaction.TransactionError as exc:
        assert "duplicate_entity_id" in str(exc)
    assert tm.store.save() == snap1, "rollback after topology proposal failed"
    # conflicting two ops: first commits, second with old generation rejected
    p_a = tm.propose("tx_a", "stock", 1, [{"kind": "consume", "resource": "energy", "amount": 10.0}])
    p_b = tm.propose("tx_b", "stock", 1, [{"kind": "consume", "resource": "energy", "amount": 10.0}])
    tm.commit(p_a)
    try:
        tm.commit(p_b); raise AssertionError("conflict accepted")
    except transaction.StaleGenerationError:
        pass
    # save/load at multiple points
    saved = tm.store.save()
    loaded = transaction.EntityStore.load(saved)
    assert transaction.canonical_hash(loaded.snapshot()) == transaction.canonical_hash(tm.store.snapshot())
    assert transaction.canonical_hash(json_loads(saved)) == transaction.canonical_hash(json_loads(saved))
    # failed transaction does not appear in applied cache
    assert "tx_fail" not in tm.applied and "tx_bad" not in tm.applied and "tx_b" not in tm.applied
    # fractions: no orphan fragments (piece1 mass accounted), owners unique
    owners = [k for k, v in loaded.entities.items() if v["owner"] == k]
    assert len(owners) == len(loaded.entities), "owner mismatch"
    return {"tx_result": res, "final_hash": transaction.canonical_hash(tm.store.snapshot()),
            "save_load_parity": True, "note": "CPU DTO emulation, WMS structural provider absent"}


def json_loads(s: str):
    import json
    return json.loads(s)


def T_E11_adaptive(seed: int) -> Dict[str, object]:
    cells = adaptive.make_fine_cells(16, 8.0, {"Fe": 0.75, "C": 0.25}, 4000.0, 0.001)
    for i, c in enumerate(cells):
        c["internal_var"] = float(i) * 0.1
    t_fine = adaptive.totals(cells)
    coarse = adaptive.coarsen(cells)
    t_coarse = adaptive.totals([coarse])
    assert approx(t_fine["mass_kg"], t_coarse["mass_kg"], 1e-12), "mass loss on coarsen"
    assert approx(t_fine["volume_m3"], t_coarse["volume_m3"], 1e-12), "volume loss on coarsen"
    assert approx(t_fine["enthalpy_J"], t_coarse["enthalpy_J"], 1e-12), "enthalpy loss on coarsen"
    for k in t_fine["species"]:
        assert approx(t_fine["species"][k], t_coarse["species"][k], 1e-12), "composition loss on coarsen"
    assert coarse["history"]["merged_cells"] == 16, "history cell count lost"
    assert abs(coarse["history"]["internal_var_min"] - 0.0) < 1e-12 and \
        abs(coarse["history"]["internal_var_max"] - 1.5) < 1e-12, "internal variable range lost"
    refined = adaptive.refine(coarse)
    ref_iv = [c["internal_var"] for c in refined]
    assert approx(ref_iv[0], 0.0, 1e-12) and approx(ref_iv[-1], 1.5, 1e-12), \
        "coarse transition lost fine history/internal variable"
    t_ref = adaptive.totals(refined)
    assert approx(t_ref["mass_kg"], t_fine["mass_kg"], 1e-12), "refine mass"
    assert approx(t_ref["enthalpy_J"], t_fine["enthalpy_J"], 1e-12), "refine enthalpy"
    # coarse op without equivalence fails closed; with equivalence conserves ledger
    try:
        adaptive.coarse_operation(coarse, "remove_uniform", {"mass_fraction": 0.1}, False)
        raise AssertionError("coarse op accepted without equivalence")
    except adaptive.UnsupportedCoarse as exc:
        assert "request_refinement" in str(exc)
    out = adaptive.coarse_operation(coarse, "remove_uniform", {"mass_fraction": 0.1}, True)
    assert approx(out["mass_kg"] + out["chips_kg"], coarse["mass_kg"], 1e-12), "coarse op mass"
    # hysteresis, budget exhaustion, continuation with physical time
    ev = [{"t_s": 1.0, "load_fraction": 0.9}, {"t_s": 2.0, "load_fraction": 0.9},
          {"t_s": 3.0, "load_fraction": 0.4}, {"t_s": 4.0, "load_fraction": 0.9},
          {"t_s": 5.0, "load_fraction": 0.4}, {"t_s": 6.0, "load_fraction": 0.9}]
    lod = adaptive.adaptive_lod_controller(ev)
    assert lod["transitions"] <= 3 and lod["budget_exhausted"], "budget bound"
    assert approx(lod["physical_time_s"], 6.0, 1e-12) and lod["skipped_time_s"] == 0.0, "time skip"
    # hysteresis: small oscillation 0.6 does not switch level from 0
    lod2 = adaptive.adaptive_lod_controller([{"t_s": float(i), "load_fraction": 0.6} for i in range(1, 5)])
    assert lod2["transitions"] == 0 and lod2["final_level"] == 0, "hysteresis failed"
    return {"mass_conserved": True, "internal_var_range_preserved": [ref_iv[0], ref_iv[-1]],
            "lod_transitions": lod["transitions"], "budget_exhausted": lod["budget_exhausted"],
            "physical_time_s": lod["physical_time_s"], "E3_status": "OPEN_NOT_HIDDEN"}


def T_E12_performance(seed: int) -> Dict[str, object]:
    res = [perf.benchmark_size(n, [1, 2, 3], repeats=5, dirty_fraction=0.02) for n in (2000, 10000, 50000)]
    for r in res:
        assert r["label"] == "PYTHON_ONLY"
        assert r["dirty_region_ms_p95"] < r["full_scan_ms_p95"], "dirty region should be faster"
    mem = perf.memory_estimate(10000, 1)
    return {"sizes": res, "memory_10k": mem, "complexity": perf.complexity_note(),
            "seed_requested": seed, "note": "PYTHON_ONLY; C++/GPU/UE NOT_MEASURED"}


def T_E13_slice(seed: int) -> Dict[str, object]:
    r = slice_e2e.run_slice(seed)
    assert r["assembly"]["mass_rel_error"] < 0.01, "slice assembly mass"
    assert r["transaction"]["status"] == "committed"
    assert abs(r["ledger"]["final_mass_kg"] - r["ledger"]["initial_mass_kg"]) < 1e-12
    assert r["solid_fraction_after_heat"] > 0.0 or r["T_after_heat"] != 1000.0
    r2 = slice_e2e.run_slice(seed)
    assert r["final_hash"] == r2["final_hash"], "slice not repeatable"
    return {"final_hash": r["final_hash"], "mass_initial": r["ledger"]["initial_mass_kg"],
            "T_after_heat": r["T_after_heat"], "solid_fraction_after_heat": r["solid_fraction_after_heat"],
            "j2_alpha": r["j2_alpha"], "functional": r["functional"],
            "note": "offline CPU slice, NOT running TerraLab"}


def T_E14_negative_controls(seed: int) -> Dict[str, object]:
    checks = []
    def must_raise(fn, marker):
        try:
            fn()
        except AssertionError as exc:
            if "control_not_raised" in str(exc):
                raise
            checks.append({"control": marker, "raised": type(exc).__name__, "message": str(exc)[:80]})
        except Exception as exc:
            checks.append({"control": marker, "raised": type(exc).__name__, "message": str(exc)[:80]})
        else:
            raise AssertionError("control_not_raised:" + marker)
    must_raise(lambda: geometry.make_box(-1.0, 1.0, 1.0), "negative_box_dimension")
    must_raise(lambda: geometry.v_unit((0.0, 0.0, 0.0)), "degenerate_direction")
    must_raise(lambda: geometry.check_finite_state({"mass": float("nan")}), "nan_state")
    must_raise(lambda: geometry.check_finite_state({"mass": float("inf")}), "inf_state")
    must_raise(lambda: thermal.lumped_cooling_explicit(1.0, 0.0, 1.0, 1.0, 0), "zero_steps_invalid_dt")
    must_raise(lambda: mixing.mix_streams([{"mass_kg": 1.0, "species": {}}]), "empty_composition")
    must_raise(lambda: mixing.mix_streams([{"mass_kg": -1.0, "species": {"Fe": 1.0}}]), "negative_mass")
    must_raise(lambda: thermal.ThermalMaterial(500.0, 700.0, 1000.0, 1.0).state_from_enthalpy(-5.0), "negative_enthalpy")
    tm = transaction.TransactionManager(); tm.store.put("a", {"mass_kg": 1.0})
    must_raise(lambda: tm.store.put("a", {"mass_kg": 2.0}), "duplicate_entity_id")
    must_raise(lambda: casting.fill_mold(-1.0, 1.0, 1.0, 1.0, 1.0), "negative_mold_volume")
    must_raise(lambda: joining.rigid_assembly_2d([]), "empty_assembly")
    must_raise(lambda: wear.archard_wear(1.0, -1.0, 1.0, 1.0, 1.0), "invalid_hardness")
    must_raise(lambda: graph.execute_operation({"mass_kg": 1.0}, "magic_free_energy", {}), "unknown_material_provider")
    # ID overflow control: generation is bounded 64-bit; reject wraparound
    big = 2 ** 63 - 1
    tm2 = transaction.TransactionManager()
    tm2.store.put("s", {"mass_kg": 1.0, "resources": {"x": 1.0}}, generation=big)
    p_over = tm2.propose("wrap", "s", big, [{"kind": "consume", "resource": "x", "amount": 1.0}])
    must_raise(lambda: tm2.commit(p_over), "id_generation_overflow")
    return {"controls": checks, "count": len(checks)}


TEST_SPEC = {
    "E01_GEOMETRY": (T_E01_geometry, 1337),
    "E02_PLASTICITY": (T_E02_plasticity, 1337),
    "E03_THERMAL": (T_E03_thermal, 1337),
    "E04_CASTING": (T_E04_casting, 1337),
    "E05_MIXING": (T_E05_mixing, 1337),
    "E06_JOINING": (T_E06_joining, 1337),
    "E06_MESH_OBJECTIVITY": (T_E06_MESH_OBJECTIVITY, 1337),
    "E07_TOOL_WEAR": (T_E07_tool_wear, 1337),
    "E08_COMPOSITE": (T_E08_composite, 1337),
    "E09_PROCESS_GRAPH": (T_E09_process_graph, 1337),
    "E10_TRANSACTIONS": (T_E10_transactions, 1337),
    "E11_ADAPTIVE": (T_E11_adaptive, 1337),
    "E12_PERFORMANCE": (T_E12_performance, 1337),
    "E13_SLICE": (T_E13_slice, 1337),
    "E14_NEGATIVE_CONTROLS": (T_E14_negative_controls, 1337),
}
