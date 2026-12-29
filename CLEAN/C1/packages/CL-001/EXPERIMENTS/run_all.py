#!/usr/bin/env python3
"""CL-001 experiments -> RESULTS/*.json (deterministic, stdlib only).

Run from the package root:  python3 -B EXPERIMENTS/run_all.py
"""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from datetime import datetime, timezone
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
SRC = PKG / "SOURCE"
RES = PKG / "RESULTS"
CASE = SRC / "case.json"
CACHE = Path(os.environ.get("CL001_CACHE", tempfile.gettempdir()))


def now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def build() -> Path:
    h = hashlib.sha256((SRC / "sph_core_port.cpp").read_bytes()).hexdigest()[:16]
    out = CACHE / f"cl001_exp_port_{h}"
    if not out.exists():
        subprocess.run(["g++", "-std=c++17", "-O2", "-ffp-contract=off", "-fno-fast-math",
                        str(SRC / "sph_core_port.cpp"), "-o", str(out)], check=True)
    return out


BIN = build()


def run(case: dict, mode: str = "fix", extra: list[str] | None = None, trace: Path | None = None) -> tuple[dict, float]:
    with tempfile.TemporaryDirectory() as td:
        cp = Path(td) / "case.json"
        cp.write_text(json.dumps(case), encoding="utf-8")
        outp = Path(td) / "out.json"
        cmd = [str(BIN), "--case", str(cp), "--mode", mode, "--out", str(outp)]
        if trace is not None:
            cmd += ["--trace", str(trace)]
        if extra:
            cmd += extra
        t0 = time.perf_counter()
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
        dt = time.perf_counter() - t0
        assert p.returncode == 0, p.stderr
        return json.loads(outp.read_text(encoding="utf-8")), dt


def write(name: str, obj) -> None:
    RES.mkdir(parents=True, exist_ok=True)
    (RES / name).write_text(json.dumps(obj, ensure_ascii=False, indent=1), encoding="utf-8")


