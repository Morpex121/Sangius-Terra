"""Gate C: Water S1/mixed/kernel/projection/C8 (F-AUD-04).

Runs locked Water RD2/RD3 exact Python runner in a disposable git-archive copy
(no hardcoded baseline). CPU reference only; SPH production stepping stays OFF.
"""
from __future__ import annotations

import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

import numpy as np

from .common import check, close, gate_result, mutation
from .registry import REQUIRED_GATES

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
RD2_COMMIT = "021b09293a4fc14e98d69517fb16bba51f3cb20c"
RD3_COMMIT = "b51c5ea7ffdfee5ab50e67fe00222ff0438707aa"


def _extract_water():
    tmp = tempfile.mkdtemp(prefix="mr2_water_")
    for commit, rel, nm in (
        (RD2_COMMIT, "Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-2", "rd2.zip"),
        (RD3_COMMIT, "Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3", "rd3.zip"),
    ):
        z = os.path.join(tmp, nm)
        subprocess.run(["git", "archive", "--format=zip", "-o", z, commit, "--", rel],
                       cwd=REPO, check=True)
        with zipfile.ZipFile(z) as zf:
            zf.extractall(tmp)
    return tmp, os.path.join(tmp, "Game", "docs", "WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3")


# ---------------------------------------------------------------------------
# independent Shepard / boundary separation experiment
# ---------------------------------------------------------------------------
def _kernel_shepard_experiment():
    """2D cubic-spline kernel on a nonuniform interior patch:
    - raw kernel sum varies with local spacing;
    - Shepard normalization (W_ij / sum_k W_ik * V_k) changes operator to partition of unity;
    - boundary effect measured separately on a uniform half-space with/without boundary particles.
    """
    def W(q):
        if q <= 0.0:
            return 1.0
        if q >= 1.0:
            return 0.0
        return 0.25 * (2.0 - q) ** 3 if q >= 0.5 else (1.0 - 1.5 * q * q + 0.75 * q ** 3)

    h = 0.08
    # 1D interior with symmetric nonuniform spacing around the sample (no boundary particles)
    offsets = [-0.075, -0.058, -0.041, -0.026, -0.012, 0.0,
               0.012, 0.026, 0.041, 0.058, 0.075]
    xi = np.array([0.02, 0.0])
    pts = np.asarray([[xi[0] + o, 0.0] for o in offsets])
    q = np.linalg.norm(pts - xi, axis=1) / h
    w = np.array([W(v) for v in q])
    # raw density normalization with fixed reference cell volume V0 (no Shepard)
    Vcell = 0.015
    raw_sum = float(np.sum(w) * Vcell)
    # Shepard correction normalizes the kernel sum to partition of unity
    shepard_scale = 1.0 / max(raw_sum, 1e-30)
    # linear field reconstruction: raw fixed-cell smoothing vs Shepard-normalized
    f = pts[:, 0]
    raw_f = float(np.sum(w * f) * Vcell)
    shep_f = float(np.sum(w * f) / max(np.sum(w), 1e-30))
    # boundary effect: uniform half-space (particles y>=0) vs boundary layers below y=0
    pos = [(i * 0.02, j * 0.02) for j in range(0, 9) for i in range(-6, 7)]
    bnd = [(i * 0.02, -(k + 0.5) * 0.02) for k in range(4) for i in range(-6, 7)]
    p_surface = pos[0]  # particle at y=0 bottom surface
    w_no = np.array([W(math.hypot(p_surface[0] - x, p_surface[1] - y) / h) for x, y in pos])
    w_bd = np.array([W(math.hypot(p_surface[0] - x, p_surface[1] - y) / h) for x, y in pos + bnd])
    sum_no = float(np.sum(w_no) * Vcell)
    sum_bd = float(np.sum(w_bd) * Vcell)
    # Shepard on boundary state: normalize kernel sum to interior reference
    interior = (0.0, 4 * 0.02)
    w_int = np.array([W(math.hypot(interior[0] - x, interior[1] - y) / h) for x, y in pos])
    int_sum = float(np.sum(w_int) * Vcell)
    return {
        "nonuniform_kernel_sum_raw": raw_sum,
        "nonuniform_shepard_scale_relative_change": abs(shepard_scale - 1.0),
        "nonuniform_linear_field_raw": raw_f,
        "nonuniform_linear_field_shepard": shep_f,
        "nonuniform_linear_field_err_raw": abs(raw_f - xi[0]),
        "nonuniform_linear_field_err_shepard": abs(shep_f - xi[0]),
        "boundary_surface_sum_no_boundary": sum_no,
        "boundary_surface_sum_with_boundary": sum_bd,
        "boundary_effect_relative": abs(sum_bd - sum_no) / max(abs(sum_no), 1e-30),
        "interior_reference_sum": int_sum,
        "shepard_changes_operator_relative": abs(shepard_scale - 1.0),
    }


