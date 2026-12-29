#!/usr/bin/env python3
"""Gate C handoff finalizer: performance extraction, manifest, validation, archive audit."""
from __future__ import annotations
import argparse, hashlib, json, math, os, shutil, statistics, subprocess, sys, tarfile, tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TL = ROOT / "Integration" / "TerraLab"
BASELINE = "7b8a8d79edf616a963dea2d266817f728838c3b2"
EV = ROOT / "Evidence" / "spf-integration-readiness-1.json"
RAW = ROOT / "Evidence" / "spf-integration-readiness-consumer-benchmark-raw.json"
PERF_EXTRACT = ROOT / "Evidence" / "spf-integration-readiness-performance-extract.json"
MANIFEST = TL / "manifest.json"
VALIDATION = ROOT / "Evidence" / "spf-integration-readiness-manifest-validation.json"
ARCHIVE_EV = ROOT / "Evidence" / "spf-integration-readiness-archive.json"
SPEC = ROOT / "Data/Reference/spf_integration_readiness_spec.json"
REPORT = ROOT / "SPF-INTEGRATION-READINESS-1.md"


def now(): return datetime.now(timezone.utc).isoformat()
def sha(p: Path): return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else "MISSING"
def git(args, cwd=ROOT): return subprocess.run(["git", "-C", str(cwd), *args], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120, check=False)
def run(cmd, timeout=1800, cwd=ROOT): return subprocess.run(cmd, cwd=str(cwd), stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout, check=False)


def case_stats(case: dict):
    raw = case.get("raw_ms") or []
    if not raw:
        return {"raw_count": 0}
    s = sorted(float(x) for x in raw)
    med = statistics.median(s)
    def pct(p): return s[min(len(s) - 1, max(0, math.ceil(p * len(s)) - 1))]
    return {"raw_count": len(s), "p50_ms": med, "median_ms": med, "p95_ms": pct(.95), "p99_ms": pct(.99),
            "max_ms": max(s), "min_ms": min(s), "loops": case.get("loops")}


def extract_raw_for_perf():
    sources = [
        ("Pack 3 Gate A finite magnet", "Evidence/spf-em-finite-magnet-benchmark-raw.json", "gate"),
        ("Pack 3 Gate B magnetic materials", "Evidence/spf-em-magnetic-material-response-benchmark-raw.json", "gate"),
        ("Pack 3 remediation eddy native controlled", "Evidence/spf-em-pack3-remediation-eddy-native-benchmark-raw.json", "remediation"),
        ("Pack 4 Gate A RLC dynamics", "Evidence/spf-em-rlc-dynamics-benchmark-raw.json", "gate"),
        ("Pack 4 Gate B finite energy storage", "Evidence/spf-em-finite-energy-storage-benchmark-raw.json", "gate"),
        ("Pack 5-7 Gate A spatial thermal conduction", "Evidence/spf-spatial-thermal-conduction-benchmark-raw.json", "gate"),
        ("Pack 5-7 Gate B coupled native transactions", "Evidence/spf-coupled-native-state-transactions-benchmark-raw.json", "gate"),
        ("Gate C public consumer/facade benchmark", "Evidence/spf-integration-readiness-consumer-benchmark-raw.json", "gate_c"),
    ]
    out = {"gate": "SPF-INTEGRATION-READINESS-1", "generated_at_utc": now(),
           "scope": "Actual raw native in-process measurements extracted from committed Evidence; Python/CLI/UE separate; warmup=5 repeats=30 single thread",
           "tools": {"native_compiler": "MSVC C++17 Release, compiler_msvc=1951 where recorded", "cmake": "4.3.1-msvc1",
                     "host_observed_gate_c_preflight": {"platform": "Windows-10-10.0.19045-SP0", "cpu_count": 8,
                         "processor": "Intel64 Family 6 Model 165 Stepping 2, GenuineIntel"},
                     "cpu_note": "CPU model is Gate C preflight host observation; historical raw JSON does not embed CPU model",
                     "memory_methodology": "Windows process working/peak set bytes; allocation_counter=NOT_MEASURED_STDLIB; Python tracemalloc separate; CLI subprocess NOT_MEASURED_SUBPROCESS_WALL_ONLY",
                     "ue_speedup": "NOT_MEASURED", "ue_fps_claim": "NONE"},
           "sources": [], "python_cli_ue_separate": {
               "python_stage_present_in_raw": True, "cli_subprocess_separated": True,
               "ue_raw_evidence": "Evidence/spf-ue-runtime-validation-benchmark-raw.json",
               "ue_note": "historical R1 PARTIAL evidence; not full Insights/GPU trace; UE_SPEEDUP=NOT_MEASURED"}}
    for label, rel, kind in sources:
        p = ROOT / rel
        if not p.is_file():
            out["sources"].append({"label": label, "path": rel, "exists": False})
            continue
        d = json.loads(p.read_text(encoding="utf-8"))
        n = d.get("native_in_process") or {}
        cases = n.get("cases") or {}
        rows = {}
        for name, c in cases.items():
            if isinstance(c, dict):
                st = case_stats(c)
                if st.get("raw_count"):
                    st["memory_before_peak_ws_bytes"] = n.get("process_peak_working_set_bytes_before")
                    st["memory_after_peak_ws_bytes"] = n.get("process_peak_working_set_bytes_after")
                    st["allocation_counter"] = n.get("allocation_counter")
                    rows[name] = st
        out["sources"].append({"label": label, "path": rel, "sha256": sha(p), "status": d.get("gate", d.get("diagnostic", kind)),
                               "compiler_msvc": n.get("compiler_msvc"), "threads": n.get("threads", 1),
                               "memory_metric_label": n.get("memory_metric_label") or d.get("protocol", {}).get("native_memory_metric_label") or "Windows working/peak set bytes",
                               "allocation_counter": n.get("allocation_counter"), "cases": rows})
    PERF_EXTRACT.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return out


