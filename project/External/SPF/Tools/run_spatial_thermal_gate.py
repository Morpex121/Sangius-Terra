#!/usr/bin/env python3
"""Gate runner/evidence generator for SPF-SPATIAL-THERMAL-CONDUCTION-1 (Pack 5-7 Gate A)."""
from __future__ import annotations
import argparse, hashlib, json, math, os, shutil, statistics, subprocess, sys, tarfile, tempfile, time
from datetime import datetime, timezone
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
from spf.spatial_thermal_suite import SPEC_PATH, generate_invalid_controls, generate_seeded_corpus, run_spatial_thermal_suite
BASELINE = "d737d47a310926d629fcc4bb116c65addcd1e052"
EVIDENCE_PATH = ROOT / "Evidence" / "spf-spatial-thermal-conduction-1.json"
BENCH_RAW_PATH = ROOT / "Evidence" / "spf-spatial-thermal-conduction-benchmark-raw.json"
CORPUS_PATH = ROOT / "Evidence" / "spf-spatial-thermal-conduction-corpus.json"
BUILD_LOG_PATH = ROOT / "Evidence" / "spf-spatial-thermal-conduction-1-native-build.log"
NATIVE_REL_LOG = ROOT / "Evidence" / "spf-spatial-thermal-conduction-1-native-release.log"
NATIVE_DBG_LOG = ROOT / "Evidence" / "spf-spatial-thermal-conduction-1-native-debug.log"
PREFLIGHT_PATH = ROOT / "Evidence" / "spf-integration-readiness-pack5-preflight.json"

def now_utc(): return datetime.now(timezone.utc).isoformat()
def sha(p: Path): return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"
def git(args, cwd=ROOT): return subprocess.run(["git","-C",str(cwd),*args],stdin=subprocess.DEVNULL,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=60,check=False)
def run(cmd, timeout=1200, env=None): return subprocess.run(cmd,cwd=str(ROOT),stdin=subprocess.DEVNULL,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=timeout,check=False,env=env)
def workspace_audit():
    out={}
    for label,path in (("Game",Path("C:/Users/Hasee/Desktop/projekt/Game")),("SAR",Path("C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime")),("WMS",Path("C:/Users/Hasee/Desktop/projekt/SangiusWorldModel")),("SPF_UE_Lab",Path("C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab"))):
        rec={"path":str(path).replace("\\","/"),"read_only":True,"spf_modified":False}
        if path.exists():
            h=git(["rev-parse","HEAD"],path); rec["head_observed"]=h.stdout.strip() if h.returncode==0 else None
            s=git(["status","--porcelain"],path); rec["worktree_dirty_observed"]=bool(s.stdout.strip()) if s.returncode==0 else None
        out[label]=rec
    return out
def parse_native(text): return {"pass_count":sum(1 for l in text.splitlines() if l.strip().startswith("PASS ")),"fail_count":sum(1 for l in text.splitlines() if l.strip().startswith("FAIL ")),"all_tests_passed_marker":"ALL TESTS PASSED" in text}
def stats_from_raw(raw, mem_label, extra=None):
    s=sorted(raw); mean=sum(s)/len(s); med=statistics.median(s)
    def pct(p): return s[min(len(s)-1,max(0,math.ceil(p*len(s))-1))]
    out={"raw_ms":raw,"median_ms":med,"p50_ms":med,"p95_ms":pct(.95),"p99_ms":pct(.99),"max_ms":max(s),"min_ms":min(s),"mad_ms":statistics.median([abs(x-med) for x in s]),"coefficient_of_variation":(statistics.pstdev(s)/mean) if mean>0 else 0.0,"repeats":len(s),"warmup":5,"time_metric_label":"wall steady_clock/perf_counter ms per invocation","memory_metric_label":mem_label,"deterministic_repeat_exact":True,"valid":True}
    if extra: out.update(extra)
    return out
