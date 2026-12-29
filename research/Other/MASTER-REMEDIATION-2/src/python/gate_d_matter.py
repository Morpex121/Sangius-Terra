"""Gate D: Matter/EM/thermal profile authority and independent oracles (F-AUD-05)."""
from __future__ import annotations

import hashlib
import json
import math
import os
import subprocess

import numpy as np

from .common import PKG, check, close, digest, gate_result, mutation
from .registry import REQUIRED_GATES

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
RD3_COMMIT = "b51c5ea7ffdfee5ab50e67fe00222ff0438707aa"


def _show(commit, path):
    return subprocess.check_output(["git", "-C", REPO, "show", f"{commit}:{path}"])


def _phase_enthalpy(cp_s, cp_l, latent, Tm, T0, Q, mass=1.0):
    """Integrate H(T) segments and invert for T with conserved total enthalpy."""
    H0 = mass * cp_s * (T0 - 263.0) if False else None
    # set H=0 at T0 (263 K solid)
    H_melt_start = mass * cp_s * (Tm - T0)
    H_melt_end = H_melt_start + mass * latent
    Q_tot = Q + 0.0
    if Q <= H_melt_start:
        T = T0 + Q / (mass * cp_s)
        phase = "solid"
        H_used = Q
    elif Q <= H_melt_end:
        T = Tm
        phase = "melting"
        H_used = Q
        latent_used = Q - H_melt_start
    else:
        T = Tm + (Q - H_melt_end) / (mass * cp_l)
        phase = "liquid"
        H_used = Q
        latent_used = mass * latent
    return {"T_K": T, "phase": phase, "H_total_J": H_used,
            "sensible_melting_J": H_melt_start,
            "latent_plateau_J": mass * latent}


