#!/usr/bin/env python3
"""Self-check for SIMULATION-OPTIMIZATION-RD-2 package (not independent review)."""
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
    required = ["REPORT.md", "REPORT-RU.md", "BASELINE.md", "ALGORITHM-MATRIX.md",
                "REFERENCE-MAP.md", "BENCHMARKS.json", "BENCHMARKS.csv",
                "PHYSICAL-CONTRACTS.md", "CROSS-SYSTEM-PROFILE.md",
                "OPEN-BLOCKERS.json", "INTEGRATION-HANDOFF.md", "manifest.json",
                "REPRODUCE.md"]
    for name in required:
        check(os.path.isfile(os.path.join(BASE, name)), f"deliverable {name}")

    with open(os.path.join(BASE, "BENCHMARKS.json"), encoding="utf-8") as f:
        b = json.load(f)
    g = b["golden_brute_parity"]
    check(g["density_fields_bitwise"] is True, "golden density bitwise")
    check(g["forces_fields_bitwise"] is True, "golden forces bitwise")
    check(all(r["parity"] for grp in b["static_layouts"].values() for r in grp.values()), "all static layout parities true")
    check(all(r["parity"] for grp in b["dynamic_scenarios"].values() for r in grp.values()), "all dynamic scenario parities true")
    ms = b["mutation_summary"]
    check(ms["total_mutants"] == 14 and ms["detected"] == 14 and ms["all_detected"], "14/14 mutations detected")
    check(ms["controls_pass"] and ms["control_count"] == 2, "2 unmutated controls pass")
    raw_b = os.path.join(BASE, "evidence", "sph-opt-raw.ndjson")
    raw_m = os.path.join(BASE, "evidence", "sph-mutations-raw.ndjson")
    check(sha256(raw_b) == b["raw_files"]["bench_ndjson_sha256"], "raw bench hash matches BENCHMARKS.json")
    check(sha256(raw_m) == b["raw_files"]["mutations_ndjson_sha256"], "raw mutation hash matches BENCHMARKS.json")
    # JSON validity
    for name in ("OPEN-BLOCKERS.json", "manifest.json"):
        try:
            json.load(open(os.path.join(BASE, name), encoding="utf-8"))
            check(True, f"{name} parses")
        except Exception as e:
            check(False, f"{name} parse: {e}")
    # Manifest hashes (manifest excludes itself)
    with open(os.path.join(BASE, "manifest.json"), encoding="utf-8") as f:
        m = json.load(f)
    check(m["production_source_modified"] is False, "manifest declares production unchanged")
    bad = []
    for ent in m["files"]:
        p = os.path.join(BASE, ent["path"])
        if not os.path.isfile(p) or sha256(p) != ent["sha256"]:
            bad.append(ent["path"])
    check(not bad, f"manifest file hashes match ({len(m['files'])} files)" + ("" if not bad else f" bad={bad}"))
    # CSV header/rows match raw NDJSON result rows (layout + dynamic)
    with open(raw_b, encoding="utf-8") as f:
        raw_rows = [json.loads(x) for x in f if x.strip()]
    data_rows = sum(1 for r in raw_rows if r.get("type") in ("layout", "dynamic"))
    with open(os.path.join(BASE, "BENCHMARKS.csv"), encoding="utf-8") as f:
        lines = [l for l in f if l.strip()]
    check(len(lines) == 1 + data_rows, f"BENCHMARKS.csv rows == 1 + {data_rows} raw result rows")
    check(all(r["control_pass"] for r in b["mutations"] if r.get("is_control")), "mutation controls all pass")
    check(all(r["detected"] for r in b["mutations"] if not r.get("is_control")), "all mutants detected")
    # Production source untouched relative to base commit in this worktree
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
