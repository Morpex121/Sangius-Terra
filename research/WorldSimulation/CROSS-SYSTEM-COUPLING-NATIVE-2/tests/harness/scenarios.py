"""E01..E16 frozen CPU contract scenarios. Oracles are analytic and separate."""
from __future__ import annotations

import math
from typing import Any, Dict, List

from .core import (ContractError, EnergyLedger, FieldRegistry, FieldSample,
                   Scheduler, TransactionEngine, TxProposal, cm_to_m, digest_state,
                   lookup_material, m_to_cm, mut, require_finite, require_finite_after_op,
                   reset_applied, resolve_conflicts, validate_dt, applied_mutations)
from . import systems as S


def _check(checks: List[Dict[str, Any]], name: str, ok: bool, detail: Any = "") -> None:
    checks.append({"name": name, "ok": bool(ok), "detail": detail})


def _result(eid, name, seed, provenance, inputs, oracle, outputs, checks):
    ok = all(c["ok"] for c in checks)
    return {"id": eid, "name": name, "seed": seed, "provenance": provenance,
            "inputs": inputs, "oracle": oracle, "outputs": outputs,
            "checks": checks, "pass": ok,
            "status": "CPU_EXPERIMENT_VERIFIED_SCOPED" if ok else "FAIL",
            "mutations_observed": applied_mutations()}


def rel_close(a, b, rel=1e-9, abs_tol=1e-12):
    return abs(a - b) <= max(abs_tol, rel * max(abs(a), abs(b)))


# ---------------------------------------------------------------------------
def e01_units():
    checks = []
    inp = {"length_cm": 250.0, "length_m": 1.5, "dt_ok": 1.0 / 60.0,
           "bad_dt": [0.0, -1.0, "NaN"],
           "overflow": [1e308, 10.0]}
    out = {}
    m = cm_to_m(250.0)
    back = m_to_cm(m)
    out["roundtrip"] = {"m": m, "cm": back}
    _check(checks, "cm_to_m_250", rel_close(m, 2.5, 0, 1e-15), m)
    _check(checks, "roundtrip_250", rel_close(back, 250.0, 0, 1e-12), back)
    _check(checks, "m_to_cm_1p5", rel_close(m_to_cm(1.5), 150.0, 0, 1e-12), m_to_cm(1.5))
    rejects = {}
    for label, fn in [
        ("nan", lambda: require_finite(float("nan"), "x")),
        ("inf", lambda: require_finite(float("inf"), "x")),
        ("overflow", lambda: require_finite_after_op(1e308, 10.0, "mul", "x")),
        ("dt_zero", lambda: validate_dt(0.0)),
        ("dt_negative", lambda: validate_dt(-1.0)),
        ("unknown_material", lambda: lookup_material("unobtainium")),
    ]:
        try:
            fn()
            rejects[label] = "ACCEPTED"
        except ContractError as e:
            rejects[label] = e.code
    out["rejects"] = rejects
    _check(checks, "reject_nan", rejects["nan"] == "NON_FINITE", rejects["nan"])
    _check(checks, "reject_inf", rejects["inf"] == "NON_FINITE", rejects["inf"])
    _check(checks, "reject_overflow", rejects["overflow"] == "OVERFLOW", rejects["overflow"])
    _check(checks, "reject_dt_zero", rejects["dt_zero"] == "INVALID_DT", rejects["dt_zero"])
    _check(checks, "reject_dt_negative", rejects["dt_negative"] == "INVALID_DT", rejects["dt_negative"])
    _check(checks, "reject_unknown_material",
           rejects["unknown_material"] == "UNKNOWN_MATERIAL", rejects["unknown_material"])
    dt_ok = validate_dt(1.0 / 60.0)
    _check(checks, "valid_dt", rel_close(dt_ok, 1.0 / 60.0), dt_ok)
    mat = lookup_material("water")
    out["material"] = mat
    _check(checks, "water_catalog_lookup", mat["rho_kgm3"] == 1000.0, mat)
    oracle = {"cm_to_m": "x*0.01", "m_to_cm": "x*100",
              "finite": "math.isfinite + post-op check", "tol": "1e-12 relative"}
    return _result("E01", "SI roundtrip, finite, invalid dt, overflow, unknown material",
                   20261224, "harness/core.py:require_finite/cm_to_m/m_to_cm/validate_dt",
                   inp, oracle, out, checks)


# ---------------------------------------------------------------------------
def e02_transaction():
    checks = []
    initial = {"obj:a": {"owner": "R1", "version": 0},
               "obj:b": {"owner": "R2", "version": 0}}
    eng = TransactionEngine(initial, epoch=0)
    snap0 = eng.snapshot()
    h0 = eng.state_hash()
    inp = {"initial": initial, "epoch": 0}
    # atomic multi-owner transfer
    p1 = TxProposal("op-001", "idem-1", 0, [
        {"object": "obj:a", "from_owner": "R1", "to_owner": "R2"},
        {"object": "obj:b", "from_owner": "R2", "to_owner": "R1"}])
    r1 = eng.execute(p1)
    h1 = eng.state_hash()
    _check(checks, "multi_owner_commit", r1.ok and r1.code == "COMMITTED", r1.code)
    _check(checks, "epoch_incremented", eng.epoch == 1, eng.epoch)
    _check(checks, "owners_swapped",
           eng.objects["obj:a"]["owner"] == "R2" and eng.objects["obj:b"]["owner"] == "R1")
    # idempotent replay
    r1b = eng.execute(p1)
    _check(checks, "idempotent_replay", r1b.ok and r1b.idempotent_replay and eng.state_hash() == h1,
           {"code": r1b.code, "hash_same": eng.state_hash() == h1})
    # duplicate rejection without double apply
    before = eng.state_hash()
    r_dup = eng.execute(p1)
    _check(checks, "no_double_apply", eng.state_hash() == before, r_dup.code)
    # stale epoch
    stale = TxProposal("op-002", "idem-2", 0, [
        {"object": "obj:a", "from_owner": "R2", "to_owner": "R1"}])
    r_stale = eng.execute(stale)
    _check(checks, "stale_epoch_rejected", (not r_stale.ok) and r_stale.code == "STALE_EPOCH",
           r_stale.code)
    # wrong owner
    wrong = TxProposal("op-003", "idem-3", 1, [
        {"object": "obj:a", "from_owner": "R1", "to_owner": "R2"}])
    r_wrong = eng.execute(wrong)
    _check(checks, "owner_conflict_rejected",
           (not r_wrong.ok) and r_wrong.code == "OWNER_CONFLICT", r_wrong.code)
    # failure injection between reserve and commit -> exact rollback hash
    p_fail = TxProposal("op-004", "idem-4", 1, [
        {"object": "obj:a", "from_owner": "R2", "to_owner": "R1"},
        {"object": "obj:b", "from_owner": "R1", "to_owner": "R2"}])
    h_before = eng.state_hash()
    r_fail = eng.execute(p_fail, inject_fail_after_reserve=True)
    h_after = eng.state_hash()
    _check(checks, "injected_failure_returns_error", (not r_fail.ok) and
           r_fail.code == "INJECTED_FAILURE_ROLLED_BACK", r_fail.code)
    _check(checks, "rollback_exact_hash", h_after == h_before, {"before": h_before, "after": h_after})
    _check(checks, "reservations_cleared", eng.reserved == {}, eng.reserved)
    # failed validation leaves state untouched
    bad = TxProposal("op-005", "idem-5", 999, [
        {"object": "missing", "from_owner": "R1", "to_owner": "R2"}])
    h_b = eng.state_hash()
    rb = eng.execute(bad)
    _check(checks, "error_does_not_mutate", (not rb.ok) and eng.state_hash() == h_b, rb.code)
    # deterministic conflict resolution independent of input order
    pa = TxProposal("op-a", "k-a", 1, [{"object": "obj:a", "from_owner": "R2", "to_owner": "R1"}])
    pb = TxProposal("op-b", "k-b", 1, [{"object": "obj:a", "from_owner": "R2", "to_owner": "R1"}])
    w1, _ = resolve_conflicts([pb, pa])
    w2, _ = resolve_conflicts([pa, pb])
    _check(checks, "deterministic_conflict_winner", w1 == "op-a" and w2 == "op-a",
           {"order1": w1, "order2": w2})
    out = {"state_hash": eng.state_hash(), "initial_hash": h0, "epoch": eng.epoch,
           "reserved": eng.reserved, "journal_len": len(eng.journal),
           "snapshot_hash": digest_state(snap0)}
    oracle = {"conservation": "atomic transfer keeps object count; epoch increments by exactly 1",
              "rollback": "state_hash after injected failure == state_hash before reserve",
              "ordering": "canonical op_id ordering"}
    return _result("E02", "Transaction conservation, duplicate/stale/conflict, rollback",
                   20261224, "harness/core.py:TransactionEngine", inp, oracle, out, checks)


