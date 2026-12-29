#!/usr/bin/env python3
"""OPUS-INDEPENDENT-RD-1 · test suite for all prototypes.

Run:  python3 -B TESTS/test_opus.py
Writes RESULTS/summary.json.  Deterministic, offline, no UE, no GPU.
"""
from __future__ import annotations

import importlib.util
import json
import math
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PROTO = ROOT / "PROTOTYPES"
RES = ROOT / "RESULTS"
RES.mkdir(exist_ok=True)


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


CONS = load("conservation", PROTO / "conservation" / "conservation.py")
THERMO = load("thermo_cycle", PROTO / "thermo" / "thermo_cycle.py")
EM = load("em_minimal", PROTO / "em" / "em_minimal.py")
ACT = load("activity", PROTO / "adaptivity" / "activity.py")

SPH_BIN = PROTO / "sph_boundary" / "sph_boundary"
SPH_DIR = PROTO / "sph_boundary"


def _ensure_sph_binary():
    """Build the patched SPH port on first use (g++ is part of the lab image)."""
    if SPH_BIN.exists():
        return
    src = SPH_DIR / "sph_boundary.cpp"
    subprocess.run(["g++", "-std=c++17", "-O2", "-ffp-contract=off", "-fno-fast-math",
                    str(src), "-o", str(SPH_BIN)], check=True, capture_output=True, text=True)


def sph(case, mode, frames=None, extra=()):
    c = dict(case)
    if frames:
        c["frames"] = frames
    cp = RES / "_t_case.json"
    op = RES / "_t_out.json"
    cp.write_text(json.dumps(c), encoding="utf-8")
    cmd = [str(SPH_BIN), "--case", str(cp), "--mode", mode, "--out", str(op), *map(str, extra)]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
    if p.returncode != 0:
        raise RuntimeError(p.stderr[-400:])
    d = json.loads(op.read_text(encoding="utf-8"))
    cp.unlink(missing_ok=True)
    op.unlink(missing_ok=True)
    return d


STD = {"side": 8, "dx_cm": 2, "basin_cm": [[-100, -100, 0], [100, 100, 100]],
       "volume_kg": 4000, "frames": 600, "seed": 11, "micro_cm_s": 1}
DEEP = dict(STD, basin_cm=[[-60, -60, 0], [60, 60, 80]])

results = {}
checks = []


def check(name, ok, detail=""):
    checks.append({"name": name, "ok": bool(ok), "detail": detail})
    return bool(ok)


# ---------------------------------------------------------------- conservation
def test_conservation():
    demo = CONS.demo()
    results["conservation"] = demo
    check("conservation/exact_operator", max(demo["correct"].values()) < 1e-12,
          json.dumps(demo["correct"]))
    check("conservation/naive_loses_angular", demo["naive_weight_split"]["angular"] > 1e-4,
          f"angular rel err {demo['naive_weight_split']['angular']:.3e}")
    check("conservation/double_charge_detected", demo["fracturegc_double_charge"]["charge"] > 0.4,
          f"charge rel err {demo['fracturegc_double_charge']['charge']:.3f}")

    # random partitions must stay exact
    import random
    rnd = random.Random(20261229)
    worst = 0.0
    for _ in range(40):
        pts = [(rnd.uniform(0.5, 2.0) / 27, [rnd.uniform(-1, 1), rnd.uniform(-1, 1), rnd.uniform(-1, 1)])
               for _ in range(27)]
        body = CONS.body_from_points(pts, [rnd.uniform(-2, 2) for _ in range(3)],
                                     [rnd.uniform(-2, 2) for _ in range(3)],
                                     rnd.uniform(-5, 5), rnd.uniform(0, 5000))
        k = rnd.randint(2, 4)
        groups = [[] for _ in range(k)]
        for p in pts:
            groups[rnd.randrange(k)].append(p)
        kids = []
        for g in groups:
            m = sum(x[0] for x in g)
            c = [sum(x[0] * x[1][i] for x in g) / m for i in range(3)]
            rel = [(x[0], [x[1][i] - c[i] for i in range(3)]) for x in g]
            kids.append({"weight": m / body.mass, "pos": c, "inertia": CONS.inertia_tensor(rel)})
        rep = CONS.report(body, CONS.partition_stochastic(body, kids))
        worst = max(worst, max(rep.values()))
    results["conservation_random_worst_rel_err"] = worst
    check("conservation/random_partitions", worst < 1e-12, f"worst {worst:.3e}")


# ---------------------------------------------------------------- thermo
def test_thermo():
    out = THERMO.run_cycle()
    results["thermo"] = {k: out[k] for k in ("ledger", "Q_in", "Q_out", "W_out", "W_in", "efficiency", "closed")}
    check("thermo/closed_cycle", out["closed"])
    check("thermo/ledger_closes", out["ledger"]["rel_residual"] < 1e-8,
          f"rel {out['ledger']['rel_residual']:.3e}")
    T_hot = max(s["T"] for s in out["states"])
    T_cold = min(s["T"] for s in out["states"])
    carnot = 1.0 - T_cold / T_hot
    results["thermo"]["carnot_bound"] = carnot
    results["thermo"]["T_hot"] = T_hot
    results["thermo"]["T_cold"] = T_cold
    check("thermo/efficiency_below_carnot", out["efficiency"] <= carnot + 1e-12,
          f"eta={out['efficiency']:.4f} carnot={carnot:.4f}")


