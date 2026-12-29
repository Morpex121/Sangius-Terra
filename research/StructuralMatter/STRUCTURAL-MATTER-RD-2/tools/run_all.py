"""Run STRUCTURAL-MATTER-RD-2 experiments (CPU only).

Usage from Game/docs/STRUCTURAL-MATTER-RD-2:
    python tools/reproduce_rd1.py   # optional/first baseline reproduction (~36 s)
    python tools/run_all.py         # gates A-G (~4-5 min)
Writes results/*.json, *.csv, plots/*.png, results/run_log.txt, run_meta.json.
"""
from __future__ import annotations

import csv
import json
import subprocess
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

from structural_rd import rd2_experiments as ex  # noqa: E402


def _dump(path, obj):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(obj, indent=1, default=str, ensure_ascii=False), encoding="utf-8")


def _write_csv(path, rows):
    if not rows:
        return
    keys = []
    for r in rows:
        for k in r.keys():
            if k not in keys:
                keys.append(k)
    with open(path, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=keys, extrasaction="ignore")
        w.writeheader()
        for r in rows:
            w.writerow(r)


def _plots(results, outdir):
    outdir.mkdir(parents=True, exist_ok=True)
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except Exception as e:
        print("no matplotlib:", e)
        return []
    written = []

    def save(fig, name):
        fig.tight_layout()
        p = outdir / name
        fig.savefig(p, dpi=120)
        plt.close(fig)
        written.append(str(p))

    # Gate B G_f series
    try:
        b = results["B"]
        pd_rows = b["B_pd_series"]["measured"]["runs"]
        fem_rows = b["B_fem_damage_series"]["measured"]["runs"]
        labels, vals, cols = [], [], []
        for r in pd_rows:
            if "G_f_nominal_kJ_m2" in r:
                labels.append(f"PD {r['series']}\ndx={r.get('dx')}\nΔ={r.get('delta')}")
                vals.append(r["G_f_nominal_kJ_m2"])
                cols.append("C0")
        for r in fem_rows:
            if "G_f_nominal_kJ_m2" in r:
                labels.append(f"FEM {r['series']}\nh={r['h']}")
                vals.append(r["G_f_nominal_kJ_m2"])
                cols.append("C1")
        fig, ax = plt.subplots(figsize=(max(8, len(vals) * 0.55), 4.2))
        ax.bar(range(len(vals)), vals, color=cols)
        ax.axhline(300.0, color="r", ls="--", label="G_c target 300 kJ/m²")
        ax.set_xticks(range(len(vals)))
        ax.set_xticklabels(labels, fontsize=7, rotation=55, ha="right")
        ax.set_ylabel("G_f nominal [kJ/m²]")
        ax.set_title("Gate B: effective fracture energy across series")
        ax.grid(True, axis="y", alpha=0.3)
        ax.legend()
        save(fig, "b_gf_series.png")
        # stress-strain curves for first primary PD and FEM
        fig, ax = plt.subplots(1, 2, figsize=(10, 4))
        hcount = 0
        for r in [x for x in pd_rows if x.get("series") == "R"]:
            h = r.get("history", [])
            if h:
                key = "stress" if "stress" in h[0] else ("sigma_applied" if "sigma_applied" in h[0] else None)
                if key is not None:
                    ax[0].plot([x["strain"] for x in h], [x[key] / 1e6 for x in h],
                               label=f"dx={r['dx']}")
                    hcount += 1
        ax[0].set_xlabel("strain"); ax[0].set_ylabel("stress [MPa]")
        ax[0].set_title("Gate B PD calibrated traction (R series)")
        if hcount:
            ax[0].legend(fontsize=8)
        ax[0].grid(True, alpha=0.3)
        hcount = 0
        for r in [x for x in fem_rows if x.get("series") == "F_primary"]:
            h = r.get("history", [])
            if h and "stress" in h[0]:
                ax[1].plot([x["strain"] for x in h], [x["stress"] / 1e6 for x in h],
                           label=f"h={r['h']}")
                hcount += 1
        ax[1].set_xlabel("strain"); ax[1].set_ylabel("mean stress [MPa]")
        ax[1].set_title("Gate B FEM damage (primary)")
        if hcount:
            ax[1].legend(fontsize=8)
        ax[1].grid(True, alpha=0.3)
        save(fig, "b_stress_strain.png")
    except Exception as e:
        print("plot B skipped:", e)

    # Gate C errors
    try:
        c = results["C"]
        fig, ax = plt.subplots(figsize=(7, 4))
        names = ["linear tet V1\n(16x2x2)", "C3D10 full thin\nfinest", "C3D10 SRI thin\nfinest",
                 "C3D10 full thick\nfinest", "C3D10 SRI thick\nfinest",
                 "C3D10 full ν=.4999", "C3D10 SRI ν=.4999"]
        m = c
        vals = [m["C0_rd1_tetra_v1"]["measured"]["runs"][2]["rel_err_vs_EB"],
                m["C2_beam_quadratic_full"]["measured"]["thin_L_over_h_20"][-1]["rel_err_vs_Timoshenko"],
                m["C3_beam_quadratic_sri"]["measured"]["thin_L_over_h_20"][-1]["rel_err_vs_Timoshenko"],
                m["C2_beam_quadratic_full"]["measured"]["thick_L_over_h_5"][-1]["rel_err_vs_Timoshenko"],
                m["C3_beam_quadratic_sri"]["measured"]["thick_L_over_h_5"][-1]["rel_err_vs_Timoshenko"],
                m["C2_beam_quadratic_full"]["measured"]["near_incompressible_nu_0.4999"]["rel_err_vs_Timoshenko"],
                m["C3_beam_quadratic_sri"]["measured"]["near_incompressible_nu_0.4999"]["rel_err_vs_Timoshenko"]]
        ax.bar(range(len(vals)), vals)
        ax.axhline(0.05, color="r", ls="--", label="5% tolerance")
        ax.set_xticks(range(len(vals)))
        ax.set_xticklabels(names, fontsize=7, rotation=30, ha="right")
        ax.set_ylabel("relative error vs Timoshenko")
        ax.set_title("Gate C locking remedies")
        ax.legend(); ax.grid(True, axis="y", alpha=0.3)
        save(fig, "c_beam_errors.png")
    except Exception as e:
        print("plot C skipped:", e)

    # Gate D Kirsch ratios
    try:
        d = results["D"]["D1_kirsch_static"]["measured"]["linear"]
        methods = list(d.keys())
        top = [d[m]["kirsch_ratios"]["top_over_siginf_measured_nohole"] for m in methods]
        side = [d[m]["kirsch_ratios"]["side_over_siginf_measured_nohole"] for m in methods]
        nh = [d[m]["E_eff_from_nohole_over_E"] for m in methods]
        fig, ax = plt.subplots(1, 2, figsize=(10, 4))
        x = np.arange(len(methods))
        ax[0].bar(x - 0.2, top, width=0.4, label="top hoop / nohole mean")
        ax[0].bar(x + 0.2, side, width=0.4, label="side hoop / nohole mean")
        ax[0].axhline(3.0, color="r", ls="--", label="Kirsch top=3")
        ax[0].axhline(-1.0, color="g", ls="--", label="Kirsch side=-1")
        ax[0].set_xticks(x); ax[0].set_xticklabels(methods, fontsize=8, rotation=20)
        ax[0].set_title("Gate D Kirsch hoop ratios"); ax[0].legend(fontsize=7)
        ax[0].grid(True, axis="y", alpha=0.3)
        ax[1].bar(x, nh)
        ax[1].axhline(1.0, color="r", ls="--")
        ax[1].set_xticks(x); ax[1].set_xticklabels(methods, fontsize=8, rotation=20)
        ax[1].set_title("Gate D no-hole stress / (E eps)")
        ax[1].grid(True, axis="y", alpha=0.3)
        save(fig, "d_kirsch.png")
    except Exception as e:
        print("plot D skipped:", e)

    # Gate E wave energy split
    try:
        e = results["E"]["E1_hybrid_interface"]["measured"]["wave"]["hybrid"]
        # history not stored in rec; plot bar of T/R instead
        fig, ax = plt.subplots(figsize=(5, 4))
        wf = results["E"]["E1_hybrid_interface"]["measured"]["wave"]["fine_pd_oracle"]
        ax.bar([0, 1], [e["T_fraction"], wf["T_fraction"]], label="T fraction")
        ax.set_xticks([0, 1]); ax.set_xticklabels(["hybrid FEM<->PD", "fine-PD oracle"])
        ax.set_ylim(0, 1.1); ax.set_ylabel("transmitted energy fraction")
        ax.set_title("Gate E elastic wave transmission")
        ax.grid(True, axis="y", alpha=0.3)
        save(fig, "e_wave_transmission.png")
    except Exception as e:
        print("plot E skipped:", e)

    # Gate F phase T-H
    try:
        sys.path.insert(0, str(ROOT / "src"))
        from structural_rd import phase as ph
        mat = ph.PhaseMaterial()
        H1 = mat.enthalpy_from_T(1100.0)
        Hs = np.linspace(mat.enthalpy_from_T(900.0), H1, 500)
        Ts = [mat.T_from_enthalpy(h)[0] for h in Hs]
        fig, ax = plt.subplots(figsize=(6, 4))
        ax.plot(Hs / 1e6, Ts, label="S_PHASE H(T)")
        ax.axhline(mat.T_m, color="r", ls="--", label="T_m=" + str(mat.T_m) + " K")
        ax.set_xlabel("enthalpy [MJ]"); ax.set_ylabel("temperature [K]")
        ax.set_title("Gate F synthetic enthalpy reference (latent plateau)")
        ax.legend(); ax.grid(True, alpha=0.3)
        save(fig, "f_phase_enthalpy.png")
    except Exception as e:
        print("plot F skipped:", e)

    # Gate G benchmarks
    try:
        rows = results["G"]["G_benchmarks"]["measured"]["rows"]
        labels = [r["method"] for r in rows]
        wall = [max(r["wall_s"], 1e-9) * 1e3 for r in rows]
        fig, ax = plt.subplots(figsize=(9, 4))
        ax.barh(range(len(rows)), wall, log=True)
        ax.set_yticks(range(len(rows))); ax.set_yticklabels(labels, fontsize=8)
        ax.set_xlabel("wall time [ms], log scale")
        ax.set_title("Gate G measured CPU costs (not UE/GPU)")
        ax.grid(True, axis="x", alpha=0.3)
        save(fig, "g_benchmarks.png")
    except Exception as e:
        print("plot G skipped:", e)
    return written


