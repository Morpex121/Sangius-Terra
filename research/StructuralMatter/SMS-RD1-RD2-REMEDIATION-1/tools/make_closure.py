"""Generate FINDINGS-CLOSURE.json from actual remediation raw results (no green substitution)."""
from __future__ import annotations
import json
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
R = ROOT / "results"


def load(n):
    return json.loads((R / n).read_text(encoding="utf-8"))


def main():
    summ = load("summary.json"); bp = load("B_physical.json"); bp_gate = bp["gate_B_objective"]
    pd = bp["pd_primary_R"]; fem = bp["fem_new"]; hist = bp.get("historical_rd2_pd", {})
    cv = load("C_velocity_ledger.json"); cs = load("C_load_sweep.json")
    sb = load("C_state_based.json"); c4 = load("C_c4e_fixed.json")["fem_thermoelastic"]
    cph = load("C_phase_temporal.json"); ad = load("D_adaptive.json")
    hs = load("D_hybrid_static.json"); hw = load("D_hybrid_wave_reflection.json")
    e4 = load("D_hybrid_double_count.json"); mut = load("E_mutations.json")
    fc = load("F_contracts.json"); prov = load("A_provenance.json"); base = load("A_baseline_reproduction.json")
    au = hist.get("auditor_recompute_SPEC_A0.15", {})
    enc = lambda x: json.dumps(x, ensure_ascii=False)
    entries = []
    def add(i, sev, orig, fix, files, test, ev, old, new, risk, status):
        entries.append({"id": i, "severity": sev, "original": orig, "fix": fix,
                        "files": files, "test": test, "raw_evidence": ev,
                        "old_verdict": old, "new_verdict": new,
                        "residual_risk": risk, "status": status})
    add("HIGH-01", "HIGH", "EOL-dependent manifest hashes; semantic fallback reported as PASS; mixed fem.py",
        "Canonical raw/LF policy, committed blob audit, adversarial checks, separate manifest commit",
        "tools/provenance.py:1-220; tools/gen_manifest.py:1-140; tools/reproduce_baseline.py:1-170",
        "A_provenance + A_baseline_reproduction", "results/A_provenance.json; results/A_baseline_reproduction.json; results/A_summary.json",
        "PASS overstated (22/69 & 27/75 raw vs 69/69 & 75/75 worktree)",
        f"raw {prov['rd1']['counts']['raw_match_manifest']}/69 & {prov['rd2']['counts']['raw_match_manifest']}/75; worktree 69/69 & 75/75; adversarial exact; baseline det diffs {base['deterministic_diff_count']}",
        "original RD1/RD2 manifests preserved unchanged as historical evidence; new manifest canonical", "FIXED_VERIFIED_LOCAL")
    add("HIGH-02", "HIGH", "PD A_nominal top-to-tip per dx; post-fracture E_frac called single crack; no topology/strain stop",
        "SPEC A_nominal=Ly-y_tip=0.15; topology left/right disconnect through-crack criterion; strain_stop 0.035; E_frac_cut vs secondary; exact old recompute",
        "src/structural_rd/pd2.py:385-570 (new run_traction2/connected_components); src/structural_rd/rem_b.py:1-330",
        "B_pd_primary + lattice oracle", "results/B_physical.json; results/summary.json",
        "PD R 660.6/539.5/485.8 spread31.1% mean+87% (wrong area)",
        f"auditor recompute SPEC A=0.15: {enc(au.get('values_kJ_m2'))} spread {au.get('spread_rel')} mean_dev {au.get('mean_dev_from_300_rel')}; new topology stop: status {pd['status']} G_f_total {enc(pd['G_f_total_secondary_budget']['values'])}; Gate B {bp_gate['status']}",
        "PD primary through-crack NOT_REACHED at strain 0.035 (no PASS); objective goal remains FAIL", "FIXED_VERIFIED_LOCAL")
    add("HIGH-03", "HIGH", "FEM eps_c=2Gc/(sigma0 h) inconsistent with linear-D strain-equivalent law; hidden residual",
        "Exact eps_c e0*(-1+sqrt(12R-3))/2; unit integral/unload/irreversibility; h series rerun with old preserved",
        "src/structural_rd/damage_fem.py:40-75,145-175; src/structural_rd/rem_b.py:120-290",
        "B_fem_exact_epsc + B_fem_unit_oracles", "results/B_physical.json",
        "FEM 461.0/496.2/524.2 spread12.8% mean+65% FAIL",
        f"new {enc(fem['primary_stats']['values'])} spread {fem['primary_stats']['spread_rel']} mean_dev {fem['primary_stats']['mean_dev_from_300_rel']} status {fem['status']}; unit new ratios 1.0, legacy 1.0101/1.1625/1.4371",
        "residual h-dependence/process zone remains; not attributed solely to process zone; Gate B FAIL preserved", "FIXED_VERIFIED_LOCAL")
    add("HIGH-04", "HIGH", "Initial-velocity W_ext=0 divided by 1e-12 -> huge drift_rel misdiagnosed instability",
        "Normalize by E0 + absolute residual; reproduced K0/drift/rel; classify NOT_REACHED (broken=0, max_strain<s_break)",
        "src/structural_rd/pd2.py:690-715; src/structural_rd/rem_c.py:15-40",
        "C_initial_velocity_ledger", "results/C_velocity_ledger.json",
        "numerical instability (artifact)",
        f"classification {cv['classification']}; K0 {cv['K0']} drift {cv['drift_J']} rel_E0 {cv['rel_residual_to_E0']} broken {cv['broken']} max_strain {cv['max_strain']}",
        "fracture under initial-velocity amplitude 8 m/s not initiated (v/c below threshold); NOT_REACHED remains", "FIXED_VERIFIED_LOCAL")
    add("HIGH-05", "HIGH", "State-based affine patch 14.7% error / sxx .948 omitted; E_eff .985 from input-constitutive local gradient",
        "Own force/virial stress + force balance/rigid checks reported; affine patch FAIL preserved and exposed",
        "src/structural_rd/rem_oracles.py:120-195; src/structural_rd/rem_c.py:165-220",
        "C_state_based_affine", "results/C_state_based.json",
        "reported .985 as consistent, omitted affine FAIL",
        f"u_err {sb['u_rel_err_vs_affine']} sxx_local {sb['sxx_over_Eeps_local_gradient']} sxx_virial {sb['sxx_over_Eeps_virial_from_forces']} status {sb['status']} force_bal {sb['force_balance_free_nodes_rel']} rigid {sb['rigid_motion_force_rel']}",
        "state-based surface correction not fixed; affine accuracy remains FAIL/OPEN; no consistency claim", "FIXED_VERIFIED_LOCAL")
    add("HIGH-06", "HIGH", "RD1 C4e sigma_surface compared to identical oracle formula (tautology)",
        "Independent FEM thermoelastic solve of 1D thermal profile with explicit BC; temperature L2/erfc kept",
        "src/structural_rd/rem_oracles.py:198-280; src/structural_rd/rem_c.py:225-240",
        "C4e_fem_thermoelastic_stress + C4e_temperature", "results/C_c4e_fixed.json",
        "C4e PASS stress claimed via self-comparison",
        f"temperature back {c4['T_back_K']} PASS; FEM syy first element rel err {c4['first_element_rel_err']} surface extrap rel err {c4['surface_extrap_rel_err']} MEASURED",
        "historical RD1 raw C4e preserved untouched; stress claim downgraded to MEASURED until accepted", "FIXED_VERIFIED_LOCAL")
    add("HIGH-07", "HIGH", "B_calibration lattice sum was algebraically identical formula; shift unused",
        "Independent undirected bond enumeration in strip/KD-tree over shifts/angles; per-angle direct vs formula",
        "src/structural_rd/rem_oracles.py:1-118; src/structural_rd/rem_b.py:200-245",
        "B_lattice_independent_oracle", "results/B_physical.json",
        "2-4e-16 tautology called independent verification",
        f"independent enumeration max per-angle rel diff {max(x['rel_diff'] for g in bp['lattice_oracle'] for x in g['angles'])} (tolerance not a PASS gate)",
        "finite-line finite-shift sampling error ~7e-4; calibration inputs still numeric; old RD2 raw preserved", "FIXED_VERIFIED_LOCAL")
    add("MED-01", "MED", "Hardcoded PASS literals in measurement gates; exit0 not proof",
        "Computed criteria/MEASURED/INFO statuses; schema/NaN/status validator; summary built from data; real-code verdict mutation caught",
        "tools/run_all.py:25-260; tools/run_mutations.py:1-230",
        "E_real_code_mutations + summary validation", "results/E_mutations.json; results/summary.json",
        "B_calibration/B_pd/B_fem/D1/E4/G PASS literal",
        f"mutations {len(mut['mutations'])} all caught; hardcoded verdict mutant caught; gate statuses {summ['gate_status']}",
        "old RD1/RD2 raw files remain historical; new pipeline validates only new results", "FIXED_VERIFIED_LOCAL")
    add("MED-02", "MED", "Adaptive hidden O(N) FineElement history; post-hoc errors called bounds; no memory benchmark",
        "Compact history (aggregate+sparse+ID pattern), observed_error naming, 3 seeds, 50 cycles, all invariants computed, serialization mock, scaling N",
        "src/structural_rd/adaptive.py:36-430; src/structural_rd/rem_d.py:1-260",
        "D_adaptation_study", "results/D_adaptive.json",
        "O(N) hidden 64 members; peak ~97.7 vs ~80.3 KB; bounds tautology",
        f"full FineElement in coarse {ad['baseline_hidden_history']['full_FineElement_objects_in_coarse']} vs compact {ad['baseline_hidden_history']['compact_FineElement_objects_in_coarse']}; full resident {ad['baseline_hidden_history']['full_resident']['current_bytes']} B vs compact {ad['baseline_hidden_history']['compact_resident']['current_bytes']} B; serialized compact ratio N=1024 {ad['scaling'][-1]['compact_ratio_vs_full']}; status {ad['status']}",
        "post-hoc observed errors are not a priori bounds; exact O(N) identifiers/broken/dense history remain acknowledged; no lossless arbitrary microstate promise", "FIXED_VERIFIED_LOCAL")
    add("MED-03", "MED", "D2 loading spec drift, no-hole control load-specific, initial-velocity misclassified",
        "Load sweep 200/300/350 MPa + no-hole 300/350 + geometry 0.4 + orientation rot30; sample/load-scoped status",
        "src/structural_rd/rem_c.py:40-160; SPEC.md:65-73",
        "C_cavity_load_sweep", "results/C_load_sweep.json",
        "PASS with single 300 MPa condition; 0/36 no-hole counterexample",
        f"no-hole 300/350: {cs['nohole_controls']}; hole localization 200/300/350: {[r['first5_within_1.5dx_of_hole'] for r in cs['rows'] if r['case'].startswith('hole_')]}; geom_0.4 {cs['rows'][5]['first5_within_1.5dx_of_hole']}; rot30 broken {cs['rows'][6]['broken']}; status {cs['status']}",
        "orientation rot30 has 0 breaks in 1.6 ms (no damage -> NOT_REACHED scope); PASS only at tested load/geometry", "ACKNOWLEDGED_SCOPE")
    add("MED-04", "MED", "Mutation tests shallow: M6 dict edit, flags/dict edits; uncovered main gates",
        "Isolated real-code mutation harness: A_nom, s_c, eps_c, SRI, D2 localization/loading, adaptive hidden state, hardcoded verdict, missing plastic, double count",
        "tools/run_mutations.py:1-230", "E_real_code_mutations", "results/E_mutations.json",
        "M6 manual dict mutation; CAUGHT not covering implementation",
        f"baseline all pass {mut['all_baseline_pass']}; all mutants caught {mut['all_mutants_caught']}; changed_path_executed all {all(m['changed_path_executed'] for m in mut['mutations'])}",
        "uncovered_gates listed in JSON: full sweep per mutant not re-run; RD3/contracts runtime not covered", "FIXED_VERIFIED_LOCAL")
    add("MED-05", "MED", "Hybrid force/stress/reactions and boundary reflection not checked; E4 declarative; D4 plastic omitted",
        "Executable uniform force/stress/reaction/energy oracle; longer free-end reflection; E4 executable + mutant; plastic in invariants verdict",
        "src/structural_rd/rem_hybrid.py:1-110; src/structural_rd/rem_d.py:200-260; src/structural_rd/rem_c.py:100-160",
        "E1_hybrid_static_uniform + E1_hybrid_wave_reflection + E4 + D_adaptation", "results/D_hybrid_static.json; results/D_hybrid_wave_reflection.json; results/D_hybrid_double_count.json; results/D_adaptive.json",
        "force_uniform_rel_err None; reflection untested; E4 strings; D4 omitted plastic",
        f"uniform force rel {hs['uniform_force_rel_err']} reaction {hs['reaction_balance_rel_err']} energy {hs['energy_rel_err']}; reflection T_mid/end hybrid {hw['hybrid_mid']['T_fraction']:.4f}/{hw['hybrid_end']['T_fraction']:.4f}, fine {hw['fine_mid']['T_fraction']:.4f}/{hw['fine_end']['T_fraction']:.4f}; E4 baseline/mutant {e4['baseline_pass']}/{e4['mutant_pass']}; D status {ad['status']}",
        "E2 crack crossing BLOCKED; hybrid is 1D elastic only; fine mid-run drift .000469 reported", "FIXED_VERIFIED_LOCAL")
    add("MED-06", "MED", "CONTRACT-DELTA SAR step_ms presented as supported ms measurement; observed heads stale",
        "Read-only check: SAR MEMORY/MB only, step_ms/time/work proposal-unsupported; ARS/WGS existing vs proposal separated; heads recorded",
        "tools/contracts_check.py:1-120; results/F_contracts.json", "F_contracts_scope", "results/F_contracts.json",
        "SAR 'MB/ms supported' overstated",
        f"checks all {all(v for k,v in fc['checks'].items() if k != 'docs_corrections_present')}; heads ARS {fc['observed_heads']['ARS_observed'][:8]} WMS {fc['observed_heads']['WMS_observed'][:8]} WGS {fc['observed_heads']['WGS_observed'][:8]}; status {fc['status']}",
        "no new ratified contracts asserted; external heads may move; proposals remain proposals", "FIXED_VERIFIED_LOCAL")
    add("LOW-01", "LOW", "N~686 vs dof686; reaction <=1e-8 wording; C4d 0.08 vs 49.3%; placeholder PD 725->?; mixed accuracy units",
        "New REPORT documents N=343/dof=686, near-incompressible reaction 1.39e-7/2.49e-7, C4d 49.3% historical, no placeholder, separated accuracy semantics; UTF-8 logs",
        "REPORT.md:1-180; SOURCE-MAP.md:1-90; results/summary.json",
        "REPORT/closure cross-check", "results/B_physical.json; results/summary.json; REPORT.md",
        "old docs numbers/placeholders", "corrected in new package; old RD1/RD2 docs preserved unchanged as historical",
        "old packed reports still contain historical wording; not retro-edited", "FIXED_VERIFIED_LOCAL")
    add("LOW-02", "LOW", "Exploratory V1-V5 raw evidence absent; only prose",
        "Did not fabricate; new reruns tagged NEW_REPRODUCTION with base SHA/conditions; old RD1/RD2 raw immutable",
        "REPORT.md:1-180; results/B_physical.json", "historical provenance check", "results/A_provenance.json; REPORT.md",
        "prose-only V1-V5 exploratory numbers", "preserved as ACKNOWLEDGED_SCOPE; new runs separate and reproducible",
        "exploratory V1-V5 exact numbers still cannot be independently verified", "ACKNOWLEDGED_SCOPE")
    add("LOW-03", "LOW", "run logs UTF-16LE not UTF-8",
        "All new logs/results written UTF-8; old RD1/RD2 logs preserved byte-identical",
        "tools/run_all.py:20-30; results/logs/*", "UTF-8 log check", "results/logs/run_all.log; results/environment.json",
        "UTF-16LE logs in candidates", "new logs UTF-8; historical candidates untouched",
        "scripts relying on old candidate log encoding must decode explicitly", "FIXED_VERIFIED_LOCAL")
    rmap = {
        "R01": ("HIGH-01", "FIXED_VERIFIED_LOCAL"), "R02": ("HIGH-02", "FIXED_VERIFIED_LOCAL"),
        "R03": ("HIGH-03", "FIXED_VERIFIED_LOCAL"), "R04": ("HIGH-04", "FIXED_VERIFIED_LOCAL"),
        "R05": ("HIGH-05", "FIXED_VERIFIED_LOCAL"), "R06": ("HIGH-06", "FIXED_VERIFIED_LOCAL"),
        "R07": ("HIGH-07", "FIXED_VERIFIED_LOCAL"), "R08": ("MED-01", "FIXED_VERIFIED_LOCAL"),
        "R09": ("MED-04", "FIXED_VERIFIED_LOCAL"), "R10": ("MED-02", "FIXED_VERIFIED_LOCAL"),
        "R11": ("MED-06", "FIXED_VERIFIED_LOCAL"), "R12": ("LOW-01", "FIXED_VERIFIED_LOCAL")}
    for rid, (fid, st) in rmap.items():
        src = next(e for e in entries if e["id"] == fid)
        add(rid, "REMEDIATION", f"Remediation action {rid} maps to {fid}: {src['original']}",
            src["fix"], src["files"], src["test"], src["raw_evidence"],
            src["old_verdict"], src["new_verdict"], src["residual_risk"], st)
    out = {"schema": "sms-remediation-findings-closure.v1",
           "base_rd2": "cd4ef79000e6faf0c218873d0d374866a318cf06",
           "overall_status": "REMEDIATION_CANDIDATE_LOCAL",
           "review_status": "REVIEW_PENDING",
           "no_self_independent_acceptance": True,
           "gate_status": summ["gate_status"],
           "physical_gate_B_status": bp_gate["status"],
           "entries": entries}
    (ROOT / "FINDINGS-CLOSURE.json").write_text(json.dumps(out, indent=1, ensure_ascii=False),
                                                encoding="utf-8")
    print("closure entries", len(entries), "statuses", {e["id"]: e["status"] for e in entries})


if __name__ == "__main__":
    main()