# ---------------------------------------------------------------- em
def test_em():
    a = EM.check_coulomb_antisymmetry()
    b = EM.check_magnetic_imbalance()
    c = EM.check_darwin_identity()
    j = EM.joule_ledger(10.0, 2.0, 0.001)
    results["em"] = {"coulomb": a, "magnetic": b, "darwin": c, "joule": j}
    check("em/coulomb_antisymmetric", a["imbalance"] == 0.0)
    check("em/magnetic_not_antisymmetric", b["magnetic_pair_imbalance"] > 0.0,
          f"imbalance {b['magnetic_pair_imbalance']:.1f} vs force {b['magnetic_force_scale']:.1f}")
    check("em/field_momentum_same_order", c["darwin_total_drift"] > 0.0 and
          c["darwin_total_drift"] < 10 * max(c["kinetic_only_drift"], 1e-300),
          f"darwin {c['darwin_total_drift']:.3e} kinetic {c['kinetic_only_drift']:.3e}")
    check("em/joule_ledger", abs(j["Q_J"] - j["expected_J"]) / j["expected_J"] < 1e-12)
    # magnetic force does no work
    import random
    rnd = random.Random(7)
    maxwork = 0.0
    for _ in range(100):
        v = [rnd.uniform(-1, 1) for _ in range(3)]
        B = [rnd.uniform(-1, 1) for _ in range(3)]
        f = EM.lorentz_magnetic(rnd.uniform(-2, 2), v, B)
        maxwork = max(maxwork, abs(EM.dot(v, f)))
    results["em"]["magnetic_max_work"] = maxwork
    check("em/magnetic_does_no_work", maxwork < 1e-12, f"max v.f = {maxwork:.3e}")


# ---------------------------------------------------------------- adaptivity
def test_adaptivity():
    out = ACT.self_test()
    results["adaptivity"] = out
    check("adaptivity/loose_budget_ok", out["loose_budget"]["within_budget"])
    check("adaptivity/infeasible_reported", out["tight_budget"]["within_budget"] is False,
          "budget below minimum cost must be reported, not hidden")
    # determinism
    a = ACT.schedule([ACT.Region("a", 0.3, 0), ACT.Region("b", 0.01, 0)], 10.0, 1 / 60)
    b = ACT.schedule([ACT.Region("a", 0.3, 0), ACT.Region("b", 0.01, 0)], 10.0, 1 / 60)
    check("adaptivity/deterministic", a == b)
    # fast region must be refined when it cannot be resolved at level 0
    fast = ACT.schedule([ACT.Region("spray", 0.001, 0)], 1000.0, 1 / 60)
    results["adaptivity"]["fast_refined_level"] = fast["levels"]["spray"]
    check("adaptivity/fast_region_refined", fast["levels"]["spray"] > 0,
          f"level {fast['levels']['spray']}")


# ---------------------------------------------------------------- sph
def test_sph():
    _ensure_sph_binary()
    out = {}
    # reproduce CL-001 evidence
    base = sph(STD, "baseline")
    fix = sph(STD, "fix")
    wdx = sph(STD, "wall_dx")
    out["cl001_reproduce"] = {
        "baseline": [base["residual"], base["sleep_to_volume"]],
        "haiku_fix": [fix["residual"], fix["sleep_to_volume"]],
        "opus_wall_dx": [wdx["residual"], wdx["sleep_to_volume"]],
    }
    check("sph/reproduce_cl001_baseline", base["residual"] == 40 and base["sleep_to_volume"] == 472,
          f"{base['residual']}/{base['sleep_to_volume']}")
    check("sph/reproduce_haiku_fix", fix["residual"] == 0 and fix["sleep_to_volume"] == 512)
    check("sph/opus_wall_dx", wdx["residual"] == 0 and wdx["sleep_to_volume"] == 512)

    # horizon: baseline settles without any physics change
    h = {}
    for f in (600, 700, 900):
        d = sph(STD, "baseline", frames=f)
        h[f] = d["residual"]
    out["horizon_baseline_std"] = h
    check("sph/baseline_settles_by_700", h[700] == 0 and h[600] == 40,
          f"{h}")

    # the Haiku fix regresses the deep basin
    db = sph(DEEP, "baseline")
    df = sph(DEEP, "fix")
    dw = sph(DEEP, "wall_dx")
    out["deep_basin"] = {"baseline": db["residual"], "haiku_fix": df["residual"],
                         "opus_wall_dx": dw["residual"]}
    check("sph/deep_basin_fix_regression", df["residual"] > db["residual"],
          f"baseline {db['residual']} -> fix {df['residual']}")
    check("sph/deep_basin_wall_dx", dw["residual"] == 0)

    # slow-mode acceleration reaches rest in the 600-frame horizon in all basins
    slow = {}
    for nm, case in (("std", STD), ("deep", DEEP)):
        d = sph(case, "slowmode")
        slow[nm] = [d["residual"], d["sleep_to_volume"]]
    out["slowmode"] = slow
    check("sph/slowmode_all_basins", all(v[0] == 0 for v in slow.values()), json.dumps(slow))

    results["sph"] = out


def main():
    test_conservation()
    test_thermo()
    test_em()
    test_adaptivity()
    test_sph()
    summary = {
        "campaign": "OPUS-INDEPENDENT-RD-1",
        "checks_total": len(checks),
        "checks_ok": sum(1 for c in checks if c["ok"]),
        "checks": checks,
        "results": results,
    }
    (RES / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=1), encoding="utf-8")
    for c in checks:
        print(("PASS " if c["ok"] else "FAIL ") + c["name"] + ((" | " + c["detail"]) if c["detail"] else ""))
    print(f"\n{summary['checks_ok']}/{summary['checks_total']} checks passed")
    return 0 if summary["checks_ok"] == summary["checks_total"] else 1


if __name__ == "__main__":
    sys.exit(main())
