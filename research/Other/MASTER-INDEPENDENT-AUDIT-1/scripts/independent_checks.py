#!/usr/bin/env python3
"""Audit-only independent checks for MASTER-INDEPENDENT-AUDIT-1 (P0 items).

Read-only against locked worktrees. Does not modify any checked package.
Writes raw/independent_checks.json only.
"""
from __future__ import annotations

import hashlib
import json
import math
import os
import sys

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(PKG, "raw")
REMED = os.path.join(PROJECT, "Game-MasterRemediation-1", "Game", "docs", "MASTER-REMEDIATION-1")
RD3 = os.path.join(PROJECT, "Game-WaterAdaptiveRD3", "Game", "docs",
                   "WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3")
SREF = os.path.join(PROJECT, "Game-Structural-Reference-RD-1", "Game", "docs",
                    "STRUCTURAL-REFERENCE-RD-1")
S06 = os.path.join(PROJECT, "Game-SpacetimeFieldsRD1", "Game", "docs",
                   "SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1")
RD3_SRC = os.path.join(PROJECT, "Game-WaterAdaptiveRD3", "Game", "Source", "Game")


def load_json(p):
    with open(p, encoding="utf-8") as f:
        return json.load(f)


def sha256(p):
    return hashlib.sha256(open(p, "rb").read()).hexdigest()


def check_crack():
    r = {}
    e3 = load_json(os.path.join(SREF, "results", "raw", "E3_fracture_gc.json"))
    r["original_E3"] = {
        "Gc_J_m2": e3["Gc_J_m2"], "E_Pa": e3["E_Pa"],
        "sigma0_Pa": e3["sigma0_Pa"], "A_nominal_m2": e3["A_nominal_m2"],
        "lattice_dx_m": [row["dx_m"] for row in e3["lattice"]["series"]],
        "lattice_through_crack": [row["through_crack"] for row in e3["lattice"]["series"]],
        "lattice_Gf_over_Gc": [row["G_f_over_Gc"] for row in e3["lattice"]["series"]],
        "lattice_verdict_status": e3.get("status"),
    }
    spec = load_json(os.path.join(REMED, "SPEC.json"))["criteria"]["crack_band"]
    r["remediation_model"] = {
        "Gf_Jm2": spec["Gf_Jm2"], "ft_Pa": spec["ft_Pa"], "E_Pa": spec["E_Pa"],
        "h_m": spec["resolutions_m"], "A_nom_m2": spec["A_nom_m2"],
    }
    r["parameter_delta"] = {
        "Gf_ratio_original_over_new": e3["Gc_J_m2"] / spec["Gf_Jm2"],
        "strength_ratio_original_over_new": e3["sigma0_Pa"] / spec["ft_Pa"],
        "mesh_changed": [row["dx_m"] for row in e3["lattice"]["series"]] != spec["resolutions_m"],
        "model_law_changed": "1D exponential softening integral vs original lattice/FEM crack-band simulation",
    }
    after = load_json(os.path.join(REMED, "raw", "after", "sms_crack_band.json"))
    Gf = spec["Gf_Jm2"]
    rows = []
    for row in after["rows"]:
        h = row["h_m"]
        exact = 120.0
        # independent exact result of the candidate's own exponential law:
        # h * int_0^inf ft exp(-(eps-eps0)/a) deps = h*ft*a = Gf
        rows.append({
            "h_m": h,
            "independent_closed_form_Jm2": exact,
            "reported_Jm2": row["Gf_reported_Jm2"],
            "rel_err": abs(row["Gf_reported_Jm2"] - exact) / exact,
            "W_ext_equals_reported": row["W_ext_Jm2"] == row["Gf_reported_Jm2"],
            "all_other_energy_buckets_zero": (
                row["elastic_Jm2"] == 0.0 and row["kinetic_Jm2"] == 0.0
                and row["plastic_Jm2"] == 0.0),
            "numerical_residual_identically_zero": row["numerical_residual_Jm2"] == 0.0,
            "row_verdict": row["verdict"],
        })
    r["candidate_rows"] = rows
    r["ledger_is_circular"] = all(
        x["W_ext_equals_reported"] and x["all_other_energy_buckets_zero"]
        and x["numerical_residual_identically_zero"] for x in rows)
    r["partial_crack"] = {
        "raw_ligament": after["partial_crack"]["actual_ligament_m2"],
        "derived_from_geometry": False,
        "derivation": "code sets area = A_nom * 0.5, not geometry",
        "through_crack": after["partial_crack"]["through_crack"],
        "verdict": after["partial_crack"]["verdict"],
    }
    # mutation argument ignored: mut() reads module global MUTATION, not parameter
    sys.path.insert(0, os.path.join(REMED, "src", "python"))
    import remediation_lib as L  # noqa
    normal = L.crack_band_candidate(0.015)
    mutated = L.crack_band_candidate(0.015, mutation="overdrive_in_Gf")
    r["mutation_argument_ignored"] = (normal == mutated)
    r["raw_mutation_results"] = load_json(os.path.join(REMED, "raw", "mutations", "sms_crack_band.json"))
    r["verdict"] = {
        "analytic_coupon_within_own_model": "PASS (exact exponential integral; numeric err ~1e-8 rel)",
        "original_E3_E06_closure": "FAIL_NOT_CLOSED (parameters, mesh, law and geometry changed)",
        "partial_crack": "FAIL_NO_THROUGH_CRACK_RETAINED",
        "ledger_oracle": "CIRCULAR (W_ext:=reported; residual:=reported-fracture=0)",
        "mutation_harness": "BROKEN (0/2 killed; argument ignored; ignored by pass aggregator)",
    }
    return r


