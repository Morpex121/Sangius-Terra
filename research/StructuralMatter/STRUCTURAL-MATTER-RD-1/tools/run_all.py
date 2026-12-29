"""Run all Gate C/D/G experiments and produce results JSON/CSV/plots.

Usage (from Game/docs/STRUCTURAL-MATTER-RD-1):
    python tools/run_all.py
CPU only; no UE/GPU/RHI.
"""
from __future__ import annotations

import csv
import json
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

from structural_rd import experiments as ex  # noqa: E402


def _json_dump(path, obj):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(obj, f, indent=1, default=str, ensure_ascii=False)


def _write_csv(path, rows, fieldnames=None):
    if not rows:
        return
    if fieldnames is None:
        keys = []
        for r in rows:
            for k in r.keys():
                if k not in keys:
                    keys.append(k)
        fieldnames = keys
    with open(path, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fieldnames, extrasaction="ignore")
        w.writeheader()
        for r in rows:
            w.writerow(r)


def _plots(results, outdir):
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except Exception as e:  # pragma: no cover
        print("matplotlib unavailable, skipping plots:", e)
        return []
    outdir.mkdir(parents=True, exist_ok=True)
    written = []

    def save(fig, name):
        p = outdir / name
        fig.tight_layout()
        fig.savefig(p, dpi=120)
        plt.close(fig)
        written.append(str(p))

    # C1 convergence
    try:
        c1 = results["C1"]
        tets = c1["C1b_cantilever_tets_V1"]["measured"]["runs"]
        beam = c1["C1b_cantilever_beam_V2"]["measured"]["runs"]
        fig, ax = plt.subplots(1, 2, figsize=(9, 4))
        h = [1.0 / r["mesh"][0] for r in tets]
        e = [r["rel_err_vs_EB"] for r in tets]
        ax[0].loglog(h, e, "o-", label="3D linear tets (V1)")
        ax[0].axhline(0.15, color="r", ls="--", label="V1 tolerance")
        ax[0].set_xlabel("h = 1/nx [m]")
        ax[0].set_ylabel("rel. error vs Euler-Bernoulli")
        ax[0].set_title("C1b tetra cantilever locking")
        ax[0].grid(True, which="both", alpha=0.3)
        ax[0].legend()
        n_el = [r["n_el"] for r in beam]
        eb = [r["rel_err_vs_Timoshenko"] for r in beam]
        ax[1].semilogy(n_el, eb, "s-", label="Timoshenko FE (V2)")
        ax[1].set_xlabel("elements")
        ax[1].set_ylabel("rel. error vs Timoshenko analytic")
        ax[1].set_title("C1b beam FE convergence")
        ax[1].grid(True, which="both", alpha=0.3)
        ax[1].legend()
        save(fig, "c1_cantilever_convergence.png")
    except Exception as e:
        print("plot c1 skipped:", e)

    # C2 stress-strain curves + fracture energy discretization
    try:
        c2 = results["C2"]
        curves = c2["C2b_brittle_vs_ductile"]["measured"]["curves"]
        fig, ax = plt.subplots(1, 2, figsize=(10, 4))
        for key, lbl in [("brittle", "brittle"), ("ductile_unload", "ductile load-unload"),
                         ("ductile_failure", "ductile to failure")]:
            arr = np.array(curves.get(key, []))
            if arr.size:
                ax[0].plot(arr[:, 0], arr[:, 1] / 1e6, label=lbl)
        ax[0].set_xlabel("boundary strain")
        ax[0].set_ylabel("mean axial stress [MPa]")
        ax[0].set_title("C2b PMB brittle vs ductile")
        ax[0].grid(True, alpha=0.3)
        ax[0].legend(fontsize=8)
        runs = c2["C2c_fracture_energy_discretization"]["measured"]["runs"]
        labels = [f"dx={r['dx']}\nd={r['delta_over_dx']}dx" for r in runs]
        gf = [r["G_f_J_per_m2"] / 1e3 for r in runs]
        ax[1].bar(range(len(runs)), gf)
        ax[1].set_xticks(range(len(runs)))
        ax[1].set_xticklabels(labels, fontsize=8)
        ax[1].set_ylabel("G_f [kJ/m^2]")
        ax[1].set_title("C2c fracture energy vs discretization/horizon")
        ax[1].grid(True, axis="y", alpha=0.3)
        save(fig, "c2_stress_strain_and_gf.png")
    except Exception as e:
        print("plot c2 skipped:", e)

    # C3 reactions/cascade
    try:
        c3 = results["C3"]
        fig, ax = plt.subplots(1, 2, figsize=(10, 4))
        r3 = c3["C3a_three_supports"]["measured"]["reactions"]
        r2 = c3["C3b_remove_middle_support"]["measured"]["reactions"]
        tags = sorted(set(list(r3.keys()) + list(r2.keys())), key=int)
        x = np.arange(len(tags))
        ax[0].bar(x - 0.2, [r3.get(t, [0, 0])[1] / 1e3 for t in tags], width=0.4, label="3 supports")
        ax[0].bar(x + 0.2, [r2.get(t, [0, 0])[1] / 1e3 for t in tags], width=0.4, label="middle removed")
        ax[0].set_xticks(x); ax[0].set_xticklabels(tags)
        ax[0].set_xlabel("support node")
        ax[0].set_ylabel("Ry [kN]")
        ax[0].set_title("C3 reaction distribution")
        ax[0].legend()
        ax[0].grid(True, axis="y", alpha=0.3)
        fails = c3["C3d_cascade"]["measured"]["failures"]
        ax[1].plot([f["P_total"] / 1e3 for f in fails], [f["stress_Pa"] / 1e6 for f in fails],
                   "o-")
        for i, f in enumerate(fails):
            ax[1].annotate(f["tag"], (f["P_total"] / 1e3, f["stress_Pa"] / 1e6), fontsize=7)
        ax[1].axhline(200.0, color="r", ls="--", label="strength 200 MPa")
        ax[1].set_xlabel("total load at failure [kN]")
        ax[1].set_ylabel("member stress at removal [MPa]")
        ax[1].set_title("C3d cascade failures")
        ax[1].legend(fontsize=8)
        ax[1].grid(True, alpha=0.3)
        save(fig, "c3_reactions_cascade.png")
    except Exception as e:
        print("plot c3 skipped:", e)

    # C4 thermal shock profile
    try:
        c4 = results["C4"]["C4e_thermal_shock"]["measured"]
        x = np.array(c4["profile_x"]); T = np.array(c4["profile_T_K"])
        Ta = np.array(c4["profile_T_erfc_K"])
        fig, ax = plt.subplots(figsize=(6, 4))
        ax.plot(x * 1000, T - 273.15, "o-", ms=3, label="implicit FV")
        ax.plot(x * 1000, Ta - 273.15, "--", label="erfc semi-infinite")
        ax.set_xlabel("x [mm]")
        ax.set_ylabel("T - 273.15 [K]")
        ax.set_title("C4e thermal shock profile at t=2 s")
        ax.grid(True, alpha=0.3)
        ax.legend()
        save(fig, "c4_thermal_shock.png")
    except Exception as e:
        print("plot c4 skipped:", e)

    # C5 bounce heights
    try:
        m = results["C5"]["C5c_fall_bounce_recontact"]["measured"]
        hs = m["bounce_heights_m"]
        fig, ax = plt.subplots(figsize=(6, 4))
        ax.semilogy(range(1, len(hs) + 1), hs, "o-")
        ax.set_xlabel("bounce index")
        ax.set_ylabel("bounce height [m]")
        ax.set_title("C5c falling ball restitution e=0.6")
        ax.grid(True, which="both", alpha=0.3)
        save(fig, "c5_bounce_heights.png")
    except Exception as e:
        print("plot c5 skipped:", e)

    # G scaling
    try:
        g = results["G"]
        fig, ax = plt.subplots(1, 2, figsize=(10, 4))
        rows = g["G_fem_scaling"]["measured"]["rows"]
        ax[0].loglog([r["dof"] for r in rows], [r["p50_ms"] for r in rows], "o-", label="FEM solve")
        pr = g["G_pd_scaling"]["measured"]["rows"]
        ax[0].loglog([r["bonds"] for r in pr], [r["per_step_p50_ms"] for r in pr], "s-",
                     label="PD step (ms)")
        ax[0].set_xlabel("DOF / bonds")
        ax[0].set_ylabel("time [ms]")
        ax[0].set_title("G scaling (CPU)")
        ax[0].grid(True, which="both", alpha=0.3)
        ax[0].legend()
        ar = g["G_adaptive_scaling"]["measured"]["rows"]
        x = np.arange(len(ar))
        ax[1].bar(x - 0.2, [r["fine_p50_ms"] for r in ar], width=0.4, label="fine")
        ax[1].bar(x + 0.2, [r["adaptive_p50_ms"] for r in ar], width=0.4, label="adaptive")
        ax[1].set_xticks(x); ax[1].set_xticklabels([r["N_fine_members"] for r in ar])
        ax[1].set_xlabel("N fine members")
        ax[1].set_ylabel("solve time p50 [ms]")
        ax[1].set_title("G adaptive vs fine")
        ax[1].legend()
        ax[1].grid(True, axis="y", alpha=0.3)
        save(fig, "g_scaling.png")
    except Exception as e:
        print("plot g skipped:", e)
    return written


