"""Gate G: native gap trace and successor worktrees (F-AUD-07). Source-only."""
from __future__ import annotations

import json
import os
import subprocess

from .common import PKG, check, digest, gate_result
from .registry import REQUIRED_GATES

PROJECT = r"C:\Users\Hasee\Desktop\projekt"
REPO = os.path.join(PROJECT, "Game")
WORKTREE = os.path.normpath(os.path.join(PKG, "..", "..", ".."))
BASE = "7ad3a5fe5e89b9d212842d00f323a383c7770c35"
LOCK_REL = "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-2/INPUT_LOCK.json"
COUP3_PATH = os.path.join(PROJECT, "Game-CrossSystemCouplingNative-3")
COUP3_BRANCH = "terralab/cross-system-coupling-native-3"
COUP3_SHA = "936af04d38f6b6d16365742e57046db44d6715df"
REQUIRED = {
    "remediation": "7016de187604435bdc189cac953cd2180f09c3b6",
    "successor": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
    "predecessor": "ca49a8b7b7cafe372bc7dc6d412b109415dceff6",
    "native_baseline": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
    "crafting_rd1": "84bee5b0e666a9d4793b08fbceccc934ec4dc1cc",
    "em_rd1": "3e2d2f22dbdbec86256a8d70f9005b134cebf7ca",
}
NATIVE_IDS = [
    "AM-NUMERICAL-CORE-NATIVE-1", "STRUCTURAL-MATTER-NATIVE-1",
    "MATTER-INTERACTION-NATIVE-1", "CHARACTER-PHYSICS-NATIVE-1",
    "WORLD-SIMULATION-NATIVE-1", "PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1",
]
NATIVE_PATHS = {
    "AM-NUMERICAL-CORE-NATIVE-1": "Game/Source/Game/AM",
    "STRUCTURAL-MATTER-NATIVE-1": "Game/Source/Game/SMS",
    "MATTER-INTERACTION-NATIVE-1": "Game/Source/Game/Materials/Matter",
    "CHARACTER-PHYSICS-NATIVE-1": "Game/Source/Game/CharacterPhysics",
    "WORLD-SIMULATION-NATIVE-1": "Game/Source/Game/WorldSimNative",
    "PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1": "Game/docs/PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1/src/cpp",
}


def _git(args, cwd=REPO):
    p = subprocess.run(["git", "-C", cwd] + args, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True)
    return p.returncode, p.stdout.strip(), p.stderr.strip()


def _worktrees():
    rc, out, _ = _git(["worktree", "list", "--porcelain"])
    mapping = {}
    cur = None
    for line in out.splitlines():
        if line.startswith("worktree "):
            cur = line[len("worktree "):].strip()
        elif line.startswith("branch refs/heads/"):
            mapping[line[len("branch refs/heads/"):].strip()] = cur
    return mapping