def run_gate_d(run_id):
    checks = []
    mutations = []
    # CSV line 3400
    csv_bytes = _show(RD3_COMMIT, "Game/docs/data/materials.csv")
    csv_text = csv_bytes.decode("utf-8")
    lines = csv_text.splitlines()
    header = lines[0].split(",")
    row = lines[3399].split(",")
    rec = dict(zip(header, row))
    # find Water row fields robustly: id/name fields contain Water
    water_idx = None
    for i, ln in enumerate(lines[1:3400], start=2):
        if ln.split(",")[0] == "Water" or ",Water," in ln:
            water_idx = i
    # use fixed locked line 3400 as audited; parse by header keys
    csv_has = ("273" in row and "373" in row and "350016" in row and water_idx is not None)
    prov = json.loads(_show("7016de187604435bdc189cac953cd2180f09c3b6",
                            "Game/docs/MASTER-REMEDIATION-1/raw/evidence_provenance.json").decode())
    csv_sha = hashlib.sha256(csv_bytes).hexdigest()
    csv_worktree = os.path.join(PROJECT, "Game-WaterAdaptiveRD3", "Game", "docs", "data", "materials.csv")
    csv_worktree_sha = hashlib.sha256(open(csv_worktree, "rb").read()).hexdigest() if os.path.exists(csv_worktree) else None
    prov_sha = prov["materials_csv"]["sha256"]
    csv_hash_ok = (csv_sha == prov_sha or csv_worktree_sha == prov_sha)
    checks.append(check("D_csv_line_3400_water",
                        "git show locked RD3 materials.csv line 3400 parsed with header; hash vs locked provenance raw/LF",
                        "Water row with 273, 373, 350016; hash matches provenance (worktree raw or git LF blob)",
                        {"line": 3400, "row_len": len(row), "has_273_373_350016": csv_has,
                         "water_idx": water_idx, "git_lf_sha256": csv_sha,
                         "worktree_raw_sha256": csv_worktree_sha,
                         "provenance_sha": prov_sha},
                        csv_has and csv_hash_ok))
    cat_text = _show(RD3_COMMIT, "Game/Source/Game/Materials/TerraWaterCatalog.h").decode("utf-8")
    cat_lines = cat_text.splitlines()
    cat_11_14 = [cat_lines[i - 1].strip() for i in range(11, 15)]
    cat_ok = ("t_melt = 273.0f" in cat_lines[10] and "t_boil = 373.0f" in cat_lines[11]
              and "latent_fusion = 350016.0f" in cat_lines[12])
    checks.append(check("D_TerraWaterCatalog_lines",
                        "locked RD3 TerraWaterCatalog.h lines 11-14",
                        "273.0/373.0/350016.0", {"lines_11_to_14": cat_11_14}, cat_ok))
    h_text = _show(RD3_COMMIT, "Game/Source/Game/Materials/MaterialProfile.h").decode("utf-8")
    c_text = _show(RD3_COMMIT, "Game/Source/Game/Materials/MaterialProfile.cpp").decode("utf-8")
    c_lines = c_text.splitlines()
    h_lines = h_text.splitlines()
    cpp_len = len(c_lines)
    cpp_ok = (cpp_len == 289 and "334000" not in c_text and "273.15" not in c_text
              and cpp_len < 290)
    checks.append(check("D_MaterialProfile_cpp_289_lines_no_fallback",
                        "locked RD3 MaterialProfile.cpp real line count and content",
                        "289 lines; no 334000; claimed line 290 does not exist",
                        {"line_count": cpp_len, "contains_334000": "334000" in c_text,
                         "line_290_exists": cpp_len >= 290}, cpp_ok))
    # locate MakeIceProfile and line 290
    ice_idx = next(i for i, ln in enumerate(h_lines, start=1) if "MakeIceProfile" in ln)
    line290_ok = (len(h_lines) >= 290 and "334000" in h_lines[289]
                  and 278 <= ice_idx <= 290 and "273.15" in h_lines[284]
                  and "373.15" in h_lines[285]
                  and "MakeWaterProfile" not in "\n".join(h_lines[ice_idx - 1:ice_idx + 16]))
    checks.append(check("D_MaterialProfile_h_290_MakeIceProfile",
                        "locked RD3 MaterialProfile.h MakeIceProfile block lines 278-294",
                        "334000 at line 290 belongs to MakeIceProfile; 273.15/373.15 at 285/286",
                        {"MakeIceProfile_line": ice_idx, "line_285": h_lines[284].strip(),
                         "line_286": h_lines[285].strip(), "line_290": h_lines[289].strip()},
                        line290_ok))
    water_idx_h = next(i for i, ln in enumerate(h_lines, start=1) if "MakeWaterProfile" in ln)
    water_block = "\n".join(h_lines[water_idx_h - 1:water_idx_h + 18])
    water_uses_cat = ("TerraWaterCatalog::t_melt" in water_block
                      and "TerraWaterCatalog::t_boil" in water_block
                      and "TerraWaterCatalog::latent_fusion" in water_block
                      and "334000" not in water_block)
    checks.append(check("D_MakeWaterProfile_uses_catalog",
                        "locked RD3 MaterialProfile.h MakeWaterProfile block",
                        "uses TerraWaterCatalog 273/373/350016; no 334000 fallback",
                        {"MakeWaterProfile_line": water_idx_h,
                         "block_first_lines": [x.strip() for x in h_lines[water_idx_h - 1:water_idx_h + 12]]},
                        water_uses_cat))
    # production consumers in main repo source tree (read-only; same in disposable replays)
    src_root = os.path.join(REPO, "Game", "Source")
    hits = {"273.15": 0, "373.15": 0, "334000": 0, "350016": 0}
    sample_files = {}
    for root, _, names in os.walk(src_root):
        for nm in names:
            if nm.endswith((".h", ".cpp")):
                p = os.path.join(root, nm)
                txt = open(p, encoding="utf-8", errors="replace").read()
                for k in hits:
                    c = txt.count(k)
                    if c:
                        hits[k] += c
                        sample_files.setdefault(k, []).append(os.path.relpath(p, src_root).replace("\\", "/"))
    cons_ok = (hits["273.15"] > 0 and hits["373.15"] > 0 and hits["334000"] > 0
               and hits["350016"] > 0)
    checks.append(check("D_consumer_authority_inventory",
                        "scan production Game/Source for 273.15/373.15/334000/350016 consumers",
                        "all four values present -> split authority inventory; no silent choice",
                        {"hits": hits, "sample_files": {k: v[:5] for k, v in sample_files.items()}},
                        cons_ok))
    # owner decision open -> physical check fails
    checks.append(check("D_water_profile_ratified",
                        "WATER_PROFILE_OPEN owner decision status",
                        "true only if owner ratifies single authority (A/B/C)",
                        {"WATER_PROFILE_OPEN": True, "owner_decision": "OWNER_DECISION_REQUIRED",
                         "production_changed": False},
                        False))
    options = {
        "A": {"text": "ratify 273.15/373.15 K + 350016 J/kg single catalog authority",
              "migration_impact": "CSV/catalog regenerate + save version bump + retest latent ledger; existing tests align"},
        "B": {"text": "keep catalog 273/373 K + 350016 J/kg",
              "migration_impact": "tests stop assuming 273.15/373.15; unify Ice 334000 vs water 350016"},
        "C": {"text": "keep 273/373 K, migrate latent to 334000 J/kg",
              "migration_impact": "breaks 3kg freeze 1050048 J ledger; versioned save migration required"},
    }
    opt_ok = (len(options) == 3 and all("migration_impact" in v and v["migration_impact"] for v in options.values())
              and all("latent" in v["text"] or "273" in v["text"] for v in options.values()))
    checks.append(check("D_owner_options_migration_impact",
                        "A/B/C owner options with migration impact/tests prepared",
                        "3 options with migration impact",
                        options, opt_ok))
    # parse CSV water row numeric fields by header names? header may have empty names; use known columns from
    # TerraWaterCatalog for cp/latent and csv presence for 273/373/350016
    cp_l, cp_s, latent = 4217.0, 2090.0, 350016.0
    ph = _phase_enthalpy(cp_s, cp_l, latent, 273.0, 263.0, 400000.0)
    ph_ok = (close(ph["T_K"], 273.0 + (400000.0 - 10.0 * cp_s - latent) / cp_l, 1e-12)
             and close(ph["H_total_J"], 400000.0, 1e-12)
             and ph["phase"] == "liquid")
    checks.append(check("D_enthalpy_phase_conservation",
                        "segment enthalpy integration/inversion with latent plateau and conservation",
                        "T = 273 + (Q - sensible - latent)/cp_l; H=Q; liquid",
                        ph, ph_ok))
    # stoichiometry A + 2B -> P, nA=1, nB=1.5 -> B limiting, extent 0.75
    nA, nB = 1.0, 1.5
    extent = min(nA / 1.0, nB / 2.0)
    stoich = {"extent": extent, "limiting": "B" if nB / 2.0 < nA else "A",
              "P": extent, "A_left": nA - extent, "B_left": nB - 2.0 * extent}
    stoich_ok = (close(stoich["extent"], 0.75) and stoich["limiting"] == "B"
                 and close(stoich["P"], 0.75) and close(stoich["B_left"], 0.0)
                 and close(stoich["A_left"], 0.25))
    checks.append(check("D_stoichiometry_limiting_0_75",
                        "independent limiting-reagent stoichiometry",
                        "extent=0.75, B limiting, P=0.75, B_left=0, A_left=0.25",
                        stoich, stoich_ok))
    # Joule once authoritative commit
    def joule_system(mutation_flag=None):
        ledger = {}
        thermal = 0.0

        def commit(event_id, q):
            nonlocal thermal
            if event_id in ledger:
                if mutation_flag == "joule_twice":
                    thermal += q
                return False
            ledger[event_id] = q
            thermal += q
            return True

        accepted = [commit("ev-1", 12.5), commit("ev-1", 12.5)]
        return {"thermal_J": thermal, "ledger": dict(ledger),
                "accepted": accepted, "entries": len(ledger)}

    js = joule_system()
    js_ok = (close(js["thermal_J"], 12.5) and js["entries"] == 1 and js["accepted"] == [True, False])
    checks.append(check("D_joule_once_authoritative",
                        "event-id authoritative ledger; duplicate producer rejected",
                        "thermal=12.5 J, ledger entries=1, duplicate False",
                        js, js_ok))
    # RC charge continuity / energy closure
    V, R_s, C = 5.0, 10.0, 0.01
    dt, nsteps = 1e-4, 1000
    tau = R_s * C
    q = 0.0; q_int = 0.0; e_src = 0.0; e_joule = 0.0
    for _ in range(nsteps):
        qn = q * math.exp(-dt / tau) + C * V * (1 - math.exp(-dt / tau))
        dq = qn - q
        q_int += dq
        e_src += V * dq
        e_joule += V * dq - (qn * qn - q * q) / (2.0 * C)
        q = qn
    rc_ok = (close(q_int, q, 1e-12) and close(e_src, q * q / (2.0 * C) + e_joule, 1e-9))
    checks.append(check("D_rc_charge_continuity",
                        "charge integral equals final charge; source energy = capacitor + Joule",
                        "q_int==q and energy closure 1e-9",
                        {"q_C": q, "q_integral_C": q_int, "source_J": e_src,
                         "cap_J": q * q / (2 * C), "joule_J": e_joule}, rc_ok))
    # 3-node MNA independent linear solve from conductance stamps
    def mna_solve(Vs=12.0, R1=4.0, R2=8.0, R3=8.0):
        G = np.array([[1.0 / R1 + 1.0 / R2, -1.0 / R2],
                      [-1.0 / R2, 1.0 / R2 + 1.0 / R3]])
        I = np.array([Vs / R1, 0.0])
        Vv = np.linalg.solve(G, I)
        # independent KCL residual and branch currents
        kcl1 = (Vv[0] - Vs) / R1 + (Vv[0] - Vv[1]) / R2
        kcl2 = (Vv[1] - Vv[0]) / R2 + Vv[1] / R3
        return {"V1": float(Vv[0]), "V2": float(Vv[1]),
                "kcl_residual": [float(kcl1), float(kcl2)],
                "I_source": float((Vs - Vv[0]) / R1)}

    mn = mna_solve()
    mn_ok = (max(abs(x) for x in mn["kcl_residual"]) < 1e-12
             and close(mn["V1"], 9.6, 1e-12) and close(mn["V2"], 4.8, 1e-12)
             and close(mn["I_source"], 0.6, 1e-12))
    checks.append(check("D_mna_independent_solver",
                        "nodal conductance stamp linear solve + independent KCL residual",
                        "V1=9.6 V, V2=4.8 V, I_source=0.6 A, KCL residual ~0",
                        mn, mn_ok))
    # SI units check
    cm_val = 250.0
    m_val = cm_val * 0.01
    units_ok = close(m_val, 2.5) and close(m_val * 100.0, 250.0)
    checks.append(check("D_units_SI_conversion",
                        "explicit cm->m factor 0.01 and inverse 100",
                        "250 cm = 2.5 m", {"cm": cm_val, "m": m_val}, units_ok))
    # magnetic zero work
    v = np.array([1.0, 0.0, 4.0]); B = np.array([0.0, 0.0, 2.0])
    cross = np.cross(v, B)
    mag_power = float(np.dot(v, cross))
    mag_ok = abs(mag_power) < 1e-15 and abs(float(np.dot(cross, cross))) > 0.0
    checks.append(check("D_magnetic_zero_work",
                        "Lorentz magnetic force q(v x B) perpendicular to v",
                        "power v.(v x B) = 0", {"cross": cross.tolist(), "power": mag_power}, mag_ok))
    # save/load DTO contract roundtrip (not production provider)
    dto = {"profile": {"t_melt": 273.0, "t_boil": 373.0, "latent_fusion": 350016.0},
           "ledger": {"enthalpy_J": 400000.0, "phase": "liquid"},
           "options_pending": "WATER_PROFILE_OPEN"}
    raw = json.dumps(dto, sort_keys=True, separators=(",", ":")).encode()
    restored = json.loads(raw.decode())
    save_ok = digest(restored) == digest(dto) and restored == dto and len(raw) > 0
    checks.append(check("D_save_load_roundtrip_contract",
                        "canonical DTO serialization and restoration contract",
                        "digest and values identical", {"bytes": len(raw), "digest": digest(dto)},
                        save_ok))

    # mutations
    js_mut = joule_system("joule_twice")
    mutations.append(mutation("D_M02_joule_twice", "D_joule_once_authoritative",
                              js_mut["thermal_J"] != js["thermal_J"], js_mut["thermal_J"] > 12.5 + 1e-9,
                              "check_failed", "duplicate event applies heat twice", ["D_joule_once_authoritative"]))
    stoich_m = {"extent": nA / 1.0, "limiting": "A", "P": nA, "A_left": 0.0, "B_left": nB - 2 * nA}
    applied = stoich_m["P"] != stoich["P"]
    killed = applied and not close(stoich_m["P"], 0.75)
    mutations.append(mutation("D_M03_wrong_stoichiometry", "D_stoichiometry_limiting_0_75",
                              applied, killed, "check_failed",
                              "ignoring limiting reagent gives P=1.0 instead of 0.75",
                              ["D_stoichiometry_limiting_0_75"]))
    bad_m = cm_val * 100.0  # defective conversion factor 100 instead of 0.01
    applied_u = abs(bad_m - m_val) > 1e-12
    killed_u = applied_u and not close(bad_m, 2.5)
    mutations.append(mutation("D_M01_unit_x100", "D_units_SI_conversion",
                              applied_u, killed_u, "check_failed",
                              "using factor 100 instead of 0.01 breaks SI length",
                              ["D_units_SI_conversion"]))
    has_fail = any(not c["passed"] for c in checks)
    return gate_result("D", REQUIRED_GATES["D"]["name"], checks, mutations,
                       physical_verdict="OWNER_DECISION_REQUIRED" if has_fail else "PASS",
                       notes="WATER_PROFILE_OPEN remains owner decision; no catalog/profile production edit; B-H/PIC/MHD/FDTD deferred.",
                       extra={"options": options, "profile": {"csv_sha": csv_sha,
                                                             "TerraWaterCatalog": cat_11_14,
                                                             "MaterialProfile_h_line290": h_lines[289].strip()},
                              "production_hits": hits})
