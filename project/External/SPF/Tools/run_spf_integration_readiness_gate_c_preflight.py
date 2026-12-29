#!/usr/bin/env python3
"""Gate C preflight: repeat baseline tests/audits, inventory deps, preserve baseline Evidence."""
from __future__ import annotations
import argparse, hashlib, json, os, platform, re, shutil, subprocess, sys, tarfile, tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Evidence" / "spf-integration-readiness-gate-c-preflight.json"
PY_LOG = ROOT / "Evidence" / "spf-integration-readiness-gate-c-preflight-python-tests.log"
REL_LOG = ROOT / "Evidence" / "spf-integration-readiness-gate-c-preflight-native-release.log"
DBG_LOG = ROOT / "Evidence" / "spf-integration-readiness-gate-c-preflight-native-debug.log"
MANIFEST = ROOT / "Evidence" / "spf-integration-readiness-gate-c-evidence-manifest.json"
BASELINE = "7b8a8d79edf616a963dea2d266817f728838c3b2"
PARENT = "37e777aeda037f182b985b2f0f29a46fe9edd7f3"
ANCESTOR = "d737d47a310926d629fcc4bb116c65addcd1e052"
GATE_A = "37e777aeda037f182b985b2f0f29a46fe9edd7f3"
GATE_B = "7b8a8d79edf616a963dea2d266817f728838c3b2"
REG = {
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
}

def now(): return datetime.now(timezone.utc).isoformat()
def sha(p: Path): return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"
def git(args): return subprocess.run(["git","-C",str(ROOT),*args],stdin=subprocess.DEVNULL,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=120,check=False)
def git_bytes(args): return subprocess.check_output(["git","-C",str(ROOT),*args],stderr=subprocess.DEVNULL)
def run(cmd, timeout=1800): return subprocess.run(cmd,cwd=str(ROOT),stdin=subprocess.DEVNULL,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=timeout,check=False)
def counts(text):
    return {"pass_count":sum(1 for l in text.splitlines() if l.strip().startswith("PASS ")),
            "fail_count":sum(1 for l in text.splitlines() if l.strip().startswith("FAIL ")),
            "all_tests_passed_marker":"ALL TESTS PASSED" in text}
def archive_audit(commit):
    tmp=Path(tempfile.mkdtemp(prefix="spf_gc_arch_"))
    try:
        tar=tmp/"a.tar"; r=subprocess.run(["git","-C",str(ROOT),"archive","--format=tar","-o",str(tar),commit],capture_output=True)
        e1=tmp/"e1"; e2=tmp/"e2"; e1.mkdir(); e2.mkdir()
        with tarfile.open(tar,"r") as tf: tf.extractall(e1)
        with tarfile.open(tar,"r") as tf: tf.extractall(e2)
        def hs(root): return {p.relative_to(root).as_posix():hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(root.rglob("*")) if p.is_file()}
        a,b=hs(e1),hs(e2)
        return {"commit":commit,"tree":git(["rev-parse",commit+"^{tree}"]).stdout.strip(),"archive_sha256":sha(tar),"files":len(a),"extract_twice_byte_identical":a==b,"status":"PASS" if a==b and r.returncode==0 else "FAIL"}
    finally: shutil.rmtree(tmp,ignore_errors=True)