def _build_trace():
    rows = [
        {
            "finding_id": "F-AUD-02",
            "original_sha": "61db3d35afb327d8b1f58fd684670a540488e424",
            "path_line": [
                "Game-Structural-Reference-RD-1/.../results/raw/E3_fracture_gc.json",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsFEMFracture.cpp:12-16",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsFEM.h:143-170",
            ],
            "fixed_python_algorithm": "MASTER-REMEDIATION-2/src/python/gate_b_structural.py: E3 lattice original geometry/calibration + independent E3/E06; retains original FAIL",
            "current_cpp_implementation": "SMS native unchanged: original Gc=300kJ/m2, sigma0=30MPa crack-band source; E3 FAIL preserved; no validated passing algorithm",
            "missing_transfer": "No validated physical E3 closure algorithm; through-crack/mesh objectivity remains FAIL/OPEN; do not port speculative fix",
            "minimal_patch_scope": "sms-native successor only if a validated E3 algorithm exists; no production activation",
            "codex_test": ["Game.SMS.Native.E3FixedNominalGc", "Game.SMS.Native.E3PostPeakCandidateIsolated"],
            "dependencies": ["STRUCTURAL-MATTER-NATIVE-1 lock 6f23e8ea", "BUILD/CPP_TEST NOT_RUN"],
            "status": "OPEN_NO_CONFIRMED_PHYSICAL_FIX",
        },
        {
            "finding_id": "F-AUD-03",
            "original_sha": "6f23e8ea053966f849fe56a5455922e5de360998",
            "path_line": [
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsTestsAudit.cpp:81-181",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsStateBasedPD.cpp:1-380",
                "Game-StructuralMatterNative-1/Game/Source/Game/SMS/SmsThermal.cpp:122-340",
            ],
            "fixed_python_algorithm": "Gate B: real 2D PD HIGH04 dt/dt2/dt4; faithful HIGH05 ~14.7% FAIL; independent HIGH06 FEM; HIGH07 enumeration",
            "current_cpp_implementation": "SMS native already has HIGH05 FAIL-preserved state-based PD, HIGH06 thermal FEM, HIGH07 oracle; full HIGH04 dynamic velocity-ledger kernel not ported; tests NOT_RUN",
            "missing_transfer": "Original full RD-2 30000-step HIGH04 dynamic PD velocity-ledger kernel; native test execution",
            "minimal_patch_scope": "SMS native future successor; test-only; keep HIGH05 FAIL; no production runtime",
            "codex_test": ["Game.SMS.Native.High04VelocityLedger", "High05StateBasedAffine",
                           "High06ThermalOracle", "High07LatticeOracle"],
            "dependencies": ["STRUCTURAL-MATTER-RD-2", "Codex compile/UE test"],
            "status": "PARTIAL_OPEN",
        },
        {
            "finding_id": "F-AUD-04",
            "original_sha": "b51c5ea7ffdfee5ab50e67fe00222ff0438707aa",
            "path_line": [
                "Game-WaterAdaptiveRD3/.../src/cpp/WaterDfsphR3.h:42-174",
                "Game-WaterAdaptiveRD3/.../src/cpp/WaterDfsphR3.cpp:441-648",
            ],
            "fixed_python_algorithm": "Gate C: locked RD3 Python replay + independent Shepard/boundary separation + split/merge ledger; S1/mixed/C8 FAIL retained",
            "current_cpp_implementation": "WaterDfsphR3 candidate unchanged; V0/V2 vmax 0.1364/0.0884 > 0.01; mixed 611.6/191.2 > 0.981; C8 NOT_RUN; SPH stepping OFF",
            "missing_transfer": "No validated physical DFSPH S1/mixed/C8 fix; projection loss still OPEN; do not port hidden clamp/XSPH as viscosity",
            "minimal_patch_scope": "Water candidate only after real solver fix; keep SPH production stepping OFF",
            "codex_test": ["real DFSPH S1", "mixed interface", "C8 floating body", "projection loss"],
            "dependencies": ["WATER-ADAPTIVE-...-RD-3 lock b51c5ea7", "owner water profile"],
            "status": "OPEN_FAIL_RETAINED",
        },
        {
            "finding_id": "F-AUD-05",
            "original_sha": "e781300f8fdd00273754effaecbd5ed22f3efcef",
            "path_line": [
                "Game-MatterInteraction-Native-1/Game/Source/Game/Materials/Matter/MatterThermalCore.h",
                "Game/Source/Game/Materials/MaterialProfile.h:174-188,278-294",
                "Game/docs/data/materials.csv:3400",
            ],
            "fixed_python_algorithm": "Gate D: real blob line verification + independent enthalpy/stoichiometry/Joule/RC/MNA/magnetic oracles; WATER_PROFILE_OPEN",
            "current_cpp_implementation": "Matter native unchanged; production water profile from catalog 273/373/350016 vs Ice 273.15/373.15/334000; no silent change",
            "missing_transfer": "Owner decision A/B/C not ratified; versioned save migration and unified authority not applied",
            "minimal_patch_scope": "Materials/MaterialProfile.h/.cpp + catalog/CSV + save migration after owner decision",
            "codex_test": ["Game.Data.EnvironmentParity", "latent heat 1050048 J", "save/load migration"],
            "dependencies": ["OWNER WATER_PROFILE_OPEN", "EM RD1 3e2d2f22"],
            "status": "OWNER_DECISION_OPEN",
        },
        {
            "finding_id": "F-AUD-06",
            "original_sha": "70bbb4dee3bbc1c141781c2b3cb42a19bcac05f3",
            "path_line": [
                "Game-SpacetimeFieldsRD1/.../raw/S06.json",
                "Game-SpacetimeFieldsRD1/.../scripts/experiments_s06_s10.py:37-104",
                "Game-SpacetimeFieldsRD1/.../src/cpp/SPACETIME_FIELDS_CORE.h",
            ],
            "fixed_python_algorithm": "Gate E: original S06 replay + COM-multipole quadrupole candidate; original far p95 0.99% CPU only; cube adversarial 4.69% FAIL; quadrupole_off killed",
            "current_cpp_implementation": "Spacetime RD1 unchanged; monopole original FAIL 2.39% p95, tree slope >1.5; no native quadrupole candidate or GPU measurement",
            "missing_transfer": "Quadrupole/adversarial suite and native/GPU rerun not validated; cube octupole failure open",
            "minimal_patch_scope": "future Spacetime native successor only after adversarial+workload proof; clock/portal owner decision separately",
            "codex_test": ["S06 original/adversarial p95", "direct FP64 oracle", "work counts", "clock/portal policies"],
            "dependencies": ["SPACETIME RD1 lock 70bbb4de", "OWNER clock/portal policy"],
            "status": "OPEN_PARTIAL_CPU_ONLY",
        },
        {
            "finding_id": "F-AUD-07",
            "original_sha": "7abb51be6d543091abc9835c6a63f0f2b225ccae",
            "path_line": [
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2Contracts.h",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2NativeTests.cpp",
            ],
            "fixed_python_algorithm": "Gate G trace + Gate F stateful model",
            "current_cpp_implementation": "CROSS-SYSTEM-COUPLING-NATIVE-3 source-only contracts/tests committed at 936af04d38f6b6d16365742e57046db44d6715df; other five native candidates unchanged (no confirmed physical fix)",
            "missing_transfer": "Build/compile/UHT/UE automation/runtime execution of coupling-3 and six native candidates",
            "minimal_patch_scope": "Codex compile/test in isolated successor worktrees; default OFF; no production",
            "codex_test": ["Game.CrossSystem.Native.Remediation2.E17..E24", "native candidate tests"],
            "dependencies": ["BUILD/CPP_TEST/UE/RUNTIME NOT_RUN", "independent re-audit"],
            "status": "SOURCE_ONLY_NOT_COMPILED",
        },
        {
            "finding_id": "F-AUD-08",
            "original_sha": "7ad3a5fe5e89b9d212842d00f323a383c7770c35",
            "path_line": [
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2Contracts.cpp",
                "Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2NativeTests.cpp",
                "MASTER-REMEDIATION-2/src/python/gate_f_transactions.py",
            ],
            "fixed_python_algorithm": "Gate F stateful E17-E24 + seven audit survivors closed",
            "current_cpp_implementation": "Coupling-native-3 C++17 source-only contracts for E17-E24 and source-only tests; NOT compiled/executed",
            "missing_transfer": "Real compile/UE automation execution; production wiring still forbidden",
            "minimal_patch_scope": "CROSS-SYSTEM-COUPLING-NATIVE-3 owned files only; default OFF",
            "codex_test": ["Game.CrossSystem.Native.Remediation2.E17AtomicRejection",
                           "E18DuplicateStale", "E19CrossOwner", "E20SaveReloadCrash",
                           "E21EnergyOnce", "E22ClockPortal", "E23TopologySplit",
                           "E24BudgetDeferral"],
            "dependencies": ["coupling-3 SHA 936af04d", "Codex build"],
            "status": "SOURCE_ONLY_CONFIRMED_PYTHON_FIX",
        },
        {
            "finding_id": "F-AUD-09",
            "original_sha": "7016de187604435bdc189cac953cd2180f09c3b6",
            "path_line": ["MASTER-REMEDIATION-2/scripts/gen_manifest.py",
                          "MASTER-REMEDIATION-2/scripts/verify_manifest.py"],
            "fixed_python_algorithm": "Gate H deterministic/telemetry split + strict manifest + replay twice",
            "current_cpp_implementation": "not applicable (evidence/process only)",
            "missing_transfer": "none native; independent re-audit required",
            "minimal_patch_scope": "audit package only",
            "codex_test": ["manifest verify after disposable replay"],
            "dependencies": ["Gate H"],
            "status": "FIXED_SCOPED_CPU",
        },
        {
            "finding_id": "F-AUD-01",
            "original_sha": "7016de187604435bdc189cac953cd2180f09c3b6",
            "path_line": ["MASTER-REMEDIATION-2/src/python/aggregator.py",
                          "MASTER-REMEDIATION-2/src/python/gate_a.py"],
            "fixed_python_algorithm": "Gate A fail-closed aggregator + negative controls",
            "current_cpp_implementation": "not applicable (acceptance harness Python only)",
            "missing_transfer": "none",
            "minimal_patch_scope": "audit package only",
            "codex_test": ["run_gate_a negative controls"],
            "dependencies": ["Gate A"],
            "status": "FIXED_SCOPED_CPU",
        },
    ]
    return rows


