#!/usr/bin/env python3
"""Assemble FINDINGS.json, NATIVE_REMEDIATION_GAP.json, ACCEPTANCE_MATRIX.json
and INPUT_LOCK.json for MASTER-INDEPENDENT-AUDIT-1 from raw audit evidence."""
from __future__ import annotations

import json
import os
import platform
import subprocess
import sys

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(PKG, "raw")

SHA = {
    "remediation": "7016de187604435bdc189cac953cd2180f09c3b6",
    "successor": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
    "predecessor": "ca49a8b7b7cafe372bc7dc6d412b109415dceff6",
    "native_baseline": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
    "crafting_rd1": "84bee5b0e666a9d4793b08fbceccc934ec4dc1cc",
    "em_rd1": "3e2d2f22dbdbec86256a8d70f9005b134cebf7ca",
    "sms_ref": "61db3d35afb327d8b1f58fd684670a540488e424",
    "sms_native": "6f23e8ea053966f849fe56a5455922e5de360998",
    "water_rd3": "b51c5ea7ffdfee5ab50e67fe00222ff0438707aa",
    "matter_native": "e781300f8fdd00273754effaecbd5ed22f3efcef",
    "spacetime_rd1": "70bbb4dee3bbc1c141781c2b3cb42a19bcac05f3",
}


def load(rel):
    with open(os.path.join(RAW, rel), encoding="utf-8") as f:
        return json.load(f)


