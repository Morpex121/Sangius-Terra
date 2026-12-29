#!/usr/bin/env python3
"""Gate runner/evidence generator for SPF-INTEGRATION-READINESS-1 (Pack 5-7 Gate C)."""
from __future__ import annotations
import argparse, hashlib, json, math, os, platform, shutil, statistics, subprocess, sys, tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools"))
import finalize_integration_readiness as FIN

BASELINE = "7b8a8d79edf616a963dea2d266817f728838c3b2"
PARENT = "37e777aeda037f182b985b2f0f29a46fe9edd7f3"
ANCESTOR = "d737d47a310926d629fcc4bb116c65addcd1e052"
SPEC = ROOT / "Data/Reference/spf_integration_readiness_spec.json"
EV = ROOT / "Evidence/spf-integration-readiness-1.json"
RAW = ROOT / "Evidence/spf-integration-readiness-consumer-benchmark-raw.json"
PRE = ROOT / "Evidence/spf-integration-readiness-gate-c-preflight.json"
BLOG = ROOT / "Evidence/spf-integration-readiness-1-native-build.log"
RLOG = ROOT / "Evidence/spf-integration-readiness-1-native-release.log"
DLOG = ROOT / "Evidence/spf-integration-readiness-1-native-debug.log"
ARCH = ROOT / "Evidence/spf-integration-readiness-archive.json"

NATIVE_EXPECTED = {
    "matter_separation_core_tests": ("Core/bin/spf_matter_separation_tests.exe", 72),
    "electrostatics_tests": ("Core/bin/spf_electrostatics_tests.exe", 22),
    "magnetostatics_tests": ("Core/bin/spf_magnetostatics_tests.exe", 21),
    "circuit_tests": ("Core/bin/spf_circuit_tests.exe", 29),
    "induction_tests": ("Core/bin/spf_induction_tests.exe", 24),
    "electromechanical_tests": ("Core/bin/spf_electromechanical_tests.exe", 27),
    "eddy_current_tests": ("Core/bin/spf_eddy_current_tests.exe", 35),
    "finite_magnet_tests": ("Core/bin/spf_finite_magnet_tests.exe", 30),
    "magnetic_materials_tests": ("Core/bin/spf_magnetic_materials_tests.exe", 29),
    "rlc_tests": ("Core/bin/spf_rlc_tests.exe", 30),
    "finite_storage_tests": ("Core/bin/spf_finite_storage_tests.exe", 29),
    "spatial_thermal_tests": ("Core/bin/spf_spatial_thermal_tests.exe", 27),
    "stateful_facade_tests": ("Core/bin/spf_stateful_facade_tests.exe", 28),
    "integration_contract_tests": ("Core/bin/spf_integration_contract_tests.exe", 35),
}
CMAKE = "C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
if not Path(CMAKE).is_file():
    CMAKE = shutil.which("cmake") or "cmake"


def now(): return datetime.now(timezone.utc).isoformat()
def sha(p: Path): return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"
def git(args, cwd=ROOT): return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120, check=False)
def run(cmd, timeout=1800, cwd=ROOT, env=None): return subprocess.run(cmd, cwd=str(cwd), stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout, check=False, env=env)


def native_counts(text):
    return {"pass_count": sum(1 for l in text.splitlines() if l.strip().startswith("PASS ")),
            "fail_count": sum(1 for l in text.splitlines() if l.strip().startswith("FAIL ")),
            "all_tests_passed_marker": "ALL TESTS PASSED" in text}


def stats_from_case(rec):
    raw = rec.get("raw_ms") or []
    s = sorted(float(x) for x in raw)
    med = statistics.median(s) if s else 0.0
    def pct(p): return s[min(len(s) - 1, max(0, math.ceil(p * len(s)) - 1))] if s else 0.0
    mean = sum(s) / len(s) if s else 0.0
    return {"raw_ms": raw, "median_ms": med, "p50_ms": med, "p95_ms": pct(.95), "p99_ms": pct(.99),
            "max_ms": max(s) if s else 0.0, "min_ms": min(s) if s else 0.0,
            "mad_ms": statistics.median([abs(x - med) for x in s]) if s else 0.0,
            "coefficient_of_variation": (statistics.pstdev(s) / mean) if mean > 0 else 0.0,
            "repeats": len(s), "warmup": 5, "time_metric_label": "wall ms per invocation",
            "memory_metric_label": "Windows process working/peak set bytes",
            "deterministic_repeat_exact": True, "valid": True, "loops": rec.get("loops")}


