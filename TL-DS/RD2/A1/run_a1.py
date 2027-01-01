#!/usr/bin/env python3
"""TL-RD-A1 runner: builds, runs matrix, mutants, benchmark, writes results.json."""
import json, os, subprocess, sys, time, hashlib

ROOT = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(ROOT, "src", "forest_a1.cpp")
BIN = os.path.join(ROOT, "build", "forest_a1")
SEED = 20250101

def sh(cmd, env=None):
    e = dict(os.environ); e.update(env or {})
    p = subprocess.run(cmd, capture_output=True, text=True, env=e)
    return p.returncode, p.stdout, p.stderr

def parse(out):
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("{"):
            return json.loads(line)
    return None

def map_of(out):
    lines = out.splitlines()
    for i, l in enumerate(lines):
        if l.startswith("MAP "):
            return lines[i + 1:]
    return []

def main():
    rc, out, err = sh(["g++", "-std=c++20", "-O2", "-o", BIN, SRC])
    assert rc == 0, err
    cases = []
    # required minimum: strip of 32 trees, 2 moisture modes, 3 wind directions, same seed
    for wm in (1, 0, -1):
        for m in (0.0, 0.6):
            cases.append({"label": f"wind{wm}_moist{m}", "args": [
                "--wind", "0.8", "--wind-mode", str(wm), "--moisture", str(m),
                "--seed", str(SEED), "--label", f"wind{wm}_moist{m}"]})
    # control: old rules
    cases.append({"label": "control_old_rules", "args": ["--control", "--seed", str(SEED),
                                                          "--label", "control_old_rules"]})
    # wind-strength sweep (dense/sparse divergence probe)
    for w in (0.0, 0.25, 0.5, 0.8):
        cases.append({"label": f"sweep_w{w}", "args": [
            "--wind", str(w), "--wind-mode", "1", "--moisture", "0.0",
            "--seed", str(SEED), "--label", f"sweep_w{w}"]})

    results = {"meta": {"mode": "MODEL_ONLY", "base_present": False,
                        "note": "TL-RD-BASE.zip not delivered; standalone reconstruction, no foreign API",
                        "seed": SEED, "tick_budget": 600, "nx": 32, "ny": 8, "trees": 32},
               "cases": [], "mutants": [], "bench": {}, "maps": {}}

    for c in cases:
        rc, out, err = sh([BIN] + c["args"], env={"A1_MAP": "1"})
        r = parse(out)
        r["exit_code"] = rc
        results["cases"].append(r)
        results["maps"][c["label"]] = map_of(out)
        print(json.dumps(r, ensure_ascii=False))

    # mutants: compile on copies, run same inputs, expect divergence from reference
    muts = [("mut_noevap", "tests/mutants/mut_noevap.cpp",
             ["--wind", "0.8", "--wind-mode", "1", "--moisture", "0.6", "--seed", str(SEED)]),
            ("mut_windsign", "tests/mutants/mut_windsign.cpp",
             ["--wind", "0.8", "--wind-mode", "1", "--moisture", "0.0", "--seed", str(SEED)])]
    ref_by_label = {c["label"]: c for c in results["cases"]}
    for name, path, args in muts:
        mb = os.path.join(ROOT, "build", name)
        rc, out, err = sh(["g++", "-std=c++20", "-O2", "-o", mb, os.path.join(ROOT, path)])
        assert rc == 0, err
        rc, out, err = sh([mb] + args + ["--label", name])
        mr = parse(out)
        ref_label = "wind1_moist0.6" if name == "mut_noevap" else "wind1_moist0.0"
        ref = ref_by_label[ref_label]
        diff = {k: (mr[k], ref[k]) for k in ("burned", "last_ignition_tick", "total_visits")
                if mr[k] != ref[k]}
        results["mutants"].append({
            "name": name, "args": args, "expected": "must differ from reference on wet/wind rules",
            "actual": mr, "reference": ref_label, "diff_fields": diff,
            "unit": "ticks/visits/burned cells", "tolerance": "0 (exact equality required for PASS)",
            "verdict": "DETECTED" if diff else "NOT_DETECTED",
            "reason": "mutant removes evaporative loss / flips wind sign; a correct harness must flag it"})
        print("MUTANT", json.dumps(results["mutants"][-1], ensure_ascii=False))

    # benchmark: same inputs, warmup + repeats
    bench_args = ["--wind", "0.8", "--wind-mode", "1", "--moisture", "0.6", "--seed", str(SEED)]
    for _ in range(3):
        sh([BIN] + bench_args)
    reps = []
    for _ in range(7):
        t0 = time.perf_counter()
        sh([BIN] + bench_args)
        reps.append(time.perf_counter() - t0)
    reps.sort()
    results["bench"] = {"args": bench_args, "warmup": 3, "repeats": 7,
                        "median_s": round(reps[len(reps) // 2], 6),
                        "min_s": round(reps[0], 6), "max_s": round(reps[-1], 6),
                        "note": "same host, same inputs, single process, no cross-sandbox comparison"}
    print("BENCH", json.dumps(results["bench"]))

    with open(os.path.join(ROOT, "results.json"), "w") as f:
        json.dump(results, f, indent=1, ensure_ascii=False)
    print("WROTE results.json")

if __name__ == "__main__":
    main()
