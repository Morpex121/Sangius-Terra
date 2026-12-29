from __future__ import annotations

from typing import Any

from .common import Refused, measure_ms, rel_err
from .exp_common import _tstats
from .reaction import Q_CH4, Reactor, element_totals, mass_kg
from .thermal import EnthalpyMaterial, PhaseCV

def _e3_material() -> EnthalpyMaterial:
    return EnthalpyMaterial(cp_s=2217.0, cp_l=4217.0, cp_g=2067.0, Tm=273.15, Tb=373.15,
                            Lf=350016.0, Lv=2350080.0)


def _run_phase_cycle(with_latent: bool = True) -> dict[str, Any]:
    mat = _e3_material()
    if not with_latent:
        mat = EnthalpyMaterial(cp_s=2217.0, cp_l=4217.0, cp_g=2067.0, Tm=273.15, Tb=373.15, Lf=0.0, Lv=0.0)
    mass = 1.0
    h0 = mat.cp_s * 250.0
    cv = PhaseCV(mass_kg=mass, material=mat, H_J=mass * h0, phase_history=[])
    rank = {"Solid": 0, "Liquid": 1, "Gas": 2}
    plateau_fusion_ok = True
    plateau_boil_ok = True
    fusion_steps = 0
    boil_steps = 0
    phases_seen = {cv.state()[1]}
    max_rank_jump = 0
    last_rank = rank[cv.state()[1]]
    no_phase_skip_heat = True
    for _ in range(3000):
        cv.add_heat(1200.0)
        t, ph, frac = cv.state()
        r = rank[ph]
        phases_seen.add(ph)
        max_rank_jump = max(max_rank_jump, abs(r - last_rank))
        if r < last_rank or abs(r - last_rank) > 1:
            no_phase_skip_heat = False
        last_rank = r
        hp = cv.H_J / mass
        if mat.h_melt_start < hp < mat.h_melt_end:
            fusion_steps += 1
            if abs(t - mat.Tm) > 1e-9 or frac <= 0.0 or frac >= 1.0 or ph != "Solid":
                plateau_fusion_ok = False
        if mat.h_boil_start < hp < mat.h_boil_end:
            boil_steps += 1
            if abs(t - mat.Tb) > 1e-9 or ph != "Liquid":
                plateau_boil_ok = False
    absorbed_fusion = cv.latent_fusion_J
    absorbed_vapor = cv.latent_vapor_J
    t_peak, ph_peak, _ = cv.state()
    no_phase_skip_cool = True
    for _ in range(3000):
        cv.add_heat(-1200.0)
        t, ph, _ = cv.state()
        r = rank[ph]
        phases_seen.add(ph)
        max_rank_jump = max(max_rank_jump, abs(r - last_rank))
        if r > last_rank or abs(r - last_rank) > 1:
            no_phase_skip_cool = False
        last_rank = r
    released_fusion = cv.latent_fusion_J - absorbed_fusion
    released_vapor = cv.latent_vapor_J - absorbed_vapor
    t_end, ph_end, _ = cv.state()
    latent_f = absorbed_fusion / (mass * mat.Lf) if mat.Lf > 0 else 0.0
    latent_v = absorbed_vapor / (mass * mat.Lv) if mat.Lv > 0 else 0.0
    cycle_t_rel = abs(t_end - 250.0) / 250.0
    cycle_h_rel = abs(cv.H_J - mass * h0) / max(abs(mass * h0), 1e-30)
    cycle_phase_ok = ph_end == "Solid"
    return {
        "plateau_fusion_ok": bool(plateau_fusion_ok and fusion_steps > 0),
        "plateau_boil_ok": bool(plateau_boil_ok and boil_steps > 0),
        "fusion_steps": fusion_steps, "boil_steps": boil_steps,
        "latent_fusion_ratio": latent_f, "latent_vapor_ratio": latent_v,
        "released_fusion_ratio": released_fusion / (mass * mat.Lf) if mat.Lf > 0 else 0.0,
        "released_vapor_ratio": released_vapor / (mass * mat.Lv) if mat.Lv > 0 else 0.0,
        "cycle_t_rel": cycle_t_rel, "cycle_h_rel": cycle_h_rel,
        "cycle_phase_ok": cycle_phase_ok,
        "no_phase_skip": no_phase_skip_heat and no_phase_skip_cool and len(phases_seen) >= 3 and max_rank_jump <= 1,
        "phases_seen": sorted(phases_seen), "max_phase_rank_jump": max_rank_jump,
        "t_peak": t_peak, "t_end": t_end, "ph_end": ph_end,
    }