def main():
    t_all = time.perf_counter()
    if not (ROOT / "results" / "rd1_reproduction.json").exists():
        print("running baseline reproduction (RD-1)...", flush=True)
        subprocess.run([sys.executable, str(ROOT / "tools" / "reproduce_rd1.py")], check=True)
    results = {}
    timings = {}
    runners = [("A", ex.run_a), ("B", ex.run_b), ("C", ex.run_c), ("D", ex.run_d),
               ("E", ex.run_e), ("F", ex.run_f), ("G", ex.run_g)]
    for gate, fn in runners:
        t0 = time.perf_counter()
        print("running", gate, "...", flush=True)
        results[gate] = fn()
        timings[gate] = time.perf_counter() - t0
        print("  done in %.2f s" % timings[gate], flush=True)
    rdir = ROOT / "results"
    rdir.mkdir(exist_ok=True)
    _dump(rdir / "all_results.json", results)
    summary = []
    for gate, res in results.items():
        gate_obj = {}
        for k, v in res.items():
            if isinstance(v, dict) and "status" in v:
                _dump(rdir / f"{k}.json", v)
                summary.append({"gate": gate, "id": k, "status": v["status"]})
                gate_obj[k] = v
            else:
                gate_obj[k] = v
        _dump(rdir / f"gate_{gate}.json", gate_obj)
    # CSVs
    if "B" in results:
        pd_rows = results["B"]["B_pd_series"]["measured"]["runs"]
        _write_csv(rdir / "b_pd_series.csv",
                   [{k: v for k, v in r.items() if k not in ("history", "first_breaks", "broken_midpoints")}
                    for r in pd_rows if isinstance(r, dict)])
        fem_rows = results["B"]["B_fem_damage_series"]["measured"]["runs"]
        _write_csv(rdir / "b_fem_damage_series.csv",
                   [{k: v for k, v in r.items() if k not in ("history", "failed_centroids")}
                    for r in fem_rows])
    if "G" in results:
        _write_csv(rdir / "g_benchmarks.csv", results["G"]["G_benchmarks"]["measured"]["rows"])
    if "D" in results:
        lin = results["D"]["D1_kirsch_static"]["measured"]["linear"]
        _write_csv(rdir / "d_kirsch_static.csv",
                   [{"method": m, "E_eff_over_E": lin[m]["E_eff_from_nohole_over_E"],
                     "top_ratio": lin[m]["kirsch_ratios"]["top_over_siginf_measured_nohole"],
                     "side_ratio": lin[m]["kirsch_ratios"]["side_over_siginf_measured_nohole"],
                     "wall_s": lin[m]["wall_s"]} for m in lin])
    _write_csv(rdir / "summary.csv", summary)
    plots = _plots(results, rdir / "plots")
    _dump(rdir / "run_meta.json", {
        "total_wall_s": time.perf_counter() - t_all, "gate_wall_s": timings,
        "plots": [str(Path(p).relative_to(ROOT)).replace("\\", "/") for p in plots],
        "seed": 20261219, "python": sys.version, "spec_version": "V5"})
    print("SUMMARY")
    for s in summary:
        print(f"  {s['gate']} {s['id']}: {s['status']}")
    print("total wall %.1f s" % (time.perf_counter() - t_all))


if __name__ == "__main__":
    main()
