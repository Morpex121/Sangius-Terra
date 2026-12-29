"""Run STRUCTURAL-MATTER-RD-3 gates A-G (CPU offline).
Usage from Game/docs/STRUCTURAL-MATTER-RD-3:
  python tools/reproduce_rd2.py   # Gate A baseline reproduction (~5 s)
  python tests/test_rd3.py        # mutations M13-M18 + core vectors
  python tools/run_all.py         # gates A-G (~2-3 min)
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
from structural_rd import rd3_experiments as ex  # noqa: E402


def dump(p, o):
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(o, indent=1, default=str, ensure_ascii=False), encoding="utf-8")


def write_csv(p, rows):
    if not rows:
        return
    keys = []
    for r in rows:
        for k in r:
            if k not in keys:
                keys.append(k)
    with open(p, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=keys, extrasaction="ignore")
        w.writeheader()
        for r in rows:
            w.writerow(r)


def plots(results, outdir):
    outdir.mkdir(parents=True, exist_ok=True)
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except Exception as e:
        print("no matplotlib", e)
        return []
    out = []

    def save(fig, name):
        fig.tight_layout()
        p = outdir / name
        fig.savefig(p, dpi=120)
        plt.close(fig)
        out.append(p.as_posix())

    # Gate B: PF/SBPD G_f and peak vs LEFM
    try:
        b = results["B"]
        pf = b["B2_pf_primary"]["measured"]["runs"]
        sb = [r for r in b["B5_sbpd_primary"]["measured"]["runs"] if "G_f_nominal_kJ_m2" in r]
        lefm = b["B0_lefm_reference"]["measured"]["sigma_c_nominal_LEFM_MPa"]
        fig, ax = plt.subplots(1, 2, figsize=(11, 4))
        labels = [f"PF h={r['h']}" for r in pf] + [f"SB dx={r['dx']}" for r in sb]
        ax[0].bar(range(len(pf)), [r["G_f_nominal_kJ_m2"] for r in pf], label="PF-FEM-AT2")
        ax[0].bar(range(len(pf), len(pf) + len(sb)), [r["G_f_nominal_kJ_m2"] for r in sb], label="SB-PD-AT2")
        ax[0].axhline(300, color="r", ls="--", label="G_c target 300")
        ax[0].set_xticks(range(len(labels))); ax[0].set_xticklabels(labels, fontsize=7, rotation=25)
        ax[0].set_ylabel("G_f nominal [kJ/m2]"); ax[0].legend(fontsize=7); ax[0].grid(True, axis="y", alpha=0.3)
        ax[0].set_title("Gate B: G_f (RD-3)")
        ax[1].bar(range(len(pf)), [r["peak_nominal_stress_MPa"] for r in pf], label="PF-FEM-AT2")
        ax[1].bar(range(len(pf), len(pf) + len(sb)), [r["peak_nominal_stress_MPa"] for r in sb], label="SB-PD-AT2")
        ax[1].axhline(lefm, color="r", ls="--", label=f"LEFM nominal {lefm:.1f} MPa")
        ax[1].set_xticks(range(len(labels))); ax[1].set_xticklabels(labels, fontsize=7, rotation=25)
        ax[1].set_ylabel("peak nominal stress [MPa]"); ax[1].legend(fontsize=7); ax[1].grid(True, axis="y", alpha=0.3)
        ax[1].set_title("Gate B: peak load (RD-3)")
        save(fig, "b_gf_peak.png")
        # histories
        fig, ax = plt.subplots(1, 2, figsize=(11, 4))
        for r in pf:
            h = r["history"]
            if h:
                ax[0].plot([x["eps"] for x in h], [x["sigma_Pa"] / 1e6 for x in h], label=f"h={r['h']}")
        ax[0].set_title("PF-FEM-AT2 force-displacement"); ax[0].set_xlabel("eps")
        ax[0].set_ylabel("nominal stress [MPa]"); ax[0].legend(fontsize=7); ax[0].grid(True, alpha=0.3)
        for r in sb:
            h = r["history"]
            if h:
                ax[1].plot([x["eps"] for x in h], [x["sigma_Pa"] / 1e6 for x in h], label=f"dx={r['dx']}")
        ax[1].set_title("SB-PD-AT2 force-displacement"); ax[1].set_xlabel("eps")
        ax[1].set_ylabel("nominal stress [MPa]"); ax[1].legend(fontsize=7); ax[1].grid(True, alpha=0.3)
        save(fig, "b_stress_strain.png")
    except Exception as e:
        print("plot B skipped", e)

    # Gate D collapse histories
    try:
        d = results["D"]["D3_support_loss_collapse"]["measured"]["results"]
        fig, ax = plt.subplots(1, 2, figsize=(11, 4))
        for key, label in [("collapse_after_right_removal_dt0.0001", "collapse dt=1e-4"),
                           ("collapse_after_right_removal_dt5e-05", "collapse dt=5e-5"),
                           ("negative_control_after_middle_support_removal_dt0.0001", "neg control dt=1e-4")]:
            h = d[key]["history"]
            if h:
                ax[0].plot([x["t"] for x in h], [x["drop"] for x in h], label=label)
                ax[1].plot([x["t"] for x in h], [x["K"] for x in h], label=label)
        ax[0].set_xlabel("t [s]"); ax[0].set_ylabel("mean vertical drop [m]"); ax[0].legend(fontsize=7)
        ax[0].set_title("Gate D: support loss / collapse"); ax[0].grid(True, alpha=0.3)
        ax[1].set_xlabel("t [s]"); ax[1].set_ylabel("kinetic energy [J]"); ax[1].legend(fontsize=7)
        ax[1].set_title("Gate D: kinetic energy"); ax[1].grid(True, alpha=0.3)
        save(fig, "d_collapse.png")
    except Exception as e:
        print("plot D skipped", e)

    # Gate E core benchmark / vectors
    try:
        e = results["E"]["E1_portable_core"]["measured"]
        hy = [v for v in e["test_vectors"] if v["name"] == "hybrid_rod_1d"][0]["outputs"]
        fig, ax = plt.subplots(figsize=(6, 4))
        ax.bar([0, 1], [hy["wave_T_fraction"], hy["wave_T_fraction_fine_oracle"]],
               label="T fraction")
        ax.set_xticks([0, 1]); ax.set_xticklabels(["hybrid", "fine oracle"])
        ax.set_ylim(0, 1.05); ax.set_ylabel("transmitted energy fraction")
        ax.set_title("Gate E: portable reference wave vector"); ax.grid(True, axis="y", alpha=0.3)
        save(fig, "e_core_wave.png")
    except Exception as e:
        print("plot E skipped", e)
    return out


def main():
    t_all = time.perf_counter()
    if not (ROOT / "results" / "rd2_reproduction.json").exists():
        subprocess.run([sys.executable, str(ROOT / "tools" / "reproduce_rd2.py")], check=True)
    if not (ROOT / "results" / "mutations_rd3.json").exists():
        subprocess.run([sys.executable, str(ROOT / "tests" / "test_rd3.py")], check=True)
    results = {}
    timings = {}
    for gate, fn in [("A", ex.run_a), ("B", ex.run_b), ("C", ex.run_c), ("D", ex.run_d),
                     ("E", ex.run_e), ("F", ex.run_f), ("G", ex.run_g)]:
        t0 = time.perf_counter()
        print("running", gate, "...", flush=True)
        results[gate] = fn()
        timings[gate] = time.perf_counter() - t0
        print("  done %.1f s" % timings[gate], flush=True)
    rdir = ROOT / "results"
    rdir.mkdir(exist_ok=True)
    dump(rdir / "all_results.json", results)
    summary = []
    for gate, res in results.items():
        _ = dump(rdir / f"gate_{gate}.json", res)
        for k, v in res.items():
            if isinstance(v, dict) and "status" in v:
                dump(rdir / f"{k}.json", v)
                summary.append({"gate": gate, "id": k, "status": v["status"]})
    write_csv(rdir / "summary.csv", summary)
    # B CSV summary
    try:
        rows = []
        for r in results["B"]["B2_pf_primary"]["measured"]["runs"] + [results["B"]["B2_pf_primary"]["measured"]["deps_second"]]:
            rows.append({"method": "PF-FEM-AT2", "h_or_dx": r["h"], "deps": r["deps"],
                         "G_f_kJ_m2": r["G_f_nominal_kJ_m2"], "peak_MPa": r["peak_nominal_stress_MPa"],
                         "converged": r["converged_all"], "drift_rel": r["drift_rel"],
                         "iters": r["total_stagger_iters"], "wall_s": r["wall_s"]})
        for r in results["B"]["B5_sbpd_primary"]["measured"]["runs"] + [results["B"]["B5_sbpd_primary"]["measured"]["deps_second"]]:
            if "G_f_nominal_kJ_m2" in r:
                rows.append({"method": "SB-PD-AT2", "h_or_dx": r["dx"], "deps": r["deps"],
                             "G_f_kJ_m2": r["G_f_nominal_kJ_m2"], "peak_MPa": r["peak_nominal_stress_MPa"],
                             "converged": r["converged_all"], "drift_rel": r["drift_rel"],
                             "iters": r["total_stagger_iters"], "wall_s": r["wall_s"]})
        write_csv(rdir / "b_primary.csv", rows)
    except Exception as e:
        print("csv B skip", e)
    pl = plots(results, rdir / "plots")
    dump(rdir / "run_meta.json", {"total_wall_s": time.perf_counter() - t_all,
                                  "gate_wall_s": timings, "plots": [str(Path(p)).replace("\\", "/") for p in pl],
                                  "seed": 20261219, "spec_version": "V2+changelogs"})
    print("SUMMARY")
    for s in summary:
        print(f"  {s['gate']} {s['id']}: {s['status']}")
    print("total %.1f s" % (time.perf_counter() - t_all))


if __name__ == "__main__":
    main()
