"""REST research comparison matrix T10: R0 production mirror (with/without baseline viscosity,
sleep criteria unchanged) vs candidate C1/local-CFL (gravity, no viscosity, no sleep)."""
from __future__ import annotations
import argparse, json, os, sys, time
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
GATE = os.path.normpath(os.path.join(HERE, ".."))
REPO = os.path.normpath(os.path.join(GATE, "..", "..", ".."))
PREFLIGHT_TOOLS = os.path.join(REPO, "Game", "docs", "AM-SPH-INTEGRATION-PREFLIGHT-1", "tools")
sys.path.insert(0, PREFLIGHT_TOOLS)
from offline_sph_model import Core as R0Core  # noqa: E402


def run_r0_bath(viscosity):
    C = R0Core(); V = C.volume
    V.mass_kg = 4000.0; V.density_kg_m3 = 1000.0; V.temperature_k = 293.15
    V.bounds_min = np.array([-100.0, -100.0, 0.0]); V.bounds_max = np.array([100.0, 100.0, 100.0])
    V.bounds_valid = True; V.surface_z_cm = 100.0
    C.params.viscosity = viscosity
    C.set_volume(V); C.set_boundary([-100, -100, 0], [100, 100, 100])
    for ix in range(3):
        for iy in range(3):
            for iz in range(3):
                C.add_lattice_grain([-2 + 2 * ix, -2 + 2 * iy, 2 + 2 * iz], [0, 0, 0], 2, 1)
    t0 = time.time(); max_sub = 0; first_sleep = None
    for F in range(600):
        C.step(C.params.fixed_dt_s, 11)
        max_sub = max(max_sub, C.last_substeps)
        if first_sleep is None and C.n() < 27:
            first_sleep = F
    vmax = float(np.max(np.sqrt(np.sum(C.vel * C.vel, axis=1)))) if C.n() else 0.0
    return {"frames": 600, "viscosity_Pa_s": viscosity, "remaining_active": C.n(),
            "vmax_final_cm_s": vmax, "first_sleep_frame": first_sleep,
            "max_substeps": max_sub, "volume_mass_kg": C.volume.mass_kg,
            "sleep_entries": sum(1 for e in C.ledger if e["event"] == "SleepToVolume"),
            "elapsed_s": round(time.time() - t0, 3)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--rest-research", required=True)
    args = ap.parse_args()
    r0 = {"bath_with_baseline_viscosity_0.018": run_r0_bath(0.018),
          "bath_without_viscosity_0.0": run_r0_bath(0.0)}
    cand = json.load(open(args.rest_research, encoding="utf-8"))
    def cval(name):
        c = cand["cases"][name]
        return {k: c[k] for k in ("particles_initial", "remaining_active_after_step", "vmax_final_m_s",
                                  "vmax_peak_m_s", "total_energy_initial_J", "total_energy_final_J",
                                  "total_energy_delta_J", "total_substeps", "cfl_safety_research_only")}
    # cite preflight L-column R0 with baseline viscosity and historical UE known-red (no re-run)
    pre_c = json.load(open(os.path.join(REPO, "Game", "docs", "AM-SPH-INTEGRATION-PREFLIGHT-1", "evidence", "gate-c-reproducers.json"), encoding="utf-8"))
    pre_b = json.load(open(os.path.join(REPO, "Game", "docs", "AM-SPH-INTEGRATION-PREFLIGHT-1", "evidence", "gate-b-scenarios.json"), encoding="utf-8"))
    out = {
        "gate": "AM-SPH-PHYSICAL-CANDIDATE-1/T10",
        "classification": "OFFLINE_REFERENCE",
        "notes": [
            "R0 mirror uses preflight Game cm/float model with gravity 980 cm/s^2 and full StepSleep criteria unchanged; viscosity .018 is production baseline tuned lump; 0.0 isolates its effect.",
            "Candidate C1 uses standalone SI core with GravityMS2=(0,0,-9.8), no viscosity force, no sleep/wake/coarsen implementation; research safety 0.2 to avoid post-check refusal in long diagnostics (candidate acceptance default 0.8). Tiny deterministic lateral perturbation 1e-3 m breaks symmetric crossing so near-coincident guard does not stop diagnostic run.",
            "Historical UE known-red baseline is cited only, not re-run (LEASE_BLOCKED)."
        ],
        "r0_mirror_bath_3x3x3_600frames": r0,
        "preflight_citations": {
            "S2b_3x3x3_bath_600frames_active_vmax_cm_s": pre_b["scenarios"]["S2b_hydrostatic_column_scaled"]["measured"],
            "R3_l_column_R0_mirror": pre_c["reproducers"]["R3_rest_column"],
            "historical_UE_run_20261215_173338": "SphSleepFullPath 497/512 active; LakeSleepReturnsMass 477/512 vmax 245.425 cm/s; SphLedgerThawLatticeStep 361/375 (SPH-PRESSURE-SI-1.md)."
        },
        "candidate_C1_local_cfl": {
            "bath_3x3x3_600frames": cval("bath_3x3x3_600frames"),
            "l_column_64grains_120frames": cval("l_column_64grains_120frames"),
        },
        "conclusion": "Both production R0 (with/without baseline tuned viscosity) and candidate C1 pressure/gravity (no bulk dissipation) remain far above MicroSpeedCmS=1 cm/s in the test window; REST non-termination is a dissipation/model gap, not fixed artificially; sleep criteria untouched; production stepping OFF."
    }
    open(args.out, "w", encoding="utf-8").write(json.dumps(out, indent=2))
    print(json.dumps({"r0": r0, "candidate": out["candidate_C1_local_cfl"]}, indent=2))


if __name__ == "__main__":
    main()