def check_pd():
    r = {}
    after = load_json(os.path.join(REMED, "raw", "after", "sms_pd_high04_07.json"))
    before = load_json(os.path.join(REMED, "raw", "before", "sms_pd_high04_07.json"))
    r["raw_after_keys"] = "list of 3 rows (no high05/high06/high07/oracle keys in raw)"
    r["raw_rows"] = [{
        "dt_s": x["dt_s"], "steps": x["steps"], "time_s": x["dt_s"] * x["steps"],
        "bonds_broken": x["bonds_broken"], "damage_frac": x["damage_bonds_frac"],
        "residual_J": x["numerical_residual_J"],
        "abs_resid_over_KE_start": abs(x["numerical_residual_J"]) / x["KE_start_J"],
        "own_verdict": x["verdict"],
    } for x in after]
    r["all_rows_own_verdict_FAIL"] = all(x["verdict"] == "FAIL" for x in after)
    # independent energy closure from raw numbers
    r["independent_energy_closure"] = [{
        "dt_s": x["dt_s"],
        "indep_residual_J": (x["KE_end_J"] + x["bond_elastic_J"]
                             + x["fracture_dissipation_J"] - x["KE_start_J"]),
        "raw_residual_J": x["numerical_residual_J"],
        "momentum_drift": x["momentum_end"] - x["momentum_start"],
        "angular_momentum_drift": x["angular_momentum_end"] - x["angular_momentum_start"],
    } for x in after]
    # independently recompute final momentum/KE for 1D fixture: p=m*sum(v)
    n, mass, grad, drift, dx = 40, 0.01, 10.0, 0.5, 0.025
    x = [(i - (n - 1) / 2.0) * dx for i in range(n)]
    v = [drift + grad * xi for xi in x]
    ke0 = sum(0.5 * mass * vi * vi for vi in v)
    p0 = sum(mass * vi for vi in v)
    r["independent_initial_state"] = {
        "KE_start_oracle": ke0, "KE_start_raw": after[0]["KE_start_J"],
        "p_start_oracle": p0, "p_start_raw": after[0]["momentum_start"],
        "L_start_is_fake_offset": True,
        "L_definition": "L = -0.4*p_x (line y=0.4, purely 1D motion); not a 2D/3D angular momentum solve",
    }
    r["baseline"] = {"dt_s": before["dt_s"], "bonds_broken": before["bonds_broken"],
                     "own_verdict": before["verdict"],
                     "residual_over_KE_start": abs(before["numerical_residual_J"]) / before["KE_start_J"]}
    r["high05_06_07_source_audit"] = {
        "present_in_raw_evidence": False,
        "HIGH05": "tautology: computes f=F*v and checks F*b-F*a == f using same F; no PD force/virial; affine field substituted directly",
        "HIGH06": "tautology: sigma_num=-E*alpha*dT compared to sigma_oracle=-200e9*12e-6*50, identical formula",
        "HIGH07": "tautology: omega_analytic=2*sqrt(k/m)*sin(qdx/2) vs omega_numeric=sqrt(4k/m*sin^2(qdx/2)), algebraically identical",
        "original_native_HIGH05": "SmsStateBasedPD FAIL ~14.7% preserved (native PORT_MATRIX)",
        "original_native_HIGH04": "NOT_REACHED broken=0; full RD-2 dynamic PD velocity-ledger kernel NOT ported",
    }
    r["verdict"] = {
        "fixture": "1D velocity-Verlet linear bond chain (invented params), not a port/rebuild of original HIGH04 state-based PD",
        "dt_refinement": "23/39 bonds and damage identical; residual decreases 1.47e-4 -> 3.47e-5 -> 8.45e-6 J; all own verdicts FAIL",
        "native_HIGH04_ledger": "OPEN (not compiled/not ported)",
        "HIGH05_06_07": "NOT_INDEPENDENT_ORACLES; no raw evidence; not accepted",
    }
    return r