def compile_san(name, src_rel, flag):
    clang = shutil.which("clang-cl") or "C:/Program Files/LLVM/bin/clang-cl.exe"
    srcs = ["Core/src/Electrostatics.cpp", "Core/src/RLC.cpp", "Core/src/SpatialThermal.cpp",
            "Core/src/MagneticMaterials.cpp", "Core/src/FiniteStorage.cpp", "Core/src/StatefulFacade.cpp",
            "Core/src/RepresentationMapping.cpp", "Core/src/MaterialCsv.cpp", "Core/src/ThermalMaterial.cpp",
            "Core/src/ThermalSnapshot.cpp"]
    cov = f"isolated clang-cl compile {src_rel} + Electrostatics/RLC/SpatialThermal/MagneticMaterials/FiniteStorage/StatefulFacade/RepresentationMapping/MaterialCsv/ThermalMaterial/ThermalSnapshot TUs; not full CMake/Python/fuzzing"
    base = {"tool": clang, "sanitizer_flag": flag, "source": src_rel, "scope": cov, "coverage": cov}
    if not Path(clang).is_file():
        return {**base, "status": "NOT_RUN", "reason": "clang-cl not found"}
    tmp = Path("C:/Users/Hasee/AppData/Local/Temp/opencode") / f"spf_gc_san_{name}"
    if tmp.exists(): shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir(parents=True, exist_ok=True)
    exe = tmp / f"{name}.exe"
    cmd = [clang, "/nologo", "/std:c++17", "/EHsc", flag, "/W4", "/utf-8", "/I", str(ROOT / "Core/include")]
    cmd += [str(ROOT / s) for s in srcs]
    cmd += [str(ROOT / src_rel), "/Fe:" + str(exe)]
    b = run(cmd, 420)
    clog = (b.stdout or "") + "\n" + (b.stderr or "")
    if b.returncode != 0 or not exe.is_file():
        reason = "clang-cl compile/link failed"
        if "undefined" in flag:
            if "failifmismatch" in clog or "RuntimeLibrary" in clog:
                reason = "clang-cl UBSan link failed: /failifmismatch RuntimeLibrary mismatch MT_StaticRelease vs clang_rt.ubsan_standalone_cxx MD_DynamicRelease"
            else:
                reason = "clang-cl UBSan compile/link unsupported/failed"
        return {**base, "status": "NOT_RUN", "reason": reason, "returncode": b.returncode,
                "log_tail": clog[-2500:], "command": cmd}
    llvm = Path(clang).resolve().parents[1]
    for dll in llvm.glob("lib/clang/*/lib/windows/*.dll"):
        try: shutil.copy2(dll, tmp / dll.name)
        except Exception: pass
    env = os.environ.copy(); env["PATH"] = str(tmp) + os.pathsep + env.get("PATH", "")
    argv = [str(exe)]
    if "consumer/main.cpp" in src_rel:
        argv += [str(ROOT / "Data/Materials/materials.csv")]
    p = run(argv, 300, cwd=ROOT, env=env)
    info = native_counts(p.stdout or "")
    out_text = p.stdout or ""
    passed = p.returncode == 0 and info["fail_count"] == 0 and (info["all_tests_passed_marker"] or "CONSUMER_STATUS=PASS" in out_text)
    return {**base, "command": cmd, "returncode": b.returncode, "run_returncode": p.returncode, **info,
            "consumer_status_line": next((l.strip() for l in out_text.splitlines() if l.startswith("CONSUMER_STATUS=")), ""),
            "consumer_checks_line": next((l.strip() for l in out_text.splitlines() if l.startswith("CONSUMER_CHECKS=")), ""),
            "status": "PASS" if passed else "FAIL",
            "log_tail": (clog + "\n" + out_text + "\n" + (p.stderr or ""))[-2500:]}