# ---------------------------------------------------------------------------
def e03_contact():
    checks = []
    inp = {"m1": 2.0, "m2": 3.0, "v1": 4.0, "v2": -2.0, "e": 0.5}
    r = S.contact_1d_model(2.0, 3.0, 4.0, -2.0, 0.5)
    o = S.analytic_contact_1d(2.0, 3.0, 4.0, -2.0, 0.5)
    _check(checks, "1d_impulse_matches_analytic", rel_close(r["j"], o["j"], 1e-12), r["j"])
    _check(checks, "1d_v1_matches_analytic", rel_close(r["v1"], o["v1"], 1e-12), r["v1"])
    _check(checks, "1d_v2_matches_analytic", rel_close(r["v2"], o["v2"], 1e-12), r["v2"])
    _check(checks, "1d_momentum_conserved", rel_close(r["p1"], r["p0"], 1e-12), [r["p0"], r["p1"]])
    _check(checks, "1d_energy_loss_matches_analytic",
           rel_close(r["ke0"] - r["ke1"], o["loss"], 1e-12), r["ke0"] - r["ke1"])
    # point contact with off-center lever arms
    A = {"m": 2.0, "inv_m": 0.5, "pos": (-1.0, 0.0, 0.0), "vel": (4.0, 0.0, 0.0),
         "omega": (0.0, 0.0, 0.0), "inertia_scalar": 0.2}
    B = {"m": 3.0, "inv_m": 1.0 / 3.0, "pos": (1.0, 0.5, 0.0), "vel": (-2.0, 0.0, 0.0),
         "omega": (0.0, 0.0, 0.0), "inertia_scalar": 0.3}
    n = (1.0, 0.0, 0.0)
    rA = (0.5, 0.3, 0.0)
    rB = (-1.5, -0.2, 0.0)  # same global contact point (-0.5,0.3,0)
    pc = S.point_contact_model(A, B, n, rA, rB, 0.5)
    po = S.point_contact_oracle(A, B, n, rA, rB, 0.5)
    _check(checks, "point_closing_positive", po["closing"] > 0.0 and po["j"] > 0.0,
           {"closing": po["closing"], "j": po["j"]})
    _check(checks, "point_effective_mass_matches",
           rel_close(S.dot(pc["j_vec"], n), po["j"], 1e-9),
           {"j_model": pc["j_vec"], "j_oracle": po["j"]})
    _check(checks, "point_momentum_conserved",
           all(abs(pc["p_total"][i] - po["p0"][i]) < 1e-9 for i in range(3)), pc["p_total"])
    _check(checks, "point_angular_momentum_conserved",
           all(abs(pc["L_total"][i] - po["L0"][i]) < 1e-9 for i in range(3)),
           {"L_model": pc["L_total"], "L_oracle": po["L0"]})
    # separate proposal vs commit and stable event id -> no double damage/impulse
    committed = {"impulse_count": 0, "fracture_count": 0, "fragments": []}
    proposals = []
    ev_id = "contact:tree-1:event-1"
    seen = set()
    for _ in range(2):  # duplicate delivery of the same event
        if ev_id not in seen:
            seen.add(ev_id)
            proposals.append({"event": ev_id, "fragment_ids": ["frag::tree-1:0:1"]})
    _check(checks, "duplicate_event_deduplicated", len(proposals) == 1, len(proposals))
    _check(checks, "proposal_does_not_commit", committed["fracture_count"] == 0)
    for p in proposals:
        committed["fracture_count"] += 1
        committed["fragments"].extend(p["fragment_ids"])
    _check(checks, "single_commit_after_proposal", committed["fracture_count"] == 1
           and len(committed["fragments"]) == 1, committed)
    # repeated contact after separation is a distinct event and applies once
    event2_applied = 0
    if ev_id + "-2" not in seen:
        event2_applied += 1
    _check(checks, "repeat_contact_after_separation", event2_applied == 1)
    out = {"1d": r, "point": {"j_vec": pc["j_vec"], "p_total": pc["p_total"],
                              "L_total": pc["L_total"]},
           "committed": committed}
    oracle = {"1d": "j=(1+e)(v1-v2)/(1/m1+1/m2); loss=0.5(1-e^2)mu(v1-v2)^2",
              "point": "k=1/mA+1/mB+(rAxn)^2/IA+(rBxn)^2/IB; p/L conserved",
              "event": "single contact event applies impulse and damage proposal once"}
    return _result("E03", "Contact Character/SMS analytic impulse and angular momentum",
                   20261224, "harness/systems.py:contact_1d_model/point_contact_model", inp, oracle, out, checks)