def generate_performance_tables():
    perf = extract_raw_for_perf()
    lines = []
    lines.append("Generated extraction file: `Evidence/spf-integration-readiness-performance-extract.json` (SHA-256 `" + sha(PERF_EXTRACT) + "`). Tables show p50/p95/p99/max wall ms; `n` is raw repeats count (normally 30) and loops/stage caveat is in case name; raw arrays remain in source Evidence.")
    for src in perf["sources"]:
        if not src.get("exists", True) or not src.get("cases"):
            lines.append(f"- Missing/no native cases: {src['label']} ({src['path']})")
            continue
        lines.append("")
        lines.append(f"### {src['label']}")
        lines.append(f"- Evidence: `{src['path']}` SHA-256 `{src['sha256']}`; compiler_msvc `{src.get('compiler_msvc')}`; threads `{src.get('threads')}`; memory label: `{src.get('memory_metric_label')}`; allocation_counter `{src.get('allocation_counter')}`.")
        lines.append("")
        lines.append("| Case | p50 ms | p95 ms | p99 ms | max ms | n |")
        lines.append("|---|---:|---:|---:|---:|---:|")
        for name, st in src["cases"].items():
            lines.append(f"| `{name}` | {st['p50_ms']:.4f} | {st['p95_ms']:.4f} | {st['p99_ms']:.4f} | {st['max_ms']:.4f} | {st['raw_count']} |")
    table = "\n".join(lines)
    p = TL / "PERFORMANCE.md"
    s = p.read_text(encoding="utf-8")
    a = "<!-- PERF_TABLES_START -->"; b = "<!-- PERF_TABLES_END -->"
    if a in s and b in s:
        s = s[:s.index(a) + len(a)] + "\n" + table + "\n" + s[s.index(b):]
        p.write_text(s, encoding="utf-8")
    return {"performance_md_sha256": sha(p), "perf_extract_sha256": sha(PERF_EXTRACT), "sources": len(perf["sources"])}


def required_handoff_files():
    spec = json.loads(SPEC.read_text(encoding="utf-8"))
    req = list(spec["handoff_required_files"])
    for extra in ["Integration/TerraLab/SAR-ADAPTER-PROPOSAL.md", "Integration/TerraLab/cost-budget.json", "Integration/TerraLab/integration-boundaries.json", "Integration/TerraLab/consumer/bench.cpp"]:
        if extra not in req:
            req.append(extra)
    return req