def main():
    t_all = time.perf_counter()
    results = {"C1": None, "C2": None, "C3": None, "C4": None, "C5": None,
               "C6": None, "D": None, "G": None}
    timings = {}
    runners = [("C1", ex.run_c1), ("C2", ex.run_c2), ("C3", ex.run_c3),
               ("C4", ex.run_c4), ("C5", ex.run_c5), ("C6", ex.run_c6),
               ("D", ex.run_d), ("G", ex.run_g)]
    for gate, fn in runners:
        t0 = time.perf_counter()
        print("running", gate, "...", flush=True)
        results[gate] = fn()
        timings[gate] = time.perf_counter() - t0
        print("  done in %.2f s" % timings[gate], flush=True)

    rdir = ROOT / "results"
    rdir.mkdir(parents=True, exist_ok=True)
    _json_dump(rdir / "all_results.json", results)
    summary = []
    for gate, res in results.items():
        if gate == "G":
            _json_dump(rdir / "g_results.json", res)
            for key, val in res.items():
                if isinstance(val, dict) and "status" in val:
                    summary.append({"gate": "G", "id": key, "status": val["status"]})
            continue
        gate_obj = {}
        for key, val in res.items():
            gate_obj[key] = val
            _json_dump(rdir / f"{key}.json", val)
            summary.append({"gate": gate, "id": key, "status": val.get("status", "?")})
        _json_dump(rdir / f"gate_{gate}.json", gate_obj)

    # CSVs
    if results["G"]:
        _write_csv(rdir / "g_fem_scaling.csv", results["G"]["G_fem_scaling"]["measured"]["rows"])
        _write_csv(rdir / "g_pd_scaling.csv", results["G"]["G_pd_scaling"]["measured"]["rows"])
        _write_csv(rdir / "g_contact_scaling.csv", results["G"]["G_contact_scaling"]["measured"]["rows"])
        _write_csv(rdir / "g_adaptive_scaling.csv", results["G"]["G_adaptive_scaling"]["measured"]["rows"])
    if results["C2"]:
        _write_csv(rdir / "c2c_gf.csv",
                   results["C2"]["C2c_fracture_energy_discretization"]["measured"]["runs"])
    if results["C3"]:
        _write_csv(rdir / "c3_cascade_failures.csv",
                   results["C3"]["C3d_cascade"]["measured"]["failures"])
    _write_csv(rdir / "summary.csv", summary)

    plots = _plots(results, rdir / "plots")
    _json_dump(rdir / "run_meta.json", {
        "total_wall_s": time.perf_counter() - t_all,
        "gate_wall_s": timings,
        "plots": [str(Path(p).relative_to(ROOT)).replace("\\", "/") for p in plots],
        "seed": 20261219,
        "python": sys.version,
    })
    print("SUMMARY")
    for s in summary:
        print(f"  {s['gate']:>2} {s['id']}: {s['status']}")
    print("total wall %.2f s" % (time.perf_counter() - t_all))


if __name__ == "__main__":
    main()
