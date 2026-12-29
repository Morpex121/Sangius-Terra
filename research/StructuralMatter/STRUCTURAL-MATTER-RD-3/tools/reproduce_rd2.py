"""Read-only reproduction/audit of RD-2 baseline for RD-3 Gate A.
Runs with RD-2 src on sys.path; does not modify RD-1/RD-2.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve()
RD3 = HERE.parents[1]
DOCS = RD3.parent
RD2 = DOCS / "STRUCTURAL-MATTER-RD-2"
WORKTREE = RD3.parents[2]
sys.path.insert(0, str(RD2 / "src"))
import structural_rd.rd2_experiments as r2ex  # noqa: E402
from structural_rd import pd2  # noqa: E402


def spec_load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def rel(a, b, eps=1e-30):
    return abs(a - b) / max(abs(b), eps)


def main():
    out = {"checks": {}, "values": {}}
    manifest = json.loads((RD2 / "manifest.json").read_text(encoding="utf-8"))
    bad = []
    norm_only = []
    for a in manifest["artifacts"]:
        p = RD2 / a["path"]
        if not p.exists():
            bad.append((a["path"], "missing"))
            continue
        raw = p.read_bytes()
        if hashlib.sha256(raw).hexdigest() == a["sha256"]:
            continue
        if hashlib.sha256(raw.replace(b"\r\n", b"\n")).hexdigest() == a["sha256"] or \
                hashlib.sha256(raw.replace(b"\r", b"")).hexdigest() == a["sha256"]:
            norm_only.append(a["path"])
        else:
            bad.append((a["path"], "hash_mismatch"))
    final_sha = manifest.get("final_sha_content")
    out["values"]["rd2_final_sha_content"] = final_sha
    out["values"]["rd2_expected_content_sha"] = "87a038b01454a0c0fd018088235ed67cfcc5816f"
    out["values"]["rd2_hash_normalized_only"] = norm_only
    out["checks"]["sha_and_hashes"] = {
        "status": "PASS" if (final_sha == "87a038b01454a0c0fd018088235ed67cfcc5816f" and not bad) else "FAIL",
        "bad_artifacts": bad,
        "line_ending_note": "RD-3 checkout may convert LF->CRLF; hashes verified raw/normalized",
    }
    base = json.loads((RD2 / "results" / "all_results.json").read_text(encoding="utf-8"))
    # 2. RD-2 mutation tests functions (no main, no writes to RD-2)
    tm = spec_load(RD2 / "tests" / "test_rd2.py", "rd2_test_oracles")
    mut = {}
    for name, fn in [("M6", tm.m6_wrong_gf_calibration),
                     ("M7", tm.m7_double_mass_interface),
                     ("M8", tm.m8_missed_reaction),
                     ("M9", tm.m9_artificial_damage_healing),
                     ("M10", tm.m10_lost_latent_heat),
                     ("M11", tm.m11_momentum_violation),
                     ("M12", tm.m12_wrong_surface_correction)]:
        try:
            fn()
            mut[name] = "CAUGHT"
        except Exception as e:
            mut[name] = f"FAIL: {e}"
    out["values"]["rd2_mutations"] = mut
    out["checks"]["rd2_mutations"] = {
        "status": "PASS" if all(v == "CAUGHT" for v in mut.values()) else "FAIL"}
    # 3. deterministic re-runs of key RD-2 numbers
    t0 = time.perf_counter()
    dx, delta = 0.04, 0.12
    mesh = r2ex._pd_mesh_cfg(dx, delta, strip=(0.6, 0.3), vertical=True)
    res, sim, cal = r2ex._pd_traction(mesh, dx, delta, corr=True, sigma_max=150e6,
                                      time_max=2.5e-3, dt_factor=0.05, max_steps=45000,
                                      notch_tip_y=0.15)
    pd_gf = res["G_f_nominal_J_m2"] / 1e3
    fem_r = r2ex._fem_damage_series(0.03, diag="/", notch_mode="slit")
    f_r = r2ex.run_f()
    out["values"]["fresh_wall_s"] = time.perf_counter() - t0
    cmp = {}

    def add_cmp(k, fresh, baseline_, tol=1e-6):
        cmp[k] = {"fresh": fresh, "rd2_stored": baseline_,
                  "rel_diff": rel(fresh, baseline_),
                  "status": "REPRODUCED" if rel(fresh, baseline_) <= tol else "MISMATCH"}
    stored_pd = [r for r in base["B"]["B_pd_series"]["measured"]["runs"]
                 if r.get("series") == "R" and abs(r.get("dx", 0) - 0.04) < 1e-9][0]
    add_cmp("B_PD_R_dx0.04_Gf_kJ_m2", pd_gf, stored_pd["G_f_nominal_kJ_m2"])
    stored_fem = [r for r in base["B"]["B_fem_damage_series"]["measured"]["runs"]
                  if r.get("series") == "F_primary" and abs(r.get("h", 0) - 0.03) < 1e-9][0]
    add_cmp("B_FEM_h0.03_Gf_kJ_m2", fem_r["G_f_nominal_kJ_m2"], stored_fem["G_f_nominal_kJ_m2"])
    add_cmp("F_Q_in_J", f_r["F1_heating_melting"]["measured"]["Q_in_J"],
            base["F"]["F1_heating_melting"]["measured"]["Q_in_J"])
    out["values"]["comparisons"] = cmp
    out["checks"]["deterministic_reproduction"] = {
        "status": "REPRODUCED" if all(v["status"] == "REPRODUCED" for v in cmp.values()) else "FAIL"}
    # 4. audit ledger/crack area/BC
    cp = base["B"]["B_objective_fracture_criterion"]["measured"]
    out["values"]["FAIL_B_preserved"] = {
        "pd_primary_R": cp["pd_primary_R"], "fem_primary": cp["fem_primary"],
        "pd_verdict": cp["pd_pass"], "fem_verdict": cp["fem_pass"]}
    out["checks"]["FAIL_B_preserved"] = {
        "status": "PASS" if (not cp["pd_pass"] and not cp["fem_pass"]) else "FAIL",
        "note": "RD-2 Gate B FAIL preserved: PD spread 31.1% mean +87%; FEM spread 12.8% mean +65%"}
    out["values"]["ledger_audit"] = {
        "PD_R_drift_rel": [r["drift_rel"] for r in base["B"]["B_pd_series"]["measured"]["runs"]
                           if r.get("series") == "R"][:3],
        "FEM_drift_rel": [r["drift_rel"] for r in base["B"]["B_fem_damage_series"]["measured"]["runs"]
                          if r.get("series") == "F_primary"],
        "crack_area_definition_RD2": "A_nominal=ligament*thickness (one crack plane; G_c=2*gamma_s); "
                                     "actual branched surface area not estimated in RD-2",
        "BC_PD": "symmetric traction + volume correction; displacement-BC control separately",
        "BC_FEM": "affine displacement grips (ux,uy affine with Poisson) + free top/bottom; drift ~1e-3",
        "units": "SI; thickness=1m",
    }
    out["checks"]["ledger_area_audit"] = {"status": "AUDITED"}
    outpath = RD3 / "results" / "rd2_reproduction.json"
    outpath.parent.mkdir(parents=True, exist_ok=True)
    outpath.write_text(json.dumps(out, indent=1, default=str), encoding="utf-8")
    print("wrote", outpath, {k: v["status"] for k, v in out["checks"].items()})
    print("comparisons", {k: v["status"] for k, v in cmp.items()})


if __name__ == "__main__":
    main()
