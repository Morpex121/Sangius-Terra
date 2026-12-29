#!/usr/bin/env python3
"""Self-check for ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 package (not independent review)."""
import hashlib
import json
import os
import subprocess
import sys

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FAILS = []

def check(cond, msg):
    if not cond:
        FAILS.append(msg)
    print(("PASS " if cond else "FAIL ") + msg)

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    required = ["REPORT-RU.md", "REPORT.md", "BASELINE.md", "ACCEPTANCE.md",
                "ALGORITHM-MATRIX.md", "TIME-CONTRACTS.md", "CROSS-SYSTEM-PROFILE.md",
                "PHYSICAL-CONTRACTS.md", "REFERENCE-MAP.md", "TEST-MATRIX.md",
                "BENCHMARKS.json", "BENCHMARKS.csv", "OPEN-BLOCKERS.json",
                "INTEGRATION-HANDOFF.md", "REPRODUCE.md", "manifest.json"]
    for name in required:
        check(os.path.isfile(os.path.join(BASE, name)), f"deliverable {name}")

    with open(os.path.join(BASE, "BENCHMARKS.json"), encoding="utf-8") as f:
        b = json.load(f)
    exp = {"E1", "E2", "E3", "E4", "E5", "E6", "E7", "E8", "E9", "E10"}
    present = {r["experiment"] for r in b["results"]}
    check(exp.issubset(present), "all E1-E10 scenarios present")
    check(len(b["results"]) >= 40, f"result rows >=40 ({len(b['results'])})")
    ms = b["mutation_summary"]
    check(ms["mutants_total"] == 18 and ms["detected"] == 18 and ms["all_detected"], "18/18 mutants detected")
    check(ms["controls_total"] == 10 and ms["controls_pass"], "10/10 controls pass")
    # Raw hashes
    rb = os.path.join(BASE, "evidence", "bench-raw.ndjson")
    rm = os.path.join(BASE, "evidence", "mutations-raw.ndjson")
    check(sha256(rb) == b["raw_files"]["bench_raw_sha256"], "raw bench hash matches BENCHMARKS.json")
    check(sha256(rm) == b["raw_files"]["mutations_raw_sha256"], "raw mutations hash matches BENCHMARKS.json")
    # Acceptance expected recorded outcomes
    a = b["acceptance"]
    for k in ("A1_determinism_no_nan", "A2_A3_conservation", "A4_E2_accuracy", "A6_E4_phase",
              "A7_E5_reaction", "A8_E6_boundary_event", "A9_E7_snapshot", "A10_E8_queue",
              "A14_mutations", "A15_convergence"):
        check(a[k].get("pass") is True, f"acceptance {k} pass")
    check(a["A5_E3_accuracy"]["pass_l2_linear"] is True, "A5 L2/linear pass")
    check(a["A5_E3_accuracy"]["pass_energy_bounded"] is False, "A5 energy clause recorded FAIL")
    check(a["A13_E10_adverse"]["pass_fallback"] is True, "A13 E10 fallback pass")
    check(a["A12_useful_gain"]["E2_adaptive"]["speedup_vs_fixed_fine"] < 1.0, "E2 adaptive negative recorded")
    check(a["A12_useful_gain"]["E10_churn_no_fallback"]["adaptive_slower"] is True, "E10 churn negative recorded")
    # CSV rows and validity
    with open(os.path.join(BASE, "BENCHMARKS.csv"), encoding="utf-8") as f:
        lines = [l for l in f if l.strip()]
    check(len(lines) == 1 + len(b["results"]), "BENCHMARKS.csv rows == 1 + result rows")
    for name in ("OPEN-BLOCKERS.json", "manifest.json"):
        try:
            json.load(open(os.path.join(BASE, name), encoding="utf-8"))
            check(True, f"{name} parses")
        except Exception as e:
            check(False, f"{name} parse: {e}")
    with open(os.path.join(BASE, "manifest.json"), encoding="utf-8") as f:
        m = json.load(f)
    check(m["production_source_modified"] is False, "manifest declares production unchanged")
    bad = []
    for ent in m["files"]:
        p = os.path.join(BASE, ent["path"])
        if not os.path.isfile(p) or sha256(p) != ent["sha256"]:
            bad.append(ent["path"])
    check(not bad, f"manifest file hashes match ({len(m['files'])} files)" + ("" if not bad else f" bad={bad}"))
    try:
        wt = os.path.abspath(os.path.join(BASE, "..", "..", "..", ".."))
        out = subprocess.run(["git", "-C", wt, "diff", "--name-only", "edf378e7", "--", "Game/Source"],
                             capture_output=True, text=True)
        check(out.returncode == 0 and out.stdout.strip() == "", "production Game/Source tree unchanged vs base")
    except Exception as e:
        check(False, f"git diff check failed: {e}")
    print("RESULT:", "PASS" if not FAILS else f"FAIL ({len(FAILS)}): {FAILS}")
    return 0 if not FAILS else 1

if __name__ == "__main__":
    sys.exit(main())