def run_gate_g(run_id):
    checks = []
    # 1 lock 19 packages (read via git from locked commit; works in disposable replay)
    rc_lock, lock_text, _ = _git(["show", f"{BASE}:{LOCK_REL}"])
    if rc_lock != 0 or not lock_text:
        return gate_result("G", REQUIRED_GATES["G"]["name"], [], [],
                           execution_status="ERROR", physical_verdict="FAIL",
                           errors=["locked INPUT_LOCK unreadable from git: " + lock_text])
    lock = json.loads(lock_text)
    cands = lock.get("candidates", [])
    wts = _worktrees()
    head_ok = True
    clean_ok = True
    rows = []
    for c in cands:
        wt = wts.get(c["branch"])
        if not wt:
            head_ok = False
            rows.append({"id": c["id"], "worktree": None, "head_ok": False})
            continue
        rc_h, h, _ = _git(["rev-parse", "HEAD"], cwd=wt)
        rc_s, st, _ = _git(["status", "--porcelain"], cwd=wt)
        ok_h = (h == c["head_sha"])
        ok_s = (st == "")
        head_ok = head_ok and ok_h
        clean_ok = clean_ok and ok_s
        rows.append({"id": c["id"], "head_ok": ok_h, "clean": ok_s})
    req_ok = True
    req_detail = {}
    for k, sha in REQUIRED.items():
        rc, obj_type, _ = _git(["cat-file", "-t", sha])
        req_detail[k] = {"sha": sha, "type": obj_type}
        req_ok = req_ok and obj_type == "commit"
    anc = {}
    for parent, child in (("ca49a8b7b7cafe372bc7dc6d412b109415dceff6", "7016de187604435bdc189cac953cd2180f09c3b6"),
                          ("7016de187604435bdc189cac953cd2180f09c3b6", "7ad3a5fe5e89b9d212842d00f323a383c7770c35"),
                          ("7abb51be6d543091abc9835c6a63f0f2b225ccae", "7016de187604435bdc189cac953cd2180f09c3b6")):
        rc, _, _ = _git(["merge-base", "--is-ancestor", parent, child])
        anc[f"{parent[:8]}->{child[:8]}"] = (rc == 0)
    lock_ok = (len(cands) == 16 and head_ok and clean_ok and req_ok and all(anc.values()))
    checks.append(check("G_lock_19_packages_verified",
                        "16 locked candidates + predecessor + remediation + successor heads/ancestry",
                        "16 heads clean/match, required commits present, ancestors true",
                        {"candidates": len(cands), "rows": rows, "required": req_detail, "ancestry": anc},
                        lock_ok))
    # 2 six native candidates unchanged
    native_rows = []
    native_ok = True
    for c in cands:
        if c["id"] in NATIVE_IDS:
            wt = wts.get(c["branch"])
            h = _git(["rev-parse", "HEAD"], cwd=wt)[1] if wt else None
            st = _git(["status", "--porcelain"], cwd=wt)[1] if wt else "MISSING"
            ok = h == c["head_sha"] and st == ""
            native_ok = native_ok and ok
            native_rows.append({"id": c["id"], "head": h, "clean": st == ""})
    checks.append(check("G_six_native_candidates_unchanged",
                        "six native candidate worktrees exact HEAD/clean vs successor INPUT_LOCK",
                        "6/6 match/clean", native_rows, native_ok))
    # 3 bStamina false in locked character native
    char_sha = "5d6dea12112d840958645c4a3f20b6a023241b51"
    tr_txt = _git(["show", f"{char_sha}:Game/Source/Game/CharacterPhysics/CharacterPhysicsTransition.cpp"])[1]
    hdr_txt = _git(["show", f"{char_sha}:Game/Source/Game/CharacterPhysics/CharacterPhysicsTransition.h"])[1]
    stamina_ok = ("Out.bStaminaResourcePresent = false;" in tr_txt
                  and "bStaminaResourcePresent = false" in hdr_txt
                  and "bStaminaResourcePresent = true" not in tr_txt
                  and "if (bStaminaResourcePresent)" not in tr_txt)
    checks.append(check("G_bStamina_false_preserved",
                        "locked Character native source check",
                        "bStaminaResourcePresent=false assignment + header default; no true/gate",
                        {"transition_cpp_has_false": "Out.bStaminaResourcePresent = false;" in tr_txt,
                         "header_default_false": "bStaminaResourcePresent = false" in hdr_txt,
                         "true_found": "bStaminaResourcePresent = true" in tr_txt}, stamina_ok))
    # 4 reaper special case search in six committed native dirs
    reaper_hits = []
    for c in cands:
        if c["id"] not in NATIVE_IDS:
            continue
        rc, out, _ = _git(["grep", "-n", "-i", "-e", "reaper", c["head_sha"], "--", NATIVE_PATHS[c["id"]]])
        if rc == 0 and out:
            for ln in out.splitlines():
                text = ln.split(":", 2)[-1].strip()
                reaper_hits.append({"id": c["id"], "line": text})
    special = [h for h in reaper_hits
               if ("reaper" in h["line"].lower()
                   and any(tok in h["line"] for tok in ("if (", "if(", "==", "!=", "0.5", "speed", "damage")))]
    checks.append(check("G_no_reaper_special_case",
                        "git grep reaper over six locked native source dirs",
                        "no conditional special-case branch (comment ok)",
                        {"hits": reaper_hits, "special_branches": special}, len(special) == 0))
    # 5 default OFF no production callsites in main repo production source tree
    src_root = os.path.join(REPO, "Game", "Source")
    forbidden = ("CrossSystemCoupling", "CrossSystemTransaction", "CrossSystemAdapters",
                 "Remediation2Contracts", "CROSS-SYSTEM-COUPLING-NATIVE-3")
    prod_hits = []
    for root, _, names in os.walk(src_root):
        for nm in names:
            if nm.endswith((".h", ".cpp", ".cs", ".ini", ".json")):
                p = os.path.join(root, nm)
                txt = open(p, encoding="utf-8", errors="replace").read()
                for tok in forbidden:
                    if tok in txt:
                        prod_hits.append({"file": os.path.relpath(p, src_root), "token": tok})
    rc_d, dnames, _ = _git(["diff", "--name-only", f"{BASE}..terralab/master-remediation-2"], cwd=REPO)
    non_docs = [x for x in dnames.splitlines() if x and not x.startswith("Game/docs/")]
    checks.append(check("G_default_off_no_production_callsites",
                        "production Game/Source scan + git diff base..HEAD non-docs check",
                        "no forbidden adapter references; changes only under Game/docs",
                        {"prod_hits": prod_hits, "non_docs_changes": non_docs},
                        len(prod_hits) == 0 and len(non_docs) == 0))
    # trace file
    trace_rows = _build_trace()
    trace = {"schema": "master-remediation-2.native-remediation-gap.v1",
             "base": BASE,
             "note": "Source-only trace; no compile/runtime; PRODUCTION_ACCEPTANCE=false",
             "rows": trace_rows}
    trace_path = os.path.join(PKG, "NATIVE_REMEDIATION_GAP.json")
    with open(trace_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(trace, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")
    covered = sorted(r["finding_id"] for r in trace_rows)
    need = sorted([f"F-AUD-0{i}" for i in range(1, 10)])
    trace_ok = (covered == need and all(all(k in r for k in (
        "original_sha", "path_line", "fixed_python_algorithm", "current_cpp_implementation",
        "missing_transfer", "minimal_patch_scope", "codex_test", "dependencies", "status"))
        for r in trace_rows))
    checks.append(check("G_native_trace_complete_for_all_findings",
                        "NATIVE_REMEDIATION_GAP.json trace completeness for F-AUD-01..09",
                        "9 findings present with required fields and OPEN/SOURCE_ONLY statuses",
                        {"covered": covered, "file_digest": digest(trace_rows)}, trace_ok))
    # 6 native successor worktrees
    exists = os.path.isdir(COUP3_PATH)
    rc_b, br, _ = _git(["rev-parse", "--abbrev-ref", "HEAD"], cwd=COUP3_PATH) if exists else (1, "", "")
    rc_h, h3, _ = _git(["rev-parse", "HEAD"], cwd=COUP3_PATH) if exists else (1, "", "")
    rc_s, st3, _ = _git(["status", "--porcelain"], cwd=COUP3_PATH) if exists else (1, "MISSING", "")
    rc_df, dfiles, _ = _git(["diff", "--name-only", f"{BASE}..{COUP3_SHA}"]) if exists else (1, "", "")
    files_ok = all(x.startswith("Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/")
                   for x in dfiles.splitlines() if x)
    wt_ok = (exists and br == COUP3_BRANCH and h3 == COUP3_SHA and st3 == ""
             and files_ok and bool(dfiles.strip()))
    checks.append(check("G_native_successor_worktrees_created",
                        "native successor worktree/branch/commit verified by git",
                        f"{COUP3_BRANCH} @ {COUP3_SHA}, clean, owned docs files only",
                        {"path": COUP3_PATH, "branch": br, "head": h3, "clean": st3 == "",
                         "changed_files": dfiles.splitlines()}, wt_ok))
    # 7 source-only static check of successor files
    cpp_dir = os.path.join(COUP3_PATH, "Game", "docs", "CROSS-SYSTEM-COUPLING-NATIVE-3", "src", "cpp")
    files_src = ["Remediation2Contracts.h", "Remediation2Contracts.cpp", "Remediation2NativeTests.cpp"]
    static = {}
    src_ok = True
    for fn in files_src:
        p = os.path.join(cpp_dir, fn)
        if not os.path.exists(p):
            static[fn] = "MISSING"
            src_ok = False
            continue
        txt = open(p, encoding="utf-8", errors="replace").read()
        static[fn] = {
            "bytes": len(txt.encode()),
            "has_ue_headers": "#include \"CoreMinimal.h\"" in txt or "Misc/AutomationTest.h" in txt,
            "not_compiled_marker": "NOT COMPILED" in txt or "NOT_COMPILED" in txt,
            "has_namespace": "namespace CrossSystemRemediation2" in txt,
            "has_finite": "std::isfinite" in txt,
        }
        src_ok = src_ok and (not static[fn]["has_ue_headers"]) and static[fn]["has_namespace"]
    if isinstance(static.get("Remediation2Contracts.cpp"), dict):
        src_ok = src_ok and static["Remediation2Contracts.cpp"].get("has_finite", False)
    checks.append(check("G_native_successor_sources_source_only",
                        "static check of coupling-native-3 source files: standard C++17, no UE headers, namespace, finite guards",
                        "all files present, source-only static checks pass; no compile claim",
                        static, src_ok))
    # 8 build not run
    checks.append(check("G_build_cpp_test_ue_runtime_executed",
                        "build/CPP test/UE/runtime status",
                        "must be executed and pass for integration; currently NOT_RUN",
                        {"BUILD": "NOT_RUN", "CPP_TEST": "NOT_RUN", "UE": "NOT_RUN",
                         "RUNTIME": "NOT_RUN", "GPU": "NOT_MEASURED"},
                        False))
    phys_ok = all(c["passed"] for c in checks)
    return gate_result("G", REQUIRED_GATES["G"]["name"], checks, [],
                       physical_verdict="NOT_RUN" if not phys_ok else "PASS",
                       notes="Source-only native trace; build/CPP/UE/runtime NOT_RUN; GPU NOT_MEASURED; default OFF; no production callsites.",
                       extra={"native_trace": trace_rows, "successor": {"branch": COUP3_BRANCH,
                                                                      "sha": COUP3_SHA, "path": COUP3_PATH}})
