#!/usr/bin/env python3
"""CLOUD-LAB-CAMPAIGN-2 · independent SPH boundary verification.

Runs the extended port (SOURCE/sph_verify.cpp) over scenario matrices and writes
RESULTS/sph_verification.json (+ a human summary RESULTS/sph_summary.md).

Everything is deterministic and offline.  Sleep criteria are NOT changed:
micro_cm_s=1, sleep frames 30, sleep energy 50 J (from the CL-001 port).
"""
from __future__ import annotations

import json
import math
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
BIN = HERE / "SOURCE" / "sph_verify"
CASE_DIR = HERE / "RESULTS" / "cases"
OUT = HERE / "RESULTS"
CASE_DIR.mkdir(parents=True, exist_ok=True)

BASE = {"side": 8, "dx_cm": 2, "basin_cm": [[-100, -100, 0], [100, 100, 100]],
        "volume_kg": 4000, "frames": 600, "seed": 11, "micro_cm_s": 1}

BASINS = {
    "std":    [[-100, -100, 0], [100, 100, 100]],
    "deep":   [[-60, -60, 0], [60, 60, 80]],
    "mid":    [[-40, -40, 0], [40, 40, 60]],
    "narrow": [[-30, -30, 0], [30, 30, 80]],
    "shallow": [[-100, -100, 0], [100, 100, 30]],
    "large":  [[-200, -200, 0], [200, 200, 100]],
}


def run(case, mode, extra=(), dump=None):
    """Run one case, return the parsed JSON result."""
    cpath = CASE_DIR / "_case.json"
    opath = CASE_DIR / "_out.json"
    cpath.write_text(json.dumps(case), encoding="utf-8")
    cmd = [str(BIN), "--case", str(cpath), "--mode", mode, "--out", str(opath), *map(str, extra)]
    if dump:
        cmd += ["--dump-pos", str(dump)]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=3600)
    if p.returncode != 0:
        raise RuntimeError(f"sph_verify failed: {p.stderr[-400:]}")
    d = json.loads(opath.read_text(encoding="utf-8"))
    cpath.unlink(missing_ok=True)
    opath.unlink(missing_ok=True)
    return d


def slim(d):
    keys = ("residual", "sleep_to_volume", "first_sleep_frame", "max_substeps", "max_speed_cm_s",
            "initial_potential_J", "slept_potential_J", "slept_kinetic_J", "residual_potential_J",
            "residual_kinetic_J", "bed_loss_J", "wall_loss_J", "wall_correction_J", "bed_work_J",
            "analytic_s", "slow_triggers", "sim_time_s", "gravity_x_cm_s2", "body_accel_x",
            "bed_vel_x", "viscosity")
    return {k: d.get(k) for k in keys if k in d}


def audit_ledger(d):
    """Energy closure check of the CL-001 port / extensions.

    initial = slept(kin+pot) + residual(kin+pot) + booked losses - work by bed
    gap > 0 -> energy unaccounted; gap < 0 -> over-booked (ledger books more than existed)
    """
    init = d["initial_potential_J"]
    fin = (d.get("slept_potential_J", 0.0) + d.get("slept_kinetic_J", 0.0)
           + d["residual_potential_J"] + d["residual_kinetic_J"])
    booked = d["bed_loss_J"] + d["wall_loss_J"] + d["wall_correction_J"]
    work = d.get("bed_work_J", 0.0)
    gap = init - (fin + booked - work)
    return {"initial_J": init, "final_J": fin,
            "booked_loss_J": booked, "bed_work_J": work,
            "gap_J": gap,
            "gap_rel": gap / init if init else 0.0,
            "overbooked": gap < 0}