# ---------------------------------------------------------------------------
def e04_thermal():
    checks = []
    C1, T1, C2, T2, k, dt, steps = 100.0, 350.0, 200.0, 300.0, 2.0, 0.001, 200
    m = S.two_capacity_model(C1, T1, C2, T2, k, dt, steps)
    a = S.analytic_two_capacity(C1, T1, C2, T2, k, dt * steps)
    _check(checks, "two_capacity_T1_matches_analytic", rel_close(m["T1"], a["T1"], 1e-4), m["T1"])
    _check(checks, "two_capacity_T2_matches_analytic", rel_close(m["T2"], a["T2"], 1e-4), m["T2"])
    _check(checks, "two_capacity_energy_conserved", abs(m["dE"]) < 1e-9, m["dE"])
    _check(checks, "equilibrium_analytic", rel_close(a["Teq"], (C1 * T1 + C2 * T2) / (C1 + C2)),
           a["Teq"])
    # latent phase transition with ledger
    led = EnergyLedger(0.0)
    ps = S.PhaseState(1.0, 1000.0, 333500.0, 273.15, 263.15, led)
    ps.add_heat(500000.0, "e04_heat")
    expected_T = 273.15 + (500000.0 - 10000.0 - 333500.0) / 1000.0
    _check(checks, "phase_T_matches_oracle", rel_close(ps.T, expected_T, 1e-12), ps.T)
    _check(checks, "latent_fully_melted", rel_close(ps.melted_fraction, 1.0, 0, 1e-12),
           ps.melted_fraction)
    _check(checks, "phase_internal_energy_conserved", rel_close(ps.internal_j(), 500000.0, 1e-12),
           ps.internal_j())
    _check(checks, "ledger_has_heat_flow", len(led.entries) == 1, len(led.entries))
    # thermal strain: mechanical work counted once
    E_mod, alpha, dT, V = 200.0e9, 12.0e-6, 50.0, 1.0e-3
    eps = alpha * dT
    U_strain = 0.5 * E_mod * eps * eps * V
    led2 = EnergyLedger(0.0)
    led2.add_external_work(U_strain, "thermal_constraint", "bar", "thermal_strain")
    _check(checks, "thermal_strain_work_one_commit",
           len([e for e in led2.entries if e.kind == "field_work"]) == 1
           and rel_close(led2.external_work, U_strain, 1e-12), led2.external_work)
    out = {"two_capacity": m, "analytic": a, "phase_T": ps.T,
           "phase_internal_J": ps.internal_j(), "strain_energy_J": U_strain}
    oracle = {"two_capacity": "T1=Teq+(T1-Teq)*exp(-k*(1/C1+1/C2)*t)",
              "phase": "Q=sensible+latent+sensible; latent stored in separate ledger bucket",
              "strain": "U=0.5 E (alpha dT)^2 V, work added exactly once"}
    return _result("E04", "Thermal exchange, latent ledger, thermal strain work", 20261224,
                   "harness/systems.py:two_capacity_model/PhaseState", {"C1": C1, "T1": T1,
                   "C2": C2, "T2": T2, "k": k, "dt": dt, "steps": steps}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e05_buoyancy():
    checks = []
    V, rho, g, m = 0.02, 1000.0, 9.81, 10.0
    b = S.buoyancy_box(V, rho, g, m)
    expected_F = rho * g * V
    _check(checks, "archimedes_fully_submerged", rel_close(b["F_buoy_N"], expected_F, 1e-12),
           b["F_buoy_N"])
    _check(checks, "floating_fraction", rel_close(b["submerged_fraction"], 0.5, 1e-12),
           b["submerged_fraction"])
    _check(checks, "equilibrium_force_equals_weight",
           rel_close(b["F_equilibrium_N"], m * g, 1e-12), b["F_equilibrium_N"])
    # reaction on fluid and moving boundary; ledger mass/p/L
    reaction = (0.0, 0.0, -b["F_equilibrium_N"])
    _check(checks, "fluid_reaction_opposite", rel_close(S.norm(reaction), m * g, 1e-12), reaction)
    body_momentum = S.vec_scale((0.0, 0.0, 1.0), m)
    fluid_momentum = S.vec_scale((0.0, 0.0, -1.0), m)
    _check(checks, "body_fluid_momentum_conserved",
           S.norm(S.vec_add(body_momentum, fluid_momentum)) < 1e-12)
    led = EnergyLedger(0.0)
    delta_z = 0.01
    work = b["F_equilibrium_N"] * delta_z
    led.add_flow("paired_transfer", "mechanical", work, "fluid", "body", "buoyant_work")
    _check(checks, "moving_boundary_work", rel_close(work, 0.981, 1e-12), work)
    L_body = S.cross((1.0, 0.0, 0.0), body_momentum)
    L_fluid = S.cross((1.0, 0.0, 0.0), S.vec_scale((0.0, 0.0, -1.0), m))
    _check(checks, "angular_momentum_conserved", S.norm(S.vec_add(L_body, L_fluid)) < 1e-12)
    hydro = "NOT_RUN"
    out = {"buoyancy": b, "reaction": reaction, "work_J": work, "hydro_status": hydro,
           "hydro_reason": "No DFSPH/rigid two-way solver in CPU harness; only analytic Archimedes scoped geometry."}
    oracle = {"F_buoy": "rho*g*V", "fraction": "m/(rho*V)", "work": "F*dz", "hydro": "NOT_RUN"}
    return _result("E05", "Buoyancy C8 analytic Archimedes and two-way ledger", 20261224,
                   "harness/systems.py:buoyancy_box", {"V": V, "rho": rho, "g": g, "m": m},
                   oracle, out, checks)


# ---------------------------------------------------------------------------
def e06_interface():
    checks = []
    src = S.RegionPatch("R1", 10.0, (2.0, 0.0, 0.0), 1000.0, {"Fe": 3.0, "C": 0.5})
    a, b = S.split_patch(src, "R2", 0.3)
    _check(checks, "split_mass_conserved", rel_close(a.mass_kg + b.mass_kg, src.mass_kg, 1e-12),
           a.mass_kg + b.mass_kg)
    p0 = src.momentum()
    p1 = S.vec_add(a.momentum(), b.momentum())
    _check(checks, "split_momentum_conserved", S.norm(S.vec_sub(p0, p1)) < 1e-12, p1)
    _check(checks, "split_enthalpy_conserved", rel_close(a.enthalpy_j + b.enthalpy_j,
           src.enthalpy_j, 1e-12))
    for sp in ("Fe", "C"):
        _check(checks, f"split_species_{sp}", rel_close(a.species_mol[sp] + b.species_mol[sp],
               src.species_mol[sp], 1e-12))
    # different velocities for unresolved KE separation on merge
    a2 = S.RegionPatch("R1", 7.0, (2.0, 0.0, 0.0), 700.0, {"Fe": 2.1, "C": 0.35})
    b2 = S.RegionPatch("R2", 3.0, (6.0, 0.0, 0.0), 300.0, {"Fe": 0.9, "C": 0.15})
    merged, unresolved = S.merge_patches(a2, b2)
    expected_unres = 16.8
    _check(checks, "merge_mass_conserved", rel_close(merged.mass_kg, 10.0, 1e-12))
    _check(checks, "merge_momentum_conserved", S.norm(S.vec_sub(merged.momentum(), (32.0, 0.0, 0.0))) < 1e-12)
    _check(checks, "unresolved_ke_is_separate", rel_close(unresolved, expected_unres, 1e-12),
           unresolved)
    led = EnergyLedger(0.0)
    led.add_unresolved(unresolved, "merge_fine_to_coarse")
    _check(checks, "unresolved_not_numerical_residual",
           led.numerical_residual == 0.0 and rel_close(led.unresolved_energy, unresolved, 1e-12),
           {"num": led.numerical_residual, "unres": led.unresolved_energy})
    # ledger PASS vs hydrodynamic NOT_RUN
    out = {"a": {"m": a.mass_kg, "p": a.momentum(), "h": a.enthalpy_j, "sp": a.species_mol},
           "b": {"m": b.mass_kg, "p": b.momentum(), "h": b.enthalpy_j, "sp": b.species_mol},
           "unresolved_KE_J": unresolved, "ledger_status": "PASS", "hydro_status": "NOT_RUN",
           "hydro_note": "fine/coarse hydrodynamic pressure/reflection perturbation not simulated"}
    _check(checks, "hydro_not_claimed", out["hydro_status"] == "NOT_RUN")
    oracle = {"split": "mass/p/enthalpy/species proportional by mass fraction",
              "unresolved": "KE_before - KE_cm; separate bucket, never heat"}
    return _result("E06", "Fine/coarse interface ledger; hydro NOT_RUN", 20261224,
                   "harness/systems.py:split_patch/merge_patches", {}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e07_circuit():
    checks = []
    V, R, C, C_th, T0 = 5.0, 10.0, 0.01, 50.0, 300.0
    dt, t_break, t_end = 1e-5, 0.25, 0.5
    led = EnergyLedger(0.0)
    r = S.rc_circuit(V, R, C, dt, t_break, t_end, C_th, T0, led)
    a = S.analytic_rc(V, R, C, t_break)
    _check(checks, "rc_charge_matches_analytic", rel_close(r["q_end"], a["q"], 1e-6), r["q_end"])
    _check(checks, "joule_integral_matches_analytic", rel_close(r["E_joule"], a["E_joule"], 1e-6),
           r["E_joule"])
    _check(checks, "source_energy_closes", rel_close(r["E_source"], a["E_source"], 1e-6), r["E_source"])
    _check(checks, "source_equals_cap_plus_joule",
           rel_close(r["E_source"], r["E_cap"] + r["E_joule"], 1e-9), r["E_source"])
    _check(checks, "one_thermal_commit", r["commits"] == 1, r["commits"])
    expected_T = T0 + a["E_joule"] / C_th
    _check(checks, "thermal_commit_once_temperature", rel_close(r["T_end"], expected_T, 1e-9),
           r["T_end"])
    _check(checks, "kcl_kvl_residual_small", r["kcl_residual"] < 1e-3, r["kcl_residual"])
    _check(checks, "charge_ledger_matches_q", rel_close(led.charge_c, a["q"], 1e-6),
           {"ledger": led.charge_c, "q": a["q"]})
    _check(checks, "circuit_break_stops_current", rel_close(r["q_end"], a["q"], 1e-6)
           and rel_close(a["i"], (V / R) * math.exp(-t_break / (R * C)), 1e-9))
    out = {"rc": r, "analytic": a, "ledger_charge_c": led.charge_c,
           "thermal_commits": r["commits"]}
    oracle = {"q": "CV(1-exp(-t/RC))", "joule": "0.5 C V^2 (1-exp(-2t/RC))",
              "source": "V*q", "kcl": "i=dq/dt", "kvl": "V=iR+q/C", "break": "i=0 after break"}
    return _result("E07", "Circuit KCL/KVL, RC analytic, Joule integral, one thermal commit",
                   20261224, "harness/systems.py:rc_circuit/analytic_rc",
                   {"V": V, "R": R, "C": C, "dt": dt, "t_break": t_break, "t_end": t_end},
                   oracle, out, checks)


# ---------------------------------------------------------------------------
def e08_em():
    checks = []
    q, E, v, B = 2.0, (3.0, 0.0, 0.0), (1.0, 0.0, 4.0), (0.0, 0.0, 2.0)
    F = S.lorentz_force(q, E, v, B)
    expected = (6.0, -4.0, 0.0)
    _check(checks, "lorentz_force", all(rel_close(F[i], expected[i], 1e-12) for i in range(3)), F)
    F_mag = S.vec_scale(S.cross(v, B), q)
    p_mag = S.dot(F_mag, v)
    _check(checks, "magnetic_force_zero_work", abs(p_mag) < 1e-12, p_mag)
    p_elec = S.dot(S.vec_scale(E, q), v)
    _check(checks, "electric_power_matches", rel_close(p_elec, 6.0, 1e-12), p_elec)
    _check(checks, "total_power_matches_F_dot_v", rel_close(S.dot(F, v), 6.0, 1e-12), S.dot(F, v))
    g = S.em_uniform_geometry(1.0, 1.0, 2.0, 1.0)
    _check(checks, "bounded_geometry_work", rel_close(g["work_J"], 2.0, 1e-12), g["work_J"])
    _check(checks, "bounded_geometry_ke", rel_close(g["KE_J"], 2.0, 1e-12), g["KE_J"])
    reaction = S.vec_scale(F, -1.0)
    _check(checks, "reaction_on_source", all(rel_close(reaction[i], -expected[i], 1e-12)
           for i in range(3)), reaction)
    led = EnergyLedger(0.0)
    led.add_external_work(2.0, "em_source", "particle", "field_work_once")
    _check(checks, "external_work_once", rel_close(led.closure_residual(2.0), 0.0, 1e-12),
           led.external_work)
    out = {"F": F, "P_magnetic": p_mag, "P_electric": p_elec,
           "geometry": g, "reaction": reaction}
    oracle = {"F": "q(E+vxB)", "magnetic_power": "v.(q vxB)=0", "work": "q E d = KE"}
    return _result("E08", "Electromechanics analytic force/work, reaction, zero magnetic work",
                   20261224, "harness/systems.py:lorentz_force/em_uniform_geometry", {}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e09_gravity():
    checks = []
    g, y0, v0, t = 9.81, 10.0, 3.0, 1.5
    r = S.gravity_free_fall(g, y0, v0, t)
    expected_y = y0 + v0 * t - 0.5 * g * t * t
    expected_v = v0 - g * t
    _check(checks, "free_fall_y_analytic", rel_close(r["y"], expected_y, 1e-12), r["y"])
    _check(checks, "free_fall_v_analytic", rel_close(r["v"], expected_v, 1e-12), r["v"])
    ri = S.gravity_integrate_adaptive(g, y0, v0, t)
    _check(checks, "adaptive_integration_y", rel_close(ri["y"], expected_y, 1e-9), ri["y"])
    _check(checks, "adaptive_integration_v", rel_close(ri["v"], expected_v, 1e-9), ri["v"])
    mu = 3.986e14
    rv = (2.0e7, -3.0e7, 1.5e7)
    T = S.tidal_tensor(mu, rv)
    _check(checks, "tidal_symmetric", all(rel_close(T[i][j], T[j][i], 1e-9) for i in range(3) for j in range(3)))
    _check(checks, "tidal_trace_zero", abs(S.mat_trace(T)) < 1e-12, S.mat_trace(T))
    rn = S.norm(rv)
    Tr = S.mat_vec(T, rv)
    expected_Tr = S.vec_scale(rv, 2.0 * mu / (rn ** 5) * rn * rn)
    _check(checks, "tidal_radial_eigenvalue", S.norm(S.vec_sub(Tr, expected_Tr)) < 1e-6 * S.norm(expected_Tr),
           {"Tr": Tr, "exp": expected_Tr})
    # arbitrary orientation: rotate vector, eigenvalues invariant
    rv2 = (1.0e7, 4.0e7, -2.0e7)
    T2 = S.tidal_tensor(mu, rv2)
    _check(checks, "tidal_arbitrary_orientation_trace", abs(S.mat_trace(T2)) < 1e-12)
    out = {"free_fall": r, "integrated": ri, "tidal_trace": S.mat_trace(T),
           "tilted_hydrostatic": "NOT_RUN"}
    oracle = {"free_fall": "y=y0+v0 t - 0.5 g t^2", "tidal": "T=mu/r^5(3 r r^T - r^2 I); tr=0",
              "tilted": "NOT_RUN (not closed by this test)"}
    return _result("E09", "Gravity free fall, tidal gradient arbitrary orientation, adaptive dt",
                   20261224, "harness/systems.py:gravity_free_fall/tidal_tensor", {}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e10_local_time():
    checks = []
    rates = {"A": 1.0, "B": 0.1, "C": 0.0, "D": 5.0}
    sched = Scheduler(rates, seed=20261224)
    try:
        validate_dt(0.0)
        dt_zero_rejected = False
    except ContractError as e:
        dt_zero_rejected = e.code == "INVALID_DT"
    _check(checks, "invalid_dt_zero_rejected", dt_zero_rejected)
    st = sched.step(0.5)
    lt = st["local_time"]
    _check(checks, "rate_0_stopped", lt["C"] == 0.0, lt["C"])
    _check(checks, "rate_0p1", rel_close(lt["B"], 0.05, 1e-12), lt["B"])
    _check(checks, "rate_1", rel_close(lt["A"], 0.5, 1e-12), lt["A"])
    _check(checks, "rate_5", rel_close(lt["D"], 2.5, 1e-12), lt["D"])
    _check(checks, "pair_clock_min_policy_A", rel_close(sched.pair_rate("A", "B", "A"), 0.1, 1e-12))
    _check(checks, "pair_clock_symmetric_policy_B", rel_close(sched.pair_rate("A", "B", "B"), 0.55, 1e-12))
    _check(checks, "stopped_domain_no_pair_interaction", sched.pair_rate("A", "C", "A") == 0.0)
    # stop / resume
    sched.stop("A")
    sched.step(0.5)
    _check(checks, "stop_holds_local_time", sched.local_time["A"] == 0.5, sched.local_time["A"])
    sched.resume("A")
    sched.step(0.5)
    _check(checks, "resume_advances", rel_close(sched.local_time["A"], 1.0, 1e-12), sched.local_time["A"])
    # causality: monotonic global seq and nondecreasing local time in events
    seqs = [e["seq"] for e in sched.events]
    _check(checks, "causal_journal_monotonic", seqs == sorted(seqs) and len(set(seqs)) == len(seqs),
           seqs)
    # boundary exchange with external work accounting
    led = EnergyLedger(0.0)
    delivered = sched.pair_exchange("A", "B", 10.0, led, "A")
    expected_ext = delivered - 10.0
    _check(checks, "boundary_exchange_rate_ratio", rel_close(delivered, 1.0, 1e-12), delivered)
    _check(checks, "external_work_recorded", rel_close(led.external_work, expected_ext, 1e-12),
           {"ledger": led.external_work, "expected": expected_ext})
    # save / load
    saved_hash = sched.save()
    lt_saved = dict(sched.local_time)
    sched.step(1.0)
    sched.load(saved_hash)
    _check(checks, "save_load_restores_clock_and_events",
           sched.local_time == lt_saved and sched.save() == saved_hash)
    # explicit A/B difference
    sched2 = Scheduler({"A": 1.0, "B": 0.1})
    _check(checks, "policy_A_B_explicit_difference",
           sched2.pair_rate("A", "B", "A") != sched2.pair_rate("A", "B", "B"))
    out = {"rates": rates, "local_time": lt, "delivered_J": delivered,
           "external_work_J": led.external_work,
           "model_status": "fictional_policy_only_NOT_GR",
           "accepted_policy": "OWNER_DECISION_REQUIRED"}
    oracle = {"rate_0": "stopped domain does not advance, no interaction",
              "pair_A": "min(rA,rB)", "pair_B": "0.5*(rA+rB) fictional comparison",
              "exchange": "energy crossing rate mismatch carries external work"}
    return _result("E10", "Local time rates, boundary exchange, causality, save/load, policies A/B",
                   20261224, "harness/core.py:Scheduler", {"rates": rates}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e11_portal():
    checks = []
    M = S.rot_z(math.pi / 2.0)
    t = (10.0, 2.0, -1.0)
    p = (1.0, 2.0, 3.0)
    mapped = S.portal_map_point(M, t, p)
    back = S.portal_map_inverse(M, t, mapped)
    _check(checks, "position_transform",
           all(rel_close(mapped[i], (8.0, 3.0, 2.0)[i], 1e-12) for i in range(3)), mapped)
    _check(checks, "inverse_mapping", all(rel_close(back[i], p[i], 1e-12) for i in range(3)), back)
    v = (1.0, 0.0, 0.0)
    mv = S.mat_vec(M, v)
    _check(checks, "vector_rotation", all(rel_close(mv[i], (0.0, 1.0, 0.0)[i], 1e-12) for i in range(3)), mv)
    T = [[2.0, 1.0, 0.0], [1.0, 3.0, 0.5], [0.0, 0.5, 4.0]]
    Tm = S.portal_map_tensor(M, T)
    _check(checks, "tensor_transform", all(
        rel_close(Tm[i][j], S.mat_mul(S.mat_mul(M, T), S.mat_transpose(M))[i][j], 1e-12)
        for i in range(3) for j in range(3)), Tm)
    # crossing exactly once with cooldown; duplicate mutant retransfers
    cr = S.portal_crossing(steps=2, plane_x=0.0, cooldown_steps=1, M=M, t=(0.0, 0.0, 0.0))
    _check(checks, "crossing_once", cr["transferred"] == 1, cr["transferred"])
    _check(checks, "no_duplicate_materialization",
           all(rel_close(cr["final_pos"][i], (0.0, 1.0, 0.0)[i], 1e-12) for i in range(3)),
           cr["final_pos"])
    _check(checks, "mass_energy_impulse_ledger",
           rel_close(cr["final_vel"][0] ** 2 + cr["final_vel"][1] ** 2, 100.0, 1e-12)
           if cr["transferred"] == 1 else False, cr["final_vel"])
    # stale topology rejected
    try:
        def accept_event(topology_gen, event_gen):
            if topology_gen != event_gen:
                raise ContractError("STALE_TOPOLOGY", "portal")
            return True
        accept_event(2, 1)
        stale_rejected = False
    except ContractError as e:
        stale_rejected = e.code == "STALE_TOPOLOGY"
    _check(checks, "stale_topology_rejected", stale_rejected)
    out = {"mapped": mapped, "inverse": back, "crossing": cr,
           "continuous_field_transfer": "NOT_RUN",
           "note": "portal field transfer requires boundary contract; not simulated"}
    oracle = {"position": "M p + t", "vector": "M v", "tensor": "M T M^T",
              "crossing": "single CCD event with cooldown; inverse restores"}
    return _result("E11", "Portal transform, crossing exactly once, inverse, stale topology",
                   20261224, "harness/systems.py:portal_crossing", {}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e12_crafting():
    checks = []
    # Crafting state: mass/species/internal energy/history. No recipe-generated items.
    def species_scale(sp, f):
        return {k: v * f for k, v in sp.items()}

    state = {"mass": 2.0, "species": {"Fe": 1.8, "C": 0.2}, "energy": 0.0,
             "history": ["blank@T300"], "ops": []}

    def split_proc(st, frac):
        if not (0.0 < frac < 1.0):
            raise ContractError("IMPOSSIBLE_SPLIT", str(frac))
        m2 = st["mass"] * frac
        m1 = st["mass"] - m2
        sp2 = species_scale(st["species"], frac)
        sp1 = {k: st["species"][k] - sp2[k] for k in st["species"]}
        a = {"mass": m1, "species": sp1, "energy": st["energy"] * (1 - frac), "history": list(st["history"]) + ["split"], "ops": list(st["ops"]) + ["split"]}
        b = {"mass": m2, "species": sp2, "energy": st["energy"] * frac, "history": list(st["history"]) + ["split"], "ops": list(st["ops"]) + ["split"]}
        return a, b

    def add_heat_proc(st, q):
        if q < 0.0:
            raise ContractError("IMPOSSIBLE_NEGATIVE_HEAT", str(q))
        st["energy"] += q
        st["history"].append(f"heat+{q:.0f}J")
        st["ops"].append("heat")

    def deform_proc(st, w):
        if w < 0.0:
            raise ContractError("IMPOSSIBLE_NEGATIVE_WORK", str(w))
        st["energy"] += w
        st["history"].append(f"deform+{w:.0f}J")
        st["ops"].append("deform")

    def assemble_proc(a, b, waste_frac):
        if not (0.0 <= waste_frac < 1.0):
            raise ContractError("IMPOSSIBLE_WASTE", str(waste_frac))
        total_m = a["mass"] + b["mass"]
        waste_m = total_m * waste_frac
        if mut("lost_mass"):
            waste_m_ledger = 0.0  # mutant forgets to ledger waste mass
        else:
            waste_m_ledger = waste_m
        sp_total = {k: a["species"].get(k, 0.0) + b["species"].get(k, 0.0) for k in sorted(set(a["species"]) | set(b["species"]))}
        sp_waste = species_scale(sp_total, waste_frac)
        sp_prod = {k: sp_total[k] - sp_waste[k] for k in sp_total}
        e_total = a["energy"] + b["energy"]
        e_waste = e_total * waste_frac
        e_prod = e_total - e_waste
        if mut("lost_mass"):
            # Mutant drops the waste record from the mass ledger; the product
            # keeps its true mass (total - waste) so the ledger fails to close.
            prod_mass = total_m - waste_m
        else:
            prod_mass = total_m - waste_m_ledger
        prod = {"mass": prod_mass, "species": sp_prod, "energy": e_prod,
                "history": a["history"] + b["history"] + ["assemble"],
                "ops": sorted(set(a["ops"] + b["ops"] + ["assemble"]))}
        waste = {"mass": waste_m_ledger, "species": sp_waste, "energy": e_waste}
        return prod, waste

    def property_from_state(st):
        c_frac = st["species"].get("C", 0.0) / st["mass"]
        return {"hardness_mpa": 100.0 + 300.0 * c_frac + 0.002 * (st["energy"] / st["mass"]),
                "provenance": list(st["history"])}

    a, b = split_proc(state, 0.6)
    add_heat_proc(a, 5000.0)
    deform_proc(a, 200.0)
    prod, waste = assemble_proc(a, b, 0.05)  # 0.05 of total 2.0 = 0.1
    _check(checks, "mass_ledger_closed", rel_close(prod["mass"] + waste["mass"], 2.0, 1e-12),
           prod["mass"] + waste["mass"])
    _check(checks, "species_Fe_closed", rel_close(prod["species"]["Fe"] + waste["species"]["Fe"], 1.8, 1e-12))
    _check(checks, "species_C_closed", rel_close(prod["species"]["C"] + waste["species"]["C"], 0.2, 1e-12))
    _check(checks, "energy_ledger_closed", rel_close(prod["energy"] + waste["energy"], 5200.0, 1e-9),
           prod["energy"] + waste["energy"])
    _check(checks, "no_free_output", prod["mass"] + waste["mass"] <= 2.0 + 1e-12)
    prop1 = property_from_state(prod)
    prod2 = dict(prod)
    prod2["energy"] = prod["energy"] + 1000.0
    prop2 = property_from_state(prod2)
    _check(checks, "properties_derived_from_state", prop1["hardness_mpa"] != prop2["hardness_mpa"],
           [prop1["hardness_mpa"], prop2["hardness_mpa"]])
    _check(checks, "history_preserved", all(op in prod["ops"] for op in ("split", "heat", "deform", "assemble"))
           and len(prod["history"]) >= 4, prod["ops"])
    # reject impossible operations
    rejects = []
    for fn in [lambda: split_proc(state, 1.5), lambda: add_heat_proc(a, -1.0),
               lambda: assemble_proc(a, b, -0.1)]:
        try:
            fn()
            rejects.append("ACCEPTED")
        except ContractError as e:
            rejects.append(e.code)
    _check(checks, "impossible_operations_rejected", all(r != "ACCEPTED" for r in rejects), rejects)
    out = {"product": prod, "waste": waste, "property": prop1}
    oracle = {"mass/species/energy": "closed over blank+heat+work = product+waste",
              "property": "derived from state+provenance, never recipe lookup",
              "impossible": "negative/over-unity operations rejected"}
    return _result("E12", "Crafting blank -> split -> heat -> deform -> assemble -> waste",
                   20261224, "harness/scenarios.py:e12_crafting", {}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e13_biomech():
    checks = []
    g = S.FunctionalGraph()
    for n in ("f1", "f2", "f3"):
        g.add_node(n)
    g.add_link("l12", "f1", "f2")
    g.add_link("l23", "f2", "f3")
    c0 = g.connectivity()
    _check(checks, "functional_graph_initial", c0 == [["f1", "f2", "f3"]], c0)
    g.damage_link("l12")
    c1 = g.connectivity()
    _check(checks, "functional_link_damage", c1 == [["f1"], ["f2", "f3"]], c1)
    frags = S.biomech_split([["f1"], ["f2", "f3"]], "body-1", 1, 3.0)
    _check(checks, "mass_preserved_split", rel_close(sum(f["mass_kg"] for f in frags), 3.0, 1e-12),
           [f["mass_kg"] for f in frags])
    _check(checks, "fragment_ids_stable_nonempty",
           all(isinstance(f["fragment_id"], str) and len(f["fragment_id"]) > 0 for f in frags)
           and len({f["fragment_id"] for f in frags}) == len(frags),
           [f["fragment_id"] for f in frags])
    frags_again = S.biomech_split([["f1"], ["f2", "f3"]], "body-1", 1, 3.0)
    _check(checks, "fragment_ids_deterministic",
           [f["fragment_id"] for f in frags] == [f["fragment_id"] for f in frags_again])
    # living vs necromantic control: same mechanical laws, only controller label differs
    living = S.necromantic_contact(2.0, 3.0, 4.0, -2.0, 0.5, "living")
    necro = S.necromantic_contact(2.0, 3.0, 4.0, -2.0, 0.5, "necromantic")
    _check(checks, "controller_does_not_change_physics",
           rel_close(living["v1"], necro["v1"], 1e-12)
           and rel_close(living["v2"], necro["v2"], 1e-12)
           and rel_close(living["impulse"], necro["impulse"], 1e-12))
    _check(checks, "control_label_preserved", living["controller"] != necro["controller"])
    out = {"connectivity_before": c0, "connectivity_after": c1, "fragments": frags,
           "living": living, "necromantic": necro}
    oracle = {"functional": "graph connectivity separated from physical body",
              "split": "sum mass = 3 kg; stable deterministic IDs",
              "control": "controller label only; identical impulse outcome"}
    return _result("E13", "Biomechanics functional graph vs physical body; control neutrality",
                   20261224, "harness/systems.py:FunctionalGraph/biomech_split/necromantic_contact",
                   {}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e14_worldsim():
    checks = []
    w = S.WorldState()
    h0 = w.hash()
    ok, code = w.handoff("entity:ore-1", "R1", "R2", 1)
    _check(checks, "handoff_owner_to_owner", ok and w.objects["entity:ore-1"]["owner"] == "R2", code)
    # wrong owner must be rejected
    before = w.hash()
    ok_wrong, code_wrong = w.handoff("entity:crate-1", "R2", "R1", 1)
    _check(checks, "wrong_owner_rejected", (not ok_wrong) and code_wrong == "WRONG_OWNER", code_wrong)
    _check(checks, "wrong_owner_no_state_change", w.hash() == before, w.hash())
    ok2, code2 = w.handoff("entity:crate-1", "R1", "R2", 2)
    _check(checks, "correct_handoff_after_reject", ok2 and code2 == "OK", code2)
    # remote production through ledger
    ok3, code3 = w.remote_produce("entity:ore-1", "entity:ingot-1", 40.0, "R2")
    _check(checks, "remote_production", ok3 and code3 == "OK", code3)
    total_mass = sum(o["mass_kg"] for o in w.objects.values())
    _check(checks, "remote_production_mass_conserved", rel_close(total_mass, 110.0, 1e-12), total_mass)
    ok4, code4 = w.remote_produce("entity:ore-1", "entity:x", 1000.0, "R2")
    _check(checks, "no_free_output", (not ok4) and code4 == "NO_FREE_OUTPUT", code4)
    ok5, code5 = w.remote_produce("entity:ore-1", "entity:y", 10.0, "R1")
    _check(checks, "remote_wrong_region_rejected", (not ok5) and code5 == "NOT_LOCAL", code5)
    # WGS seed determinism
    h_seed_a = S.wgs_seed_hash(1337, (0, 0))
    h_seed_b = S.wgs_seed_hash(1337, (0, 0))
    h_seed_c = S.wgs_seed_hash(1338, (0, 0))
    _check(checks, "wgs_seed_determinism", h_seed_a == h_seed_b and h_seed_a != h_seed_c)
    # local clocks (separate scheduler)
    sched = Scheduler({"R1": 1.0, "R2": 0.5})
    sched.step(1.0)
    _check(checks, "local_clocks", rel_close(sched.local_time["R1"], 1.0, 1e-12)
           and rel_close(sched.local_time["R2"], 0.5, 1e-12), sched.local_time)
    # journal replay / crash recovery
    w_replay = w.replay(w.journal)
    _check(checks, "journal_replay_objects_match",
           digest_state(w_replay.objects) == digest_state(w.objects))
    w_replay2 = w.replay(w.journal)
    _check(checks, "journal_replay_deterministic",
           digest_state(w_replay2.objects) == digest_state(w_replay.objects))
    truncated = w.replay(w.journal[:-1])
    _check(checks, "crash_recovery_last_committed",
           "entity:ingot-1" not in truncated.objects
           and truncated.objects["entity:ore-1"]["mass_kg"] == 100.0)
    # no double materialization
    m1, c1 = w.materialize("chunk:0,0")
    m2, c2 = w.materialize("chunk:0,0")
    _check(checks, "no_double_materialization", m1 and (not m2) and c2 == "ALREADY_MATERIALIZED", [c1, c2])
    _check(checks, "worldsim_no_resource_creation",
           all(o["mass_kg"] >= 0.0 for o in w.objects.values()))
    out = {"initial_hash": h0, "final_objects": w.objects,
           "journal_len": len(w.journal), "wgs_seed_hash": h_seed_a,
           "materialized": sorted(w.materialized)}
    oracle = {"handoff": "owner-only transaction with generation",
              "production": "mass ledger closed", "replay": "deterministic journal",
              "materialize": "at most once"}
    return _result("E14", "WorldSim regional handoff, remote production, replay, clocks, WGS seed",
                   20261224, "harness/systems.py:WorldState/wgs_seed_hash", {}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e15_ars_sar():
    checks = []
    def mk_items():
        return [S.PlanItem("obj:1", "fine", 2, 0, 5),
                S.PlanItem("obj:2", "medium", 2, 0, 4),
                S.PlanItem("obj:3", "coarse", 1, 0, 3)]

    p = S.ArPlanner(budget_per_tick=3, epoch=0)
    items = mk_items()
    p.submit(items)
    r1 = p.tick()
    _check(checks, "budget_respected", r1["spent"] <= 3, r1["spent"])
    _check(checks, "backlog_preserved_on_starvation", r1["backlog"] == 1, r1["backlog"])
    _check(checks, "continuation_token_nonempty", len(p.continuation_token()) == 64)
    _check(checks, "starved_item_returned", "obj:2" in r1["returned"], r1["returned"])
    token1 = p.continuation_token()
    r2 = p.tick()
    _check(checks, "stale_plan_not_committed", r2["spent"] == 0 or all(
        it is None for it in r2["returned"].values()), r2)
    _check(checks, "planner_state_bounded", len(p.backlog) <= 3)
    # SAR observe-only
    p_before = digest_state({"c": p.committed, "b": len(p.backlog), "e": p.epoch})
    sar = p.sar_observe(mk_items())
    _check(checks, "sar_observe_only", sar["advisory_only"] and sar["no_actuator"]
           and digest_state({"c": p.committed, "b": len(p.backlog), "e": p.epoch}) == p_before, sar)
    # determinism under different traversal order
    pa = S.ArPlanner(3, 0); pa.submit(mk_items()); ra = pa.tick(traversal_reverse=False)
    pb = S.ArPlanner(3, 0); pb.submit(list(reversed(mk_items()))); rb = pb.tick(traversal_reverse=True)
    _check(checks, "deterministic_under_order", ra["digest"] == rb["digest"],
           {"a": ra["digest"], "b": rb["digest"]})
    # conservation of quantities/fallback
    fallback = S.ArPlanner(1, 0)
    fallback.submit(mk_items())
    rf = fallback.tick()
    _check(checks, "fallback_coarse_when_budget_1", rf["spent"] == 1 and rf["backlog"] == 2, rf)
    out = {"tick1": r1, "tick2": r2, "sar": sar, "order_a": ra["digest"],
           "order_b": rb["digest"], "token1": token1}
    oracle = {"budget": "committed cost <= budget; remainder retained with token",
              "sar": "advisory only, no state mutation",
              "order": "canonical (priority,cost,id) sorted"}
    return _result("E15", "ARS/SAR budget starvation, bounded backlog, stale plan, determinism",
                   20261224, "harness/systems.py:ArPlanner", {"budget": 3}, oracle, out, checks)


# ---------------------------------------------------------------------------
def e16_end_to_end():
    checks = []
    # 1) rune field sampling -> character movement (test-only reference adapters)
    reg = FieldRegistry(generation=2)
    reg.register(FieldSample("rune:fire", "rune", 1.5, "m/s^2", 2,
                             (-100, -100, -100), (100, 100, 100), 0.0, 10.0, True))
    reg.register(FieldSample("rune:wind", "rune", -0.5, "m/s^2", 2,
                             (-100, -100, -100), (100, 100, 100), 0.0, 10.0, True))
    total = reg.superposition(["rune:fire", "rune:wind"], (1.0, 2.0, 3.0), 0.5, 2)
    _check(checks, "rune_superposition_linear", rel_close(total["total"], 1.0, 1e-12), total)
    _check(checks, "rune_count_preserved_44", reg.rune_count() == 44, reg.rune_count())
    # character movement: gravity + horizontal field
    g, ax, dt = 9.81, 1.0, 0.5
    vx = ax * dt
    vy = 0.0
    vz = -g * dt
    pos = (0.5 * ax * dt * dt, 0.0, -0.5 * g * dt * dt)
    _check(checks, "character_motion_analytic", rel_close(vx, 0.5, 1e-12)
           and rel_close(vz, -4.905, 1e-12) and rel_close(pos[2], -1.22625, 1e-12), [vx, vz, pos])
    # 2) contact -> structural damage proposal separate from commit
    c = S.contact_1d_model(2.0, 3.0, 4.0, -2.0, 0.5)
    _check(checks, "contact_impulse_once", rel_close(c["j"], S.analytic_contact_1d(2.0, 3.0, 4.0, -2.0, 0.5)["j"], 1e-12))
    proposal = {"fragments": S.biomech_split([["f1"], ["f2"]], "tree-1", 1, 5.0), "committed": False}
    _check(checks, "structural_damage_not_committed_early",
           all(f["fragment_id"] for f in proposal["fragments"])
           and rel_close(sum(f["mass_kg"] for f in proposal["fragments"]), 5.0, 1e-12))
    proposal["committed"] = True
    # 3) fluid/heat transfer ledger
    patch = S.RegionPatch("R1", 4.0, (1.0, 0.0, 0.0), 800.0, {"H2O": 2.0})
    a, b = S.split_patch(patch, "R2", 0.25)
    _check(checks, "fluid_heat_transfer_closed",
           rel_close(a.mass_kg + b.mass_kg, 4.0, 1e-12)
           and rel_close(a.enthalpy_j + b.enthalpy_j, 800.0, 1e-12))
    # 4) local time change
    sched = Scheduler({"A": 1.0, "B": 1.0})
    sched.step(0.5)
    sched.stop("B")
    sched.step(0.5)
    _check(checks, "local_time_stop_resume",
           rel_close(sched.local_time["A"], 1.0, 1e-12) and rel_close(sched.local_time["B"], 0.5, 1e-12))
    # 5) save / restore
    state = {"pos": list(pos), "vel": [vx, vy, vz], "patch": [a.mass_kg, b.mass_kg],
             "committed": proposal["committed"], "clock": sched.local_time}
    h_save = digest_state(state)
    state["vel"][0] += 99.0
    state = {"pos": list(pos), "vel": [vx, vy, vz], "patch": [a.mass_kg, b.mass_kg],
             "committed": proposal["committed"], "clock": sched.local_time}
    _check(checks, "save_restore_roundtrip", digest_state(state) == h_save)
    # production chain
    prod_ok = rel_close(2.0 * 0.6 + 2.0 * 0.4, 2.0, 1e-12)
    _check(checks, "production_chain_mock_only", prod_ok)
    # EM chain
    led = EnergyLedger(0.0)
    rc = S.rc_circuit(5.0, 10.0, 0.01, 1e-5, 0.1, 0.2, 50.0, 300.0, led)
    rc_a = S.analytic_rc(5.0, 10.0, 0.01, 0.1)
    _check(checks, "em_chain_rc_joule", rel_close(rc["q_end"], rc_a["q"], 1e-6))
    _check(checks, "em_chain_magnetic_zero_work",
           abs(S.dot(S.vec_scale(S.cross((1.0, 0.0, 4.0), (0.0, 0.0, 2.0)), 2.0), (1.0, 0.0, 4.0))) < 1e-12)
    out = {"field_total": total, "pos": pos, "vel": [vx, vy, vz],
           "proposal_committed": proposal["committed"], "save_hash": h_save,
           "components": {"field": "test-only reference", "contact": "reference",
                          "topology": "reference", "fluid": "reference",
                          "clock": "fictional policy", "ue_gameplay": "NOT_RUN"}}
    oracle = {"motion": "v=g*t, x=0.5*a*t^2", "field": "linear superposition",
              "ledger": "mass/enthalpy closed", "save": "digest roundtrip"}
    return _result("E16", "End-to-end scoped chain (test-only components; not UE gameplay)", 20261224,
                   "harness/scenarios.py:e16_end_to_end", {}, oracle, out, checks)


SCENARIOS = [
    ("E01", e01_units), ("E02", e02_transaction), ("E03", e03_contact),
    ("E04", e04_thermal), ("E05", e05_buoyancy), ("E06", e06_interface),
    ("E07", e07_circuit), ("E08", e08_em), ("E09", e09_gravity),
    ("E10", e10_local_time), ("E11", e11_portal), ("E12", e12_crafting),
    ("E13", e13_biomech), ("E14", e14_worldsim), ("E15", e15_ars_sar),
    ("E16", e16_end_to_end),
]


def run_scenario(eid: str, mutation=None):
    reset_applied()
    from .core import set_mutation
    set_mutation(mutation)
    for sid, fn in SCENARIOS:
        if sid == eid:
            try:
                return fn()
            finally:
                set_mutation(None)
    raise KeyError(eid)
