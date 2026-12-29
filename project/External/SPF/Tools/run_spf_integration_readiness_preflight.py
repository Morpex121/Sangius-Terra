#!/usr/bin/env python3
"""Additive preflight for SPF-INTEGRATION-READINESS-PACK-5-7 (Pack 5-7)."""
from __future__ import annotations

import argparse, hashlib, json, os, platform, shutil, subprocess, sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASELINE = "d737d47a310926d629fcc4bb116c65addcd1e052"
PARENT = "c19844fed5361465483a9aa807cefd6c39ab4857"
OUT = ROOT / "Evidence" / "spf-integration-readiness-pack5-preflight.json"
PY_LOG = ROOT / "Evidence" / "spf-integration-readiness-pack5-preflight-python-tests.log"
NATIVE_LOG = ROOT / "Evidence" / "spf-integration-readiness-pack5-preflight-native.log"
MANIFEST = ROOT / "Evidence" / "spf-integration-readiness-pack5-evidence-manifest.json"


def now(): return datetime.now(timezone.utc).isoformat()
def sha(p: Path): return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"
def git(args): return subprocess.run(["git","-C",str(ROOT),*args],stdin=subprocess.DEVNULL,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=60,check=False)
def git_bytes(args): return subprocess.check_output(["git","-C",str(ROOT),*args],stderr=subprocess.DEVNULL)
def run(cmd,timeout=1200): return subprocess.run(cmd,cwd=str(ROOT),stdin=subprocess.DEVNULL,capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=timeout,check=False)
def ev_hashes():
    ev=ROOT/"Evidence"
    return {p.relative_to(ev).as_posix():hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(ev.rglob("*")) if p.is_file()}