# --------------------------------------------------------------------------- (1) faithful reproduction
def repro():
    out = {}
    std = dict(BASE)
    deep = dict(BASE, basin_cm=BASINS["deep"])
    for name, case in (("std", std), ("deep", deep)):
        for mode in ("baseline", "fix", "wall_dx", "wall_d"):
            d = run(case, mode)
            out[f"{name}|{mode}"] = slim(d)
    # horizon
    hz = {}
    for f in (600, 660, 670, 690, 700, 900):
        d = run(std, "baseline", ["--frames", f])
        hz[f] = d["residual"]
    for f in (600, 610, 615, 900):
        d = run(deep, "baseline", ["--frames", f])
        hz[f"deep:{f}"] = d["residual"]
    out["horizon_baseline"] = hz
    # coefficient / length sweeps
    sw = {}
    for c in (0.5, 1.0, 2.0, 4.0):
        sw[str(c)] = {n: run(dict(BASE, basin_cm=BASINS[n]), "wall_dx", ["--wallc", c])["residual"]
                      for n in ("std", "deep")}
    out["coef_sweep"] = sw
    out["slowmode_std"] = slim(run(std, "slowmode"))
    out["slowmode2_std"] = slim(run(std, "slowmode2"))
    return out


# --------------------------------------------------------------------------- (2) equal physical time
def equal_time():
    out = {}
    for T in (6.0, 8.0, 10.0, 12.0):
        for dt in (1 / 30, 1 / 60, 1 / 120):
            frames = int(round(T / dt))
            for mode in ("baseline", "wall_dx"):
                d = run(BASE, mode, ["--dt", dt, "--frames", frames])
                out[f"T={T}|dt={dt:.5f}|{mode}"] = {
                    "frames": frames, "T_s": T, "residual": d["residual"],
                    "sleep_to_volume": d["sleep_to_volume"],
                    "max_substeps": d["max_substeps"]}
    return out


# --------------------------------------------------------------------------- (3) geometry sweep
def geometry():
    out = {}
    for name, basin in BASINS.items():
        case = dict(BASE, basin_cm=basin)
        for mode in ("baseline", "fix", "wall_dx", "wall_d", "slowmode", "slowmode2"):
            d = run(case, mode)
            out[f"{name}|{mode}"] = {"residual": d["residual"], "sleep": d["sleep_to_volume"]}
    # corner: lattice starts in contact with the +x/+y walls
    corner = dict(BASE, basin_cm=BASINS["std"])
    for mode in ("baseline", "fix", "wall_dx", "wall_d", "slowmode", "slowmode2"):
        d = run(corner, mode, ["--shift-cm", 91])
        out[f"corner|{mode}"] = {"residual": d["residual"], "sleep": d["sleep_to_volume"]}
    return out


# --------------------------------------------------------------------------- (4) boundary conditions
CONDS = {
    "tilt_10": ["--tilt-deg", 10.0],
    "tilt_5": ["--tilt-deg", 5.0],
    "tilt_0.05": ["--tilt-deg", 0.05],
    "force_50": ["--bodyaccel-x", 50.0],
    "force_0.68": ["--bodyaccel-x", 0.68],
    "belt_5": ["--bedvel-x", 5.0],
    "belt_1.2": ["--bedvel-x", 1.2],
}


def conditions():
    out = {}
    for name, extra in CONDS.items():
        for T in (10.0, 20.0):
            frames = int(round(T * 60))
            for mode in ("baseline", "wall_dx", "slowmode", "slowmode2"):
                d = run(BASE, mode, extra + ["--frames", frames])
                out[f"{name}|T={T}|{mode}"] = {
                    "residual": d["residual"], "sleep": d["sleep_to_volume"],
                    "analytic_s": d.get("analytic_s", 0.0), "slow_triggers": d.get("slow_triggers", 0)}
    return out


# --------------------------------------------------------------------------- (5) viscosity + resolution
def viscosity():
    out = {}
    for mu in (0.005, 0.018, 0.05, 0.1):
        for mode in ("baseline", "wall_dx"):
            d = run(BASE, mode, ["--viscosity", mu])
            out[f"mu={mu}|{mode}"] = {"residual": d["residual"], "sleep": d["sleep_to_volume"]}
    return out


def resolution():
    out = {}
    for side in (4, 6, 8, 10):
        case = dict(BASE, side=side)
        for mode in ("baseline", "wall_dx"):
            d = run(case, mode)
            out[f"side={side}|{mode}"] = {"residual": d["residual"], "sleep": d["sleep_to_volume"]}
    return out