def run_e3() -> dict[str, Any]:
    main = _run_phase_cycle(True)
    mut = _run_phase_cycle(False)
    mutation_detected = not (mut["plateau_fusion_ok"] and mut["plateau_boil_ok"]
                             and abs(mut["latent_fusion_ratio"] - 1.0) <= 1e-9)
    timing = _tstats(measure_ms(lambda: _run_phase_cycle(True)))
    checks = {
        "plateau_T_tol_K_1e-9": main["plateau_fusion_ok"] and main["plateau_boil_ok"] and main["fusion_steps"] > 0 and main["boil_steps"] > 0,
        "latent_rel_tol_1e-9": abs(main["latent_fusion_ratio"] - 1.0) <= 1e-9 and abs(main["latent_vapor_ratio"] - 1.0) <= 1e-9
                                and abs(main["released_fusion_ratio"] - 1.0) <= 1e-9 and abs(main["released_vapor_ratio"] - 1.0) <= 1e-9,
        "cycle_state_rel_tol_1e-9": main["cycle_t_rel"] <= 1e-9 and main["cycle_h_rel"] <= 1e-9 and main["cycle_phase_ok"],
        "no_phase_skip": main["no_phase_skip"],
        "no_latent_mutation_fails": mutation_detected,
    }
    return {
        "id": "E3", "name": "phase_cycle_latent_heat",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks, "measured": {"main": main, "mutation_without_latent": mut},
        "timing": {"main": timing},
    }


def run_e4() -> dict[str, Any]:
    init = {"CH4": 1.0, "O2": 1.5, "CO2": 0.1, "H2O": 0.2, "N2": 5.0}
    r = Reactor(moles=dict(init))
    el0 = element_totals(init)
    m0 = mass_kg(init)
    extents = []
    for i in range(10):
        extents.append(r.apply_methane(0.2, f"ev{i}", r.generation))
    total_extent = sum(extents)
    el1 = element_totals(r.moles)
    m1 = mass_kg(r.moles)
    el_res = max(rel_err(el1[el], el0[el]) for el in ("C", "H", "O"))
    mass_res = rel_err(m1, m0)
    heat_res = rel_err(r.heat_total_J, Q_CH4 * total_extent)
    post = r.apply_methane(0.2, "ev10", r.generation)
    h_before_dup = r.state_hash()
    dup_rejected = False
    try:
        r.apply_methane(0.2, "ev0", r.generation)
    except Refused as e:
        dup_rejected = e.code == "DUPLICATE_EVENT"
    unchanged_dup = r.state_hash() == h_before_dup
    h_before_stale = r.state_hash()
    stale_rejected = False
    try:
        r.apply_methane(0.2, "ev11", r.generation + 1)
    except Refused as e:
        stale_rejected = e.code == "STALE_EVENT"
    unchanged_stale = r.state_hash() == h_before_stale
    neg_rejected = False
    try:
        r.apply_methane(-0.1, "ev12", r.generation)
    except Refused as e:
        neg_rejected = e.code == "NEGATIVE_INPUT"
    neg_heat_rejected = False
    try:
        r.add_heat_direct(-1.0, "ev13", r.generation)
    except Refused as e:
        neg_heat_rejected = e.code == "NEGATIVE_INPUT"
    # mutations
    m_el = Reactor(moles={"CH4": 1.0, "O2": 2.0}, mutation="reaction_without_elements")
    e_before = element_totals(m_el.moles)
    m_el.apply_methane(0.1, "m1", m_el.generation)
    el_after = element_totals(m_el.moles)
    el_mut_res = max(abs(el_after[e] - e_before[e]) / max(e_before[e], 1e-30) for e in ("C", "H", "O"))
    mutation_elements_detected = el_mut_res > 1e-12
    m_dh = Reactor(moles={"CH4": 1.0, "O2": 2.0}, mutation="double_heat")
    ext = m_dh.apply_methane(0.1, "m2", m_dh.generation)
    heat_mut_res = abs(m_dh.heat_total_J - Q_CH4 * ext) / (Q_CH4 * ext)
    mutation_double_heat_detected = heat_mut_res > 1e-12
    timing = _tstats(measure_ms(lambda: _run_reactor_fixture()))
    checks = {
        "elements_rel_max_1e-12": el_res <= 1e-12,
        "mass_rel_max_1e-12": mass_res <= 1e-12,
        "heat_rel_max_1e-12": heat_res <= 1e-12,
        "limiting_extent_mol_0.75": abs(total_extent - 0.75) <= 1e-12,
        "post_exhaust_duplicate_stale_zero": post == 0.0 and dup_rejected and unchanged_dup and stale_rejected and unchanged_stale,
        "negative_rejected": neg_rejected and neg_heat_rejected,
        "reaction_without_elements_mutation_fails": mutation_elements_detected,
        "double_heat_mutation_fails": mutation_double_heat_detected,
    }
    return {
        "id": "E4", "name": "reaction_element_conservation",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {"extents": extents, "total_extent": total_extent, "elements_residual": el_res,
                     "mass_residual": mass_res, "heat_residual": heat_res,
                     "mutations": {"elements_residual": el_mut_res, "double_heat_residual": heat_mut_res}},
        "timing": {"main": timing},
    }


def _run_reactor_fixture() -> Reactor:
    r = Reactor(moles={"CH4": 1.0, "O2": 1.5, "CO2": 0.1, "H2O": 0.2, "N2": 5.0})
    for i in range(10):
        r.apply_methane(0.2, f"ev{i}", r.generation)
    return r