def build_manifest():
    spec = json.loads(SPEC.read_text(encoding="utf-8"))
    entries = []
    seen = set()
    def add(rel, role):
        if rel in seen: return
        p = ROOT / rel
        if not p.is_file(): return
        seen.add(rel)
        entries.append({"path": rel.replace("\\", "/"), "sha256": sha(p), "bytes": p.stat().st_size, "role": role})
    for p in sorted(TL.rglob("*")):
        if not p.is_file(): continue
        rel = p.relative_to(ROOT).as_posix()
        if rel == "Integration/TerraLab/manifest.json": continue
        role = "consumer" if "/consumer/" in rel else ("matrix" if p.name in ("capability-matrix.json", "acceptance-matrix.json") else "handoff")
        add(rel, role)
    for rel, role in [
        ("Data/Reference/spf_integration_readiness_spec.json", "spec"),
        ("SPF-INTEGRATION-READINESS-1.md", "report"),
        ("Evidence/spf-integration-readiness-1.json", "evidence"),
        ("Evidence/spf-integration-readiness-consumer-benchmark-raw.json", "evidence"),
        ("Evidence/spf-integration-readiness-performance-extract.json", "evidence"),
        ("Evidence/spf-integration-readiness-1-native-build.log", "log"),
        ("Evidence/spf-integration-readiness-1-native-release.log", "log"),
        ("Evidence/spf-integration-readiness-1-native-debug.log", "log"),
        ("Evidence/spf-integration-readiness-gate-c-preflight.json", "evidence"),
        ("Evidence/spf-integration-readiness-gate-c-preflight-python-tests.log", "log"),
        ("Evidence/spf-integration-readiness-gate-c-preflight-native-release.log", "log"),
        ("Evidence/spf-integration-readiness-gate-c-preflight-native-debug.log", "log"),
        ("Evidence/spf-integration-readiness-gate-c-evidence-manifest.json", "manifest"),
        ("Evidence/spf-integration-readiness-1-verify-all-summary.json", "evidence"),
        ("Evidence/spf-integration-readiness-1-verify-all-python-tests.log", "log"),
        ("Evidence/spf-integration-readiness-1-verify-all.log", "log"),
        ("Evidence/spf-integration-readiness-1-verify-all-evidence-audit.json", "evidence"),
        ("Core/CMakeLists.txt", "source"), ("Core/cmake/SangiusPhysicsCoreConfig.cmake.in", "source"),
        ("Core/include/spf/PublicApi.h", "public_header"), ("Core/include/spf/StatefulFacade.h", "public_header"),
        ("Core/include/spf/SpatialThermal.h", "public_header"), ("Core/include/spf/RLC.h", "public_header"),
        ("Core/include/spf/ThermalSnapshot.h", "public_header"), ("Core/include/spf/ThermalMaterial.h", "public_header"),
        ("Core/include/spf/MagneticMaterials.h", "public_header"), ("Core/include/spf/RepresentationMapping.h", "public_header"),
        ("Core/src/StatefulFacade.cpp", "source"), ("Core/tests/test_integration_contract.cpp", "test"),
        ("Core/tests/test_stateful_facade.cpp", "test"), ("Tools/run_integration_readiness_gate.py", "tool"),
        ("Tools/finalize_integration_readiness.py", "tool"), ("Tools/run_spf_integration_readiness_gate_c_preflight.py", "tool"),
        ("Tests/test_integration_readiness.py", "test"),
        ("Integration/SAR/spf-sar-normative-decision-register-2.json", "sar_reference"),
        ("Integration/SAR/spf-sar-contract.v2.1.schema.json", "sar_reference"),
        ("Integration/SAR/spf-sar-semantic-spec.v2.1.json", "sar_reference"),
    ]:
        add(rel, role)
    req = required_handoff_files()
    manifest = {
        "schema_version": "1.0", "gate": "SPF-INTEGRATION-READINESS-1",
        "generated_at_utc": now(),
        "baseline_commit": BASELINE, "parent_commit": "37e777aeda037f182b985b2f0f29a46fe9edd7f3",
        "gate_a_commit": "37e777aeda037f182b985b2f0f29a46fe9edd7f3",
        "gate_b_commit": "7b8a8d79edf616a963dea2d266817f728838c3b2",
        "candidate_commit": "RECORDED_IN_FINAL_REPORT_EXTERNALLY_NOT_SELF_REFERENTIAL",
        "archive_hash_policy": "precommit tree/archive hash recorded in Evidence/spf-integration-readiness-archive.json; final commit archive SHA-256 computed externally after commit and reported in final report; no self-referential hash embedded",
        "required_handoff_files": req, "required_handoff_files_present": all((ROOT / r).is_file() for r in req if r != "Integration/TerraLab/manifest.json"),
        "entries": entries,
        "entry_count": len(entries),
        "note": "Excludes manifest.json itself, Evidence/spf-integration-readiness-manifest-validation.json and Evidence/spf-integration-readiness-archive.json (generated after manifest) to avoid self-reference/circular hashes. Every listed entry is validated by exact sha256/bytes."
    }
    MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return manifest