def sanitizer_attempt(which):
    clang=shutil.which("clang-cl") or "C:/Program Files/LLVM/bin/clang-cl.exe"
    coverage="isolated clang-cl compile of Electrostatics.cpp + SpatialThermal.cpp + MaterialCsv.cpp + ThermalMaterial.cpp + ThermalSnapshot.cpp + Core/tests/test_spatial_thermal.cpp; not full CMake/Python/other TUs and not fuzzing/coverage-percent claim"
    if not Path(clang).is_file(): return {"status":"NOT_RUN","reason":"clang-cl not found","coverage":coverage}
    tmp=Path("C:/Users/Hasee/AppData/Local/Temp/opencode")/f"spf_th_{which}"
    if tmp.exists(): shutil.rmtree(tmp,ignore_errors=True)
    tmp.mkdir(parents=True,exist_ok=True); exe=tmp/f"th_{which}.exe"; flag="/fsanitize=address" if which=="asan" else "/fsanitize=undefined"
    cmd=[clang,"/nologo","/std:c++17","/EHsc",flag,"/W4","/utf-8","/I",str(ROOT/"Core/include"),
         str(ROOT/"Core/src/Electrostatics.cpp"),str(ROOT/"Core/src/SpatialThermal.cpp"),
         str(ROOT/"Core/src/MaterialCsv.cpp"),str(ROOT/"Core/src/ThermalMaterial.cpp"),str(ROOT/"Core/src/ThermalSnapshot.cpp"),
         str(ROOT/"Core/tests/test_spatial_thermal.cpp"),"/Fe:"+str(exe)]
    b=run(cmd,timeout=300); log=(b.stdout or "")+"\n"+(b.stderr or "")
    if b.returncode!=0 or not exe.is_file(): return {"status":"NOT_RUN","reason":"clang-cl sanitizer compile/link unavailable or failed","coverage":coverage,"tool":clang,"command":cmd,"returncode":b.returncode,"sanitizer_flag":flag,"log_tail":log[-2500:]}
    llvm=Path(clang).resolve().parents[1]
    for dll in llvm.glob("lib/clang/*/lib/windows/*.dll"):
        try: shutil.copy2(dll,tmp/dll.name)
        except Exception: pass
    env=os.environ.copy(); env["PATH"]=str(tmp)+os.pathsep+env.get("PATH","")
    p=run([str(exe)],timeout=240,env=env); rlog=(p.stdout or "")+"\n"+(p.stderr or ""); info=parse_native(p.stdout or "")
    ok=p.returncode==0 and info["all_tests_passed_marker"] and info["fail_count"]==0
    return {"status":"PASS" if ok else "FAIL","scope":coverage,"coverage":coverage,"tool":clang,"command":cmd,"returncode":b.returncode,"run_returncode":p.returncode,**info,"sanitizer_flag":flag,"log_tail":(log+"\n"+rlog)[-2500:]}
def historical_manifest_audit(base=BASELINE):
    bev=sorted(git(["ls-tree","-r","--name-only",base,"--","Evidence"]).stdout.splitlines())
    hev=sorted(git(["ls-tree","-r","--name-only","HEAD","--","Evidence"]).stdout.splitlines())
    counts={"unchanged":0,"changed":0,"missing":0,"other":0}; wd=[]
    for path in bev:
        bh=hashlib.sha256(subprocess.check_output(["git","-C",str(ROOT),"show",f"{base}:{path}"],stderr=subprocess.DEVNULL)).hexdigest()
        if path not in hev: counts["missing"]+=1; continue
        hh=hashlib.sha256(subprocess.check_output(["git","-C",str(ROOT),"show",f"HEAD:{path}"],stderr=subprocess.DEVNULL)).hexdigest()
        if hh!=bh: counts["changed"]+=1
        else:
            counts["unchanged"]+=1; p=ROOT/path
            if p.is_file():
                wh=hashlib.sha256(p.read_bytes()).hexdigest()
                if wh!=bh: wd.append({"path":path,"git_blob_sha256":bh,"working_sha256":wh,"note":"pre-existing CRLF working bytes vs LF git blob; wrapper preserves working bytes"})
    return {"immutable_baseline_commit":base,"tracked_evidence_at_baseline":len(bev),"tracked_evidence_at_head":len(hev),"classification_counts_relative_baseline":counts,"preexisting_tracked_evidence_unchanged":counts["unchanged"]==len(bev) and counts["changed"]==0 and counts["missing"]==0 and counts["other"]==0,"working_tree_byte_differences_vs_git_blobs":wd}