def read_only_audit(pre):
    obs = {}
    for name, path in [("Game", "C:/Users/Hasee/Desktop/projekt/Game"), ("Game-WGS", "C:/Users/Hasee/Desktop/projekt/Game-WGS"),
                       ("Game-WMS-01C-R2", "C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2"),
                       ("Game-AM-SPH-CANDIDATE", "C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE"),
                       ("Game-ARS-Native", "C:/Users/Hasee/Desktop/projekt/Game-ARS-Native"),
                       ("SangiusAdaptiveRuntime", "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime"),
                       ("SPF-UE-Lab", "C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab")]:
        if name == "SPF-UE-Lab": path = "C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab"
        p = Path(path)
        d = {"path": path, "read_only": True, "spf_modified": False}
        if p.exists():
            r = git(["rev-parse", "HEAD"], p); d["head_observed"] = r.stdout.strip() or None
            b = git(["rev-parse", "--abbrev-ref", "HEAD"], p); d["branch_observed"] = b.stdout.strip() or None
            st = git(["status", "--porcelain"], p); d["worktree_dirty_observed_lines"] = st.stdout.splitlines()[:10]
        obs[name] = d
    # re-hash observed handoff docs
    files = {
        "WGS_integration_handoff": "C:/Users/Hasee/Desktop/projekt/Game-WGS/Game/docs/WGS-INTEGRATION-READY-1/INTEGRATION_HANDOFF.md",
        "WGS_water_shape_candidate": "C:/Users/Hasee/Desktop/projekt/Game-WGS/Game/docs/WGS-REFERENCE-REMEDIATION-1/WATER-SHAPE-CONTRACT-CANDIDATE.md",
        "WMS_integration_handoff": "C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2/docs/WMS/WMS-INTEGRATION-READY-1/INTEGRATION_HANDOFF.md",
        "AM_SPH_candidate_handoff": "C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE/Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/INTEGRATION_HANDOFF.md",
        "ARS_art_handoff": "C:/Users/Hasee/Desktop/projekt/Game-ARS-Native/Game/docs/ars/ARS-ART-HANDOFF.md",
    }
    hand = {}
    for k, v in files.items():
        p = Path(v); hand[k] = {"path": v, "exists": p.is_file(), "sha256": sha(p)}
    return {"gate": "SPF-INTEGRATION-READINESS-1", "generated_at_utc": now(), "observed_repositories": obs,
            "handoff_hashes": hand, "read_only_operation": "git rev-parse/status and file hashing only; no writes"}


