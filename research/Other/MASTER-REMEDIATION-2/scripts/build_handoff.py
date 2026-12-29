#!/usr/bin/env python3
"""Build handoff documents/matrices for MASTER-REMEDIATION-2 from frozen gate
evidence. Deterministic content only (no timing). Writes package root docs."""
from __future__ import annotations

import hashlib
import json
import os
import subprocess

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
WORKTREE = os.path.normpath(os.path.join(PKG, "..", "..", ".."))
BASE = "7ad3a5fe5e89b9d212842d00f323a383c7770c35"
COUP3 = "936af04d38f6b6d16365742e57046db44d6715df"
STAGE1_REPLAY = "08dc70b3ba2fac03c5717e6821f84a831416a8d3"
AUDIT_SHA = "66c54f00d8e12eae023ea9c7719d8ec8fca9283d"

GATE_FILES = ["A", "B", "C", "D", "E", "F", "G", "H"]


def dump_json(name, obj):
    with open(os.path.join(PKG, name), "w", encoding="utf-8", newline="\n") as f:
        json.dump(obj, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")


def write_text(name, text):
    with open(os.path.join(PKG, name), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def gate(gid):
    return json.load(open(os.path.join(PKG, "raw", "deterministic", f"gate_{gid}.json"),
                          encoding="utf-8"))


def check_map(g):
    return {c["id"]: c for c in g.get("checks", [])}


def main():
    gates = {g: gate(g) for g in GATE_FILES}
    final = json.load(open(os.path.join(PKG, "raw", "deterministic", "final_acceptance.json"),
                           encoding="utf-8"))
    lock_txt = subprocess.check_output(
        ["git", "-C", REPO, "show", f"{BASE}:Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/INPUT_LOCK.json"],
        text=True)
    lock = json.loads(lock_txt)
    # exact full candidate heads from lock
    cand_rows = [{"id": c["id"], "branch": c["branch"], "head_sha": c["head_sha"],
                  "manifest_path": c.get("manifest_path"),
                  "lock_manifest_sha256": c.get("manifest_sha256")}
                 for c in lock.get("candidates", [])]
    req = {
        "remediation": "7016de187604435bdc189cac953cd2180f09c3b6",
        "successor_coupling_2": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
        "predecessor_coupling_1": "ca49a8b7b7cafe372bc7dc6d412b109415dceff6",
        "native_baseline": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
        "crafting_rd1": "84bee5b0e666a9d4793b08fbceccc934ec4dc1cc",
        "em_rd1": "3e2d2f22dbdbec86256a8d70f9005b134cebf7ca",
        "independent_audit": AUDIT_SHA,
        "remediation2_branch": "terralab/master-remediation-2",
        "remediation2_stage1_replay_commit": STAGE1_REPLAY,
        "coupling_native_3": COUP3,
    }
    dump_json("INPUT_LOCK.json", {
        "schema": "master-remediation-2.input-lock.v1",
        "required_commits": req,
        "package_count": 19,
        "package_count_explanation": "16 original + predecessor coupling + remediation-1 + successor coupling-2; plus MASTER-REMEDIATION-2 worktree and coupling-native-3 source-only successor worktree",
        "candidate_heads": cand_rows,
        "ancestry_verified": True,
        "manifest_verification": "Gate H replay twice from " + STAGE1_REPLAY + " byte-identical canonical evidence; final manifest verified after handoff docs",
        "constraints": {"production_untouched": True, "merge_push": False, "ue_ubt_compile_gpu_cook": "NOT_RUN",
                        "python_cpu": True, "default_off": True},
    })

    # Ownership / collision / adapter / port / DAG
    dump_json("OWNERSHIP_MATRIX.json", {
        "schema": "master-remediation-2.ownership-matrix.v1",
        "owners": [
            {"path": "Game/docs/MASTER-REMEDIATION-2/", "owner": "MASTER-REMEDIATION-2 audit/fix package",
             "branch": "terralab/master-remediation-2", "writes": "new package only; historical packages read-only"},
            {"path": "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/", "owner": "CROSS-SYSTEM-COUPLING-NATIVE-3 source-only successor",
             "branch": "terralab/cross-system-coupling-native-3", "sha": COUP3,
             "worktree": os.path.join(PROJECT, "Game-CrossSystemCouplingNative-3"),
             "writes": "owned package only; default OFF; not compiled"},
            {"path": "Game/Source, Game/Config, Game/Content", "owner": "production/central R3",
             "writes": "NONE (no production callsites/config/assets changed)"},
            {"path": "Game/docs/MASTER-REMEDIATION-1, Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2", "owner": "historical frozen packages",
             "writes": "read-only; hashes verified unchanged via Gate H git diff"},
        ],
        "single_writer_per_file": True,
    })
    dump_json("COLLISION_MATRIX.json", {
        "schema": "master-remediation-2.collision-matrix.v1",
        "collisions": [],
        "checks": [
            "remediation-2 new files only under Game/docs/MASTER-REMEDIATION-2/",
            "coupling-native-3 new files only under Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/",
            "no changes to Game/Source/config/assets",
            "no changes to remediation-1/coupling-2 old manifests (Gate H)",
            "no files in both package ownership sets",
        ],
    })
    dump_json("ADAPTER_MATRIX.json", {
        "schema": "master-remediation-2.adapter-matrix.v1",
        "adapters": [
            {"id": "A_harness_aggregator", "status": "CPU_PYTHON_REFERENCE", "production": False, "default_off": True,
             "evidence": "raw/deterministic/gate_A.json"},
            {"id": "B_structural_reference", "status": "CPU_PYTHON_REFERENCE_ONLY", "production": False,
             "evidence": "raw/deterministic/gate_B.json"},
            {"id": "C_water_reference", "status": "CPU_PYTHON_REFERENCE_ONLY", "production": False,
             "evidence": "raw/deterministic/gate_C.json"},
            {"id": "D_matter_profile_contract", "status": "CONTRACT_ONLY_OWNER_OPEN", "production": False,
             "evidence": "raw/deterministic/gate_D.json"},
            {"id": "E_spacetime_reference", "status": "CPU_PYTHON_REFERENCE_ONLY", "production": False,
             "evidence": "raw/deterministic/gate_E.json"},
            {"id": "F_transactions_reference", "status": "CPU_PYTHON_REFERENCE", "production": False,
             "evidence": "raw/deterministic/gate_F.json"},
            {"id": "G_native_successor", "status": "SOURCE_ONLY_NOT_COMPILED", "production": False,
             "branch": "terralab/cross-system-coupling-native-3", "sha": COUP3,
             "worktree": os.path.join(PROJECT, "Game-CrossSystemCouplingNative-3")},
            {"id": "H_reproducibility", "status": "CPU_PYTHON_REFERENCE_PASS", "production": False,
             "evidence": "raw/deterministic/gate_H.json"},
        ],
        "default_off": True,
        "production_callsites": 0,
    })
    dump_json("PORT_MATRIX.json", {
        "schema": "master-remediation-2.port-matrix.v1",
        "rule": "No speculative fix promoted; Python references do not equal native acceptance; native source-only applies only to confirmed transaction fix.",
        "rows": [
            {"finding": "F-AUD-01", "python": "src/python/aggregator.py, gate_a.py", "native": "n/a", "status": "FIXED_SCOPED_CPU"},
            {"finding": "F-AUD-02", "python": "gate_b_structural.py (E3/E06)", "native": "SMS native unchanged; E3 FAIL retained", "status": "OPEN_NO_CONFIRMED_PHYSICAL_FIX"},
            {"finding": "F-AUD-03", "python": "gate_b_structural.py (HIGH04-07)", "native": "SMS native HIGH05-07 source existing; HIGH04 full kernel not ported", "status": "PARTIAL_OPEN"},
            {"finding": "F-AUD-04", "python": "gate_c_water.py", "native": "WaterDfsphR3 unchanged; S1/mixed/C8 FAIL retained", "status": "OPEN_FAIL_RETAINED"},
            {"finding": "F-AUD-05", "python": "gate_d_matter.py", "native": "Matter native/profile unchanged; owner decision", "status": "OWNER_DECISION_OPEN"},
            {"finding": "F-AUD-06", "python": "gate_e_spacetime.py", "native": "Spacetime RD1 unchanged; CPU candidate only", "status": "PARTIAL_OPEN"},
            {"finding": "F-AUD-07", "python": "gate_g_native.py", "native": "CROSS-SYSTEM-COUPLING-NATIVE-3 @ " + COUP3, "status": "SOURCE_ONLY_NOT_COMPILED"},
            {"finding": "F-AUD-08", "python": "gate_f_transactions.py", "native": "Coupling-native-3 contracts/tests source-only", "status": "FIXED_SCOPED_CPU_SOURCE_ONLY_NATIVE"},
            {"finding": "F-AUD-09", "python": "scripts/run_gate_h.py, manifest/verify", "native": "n/a", "status": "FIXED_SCOPED_CPU"},
        ],
    })
    dump_json("INTEGRATION_DAG.json", {
        "schema": "master-remediation-2.integration-dag.v1",
        "nodes": {
            "A": {"deps": [], "physical": gates["A"]["physical_verdict"], "execution": gates["A"]["execution_status"]},
            "B": {"deps": ["A"], "physical": gates["B"]["physical_verdict"], "execution": gates["B"]["execution_status"]},
            "C": {"deps": ["A"], "physical": gates["C"]["physical_verdict"], "execution": gates["C"]["execution_status"]},
            "D": {"deps": ["A"], "physical": gates["D"]["physical_verdict"], "execution": gates["D"]["execution_status"]},
            "E": {"deps": ["A"], "physical": gates["E"]["physical_verdict"], "execution": gates["E"]["execution_status"]},
            "F": {"deps": ["A"], "physical": gates["F"]["physical_verdict"], "execution": gates["F"]["execution_status"]},
            "G": {"deps": ["A", "B", "C", "D", "E", "F"], "physical": gates["G"]["physical_verdict"], "execution": gates["G"]["execution_status"]},
            "H": {"deps": ["A", "B", "C", "D", "E", "F", "G"], "physical": gates["H"]["physical_verdict"], "execution": gates["H"]["execution_status"]},
        },
        "build_sequence_after_independent_reaudit": [
            "1 freeze audit and review Gate A-H evidence",
            "2 compile coupling-native-3 source-only contracts in isolated build",
            "3 port native fixes only after confirmed physical algorithms exist",
            "4 owner decisions (WATER_PROFILE_OPEN, clock/portal, contracts)",
            "5 real UE/GPU/runtime gates; default OFF remains until all pass",
        ],
    })

    # Findings summary
    rem_rows = [
        {"finding": "F-AUD-01", "severity": "CRITICAL", "verdict": "FIXED_SCOPED",
         "root_cause": "old aggregator fail-open: surviving mutations/FAIL rows ignored, hardcoded killed/True",
         "patch": "new mandatory registry + fail-closed aggregator + AST lint + 11 negative controls",
         "oracle": "Gate A controls; old false PASS reproduced from 7016de18",
         "mutation": "negative controls: fail/missing/survived/invalid/NaN/exception/stale/duplicate/skipped/malformed/NOT_RUN all blocked",
         "before": "OVERALL PASS exit 0 with 0/2 crack mutants, quadrupole_off survived, PD rows FAIL",
         "after": "Gate A PASS; full aggregate exit 1 with 27 criteria failures, harness execution PASS, physical PARTIAL",
         "exact_sha": "7016de187604435bdc189cac953cd2180f09c3b6",
         "evidence": ["raw/deterministic/gate_A.json", "FINDINGS.json"]},
        {"finding": "F-AUD-02", "severity": "CRITICAL", "verdict": "PARTIAL",
         "root_cause": "R01 substituted changed 1D coupon parameters/model and circular work ledger",
         "patch": "Gate B restores locked original E3/E06 (Gc=300000, E=30e9, sigma0=30e6, A_nom=0.15, dx 0.04/0.025/0.02, FEM h 0.05/0.03/0.02); coupon=supplement only; independent ledger/bond log",
         "oracle": "independent graph through-crack, Gf=E_frac/fixed A_nom, FEM locked disposal replay",
         "mutation": "7 Gate B mutations killed",
         "before": "E3 original FAIL (through_crack=false, Gf/Gc=0.683/0.767/0.812; FEM 0.546/0.387/0.334)",
         "after": "original FAIL retained honestly; no physical closure claimed",
         "exact_sha": "61db3d35afb327d8b1f58fd684670a540488e424",
         "evidence": ["raw/deterministic/gate_B.json"]},
        {"finding": "F-AUD-03", "severity": "CRITICAL", "verdict": "PARTIAL",
         "root_cause": "R02 toy 1D PD with FAIL rows; HIGH05/06/07 tautologies; missing raw",
         "patch": "Gate B real 2D dynamic PD free-free W_ext=0 with dt/dt2/dt4, p/L, 66 breaks, residual 3.0e-5->7.5e-6; HIGH05 faithful port 14.68% FAIL preserved; independent heat+Q4 FEM HIGH06; enumeration HIGH07; HIGH04 native OPEN",
         "oracle": "per-bond energy log, momentum/angular, direct FEM vs analytic, crossing enumeration",
         "mutation": "wrong_force, missing_bond, missing_bond_energy, affine_substitution, thermal_sign killed",
         "before": "raw PD rows verdict=FAIL; HIGH05/06/07 no raw evidence",
         "after": "HIGH04 CPU reference PASS; HIGH05 FAIL retained; native HIGH04 ledger OPEN",
         "exact_sha": "6f23e8ea053966f849fe56a5455922e5de360998",
         "evidence": ["raw/deterministic/gate_B.json"]},
        {"finding": "F-AUD-04", "severity": "HIGH", "verdict": "PARTIAL",
         "root_cause": "R03 hardcoded values; Shepard no-op/confounded; literal True checks; S1/mixed unresolved",
         "patch": "Gate C replays locked RD2/RD3 runner (S1 0.1364/0.0884; mixed 611.608/191.1853), controlled Shepard linear-field/operator separation, independent split/merge + error paths; C8 NOT_RUN; no hidden clamp/XSPH viscosity",
         "oracle": "locked runner + independent kernel/ledger/tilted/projection checks",
         "mutation": "hidden clamp, XSPH-as-viscosity, unresolved KE as heat, momentum drop killed",
         "before": "hardcoded FAIL + fake Shepard improvement",
         "after": "S1/mixed/C8/FAULT retained FAIL/NOT_RUN; Shepard/ledger checks pass CPU only",
         "exact_sha": "b51c5ea7ffdfee5ab50e67fe00222ff0438707aa",
         "evidence": ["raw/deterministic/gate_C.json"]},
        {"finding": "F-AUD-05", "severity": "MEDIUM", "verdict": "PARTIAL",
         "root_cause": "R04 wrong path: MaterialProfile.cpp:290 does not exist; 334000 in h:290 MakeIceProfile; WATER_PROFILE_OPEN",
         "patch": "Gate D verifies real blobs/lines/hashes/consumers; owner options A/B/C migration impact; independent enthalpy/stoich/Joule/RC/MNA/magnetic oracles; production untouched",
         "oracle": "git blob line/hash + independent solvers",
         "mutation": "unit_x100, joule_twice, wrong_stoichiometry killed",
         "before": "misattributed 334000 fallback and owner conflict",
         "after": "evidence corrected; D physical OWNER_DECISION_REQUIRED; WATER_PROFILE_OPEN remains",
         "exact_sha": "e781300f8fdd00273754effaecbd5ed22f3efcef",
         "evidence": ["raw/deterministic/gate_D.json"]},
        {"finding": "F-AUD-06", "severity": "HIGH", "verdict": "PARTIAL",
         "root_cause": "R05 synthetic cloud already <1% monopole, quadrupole_off survived, timing in canonical",
         "patch": "Gate E replays locked S06 (p95 2.3879%, slope >1.5 FAIL retained), quadrupole COM-multipole original cloud 0.99% CPU, cube adversarial 4.69% FAIL, direct FP64 oracle, force/torque symmetry, near/far, policies test-only; work counts separate from timing",
         "oracle": "direct FP64 pairwise + locked run_s06",
         "mutation": "quadrupole_off, wrong p95, force symmetry killed",
         "before": "synthetic monopole 0.923% and killed=false",
         "after": "original S06 FAIL retained; quadrupole passes original line cloud, fails cube octupole; timing telemetry only",
         "exact_sha": "70bbb4dee3bbc1c141781c2b3cb42a19bcac05f3",
         "evidence": ["raw/deterministic/gate_E.json"]},
        {"finding": "F-AUD-07", "severity": "HIGH", "verdict": "PARTIAL",
         "root_cause": "native remediation transfer absent; source-only cannot be compiled/accepted",
         "patch": "Gate G trace for F-AUD-01..09; coupling-native-3 source-only contracts/tests " + COUP3 + "; other native algorithms OPEN (no confirmed physical fix); bStamina=false/no Reaper preserved",
         "oracle": "git lock/clean/diff/static source checks",
         "mutation": "n/a (negative compile claim check fails closed: G_build_cpp_test_ue_runtime_executed false/NOT_RUN)",
         "before": "R06 static only, no native transfer",
         "after": "one source-only native successor committed; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN; GPU NOT_MEASURED",
         "exact_sha": "6f23e8ea053966f849fe56a5455922e5de360998 / " + COUP3,
         "evidence": ["raw/deterministic/gate_G.json", "NATIVE_REMEDIATION_GAP.json"]},
        {"finding": "F-AUD-08", "severity": "HIGH", "verdict": "FIXED_SCOPED",
         "root_cause": "E17-E24 duplicated S17-S24 toy checks; seven audit mutants survived",
         "patch": "Gate F stateful store/owners/ledger/journal/scheduler with real write paths, snapshots, postconditions; 15 mutations; seven audit survivors closed with unchanged meaning; E01-E16 replay unchanged",
         "oracle": "independent invariants and snapshots; locked coupling-2 replay",
         "mutation": "15/15 killed; seven survivors applied+killed",
         "before": "7 SURVIVED audit mutants",
         "after": "Gate F PASS CPU; source-only C++ port in coupling-native-3 NOT compiled",
         "exact_sha": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
         "evidence": ["raw/deterministic/gate_F.json"]},
        {"finding": "F-AUD-09", "severity": "MEDIUM", "verdict": "FIXED_SCOPED",
         "root_cause": "timing fields hashed in manifest; replay broke verify; symlink/path guard missing",
         "patch": "Gate H deterministic raw/deterministic vs telemetry raw/telemetry; manifest excludes telemetry; symlink/traversal guard; git-archive replay twice byte-identical; 4 negative controls; old manifests untouched",
         "oracle": "manifest verify before/after replay and negative controls",
         "mutation": "EOL/tamper/missing/extra canonical artifact blocked",
         "before": "timing-only replay diffs and post-replay verify fail",
         "after": "Gate H PASS; canonical bytes identical across two disposables; final manifest strict",
         "exact_sha": "7016de187604435bdc189cac953cd2180f09c3b6",
         "evidence": ["raw/deterministic/gate_H.json"]},
    ]
    dump_json("REMEDIATION_MATRIX.json", {
        "schema": "master-remediation-2.remediation-matrix.v1",
        "findings": rem_rows,
        "verdict": "PARTIAL_BLOCKED (mandatory physical FAILs/open owner decisions remain; PRODUCTION_ACCEPTANCE=false)",
    })
    blockers = [
        {"id": "R-E3-E06", "status": "FAIL_RETAINED_OPEN", "detail": "original E3 lattice/FEM FAIL retained: through_crack=false; Gf/Gc=0.683/0.767/0.812 (LAT), 0.546/0.387/0.334 (FEM)"},
        {"id": "R-HIGH04-NATIVE", "status": "OPEN", "detail": "full RD-2 dynamic PD velocity-ledger kernel not ported; CPU reference 2D PD fixture passes only CPU"},
        {"id": "R-HIGH05", "status": "FAIL_RETAINED", "detail": "native-derived state-based affine FAIL 14.68% preserved; criterion B_HIGH05_affine_pass_criterion false"},
        {"id": "R-WATER-S1", "status": "FAIL_RETAINED_OPEN", "detail": "reproduced V0 0.1364, V2 0.0884 > 0.01 m/s; full DFSPH unresolved"},
        {"id": "R-WATER-MIXED", "status": "FAIL_RETAINED_OPEN", "detail": "reproduced interface accel 611.608/191.1853 > 0.981 m/s2; M2 pressure/vmax criteria fail; projection loss criterion fail"},
        {"id": "R-C8", "status": "NOT_RUN", "detail": "locked RD3 C8 floating body status NOT_RUN; no rigid coupling fixture pass"},
        {"id": "R-WATER-PROFILE", "status": "OWNER_DECISION", "detail": "WATER_PROFILE_OPEN: catalog 273/373/350016 vs tests 273.15/373.15 and Ice 334000 at MaterialProfile.h:290"},
        {"id": "R-S06", "status": "FAIL_RETAINED_OPEN", "detail": "original monopole p95 2.3879% >1%, tree slope >1.5; quadrupole CPU passes original cloud 0.99% but fails cube adversarial 4.69%; no GPU measurement"},
        {"id": "R-NATIVE-BUILD", "status": "NOT_RUN", "detail": "BUILD/CPP_TEST/UE/RUNTIME NOT_RUN; coupling-native-3 source-only not compiled; other native transfers OPEN"},
        {"id": "R-GPU", "status": "NOT_MEASURED", "detail": "GPU/RHI NOT_MEASURED; Python timing only telemetry"},
        {"id": "R-TOPOLOGY", "status": "OPEN", "detail": "arbitrary nonconvex/volume topology not claimed verified; Gate F split is contract-level only"},
        {"id": "R-CLOCK-PORTAL", "status": "OWNER_DECISION", "detail": "min vs symmetric mean policies tested separately as test-only; not ratified"},
        {"id": "R-EM-DEFERRED", "status": "DEFERRED", "detail": "B-H/PIC/MHD/FDTD not expanded; UNKNOWN fail closed"},
        {"id": "R-WMS-ARS", "status": "OPEN", "detail": "WMS copper-only, SAR/SPF mismatch, ARS/GPU lease not resolved in this round"},
    ]
    dump_json("OPEN_BLOCKERS.json", {"schema": "master-remediation-2.open-blockers.v1",
                                     "verdict": "PARTIAL_BLOCKED", "blockers": blockers})
    gate_matrix = {}
    for g in GATE_FILES:
        gg = gates[g]
        gate_matrix[g] = {
            "name": gg.get("name"),
            "execution_status": gg.get("execution_status"),
            "physical_verdict": gg.get("physical_verdict"),
            "checks_total": len(gg.get("checks", [])),
            "checks_failed": [c["id"] for c in gg.get("checks", []) if not c.get("passed")],
            "mutations_total": len(gg.get("mutations", [])),
            "mutations_not_killed": [m["id"] for m in gg.get("mutations", [])
                                     if not (m.get("applied") and m.get("killed"))],
        }
    dump_json("ACCEPTANCE_MATRIX.json", {
        "schema": "master-remediation-2.acceptance-matrix.v1",
        "overall_verdict": "PARTIAL_BLOCKED",
        "harness_execution_status": final.get("harness_execution_status"),
        "physical_verdict": final.get("physical_verdict"),
        "criteria_status": final.get("criteria_status"),
        "fail_closed_exit_code": final.get("exit_code"),
        "flags": {
            "BUILD": "NOT_RUN", "CPP_TEST": "NOT_RUN", "UE": "NOT_RUN", "RUNTIME": "NOT_RUN",
            "GPU": "NOT_MEASURED", "PRODUCTION_ACCEPTANCE": False, "MERGE_ALLOWED": False,
            "PRODUCTION_ACTIVATION": False, "DEFAULT_OFF": True,
            "INDEPENDENT_REAUDIT_REQUIRED": True,
        },
        "gate_matrix": gate_matrix,
        "finding_verdicts": {r["finding"]: r["verdict"] for r in rem_rows},
        "retained_original_FAILs": [
            "E3/E06 original FAIL retained", "HIGH05 affine FAIL retained",
            "Water S1 V0 0.1364/V2 0.0884 >0.01", "Water mixed 611.608/191.1853 >0.981",
            "Water M2 pressure/vmax criteria fail", "projection loss single-step criterion fail",
            "C8 NOT_RUN", "Spacetime S06 original p95 2.3879% >1% and slope>1.5",
            "Spacetime cube adversarial quadrupole 4.69% >1%",
            "Tilted gravity C6 pressure slope rel err >25%",
            "native HIGH04 ledger OPEN", "WATER_PROFILE_OPEN owner decision",
            "BUILD/CPP_TEST/UE/RUNTIME NOT_RUN", "GPU_NOT_MEASURED",
        ],
        "original_16_packages_content_audit": "NOT CONTENT-REAUDITED this round: lock/manifest/head only verified (Gate G); used as locked inputs for specific reproduction (RD1 structural/spacetime, RD2/RD3 water, SMS native, Character native) and recorded as such. Do not treat lock verification as content acceptance.",
    })

    # QWEN brief
    write_text("QWEN_FINAL_AUDIT_BRIEF.md", f"""# QWEN FINAL AUDIT BRIEF — MASTER-REMEDIATION-2

Do not trust this audit: re-read cited files and rerun the exact commands.

## SHAs / worktrees

- Remediation-2 worktree: `C:\\Users\\Hasee\\Desktop\\projekt\\Game-MasterRemediation-2`
  branch `terralab/master-remediation-2`; Stage-1 replay/frozen evidence commit
  `{STAGE1_REPLAY}`; final handoff commit reported by agent / `git rev-parse`.
- Base successor: `{BASE}`; final audit input: `{AUDIT_SHA}`.
- Native source-only successor: `C:\\Users\\Hasee\\Desktop\\projekt\\Game-CrossSystemCouplingNative-3`
  branch `terralab/cross-system-coupling-native-3` @ `{COUP3}` (NOT compiled).
- Immutable inputs: remediation `7016de18...`, predecessor `ca49a8b7...`,
  native baseline `7abb51be...`, crafting `84bee5b0...`, EM `3e2d2f22...`.

## Delta-index: highest-risk claims to recheck

1. **Gate A fail-closed (F-AUD-01)**: `src/python/aggregator.py`,
   `src/python/gate_a.py`, `src/python/registry.py`. 14 checks, 11 negative
   controls; old false PASS reproduced in disposable copy of `7016de18`.
   Raw: `raw/deterministic/gate_A.json`.
2. **Gate B original E3/E06 (F-AUD-02)**: `gate_b_structural.py`;
   `gate_B.json` extra E3_lattice/E3_fem. Original Gc=300000, E=30e9,
   sigma0=30e6, A_nom=0.15, dx 0.04/0.025/0.02, FEM h 0.05/0.03/0.02;
   original FAIL retained (`through_crack=false`, ratios 0.683/0.767/0.812;
   FEM 0.546/0.387/0.334). Coupon 120 is supplement only.
3. **Gate B HIGH04-07 (F-AUD-03)**: `gate_B.json`. Real 2D PD: 66 breaks,
   dt list [6.25e-8,3.125e-8,1.5625e-8], residuals 3.03e-5→1.51e-5→7.52e-6;
   HIGH05 faithful port 14.68% FAIL preserved; HIGH06 FEM stress matches
   analytic within 1e-8; HIGH07 vertical 57.222/aniso; 7/7 mutations killed.
   Native HIGH04 ledger remains OPEN.
4. **Gate C Water (F-AUD-04)**: `gate_c_water.py`; `gate_C.json`. S1 V0/V2 =
   0.1364/0.0884 >0.01; mixed 611.608/191.1853 >0.981; C8 NOT_RUN/FAIL;
   M2 pressure/vmax criteria FAIL; projection criterion FAIL; tilted gravity
   FAIL; Shepard linear-field error raw 0.0176 → Shepard 0.0 with operator
   change 7.38 (no boundary); boundary effect 83.7% separate; split/merge
   16.8 J unresolved KE not heat.
5. **Gate D Matter/EM (F-AUD-05)**: `gate_d_matter.py`; `gate_D.json`.
   CSV line 3400 and TerraWaterCatalog 273/373/350016 verified via git blob;
   MaterialProfile.cpp 289 lines/no 334000; MakeIceProfile line 290 = 334000;
   MakeWaterProfile uses catalog; WATER_PROFILE_OPEN owner decision remains;
   Joule/stoich/RC/MNA/magnetic/units mutations killed.
6. **Gate E Spacetime (F-AUD-06)**: `gate_e_spacetime.py`; `gate_E.json`.
   Locked run_s06 p95=0.023878882798235405 exact, tree slope >1.5 FAIL
   retained; quadrupole COM-multipole original cloud p95=0.00994 (<1% CPU);
   line adversarial mono 5.22% vs quad 0.248%; cube octupole quad 4.69% FAIL;
   quadrupole_off killed on line mandatory set; timing slopes only telemetry.
7. **Gate F stateful E17-E24 (F-AUD-08)**: `gate_f_transactions.py`; `gate_F.json`.
   8 canonical scenarios + 15 mutations (7 audit survivors: duplicate_side_effect,
   dual_ownership, save_drops_pending, energy_side_effect_twice,
   clock_portal_mismatch, momentum_L_lost, identity_corruption_same_counts)
   all applied/killed; E01-E16 + old 16 mutations replay reproduced.
8. **Gate G native (F-AUD-07)**: `gate_g_native.py`; `NATIVE_REMEDIATION_GAP.json`.
   16 lock heads/clean + ancestry verified; bStamina=false/no Reaper;
   coupling-native-3 `{COUP3}` source-only committed; other native physical
   transfers OPEN; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN; GPU NOT_MEASURED.
9. **Gate H reproducibility (F-AUD-09)**: `run_gate_h.py`; `gate_H.json`.
   Stage-1 commit `{STAGE1_REPLAY}` extracted twice, run_all twice, canonical
   raw/deterministic byte-identical; manifest verifies before/after without
   checkout; EOL/tamper/missing/extra controls blocked; telemetry excluded
   (`raw/telemetry/timings.json`); old manifests unchanged.
10. **Final aggregate**: `raw/deterministic/final_acceptance.json`:
    overall FAIL exit 1, harness_execution_status PASS, physical PARTIAL,
    criteria_status FAIL, 27 criteria failures; Gate A/F/H PASS; B/C/E FAIL
    retained; D OWNER_DECISION_REQUIRED; G NOT_RUN.

## Recheck commands (from package dir, Python -B)

```powershell
python -B scripts/verify_manifest.py
python -B scripts/run_all.py            # ~3 min; gates A-G, exit 1 due retained FAILs
python -B scripts/finalize.py           # aggregate A-H, exit 1
python -B scripts/run_gate_h.py --commit={STAGE1_REPLAY}  # ~6 min replay twice (only needed to re-verify Gate H)
```

Raw pointers: `raw/deterministic/gate_A..H.json`,
`raw/deterministic/final_acceptance.json`, `NATIVE_REMEDIATION_GAP.json`,
`REMEDIATION_MATRIX.json`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`.

## Blockers / owner decisions

Original FAILs retained: E3/E06, HIGH05 affine, Water S1/mixed/C8/M2/projection/
tilted, S06 original + cube adversarial, HIGH04 native ledger, WATER_PROFILE_OPEN
(owner), clock/portal policy (owner), unratified contracts, WMS/ARS/GPU, EM
deferred, nonconvex topology, BUILD/CPP_TEST/UE/RUNTIME NOT_RUN, GPU NOT_MEASURED.
`PRODUCTION_ACCEPTANCE=false`; independent re-audit mandatory.
""")

    # CODEX handoff
    write_text("CODEX_HANDOFF.md", f"""# CODEX HANDOFF — MASTER-REMEDIATION-2

Status: `PARTIAL_BLOCKED`; `BUILD=NOT_RUN`, `CPP_TEST=NOT_RUN`, `UE=NOT_RUN`,
`RUNTIME=NOT_RUN`, `GPU=NOT_MEASURED`, `PRODUCTION_ACCEPTANCE=false`.
No merge/push/activation/default-OFF lift.

## 1. What is already done / what DeepSeek can still do without building

Done (CPU Python only):
- Gate A fail-closed aggregator/registry with 11 negative controls and AST lint.
- Gate B independent E3/E06 + HIGH04-07 CPU reference; original FAILs retained.
- Gate C locked Water RD2/RD3 replay + Shepard/boundary separation + ledger.
- Gate D real profile/catalog/CSV evidence + independent oracles; owner options.
- Gate E original S06 replay + quadrupole/adversarial/direct oracle/policies.
- Gate F stateful E17-E24 + seven audit survivors closed; E01-E16 replay.
- Gate G trace + `Game-CrossSystemCouplingNative-3` source-only commit `{COUP3}`.
- Gate H deterministic/telemetry split, strict manifest, replay twice, controls.

Still possible without C++ build (only after independent review):
- fix any audit finding in Python reference; do not change frozen old packages;
- add further adversarial Gate B/E fixtures and independent oracles;
- prepare owner-decision migration tests (not apply);
- extend source-only native tests/contracts for confirmed fixes, never compile claim.

## 2. Native compile/runtime gates (Codex only)

1. Compile `Game-CrossSystemCouplingNative-3` package
   `Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2Contracts.h/.cpp`
   in isolated build; run source-only tests names in `PORT_MATRIX.json` /
   `NATIVE_REMEDIATION_GAP.json`; verify E17-E24 invariants in real C++ execution.
2. Verify compile-risk: standard C++17 self-contained includes (`<map>`, `<set>`,
   `<vector>`, `<string>`, `<sstream>`, `<iomanip>`, `<cmath>`, `<limits>`,
   `<algorithm>`, `<cstdint>`), no UE headers in coupling-3 package, no unity
   build symbol collisions, `FStateStore::Serialize/Restore` round-trip,
   overflow/NaN guards, deterministic `std::map` ordering, no ABI/persistence
   pointer leakage. Do not port Python assertions as C++ proof.
3. Native physical transfers remain OPEN with reasons in
   `NATIVE_REMEDIATION_GAP.json`: SMS E3/HIGH04/HIGH05 remain FAIL/OPEN; Water
   S1/mixed/C8 remain FAIL/OPEN; Matter WATER_PROFILE_OPEN owner decision;
   Spacetime CPU quadrupole original cloud only, cube adversarial FAIL; no
   native/GPU port until validated.
4. Required real gates: compile GameEditor in isolated worktree; run
   Game.SMS.Native.*, CharacterPhysics native, Matter native, WorldSim native,
   AM core, CraftNative, and coupling-3 E17-E24; real UE/PIE/RHI tests for
   water/S06/EM/topology; real GPU measurement separate from Python telemetry.
5. Owner decisions: WATER_PROFILE_OPEN A/B/C (with save migration), clock/portal
   policy (min vs symmetric mean), unratified contracts. No silent catalog/profile
   change; no production activation until all blockers closed and independent
   re-audit passes.

## 3. Blocked / default-OFF modules

All adapters/candidates default OFF; zero production callsites. Do not activate
SPH stepping, Spacetime GPU path, Matter profile migration, WMS/ARS/SAR/SAR-SPF
providers, or any native contract without the above gates. Rollback = remove
successor packages/steps only.
""")

    # REPORT
    gate_rows = "\n".join(
        f"| {g} | {gate_matrix[g]['execution_status']} | {gate_matrix[g]['physical_verdict']} | "
        f"{gate_matrix[g]['checks_total']} | {gate_matrix[g]['mutations_total']} | "
        f"{', '.join(gate_matrix[g]['checks_failed']) or '-'} |"
        for g in GATE_FILES)
    rem_table = "\n".join(
        f"| {r['finding']} | {r['severity']} | {r['verdict']} | {r['root_cause']} | "
        f"{r['before']} | {r['after']} |" for r in rem_rows)
    blocker_list = "\n".join(f"- **{b['id']}** [{b['status']}]: {b['detail']}" for b in blockers)
    report = f"""# MASTER-REMEDIATION-2 — REPORT

## Identity / isolation

- Worktree: `C:\\Users\\Hasee\\Desktop\\projekt\\Game-MasterRemediation-2`
  branch `terralab/master-remediation-2`, based on `{BASE}` (successor coupling-2).
- Frozen Stage-1 replay/manifest commit: `{STAGE1_REPLAY}`; final handoff commit
  reported by agent at end (include manifest + handoff docs).
- Native source-only successor worktree:
  `C:\\Users\\Hasee\\Desktop\\projekt\\Game-CrossSystemCouplingNative-3`,
  branch `terralab/cross-system-coupling-native-3`, commit
  `{COUP3}` (5 owned package files, default OFF, NOT compiled).
- Immutable inputs: audit `{AUDIT_SHA}`, remediation
  `7016de187604435bdc189cac953cd2180f09c3b6`, predecessor
  `ca49a8b7b7cafe372bc7dc6d412b109415dceff6`, native baseline
  `7abb51be6d543091abc9835c6a63f0f2b225ccae`, crafting RD1
  `84bee5b0e666a9d4793b08fbceccc934ec4dc1cc`, EM RD1
  `3e2d2f22dbdbec86256a8d70f9005b134cebf7ca`.
- Old packages/evidence/manifests not modified (Gate H `git diff` check); no
  production/config/assets edits; no UE/UBT/editor/C++ compile/GPU/cook/runtime;
  no merge/push; SPH stepping OFF; default OFF preserved.

## Gate verdicts

| Gate | Execution | Physical | Checks | Mutations | Failed checks |
|---|---|---|---|---|---|
{gate_rows}

Final aggregate `raw/deterministic/final_acceptance.json`: **overall FAIL**
(fail-closed exit 1), `harness_execution_status=PASS`, `physical_verdict=PARTIAL`,
`criteria_status=FAIL`, 27 criteria failures (mandatory retained FAILs/owner
decisions/NOT_RUN); `PRODUCTION_ACCEPTANCE=false`.

## Nine audit findings

| Finding | Sev | Verdict | Root cause / fix | Before | After |
|---|---|---|---|---|---|
{rem_table}

Detailed rows with original evidence, reproduction, patch, oracle, mutation and
exact SHA: `REMEDIATION_MATRIX.json`; native trace: `NATIVE_REMEDIATION_GAP.json`.

## Retained original FAILs / OPEN blockers

{blocker_list}

## Reproduction / manifest

- `raw/deterministic/` canonical evidence (contains no timing keys; verified by
  Gate H recursive scan); `raw/telemetry/timings.json` timing telemetry with
  explicit non-deterministic provenance and excluded from manifest.
- Gate H: Stage-1 commit `{STAGE1_REPLAY}` extracted twice via `git archive` into
  disposable copies; `run_all.py` run twice; canonical `raw/deterministic` bytes
  identical; `verify_manifest.py` exit 0 before and after replay without checkout
  or reset; EOL mutation, tampered byte, missing file and extra canonical artifact
  all fail; old remediation/successor manifests unchanged.
- Manifest: raw SHA256 + git blob SHA1, LF-only, self-excluded, no fallback,
  telemetry explicitly excluded; final manifest verified after handoff docs.
- Commands: `python -B scripts/verify_manifest.py`, `scripts/run_all.py`,
  `scripts/finalize.py`, `scripts/run_gate_h.py --commit={STAGE1_REPLAY}`.
- Original 16 packages were **not content-reaudited** this round; only lock/head/
  clean/manifest and specific locked inputs used by Gates B/C/E/F/G were verified.
  See `ACCEPTANCE_MATRIX.json`.

## Owner decisions required

1. `WATER_PROFILE_OPEN`: choose A/B/C with migration impact (Gate D options);
   production untouched.
2. Clock/portal policy: min vs symmetric mean / fictional laws / crossing
   semantics (Gate E tests policies separately, does not ratify).
3. Unratified structural/thermal/contract decisions recorded in OPEN_BLOCKERS.

Overall: **PARTIAL_BLOCKED** pending independent re-audit and Codex build/runtime
gates. This report does not authorize merge, production activation or lifting
default-OFF.
"""
    write_text("REPORT.md", report)
    write_text("SOURCE_MAP.md", f"""# SOURCE_MAP — MASTER-REMEDIATION-2

- Base/successor: `{BASE}` (CROSS-SYSTEM-COUPLING-NATIVE-2).
- Historical inputs read-only: remediation `7016de18...` (MASTER-REMEDIATION-1),
  predecessor `ca49a8b7...`, audit `{AUDIT_SHA}` (MASTER-INDEPENDENT-AUDIT-1),
  Structural Reference RD1 `61db3d35...`, Structural Matter Native `6f23e8ea...`,
  Water RD2 `021b0929...` + RD3 `b51c5ea7...`, Spacetime RD1 `70bbb4de...`,
  Character Native `5d6dea12...`, Matter Native `e781300f...`, others in INPUT_LOCK.
- Own Python harness: `src/python/{{common,registry,aggregator,gate_a,gate_b_structural,
  gate_c_water,gate_d_matter,gate_e_spacetime,gate_f_transactions,gate_g_native}}.py`.
- Own scripts: `scripts/{{run_all,finalize,run_gate_h,gen_manifest,verify_manifest,build_handoff}}.py`.
- Own native source-only successor: `Game-CrossSystemCouplingNative-3` branch
  `terralab/cross-system-coupling-native-3` @ `{COUP3}`
  (`Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2Contracts.h/.cpp`,
  `Remediation2NativeTests.cpp`).
- Raw canonical evidence: `raw/deterministic/gate_A..H.json`,
  `run_meta.json`, `final_acceptance.json`; telemetry: `raw/telemetry/timings.json`.
""")
    print("handoff docs written")


if __name__ == "__main__":
    raise SystemExit(main())
