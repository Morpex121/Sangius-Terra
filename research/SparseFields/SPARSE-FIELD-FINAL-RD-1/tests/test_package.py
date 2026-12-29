#!/usr/bin/env python3
"""Self-check for SPARSE-FIELD-FINAL-RD-1 package (not independent review)."""
import hashlib, json, os, subprocess, sys

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FAILS = []

def check(cond, msg):
    if not cond: FAILS.append(msg)
    print(("PASS " if cond else "FAIL ") + msg)

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    required = ["REPORT-RU.md","REPORT.md","ALGORITHM-MATRIX.md","REFERENCE-MAP.md",
                "BASELINE.md","ACCEPTANCE.md","BENCHMARKS.json","BENCHMARKS.csv",
                "PHYSICAL-CONTRACTS.md","MUTATION-RESULTS.md","OPEN-BLOCKERS.json",
                "INTEGRATION-HANDOFF.md","FINAL-RD-INTEGRATION-HANDOFF.md",
                "CODEX-INTEGRATION-PROMPT.txt","REPRODUCE.md","manifest.json"]
    for name in required:
        check(os.path.isfile(os.path.join(BASE, name)), f"deliverable {name}")
    with open(os.path.join(BASE, "BENCHMARKS.json"), encoding="utf-8") as f:
        b = json.load(f)
    present = {r["experiment"] for r in b["results"]}
    check({"E1","E2","E3","E4","E5","E6","E7","E8","E9","E10","E11","E12"}.issubset(present), "all E1-E12 present")
    check(len(b["results"]) == 58, f"result rows == 58 ({len(b['results'])})")
    ms = b["mutation_summary"]
    check(ms["mutants_total"] >= 12 and ms["detected"] == ms["mutants_total"] and ms["all_detected"], "all >=12 mutants detected")
    check(ms["controls_total"] >= 10 and ms["controls_pass"], "positive controls pass")
    rb = os.path.join(BASE, "evidence", "bench-raw.ndjson"); rm = os.path.join(BASE, "evidence", "mutations-raw.ndjson")
    check(sha256(rb) == b["raw_files"]["bench_raw_sha256"], "raw bench hash matches BENCHMARKS.json")
    check(sha256(rm) == b["raw_files"]["mutations_raw_sha256"], "raw mutation hash matches BENCHMARKS.json")
    a = b["acceptance"]
    for k in ("S1_determinism_no_nan","S2_sparse_dense_equivalence","S3_conservation","S4_sparse_gain_fallback",
              "S5_adaptive","S7_contrast_neumann","S8_S9_joint_phase_snapshot","S10_E11_long_run",
              "S11_E12_combined_offline","S12_mutations"):
        check(a[k].get("pass") is True, f"acceptance {k} pass")
    check(a["S6_elliptic"].get("pass_correctness_order") is True, "S6 correctness/order pass")
    check(a["S6_elliptic"].get("order_est", 0) >= 1.7, "manufactured Poisson order >=1.7")
    with open(os.path.join(BASE, "BENCHMARKS.csv"), encoding="utf-8") as f:
        lines = [l for l in f if l.strip()]
    check(len(lines) == 1 + len(b["results"]), "BENCHMARKS.csv rows == 1 + result rows")
    for name in ("OPEN-BLOCKERS.json","manifest.json"):
        try:
            json.load(open(os.path.join(BASE, name), encoding="utf-8")); check(True, f"{name} parses")
        except Exception as e:
            check(False, f"{name} parse {e}")
    with open(os.path.join(BASE, "manifest.json"), encoding="utf-8") as f:
        m = json.load(f)
    check(m["production_source_modified"] is False, "manifest production unchanged")
    check(m["status"]["independent_review"] == "BLOCKED_REVIEW", "independent review BLOCKED_REVIEW")
    check(m["status"]["ue_integration"] == "NOT_RUN" and m["status"]["gpu_rhi"] == "NOT_RUN", "UE/GPU NOT_RUN declared")
    check(m["package_bytes"] <= 20 * 1024 * 1024, "package <= 20 MB budget")
    bad = []
    for ent in m["files"]:
        p = os.path.join(BASE, ent["path"])
        if not os.path.isfile(p) or sha256(p) != ent["sha256"]:
            bad.append(ent["path"])
    check(not bad, f"manifest file hashes match ({len(m['files'])} files)" + ("" if not bad else f" bad={bad}"))
    try:
        wt = os.path.abspath(os.path.join(BASE, "..", "..", "..", ".."))
        out = subprocess.run(["git", "-C", wt, "diff", "--name-only", "edf378e7", "--", "Game/Source"], capture_output=True, text=True)
        check(out.returncode == 0 and out.stdout.strip() == "", "production Game/Source unchanged vs base")
    except Exception as e:
        check(False, f"git diff check failed: {e}")
    print("RESULT:", "PASS" if not FAILS else f"FAIL ({len(FAILS)}): {FAILS}")
    return 0 if not FAILS else 1

if __name__ == "__main__":
    sys.exit(main())
