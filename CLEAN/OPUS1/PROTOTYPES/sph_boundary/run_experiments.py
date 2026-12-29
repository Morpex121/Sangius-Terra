#!/usr/bin/env python3
"""OPUS-INDEPENDENT-RD-1 · SPH boundary experiments.

Runs the patched port (sph_boundary.cpp) over scenarios and models and writes
RESULTS/sph_boundary.json.  Everything here is deterministic and offline.

Models
  baseline : bed-only depth-averaged laminar sink (production behaviour)
  fix      : Haiku CL-001 candidate -- wall tangential sink with the SAME
             depth-based factor exp(-3*nu*dt/H^2)
  wall_dx  : OPUS model A -- wall-normal cell closure exp(-C*nu*dt/L^2)
  wall_d    : OPUS model B -- wall-distance closure exp(-C*nu*dt/d^2)
"""
from __future__ import annotations

import json
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
BIN = HERE / "sph_boundary"
OUT = HERE.parents[1] / "RESULTS"
OUT.mkdir(exist_ok=True)

SCEN = {
    "std": {"side": 8, "dx_cm": 2, "basin_cm": [[-100, -100, 0], [100, 100, 100]],
            "volume_kg": 4000, "frames": 600, "seed": 11, "micro_cm_s": 1},
    "deep": {"side": 8, "dx_cm": 2, "basin_cm": [[-60, -60, 0], [60, 60, 80]],
             "volume_kg": 4000, "frames": 600, "seed": 11, "micro_cm_s": 1},
    "mid": {"side": 8, "dx_cm": 2, "basin_cm": [[-40, -40, 0], [40, 40, 60]],
            "volume_kg": 4000, "frames": 600, "seed": 11, "micro_cm_s": 1},
}


def run(case: dict, mode: str, extra=()):
    cpath = OUT / "_case_tmp.json"
    opath = OUT / "_out_tmp.json"
    cpath.write_text(json.dumps(case), encoding="utf-8")
    cmd = [str(BIN), "--case", str(cpath), "--mode", mode, "--out", str(opath), *map(str, extra)]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
    if p.returncode != 0:
        raise RuntimeError(p.stderr[-500:])
    d = json.loads(opath.read_text(encoding="utf-8"))
    cpath.unlink(missing_ok=True)
    opath.unlink(missing_ok=True)
    return d


def slim(d):
    keys = ("residual", "sleep_to_volume", "first_sleep_frame", "max_substeps", "max_speed_cm_s",
            "sleep_mass_kg", "bed_loss_J", "wall_loss_J", "wall_correction_J",
            "residual_kinetic_J", "residual_potential_J", "initial_potential_J")
    out = {k: d[k] for k in keys if k in d}
    out["bed_impulse_Ns"] = d.get("bed_impulse_Ns")
    out["wall_impulse_Ns"] = d.get("wall_impulse_Ns")
    out["residual_momentum_Ns"] = d.get("residual_momentum_Ns")
    out["residual_reasons"] = d.get("residual_reasons")
    return out


def main():
    res = {}

    # 1. horizon sweep, baseline (is the 40 a horizon artefact?)
    hz = []
    for f in (300, 600, 900, 1200, 1500):
        c = dict(SCEN["std"]); c["frames"] = f
        d = run(c, "baseline")
        hz.append({"frames": f, "residual": d["residual"], "sleep_to_volume": d["sleep_to_volume"]})
    res["horizon_baseline_std"] = hz

    hz2 = []
    for f in (300, 600, 900, 1200):
        c = dict(SCEN["deep"]); c["frames"] = f
        d = run(c, "baseline")
        hz2.append({"frames": f, "residual": d["residual"], "sleep_to_volume": d["sleep_to_volume"]})
    res["horizon_baseline_deep"] = hz2

    # 2. model x basin matrix
    mat = {}
    for name, sc in SCEN.items():
        for mode in ("baseline", "fix", "wall_dx", "wall_d"):
            d = run(sc, mode)
            mat[f"{name}|{mode}"] = slim(d)
    res["models_x_basins"] = mat

    # 3. coefficient sweep of the OPUS closure
    coef = []
    for cval in (0.5, 1.0, 2.0, 4.0, 8.0):
        row = {"C": cval}
        for name in ("std", "deep"):
            d = run(SCEN[name], "wall_dx", ["--wallc", cval])
            row[name] = d["residual"]
        coef.append(row)
    res["coefficient_sweep_wall_dx"] = coef

    # 4. length-scale sweep (wall-normal cell length)
    ls = []
    for lval in (0.01, 0.02, 0.04):
        row = {"L_m": lval}
        for name in ("std", "deep"):
            d = run(SCEN[name], "wall_dx", ["--wallc", 2.0, "--walll", lval])
            row[name] = d["residual"]
        ls.append(row)
    res["length_sweep_wall_dx"] = ls

    # 5. time-step independence
    dts = []
    for dt in (1 / 30, 1 / 60, 1 / 120):
        row = {"dt_s": dt}
        for mode in ("baseline", "fix", "wall_dx"):
            c = dict(SCEN["std"])
            d = run(c, mode, ["--dt", dt])
            row[mode] = {"residual": d["residual"], "sleep_to_volume": d["sleep_to_volume"],
                         "max_substeps": d["max_substeps"]}
        dts.append(row)
    res["dt_independence"] = dts

    # 6. resolution independence (side sweep, dx fixed)
    rs = []
    for side in (4, 6, 8):
        row = {"side": side, "particles": side ** 3}
        for mode in ("baseline", "fix", "wall_dx"):
            c = dict(SCEN["std"]); c["side"] = side
            d = run(c, mode)
            row[mode] = {"residual": d["residual"], "sleep_to_volume": d["sleep_to_volume"]}
        rs.append(row)
    res["resolution_sweep"] = rs

    # 7. ledger closure for the std basin at 600 frames
    led = {}
    for mode in ("baseline", "fix", "wall_dx", "wall_d"):
        d = run(SCEN["std"], mode)
        imp = d.get("bed_impulse_Ns", [0, 0, 0])
        wimp = d.get("wall_impulse_Ns", [0, 0, 0])
        led[mode] = {
            "initial_potential_J": d["initial_potential_J"],
            "bed_loss_J": d["bed_loss_J"],
            "wall_loss_J": d["wall_loss_J"],
            "wall_correction_J": d["wall_correction_J"],
            "sleep_loss_J": d.get("sleep_loss_J", 0.0),
            "residual_kinetic_J": d["residual_kinetic_J"],
            "residual_potential_J": d["residual_potential_J"],
            "bed_impulse_Ns": imp,
            "wall_impulse_Ns": wimp,
            "residual_momentum_Ns": d.get("residual_momentum_Ns"),
        }
    res["ledger_std_600"] = led

    (OUT / "sph_boundary.json").write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps({k: v for k, v in res.items() if k in ("horizon_baseline_std", "coefficient_sweep_wall_dx",
                                                              "length_sweep_wall_dx")}, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