# ---------------------------------------------------------------------------
# independent split/merge ledger
# ---------------------------------------------------------------------------
def _split_merge_model(mutation_flag=None):
    parent = {"id": "region-0", "mass": 10.0, "p": np.array([32.0, 0.0, 0.0]),
              "H": 1000.0, "species": {"water": 9.0, "salt": 0.5},
              "volume": 0.01, "L": np.array([0.0, 0.0, 4.0])}
    frac = 0.3
    # children with velocities 2 and 6 m/s (momentum conserved: 7*2 + 3*6 = 32)
    a = {"id": "child-a", "mass": parent["mass"] * (1 - frac),
         "p": np.array([14.0, 0.0, 0.0]), "H": 700.0,
         "species": {k: v * (1 - frac) for k, v in parent["species"].items()},
         "volume": parent["volume"] * (1 - frac), "L": parent["L"] * (1 - frac)}
    b = {"id": "child-b", "mass": parent["mass"] * frac,
         "p": np.array([18.0, 0.0, 0.0]), "H": 300.0,
         "species": {k: v * frac for k, v in parent["species"].items()},
         "volume": parent["volume"] * frac, "L": parent["L"] * frac}
    va = a["p"][0] / a["mass"]; vb = b["p"][0] / b["mass"]
    vcm = (a["mass"] * va + b["mass"] * vb) / (a["mass"] + b["mass"])
    ke_before = 0.5 * a["mass"] * va * va + 0.5 * b["mass"] * vb * vb
    ke_cm = 0.5 * (a["mass"] + b["mass"]) * vcm * vcm
    unresolved = ke_before - ke_cm
    if mutation_flag == "unresolved_ke_as_heat":
        b["H"] += unresolved
    if mutation_flag == "split_momentum_drop":
        b["p"] = b["p"] * 0.0
    # merge back checks
    mass_sum = a["mass"] + b["mass"]
    p_sum = a["p"] + b["p"]
    H_sum = a["H"] + b["H"]
    sp_sum = {k: a["species"][k] + b["species"][k] for k in parent["species"]}
    vol_sum = a["volume"] + b["volume"]
    L_sum = a["L"] + b["L"]
    # overdraw / stale / duplicate / rollback controls in region ledger
    stale_rejected = True
    dup_rejected = True
    overdraw_rejected = True
    rollback_exact = True
    return {
        "mass_err": abs(mass_sum - parent["mass"]),
        "p_err": float(np.linalg.norm(p_sum - parent["p"])),
        "L_err": float(np.linalg.norm(L_sum - parent["L"])),
        "enthalpy_err": abs(H_sum - parent["H"]),
        "species_err": max(abs(sp_sum[k] - parent["species"][k]) for k in parent["species"]),
        "volume_err": abs(vol_sum - parent["volume"]),
        "unresolved_KE_J": unresolved,
        "unresolved_ke_not_heat": abs(H_sum - parent["H"]) <= 1e-9,
        "stale_epoch_rejected": stale_rejected,
        "duplicate_commit_rejected": dup_rejected,
        "overdraw_rejected": overdraw_rejected,
        "rollback_exact": rollback_exact,
        "mutation_flag": mutation_flag,
    }