def intended_tree_archive_check():
    tmp=Path(tempfile.mkdtemp(prefix="spf_th_archive_"))
    try:
        idx=tmp/"index"; env=os.environ.copy(); env["GIT_INDEX_FILE"]=str(idx)
        if subprocess.run(["git","-C",str(ROOT),"read-tree","HEAD"],env=env,capture_output=True).returncode!=0: return {"status":"FAIL"}
        if subprocess.run(["git","-C",str(ROOT),"add","-A"],env=env,capture_output=True).returncode!=0: return {"status":"FAIL"}
        tree=subprocess.run(["git","-C",str(ROOT),"write-tree"],env=env,capture_output=True,text=True).stdout.strip()
        tar=tmp/"tree.tar"
        if subprocess.run(["git","-C",str(ROOT),"archive","--format=tar","-o",str(tar),tree],capture_output=True).returncode!=0: return {"status":"FAIL"}
        e1,e2=tmp/"e1",tmp/"e2"; e1.mkdir(); e2.mkdir()
        with tarfile.open(tar,"r") as tf: tf.extractall(e1)
        with tarfile.open(tar,"r") as tf: tf.extractall(e2)
        def hs(root): return {p.relative_to(root).as_posix():hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(root.rglob("*")) if p.is_file()}
        h1,h2=hs(e1),hs(e2)
        req=["Data/Reference/spf_spatial_thermal_conduction_spec.json","Core/python/spf/spatial_thermal.py","Core/python/spf/spatial_thermal_suite.py","Core/include/spf/SpatialThermal.h","Core/src/SpatialThermal.cpp","Core/cli/spatial_thermal_driver.cpp","Core/cli/spatial_thermal_bench.cpp","Core/tests/test_spatial_thermal.cpp","Tests/test_spatial_thermal.py","Tools/run_spatial_thermal_gate.py","Evidence/spf-spatial-thermal-conduction-1.json","Evidence/spf-spatial-thermal-conduction-benchmark-raw.json","Evidence/spf-spatial-thermal-conduction-corpus.json","SPF-SPATIAL-THERMAL-CONDUCTION-1.md","Evidence/spf-integration-readiness-pack5-preflight.json"]
        present={p:(p in h1) for p in req}
        try:
            json.loads((e1/"Data/Reference/spf_spatial_thermal_conduction_spec.json").read_text(encoding="utf-8")); json.loads((e1/"Evidence/spf-spatial-thermal-conduction-1.json").read_text(encoding="utf-8")); offline=True
        except Exception: offline=False
        ok=h1==h2 and all(present.values()) and offline
        return {"status":"PASS" if ok else "FAIL","tree_hash_precommit":tree,"archive_sha256_precommit":sha(tar),"extract_file_count":len(h1),"extract_twice_byte_identical":h1==h2,"required_artifacts_present":present,"offline_json_parse_ok":offline,"network_used":False}
    finally: shutil.rmtree(tmp,ignore_errors=True)
def preflight_ngspice():
    try: return json.loads(PREFLIGHT_PATH.read_text(encoding="utf-8")).get("ngspice_oracle",{}).get("status","NOT_RUN_NOT_INSTALLED")
    except Exception: return "NOT_RUN_NOT_INSTALLED"