def validate_manifest():
    m = json.loads(MANIFEST.read_text(encoding="utf-8"))
    missing, mismatch, bad_bytes = [], [], []
    for e in m["entries"]:
        p = ROOT / e["path"]
        if not p.is_file(): missing.append(e["path"]); continue
        if sha(p) != e["sha256"]: mismatch.append(e["path"])
        if p.stat().st_size != e.get("bytes"): bad_bytes.append(e["path"])
    req = required_handoff_files()
    req_missing = [r for r in req if not (ROOT / r).is_file()]
    self_ref = any(e["path"] == "Integration/TerraLab/manifest.json" for e in m["entries"])
    archive_inside = any("archive_sha256" == k for k in m.keys())
    ok = not missing and not mismatch and not bad_bytes and not req_missing and not self_ref and not archive_inside and m.get("required_handoff_files_present") is True
    out = {"gate": "SPF-INTEGRATION-READINESS-1", "generated_at_utc": now(), "manifest_path": "Integration/TerraLab/manifest.json",
           "manifest_sha256": sha(MANIFEST), "entry_count": len(m["entries"]), "required_handoff_files_count": len(req),
           "missing_entries": missing, "hash_mismatches": mismatch, "byte_size_mismatches": bad_bytes,
           "required_files_missing": req_missing, "self_entry_present": self_ref, "self_referential_archive_hash_embedded": archive_inside,
           "status": "PASS" if ok else "FAIL"}
    VALIDATION.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return out