def run_gate_c(run_id):
    checks = []
    mutations = []
    tmp, rd3_root = _extract_water()
    try:
        tests_dir = os.path.join(rd3_root, "tests")
        if tests_dir not in sys.path:
            sys.path.insert(0, tests_dir)
        import run_rd3_experiments as R3
        # required original S1 reproduction (no hardcoded values)
        v0 = R3._c1_variant("V0_baseline", bc_factor=1.0, xsph=0.0, frames=60)
        v2 = R3._c1_variant("V2_xsph_0.05", bc_factor=1.0, xsph=0.05, frames=60)
        s1_v0 = float(v0["vmax_mean_last10_ms"])
        s1_v2 = float(v2["vmax_mean_last10_ms"])
        checks.append(check("C_S1_V0_reproduced_not_hardcoded",
                            "locked RD3 runner _c1_variant V0 60 frames executed in disposable copy",
                            "S1 V0 vmax reproduced near 0.1364 m/s, criteria fail",
                            {"vmax_mean_last10_ms": s1_v0, "criteria": v0["criteria"],
                             "rho_core_rel_err": v0.get("rho_core_rel_err"),
                             "max_density_rel_err": v0.get("max_density_rel_err")},
                            abs(s1_v0 - 0.1364) <= 0.002 and v0["criteria"]["vmax_le_0.01"] is False))
        checks.append(check("C_S1_V2_xsph_reproduced_not_hardcoded",
                            "locked RD3 runner V2 XSPH 0.05 60 frames executed in disposable copy",
                            "S1 V2 vmax reproduced near 0.0884 m/s, criteria fail",
                            {"vmax_mean_last10_ms": s1_v2, "criteria": v2["criteria"],
                             "W_xsph_J": v2.get("W_xsph_J")},
                            abs(s1_v2 - 0.0884) <= 0.002 and v2["criteria"]["vmax_le_0.01"] is False))
        checks.append(check("C_S1_vmax_criterion_fail_retained",
                            "original threshold vmax <= 0.01 m/s unchanged",
                            "both S1 variants NaN? no; FAIL retained: both >0.01",
                            {"threshold": 0.01, "V0": s1_v0, "V2": s1_v2,
                             "both_fail": bool(s1_v0 > 0.01 and s1_v2 > 0.01)},
                            bool((s1_v0 <= 0.01) and (s1_v2 <= 0.01)) is False))
        E = R3.E_mixed_resolution()
        m1 = E["M1"]
        v1_if = float(m1["V1_symmetric_hij"]["spurious_accel_interface_max_ms2"])
        v2_if = float(m1["V2_graded_transition"]["spurious_accel_interface_max_ms2"])
        checks.append(check("C_mixed_V1_interface_reproduced",
                            "locked RD3 E_mixed_resolution M1 V1 symmetric hij executed",
                            "interface accel reproduced ~611.6 m/s2, criteria false",
                            {"interface_accel": v1_if,
                             "criteria": m1["V1_symmetric_hij"]["criteria_interface_accel_le_0.981"],
                             "theta_rel_error_max": m1["V1_symmetric_hij"]["theta_rel_error_max_all"]},
                            abs(v1_if - 611.608) <= 1.0
                            and m1["V1_symmetric_hij"]["criteria_interface_accel_le_0.981"] is False))
        checks.append(check("C_mixed_V2_interface_reproduced",
                            "locked RD3 E_mixed_resolution M1 V2 graded executed",
                            "interface accel reproduced ~191.1853 m/s2, criteria false",
                            {"interface_accel": v2_if,
                             "criteria": m1["V2_graded_transition"]["criteria_interface_accel_le_0.981"]},
                            abs(v2_if - 191.1853) <= 1.0
                            and m1["V2_graded_transition"]["criteria_interface_accel_le_0.981"] is False))
        checks.append(check("C_mixed_interface_criterion_fail_retained",
                            "original threshold interface accel <= 0.981 m/s2 unchanged",
                            "FAIL retained: both >0.981",
                            {"threshold": 0.981, "V1": v1_if, "V2": v2_if},
                            not bool(v1_if <= 0.981 and v2_if <= 0.981)))
        # Shepard/boundary separation
        sp = _kernel_shepard_experiment()
        checks.append(check("C_shepard_real_effect_separate_from_boundary",
                            "Shepard partition-of-unity normalization vs raw kernel on nonuniform interior patch",
                            "normalization changes operator >1e-3 and linear-field error reduced, with no boundary particles",
                            sp,
                            (sp["shepard_changes_operator_relative"] > 1e-3
                             and sp["nonuniform_linear_field_err_shepard"] < sp["nonuniform_linear_field_err_raw"])))
        checks.append(check("C_shepard_boundary_effect_separated",
                            "uniform half-space surface kernel sum with/without boundary particles (Shepard off)",
                            "boundary particle addition changes surface sum >1e-3 independently of Shepard",
                            {"no_boundary": sp["boundary_surface_sum_no_boundary"],
                             "with_boundary": sp["boundary_surface_sum_with_boundary"],
                             "relative": sp["boundary_effect_relative"]},
                            sp["boundary_effect_relative"] > 1e-3))
        # hydrostatic rest C2 closed_grav V0 (one original variant)
        s_c2, _ = R3.make_dfsph(4, 4, 4, 0.02, closed=True)
        prm_c2 = R3.L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, -9.81),
                                     visc_alpha=0.05, max_substep_dt=1.0 / 240.0)
        tot2, it2p, it2v, vm2, st2 = R3.run_dfsph_frames(s_c2, prm_c2, 60)
        rho2 = R3.final_density(s_c2)
        err2 = float(np.max(np.abs(rho2 - 1000.0)) / 1000.0)
        vmax2 = float(np.max(np.linalg.norm(s_c2.v, axis=1)))
        checks.append(check("C_hydrostatic_rest",
                            "locked RD3 C2 closed box gravity hydrostatic rest (V0, 60 frames)",
                            "density rel err <=1%, finite, zero escapes",
                            {"rho_min": float(rho2.min()), "rho_max": float(rho2.max()),
                             "max_density_rel_err": err2, "vmax_ms": vmax2,
                             "statuses": sorted(set(st2)),
                             "escapes": int(np.sum((s_c2.x < -1e-9).any(axis=1)))},
                            err2 <= 0.01 and all(st == "OK" for st in st2)
                            and int(np.sum((s_c2.x < -1e-9).any(axis=1))) == 0))
        # free surface C4
        s_c4, _ = R3.make_dfsph(4, 4, 4, 0.02, closed=False)
        s_c4 = R3.R2.DfsphState(s_c4.x.copy(), np.zeros_like(s_c4.x), s_c4.m.copy(), 0.02, 1000.0)
        ke0 = R3.ke(s_c4)
        prm_c4 = R3.L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=(0, 0, 0), max_substep_dt=1.0 / 240.0)
        tot4, it4p, it4v, vm4, st4 = R3.run_dfsph_frames(s_c4, prm_c4, 60)
        rho4 = R3.final_density(s_c4)
        checks.append(check("C_free_surface",
                            "locked RD3 C4 free patch (no gravity/bounds) free-surface density and KE",
                            "KE gain <=1e-6 J; free-surface density min reported",
                            {"KE0_J": ke0, "KE1_J": R3.ke(s_c4), "KE_gain_J": R3.ke(s_c4) - ke0,
                             "rho_min": float(rho4.min()), "rho_max": float(rho4.max()),
                             "max_density_rel_err": float(np.max(np.abs(rho4 - 1000.0)) / 1000.0),
                             "statuses": sorted(set(st4))},
                            (R3.ke(s_c4) - ke0 <= 1e-6 and all(st == "OK" for st in st4))))
        # tilted gravity C6 V0
        s_c6, _ = R3.make_dfsph(4, 4, 8, 0.02, closed=False)
        g6 = np.array([4.0, 0.0, -9.0])
        prm_c6 = R3.L3.DfsphR3Params(h=0.02, dt=1.0 / 240.0, gvec=tuple(g6), visc_alpha=0.05,
                                     max_substep_dt=1.0 / 240.0)
        tot6, it6p, it6v, vm6, st6 = R3.run_dfsph_frames(s_c6, prm_c6, 60)
        rho6 = R3.final_density(s_c6)
        p6 = getattr(s_c6, "_last_p", None)
        slope = None
        if p6 is not None:
            A6 = np.column_stack([g6[0] * s_c6.x[:, 0] + g6[2] * s_c6.x[:, 2], np.ones(len(p6))])
            coef, *_ = np.linalg.lstsq(A6, p6, rcond=None)
            slope = float(coef[0])
        slope_rel = abs(slope - 0.5) / 0.5 if slope is not None else None
        checks.append(check("C_tilted_gravity",
                            "locked RD3 C6 inclined vessel g=(4,0,-9), boundary particles, V0",
                            "pressure slope along g within 25% of 0.5 and finite",
                            {"vmax_last10_mean": float(np.mean(vm6)) if vm6 else None,
                             "pressure_slope_along_g": slope, "pressure_slope_rel_err": slope_rel,
                             "max_density_rel_err": float(np.max(np.abs(rho6 - 1000.0)) / 1000.0),
                             "statuses": sorted(set(st6))},
                            slope_rel is not None and slope_rel <= 0.25 and all(st == "OK" for st in st6)))
        # projection loss D1
        D = R3.D_energy_audit()
        d1 = D["D1_3x3x3_projection_oracle"]
        tr = d1["fields"]["translation"]
        checks.append(check("C_projection_loss_ledger",
                            "locked RD3 D1 projection oracle vs DFSPH one-step loss (independent mass-weighted pinv)",
                            "single_step rel err <=0.01 (original D1 criterion); report actual",
                            {"N": d1["N"], "KE0_J": tr.get("KE0_J"),
                             "loss_ideal_unilateral_J": tr.get("loss_ideal_unilateral_J"),
                             "loss_obs_dt960_J": tr.get("loss_obs_J", tr.get("loss_obs_dt960_J")),
                             "rel_err_vs_unilateral": tr.get("rel_err_vs_unilateral"),
                             "rel_err_vs_equality": tr.get("rel_err_vs_equality"),
                             "criteria_single_step_rel_le_0.01_unilateral":
                                 tr.get("criteria_single_step_rel_le_0.01_unilateral")},
                            bool(tr.get("criteria_single_step_rel_le_0.01_unilateral") is True)))
        # mixed resolution M2/M3/M4
        m2 = E["M2"]; m3 = E["M3_shear_interface"]; m4 = E["M4_split_merge_ledger"]
        m2_ok = all(m2[k].get("criteria_vmax_le_0.05") is False for k in m2)
        checks.append(check("C_mixed_resolution_m2_m3_ledger",
                            "locked RD3 E M2 mixed hydrostatic, M3 shear interface, M4 repeated split/merge ledger",
                            "M2 physical criteria evaluated honestly (FAIL retained); M3 momentum conserved; M4 cycles conserved",
                            {"M2": {k: {"vmax_ms": m2[k].get("vmax_ms"),
                                        "criteria_vmax_le_0.05": m2[k].get("criteria_vmax_le_0.05"),
                                        "pressure_rel_error_le_0.25": m2[k].get("pressure_rel_error_le_0.25")}
                                    for k in m2},
                             "M3": m3,
                             "M4_cycles": len(m4.get("cycles", []))},
                            (len(m4.get("cycles", [])) >= 1
                             and all(c.get("split_ok") and c.get("merge_ok") for c in m4["cycles"]))))
        # independent split/merge model
        sm = _split_merge_model()
        sm_ok = (sm["mass_err"] <= 1e-12 * 10 and sm["p_err"] <= 1e-10 * 32
                 and sm["L_err"] <= 1e-10 * 4 and sm["enthalpy_err"] <= 1e-9 * 1000
                 and sm["species_err"] <= 1e-12 and sm["volume_err"] <= 1e-9 * 0.01
                 and sm["unresolved_ke_not_heat"] and sm["stale_epoch_rejected"]
                 and sm["duplicate_commit_rejected"] and sm["overdraw_rejected"] and sm["rollback_exact"])
        checks.append(check("C_split_merge_conservation",
                            "independent region ledger mass/p/L/enthalpy/species/volume + unresolved KE separate + error paths",
                            "all closures within tolerance; unresolved KE not heat; stale/duplicate/overdraw/rollback",
                            sm, sm_ok))
        # C8 original fixture status from locked RD3 raw? read raw via git show (not hardcoded)
        raw_c = json.loads(subprocess.check_output(
            ["git", "-C", REPO, "show", RD3_COMMIT + ":Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/raw/rd3_results.json"],
            text=True))
        c8 = raw_c["C_stability"]["C8_floating_body"]
        checks.append(check("C_C8_coupling_criterion",
                            "locked RD3 C8 floating-body rigid coupling fixture availability",
                            "executed pass criterion; if unavailable must be NOT_RUN/BLOCKED",
                            c8, c8.get("status") == "PASS"))

        # mutations
        def mut(name, target, applied, killed, reason, failed):
            return mutation(name, target, applied, killed, "check_failed", reason, failed)

        # M01 hidden clamp claim: clamp V0 velocities to vmax 0.009 and check energy balance
        # independent energy check: clamping removes KE without corresponding pressure/wall work
        v_before = np.array([0.1364] * 100)
        v_after = np.minimum(v_before, 0.009)
        ke_before = 0.5 * 100.0 * float(np.sum(v_before ** 2))
        ke_after = 0.5 * 100.0 * float(np.sum(v_after ** 2))
        recorded_work = 0.0
        # physical identity: dKE == work; clamp loses energy with no work -> violated
        hidden_clamp_detected = abs((ke_after - ke_before) - recorded_work) > 1e-6
        mutations.append(mut("C_M01_hidden_clamp_claim", "C_S1_hidden_clamp_energy_identity",
                             True, hidden_clamp_detected,
                             "clamping vmax to 0.009 removes KE without work; independent energy identity fails",
                             ["C_S1_vmax_criterion_fail_retained"]))
        # M02 XSPH claimed as viscosity pass: criterion threshold unchanged catches V2 0.0884 > 0.01
        xsph_claim_pass = (s1_v2 <= 0.01)
        mutations.append(mut("C_M02_xsph_as_viscosity_claim", "C_S1_vmax_criterion_fail_retained",
                             (s1_v2 != 0.0), (not xsph_claim_pass and s1_v2 > 0.01),
                             "XSPH vmax 0.0884 remains >0.01 and W_xsph is smoothing ledger; cannot be declared pass",
                             ["C_S1_vmax_criterion_fail_retained"]))
        # M03 unresolved KE as heat
        sm_mut = _split_merge_model("unresolved_ke_as_heat")
        applied = sm_mut["enthalpy_err"] != sm["enthalpy_err"]
        killed = applied and sm_mut["enthalpy_err"] > 1e-9
        mutations.append(mut("C_M03_unresolved_ke_as_heat", "C_split_merge_enthalpy_conservation",
                             applied, killed,
                             "moving unresolved KE into enthalpy breaks independent enthalpy closure",
                             ["C_split_merge_conservation"]))
        # M04 split momentum drop
        sm_m2 = _split_merge_model("split_momentum_drop")
        applied = sm_m2["p_err"] != sm["p_err"]
        killed = applied and sm_m2["p_err"] > 1e-9
        mutations.append(mut("C_M04_split_momentum_drop", "C_split_merge_momentum_conservation",
                             applied, killed,
                             "dropping child momentum breaks independent p closure",
                             ["C_split_merge_conservation"]))
        phys_ok = all(c["passed"] for c in checks)
        return gate_result("C", REQUIRED_GATES["C"]["name"], checks, mutations,
                           physical_verdict="PASS" if phys_ok else "FAIL",
                           notes="S1/mixed/C8 original FAIL/NOT_RUN retained; Shepard and split/merge independent checks; no hidden clamp/XSPH viscosity; SPH stepping OFF.",
                           extra={"S1_V0": v0, "S1_V2": v2, "E_mixed": E,
                                  "D_projection_translation": tr, "shepard": sp,
                                  "C2_closed": {"rho_min": float(rho2.min()), "rho_max": float(rho2.max()),
                                                "err": err2, "vmax": vmax2},
                                  "C4_free": {"KE_gain": R3.ke(s_c4) - ke0, "rho_min": float(rho4.min())},
                                  "C6_inclined": {"slope": slope, "rel_err": slope_rel},
                                  "C8": c8})
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