def main() -> int:
    RES.mkdir(parents=True, exist_ok=True)
    sample = json.loads(CASE.read_text(encoding="utf-8"))

    # 1. reproduction of the UE evidence and the fix
    b, tb = run(sample, "baseline", trace=RES / "trace-baseline.csv")
    f, tf = run(sample, "fix", trace=RES / "trace-fix.csv")
    keys = ("residual", "sleep_to_volume", "sleep_mass_kg", "volume_mass_kg", "first_sleep_frame",
            "max_substeps", "max_speed_cm_s", "peak_pressure_Pa", "peak_density_kg_m3",
            "bed_impulse_Ns", "wall_impulse_Ns", "bed_loss_J", "wall_loss_J", "initial_potential_J",
            "residual_momentum_Ns", "residual_kinetic_J", "refusals", "residual_reasons")
    write("reproduce.json", {
        "generated_utc": now(),
        "case": sample,
        "ue_evidence": {"test": "Game.Water.SphSleepFullPath", "active_grains": 40, "of": 512,
                        "first_sleep_frame": 78, "max_substeps": 7, "peak_speed_cm_s": 150.004,
                        "returned_mass_kg": 3.776},
        "baseline": {k: b[k] for k in keys},
        "fix": {k: f[k] for k in keys},
        "seconds": {"baseline": round(tb, 3), "fix": round(tf, 3)},
        "trace_files": ["RESULTS/trace-baseline.csv", "RESULTS/trace-fix.csv"],
    })
    print("reproduce: baseline", b["residual"], b["sleep_to_volume"], "| fix", f["residual"], f["sleep_to_volume"])

    # 2. invariants
    inv = {
        "generated_utc": now(),
        "mass": {
            "initial_particles_kg": b["mass_start_kg"], "sleep_mass_kg": f["sleep_mass_kg"],
            "volume_initial_kg": 4000.0, "volume_final_kg": f["volume_mass_kg"],
            "ledger_residual_kg": f["volume_mass_kg"] - (4000.0 + f["sleep_mass_kg"]),
            "tolerance_kg": 1e-6, "ok": abs(f["volume_mass_kg"] - (4000.0 + f["sleep_mass_kg"])) <= 1e-6,
            "expected_sleep_mass_kg": 512 * 0.008,
        },
        "momentum": {
            "residual_momentum_Ns": f["residual_momentum_Ns"],
            "wall_impulse_Ns": f["wall_impulse_Ns"], "bed_impulse_Ns": f["bed_impulse_Ns"],
            "symmetry_ok": abs(f["wall_impulse_Ns"][0]) < 1e-4 and abs(f["wall_impulse_Ns"][1]) < 1e-4,
        },
        "energy": {
            "initial_potential_J": f["initial_potential_J"],
            "bed_loss_J": f["bed_loss_J"], "wall_loss_J": f["wall_loss_J"], "sleep_loss_J": f["sleep_loss_J"],
            "dissipated_J": f["bed_loss_J"] + f["wall_loss_J"] + f["sleep_loss_J"],
            "final_potential_floor_J": 512 * 0.008 * 9.8 * 0.02,
            "ledger_gap_J": (f["bed_loss_J"] + f["wall_loss_J"] + f["sleep_loss_J"])
                            - (f["initial_potential_J"] - 512 * 0.008 * 9.8 * 0.02),
            "note": "ledger gap (potential energy of grains at sleep) is reported, not hidden; see LIMITATIONS.md",
        },
    }
    write("invariants.json", inv)
    print("invariants: mass ok", inv["mass"]["ok"], "gap_J", round(inv["energy"]["ledger_gap_J"], 5))

    # 3. particle-order independence
    order = []
    for seed in (1, 2, 3, 5, 8, 13):
        d, _ = run(sample, "fix", ["--shuffle", str(seed)])
        order.append({"seed": seed, "residual": d["residual"], "sleep_to_volume": d["sleep_to_volume"],
                      "sleep_mass_kg": d["sleep_mass_kg"], "first_sleep_frame": d["first_sleep_frame"]})
    write("order-independence.json", {"generated_utc": now(), "runs": order,
                                      "all_ok": all(x["residual"] == 0 and x["sleep_to_volume"] == 512 for x in order)})
    print("order:", [x["residual"] for x in order])

    # 4. dt robustness (same simulated time 10 s)
    dts = []
    for dt in (1 / 30, 1 / 60, 1 / 120, 1 / 240):
        frames = round(600 * (1 / 60) / dt)
        d, _ = run(sample, "fix", ["--dt", repr(dt), "--frames", str(frames)])
        dts.append({"dt_s": dt, "frames": frames, "simulated_s": frames * dt,
                    "residual": d["residual"], "sleep_to_volume": d["sleep_to_volume"],
                    "max_substeps": d["max_substeps"], "first_sleep_frame": d["first_sleep_frame"],
                    "sleep_mass_kg": d["sleep_mass_kg"]})
    write("dt-stability.json", {"generated_utc": now(), "runs": dts,
                                "all_ok": all(x["residual"] == 0 for x in dts)})
    print("dt:", [(round(x["dt_s"], 4), x["residual"]) for x in dts])

    # 5. scenario sweep
    scen = []
    for side in (3, 4, 6, 8):
        d, _ = run(dict(sample, side=side), "fix")
        scen.append({"side": side, "n": side ** 3, "residual": d["residual"],
                     "sleep_to_volume": d["sleep_to_volume"], "volume_mass_kg": d["volume_mass_kg"],
                     "expected_mass_kg": 4000 + side ** 3 * 0.008})
    for basin in ([[-40, -40, 0], [40, 40, 60]], [[-60, -60, 0], [60, 60, 80]], [[-100, -100, 0], [100, 100, 50]]):
        d, _ = run(dict(sample, basin_cm=basin), "fix")
        scen.append({"basin_cm": basin, "residual": d["residual"], "sleep_to_volume": d["sleep_to_volume"],
                     "volume_mass_kg": d["volume_mass_kg"], "refusals": d["refusals"]})
    write("scenarios.json", {"generated_utc": now(), "runs": scen})
    print("scenarios:", [(x.get("side", "basin"), x["residual"]) for x in scen])

    # 6. cost
    times = []
    for mode in ("baseline", "fix"):
        ts = []
        for _ in range(3):
            _, t = run(sample, mode)
            ts.append(t)
        ts.sort()
        times.append({"mode": mode, "seconds_median": round(ts[1], 3), "seconds_all": [round(x, 3) for x in ts]})
    write("cost.json", {"generated_utc": now(), "runs": times,
                        "compiler": subprocess.run(["g++", "--version"], capture_output=True, text=True).stdout.splitlines()[0],
                        "cpu_count": os.cpu_count()})

    # 7. negative inputs through solve.py
    neg = []
    bad_cases = [("side_zero", dict(sample, side=0)), ("dx_negative", dict(sample, dx_cm=-1)),
                 ("frames_zero", dict(sample, frames=0)), ("basin_inverted", dict(sample, basin_cm=[[0, 0, 0], [-1, 1, 1]])),
                 ("micro_zero", dict(sample, micro_cm_s=0)), ("side_string", dict(sample, side="eight")),
                 ("volume_null", dict(sample, volume_kg=None))]
    for name, case in bad_cases:
        p = subprocess.run([sys.executable, "-B", str(SRC / "solve.py")], input=json.dumps(case),
                           capture_output=True, text=True, timeout=60)
        neg.append({"name": name, "exit": p.returncode, "rejected": p.returncode == 2})
    write("negative.json", {"generated_utc": now(), "cases": neg,
                            "all_rejected": all(x["rejected"] for x in neg)})

    # 8. mutations
    muts = []
    for name, mode in (("M0_no_fix", "baseline"), ("M1_x_walls_only", "variant2"), ("M2_over_damped", "variant3")):
        d, _ = run(sample, mode, trace=Path(tempfile.gettempdir()) / f"cl001_mut_{name}.csv")
        rows = (Path(tempfile.gettempdir()) / f"cl001_mut_{name}.csv").read_text().splitlines()[1:]
        base_rows = (RES / "trace-baseline.csv").read_text().splitlines()[1:]
        div = next((i for i, (a, c) in enumerate(zip(base_rows, rows)) if a != c), None)
        muts.append({"name": name, "mode": mode, "contract_value": [d["residual"], d["sleep_to_volume"]],
                     "contract_detects": [d["residual"], d["sleep_to_volume"]] != [0, 512],
                     "first_divergence_frame_vs_baseline": div,
                     "minimality_detects": div is not None and div < 122})
    write("mutations.json", {"generated_utc": now(), "mutants": muts})
    print("mutations:", [(m["name"], m["contract_value"], m["contract_detects"], m["minimality_detects"]) for m in muts])
    return 0


if __name__ == "__main__":
    sys.exit(main())