def write_acceptance_matrix():
    spec = json.loads(SPEC.read_text(encoding="utf-8"))
    ev = json.loads(EV.read_text(encoding="utf-8")) if EV.is_file() else {}
    desc = {
        "C01": "Preflight baseline 254 Python + 403 unique native Release checks, A/B audit, baseline Evidence preserved",
        "C02": "Public CMake target/headers/API/ABI/install-export/source consumption/no private includes/optional Manifold OFF",
        "C03": "Clean external consumer Release+Debug deterministic supported ops/typed refusals/no Python/CLI subprocess",
        "C04": "Stateless vs stateful and Python-only labeled; no universal facade claim; algorithms unchanged",
        "C05": "State/transaction contract authority/identity/revision/lineage/ownership/ledger/sink once",
        "C06": "spf.state.v1 bound 65536 schema/migration refusal journal 256 eviction/restart explicit",
        "C07": "Corrupt/truncated/unknown/oversized/duplicate/stale prepared/failed sink/restart unchanged on refusal",
        "C08": "Native constant-C only; verified-material native stateful NOT_CLAIMED; external field/cut transfer refused",
        "C09": "Integration boundary maps WGS/WMS/AM/SPH/Chaos/ARS/LOD/SAR owner/units/lifecycle/error/atomicity/blockers",
        "C10": "SAR 2.1 pin, schema match false, migration partial, new pin null, 10 decisions, no v2.2, no actuator",
        "C11": "Chaos inertia open principal axes/frame/units conversion required UE oracle not solved",
        "C12": "WGS water shape/WMS blockers checked handoffs, unknown marked, ARS/LOD non-mutation, no live Game",
        "C13": "Performance extract packs 3-7 + consumer/facade 1/10/100/1000 + conduction 10000 + memory labels",
        "C14": "RLC costly underdamped/critical + E1 safe domain + idle/decay/wake/events/conservation + advisory budget no culling/energy drop",
        "C15": "Mandatory TerraLab handoff complete with matrices/symbols/tests/evidence/hashes/vertical slice/Codex task stages rollback",
        "C16": "Clean consumer Release+Debug, sanitizers, preserving verify_all, archive twice + offline consumer build, manifest hashes, atomic commit, review PENDING, flags frozen",
    }
    ids = {c[:3]: c for c in spec["acceptance_matrix"]}
    ev_acc = {a["id"]: a for a in ev.get("acceptance_matrix", [])}
    rows = []
    for cid in spec["acceptance_matrix"]:
        key = cid[:3]
        passed = bool(ev.get("checks", {}).get(cid, False))
        rows.append({"id": cid, "short": key, "description": desc.get(key, ""), "passed": passed,
                     "status": "PASS" if passed else "FAIL",
                     "evidence": ev_acc.get(cid, {}).get("evidence", "Evidence/spf-integration-readiness-1.json")})
    matrix = {"schema_version": "1.0", "gate": "SPF-INTEGRATION-READINESS-1", "baseline_commit": BASELINE,
              "source_evidence": "Evidence/spf-integration-readiness-1.json", "source_evidence_sha256": sha(EV),
              "all_passed": all(r["passed"] for r in rows), "rows": rows,
              "independent_review": ev.get("independent_review", {"status": "PENDING"}),
              "local_candidate_verdict": ev.get("local_candidate_verdict", "NOT_RECORDED")}
    (TL / "acceptance-matrix.json").write_text(json.dumps(matrix, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return matrix


def archive_audit(root=ROOT, offline_extract_build=True):
    tmp = Path(tempfile.mkdtemp(prefix="spf_gc_arch_"))
    try:
        idx = tmp / "i"; env = os.environ.copy(); env["GIT_INDEX_FILE"] = str(idx)
        subprocess.run(["git", "-C", str(root), "read-tree", "HEAD"], env=env, capture_output=True)
        subprocess.run(["git", "-C", str(root), "add", "-A"], env=env, capture_output=True)
        tree = subprocess.run(["git", "-C", str(root), "write-tree"], env=env, capture_output=True, text=True).stdout.strip()
        tar = tmp / "t.tar"
        ar = subprocess.run(["git", "-C", str(root), "archive", "--format=tar", "-o", str(tar), tree], capture_output=True)
        e1, e2 = tmp / "e1", tmp / "e2"; e1.mkdir(); e2.mkdir()
        with tarfile.open(tar, "r") as tf: tf.extractall(e1)
        with tarfile.open(tar, "r") as tf: tf.extractall(e2)
        def hs(r): return {p.relative_to(r).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(r.rglob("*")) if p.is_file()}
        a, b = hs(e1), hs(e2)
        req = required_handoff_files()
        present = {p: (e1 / p).is_file() for p in req}
        json_ok = True
        for p in ["Integration/TerraLab/manifest.json", "Integration/TerraLab/capability-matrix.json", "Integration/TerraLab/acceptance-matrix.json",
                  "Data/Reference/spf_integration_readiness_spec.json", "Evidence/spf-integration-readiness-1.json"]:
            try: json.loads((e1 / p).read_text(encoding="utf-8"))
            except Exception: json_ok = False
        cm = r"C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
        if not Path(cm).is_file(): cm = shutil.which("cmake") or "cmake"
        offline = {"status": "NOT_RUN", "network_used": False}
        if offline_extract_build and ar.returncode == 0:
            try:
                prefix_rel, prefix_dbg = tmp / "prefix_rel", tmp / "prefix_dbg"
                build_core = tmp / "core_build"
                cfg = run([cm, "-S", str(e1 / "Core"), "-B", str(build_core), "-G", "Visual Studio 18 2026", "-A", "x64"], 300)
                bld_rel = run([cm, "--build", str(build_core), "--config", "Release", "--target", "spf_core"], 900)
                inst_rel = run([cm, "--install", str(build_core), "--config", "Release", "--prefix", str(prefix_rel)], 300)
                bld_dbg = run([cm, "--build", str(build_core), "--config", "Debug", "--target", "spf_core"], 900)
                inst_dbg = run([cm, "--install", str(build_core), "--config", "Debug", "--prefix", str(prefix_dbg)], 300)
                runs = {}
                for tag, cfgname, pref in (("release", "Release", prefix_rel), ("debug", "Debug", prefix_dbg)):
                    cb = tmp / f"consumer_{tag}"
                    cc = run([cm, "-S", str(e1 / "Integration/TerraLab/consumer"), "-B", str(cb), "-G", "Visual Studio 18 2026", "-A", "x64", f"-DCMAKE_PREFIX_PATH={pref}"], 300)
                    bc = run([cm, "--build", str(cb), "--config", cfgname, "--target", "spf-terralab-consumer"], 600)
                    exe = cb / cfgname / "spf-terralab-consumer.exe"
                    ec = run([str(exe), str(e1 / "Data/Materials/materials.csv")], 120, cwd=str(e1)) if exe.is_file() else None
                    runs[tag] = {"configure_rc": cc.returncode, "build_rc": bc.returncode, "exists": exe.is_file(),
                                 "run_rc": ec.returncode if ec else None,
                                 "stdout_sha256": hashlib.sha256((ec.stdout or "").encode()).hexdigest() if ec else None,
                                 "consumer_status_pass": bool(ec and "CONSUMER_STATUS=PASS" in (ec.stdout or "")),
                                 "consumer_checks": next((l.strip() for l in (ec.stdout or "").splitlines() if l.startswith("CONSUMER_CHECKS=")), "") if ec else ""}
                ok = (cfg.returncode == 0 and bld_rel.returncode == 0 and inst_rel.returncode == 0 and bld_dbg.returncode == 0 and inst_dbg.returncode == 0
                      and all(v["configure_rc"] == 0 and v["build_rc"] == 0 and v["run_rc"] == 0 and v["consumer_status_pass"] for v in runs.values()))
                offline = {"status": "PASS" if ok else "FAIL", "network_used": False, "source": "extracted archive offline",
                           "configure_core_rc": cfg.returncode, "build_core_release_rc": bld_rel.returncode, "install_release_rc": inst_rel.returncode,
                           "build_core_debug_rc": bld_dbg.returncode, "install_debug_rc": inst_dbg.returncode, "consumer_runs": runs,
                           "command_cmake": cm, "note": "no network fetch/download invoked by CMake default build"}
            except Exception as exc:
                offline = {"status": "FAIL", "network_used": False, "error": repr(exc)}
        ok_all = ar.returncode == 0 and a == b and all(present.values()) and json_ok and offline.get("status") == "PASS"
        return {"gate": "SPF-INTEGRATION-READINESS-1", "generated_at_utc": now(),
                "status": "PASS" if ok_all else "FAIL", "method": "git archive precommit temp-index tree; extracted twice and byte-compared offline; offline consumer build from extracted archive (Release+Debug)",
                "network_used": False, "tree_hash_precommit": tree, "archive_sha256_precommit": sha(tar), "extract_file_count": len(a),
                "extract_twice_byte_identical": a == b, "required_handoff_files_present": present,
                "json_parse_offline_ok": json_ok, "offline_consumer_build": offline,
                "final_archive_policy": "Final commit archive SHA-256 computed externally after commit and reported in final report; not embedded here/repo to avoid self-reference",
                "manifest_sha256": sha(MANIFEST), "manifest_validation_sha256": sha(VALIDATION)}
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def post_verify_update():
    """Update main evidence with separate archive/verify_all results before final manifest build."""
    ev = json.loads(EV.read_text(encoding="utf-8"))
    req = required_handoff_files()
    ev.setdefault("handoff", {})["required_files_present"] = {r: (ROOT / r).is_file() for r in req}
    ev["handoff"]["manifest_path"] = "Integration/TerraLab/manifest.json"
    ev["handoff"].pop("manifest_sha256", None)
    ev["handoff"]["manifest_sha256_note"] = "Exact manifest sha256 is recorded in Evidence/spf-integration-readiness-manifest-validation.json and Evidence/spf-integration-readiness-archive.json to avoid circular manifest self-hash"
    ar = json.loads(ARCHIVE_EV.read_text(encoding="utf-8")) if ARCHIVE_EV.is_file() else {}
    ev["archive_reproducibility"] = {
        "status": ar.get("status", "NOT_RUN"),
        "evidence_path": "Evidence/spf-integration-readiness-archive.json",
        "method": ar.get("method", "git archive precommit tree extracted twice offline + offline consumer build from extracted archive"),
        "network_used": ar.get("network_used", False),
        "note": "Exact precommit tree/archive hash and manifest validation sha are stored in separate archive evidence and final commit archive SHA-256 is computed externally; no self-referential hash embedded here",
    }
    vs = ROOT / "Evidence/spf-integration-readiness-1-verify-all-summary.json"
    va = ROOT / "Evidence/spf-integration-readiness-1-verify-all-evidence-audit.json"
    if vs.is_file() and va.is_file():
        sm = json.loads(vs.read_text(encoding="utf-8")); au = json.loads(va.read_text(encoding="utf-8"))
        ev["verify_all"] = {
            "status": "PASS" if sm.get("overall") == "PASS" and au.get("verify_all_returncode") == 0 and au.get("preexisting_all_byte_identical_after_restore") and sm.get("python_tests_returncode") == 0 else "FAIL",
            "overall": sm.get("overall"), "verify_all_returncode": au.get("verify_all_returncode"),
            "python_tests_returncode": sm.get("python_tests_returncode"),
            "python_tests_tail": sm.get("python_tests_tail"),
            "preexisting_evidence_file_count": au.get("preexisting_evidence_file_count"),
            "preexisting_all_byte_identical_after_restore": au.get("preexisting_all_byte_identical_after_restore"),
            "summary_path": "Evidence/spf-integration-readiness-1-verify-all-summary.json", "summary_sha256": sha(vs),
            "audit_path": "Evidence/spf-integration-readiness-1-verify-all-evidence-audit.json", "audit_sha256": sha(va),
        }
    ev["finalized_post_verify"] = True
    ev["generated_at_utc"] = now()
    EV.write_text(json.dumps(ev, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return ev


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--archive", action="store_true"); ap.add_argument("--no-archive-build", action="store_true"); ap.add_argument("--post-verify", action="store_true"); args = ap.parse_args()
    if args.post_verify:
        post_verify_update()
    perf = generate_performance_tables()
    acc = write_acceptance_matrix()
    man = build_manifest()
    val = validate_manifest()
    out = {"performance": perf, "acceptance_all_passed": acc.get("all_passed"), "manifest_entries": man.get("entry_count"), "validation": val}
    if args.archive:
        ar = archive_audit(ROOT, offline_extract_build=not args.no_archive_build)
        ARCHIVE_EV.write_text(json.dumps(ar, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        out["archive"] = {"status": ar.get("status"), "tree_hash_precommit": ar.get("tree_hash_precommit"), "archive_sha256_precommit": ar.get("archive_sha256_precommit"), "extract_twice": ar.get("extract_twice_byte_identical"), "offline_consumer": ar.get("offline_consumer_build", {}).get("status")}
    print(json.dumps(out, indent=2, ensure_ascii=False))
    return 0 if val.get("status") == "PASS" and acc.get("all_passed") and (not args.archive or out.get("archive", {}).get("status") == "PASS") else 1


if __name__ == "__main__":
    raise SystemExit(main())