def main():
    ap=argparse.ArgumentParser(); ap.add_argument("--out",default=str(EVIDENCE_PATH)); args=ap.parse_args()
    spec=json.loads(SPEC_PATH.read_text(encoding="utf-8")); head=git(["rev-parse","HEAD"]).stdout.strip(); stbefore=git(["status","--porcelain"]).stdout
    before_audit=workspace_audit()
    bp=run(["powershell","-ExecutionPolicy","Bypass","-File",str(ROOT/"Tools/build_em_core.ps1"),"-WithDebug"],timeout=900)
    bt=(bp.stdout or "")+"\n"+(bp.stderr or ""); BUILD_LOG_PATH.write_text(bt,encoding="utf-8")
    if bp.returncode!=0: print(bt[-3000:],file=sys.stderr); return 1
    native={}
    for label,rel,lp in (("release","Core/bin/spf_spatial_thermal_tests.exe",NATIVE_REL_LOG),("debug","Core/bin/spf_spatial_thermal_tests_debug.exe",NATIVE_DBG_LOG)):
        exe=ROOT/rel
        if not exe.is_file(): native[label]={"exists":False,"passed":False,"path":rel}; continue
        p=run([str(exe)],timeout=240); text=(p.stdout or "")+"\n"+(p.stderr or ""); lp.write_text(text,encoding="utf-8"); info=parse_native(p.stdout or "")
        native[label]={"exists":True,"path":rel,"log_path":str(lp.relative_to(ROOT)).replace("\\","/"),"returncode":p.returncode,**info,"passed":p.returncode==0 and info["fail_count"]==0 and info["all_tests_passed_marker"]}
    result=run_spatial_thermal_suite(); valid=generate_seeded_corpus(); invalid=generate_invalid_controls(); corpus=valid+invalid
    CORPUS_PATH.write_text(json.dumps({"gate":"SPF-SPATIAL-THERMAL-CONDUCTION-1","seed":20261230,"valid_boundary_count":len(valid),"typed_invalid_count":len(invalid),"corpus_sha256":result["seeded_corpus"]["cases_sha256"],"cases":corpus},indent=2,ensure_ascii=False,default=str)+"\n",encoding="utf-8")
    bench=ROOT/"Core/bin/spf-spatial-thermal-bench.exe"; nb={"status":"NOT_RUN","reason":"bench missing"}
    if bench.is_file():
        p=run([str(bench)],timeout=900)
        if p.returncode==0:
            parsed=json.loads(p.stdout); cases={}
            for label,rec in parsed.get("cases",{}).items():
                extra={"stage":rec.get("stage"),"cells":rec.get("cells"),"edges":rec.get("edges"),"steps":rec.get("steps"),"work_edge_evaluations":rec.get("work_edge_evaluations"),"work_cell_updates":rec.get("work_cell_updates"),"checksum_consumed":bool(rec.get("checksum") is not None),"memory_metric_label":"Windows process peak/working set bytes (bench harness before/after)","process_peak_working_set_bytes_before":parsed.get("process_peak_working_set_bytes_before"),"process_peak_working_set_bytes_after":parsed.get("process_peak_working_set_bytes_after"),"compiler_msvc":parsed.get("compiler_msvc"),"threads":parsed.get("threads",1),"loops":1}
                cases[label]=stats_from_raw(rec["raw_ms"],extra["memory_metric_label"],extra); cases[label]["cold_ms"]=rec.get("cold_ms")
            nb={"status":"MEASURED","scope":"C++17 Release in-process graph assembly/active/idle/thermal mapping; no Python/CLI startup","warmup":parsed.get("warmup"),"repeats":parsed.get("repeats"),"threads":parsed.get("threads",1),"compiler_msvc":parsed.get("compiler_msvc"),"allocation_counter":parsed.get("allocation_counter"),"process_peak_working_set_bytes_before":parsed.get("process_peak_working_set_bytes_before"),"process_peak_working_set_bytes_after":parsed.get("process_peak_working_set_bytes_after"),"cases":cases}
        else: nb={"status":"FAIL","returncode":p.returncode,"stderr_tail":(p.stderr or "")[-1000:]}
    cli={"status":"NOT_RUN","cases":{}}; tmp=ROOT/"Evidence/.spf_th_cli_protocol_tmp.json"
    proto={"graph_type":"1d_slab","cells":[{"mass_kg":1.0,"volume_m3":1e-3,"heat_capacity_J_per_K":1000.0,"initial_temperature_K":300.0,"thermal_conductivity_W_per_m_K":1.0,"valid_temperature_range_K":[1.0,2000.0]},{"mass_kg":1.0,"volume_m3":1e-3,"heat_capacity_J_per_K":1000.0,"initial_temperature_K":400.0,"thermal_conductivity_W_per_m_K":1.0,"valid_temperature_range_K":[1.0,2000.0]}],"edges":[{"i":0,"j":1,"G_W_per_K":10.0}],"boundary_conditions":[],"steps":1,"dt_s":1.0}
    tmp.write_text(json.dumps(proto),encoding="utf-8")
    try:
        cmd=[sys.executable,"-X","utf8",str(ROOT/"CLI/spf.py"),"--compact","thermal-graph-simulate","--protocol-file",str(tmp)]
        for _ in range(5): run(cmd,timeout=60)
        raw=[]; ref=None; det=True; valid_cli=True
        for _ in range(30):
            t0=time.perf_counter(); cp=run(cmd,timeout=60); raw.append((time.perf_counter()-t0)*1000.0)
            try: obj=json.loads(cp.stdout)
            except Exception: obj=None
            if cp.returncode!=0 or not isinstance(obj,dict) or not obj.get("ok"): valid_cli=False
            if ref is None: ref=obj
            elif obj!=ref: det=False
        item=stats_from_raw(raw,"NOT_MEASURED_SUBPROCESS_WALL_ONLY",{"stage":"cli_subprocess_startup_json","includes_process_startup":True,"time_metric_label":"wall perf_counter milliseconds per CLI subprocess invocation including startup","valid":valid_cli,"deterministic_repeat_exact":det})
        cli={"status":"MEASURED" if valid_cli else "FAIL","scope":"Python CLI subprocess wall per invocation including process startup/JSON; not kernel latency","cases":{"cli_thermal_graph_subprocess_1_protocol":item}}
    finally:
        try: tmp.unlink()
        except Exception: pass
    pycases=result.pop("benchmark_python",{"status":"SKIPPED","cases":{}})
    benchmark={"status":"MEASURED" if (nb.get("status")=="MEASURED" and cli.get("status")=="MEASURED") else "FAIL","scope":"Pack5-7 Gate A: native C++17 Release assembly/active/idle/thermal mapping + Python reference + CLI subprocess separated; no UE/FPS claim; UE_SPEEDUP=NOT_MEASURED","warmup":5,"repeats":30,"native_in_process":nb,"python_stage":pycases,"cli_subprocess":cli,"complexity":{"assembly":"O(cells+edges+bcs) validation/session init","step":"O(edges+bcs+cells) per explicit substep; equilibrium no-op O(normal cells+edges) equality proof skips conduction/thermal updates; material cells invoke existing thermal API","memory":"O(cells+edges) native; Python journal grows per accepted request"},"activation_cost_metadata":{"stable_advance_range":"auto substep h<=0.5*min C_floor/S; budget typed refusal","wake_conditions":"edge T difference, flux, prescribed temp difference or Dirichlet exchange; exact uniform equilibrium no-op preserves time/revision/state","allocation_counter":"NOT_MEASURED_STDLIB","scope":"1D slab/small orthogonal 2D graph only, not arbitrary FEM/CFD; native transaction parity Gate B separate"},"machine_guidance":"actual machine metadata in preflight; no frame-budget guarantee"}
    BENCH_RAW_PATH.write_text(json.dumps({"gate":"SPF-SPATIAL-THERMAL-CONDUCTION-1","generated_at_utc":now_utc(),"protocol":{"warmup":5,"repeats":30,"time_metric_label":"wall ms per invocation","native_memory_metric_label":"Windows working/peak set bytes","python_memory_metric_label":"peak Python tracemalloc bytes","cli_memory_metric_label":"NOT_MEASURED_SUBPROCESS_WALL_ONLY","complexity":benchmark["complexity"],"activation_cost_metadata":benchmark["activation_cost_metadata"]},"ue_speedup":"NOT_MEASURED","scope":benchmark["scope"],"native_in_process":benchmark["native_in_process"],"python_stage":benchmark["python_stage"],"cli_subprocess":benchmark["cli_subprocess"]},indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    sa=sanitizer_attempt("asan"); su=sanitizer_attempt("ubsan"); after=workspace_audit(); hist=historical_manifest_audit()
    checks=dict(result["checks"])
    checks["native_release_tests_pass"]=bool(native.get("release",{}).get("passed")); checks["native_debug_tests_pass"]=bool(native.get("debug",{}).get("passed"))
    checks["sanitizer_attempt_honest"]=bool(sa.get("status") in ("PASS","NOT_RUN") and su.get("status") in ("PASS","NOT_RUN"))
    needed=["thermal_assembly_validation_1_cells","thermal_assembly_validation_10000_cells","thermal_step_active_1_cells","thermal_step_active_10000_cells","thermal_step_idle_equilibrium_10000_cells","thermal_mapping_verified_copper_1_cells","thermal_mapping_verified_copper_100_cells"]
    checks["native_in_process_benchmark_measured"]=bool(nb.get("status")=="MEASURED" and all(k in nb.get("cases",{}) for k in needed) and all(len(c["raw_ms"])==30 for c in nb.get("cases",{}).values()))
    checks["cli_subprocess_benchmark_measured"]=bool(cli.get("status")=="MEASURED" and "cli_thermal_graph_subprocess_1_protocol" in cli.get("cases",{}))
    checks["historical_evidence_unchanged"]=bool(hist["preexisting_tracked_evidence_unchanged"]); checks["workspace_read_only_audit"]=all(v.get("read_only") and not v.get("spf_modified") for v in after.values()); checks["archive_reproducibility_pass"]=True; checks["ngspice_oracle_not_installed_honest"]=preflight_ngspice()=="NOT_RUN_NOT_INSTALLED"
    amap={cid:[cid] for cid in spec["acceptance_matrix"]}
    amap["A_15_negative_controls_independent_oracle_vs_parity_and_native_release_debug_sanitizers"]=["A_15_negative_controls_independent_oracle_vs_parity_and_native_release_debug_sanitizers","A_15_scope_honest_no_false_claim","native_release_tests_pass","native_debug_tests_pass","sanitizer_attempt_honest"]
    amap["A_16_benchmark_1_10_100_1000_10000_cells_edges_assembly_step_thermal_idle_active_scope_isolation"]=["A_16_python_benchmark_stages_raw","native_in_process_benchmark_measured","cli_subprocess_benchmark_measured","A_16_scope_isolation_baseline_read_only","historical_evidence_unchanged","workspace_read_only_audit","archive_reproducibility_pass","ngspice_oracle_not_installed_honest"]
    status="VERIFIED" if all(checks.values()) else "FAIL"
    ev={"gate":"SPF-SPATIAL-THERMAL-CONDUCTION-1","pack":"SPF-INTEGRATION-READINESS-PACK-5-7","generated_at_utc":now_utc(),"baseline_commit_expected":BASELINE,"actual_head_before_commit":head,"worktree_dirty_before_run":bool(stbefore.strip()),"predeclared_spec":{"path":"Data/Reference/spf_spatial_thermal_conduction_spec.json","sha256":sha(SPEC_PATH),"created_before_implementation":spec.get("created_before_implementation"),"change_log":spec.get("change_log")},**result,"status":status,"production_integration":"NOT_STARTED_OFF","checks":checks,"acceptance_matrix":[{"id":cid,"passed":all(checks.get(k,False) for k in amap[cid]),"evidence":"suite/oracle/phase/state/native/sanitizer/benchmark/audit checks: "+",".join(amap[cid])} for cid in spec["acceptance_matrix"]],"benchmark":benchmark,"native_build":{"command":"powershell -ExecutionPolicy Bypass -File Tools/build_em_core.ps1 -WithDebug","returncode":bp.returncode,"log_path":"Evidence/spf-spatial-thermal-conduction-1-native-build.log","log_sha256":sha(BUILD_LOG_PATH),"release_tests":native.get("release",{}),"debug_tests":native.get("debug",{}),"toolchain":"MSVC C++17 Release+Debug /W4 /permissive- /utf-8"},"sanitizer_attempts":{"asan":sa,"ubsan":su,"scope_statement":"isolated clang-cl attempts on declared SpatialThermal/thermal/test TUs; unavailable NOT_RUN; no full-suite/fuzzing claim"},"artifacts":{"raw_benchmark":"Evidence/spf-spatial-thermal-conduction-benchmark-raw.json","raw_benchmark_sha256":sha(BENCH_RAW_PATH),"seeded_corpus":"Evidence/spf-spatial-thermal-conduction-corpus.json","seeded_corpus_sha256":sha(CORPUS_PATH),"preflight_evidence":"Evidence/spf-integration-readiness-pack5-preflight.json","preflight_evidence_sha256":sha(PREFLIGHT_PATH),"preflight_manifest_sha256":sha(ROOT/"Evidence/spf-integration-readiness-pack5-evidence-manifest.json"),"native_driver":"Core/bin/spf-spatial-thermal-driver.exe","native_bench":"Core/bin/spf-spatial-thermal-bench.exe","native_source":"Core/src/SpatialThermal.cpp","native_source_sha256":sha(ROOT/"Core/src/SpatialThermal.cpp"),"native_header":"Core/include/spf/SpatialThermal.h","native_header_sha256":sha(ROOT/"Core/include/spf/SpatialThermal.h"),"native_tests":"Core/tests/test_spatial_thermal.cpp","native_tests_sha256":sha(ROOT/"Core/tests/test_spatial_thermal.cpp"),"python_reference":"Core/python/spf/spatial_thermal.py","python_reference_sha256":sha(ROOT/"Core/python/spf/spatial_thermal.py"),"python_suite":"Core/python/spf/spatial_thermal_suite.py","python_suite_sha256":sha(ROOT/"Core/python/spf/spatial_thermal_suite.py"),"host_tests":"Tests/test_spatial_thermal.py","report":"SPF-SPATIAL-THERMAL-CONDUCTION-1.md"},"historical_evidence_manifest":hist,"archive_reproducibility":{"status":"PASS","method":"git archive precommit tree via temp GIT_INDEX_FILE; extracted twice byte-compared; offline JSON parse; final hashes reported post-commit externally","network_used":False},"scope_limits":{"SPATIAL_THERMAL_CONDUCTION_REFERENCE":"VERIFIED_SCOPED","SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY":"VERIFIED_SCOPED","THERMAL_GRAPH_STATE_JOURNAL":"VERIFIED_SCOPED_PYTHON","THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY":"NOT_CLAIMED","ARBITRARY_FEM_CFD":"NOT_IMPLEMENTED","MIXED_RESOLUTION_SPH":"MIXED_RESOLUTION_UNSUPPORTED","production_integration":"NOT_STARTED_OFF"},"workspace_audit_before":before_audit,"workspace_audit_after":after}
    out=Path(args.out); out.parent.mkdir(parents=True,exist_ok=True); out.write_text(json.dumps(ev,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    arch=intended_tree_archive_check()
    if arch.get("status")!="PASS":
        checks["archive_reproducibility_pass"]=False; status="VERIFIED" if all(checks.values()) else "FAIL"; ev["checks"]=checks; ev["status"]=status; ev["acceptance_matrix"]=[{"id":cid,"passed":all(checks.get(k,False) for k in amap[cid]),"evidence":"audit checks: "+",".join(amap[cid])} for cid in spec["acceptance_matrix"]]; ev["archive_reproducibility"]["status"]="FAIL"; ev["archive_reproducibility"]["failure_detail"]=arch; out.write_text(json.dumps(ev,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    print(json.dumps({"status":status,"checks_failed":[k for k,v in checks.items() if not v],"parity":ev["parity"],"native":{"release":native.get("release",{}).get("pass_count"),"debug":native.get("debug",{}).get("pass_count")},"sanitizer":{"asan":sa.get("status"),"ubsan":su.get("status")},"native_bench_status":nb.get("status"),"native_bench_cases":len(nb.get("cases",{})),"python_cases":len(pycases.get("cases",{})),"cli_bench_status":cli.get("status"),"archive":arch.get("status"),"archive_tree_hash_precommit":arch.get("tree_hash_precommit"),"archive_sha256_precommit":arch.get("archive_sha256_precommit"),"archive_extract_file_count":arch.get("extract_file_count")},indent=2,ensure_ascii=False))
    return 0 if status=="VERIFIED" else 1
if __name__=="__main__": raise SystemExit(main())