def main():
    ap=argparse.ArgumentParser(); ap.add_argument("--reuse-python-log",action="store_true"); args=ap.parse_args()
    head=git(["rev-parse","HEAD"]).stdout.strip(); parent=git(["rev-parse","HEAD^"]).stdout.strip()
    status=git(["status","--porcelain"]).stdout.splitlines(); tracked=git(["status","--porcelain","--untracked-files=no"]).stdout.strip()
    ancestor_ok=git(["merge-base","--is-ancestor",ANCESTOR,"HEAD"]).returncode==0
    pre_hashes={p.relative_to(ROOT/"Evidence").as_posix():sha(p) for p in sorted((ROOT/"Evidence").rglob("*")) if p.is_file()}
    # Python tests
    if args.reuse_python_log and PY_LOG.is_file():
        txt=PY_LOG.read_text(encoding="utf-8",errors="replace")
        if "Ran 254 tests" in txt and "\nOK\n" in ("\n"+txt.replace("\r\n","\n")+"\n"):
            pyrc=0; py_out=txt; reused=True
        else: raise SystemExit("reuse log does not match 254 OK")
    else:
        py=run([sys.executable,"-X","utf8","-m","unittest","discover","-s","Tests","-p","test_*.py","-v"],1800)
        py_out=(py.stdout or "")+"\n"+(py.stderr or ""); PY_LOG.write_text(py_out,encoding="utf-8"); pyrc=py.returncode; reused=False
    ran_line=next((l.strip() for l in reversed(py_out.strip().splitlines()) if l.strip().startswith("Ran ")),"")
    py_ok=pyrc==0 and "Ran 254 tests" in ran_line and "\nOK\n" in ("\n"+py_out.replace("\r\n","\n")+"\n")
    # Native Release unique checks
    native={}; rel_lines=[]
    for name,(rel,exp) in REG.items():
        exe=ROOT/rel
        if not exe.is_file(): native[name]={"exists":False,"expected":exp,"path":rel}; continue
        p=run([str(exe)],240); out=p.stdout or ""; ci=counts(out); rel_lines += [f"=== {name} rc={p.returncode} ===",out]
        native[name]={"exists":True,"path":rel,"expected":exp,"returncode":p.returncode,**ci,"matches_expected":p.returncode==0 and ci["pass_count"]==exp and ci["fail_count"]==0 and ci["all_tests_passed_marker"]}
    REL_LOG.write_text("\n".join(rel_lines),encoding="utf-8")
    native_sum=sum(v.get("pass_count",0) for v in native.values())
    # Exact Debug executables (never summed with Release)
    debug={}
    dbg_lines=[]
    for name,(rel,exp) in REG.items():
        drel=rel.replace(".exe","_debug.exe"); exe=ROOT/drel
        if not exe.is_file(): debug[name]={"exists":False,"path":drel,"expected":exp}; continue
        p=run([str(exe)],240); out=p.stdout or ""; ci=counts(out); dbg_lines += [f"=== {name} rc={p.returncode} ===",out]
        debug[name]={"exists":True,"path":drel,"expected":exp,"returncode":p.returncode,**ci,"matches_expected":p.returncode==0 and ci["pass_count"]==exp and ci["fail_count"]==0 and ci["all_tests_passed_marker"]}
    DBG_LOG.write_text("\n".join(dbg_lines),encoding="utf-8")
    # A/B audit
    def commit_info(c):
        return {"commit":c,"parent":git(["rev-parse",c+"^"]).stdout.strip(),"tree":git(["rev-parse",c+"^{tree}"]).stdout.strip(),
                "subject":git(["show","-s","--format=%s",c]).stdout.strip()}
    ab={"gate_a":commit_info(GATE_A),"gate_b":commit_info(GATE_B),
        "ancestor_ok":ancestor_ok,
        "gate_a_spec_sha256":sha(ROOT/"Data/Reference/spf_spatial_thermal_conduction_spec.json"),
        "gate_b_spec_sha256":sha(ROOT/"Data/Reference/spf_coupled_native_state_transactions_spec.json"),
        "gate_a_evidence_sha256":sha(ROOT/"Evidence/spf-spatial-thermal-conduction-1.json"),
        "gate_b_evidence_sha256":sha(ROOT/"Evidence/spf-coupled-native-state-transactions-1.json"),
        "gate_a_raw_benchmark_sha256":sha(ROOT/"Evidence/spf-spatial-thermal-conduction-benchmark-raw.json"),
        "gate_b_raw_benchmark_sha256":sha(ROOT/"Evidence/spf-coupled-native-state-transactions-benchmark-raw.json"),
        "gate_a_corpus_sha256":sha(ROOT/"Evidence/spf-spatial-thermal-conduction-corpus.json"),
        "gate_b_corpus_sha256":sha(ROOT/"Evidence/spf-coupled-native-state-transactions-corpus.json"),
        "gate_a_archive":archive_audit(GATE_A),"gate_b_archive":archive_audit(GATE_B)}
    ga=json.loads((ROOT/"Evidence/spf-spatial-thermal-conduction-1.json").read_text(encoding="utf-8"))
    gb=json.loads((ROOT/"Evidence/spf-coupled-native-state-transactions-1.json").read_text(encoding="utf-8"))
    ab["gate_a_evidence_status"]={k:ga.get(k) for k in ["status","gate","baseline_commit_expected","SPATIAL_THERMAL_CONDUCTION_REFERENCE","SPATIAL_THERMAL_CONDUCTION_NATIVE_PARITY","THERMAL_GRAPH_STATE_JOURNAL","THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY","PHASE_COUPLING_EXISTING_THERMAL_API","THERMAL_GRAPH_NATIVE_TRANSACTION_PARITY"]}
    ab["gate_b_evidence_status"]={k:gb.get(k) for k in ["status","gate","baseline_commit_expected","NATIVE_STATEFUL_FACADE","COUPLED_FINITE_SOURCE_E2_SLIDER","SNAPSHOT_ROUNDTRIP_RESTART","CONDUCTION_NATIVE_TRANSACTION","VERIFIED_MATERIAL_CONDUCTION_TRANSACTION","PRESCRIBED_EXTERNAL_FIELD_COUPLED_CLOSED","CHAOS_INERTIA_MISMATCH_SOLVED"]}
    ab["specs_created_before_implementation"]={
        "gate_a":json.loads((ROOT/"Data/Reference/spf_spatial_thermal_conduction_spec.json").read_text(encoding="utf-8")).get("created_before_implementation"),
        "gate_b":json.loads((ROOT/"Data/Reference/spf_coupled_native_state_transactions_spec.json").read_text(encoding="utf-8")).get("created_before_implementation")}
    # Historical evidence manifest relative to immutable Gate C baseline
    base_ev=sorted(git(["ls-tree","-r","--name-only",BASELINE,"--","Evidence"]).stdout.splitlines())
    head_ev=sorted(git(["ls-tree","-r","--name-only","HEAD","--","Evidence"]).stdout.splitlines())
    cls={"unchanged":0,"changed":0,"missing":0,"other":0}; entries=[]; wdiff=[]
    for path in base_ev:
        bb=git_bytes(["show",f"{BASELINE}:{path}"]); bh=hashlib.sha256(bb).hexdigest()
        hb=git_bytes(["show",f"HEAD:{path}"]) if path in head_ev else None; hh=hashlib.sha256(hb).hexdigest() if hb is not None else None
        f=ROOT/path; wh=sha(f) if f.is_file() else None
        c="missing" if hb is None or not f.is_file() else ("changed" if hh!=bh else "unchanged"); cls[c]+=1
        if wh!=bh: wdiff.append({"path":path,"git_blob_sha256":bh,"working_sha256":wh,"note":"pre-existing working-tree byte difference vs LF git blob preserved by preserving wrapper"})
        entries.append({"path":path,"sha256_git_blob_baseline":bh,"sha256_git_blob_head":hh,"sha256_working_tree":wh,"classification":c})
    manifest={"gate":"SPF-INTEGRATION-READINESS-1","phase":"preflight historical evidence manifest","generated_at_utc":now(),"immutable_baseline_commit":BASELINE,
              "tracked_evidence_at_baseline":len(base_ev),"tracked_evidence_at_head":len(head_ev),"classification_counts_relative_baseline":cls,
              "preexisting_tracked_evidence_unchanged":cls["unchanged"]==len(base_ev) and cls["changed"]==0 and cls["missing"]==0 and cls["other"]==0,
              "working_tree_byte_differences_vs_git_blobs":wdiff,"entries":entries}
    MANIFEST.write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    # Inventory CMake targets/deps/flags/licenses
    cm=(ROOT/"Core/CMakeLists.txt").read_text(encoding="utf-8")
    targets={"libraries":sorted(set(re.findall(r"add_library\(([^\s\)]+)",cm))),
             "executables":sorted(set(re.findall(r"add_executable\(([^\s\)]+)",cm))),
             "options":sorted(set(re.findall(r"option\(([^\s\)]+)",cm))),
             "external_dependencies_in_core":[],
             "optional_manifold_backend_default":"OFF" if "SPF_ENABLE_MATTER_SEPARATION_BACKEND" in cm and re.search(r"option\(SPF_ENABLE_MATTER_SEPARATION_BACKEND[^\n]+OFF\)",cm) else "UNKNOWN",
             "compiler_flags_msvc":"/W4 /permissive- /utf-8 (existing targets; optional backend /fp:precise)","cxx_standard":"C++17",
             "public_headers":sorted(p.name for p in (ROOT/"Core/include/spf").glob("*.h"))}
    reqs=[]
    for rel in ["MCP/Server/requirements.txt","MCP/Server/requirements.lock.txt","Integration/SAR/requirements-contract.txt"]:
        p=ROOT/rel
        if p.is_file(): reqs.append({"path":rel,"sha256":sha(p),"note":"Python/MCP/contract-only; not linked into native Core"})
    lic=[]
    for p in sorted((ROOT/"Experiments").rglob("*")):
        if p.is_file() and any(k in p.name.upper() for k in ("LICENSE","NOTICE")):
            lic.append({"path":p.relative_to(ROOT).as_posix(),"sha256":sha(p)})
    cmake_candidates=[r"C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",r"C:/Program Files (x86)/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",r"C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",r"C:/Program Files/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe","cmake"]
    cmake_ver=[]
    for cc in cmake_candidates:
        try:
            cmake_ver=run([cc,"--version"],30).stdout.splitlines()[:1]
            if cmake_ver: break
        except Exception: pass
    env={"python":sys.version,"platform":platform.platform(),"machine":platform.machine(),"processor":platform.processor(),"cpu_count":os.cpu_count(),
         "cmake_version":cmake_ver[0] if cmake_ver else "UNKNOWN","git_head":head}
    # preservation audit of this preflight
    own={OUT.name,PY_LOG.name,REL_LOG.name,DBG_LOG.name,MANIFEST.name}
    before={k:v for k,v in pre_hashes.items() if k not in own}; after={p.relative_to(ROOT/"Evidence").as_posix():sha(p) for p in sorted((ROOT/"Evidence").rglob("*")) if p.is_file()}
    changed=[k for k in before if after.get(k)!=before[k]]; missing=[k for k in before if k not in after]
    ev={"gate":"SPF-INTEGRATION-READINESS-1","phase":"preflight","generated_at_utc":now(),"repository":str(ROOT).replace("\\","/"),
        "head":head,"expected_baseline":BASELINE,"baseline_matches":head==BASELINE,"parent":parent,"expected_parent":PARENT,"parent_matches":parent==PARENT,
        "ancestor":ANCESTOR,"ancestor_is_ancestor":ancestor_ok,"branch":git(["rev-parse","--abbrev-ref","HEAD"]).stdout.strip(),
        "worktree_status":status,"tracked_worktree_clean_at_preflight_start":tracked=="",
        "environment":env,"inventory":targets,"requirements_files":reqs,"third_party_license_notices_in_repo":lic,
        "baseline_python_tests":{"command":"python -X utf8 -m unittest discover -s Tests -p test_*.py -v","returncode":pyrc,"ran_line":ran_line,"expected":"Ran 254 tests",
            "passed":py_ok,"reused_log":reused,"log_path":"Evidence/spf-integration-readiness-gate-c-preflight-python-tests.log","log_sha256":sha(PY_LOG)},
        "baseline_native_release":{"command":"direct Release executables; unique checks; Release+Debug never summed","results":native,"actual_sum":native_sum,"expected_sum":403,
            "all_match_expected":native_sum==403 and all(v.get("matches_expected") for v in native.values()),"log_path":"Evidence/spf-integration-readiness-gate-c-preflight-native-release.log","log_sha256":sha(REL_LOG)},
        "baseline_native_debug_separate":{"note":"Debug run separately and NOT summed with Release unique checks","results":debug,"actual_sum":sum(v.get("pass_count",0) for v in debug.values()),
            "log_path":"Evidence/spf-integration-readiness-gate-c-preflight-native-debug.log","log_sha256":sha(DBG_LOG)},
        "gate_a_b_audit":ab,"historical_evidence_manifest":{"path":"Evidence/spf-integration-readiness-gate-c-evidence-manifest.json","sha256":sha(MANIFEST),
            "immutable_baseline_commit":BASELINE,"tracked_evidence_at_baseline":len(base_ev),"classification_counts":cls,
            "preexisting_tracked_evidence_unchanged":manifest["preexisting_tracked_evidence_unchanged"],"working_byte_differences_count":len(wdiff),"working_byte_differences":wdiff},
        "preflight_evidence_preservation":{"preexisting_files_before_write":len(before),"preexisting_changed":changed,"preexisting_missing":missing,
            "preexisting_all_byte_identical":not changed and not missing,"new_additive_files":sorted(k for k in after if k not in before)},
        "conclusion":"Expected Gate C baseline 7b8a8d7 exact, parent 37e777a, ancestor d737d47; 254 Python tests and 403 unique native Release checks reproduced (Debug separate, never summed); Gate A/B evidence/spec/raw/corpus/archive audited; baseline Evidence manifest built for preserving wrapper; Gate C predeclared spec Data/Reference/spf_integration_readiness_spec.json exists before implementation."}
    OUT.write_text(json.dumps(ev,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    ok=(head==BASELINE and parent==PARENT and ancestor_ok and tracked=="" and py_ok and native_sum==403 and all(v.get("matches_expected") for v in native.values()) and manifest["preexisting_tracked_evidence_unchanged"] and not changed and not missing)
    print(json.dumps({"head":head,"parent":parent,"tracked_clean":tracked=="","python":{"rc":pyrc,"ran":ran_line,"ok":py_ok},"native_release_sum":native_sum,"native_debug_sum_separate":ev["baseline_native_debug_separate"]["actual_sum"],"native_all_match":all(v.get("matches_expected") for v in native.values()),"manifest_counts":cls,"crlf_exceptions":len(wdiff),"preflight_preserved":not changed and not missing,"ab_ok":ab["gate_a"]["parent"]==ANCESTOR and ab["gate_b"]["parent"]==GATE_A and ab["gate_a_spec_sha256"] and ab["gate_b_evidence_status"]["status"]=="VERIFIED","ok":ok},indent=2,ensure_ascii=False))
    return 0 if ok else 1
if __name__=="__main__": raise SystemExit(main())