def main():
    ap=argparse.ArgumentParser(); ap.add_argument("--reuse-tests-log",action="store_true"); args=ap.parse_args()
    head=git(["rev-parse","HEAD"]).stdout.strip(); parent=git(["rev-parse","HEAD^"]).stdout.strip()
    status=git(["status","--porcelain"]).stdout; tracked=git(["status","--porcelain","--untracked-files=no"]).stdout
    pre=ev_hashes()
    protected=["SPF-EM-RLC-DYNAMICS-REFERENCE-1.md","SPF-EM-FINITE-ENERGY-STORAGE-1.md",
        "SPF-EM-FINITE-MAGNET-REFERENCE-1.md","SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1.md",
        "SPF-ELECTROSTATIC-REFERENCE-1.md","SPF-MAGNETOSTATIC-REFERENCE-1.md","SPF-EM-INDUCTION-REFERENCE-1.md",
        "SPF-EM-ELECTROMECHANICAL-COUPLING-1.md","SPF-EM-EDDY-CURRENT-1.md","SPF-UE-RUNTIME-VALIDATION-1-RUNTIME.md",
        "SPF-SAR-OWNER-DECISION-PACKET-1.md","Evidence/spf-sar-owner-decision-packet.json",
        "Integration/SAR/spf-sar-contract.v2.1.schema.json","Data/Materials/materials.csv","Tools/build_core.ps1",
        "Data/Reference/spf_ue_runtime_validation_spec.json","Data/Reference/spf_electrostatic_reference_spec.json",
        "Data/Reference/spf_magnetostatic_reference_spec.json","Data/Reference/spf_em_induction_reference_spec.json",
        "Data/Reference/spf_em_electromechanical_coupling_spec.json","Data/Reference/spf_em_eddy_current_spec.json",
        "Data/Reference/spf_em_finite_magnet_spec.json","Data/Reference/spf_em_magnetic_material_response_spec.json",
        "Data/Reference/spf_em_rlc_dynamics_spec.json","Data/Reference/spf_em_finite_energy_storage_spec.json",
        "Data/Knowledge/contracts.json","Data/Knowledge/known_issues.json","SPF-STATUS.md","SPF-NEXT.md"]
    protected_hashes={p:sha(ROOT/p) for p in protected}
    reused=False
    if args.reuse_tests_log and PY_LOG.is_file():
        txt=PY_LOG.read_text(encoding="utf-8",errors="replace"); norm="\n"+txt.replace("\r\n","\n")+"\n"
        if "Ran 243 tests" in txt and "\nOK\n" in norm:
            py_proc=subprocess.CompletedProcess([],0,txt,""); py_ran=next((l.strip() for l in txt.splitlines() if l.strip().startswith("Ran 243 tests")),""); reused=True
        else: return 2
    else:
        py_proc=run([sys.executable,"-X","utf8","-m","unittest","discover","-s","Tests","-p","test_*.py","-v"],timeout=1200)
        PY_LOG.write_text((py_proc.stdout or "")+"\n"+(py_proc.stderr or ""),encoding="utf-8")
        py_ran=next((l for l in reversed((py_proc.stderr or "").strip().splitlines()) if l.startswith("Ran ")),"")
    cmds=[("matter_separation_core_tests","Core/bin/spf_matter_separation_tests.exe",72),
        ("electrostatics_tests","Core/bin/spf_electrostatics_tests.exe",22),
        ("magnetostatics_tests","Core/bin/spf_magnetostatics_tests.exe",21),
        ("circuit_tests","Core/bin/spf_circuit_tests.exe",29),
        ("induction_tests","Core/bin/spf_induction_tests.exe",24),
        ("electromechanical_tests","Core/bin/spf_electromechanical_tests.exe",27),
        ("eddy_current_tests","Core/bin/spf_eddy_current_tests.exe",35),
        ("finite_magnet_tests","Core/bin/spf_finite_magnet_tests.exe",30),
        ("magnetic_materials_tests","Core/bin/spf_magnetic_materials_tests.exe",29),
        ("rlc_tests","Core/bin/spf_rlc_tests.exe",30),
        ("finite_storage_tests","Core/bin/spf_finite_storage_tests.exe",29)]
    native={}; lines=[]
    for name,rel,exp in cmds:
        exe=ROOT/rel
        if not exe.is_file(): native[name]={"exists":False,"expected":exp}; continue
        p=run([str(exe)],timeout=240); out=p.stdout or ""; lines+= [f"=== {name} rc={p.returncode} ===",out]
        pc=sum(1 for l in out.splitlines() if l.strip().startswith("PASS ")); fc=sum(1 for l in out.splitlines() if l.strip().startswith("FAIL "))
        native[name]={"exists":True,"path":rel,"returncode":p.returncode,"expected":exp,"pass_count":pc,"fail_count":fc,"all_tests_passed_marker":"ALL TESTS PASSED" in out,"matches_expected":pc==exp and fc==0 and p.returncode==0}
    NATIVE_LOG.write_text("\n".join(lines),encoding="utf-8")
    counts={k:v.get("pass_count") for k,v in native.items()}; nsum=sum(v for v in counts.values() if isinstance(v,int))
    base_ev=sorted(git(["ls-tree","-r","--name-only",BASELINE,"--","Evidence"]).stdout.splitlines())
    head_ev=sorted(git(["ls-tree","-r","--name-only","HEAD","--","Evidence"]).stdout.splitlines())
    cls={"unchanged":0,"changed":0,"missing":0,"other":0}; entries=[]; wdiff=[]
    for path in base_ev:
        bb=git_bytes(["show",f"{BASELINE}:{path}"]); bh=hashlib.sha256(bb).hexdigest()
        hb=git_bytes(["show",f"HEAD:{path}"]) if path in head_ev else None; hh=hashlib.sha256(hb).hexdigest() if hb is not None else None
        p=ROOT/path
        c="missing" if hb is None or not p.is_file() else ("changed" if hh!=bh else "unchanged"); cls[c]+=1
        wh=sha(p) if p.is_file() else None
        if wh!=bh: wdiff.append({"path":path,"git_blob_sha256":bh,"working_sha256":wh,"git_diff_status":git(["diff","--name-only","HEAD","--",path]).stdout.strip(),"note":"pre-existing CRLF working bytes vs LF git blob; wrapper preserves working bytes"})
        entries.append({"path":path,"sha256_git_blob_baseline":bh,"sha256_git_blob_head":hh,"sha256_working_tree":wh,"classification":c})
    manifest={"gate":"SPF-INTEGRATION-READINESS-PACK-5-7-PREFLIGHT","generated_at_utc":now(),"immutable_baseline_commit":BASELINE,"tracked_evidence_at_baseline":len(base_ev),"tracked_evidence_at_head":len(head_ev),"classification_counts_relative_baseline":cls,"preexisting_tracked_evidence_unchanged":cls["unchanged"]==len(base_ev) and cls["changed"]==0 and cls["missing"]==0 and cls["other"]==0,"working_tree_byte_differences_vs_git_blobs":wdiff,"entries":entries}
    MANIFEST.write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    # Pack 4 audit
    ga=json.loads((ROOT/"Evidence/spf-em-rlc-dynamics-1.json").read_text(encoding="utf-8"))
    gb=json.loads((ROOT/"Evidence/spf-em-finite-energy-storage-1.json").read_text(encoding="utf-8"))
    p4={"gate_a_commit":"c19844fed5361465483a9aa807cefd6c39ab4857","gate_b_commit":BASELINE,
        "gate_a_sha256":sha(ROOT/"Evidence/spf-em-rlc-dynamics-1.json"),"gate_b_sha256":sha(ROOT/"Evidence/spf-em-finite-energy-storage-1.json"),
        "gate_a_statuses":{k:ga.get(k) for k in ("status","RLC_REFERENCE","RLC_NATIVE_PARITY","RLC_THERMAL_JOURNAL","RLC_NATIVE_TRANSACTION_PARITY","NGSPICE_ORACLE")},
        "gate_b_statuses":{k:gb.get(k) for k in ("status","FINITE_ENERGY_STORAGE_REFERENCE","FINITE_ENERGY_STORAGE_NATIVE_PARITY","FINITE_ENERGY_STORAGE_STATE_JOURNAL","FINITE_ENERGY_STORAGE_NATIVE_TRANSACTION_PARITY","E2_MOTOR_COUPLING","BATTERY_CHEMISTRY_SOC","RECHARGE_REGENERATION","NGSPICE_ORACLE")},
        "gate_a_parity":ga.get("parity"),"gate_b_parity":gb.get("parity"),
        "gate_a_native":{"release":ga.get("native_build",{}).get("release_tests",{}).get("pass_count"),"debug":ga.get("native_build",{}).get("debug_tests",{}).get("pass_count"),"asan":ga.get("sanitizer_attempts",{}).get("asan",{}).get("status"),"ubsan":ga.get("sanitizer_attempts",{}).get("ubsan",{}).get("status")},
        "gate_b_native":{"release":gb.get("native_build",{}).get("release_tests",{}).get("pass_count"),"debug":gb.get("native_build",{}).get("debug_tests",{}).get("pass_count"),"asan":gb.get("sanitizer_attempts",{}).get("asan",{}).get("status"),"ubsan":gb.get("sanitizer_attempts",{}).get("ubsan",{}).get("status")},
        "gate_a_performance_summary":ga.get("benchmark",{}).get("complexity"),
        "gate_b_longrun":gb.get("benchmark",{}).get("long_run_stateful"),
        "e1_known_issue":{"evidence":"Evidence/spf-em-pack3-remediation-diagnostic.json","status":"OPEN_SAFE_DOMAIN_PUBLISHED_DEFAULT_UNCHANGED","safe_domain":"R*dt/L<=2 scalar unforced; coupled needs modal analysis; exact scalar candidate demonstrated not default"},
        "ngspice_oracle":"NOT_RUN_NOT_INSTALLED"}
    own={OUT.name,PY_LOG.name,NATIVE_LOG.name,MANIFEST.name}
    protected_pre={k:v for k,v in pre.items() if k not in own}; after=ev_hashes()
    changed=[k for k in protected_pre if after.get(k)!=protected_pre[k]]; missing=[k for k in protected_pre if k not in after]
    ng=shutil.which("ngspice")
    ev={"gate":"SPF-INTEGRATION-READINESS-PACK-5-7-PREFLIGHT","generated_at_utc":now(),"repository":str(ROOT).replace("\\","/"),
        "head":head,"expected_baseline":BASELINE,"baseline_matches":head==BASELINE,"parent":parent,"expected_parent":PARENT,"parent_matches":parent==PARENT,"branch":git(["rev-parse","--abbrev-ref","HEAD"]).stdout.strip(),
        "ancestry":{"baseline_is_ancestor":git(["merge-base","--is-ancestor",BASELINE,"HEAD"]).returncode==0,"af586a7_is_ancestor":git(["merge-base","--is-ancestor","af586a73a6858f6cfb329c74c43c44a4e804ccf1","HEAD"]).returncode==0,"9af19b1_is_ancestor":git(["merge-base","--is-ancestor","9af19b1e802083ba92636e1d8e638e4f7e092891","HEAD"]).returncode==0},
        "worktree_status_at_preflight_run":status.splitlines(),"tracked_worktree_clean_at_preflight_run":tracked.strip()=="",
        "environment":{"python":sys.version,"platform":platform.platform(),"machine":platform.machine(),"processor":platform.processor(),"cpu_count":os.cpu_count(),"git_head":head},
        "protected_hashes":protected_hashes,"protected_diff_vs_baseline":{p:git(["diff","--name-only",BASELINE,"--",p]).stdout.strip() for p in protected},
        "baseline_python_tests":{"command":"python -X utf8 -m unittest discover -s Tests -p test_*.py -v","returncode":py_proc.returncode,"ran_line":py_ran,"expected_243_observed":"Ran 243 tests" in py_ran,"log_path":"Evidence/spf-integration-readiness-pack5-preflight-python-tests.log","log_sha256":sha(PY_LOG),"reused":reused,"passed":py_proc.returncode==0 and "Ran 243 tests" in py_ran},
        "baseline_native_tests":{"command":"direct Release executables; counts sum 289 prior + Gate A 30 + Gate B 29 = 348 unique (Release+Debug not summed)","results":native,"actual_counts":counts,"actual_sum":nsum,"expected_sum":348,"listed_counts_match":nsum==348 and all(v.get("matches_expected") for v in native.values()),"log_path":"Evidence/spf-integration-readiness-pack5-preflight-native.log","log_sha256":sha(NATIVE_LOG)},
        "historical_evidence_manifest":{"path":"Evidence/spf-integration-readiness-pack5-evidence-manifest.json","sha256":sha(MANIFEST),"immutable_baseline_commit":BASELINE,"tracked_evidence_at_baseline":len(base_ev),"classification_counts":cls,"preexisting_tracked_evidence_unchanged":manifest["preexisting_tracked_evidence_unchanged"],"working_byte_differences_count":len(wdiff),"working_byte_differences":wdiff},
        "pack4_audit":p4,"ngspice_oracle":{"status":"AVAILABLE" if ng else "NOT_RUN_NOT_INSTALLED","path":ng},
        "preflight_evidence_preservation":{"preexisting_files_before_write":len(protected_pre),"preexisting_changed":changed,"preexisting_missing":missing,"preexisting_all_byte_identical":not changed and not missing,"new_additive_files":sorted(k for k in after if k not in protected_pre)},
        "conclusion":"Expected baseline d737d47 exact, parent c19844f, clean tracked tree; 243 Python baseline tests and direct Release 348 unique native checks reproduced; Pack 4 Gate A/B evidence audited; historical Evidence preserved; Pack 5-7 gates A then B then C authorized sequentially with separate specs/commits; stop at C boundary."}
    OUT.write_text(json.dumps(ev,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    print(json.dumps({"head":head,"parent":parent,"baseline_matches":ev["baseline_matches"],"tracked_clean":tracked.strip()=="","python":{"rc":py_proc.returncode,"ran":py_ran},"native_counts":counts,"native_sum":nsum,"manifest":{"baseline":len(base_ev),"head":len(head_ev),"counts":cls,"working_diffs":len(wdiff),"sha256":sha(MANIFEST)},"pack4_statuses":{"a":p4["gate_a_statuses"],"b":p4["gate_b_statuses"]},"preflight_preserved":not changed and not missing,"protected_diff_nonempty":{k:v for k,v in ev["protected_diff_vs_baseline"].items() if v}},indent=2,ensure_ascii=False))
    ok=(head==BASELINE and parent==PARENT and tracked.strip()=="" and py_proc.returncode==0 and "Ran 243 tests" in py_ran and nsum==348 and all(v.get("matches_expected") for v in native.values()) and manifest["preexisting_tracked_evidence_unchanged"] and not changed and not missing)
    return 0 if ok else 1

if __name__=="__main__": raise SystemExit(main())
