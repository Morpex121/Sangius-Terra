"""Gate A: reproduce RD1/RD2 baseline in an isolated temp worktree; keep timing diffs separate."""
from __future__ import annotations
import json, math, shutil, subprocess, sys, tempfile, time
from pathlib import Path

RD1_MAN = "f9d4885e6f6010cd467822e34b68e040c920bd8d"
RD2_MAN = "cd4ef79000e6faf0c218873d0d374866a318cf06"
PKG = Path(__file__).resolve().parents[1]
REPO = Path(__file__).resolve().parents[4]
RD1_REL = "Game/docs/STRUCTURAL-MATTER-RD-1"
RD2_REL = "Game/docs/STRUCTURAL-MATTER-RD-2"
SKIP_KEYS = {"wall_s", "wall_ms", "timing_ms", "p50_ms", "p95_ms", "p50", "p95",
             "fresh_wall_s", "hybrid_wall_ms", "fine_wall_ms", "solve_s",
             "wall_ms_total_50_cycles", "wall_ms_per_cycle", "min_ms", "max_ms",
             "warmup_ms", "speedup_p50", "speedup_p95", "per_event_us",
             "peak_traced_mb", "rss_mb", "cost_phys_per_wall", "phys_per_wall",
             "wall_ms_total", "total_wall_s", "gate_wall_s", "wall_s_total"}


def is_timing_key(k):
    return (k in SKIP_KEYS or k.endswith("_wall_s") or k.endswith("_wall_ms") or
            k.endswith("_ms") or k.endswith("_us") or k.endswith("_mb"))


def compare(a, b, path=""):
    det = []; tim = []
    if isinstance(a, dict) and isinstance(b, dict):
        for k in sorted(set(a) | set(b)):
            if is_timing_key(k):
                tim.append((path + "/" + k, a.get(k), b.get(k)))
                continue
            if k not in a or k not in b:
                det.append((path + "/" + k, "missing", k in a, k in b)); continue
            d, t = compare(a[k], b[k], path + "/" + k)
            det += d; tim += t
    elif isinstance(a, list) and isinstance(b, list):
        if len(a) != len(b):
            det.append((path, "len", len(a), len(b)))
        for i, (x, y) in enumerate(zip(a, b)):
            d, t = compare(x, y, f"{path}[{i}]")
            det += d; tim += t
    elif isinstance(a, (int, float)) and isinstance(b, (int, float)) and \
            not isinstance(a, bool) and not isinstance(b, bool):
        if not math.isclose(float(a), float(b), rel_tol=1e-9, abs_tol=1e-12):
            det.append((path, "num", a, b))
    else:
        if a != b:
            det.append((path, "val", a, b))
    return det, tim


def run(cmd, cwd, log_path):
    t0 = time.perf_counter()
    p = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    wall = time.perf_counter() - t0
    log_path.write_text((p.stdout or "") + "\n---STDERR---\n" + (p.stderr or ""),
                        encoding="utf-8")
    return {"cmd": " ".join(cmd), "exit_code": p.returncode, "wall_s": wall}


def main():
    outdir = PKG / "results"
    logdir = outdir / "logs"
    logdir.mkdir(parents=True, exist_ok=True)
    td = tempfile.mkdtemp(prefix="sms-rem-baseline-")
    wt = Path(td) / "wt"
    res = {"schema": "sms-remediation-baseline.v1"}
    try:
        subprocess.run(["git", "-C", str(REPO), "worktree", "add", "--no-checkout",
                        "--detach", str(wt), RD2_MAN], check=True, capture_output=True)
        for s in [RD1_REL, RD2_REL, "Game/docs/data"]:
            subprocess.run(["git", "-C", str(wt), "sparse-checkout", "add", s],
                           capture_output=True)
        subprocess.run(["git", "-C", str(wt), "checkout"], check=True, capture_output=True)
        rd2 = wt / RD2_REL; rd1 = wt / RD1_REL
        res["rd2"] = []
        res["rd2"].append(run([sys.executable, "tools/reproduce_rd1.py"], rd2,
                              logdir / "A_rd2_reproduce_rd1.log"))
        fresh_rd1_repro = json.loads((rd2 / "results/rd1_reproduction.json").read_text(encoding="utf-8"))
        res["rd2_reproduce_rd1_status"] = {k: v.get("status") for k, v in fresh_rd1_repro["checks"].items()}
        res["rd2"].append(run([sys.executable, "tools/run_all.py"], rd2,
                              logdir / "A_rd2_run_all.log"))
        res["rd2"].append(run([sys.executable, "tests/test_rd2.py"], rd2,
                              logdir / "A_rd2_tests.log"))
        fresh2 = json.loads((rd2 / "results/all_results.json").read_text(encoding="utf-8"))
        fresh2m = json.loads((rd2 / "results/mutations_rd2.json").read_text(encoding="utf-8"))
        # RD1 must run after RD2 reproduce_rd1 consumed baseline
        res["rd1"] = []
        res["rd1"].append(run([sys.executable, "tools/run_all.py"], rd1,
                              logdir / "A_rd1_run_all.log"))
        res["rd1"].append(run([sys.executable, "tests/test_oracles.py"], rd1,
                              logdir / "A_rd1_tests.log"))
        fresh1 = json.loads((rd1 / "results/all_results.json").read_text(encoding="utf-8"))
        fresh1m = json.loads((rd1 / "results/mutations.json").read_text(encoding="utf-8"))
        base1 = json.loads(subprocess.check_output(
            ["git", "-C", str(REPO), "show", f"{RD1_MAN}:{RD1_REL}/results/all_results.json"]))
        base2 = json.loads(subprocess.check_output(
            ["git", "-C", str(REPO), "show", f"{RD2_MAN}:{RD2_REL}/results/all_results.json"]))
        d1, t1 = compare(base1, fresh1, "RD1")
        d2, t2 = compare(base2, fresh2, "RD2")
        res["rd1_deterministic_diffs"] = d1
        res["rd1_timing_diffs"] = t1
        res["rd2_deterministic_diffs"] = d2
        res["rd2_timing_diffs"] = t2
        res["rd1_mutations_match"] = all(fresh1m[k]["status"] == v["status"] for k, v in
                                         json.loads(subprocess.check_output(
                                             ["git", "-C", str(REPO), "show",
                                              f"{RD1_MAN}:{RD1_REL}/results/mutations.json"])).items())
        res["rd2_mutations_match"] = all(fresh2m[k]["status"] == v["status"] for k, v in
                                         json.loads(subprocess.check_output(
                                             ["git", "-C", str(REPO), "show",
                                              f"{RD2_MAN}:{RD2_REL}/results/mutations_rd2.json"])).items())
        res["status"] = "PASS" if not d1 and not d2 and res["rd1_mutations_match"] and \
            res["rd2_mutations_match"] and all(x["exit_code"] == 0 for x in res["rd1"] + res["rd2"]) \
            else "FAIL"
        res["deterministic_diff_count"] = {"rd1": len(d1), "rd2": len(d2)}
        res["timing_diff_count"] = {"rd1": len(t1), "rd2": len(t2)}
        (outdir / "A_baseline_reproduction.json").write_text(
            json.dumps(res, indent=1, default=str), encoding="utf-8")
        print("baseline", res["status"], "det diffs", len(d1), len(d2),
              "timing diffs", len(t1), len(t2))
    finally:
        subprocess.run(["git", "-C", str(REPO), "worktree", "remove", "--force", str(wt)],
                       capture_output=True)
        shutil.rmtree(td, ignore_errors=True)


if __name__ == "__main__":
    main()