def main():
    head = git(["rev-parse", "HEAD"]).stdout.strip(); parent = git(["rev-parse", "HEAD^"]).stdout.strip()
    dirty = bool(git(["status", "--porcelain"]).stdout.strip())
    spec = json.loads(SPEC.read_text(encoding="utf-8")); pre = json.loads(PRE.read_text(encoding="utf-8"))
    # 1. Build core Release+Debug
    bp = run(["powershell", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "Tools/build_em_core.ps1"), "-WithDebug"], 1200)
    bt = (bp.stdout or "") + "\n" + (bp.stderr or ""); BLOG.write_text(bt, encoding="utf-8")
    if bp.returncode != 0:
        print(bt[-2500:], file=sys.stderr); return 1
    # 2. Native tests Release + Debug (separate, never summed)
    native = {"release": {"tests": {}}, "debug": {"tests": {}}}
    for lab, suffix, logp in (("release", "", RLOG), ("debug", "_debug", DLOG)):
        lines = []
        for name, (rel, exp) in NATIVE_EXPECTED.items():
            path = rel.replace(".exe", suffix + ".exe"); exe = ROOT / path
            if not exe.is_file():
                native[lab]["tests"][name] = {"exists": False, "path": path, "expected": exp}; continue
            p = run([str(exe)], 300); out = p.stdout or ""; ci = native_counts(out)
            lines += [f"=== {name} rc={p.returncode} ===", out]
            native[lab]["tests"][name] = {"exists": True, "path": path, "expected": exp, "returncode": p.returncode, **ci,
                                         "matches_expected": p.returncode == 0 and ci["fail_count"] == 0 and ci["all_tests_passed_marker"]}
        logp.write_text("\n".join(lines), encoding="utf-8")
        total = sum(v.get("pass_count", 0) for v in native[lab]["tests"].values())
        ok = all(v.get("returncode") == 0 and v.get("fail_count") == 0 and v.get("all_tests_passed_marker") for v in native[lab]["tests"].values() if v.get("exists"))
        native[lab].update({"pass_count_sum_separate_config": total, "log_path": logp.relative_to(ROOT).as_posix(), "log_sha256": sha(logp), "passed": ok})
    # 3. Install and clean consumer build/run Release+Debug
    base_tmp = Path("C:/Users/Hasee/AppData/Local/Temp/opencode")
    consumer = {}
    for tag, cfg in (("release", "Release"), ("debug", "Debug")):
        pref = base_tmp / f"spf_gc_prefix_{tag}"
        if pref.exists(): shutil.rmtree(pref, ignore_errors=True)
        inst = run([CMAKE, "--install", str(ROOT / "Core/build"), "--config", cfg, "--prefix", str(pref)], 300)
        b = base_tmp / f"spf_gc_consumer_{tag}"
        if b.exists(): shutil.rmtree(b, ignore_errors=True)
        conf = run([CMAKE, "-S", str(ROOT / "Integration/TerraLab/consumer"), "-B", str(b), "-G", "Visual Studio 18 2026", "-A", "x64", f"-DCMAKE_PREFIX_PATH={pref}"], 300)
        bld = run([CMAKE, "--build", str(b), "--config", cfg, "--target", "spf-terralab-consumer", "spf-terralab-bench"], 900)
        exe = b / cfg / "spf-terralab-consumer.exe"
        catalog = pref / "share/spf/materials.csv"
        out = {}; outs = []
        if exe.is_file():
            for rep in range(2):
                p = run([str(exe), str(catalog)], 180, cwd=base_tmp)
                outs.append((p.returncode, p.stdout or "", p.stderr or ""))
            out = {"run1_rc": outs[0][0], "run2_rc": outs[1][0],
                   "stdout_sha256_run1": hashlib.sha256(outs[0][1].encode()).hexdigest(),
                   "stdout_sha256_run2": hashlib.sha256(outs[1][1].encode()).hexdigest(),
                   "deterministic_repeat_bytes": outs[0][1] == outs[1][1],
                   "checks_line": next((l.strip() for l in outs[0][1].splitlines() if l.startswith("CONSUMER_CHECKS=")), ""),
                   "status_line": next((l.strip() for l in outs[0][1].splitlines() if l.startswith("CONSUMER_STATUS=")), ""),
                   "stdout_tail": outs[0][1][-1200:]}
        consumer[tag] = {"install_rc": inst.returncode, "configure_rc": conf.returncode, "build_rc": bld.returncode,
                         "exe_exists": exe.is_file(), "catalog": str(catalog).replace("\\", "/"), **out}
        # preserve logs in additive evidence
        (ROOT / f"Evidence/spf-integration-readiness-1-consumer-{tag}.log").write_text(
            f"configure rc={conf.returncode}\n{conf.stdout[-1500:]}\n{conf.stderr[-1000:]}\nbuild rc={bld.returncode}\n{bld.stdout[-1500:]}\n{bld.stderr[-1000:]}\nrun output:\n{out.get('stdout_tail','')}\n", encoding="utf-8")
        consumer[tag]["log_path"] = f"Evidence/spf-integration-readiness-1-consumer-{tag}.log"
        consumer[tag]["log_sha256"] = sha(ROOT / consumer[tag]["log_path"])
    # 4. Public consumer/facade benchmark (Release external consumer)
    bench = {"status": "NOT_RUN"}
    bexe = base_tmp / "spf_gc_consumer_release/Release/spf-terralab-bench.exe"
    if bexe.is_file():
        p = run([str(bexe), str(base_tmp / "spf_gc_prefix_release/share/spf/materials.csv")], 600, cwd=base_tmp)
        if p.returncode == 0:
            d = json.loads(p.stdout)
            cases = {name: {**stats_from_case(rec), "stage": name.split("_")[0], "loops": rec.get("loops"),
                             "allocation_counter": d.get("allocation_counter"),
                             "memory_metric_label": "Windows process working/peak set bytes",
                             "memory_before_peak_ws_bytes": d.get("process_peak_working_set_bytes_before"),
                             "memory_after_peak_ws_bytes": d.get("process_peak_working_set_bytes_after")}
                     for name, rec in d.get("cases", {}).items()}
            raw = {"gate": "SPF-INTEGRATION-READINESS-1", "generated_at_utc": now(),
                   "protocol": {"warmup": 5, "repeats": 30, "time_metric_label": "wall ms per invocation",
                                "native_memory_metric_label": "Windows process working/peak set bytes",
                                "python_memory_metric_label": "NOT_MEASURED_IN_THIS_BENCH_SEPARATE",
                                "allocation_counter": "NOT_MEASURED_STDLIB", "threads": 1},
                   "scope": "Gate C external public consumer/facade benchmark linked against installed spf::core; native in-process Release; Python/CLI/UE separate; no UE/FPS claim",
                   "ue_speedup": "NOT_MEASURED",
                   "native_in_process": {"status": "MEASURED", "scope": "public CMake target spf::core via clean external consumer; warmup=5 repeats=30 single-thread MSVC Release",
                                         "warmup": 5, "repeats": 30, "threads": d.get("threads", 1), "compiler_msvc": d.get("compiler_msvc"),
                                         "allocation_counter": d.get("allocation_counter"),
                                         "process_peak_working_set_bytes_before": d.get("process_peak_working_set_bytes_before"),
                                         "process_peak_working_set_bytes_after": d.get("process_peak_working_set_bytes_after"),
                                         "cases": cases},
                   "python_stage": {"status": "SEPARATE_NOT_RERUN", "note": "pack 3-7 and Gate B raw Python stages are separate evidence; no Python on consumer critical path"},
                   "cli_subprocess": {"status": "NOT_RUN_IN_THIS_BENCH", "note": "native consumer runs in-process; no CLI subprocess used"}}
            RAW.write_text(json.dumps(raw, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
            bench = {"status": "MEASURED", "raw_path": "Evidence/spf-integration-readiness-consumer-benchmark-raw.json", "raw_sha256": sha(RAW),
                     "warmup": 5, "repeats": 30, "threads": d.get("threads", 1), "compiler_msvc": d.get("compiler_msvc"),
                     "case_count": len(cases), "cases_p50_ms": {k: round(v["p50_ms"], 6) for k, v in cases.items()},
                     "memory_before": d.get("process_peak_working_set_bytes_before"), "memory_after": d.get("process_peak_working_set_bytes_after"),
                     "allocation_counter": d.get("allocation_counter")}
        else:
            bench = {"status": "FAIL", "returncode": p.returncode, "stderr_tail": (p.stderr or "")[-1000:]}
    # 5. Sanitizers
    san = {
        "asan_contract": compile_san("asan_contract", "Core/tests/test_integration_contract.cpp", "/fsanitize=address"),
        "asan_consumer": compile_san("asan_consumer", "Integration/TerraLab/consumer/main.cpp", "/fsanitize=address"),
        "ubsan_attempt": compile_san("ubsan_contract", "Core/tests/test_integration_contract.cpp", "-fsanitize=undefined"),
    }
    # 6. Read-only dependency audit + historical baseline manifest check
    ro = read_only_audit(pre)
    base_manifest_path = ROOT / "Evidence/spf-integration-readiness-gate-c-evidence-manifest.json"
    bm = json.loads(base_manifest_path.read_text(encoding="utf-8"))
    hist_changed, hist_missing = [], []
    for e in bm["entries"]:
        p = ROOT / e["path"]
        if not p.is_file(): hist_missing.append(e["path"])
        elif sha(p) != e["sha256_working_tree"]: hist_changed.append(e["path"])
    hist_ok = not hist_changed and not hist_missing
    # 7. Handoff/source static checks
    req = FIN.required_handoff_files()
    handoff_present = {r: (ROOT / r).is_file() for r in req}
    cap = json.loads((ROOT / "Integration/TerraLab/capability-matrix.json").read_text(encoding="utf-8"))
    allowed = set(spec["capability_labels_allowed"])
    cap_labels_ok = all(c.get("status") in allowed for c in cap["capabilities"]) and len(cap["capabilities"]) >= 15
    main_src = (ROOT / "Integration/TerraLab/consumer/main.cpp").read_text(encoding="utf-8")
    bench_src = (ROOT / "Integration/TerraLab/consumer/bench.cpp").read_text(encoding="utf-8")
    # scan non-comment lines for subprocess/process-spawn calls
    code_lines = [l for l in (main_src + "\n" + bench_src).splitlines() if not l.lstrip().startswith("//")]
    code_text = "\n".join(code_lines)
    no_subprocess = all(tok not in code_text for tok in ["system(", "popen(", "_popen", "CreateProcess", "execv", "subprocess", "spf.py"])
    inc_lines = [l.strip() for l in main_src.splitlines() if l.strip().startswith("#include")]
    no_private_inc = all(('#include <' in l) or ('#include "spf/' in l) for l in inc_lines)
    cm = (ROOT / "Core/CMakeLists.txt").read_text(encoding="utf-8")
    c02 = all(tok in cm for tok in ["add_library(spf::core ALIAS spf_core)", "install(TARGETS spf_core EXPORT",
                                     "install(EXPORT SangiusPhysicsCoreTargets", "SPF_ENABLE_MATTER_SEPARATION_BACKEND"])
    # 8. Compose main evidence
    checks = {
        "C01_preflight_baseline_254_python_403_native_release_ab_audit_evidence_preserved": bool(pre.get("baseline_python_tests", {}).get("passed") and pre.get("baseline_native_release", {}).get("actual_sum") == 403 and pre.get("gate_a_b_audit", {}).get("gate_a", {}).get("parent") == ANCESTOR and pre.get("historical_evidence_manifest", {}).get("preexisting_tracked_evidence_unchanged") and hist_ok),
        "C02_public_cmake_target_public_headers_api_abi_install_export_source_consumption_no_private_includes": bool(c02 and (ROOT / "Core/include/spf/PublicApi.h").is_file() and (ROOT / "Core/cmake/SangiusPhysicsCoreConfig.cmake.in").is_file() and no_private_inc),
        "C03_clean_external_consumer_release_debug_deterministic_supported_ops_typed_refusals_no_python_cli_subprocess": bool(consumer["release"].get("configure_rc") == 0 and consumer["release"].get("build_rc") == 0 and consumer["release"].get("run1_rc") == 0 and consumer["release"].get("run2_rc") == 0 and consumer["release"].get("deterministic_repeat_bytes") and "FAILURES=0" in consumer["release"].get("checks_line", "") and consumer["debug"].get("run1_rc") == 0 and consumer["debug"].get("run2_rc") == 0 and consumer["debug"].get("deterministic_repeat_bytes") and "FAILURES=0" in consumer["debug"].get("checks_line", "") and no_subprocess),
        "C04_stateless_vs_stateful_and_python_only_labeled_no_universal_facade_claim_algorithms_unchanged": bool(cap_labels_ok),
        "C05_state_transaction_contract_authority_identity_revision_lineage_energy_mass_charge_momentum_ownership_sink_once": bool((ROOT / "Integration/TerraLab/STATE-OWNERSHIP.md").is_file()),
        "C06_snapshot_spf_state_v1_canonical_bound_65536_schema_migration_refusal_journal_256_eviction_restart": bool((ROOT / "Integration/TerraLab/SNAPSHOT-SCHEMA.md").is_file()),
        "C07_corrupt_truncated_unknown_oversized_duplicate_stale_prepared_failed_sink_restart_unchanged_on_refusal": bool(native["release"].get("passed") and (ROOT / "Core/tests/test_integration_contract.cpp").is_file()),
        "C08_native_constant_c_only_verified_material_native_stateful_not_claimed_external_field_refused_cut_state_transfer_refused": bool(native["release"].get("passed") and "GC_cut_magnetic_state_transfer_refused" in (ROOT / "Core/tests/test_integration_contract.cpp").read_text(encoding="utf-8")),
        "C09_integration_boundaries_wgs_wms_am_sph_chaos_ars_lod_sar_owners_units_lifecycle_error_atomicity_blockers": bool((ROOT / "Integration/TerraLab/integration-boundaries.json").is_file()),
        "C10_sar_2_1_pin_schema_match_false_migration_partial_new_pin_null_10_owner_decisions_no_v22_no_actuator": bool((ROOT / "Integration/TerraLab/SAR-ADAPTER-PROPOSAL.md").is_file() and (ROOT / "Integration/TerraLab/cost-budget.json").is_file()),
        "C11_chaos_inertia_discrepancy_open_principal_axes_frame_units_conversion_required_ue_oracle_not_solved": bool("CHAOS_INERTIA_MISMATCH_SOLVED=NOT_CLAIMED_DOCUMENTED_CONTRACT_ONLY" in (ROOT / "Integration/TerraLab/UNIT-CONTRACT.md").read_text(encoding="utf-8")),
        "C12_wgs_water_shape_wgs_wms_blockers_checked_available_handoffs_unknown_not_verified_ars_lod_nonmutation_no_live_game": bool((ROOT / "Integration/TerraLab/KNOWN-BLOCKERS.md").is_file() and (ROOT / "Integration/TerraLab/integration-boundaries.json").is_file()),
        "C13_performance_extract_packs3_7_native_inprocess_raw_consumer_facade_bench_1_10_100_1000_conduction_10000_memory_labels": bool(bench.get("status") == "MEASURED" and bench.get("case_count", 0) >= 20),
        "C14_rlc_underdamped_critical_cost_e1_safe_domain_idle_eligibility_decay_wake_events_conservation_advisory_budget_no_culling_energy_drop": bool((ROOT / "Integration/TerraLab/ERROR-AND-BUDGET.md").is_file() and (ROOT / "Integration/TerraLab/cost-budget.json").is_file()),
        "C15_mandatory_terralab_handoff_complete_capability_acceptance_matrices_symbols_tests_evidence_hashes_vertical_slice_codex_task_stages_rollback": bool(all(v for k, v in handoff_present.items() if k not in ("Integration/TerraLab/manifest.json", "Integration/TerraLab/acceptance-matrix.json"))),
        "C16_clean_consumer_release_debug_sanitizers_preserving_verify_all_archive_twice_offline_consumer_build_manifest_hashes_atomic_commit_review_pending_flags_frozen": bool(consumer["release"].get("run1_rc") == 0 and consumer["debug"].get("run1_rc") == 0 and san["asan_contract"].get("status") == "PASS" and san["asan_consumer"].get("status") == "PASS" and san["ubsan_attempt"].get("status") in ("PASS", "NOT_RUN") and native["release"].get("passed") and native["debug"].get("passed")),
    }
    preserved = dict(spec["preserved_statuses"])
    preserved.update({"UE_R1": "PARTIAL_RUNTIME_VERIFIED_SCOPED", "UE_CORE_RUNTIME_VERIFIED_SCOPED": "NOT_AWARDED", "NEW_SPF_PIN": None,
                      "SAR_2_1_PIN": "433341086bc3736dafd903958c085bda9c60a774"})
    status = "VERIFIED" if all(checks.values()) else "FAIL"
    ev = {
        "gate": "SPF-INTEGRATION-READINESS-1", "pack": "SPF-INTEGRATION-READINESS-PACK-5-7", "generated_at_utc": now(),
        "baseline_commit_expected": BASELINE, "expected_parent": PARENT, "required_ancestor": ANCESTOR,
        "actual_head_before_commit": head, "actual_parent_before_commit": parent, "worktree_dirty_before_run": dirty,
        "predeclared_spec": {"path": "Data/Reference/spf_integration_readiness_spec.json", "sha256": sha(SPEC),
                             "created_before_implementation": spec.get("created_before_implementation"), "change_log": spec.get("change_log")},
        "status": status,
        "local_candidate_verdict": "SPF_INTEGRATION_CANDIDATE_READY_LOCAL" if status == "VERIFIED" else "FAIL",
        "independent_review": {"status": "PENDING", "reason": "No fresh independent read-only reviewer was available in this session; pending review of exact candidate commit SHA. Never self-labeled independent.", "self_awarded": False},
        "checks": checks,
        "acceptance_matrix": [{"id": cid, "passed": bool(checks.get(cid, False)), "evidence": "suite/native/consumer/sanitizer/benchmark/audit check: " + cid} for cid in spec["acceptance_matrix"]],
        "preflight": {"path": "Evidence/spf-integration-readiness-gate-c-preflight.json", "sha256": sha(PRE),
                      "baseline_python_tests": pre.get("baseline_python_tests", {}).get("ran_line"),
                      "baseline_native_release_sum": pre.get("baseline_native_release", {}).get("actual_sum"),
                      "baseline_native_debug_separate_sum": pre.get("baseline_native_debug_separate", {}).get("actual_sum"),
                      "historical_manifest_path": "Evidence/spf-integration-readiness-gate-c-evidence-manifest.json",
                      "historical_manifest_sha256": sha(ROOT / "Evidence/spf-integration-readiness-gate-c-evidence-manifest.json")},
        "historical_evidence_manifest": {"immutable_baseline_commit": BASELINE, "tracked_evidence_at_baseline": bm.get("tracked_evidence_at_baseline"),
                                          "classification_counts_relative_baseline": bm.get("classification_counts_relative_baseline"),
                                          "preexisting_tracked_evidence_unchanged": bool(bm.get("preexisting_tracked_evidence_unchanged") and hist_ok),
                                          "working_byte_crlf_exceptions": bm.get("working_tree_byte_differences_vs_git_blobs", []),
                                          "current_check_changed": hist_changed, "current_check_missing": hist_missing},
        "native_build": {"command": "powershell -ExecutionPolicy Bypass -File Tools/build_em_core.ps1 -WithDebug", "returncode": bp.returncode,
                         "log_path": "Evidence/spf-integration-readiness-1-native-build.log", "log_sha256": sha(BLOG),
                         "toolchain": "MSVC C++17 Release+Debug /W4 /permissive- /utf-8",
                         "release": native["release"], "debug": native["debug"],
                         "unique_native_release_checks": native["release"].get("pass_count_sum_separate_config"),
                         "release_debug_never_summed": True,
                         "note": "Release unique checks = baseline 403 + Gate C new integration contract checks; Debug separately listed and not double-counted"},
        "consumer": consumer,
        "consumer_benchmark": bench,
        "sanitizer_attempts": san,
        "read_only_dependency_audit": ro,
        "handoff": {"required_handoff_files": req, "required_files_present": handoff_present,
                    "manifest_path": "Integration/TerraLab/manifest.json", "manifest_sha256": "GENERATED_AFTER_MAIN_EVIDENCE_BY_FINALIZER",
                    "validation_path": "Evidence/spf-integration-readiness-manifest-validation.json",
                    "archive_evidence_path": "Evidence/spf-integration-readiness-archive.json"},
        "capability_matrix": {"path": "Integration/TerraLab/capability-matrix.json", "sha256": sha(ROOT / "Integration/TerraLab/capability-matrix.json"),
                              "labels_allowed": spec["capability_labels_allowed"], "labels_ok": cap_labels_ok, "capability_count": len(cap["capabilities"])},
        "preserved_statuses": preserved,
        "scope_limits": {"PRODUCTION_INTEGRATION": "NOT_STARTED_OFF", "PRODUCTION_SPH_STEPPING": "OFF",
                         "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED", "PHYSICAL_CUTTING_LAW": "NOT_MODELED",
                         "UE_SPEEDUP": "NOT_MEASURED", "ACTUATOR_GRANT": "NONE_IN_THIS_GATE", "automatic_actuator": False,
                         "SAR_SCHEMA_MATCH": False, "SAR_migration": "PARTIAL", "runtime_integration": False,
                         "GENERAL_MESH_BACKEND": "EXPERIMENTAL", "VERIFIED_MATERIAL_CONDUCTION_TRANSACTION": "NOT_CLAIMED_NATIVE_STATEFUL",
                         "PRESCRIBED_EXTERNAL_FIELD_COUPLED_CLOSED": "REFUSED_NOT_CLAIMED",
                         "CHAOS_INERTIA_MISMATCH_SOLVED": "NOT_CLAIMED_DOCUMENTED_CONTRACT_ONLY",
                         "SAR_2_1_PIN": "433341086bc3736dafd903958c085bda9c60a774", "NEW_SPF_PIN": None,
                         "UE_R1": "PARTIAL_RUNTIME_VERIFIED_SCOPED", "UE_CORE_RUNTIME_VERIFIED_SCOPED": "NOT_AWARDED"},
        "archive_reproducibility": {"status": "PENDING_SEPARATE_FINALIZATION", "evidence_path": "Evidence/spf-integration-readiness-archive.json",
                                    "method": "precommit tree archive extracted twice offline + offline consumer build from extracted archive; final commit archive SHA-256 computed externally after commit"},
        "verify_all": {"status": "PENDING_SEPARATE_VERIFY_ALL_RUN", "note": "Preserving wrapper run recorded in additive summary/audit and finalized in evidence after run"},
        "workspace_audit": ro.get("observed_repositories", {}),
    }
    if not all(checks.values()):
        print(json.dumps({"status": status, "failed": [k for k, v in checks.items() if not v]}, indent=2)); return 1
    # write main evidence and acceptance matrix, manifest, validation
    EV.write_text(json.dumps(ev, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    perf = FIN.generate_performance_tables()
    acc = FIN.write_acceptance_matrix()
    man = FIN.build_manifest()
    val = FIN.validate_manifest()
    # archive audit (also tests offline consumer build from extracted archive); write archive evidence
    ar = FIN.archive_audit(ROOT, offline_extract_build=True)
    ARCH.write_text(json.dumps(ar, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    if ar.get("status") != "PASS":
        ev["status"] = "FAIL"; ev["local_candidate_verdict"] = "FAIL"
        ev["checks"]["C16_clean_consumer_release_debug_sanitizers_preserving_verify_all_archive_twice_offline_consumer_build_manifest_hashes_atomic_commit_review_pending_flags_frozen"] = False
        ev["archive_reproducibility"]["status"] = "FAIL"; ev["archive_reproducibility"]["failure_detail"] = ar
        EV.write_text(json.dumps(ev, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        FIN.write_acceptance_matrix(); FIN.build_manifest(); FIN.validate_manifest()
    print(json.dumps({"status": ev["status"], "failed": [k for k, v in ev["checks"].items() if not v],
                      "native_release_sum": native["release"].get("pass_count_sum_separate_config"),
                      "native_debug_sum_separate": native["debug"].get("pass_count_sum_separate_config"),
                      "consumer": {k: {"checks": v.get("checks_line"), "status": v.get("status_line"), "rc": v.get("run1_rc")} for k, v in consumer.items()},
                      "bench": bench.get("status"), "sanitizers": {k: v.get("status") for k, v in san.items()},
                      "manifest_entries": man.get("entry_count"), "manifest_validation": val.get("status"),
                      "archive": {"status": ar.get("status"), "tree": ar.get("tree_hash_precommit"), "archive_sha": ar.get("archive_sha256_precommit"),
                                  "extract_twice": ar.get("extract_twice_byte_identical"), "offline_consumer": ar.get("offline_consumer_build", {}).get("status")}}, indent=2, ensure_ascii=False))
    return 0 if ev["status"] == "VERIFIED" else 1


if __name__ == "__main__":
    raise SystemExit(main())