# --------------------------------------------------------------------------- (6) ledger audit
def ledger():
    out = {}
    for mode in ("baseline", "wall_dx", "slowmode", "slowmode2"):
        d = run(BASE, mode)
        out[f"std|{mode}"] = audit_ledger(d)
        out[f"std|{mode}"]["raw"] = {k: d.get(k) for k in (
            "initial_potential_J", "slept_potential_J", "slept_kinetic_J", "residual_potential_J",
            "residual_kinetic_J", "bed_loss_J", "wall_loss_J", "wall_correction_J", "bed_work_J")}
    # a controlled single-particle resting check: no loss should be booked
    one = dict(BASE, side=1, basin_cm=BASINS["mid"])
    d = run(one, "baseline")
    out["single_resting_grain"] = audit_ledger(d)
    out["single_resting_grain"]["raw"] = {k: d.get(k) for k in (
        "initial_potential_J", "slept_potential_J", "residual_potential_J", "wall_loss_J",
        "wall_correction_J", "bed_loss_J", "residual_kinetic_J")}
    # moving bed: check bed work accounting
    d = run(BASE, "baseline", ["--bedvel-x", 1.2])
    out["belt_1.2|baseline"] = audit_ledger(d)
    out["belt_1.2|baseline"]["raw"] = {k: d.get(k) for k in (
        "initial_potential_J", "slept_potential_J", "slept_kinetic_J", "residual_potential_J",
        "residual_kinetic_J", "bed_loss_J", "wall_loss_J", "wall_correction_J", "bed_work_J")}
    return out


# --------------------------------------------------------------------------- (7) position fidelity of analytic advance
def positions():
    def load(p):
        d = {}
        for line in p.read_text().splitlines():
            a = line.split()
            d[int(a[0])] = (float(a[1]), float(a[2]), float(a[3]), int(a[4]))
        return d

    def dist(a, b):
        return math.dist(a[:3], b[:3])

    res = {}
    b700 = OUT / "_pos_base700.txt"
    run(BASE, "baseline", ["--frames", 700], dump=b700)
    b = load(b700)
    for name, mode, frames in (("baseline600", "baseline", 600),
                               ("slowmode700", "slowmode", 700),
                               ("slowmode2_700", "slowmode2", 700)):
        p = OUT / f"_pos_{name}.txt"
        run(BASE, mode, ["--frames", frames], dump=p)
        q = load(p)
        common = sorted(set(b) & set(q))
        ds = sorted(dist(b[i], q[i]) for i in common)
        res[name] = {"n": len(common), "mean_disp_cm": sum(ds) / len(ds),
                     "max_disp_cm": ds[-1], "p95_cm": ds[int(0.95 * len(ds))]}
        p.unlink(missing_ok=True)
    b700.unlink(missing_ok=True)
    return res