def dump(name, obj):
    p = os.path.join(PKG, name)
    with open(p, "w", encoding="utf-8", newline="\n") as f:
        json.dump(obj, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")


def main():
    ind = load("independent_checks.json")
    mut = load("e17_e24_mutations.json")
    rep = load("replay/replay_compare.json")
    lockraw = load("lock/lock_manifest_verification.json")

    findings = [
        {
            "id": "F-AUD-01",
            "severity": "CRITICAL",
            "status": "PROVEN_DEFECT",
            "title": "Remediation OVERALL PASS/exit 0 is fail-open: surviving mutations and FAIL rows ignored",
            "exact_sha": SHA["remediation"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/scripts/run_remediation.py:51-59",
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:18-19,71-110,145-153",
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:236-295,495-496,568-586",
                "Game/docs/MASTER-REMEDIATION-1/SPEC.json (fail_criteria)",
            ],
            "minimal_reproducer": "python -B scripts/replay_compare.py (extracts exact commit to disposable copy and reruns run_remediation.py); exit=0, OVERALL PASS, raw/mutations/sms_crack_band.json = {overdrive_in_Gf: killed=false, fixed_epsf_mesh: killed=false}; raw/mutations/spacetime_s06.json = {quadrupole_off: killed=false}; raw/after/sms_pd_high04_07.json = 3 rows verdict=FAIL",
            "expected": "SPEC.fail_criteria: any mutation survivor or oracle mismatch -> FAIL; per-row FAIL must not be hidden inside a PASS section",
            "actual": "run_summary.json status=PASS, exit code 0, all 7 sections pass=true; crack mutations 0/2 killed; spacetime mutation killed=false; PD rows all verdict=FAIL; matter_em mutations hardcoded killed=true (lib:495-496); water has literal True checks (lib:375,381)",
            "rationale": "Fail-open aggregation lets source-gate PASS be consumed as acceptance evidence even though the frozen criteria and raw outputs say FAIL; violates fail-closed requirement.",
            "affected_systems": ["MASTER-REMEDIATION-1 aggregator", "R01", "R02", "R04", "R05", "R07"],
            "recommended_fix": "Aggregate checks AND mutations AND row verdicts through one fail-closed rule; remove hardcoded True checks and killed literals; make mutation argument effective; return non-zero on any survivor or FAIL row; never label summary PASS when retained FAILs exist (use PARTIAL/BLOCKED).",
            "blocks_integration": True,
            "evidence": [
                "raw/replay/replay_compare.json",
                "raw/independent_checks.json#R01_crack_band",
                "raw/independent_checks.json#R02_pd_high04_07",
                "raw/independent_checks.json#R04_matter_em_thermal",
                "raw/independent_checks.json#R05_spacetime",
            ],
        },
        {
            "id": "F-AUD-02",
            "severity": "CRITICAL",
            "status": "PROVEN_DEFECT",
            "title": "R01 crack-band coupon is a changed synthetic model, not original E3/E06; ledger oracle is circular",
            "exact_sha": SHA["remediation"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:33-35,71-114",
                "Game/docs/MASTER-REMEDIATION-1/raw/after/sms_crack_band.json",
                "Game/docs/STRUCTURAL-REFERENCE-RD-1/results/raw/E3_fracture_gc.json",
                "Game-Source-Game-SMS/SmsFEMFracture.cpp:12 (original native: Gc=300e3, sigma0=30e6)",
                "Game-Source-Game-SMS/SmsFEM.h:143-149",
            ],
            "minimal_reproducer": "Compare SPEC.json crack_band parameters to original E3 raw and compare raw/after rows: W_ext == reported == fracture_dissipation for every row; elastic/kinetic/plastic == 0; numerical residual == 0; mutation argument test in independent_checks returns identical output",
            "expected": "Close original E3/E06: restore original materials, load, geometry, nominal A=0.15 m2, Gc~300 kJ/m2, three original resolutions, actual stress-strain/work ledger separating stored/released/dissipated/overdrive/residual, through-crack check, no model substitution",
            "actual": "Parameters changed: Gf=120 vs original Gc=300000 J/m2 (2500x), ft=3 MPa vs sigma0=30 MPa (10x), mesh h=[0.03,0.015,0.0075] vs original dx=[0.04,0.025,0.02]; 1D exponential integral substituted for original lattice/FEM; original E3 remains FAIL (through_crack=false, Gf/Gc=0.683/0.767/0.812 in raw); candidate W_ext is assigned equal to reported and residual=reported-fracture=0 by construction; partial ligament=0.5*A_nom hardcoded; mutations ignored because candidate calls mut() on global MUTATION instead of its mutation argument",
            "rationale": "Changing material/fracture parameters and the constitutive/geometry model is a new coupon, not closure of the old blocker; circular energy ledger cannot establish storage/release/dissipation separation.",
            "affected_systems": ["SMS R01", "E3", "E06", "HIGH02/HIGH03"],
            "recommended_fix": "Keep original E3/E06 fixture and parameters; implement actual stress-strain/work accounting with independent energy buckets; do not derive W_ext from reported Gf; compute ligament from geometry; retain FAIL_NO_THROUGH_CRACK until through-crack exists; fix mutation injection and include mutations in pass.",
            "blocks_integration": True,
            "evidence": ["raw/independent_checks.json#R01_crack_band", "raw/replay/replay_compare.json"],
        },
        {
            "id": "F-AUD-03",
            "severity": "CRITICAL",
            "status": "PROVEN_DEFECT",
            "title": "R02 HIGH04 fixture is a new 1D chain with FAIL rows; HIGH05/06/07 are tautologies with no raw evidence; native HIGH04 ledger OPEN",
            "exact_sha": SHA["remediation"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:158-236,238-296",
                "Game/docs/MASTER-REMEDIATION-1/raw/after/sms_pd_high04_07.json",
                "Game-Source-Game-SMS/SmsTestsAudit.cpp:81-104",
                "Game-Source-Game-SMS/SmsCriteria.h:63-72",
            ],
            "minimal_reproducer": "Inspect raw/after/sms_pd_high04_07.json (3 rows verdict=FAIL; residual -1.47e-4/-3.47e-5/-8.45e-6 J > own 1e-6 J verdict threshold); inspect independent_checks high05/06/07; raw/after has no high05/high06/high07 keys",
            "expected": "Reproduce original HIGH04 dynamic state-based PD ledger with W_ext=0, energy before/after, momentum/angular momentum, dt/2 and dt/4 refinement, break history, no artificial dissipation; HIGH05 independent affine test; HIGH06 independent thermal BC solve; HIGH07 independent lattice enumeration/integration; keep native ledger OPEN until compiled/proven",
            "actual": "1D velocity-Verlet linear bond chain with invented constants (n=40,m=0.01,k=2e5,grad=10,drift=0.5); all 3 rows own verdict FAIL although suite passes using 1e-3*KE_start threshold and ignoring row verdict; L computed as fake -0.4*p_x for purely 1D motion; HIGH05 compares F(b-a) to itself; HIGH06 compares -E*alpha*dT to same formula; HIGH07 compares algebraically identical dispersion expression; no raw evidence for HIGH05/06/07; original native HIGH04 is NOT_REACHED broken=0 and full RD-2 ledger not ported",
            "rationale": "A toy 1D fixture and tautological oracles do not demonstrate the original PD/physics gates; ignoring own FAIL verdicts is a false pass.",
            "affected_systems": ["SMS R02", "HIGH04", "HIGH05", "HIGH06", "HIGH07"],
            "recommended_fix": "Port/retain original HIGH04 state-based PD fixture with real 2D/3D momentum and angular momentum and dt/2,dt/4 convergence; rewrite independent oracles (thermal FEM solve, explicit BC, independent crossing enumeration, PD force/virial); include row verdict in pass; keep native ledger OPEN until Codex build/test.",
            "blocks_integration": True,
            "evidence": ["raw/independent_checks.json#R02_pd_high04_07", "raw/replay/replay_compare.json"],
        },
        {
            "id": "F-AUD-04",
            "severity": "HIGH",
            "status": "PROVEN_DEFECT",
            "title": "R03 water FAIL is truthfully retained, but kernel 'Shepard correction' is a no-op and error-path checks are literal True",
            "exact_sha": SHA["remediation"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:301-391",
                "Game/docs/MASTER-REMEDIATION-1/raw/after/water_am.json",
                "Game-WaterAdaptiveRD3/.../raw/rd3_results.json (C_stability.C1, E_mixed_resolution.M1, C8_floating_body)",
            ],
            "minimal_reproducer": "Recompute density_profile(False,False), (True,False), (True,True): boundary_no_shepard surface=917.4311926605506 deficiency=0.08256880733944945; boundary_shepard identical; baseline without boundary=563.5648754914811 deficiency=0.4364351245085189. The reported improvement changes both with_boundary and shepard; shepard branch rho0*(sum/full) equals m*sum with m=rho0/full.",
            "expected": "Reproduce original RD3 S1/mixed FAIL by running solver; independently verify kernel consistency/conservation/pressure gradient/free surface/tilted hydrostatic; test no hidden clamp/damping and invalid inputs on real code paths; keep FAIL and C8 NOT_RUN/OPEN",
            "actual": "Baseline values 0.1364/0.0884 m/s and 611.608/191.1853 m/s2 confirmed against RD3 raw and FAIL retained truthfully; however values are hardcoded literals in lib:303-309, not solver execution; Shepard branch is mathematically identical to m*sum, only extra boundary particles reduce deficiency (confounded two-variable change); no pressure gradient/conservation/tilted hydrostatic tests; stale_epoch/nonfinite/invalid_dt/coincident/no_hidden_clamp/full_dfsp checks are literal True/trivial; split/merge 16.8 J independently confirmed and separate from heat (good); C8 NOT_RUN confirmed in RD3 raw; full DFSPH and projection loss OPEN",
            "rationale": "Kernel claim and error-path coverage overstate what the code executes; physical hydrodynamics remains unresolved as retained FAIL.",
            "affected_systems": ["Water R03", "S1", "S5 mixed", "C8"],
            "recommended_fix": "Replace confounded 1D kernel demo with controlled boundary/shepard variant comparison and conservation/pressure-gradient/tilted-hydrostatic tests; drive checks from real solver runs or mark them NOT_RUN; keep S1/S5 FAIL retained and C8 NOT_RUN.",
            "blocks_integration": True,
            "evidence": ["raw/independent_checks.json#R03_water", "raw/replay/replay_compare.json"],
        },
        {
            "id": "F-AUD-05",
            "severity": "MEDIUM",
            "status": "PROVEN_DEFECT",
            "title": "R04 WATER_PROFILE_OPEN is correctly owner-deferred, but cited 334000 fallback location is misattributed",
            "exact_sha": SHA["remediation"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/ROOT_CAUSE.md",
                "Game/docs/MASTER-REMEDIATION-1/raw/before/matter_em_thermal.json",
                "Game-WaterAdaptiveRD3/Game/Source/Game/Materials/MaterialProfile.cpp (289 lines; line 290 does not exist; no 334000)",
                "Game-WaterAdaptiveRD3/Game/Source/Game/Materials/MaterialProfile.h:174-188 (MakeWaterProfile uses TerraWaterCatalog 273/373/350016)",
                "Game-WaterAdaptiveRD3/Game/Source/Game/Materials/MaterialProfile.h:278-294 (MakeIceProfile: 273.15/373.15/334000 at lines 285,286,290)",
                "Game-WaterAdaptiveRD3/Game/Source/Game/Materials/TerraWaterCatalog.h:11-14",
                "Game-WaterAdaptiveRD3/Game/docs/data/materials.csv:3400",
            ],
            "minimal_reproducer": "Read MaterialProfile.cpp full file (289 lines, no 334000) and MaterialProfile.h:285-290; parse CSV line 3400 header row Water=273/373/350016; production consumer scan shows 273.15 (16), 373.15 (8), 334000 (5), 350016 (22) occurrences across Game/Source",
            "expected": "Accurate path:line and semantics for the 334000 value; identify all consumers, units and save migration",
            "actual": "334000 is MakeIceProfile's latent heat of fusion at MaterialProfile.h:290, not a MaterialProfile.cpp:290 water fallback; real dual authority persists (catalog/water 273/373/350016 vs tests 273.15/373.15 and ice 334000); owner options A/B/C documented, not ratified by auditor; no versioned save migration found/audited; matter_em MNA oracle is formula vs literal 8, joule_twice/unit_x100 mutations hardcoded killed=True (lib:495-496); reaction 0.75 mol and RC closure independently confirmed",
            "rationale": "Wrong file/path in evidence hides that the mismatch is Ice-vs-Water profile discontinuity, not a water fallback; owner decision remains open.",
            "affected_systems": ["Matter/EM R04", "WATER_PROFILE_OPEN", "Materials/MaterialProfile"],
            "recommended_fix": "Correct evidence path and semantics; document MakeIceProfile vs MakeWaterProfile/Catalog authority; decide owner option and migration explicitly; replace tautological MNA/mutation checks with independent solver/mutations; keep production unchanged until ratified.",
            "blocks_integration": False,
            "evidence": ["raw/independent_checks.json#R04_matter_em_thermal"],
        },
        {
            "id": "F-AUD-06",
            "severity": "HIGH",
            "status": "PROVEN_DEFECT",
            "title": "R05 synthetic quadrupole benchmark does not reproduce original failure mode; mutation survives and aggregator ignores it",
            "exact_sha": SHA["remediation"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:511-586",
                "Game/docs/MASTER-REMEDIATION-1/raw/after/spacetime_s06.json",
                "Game/docs/MASTER-REMEDIATION-1/raw/mutations/spacetime_s06.json",
                "Game-SpacetimeFieldsRD1/.../raw/S06.json",
            ],
            "minimal_reproducer": "Independent direct sum on remediation synthetic cloud: monopole p95=0.00922739 (<0.01 already), quadrupole p95=0.00165525; quadrupole_off killed=false; run_spacetime pass=all(checks.values()) ignores mutations; three literal True checks at lib:574-577",
            "expected": "Original S06 threshold 1% and scaling 1.5 unchanged; quadrupole candidate rerun on original/adversarial distributions and workload; fail-closed on mutation survivor; Python timing not GPU performance",
            "actual": "Original S06 FAIL confirmed (monopole p95 2.3879% > 1%, tree slope 1.5328 > 1.5); synthetic cloud yields monopole already below 1% (0.923%) so it cannot test the original failure mode; p95 uses 45th of 48 (93.75 percentile) not 95th; baseline slope only copied as literal; hardcoded True checks for clock/portal/WMS; quadrupole_off mutation survives (killed=false) and is excluded from pass; independent audit adversarial clouds: cube corners m/q=0.925%/0.925%, line x=1.626%/0.033%, two clusters=0.006%/0.000% (quadrupole held on these three fixtures, but not on original workload)",
            "rationale": "Synthetic result cannot be promoted to S06 closure; surviving mutation with exit 0 violates fail-closed; no GPU/native measurement.",
            "affected_systems": ["Spacetime R05", "S06", "clock/portal scoped checks"],
            "recommended_fix": "Run quadrupole candidate on original S06 workload plus adversarial distributions with proper p95 percentile; measure scaling independently; include mutations in acceptance; report Python timing only as timing.",
            "blocks_integration": True,
            "evidence": ["raw/independent_checks.json#R05_spacetime", "raw/replay/replay_compare.json"],
        },
        {
            "id": "F-AUD-07",
            "severity": "HIGH",
            "status": "OPEN",
            "title": "R06 native remediation transfer is absent; six native candidates remain source-only with BUILD/CPP_TEST/UE/RUNTIME NOT_RUN",
            "exact_sha": SHA["remediation"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/raw/after/native_static.json",
                "Game-Source-Game-SMS/SmsFEMFracture.cpp:12; SmsFEM.h:143-149; SmsTestsAudit.cpp:81-160",
                "Game-Structural-Matter-Native-1/Game/Source/Game/SMS/PORT_MATRIX.json (E3/HIGH04/HIGH05 gaps)",
                "NATIVE_REMEDIATION_GAP.json (this audit)",
            ],
            "minimal_reproducer": "python -B scripts/verify_lock.py: 16/16 candidate HEAD clean/locked; git diff parent..remediation and remediation..successor shows only Game/docs additions; no C++ remediation port; independent_checks R06_native_static confirms bStaminaResourcePresent=false at Transition.cpp:200 (only 4 refs), Reaper only comment AI.h:36, unordered containers 0 tokens",
            "expected": "Produce NATIVE_REMEDIATION_GAP.json with per-finding original SHA/path:line, Python algorithm, current C++, missing transfer, minimal patch scope, Codex test, dependencies; do not write patches in checked sources; no compile claim",
            "actual": "No Python remediation algorithm is transferred to C++; native candidates unchanged; static checks do not prove determinism or ABI/UHT; LOD budget 350, WMS copper-only, SAR/SPF mismatch, ARS/GPU lease, water profile and unratified contracts remain open; bStaminaResourcePresent=false and no Reaper special-case confirmed statically only",
            "rationale": "Remediation exists only as scoped Python reference; integration cannot be accepted until Codex compiles/tests native ports.",
            "affected_systems": ["R06", "six native candidates", "cross-system adapters"],
            "recommended_fix": "Use NATIVE_REMEDIATION_GAP.json to port minimal scoped changes into SMS/Character/Water/Matter/Spacetime/Coupling with default OFF; compile GameEditor in Codex and run exact automation tests; keep production activation forbidden.",
            "blocks_integration": True,
            "evidence": ["raw/lock/lock_manifest_verification.json", "raw/independent_checks.json#R06_native_static", "NATIVE_REMEDIATION_GAP.json"],
        },
        {
            "id": "F-AUD-08",
            "severity": "HIGH",
            "status": "PROVEN_DEFECT",
            "title": "R07 successor E17-E24 duplicate S17-S24 toy checks; 7 substantive audit mutations SURVIVE",
            "exact_sha": SHA["successor"],
            "path_line": [
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/tests/harness/successor.py:27-38",
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:660-746",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/raw/E17.json..E24.json",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/scripts/run_all.py:22-47",
            ],
            "minimal_reproducer": "python -B scripts/audit_mutations_e17_e24.py: 7 SURVIVED mutations across E18-E24; E17 killed only when real write path modeled; E17-E24 raw each have 1 check and identical shared output payload; legacy_key=S17..S24 directly calls same remediation_lib:run_new_scenarios",
            "expected": "At least one substantive new mutation per E17-E24 (partial write rejection, stale/duplicate side effect, dual ownership, save loses pending, energy applied twice, clock/portal mismatch, topology split loses conserved quantity, budget drops/duplicates); state before/after, real side effects, independent oracles, negative controls; no test weakening on survival",
            "actual": "E17-E24 are not 8 additional independent scenarios: they are one-to-one wrappers around S17-S24 with one boolean each; outputs are the same 4-key common detail dict; audit mutations: E17 partial_write_on_rejection KILLED, E18 duplicate_side_effect SURVIVED, E19 dual_ownership SURVIVED, E20 save_drops_pending SURVIVED, E21 energy_side_effect_twice SURVIVED, E22 clock_portal_mismatch SURVIVED, E23 momentum_L_lost SURVIVED, E24 identity_corruption_same_counts SURVIVED; negative controls (stale_accepted, mass_leak, reload_epoch_corrupt, energy_ledger_twice, portal_double_accept, mass_loss, backlog_drop, deferred_duplicate) KILLED. E01-E16 + 16 old mutations replay reproduced (24/24 PASS, 16/16 killed) in CPU scope only",
            "rationale": "The successor's PASS and 16/16 mutation claim cover only old E01-E16; E17-E24 do not test real transaction/persistence/topology/budget state and miss substantive defects.",
            "affected_systems": ["R07", "CROSS-SYSTEM-COUPLING-NATIVE-2 E17-E24", "D2/D3/D10/D11 contracts"],
            "recommended_fix": "Implement real stateful E17-E24 tests with side-effect oracles and executable mutations; report SURVIVED honestly; do not count E17-E24 as 16 independent scenarios; keep coupling C++ uncompiled/NOT_RUN.",
            "blocks_integration": True,
            "evidence": ["raw/e17_e24_mutations.json", "raw/replay/replay_compare.json"],
        },
        {
            "id": "F-AUD-09",
            "severity": "MEDIUM",
            "status": "PROCESS_FINDING",
            "title": "Manifests are strict and verified, but include wall-clock timing fields so exact replay breaks manifest verification",
            "exact_sha": SHA["remediation"] + " / " + SHA["successor"],
            "path_line": [
                "Game/docs/MASTER-REMEDIATION-1/scripts/verify_manifest.py:46-48 (LF-only check)",
                "Game/docs/MASTER-REMEDIATION-1/raw/run_summary.json (elapsed_s)",
                "Game/docs/MASTER-REMEDIATION-1/raw/after/sms_pd_high04_07.json (elapsed_s per row)",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/raw/all_results.json (elapsed_s, python)",
            ],
            "minimal_reproducer": "Exact-commit extraction into disposable copy + replay: remediation 44 files verified before replay, 22 raw files IDENTICAL, 3 TIMING_ONLY_DIFF; successor 70 files verified before, 25 IDENTICAL, 1 TIMING_ONLY_DIFF; verify_manifest_after exits 1 due to timing-bearing raw files",
            "expected": "Deterministic evidence and timings separated; raw evidence reproducible byte-for-byte; manifest self-exclusion/LF/path checks complete",
            "actual": "Manifest strict checks pass before replay (44/70 files, LF-only no fallback, self-excluded, no bad paths/symlinks); deterministic numeric fields equal on replay; timing fields (elapsed_s in 3 remediation raw files and successor all_results) are hashed and change every run; verify_manifest has no explicit symlink/traversal check (package currently has no symlinks/bad paths); evidence_provenance.json contains absolute Windows paths",
            "rationale": "Reproducibility evidence should separate deterministic outputs from timings; do not restore originals or hide diffs to fake replay.",
            "affected_systems": ["manifest/reproducibility process", "MASTER-REMEDIATION-1", "CROSS-SYSTEM-COUPLING-NATIVE-2"],
            "recommended_fix": "Split timings into separate non-hashed/optional file or exclude timing fields from deterministic raw evidence; add symlink/path traversal guard; use repo-relative paths in provenance; keep manifest strict.",
            "blocks_integration": False,
            "evidence": ["raw/replay/replay_compare.json", "raw/lock/lock_manifest_verification.json"],
        },
    ]
    dump("FINDINGS.json", {
        "schema": "master-independent-audit-1.findings.v1",
        "audit_verdict": "BLOCKED_REVIEW",
        "findings": findings,
    })

    # NATIVE_REMEDIATION_GAP
    gaps = [
        {
            "finding_id": "R01",
            "title": "Crack-band E3/E06 closure not ported; Python reference is a changed coupon",
            "original_sha": SHA["sms_ref"],
            "native_sha": SHA["sms_native"],
            "path_line": [
                "Game-Structural-Reference-RD-1/Game/docs/STRUCTURAL-REFERENCE-RD-1/results/raw/E3_fracture_gc.json (Gc=300000, sigma0=30e6, A=0.15, dx=[0.04,0.025,0.02])",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsFEMFracture.cpp:12-16 (SmsFemEpscSource)",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsFEM.cpp:151-152, SmsFEMFracture.cpp:384-404",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsFEM.h:143-170",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsLatticeFracture.cpp:76-242",
            ],
            "fixed_python_algorithm": "MASTER-REMEDIATION-1/src/python/remediation_lib.py:71-114 crack_band_candidate (eps_f-eps0=Gf/(ft*h), exponential softening) + raw/after/sms_crack_band.json",
            "current_cpp_implementation": "RD-1 V1 crack-band source model with Gc=300 kJ/m2 and Sigma0=30 MPa; E3 FAIL preserved, through_crack=false; no new Python algorithm ported; SmsFemPostPeakCandidate is ExperimentalUnverified/Blocked",
            "missing_transfer": "Aligned original E3/E06 closure with unchanged material/load/geometry/parameters, actual ligament geometry, through-crack detection, non-circular stress-strain/work ledger, mutation-effective harness; Python coupon itself must not be promoted",
            "minimal_patch_scope": "SMS/SmsFEMFracture.cpp, SMS/SmsFEM.cpp, SMS/SmsFEM.h (test-only candidate), SMS/SmsTestsFracture.cpp; keep E3 source FAIL unless independently proven; no production runtime",
            "test_for_codex": ["Game.SMS.Native.E3FixedNominalGc", "Game.SMS.Native.E3PostPeakCandidateIsolated", "Game.SMS.Native.High02NominalGf", "Game.SMS.Native.High03CrackBandIntegral"],
            "dependencies": ["STRUCTURAL-REFERENCE-RD-1 @ " + SHA["sms_ref"], "BUILD/CPP_TEST NOT_RUN until Codex"],
        },
        {
            "finding_id": "R02",
            "title": "HIGH04-HIGH07: Python toy/tautologies not ported; native HIGH04 ledger gap",
            "original_sha": SHA["sms_native"],
            "native_sha": SHA["sms_native"],
            "path_line": [
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsTestsAudit.cpp:81-160 (High04..High07)",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsCriteria.h:63-72 (SmsResidualToE0/SmsClassifyVelocityLedger)",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsPeridynamics.h:48-68 (state-based PD)",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsStateBasedPD.cpp",
                "Game-StructuralMatterNative-1/Game/docs/STRUCTURAL-MATTER-NATIVE-1/PORT_MATRIX.json (HIGH-04 PARTIAL; full 30000-step kernel not ported)",
            ],
            "fixed_python_algorithm": "remediation_lib.py:158-296 run_pd/run_pd_suite (1D linear bond chain + tautological HIGH05/06/07)",
            "current_cpp_implementation": "Native HIGH04 test is NOT_REACHED broken=0 with helper only; native HIGH05 exposes preserved FAIL ~14.7%; HIGH06 native thermoelastic FEM; HIGH07 native independent crossing oracle; Python fixes/tautologies not ported and not accepted",
            "missing_transfer": "Full dynamic state-based PD velocity-ledger kernel (30000-step) with real dt refinement/W_ext=0/p+L; independent HIGH05/06/07 oracles; row verdict aggregation; native test execution",
            "minimal_patch_scope": "SMS/SmsStateBasedPD.cpp, SMS/SmsPeridynamics.cpp/.h, SMS/SmsCriteria.h, SMS/SmsTestsAudit.cpp; test-only, default Off/unwired",
            "test_for_codex": ["Game.SMS.Native.High04VelocityLedger", "Game.SMS.Native.High05StateBasedAffine", "Game.SMS.Native.High06ThermalOracle", "Game.SMS.Native.High07LatticeOracle", "Game.SMS.Native.E4ImpactFracture"],
            "dependencies": ["STRUCTURAL-MATTER-RD-2", "STRUCTURAL-MATTER-NATIVE-1 @ " + SHA["sms_native"], "Codex GameEditor build/tests"],
        },
        {
            "finding_id": "R03",
            "title": "Water S1/S5/C8 native candidate unchanged; scoped kernel/split-merge reference only",
            "original_sha": SHA["water_rd3"],
            "native_sha": SHA["water_rd3"],
            "path_line": [
                "Game-WaterAdaptiveRD3/Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/src/cpp/WaterDfsphR3.h:42-46,87-174",
                "Game-WaterAdaptiveRD3/Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/src/cpp/WaterDfsphR3.cpp:441-460 (Xsph),501-648 (StepOuter)",
                "Game-WaterAdaptiveRD3/Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/src/cpp/WaterTransferLedger.h",
                "Game-WaterAdaptiveRD3/Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/raw/rd3_results.json (C1, M1, C8 NOT_RUN)",
            ],
            "fixed_python_algorithm": "remediation_lib.py:301-391 run_water (hardcoded baseline + confounded 1D kernel + split/merge 16.8 J)",
            "current_cpp_implementation": "WaterDfsphR3 research candidate unchanged; V0/V2 vmax 0.1364/0.0884 > 0.01; V1/V2 mixed accel 611.608/191.1853 > 0.981; C8 NOT_RUN; no production stepping",
            "missing_transfer": "Real DFSPH S1/S5-mixed physical fix, independent pressure-projection/mass-weighted/loss ledger, tilted hydrostatic/free-surface/floating-body C8 coupling; no hidden clamp/XSPH-as-viscosity; native kernel tests",
            "minimal_patch_scope": "WaterDfsphR3.h/.cpp and WaterTransferLedger.h as test-only candidate; separate solver evidence; SPH stepping stays OFF",
            "test_for_codex": ["real DFSPH S1 vmax<=0.01", "mixed interface acceleration<=0.981", "C8 floating body", "projection loss ledger", "WaterDfsphR3Tests"],
            "dependencies": ["WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 @ " + SHA["water_rd3"], "owner water-profile decision", "Codex build/UE runtime"],
        },
        {
            "finding_id": "R04",
            "title": "Matter/EM/thermal native unchanged; WATER_PROFILE_OPEN owner decision and 350016 vs 334000 authority split",
            "original_sha": SHA["matter_native"],
            "native_sha": SHA["matter_native"],
            "path_line": [
                "Game-MatterInteraction-Native-1/Game/Source/Game/Materials/Matter/MatterThermalCore.h/.cpp",
                "Game-MatterInteraction-Native-1/Game/Source/Game/Materials/Matter/MatterReactionCore.h/.cpp",
                "Game-MatterInteraction-Native-1/Game/Source/Game/Materials/Matter/MatterOrderCore.h/.cpp",
                "Game/docs/data/materials.csv:3400 (Water 273/373/350016)",
                "Game/Source/Game/Materials/MaterialProfile.h:174-188 (water from TerraWaterCatalog),278-294 (Ice 273.15/373.15/334000 at 285/286/290)",
                "Game/docs/MASTER-REMEDIATION-1/SPEC.json (OWNER_DECISION_REQUIRED)",
            ],
            "fixed_python_algorithm": "remediation_lib.py:396-506 run_matter_em (profile hardcoded, enthalpy/RC/MNA/reaction toy oracles)",
            "current_cpp_implementation": "MatterNative sources unchanged; production MakeWaterProfile uses catalog 273/373/350016 while MakeIceProfile uses 273.15/373.15/334000 and tests assume 273.15/373.15; no unified authority; save migration absent",
            "missing_transfer": "Owner decision A/B/C (not auditor to ratify); single material authority; versioned save migration; independent MNA/Joule/charge oracles; real thermal/EM provider integration; B-H/PIC/MHD/FDTD remain deferred",
            "minimal_patch_scope": "Materials/MaterialProfile.h/.cpp, catalog/CSV migration, save version bump, matter tests; only after owner ratification",
            "test_for_codex": ["Game.Data.EnvironmentParity", "WaterCouplingTests latent 1050048 J", "MatterThermalCore/Reaction/Order native tests", "journal save migration tests"],
            "dependencies": ["OWNER decision on WATER_PROFILE_OPEN", "MATTER-INTERACTION-NATIVE-1 @ " + SHA["matter_native"], "EM RD-1 @ " + SHA["em_rd1"]],
        },
        {
            "finding_id": "R05",
            "title": "Spacetime S06 original FAIL remains; quadrupole candidate synthetic only, not ported",
            "original_sha": SHA["spacetime_rd1"],
            "native_sha": SHA["spacetime_rd1"],
            "path_line": [
                "Game-SpacetimeFieldsRD1/Game/docs/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1/raw/S06.json",
                "Game-SpacetimeFieldsRD1/Game/docs/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1/scripts/experiments_s06_s10.py:37-104 (numpy percentile 95, monopole far field, tree slope)",
                "Game-SpacetimeFieldsRD1/Game/docs/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1/src/cpp/SPACETIME_FIELDS_CORE.h/.cpp (analytic primitives; no quadrupole candidate)",
            ],
            "fixed_python_algorithm": "remediation_lib.py:511-586 run_spacetime (synthetic direct-sum cloud, p95 index 44, quadrupole formula)",
            "current_cpp_implementation": "RD-1 source unchanged; monopole p95 2.3879% > 1%, tree slope 1.5328 > 1.5; quadrupole candidate not in native C++; no GPU measurement",
            "missing_transfer": "Real quadrupole/far-field candidate rerun on original workload and adversarial distributions, correct p95 percentile, scaling methodology/confidence intervals, native/GPU performance; mutation survivor handling",
            "minimal_patch_scope": "Spacetime candidate experiment/kernel only after real rerun; no production change; clock/portal policy owner decision",
            "test_for_codex": ["S06 real workload p95<=1%", "tree scaling slope<1.5 on equal workload", "direct-sum oracle", "clock/portal contract tests (owner policy)"],
            "dependencies": ["SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1 @ " + SHA["spacetime_rd1"], "OWNER clock/portal policy"],
        },
        {
            "finding_id": "R06",
            "title": "Native static audit only; no C++ remediation port and no compile/runtime proof",
            "original_sha": SHA["native_baseline"],
            "native_sha": "six candidates: AM 72763a86, World acce7359, Character 5d6dea12, Matter e781300f, SMS 6f23e8ea, Crafting 84bee5b0",
            "path_line": [
                "Game-CharacterPhysicsNative-1/Game/Source/Game/CharacterPhysics/CharacterPhysicsTransition.cpp:200 (bStaminaResourcePresent=false)",
                "Game-CharacterPhysicsNative-1/Game/Source/Game/CharacterPhysics/CharacterPhysicsTransition.h:79",
                "Game-CharacterPhysicsNative-1/Game/Source/Game/CharacterPhysics/CharacterPhysicsAI.h:36 (Reaper comment only; no special branch)",
                "Game-NumericalCoreNative/Game/Source/Game/AM/AMNumericalCore.h/.cpp",
                "Game-WorldSimulation-Native1/Game/Source/Game/WorldSimNative/WorldSimNative*.h/.cpp",
                "Game-PhysicalCraftingRD1/Game/docs/PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1/src/cpp/Craft*.h",
            ],
            "fixed_python_algorithm": "remediation_lib.py:591-655 run_native_static (token/include scanner only)",
            "current_cpp_implementation": "Six native candidate dirs unchanged/clean at locked HEAD; static tokens: 0 unordered containers, bStaminaResourcePresent false only, Reaper only comment; no compile/link/UHT/UE tests; determinism not proven by absence of unordered containers",
            "missing_transfer": "Compilation/API/UHT/ABI verification, native parity against Python contracts, deterministic ordering proof, production wiring risk review (WMS copper-only, SAR/SPF mismatch, ARS/GPU lease, water profile, unratified contracts), LOD budget 350 actual enforcement",
            "minimal_patch_scope": "Per-candidate isolated native test/code files only; no production activation; Codex build_ue.ps1 + exact automation tests",
            "test_for_codex": ["GameEditor build", "Game.SMS.Native.*", "CharacterPhysics native tests", "MatterNative tests", "WorldSimNative tests", "AM core tests", "CraftNativeTests"],
            "dependencies": ["native baseline " + SHA["native_baseline"], "six locked candidates", "Codex build environment"],
        },
        {
            "finding_id": "R07",
            "title": "Coupling E17-E24 contracts not substantive/native; 7 audit mutations survived in Python model",
            "original_sha": SHA["predecessor"],
            "native_sha": SHA["successor"],
            "path_line": [
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/tests/harness/successor.py:27-38",
                "Game/docs/MASTER-REMEDIATION-1/src/python/remediation_lib.py:660-746",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/src/cpp/CrossSystemTransaction.h:73-154",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/src/cpp/CrossSystemLedger.h:32-128",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/src/cpp/CrossSystemNativeTests.cpp:4-15 (skeletons only)",
            ],
            "fixed_python_algorithm": "remediation_lib.py:660-746 run_new_scenarios (S17-S24 toy dict logic; E17-E24 wrap same function)",
            "current_cpp_implementation": "CrossSystemTransaction.h has FTransactionEngine reserve/commit/rollback and FEnergyLedger, but successor native tests are comment skeletons only; E17-E24 state/idempotence/save-pending/topology/budget side-effect contracts not ported; no production callsite",
            "missing_transfer": "Executable native tests for D2/D3/D10/D11 with real side-effect oracles; fix E18-E24 mutations; fail-closed duplicate/stale, dual ownership, pending-save, energy-once, clock/portal, conserved p/L split, budget identity conservation; remove duplicate scenario counting",
            "minimal_patch_scope": "Coupling package src/cpp (test-only default OFF), tests/harness successor models; no production edit",
            "test_for_codex": ["Game.CrossSystem.Native.D2TransactionRollback", "D3LedgerBuckets", "D10PortalTopology", "D11WorldSimHandoff", "new E17-E24 stateful mutation tests", "E01-E16 unchanged"],
            "dependencies": ["CROSS-SYSTEM-COUPLING-NATIVE-1 @ " + SHA["predecessor"], "MASTER-REMEDIATION-1 @ " + SHA["remediation"], "Codex build/tests"],
        },
    ]
    dump("NATIVE_REMEDIATION_GAP.json", {
        "schema": "master-independent-audit-1.native-remediation-gap.v1",
        "note": "Audit-only gap inventory; no patches written into checked sources; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN",
        "rows": gaps,
    })

    # ACCEPTANCE_MATRIX
    candidates = lockraw["candidates"]
    package_matrix = {}
    for c in candidates:
        package_matrix[c["id"]] = {
            "branch": c["branch"], "head_sha": c["actual_head"],
            "lock_verification": "LOCK_VERIFIED_CLEAN" if c["head_matches"] and c["clean"] else "LOCK_MISMATCH",
            "manifest_verification": "VERIFIED" if c.get("manifest", {}).get("ok") else "FAILED",
            "acceptance": "ORIGINAL_VERDICT_UNCHANGED_NOT_REREVIEWED_LOCK_ONLY_VERIFIED",
            "note": "Read-only audit; not built; original package scope/blockers remain; no promotion",
        }
    package_matrix["CROSS-SYSTEM-COUPLING-NATIVE-1"] = {
        "head_sha": SHA["predecessor"], "lock_verification": "LOCK_VERIFIED_CLEAN",
        "acceptance": "SUPERSEDED_BY_COUPLING_NATIVE_2_CPU_REFERENCE_SCOPED_ONLY",
        "note": "Predecessor package read-only; E01-E16 replay scope only; not native acceptance",
    }
    package_matrix["MASTER-REMEDIATION-1"] = {
        "head_sha": SHA["remediation"], "lock_verification": "LOCK_VERIFIED_CLEAN",
        "manifest_verification": "VERIFIED_44_FILES_LF_ONLY_NO_FALLBACK",
        "acceptance": "BLOCKED_REVIEW",
        "note": "Fail-open OVERALL PASS, surviving mutations 0/2 and quadrupole_off, all PD rows verdict FAIL, circular/toy oracles, path misattribution",
    }
    package_matrix["CROSS-SYSTEM-COUPLING-NATIVE-2"] = {
        "head_sha": SHA["successor"], "lock_verification": "LOCK_VERIFIED_CLEAN",
        "manifest_verification": "VERIFIED_70_FILES_LF_ONLY_NO_FALLBACK",
        "acceptance": "BLOCKED_REVIEW",
        "note": "E01-E16 replay PASS CPU scoped; E17-E24 duplicate S17-S24 toy checks; 7 substantive audit mutations SURVIVED; C++ uncompiled",
    }
    blockers = {
        "R-WATER-S1": {"status": "OPEN", "acceptance": "FAIL_RETAINED", "detail": "vmax 0.1364/0.0884 > 0.01; full DFSPH NOT_RUN"},
        "R-WATER-MIXED": {"status": "OPEN", "acceptance": "FAIL_RETAINED", "detail": "interface accel 611.608/191.1853 > 0.981; conservative flux NOT_PROVEN_HYDRO"},
        "R-C8": {"status": "NOT_RUN", "acceptance": "NOT_RUN", "detail": "RD3 raw C8_floating_body status NOT_RUN; rigid coupling pending"},
        "R-WATER-PROFILE": {"status": "OWNER_DECISION", "acceptance": "OWNER_DECISION", "detail": "273/373/350016 catalog vs 273.15/373.15 tests and Ice 334000 MaterialProfile.h:290; not ratified"},
        "R-S06": {"status": "OPEN", "acceptance": "FAIL_RETAINED", "detail": "original 2.3879% > 1%, tree slope 1.5328 > 1.5; synthetic candidate only and mutation survived"},
        "R-CRACK": {"status": "OPEN", "acceptance": "FAIL_RETAINED_NO_THROUGH_CRACK", "detail": "original E3 through_crack=false; remediation coupon changed parameters/model and circular ledger"},
        "R-HIGH04": {"status": "OPEN", "acceptance": "OPEN", "detail": "1D toy fixture rows verdict FAIL; native HIGH04 NOT_REACHED/full ledger not ported"},
        "R-NATIVE": {"status": "NOT_RUN", "acceptance": "NOT_RUN", "detail": "six native candidates source-only; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN"},
        "R-EM": {"status": "DEFERRED", "acceptance": "OPEN", "detail": "B-H/PIC/MHD/FDTD deferred; missing material properties fail closed"},
        "R-CLOCK-PORTAL": {"status": "OWNER_DECISION", "acceptance": "OWNER_DECISION", "detail": "pair min vs mean, fictional laws, crossing semantics not ratified"},
        "R-WMS-ARS": {"status": "OPEN", "acceptance": "OPEN", "detail": "WMS copper-only; SAR/SPF mismatch; ARS native/lease; GPU unmeasured; LOD budget 350 not found"},
        "R-UE-GPU": {"status": "NOT_RUN", "acceptance": "NOT_RUN", "detail": "UE/UBT/cook/RHI/GPU/runtime not run; PRODUCTION_ACCEPTANCE=false"},
        "OPEN-TOPOLOGY": {"status": "OPEN", "acceptance": "OPEN", "detail": "nonconvex/volume topology cutting NOT_READY"},
    }
    remediation_sections = {
        "sms_crack_band": "BLOCKED_REVIEW (F-AUD-02)",
        "sms_pd_high04_07": "BLOCKED_REVIEW (F-AUD-03)",
        "water_am": "FAIL_RETAINED_SCOPED_ONLY (F-AUD-04)",
        "matter_em_thermal": "OWNER_DECISION_REQUIRED / EVIDENCE_PATH_DEFECT (F-AUD-05)",
        "spacetime_s06": "FAIL_RETAINED / SYNTHETIC_ONLY (F-AUD-06)",
        "native_static": "NOT_RUN / SOURCE_ONLY (F-AUD-07)",
        "new_inter_system_scenarios": "BLOCKED_REVIEW (F-AUD-08)",
    }
    dump("ACCEPTANCE_MATRIX.json", {
        "schema": "master-independent-audit-1.acceptance-matrix.v1",
        "overall_verdict": "BLOCKED_REVIEW",
        "scope": "Independent audit of locked 19-package set (16 original + predecessor coupling + remediation + successor); read-only source/lock + disposable-copy Python CPU replay; no UE/UBT/compile/GPU/cook/merge/push; no production/candidate edits",
        "final_verdict_flags": {
            "BUILD": "NOT_RUN", "CPP_TEST": "NOT_RUN", "UE": "NOT_RUN",
            "RUNTIME": "NOT_RUN", "GPU": "NOT_MEASURED",
            "PRODUCTION_ACCEPTANCE": False, "MERGE_ALLOWED": False,
            "PRODUCTION_ACTIVATION": False, "DEFAULT_OFF_STATUS": "preserved (no production callsites found)",
            "CPU_REFERENCE_SCOPE": "E01-E16 + 16 old mutations replayed identically; remediation sections not accepted",
        },
        "verdict_reason": [
            "F-AUD-01 fail-open OVERALL PASS/exit 0 with surviving mutations and FAIL rows (CRITICAL)",
            "F-AUD-02 R01 synthetic coupon changed original E3 parameters; circular ledger",
            "F-AUD-03 R02 toy PD rows own verdict FAIL; HIGH05/06/07 tautologies with no raw evidence",
            "F-AUD-04 R03 Shepard no-op and literal True checks; S1/S5/C8 remain OPEN",
            "F-AUD-06 R05 synthetic monopole already <1%; mutation survived; original S06 OPEN",
            "F-AUD-08 E17-E24 duplicate toy scenarios; 7 audit mutations SURVIVED",
            "F-AUD-07 R06 native transfer absent; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN",
        ],
        "package_matrix": package_matrix,
        "remediation_sections": remediation_sections,
        "blocker_matrix": blockers,
        "retained_original_FAILs": [
            "E3/E06 original FAIL retained (through_crack=false; Gf/Gc=0.683/0.767/0.812)",
            "Water S1 vmax 0.1364/0.0884 m/s > 0.01",
            "Water mixed interface accel 611.608/191.1853 m/s2 > 0.981",
            "Spacetime S06 monopole p95 2.3879% > 1%; tree slope 1.5328 > 1.5",
            "C8 NOT_RUN",
            "HIGH04 native ledger OPEN",
            "WATER_PROFILE_OPEN owner decision",
            "nonconvex/volume topology NOT_READY",
            "clock/portal policy OWNER_DECISION_REQUIRED",
            "EM B-H/PIC/MHD/FDTD deferred",
            "WMS copper-only / SAR-SPF / ARS-GPU open",
        ],
    })

    # INPUT_LOCK.json
    env = {
        "os": platform.platform(), "python": sys.version.split()[0],
        "git_head_of_audit_worktree": subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=os.path.join(PKG, "..", "..", "..", "..")).decode().strip()
        if False else "see audit commit in final report",
    }
    dump("INPUT_LOCK.json", {
        "schema": "master-independent-audit-1.input-lock.v1",
        "date": "2026-12-24",
        "required_commits": SHA,
        "package_count": 19,
        "package_count_explanation": "16 original candidates + predecessor coupling + remediation + successor; not 19 independent implementations",
        "ancestry": {
            "remediation_parent_predecessor_ancestor": True,
            "successor_parent_remediation_ancestor": True,
            "native_baseline_ancestor_of_remediation": True,
            "original_candidates_each_vs_own_baseline": "16/16 locked HEADs match successor INPUT_LOCK; 16/16 worktrees clean; original manifests verified under declared policy",
        },
        "locked_nodes": lockraw["locked"],
        "candidates": lockraw["candidates"],
        "production_diff_check": lockraw["production_diff_check"],
        "manifest_summary": {
            "remediation_manifest_files": 44, "remediation_manifest_verified": True,
            "successor_manifest_files": 70, "successor_manifest_verified": True,
            "lf_only_no_fallback": True,
            "self_exclusion": True,
            "path_traversal_symlink_check": "no symlink/bad relative path in package; verifier itself lacks explicit guard (F-AUD-09)",
            "candidate_manifests_checked": "16/16 ok under each manifest's declared raw/LF-canonical/git-blob policy",
            "replay_bytes": "identical after excluding elapsed_s timing fields (see raw/replay/replay_compare.json)",
        },
        "environment": env,
        "commands": [
            "python -B scripts/verify_lock.py",
            "python -B scripts/replay_compare.py",
            "python -B scripts/independent_checks.py",
            "python -B scripts/audit_mutations_e17_e24.py",
            "python -B scripts/verify_manifest.py",
        ],
        "constraints_observed": ["read-only checked worktrees", "disposable copies from exact git commits via git archive", "no UE/UBT/C++ compile/GPU/cook", "no merge/push", "no production/candidate edits"],
    })
    print("artifacts written")


if __name__ == "__main__":
    raise SystemExit(main())