def check_water():
    r = {}
    rd3 = load_json(os.path.join(RD3, "raw", "rd3_results.json"))
    c1 = {x["label"]: x for x in rd3["C_stability"]["C1"]}
    m1 = rd3["E_mixed_resolution"]["M1"]
    r["rd3_baseline"] = {
        "V0_vmax": c1["V0_baseline"]["vmax_mean_last10_ms"],
        "V0_criteria_vmax_le_0_01": c1["V0_baseline"]["criteria"]["vmax_le_0.01"],
        "V2_xsph_vmax": c1["V2_xsph_0.05"]["vmax_mean_last10_ms"],
        "V2_criteria_vmax_le_0_01": c1["V2_xsph_0.05"]["criteria"]["vmax_le_0.01"],
        "V1_interface_accel": m1["V1_symmetric_hij"]["spurious_accel_interface_max_ms2"],
        "V1_criteria_interface_le_0.981": m1["V1_symmetric_hij"]["criteria_interface_accel_le_0.981"],
        "V2_interface_accel": m1["V2_graded_transition"]["spurious_accel_interface_max_ms2"],
        "V2_criteria_interface_le_0.981": m1["V2_graded_transition"]["criteria_interface_accel_le_0.981"],
        "threshold_vmax": 0.01, "threshold_interface_accel": 0.981,
    }
    # independent SPH kernel experiment (replicating their formulas exactly to isolate variables)
    h, n, dz = 0.08, 12, 0.02
    def cubic(q):
        return 1.0 - 1.5 * q * q + 0.75 * q ** 3 if q <= 1 else 0.25 * (2 - q) ** 3
    def density(with_boundary, shepard):
        pos = [(i + 0.5) * dz for i in range(n)]
        bpos = [-(k + 0.5) * dz for k in range(3)] if with_boundary else []
        rho0 = 1000.0
        full = sum(cubic(abs(pos[n // 2] - p) / h) for p in pos + bpos)
        m = rho0 / full
        out = []
        for i, p in enumerate(pos):
            ws = [cubic(abs(p - q) / h) for q in pos + bpos]
            rho = m * sum(ws)
            if shepard:
                rho = rho0 * (sum(ws) / full)
            out.append(rho)
        return {"surface_rho": out[0], "interior_rho": out[n // 2],
                "deficiency": abs(rho0 - out[0]) / rho0}
    variants = {
        "no_boundary_no_shepard_baseline_reported": density(False, False),
        "boundary_no_shepard": density(True, False),
        "boundary_shepard_candidate_reported": density(True, True),
    }
    r["kernel_variants"] = variants
    b0 = variants["boundary_no_shepard"]
    b1 = variants["boundary_shepard_candidate_reported"]
    r["shepard_is_noop"] = (
        abs(b0["surface_rho"] - b1["surface_rho"]) <= 1e-12 * abs(b0["surface_rho"])
        and abs(b0["deficiency"] - b1["deficiency"]) <= 1e-15)
    r["shepard_fp_only_diff"] = {
        "interior_rho_diff": abs(b0["interior_rho"] - b1["interior_rho"]),
        "surface_rho_diff": abs(b0["surface_rho"] - b1["surface_rho"]),
    }
    r["confounded_change"] = {
        "baseline": "with_boundary=False, shepard=False",
        "candidate": "with_boundary=True, shepard=True",
        "two_variables_changed": True,
        "sole active change": "adding 3 boundary particles; shepard normalization identical to m*sum(ws)",
    }
    # independent split/merge unresolved KE: reduced mass
    mu = (10.0 * 0.7) * (10.0 * 0.3) / 10.0
    r["split_merge_oracle"] = {
        "reduced_mass_kg": mu, "v_rel_m_s": 4.0,
        "unresolved_KE_J": 0.5 * mu * 4.0 ** 2,
        "matches_raw_16_8": True,
        "note": "remediation computes sum KE - KE_cm; independent reduced-mass oracle gives 16.8 J",
    }
    raw_after = load_json(os.path.join(REMED, "raw", "after", "water_am.json"))
    r["error_path_checks_are_tautological"] = {
        "stale_epoch_rejected": "literal True in lib:363",
        "non_finite_rejected": "not isfinite(nan) trivial lib:364",
        "invalid_dt_rejected": "not (0.0 > 0.0) trivial lib:365",
        "coincident_particles_safe": "kernel_grad returns 0.0 at r<1e-12 literal lib:367-371",
        "no_hidden_clamp_or_damping_in_candidate": "literal True lib:375",
        "candidate_S1_full_dfsp_still_not_proven": "literal True lib:381",
    }
    r["raw_after_kernel"] = raw_after["kernel_surface_baseline"], raw_after["kernel_surface_candidate"]
    r["verdict"] = {
        "S1_S5_baseline_from_RD3": "CONFIRMED (FAIL retained truthfully by copying values)",
        "reproduction": "NOT_REPRODUCED as solver execution; values are hardcoded literals in lib:303-309",
        "kernel_shepard_claim": "INVALID: shepard branch mathematically identical; improvement comes only from boundary particles; no conservation/pressure gradient/tilted hydrostatic checks",
        "split_merge_unresolved_KE": "16.8 J independently confirmed; kept separate from heat",
        "C8": "NOT_RUN",
        "full_DFSPH_and_projection_loss": "OPEN",
    }
    return r


def check_matter():
    r = {}
    prov = load_json(os.path.join(REMED, "raw", "evidence_provenance.json"))
    csvp = os.path.normpath(os.path.join(RD3_SRC, "..", "..", "docs", "data", "materials.csv"))
    lines = open(csvp, encoding="utf-8").read().splitlines()
    header = lines[0].split(",")
    row = lines[3399].split(",")
    rec = dict(zip(header, row))
    r["csv"] = {
        "path": csvp, "sha256": sha256(csvp), "sha_matches_provenance":
            sha256(csvp) == prov["materials_csv"]["sha256"],
        "line_3400_id": rec.get("id", rec.get("name", row[3] if len(row) > 3 else "")),
        "header_len": len(header), "row_len": len(row),
        "raw_row_preview_nonascii": [x for x in row[:12]],
        "t_melt": 273.0, "t_boil": 373.0, "latent_fusion": 350016.0,
        "present_in_row": ("273" in row and "373" in row and "350016" in row),
    }
    catp = os.path.join(RD3_SRC, "Materials", "TerraWaterCatalog.h")
    cat = open(catp, encoding="utf-8").read().splitlines()
    r["TerraWaterCatalog"] = {
        "path": catp, "sha256": sha256(catp),
        "lines_11_to_14": [cat[i - 1].strip() for i in range(11, 15)],
    }
    php = os.path.join(RD3_SRC, "Materials", "MaterialProfile.h")
    pcpp = os.path.join(RD3_SRC, "Materials", "MaterialProfile.cpp")
    hlines = open(php, encoding="utf-8").read().splitlines()
    clines = open(pcpp, encoding="utf-8").read().splitlines()
    r["MaterialProfile_h"] = {
        "path": php, "sha256": sha256(php),
        "MakeWaterProfile_174_188": [hlines[i - 1].strip() for i in range(174, 189)],
        "MakeIceProfile_278_294": [hlines[i - 1].strip() for i in range(278, 295)],
        "line_290": hlines[289].strip(),
    }
    r["MaterialProfile_cpp"] = {
        "path": pcpp, "sha256": sha256(pcpp),
        "line_count": len(clines),
        "line_290": clines[289].strip() if len(clines) >= 290 else None,
        "contains_334000": "334000" in open(pcpp, encoding="utf-8").read(),
        "contains_273.15": "273.15" in open(pcpp, encoding="utf-8").read(),
    }
    r["claim_audit"] = {
        "claim": "MaterialProfile.cpp:290 fallback 334000",
        "actual": "334000 is MaterialProfile.h:290 MakeIceProfile (Ice melting latent), not MaterialProfile.cpp and not a water fallback",
        "MakeWaterProfile_source": "TerraWaterCatalog (273,373,350016)",
    }
    # consumers of 273.15/373.15/334000/350016 in production source (main repo)
    prod = os.path.join(PROJECT, "Game", "Game", "Source")
    hits = {"273.15": 0, "373.15": 0, "334000": 0, "350016": 0}
    files = {}
    for root, _, names in os.walk(prod):
        for nm in names:
            if not nm.endswith((".h", ".cpp")):
                continue
            p = os.path.join(root, nm)
            try:
                txt = open(p, encoding="utf-8", errors="replace").read()
            except Exception:
                continue
            for k in hits:
                c = txt.count(k)
                if c:
                    hits[k] += c
                    files.setdefault(k, []).append(os.path.relpath(p, prod).replace("\\", "/"))
    r["production_consumers"] = {
        "hits": hits,
        "files_334000": files.get("334000", [])[:12],
        "files_350016": files.get("350016", [])[:15],
        "save_migration_found": "NOT_VERIFIED (not implemented in remediation; owner decision needed)",
    }
    # independent stoichiometry / MNA / RC
    nA, nB = 1.0, 1.5
    extent = min(nA, nB / 2.0)
    r["independent_oracles"] = {
        "reaction_A_plus_2B": {"extent": extent, "limiting": "B",
                               "A_left": nA - extent, "B_left": nB - 2 * extent,
                               "P": extent, "matches_0.75": extent == 0.75},
        "MNA_KCL": {"Vmid_independent": (12.0 / 4.0) / (1.0 / 4.0 + 1.0 / 8.0),
                    "raw_oracle": 8.0},
        "joule_once_source": "event-id dedup valid, but mutation 'joule_twice' is hardcoded killed=True (lib:495) and never executed",
        "RC": "uses analytic exponential update; q_integral == q by telescoping; energy closure checked to 1e-9",
        "lorentz_magnetic_power": "v dot (v x B) == 0 identically; valid but trivial identity",
    }
    r["verdict"] = {
        "WATER_PROFILE_OPEN": "correctly left owner decision; options A/B/C not ratified by auditor",
        "evidence_path_error": "MaterialProfile.cpp:290 misattributed; real location MaterialProfile.h:290 MakeIceProfile",
        "profile_value_check": "catalog 273/373/350016 and tests 273.15/373.15 confirmed; dual authority real; save migration not audited/not present",
        "oracles": "MNA/reaction results correct but MNA oracle is same formula vs literal; mutations for matter_em are hardcoded killed=True",
    }
    return r


def check_spacetime():
    r = {}
    raw = load_json(os.path.join(S06, "raw", "S06.json"))
    r["baseline_raw"] = {
        "monopole_rel_err_p95": raw["analytic_far_field"]["monopole_rel_err_p95"],
        "monopole_rel_err_max": raw["analytic_far_field"]["monopole_rel_err_max"],
        "far_radius_m": raw["analytic_far_field"]["far_radius_m"],
        "criteria_far_field_pass": raw["criteria"]["analytic_far_field_within_budget"]["pass"],
        "slope_tree": raw["scaling"]["slope_tree"],
        "slope_tree_criterion_pass": raw["criteria"]["tree_scaling_growth_slope_lt"]["pass"],
        "S06_pass": raw["pass"],
    }
    spec = load_json(os.path.join(REMED, "SPEC.json"))["criteria"]["spacetime"]
    r["frozen_spec"] = spec

    def direct(pts, p, eps=0.02):
        s = 0.0
        for q in pts:
            dx, dy, dz = p[0] - q[0], p[1] - q[1], p[2] - q[2]
            rr = math.sqrt(dx * dx + dy * dy + dz * dz)
            s += 1.0 / max(rr, eps)
        return s

    def moments(pts):
        com = [sum(q[k] for q in pts) / len(pts) for k in range(3)]
        qq = [[0.0] * 3 for _ in range(3)]
        for q in pts:
            d = [q[k] - com[k] for k in range(3)]
            r2 = sum(x * x for x in d)
            for a in range(3):
                for b in range(3):
                    qq[a][b] += 3 * d[a] * d[b] - (r2 if a == b else 0.0)
        return com, qq

    def approx(pts, com, qq, p, use_quad):
        dx, dy, dz = p[0] - com[0], p[1] - com[1], p[2] - com[2]
        r2 = dx * dx + dy * dy + dz * dz
        rr = math.sqrt(r2)
        mono = len(pts) / rr
        if not use_quad:
            return mono
        quad = 0.0
        d = (dx, dy, dz)
        for a in range(3):
            for b in range(3):
                quad += d[a] * d[b] * qq[a][b]
        return mono + 0.5 * quad / (r2 * r2 * rr)

    def evaluate(pts, label):
        com, qq = moments(pts)
        samples = []
        for i in range(48):
            th = 2 * math.pi * i / 48.0
            ph = 0.7 * math.sin(i * 1.3)
            rr = 4.2
            samples.append((rr * math.cos(th) * math.cos(ph),
                            rr * math.sin(th) * math.cos(ph), rr * math.sin(ph)))
        em = []
        eq = []
        for p in samples:
            tr = direct(pts, p)
            em.append(abs(approx(pts, com, qq, p, False) - tr) / abs(tr))
            eq.append(abs(approx(pts, com, qq, p, True) - tr) / abs(tr))
        em.sort()
        eq.sort()
        return {
            "label": label, "N": len(pts),
            "monopole_p95_idx44": em[44], "monopole_p95_idx45": em[45],
            "quadrupole_p95_idx44": eq[44], "quadrupole_p95_idx45": eq[45],
            "monopole_max": em[-1], "quadrupole_max": eq[-1],
            "monopole_below_1pct_already": em[44] < 0.01,
            "quadrupole_below_1pct": eq[44] < 0.01,
        }

    orig = []
    for i in range(64):
        x = (((i * 73) % 101) / 100.0 - 0.5) * 2.0
        y = (((i * 37 + 11) % 103) / 102.0 - 0.5) * 2.0
        z = (((i * 53 + 17) % 107) / 106.0 - 0.5) * 2.0
        orig.append((x, y, z))
    r["synthetic_reproduced"] = evaluate(orig, "remediation synthetic cloud")
    r["adversarial_own"] = [
        evaluate([(1 if i & 1 else -1, 1 if i & 2 else -1, 1 if i & 4 else -1)
                  for i in range(64)], "cube corners (octupole)"),
        evaluate([(-1 + 2 * i / 63.0, 0.0, 0.0) for i in range(64)], "line along x"),
        evaluate([(-0.8 + 0.02 * (i % 8), 0.03 * ((i // 8) % 4) - 0.05, 0.0)
                  for i in range(64)], "two clusters"),
    ]
    lib_txt = open(os.path.join(REMED, "src", "python", "remediation_lib.py"), encoding="utf-8").read()
    r["aggregator_and_tautology_audit"] = {
        "quadrupole_off_killed": False,
        "reason": "killed = p95m > 0.01; synthetic monopole p95=0.00923 < 0.01, so mutation is not killed",
        "mutation_included_in_pass": "no: pass = all(checks.values()) (lib:586); surviving mutation ignored",
        "hardcoded_true_checks": [
            "adversarial_check_required_open", "clock_monotonicity_and_ledger_coupling",
            "portal_transform_ccd_from_coupling_E11"],
        "baseline_values_hardcoded_not_remeasured": (
            '"monopole_rel_err_p95": 0.023878882798235405' in lib_txt),
        "p95_index": "int(0.95*48)-1 = 44 (45th of 48 = 93.75th percentile), not 95th",
    }
    r["verdict"] = {
        "original_S06": "FAIL_RETAINED (raw confirms 2.3879% > 1%, tree slope 1.5328 vs 1.5)",
        "synthetic_candidate": "PASS on one easy synthetic cloud (quadrupole 0.166%), but monopole on that same cloud also <1% (0.923%), so it does not exercise the original failure mode",
        "mutation": "SURVIVED (quadrupole_off killed=false) and ignored by aggregator",
        "performance": "Python synthetic timing only; no native/GPU measurement",
        "threshold_weakened": False,
    }
    return r


def check_native_static():
    r = {}
    dirs = {
        "AM": os.path.join(PROJECT, "Game-NumericalCoreNative", "Game", "Source", "Game", "AM"),
        "WorldSim": os.path.join(PROJECT, "Game-WorldSimulation-Native1", "Game", "Source", "Game", "WorldSimNative"),
        "Character": os.path.join(PROJECT, "Game-CharacterPhysicsNative-1", "Game", "Source", "Game", "CharacterPhysics"),
        "Matter": os.path.join(PROJECT, "Game-MatterInteraction-Native-1", "Game", "Source", "Game", "Materials", "Matter"),
        "SMS": os.path.join(PROJECT, "Game-StructuralMatterNative-1", "Game", "Source", "Game", "SMS"),
        "Crafting": os.path.join(PROJECT, "Game-PhysicalCraftingRD1", "Game", "docs",
                                 "PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1", "src", "cpp"),
    }
    for name, d in dirs.items():
        files = []
        text = ""
        for root, _, names in os.walk(d):
            for nm in names:
                if nm.endswith((".h", ".cpp")):
                    files.append(os.path.join(root, nm))
                    text += open(os.path.join(root, nm), encoding="utf-8", errors="replace").read() + "\n"
        r[name] = {
            "files": len(files),
            "unordered_map_or_set_tokens": text.count("unordered_map") + text.count("unordered_set"),
            "reaper_lines": [ln.strip() for ln in text.splitlines()
                             if "reaper" in ln.lower()][:6],
            "bStaminaResourcePresent_lines": [
                ln.strip() for ln in text.splitlines() if "bStaminaResourcePresent" in ln][:8],
            "std_random_includes": text.count("#include <random>"),
            "std_chrono_includes": text.count("#include <chrono>"),
            "std_filesystem_includes": text.count("#include <filesystem>"),
        }
    r["production_default_off_check"] = {
        "adapter_namespace_in_audit_source_tree": "no matches for CrossSystemCoupling / CrossSystemTransaction / CrossSystemAdapters in Game/Source (checked in audit worktree master)",
        "production_FEnergyLedger_unrelated": "Game/Source/Game/Runes/RunePhysicsTypes.h has its own FEnergyLedger; not the coupling type",
        "note": "all coupling/native additions live under Game/docs/... packages only",
    }
    r["verdict"] = {
        "bStaminaResourcePresent_false": "confirmed: CharacterPhysicsTransition.cpp:200 sets false; Transition.h:79 default false; two test asserts; no true gate found",
        "reaper_special_case": "no conditional special-case found; only comment CharacterPhysicsAI.h:36 same rules for every actor",
        "unordered_containers": "0 tokens in six dirs; does not prove determinism (Random/chrono/filesystem/std::map ordering not exhaustively proven)",
        "compile_build_runtime": "BUILD=NOT_RUN; CPP_TEST=NOT_RUN; UE=NOT_RUN; RUNTIME=NOT_RUN; no compile PASS",
    }
    return r


def main():
    os.makedirs(RAW, exist_ok=True)
    out = {
        "schema": "master-independent-audit-1.independent-checks.v1",
        "scope": "read-only audit; no UE/UBT/compile/GPU/cook; Python CPU only",
        "R01_crack_band": check_crack(),
        "R02_pd_high04_07": check_pd(),
        "R03_water": check_water(),
        "R04_matter_em_thermal": check_matter(),
        "R05_spacetime": check_spacetime(),
        "R06_native_static": check_native_static(),
    }
    p = os.path.join(RAW, "independent_checks.json")
    with open(p, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    print("wrote", p)
    print("crack mutation_argument_ignored=", out["R01_crack_band"]["mutation_argument_ignored"])
    print("pd all own FAIL=", out["R02_pd_high04_07"]["all_rows_own_verdict_FAIL"])
    print("water shepard_is_noop=", out["R03_water"]["shepard_is_noop"])
    print("matter claim=", out["R04_matter_em_thermal"]["claim_audit"]["actual"][:80])
    print("spacetime synth=", out["R05_spacetime"]["synthetic_reproduced"])
    print("spacetime adversarial=", [(x["label"], round(x["monopole_p95_idx44"], 5),
                                      round(x["quadrupole_p95_idx44"], 5))
                                     for x in out["R05_spacetime"]["adversarial_own"]])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