def main():
    which = sys.argv[1:] or ["repro", "equal_time", "geometry", "conditions", "viscosity",
                             "resolution", "ledger", "positions"]
    res = {}
    existing = OUT / "sph_verification.json"
    if existing.exists() and set(which) != {"repro", "equal_time", "geometry", "conditions",
                                            "viscosity", "resolution", "ledger", "positions"}:
        try:
            res = json.loads(existing.read_text(encoding="utf-8"))
        except Exception:
            res = {}
    fn = {"repro": repro, "equal_time": equal_time, "geometry": geometry, "conditions": conditions,
          "viscosity": viscosity, "resolution": resolution, "ledger": ledger, "positions": positions}
    for w in which:
        print("run:", w, flush=True)
        res[w] = fn[w]()
        # partial flush so that a crash still leaves evidence
        (OUT / "sph_verification.json").write_text(json.dumps(res, indent=1), encoding="utf-8")

    # ---------------- summary markdown
    lines = ["# SPH-VERIFICATION · summary of raw results", ""]
    if "repro" in res:
        r = res["repro"]
        lines += ["## Reproduction of OPUS-INDEPENDENT-RD-1", "",
                  "| case | residual | sleep |", "|---|---|---|"]
        for k, v in r.items():
            if isinstance(v, dict) and "residual" in v:
                lines.append(f"| {k} | {v['residual']} | {v['sleep_to_volume']} |")
        lines += ["", f"horizon baseline: {json.dumps(r['horizon_baseline'])}",
                  f"coef sweep wall_dx: {json.dumps(r['coef_sweep'])}", ""]
    if "equal_time" in res:
        lines += ["## Equal physical time (residual / sleep)", "",
                  "| T s | dt | frames | baseline | wall_dx |", "|---|---|---|---|---|"]
        r = res["equal_time"]
        for T in (6.0, 8.0, 10.0, 12.0):
            for dt in (1 / 30, 1 / 60, 1 / 120):
                b = r[f"T={T}|dt={dt:.5f}|baseline"]
                w = r[f"T={T}|dt={dt:.5f}|wall_dx"]
                lines.append(f"| {T} | {dt:.5f} | {b['frames']} | {b['residual']} | {w['residual']} |")
        lines.append("")
    if "geometry" in res:
        lines += ["## Geometry sweep at 600 frames (10 s): residual", "",
                  "| geometry | baseline | fix(CL-001) | wall_dx | wall_d | slowmode | slowmode2 |",
                  "|---|---|---|---|---|---|---|"]
        g = res["geometry"]
        for geom in list(BASINS) + ["corner"]:
            row = [str(g[f"{geom}|{m}"]["residual"]) for m in
                   ("baseline", "fix", "wall_dx", "wall_d", "slowmode", "slowmode2")]
            lines.append(f"| {geom} | " + " | ".join(row) + " |")
        lines.append("")
    if "conditions" in res:
        lines += ["## Boundary conditions: residual (sleep) at T=10 s and T=20 s", "",
                  "| condition | baseline | wall_dx | slowmode | slowmode2 | (T=20) baseline | slowmode | slowmode2 |",
                  "|---|---|---|---|---|---|---|---|"]
        c = res["conditions"]
        for name in CONDS:
            def v(T, m):
                z = c[f"{name}|T={T}|{m}"]
                return f"{z['residual']} ({z['sleep']})"
            lines.append(f"| {name} | {v(10.0,'baseline')} | {v(10.0,'wall_dx')} | {v(10.0,'slowmode')} | "
                         f"{v(10.0,'slowmode2')} | {v(20.0,'baseline')} | {v(20.0,'slowmode')} | {v(20.0,'slowmode2')} |")
        lines.append("")
    if "viscosity" in res:
        lines += ["## Viscosity sweep (600 frames)", "", "| mu Pa.s | baseline | wall_dx |", "|---|---|---|"]
        v = res["viscosity"]
        for mu in (0.005, 0.018, 0.05, 0.1):
            lines.append(f"| {mu} | {v[f'mu={mu}|baseline']['residual']} | {v[f'mu={mu}|wall_dx']['residual']} |")
        lines.append("")
    if "resolution" in res:
        lines += ["## Resolution sweep (600 frames)", "", "| side | particles | baseline | wall_dx |", "|---|---|---|---|"]
        r = res["resolution"]
        for side in (4, 6, 8, 10):
            lines.append(f"| {side} | {side**3} | {r[f'side={side}|baseline']['residual']} | "
                         f"{r[f'side={side}|wall_dx']['residual']} |")
        lines.append("")
    if "ledger" in res:
        lines += ["## Energy ledger audit", "", "| case | initial J | final J | booked loss J | gap J | gap rel |",
                  "|---|---|---|---|---|---|"]
        for k, v in res["ledger"].items():
            lines.append(f"| {k} | {v['initial_J']:.5f} | {v['final_J']:.5f} | {v['booked_loss_J']:.5f} | "
                         f"{v['gap_J']:.5f} | {v['gap_rel']:.3%} |")
        lines.append("")
    if "positions" in res:
        lines += ["## Final-position fidelity vs baseline at 700 frames", "",
                  "| run | mean disp cm | p95 cm | max disp cm |", "|---|---|---|---|"]
        for k, v in res["positions"].items():
            lines.append(f"| {k} | {v['mean_disp_cm']:.3f} | {v['p95_cm']:.3f} | {v['max_disp_cm']:.3f} |")
        lines.append("")
    (OUT / "sph_summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("done ->", OUT / "sph_verification.json")


if __name__ == "__main__":
    main()
