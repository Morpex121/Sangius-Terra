"""RD-2 oracle and mutation tests M6-M12 (CPU offline). Run from package dir:
    python tests/test_rd2.py
Writes results/mutations_rd2.json.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve()
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "src"))

from structural_rd import adaptive as ad  # noqa: E402
from structural_rd import fem  # noqa: E402
from structural_rd import hybrid  # noqa: E402
from structural_rd import pd2  # noqa: E402
from structural_rd import phase  # noqa: E402
from structural_rd.peridynamics import calibrate_pmb  # noqa: E402


def rel(a, b, eps=1e-30):
    return abs(a - b) / max(abs(b), eps)


# ---- oracles --------------------------------------------------------------

def oracle_gf_calibration(cal, target, tol=1e-5):
    # 360-angle average of |cos| has quadrature error ~3.5e-6 relative
    err = abs(cal["G_theory_mean"] - target) / target
    return err <= tol, err


def oracle_mass(total_mass, expected, tol=1e-12):
    err = rel(total_mass, expected)
    return err <= tol, err


def oracle_truss_balance(res, total_load):
    ry = sum(v[1] for v in res["reactions"].values())
    return rel(ry, total_load) <= 1e-9, ry


def oracle_damage_history(before, after, tol=1e-12):
    ok = (after["damage_max"] >= before["damage_max"] - tol and
          after["damage_integral"] >= before["damage_integral"] - tol and
          after["strength_min"] <= before["strength_min"] + tol * max(before["strength_min"], 1.0))
    return ok, {"d_before": before["damage_max"], "d_after": after["damage_max"],
                "s_before": before["strength_min"], "s_after": after["strength_min"]}


def oracle_phase_heat(result, mat, target_T, tol=1e-8):
    expected = mat.enthalpy_from_T(target_T) - mat.enthalpy_from_T(mat.T_init)
    err = rel(result["Q_in"], expected)
    return err <= tol, {"Q_in": result["Q_in"], "expected": expected, "rel_err": err}


def oracle_momentum(wave_res, tol=1e-9):
    # free bar internal forces only -> total momentum must be conserved
    return abs(wave_res["momentum_abs_change"]) <= tol * max(wave_res.get("E0", 1.0), 1e-30), wave_res["momentum_abs_change"]


def oracle_surface_stress_ratio(ratio, tol=0.05):
    return abs(ratio - 1.0) <= tol, ratio


# ---- mutations ------------------------------------------------------------

def m6_wrong_gf_calibration():
    dx, delta, E, Gc = 0.025, 0.075, 30e9, 300e3
    cal = pd2.calibration_fracture(dx, delta, E, Gc)
    ok, err = oracle_gf_calibration(cal, Gc)
    assert ok, f"positive control failed {err}"
    # mutation: s_c off by factor 2 -> energy (quadratic) off by 4
    cal_bad = dict(cal)
    cal_bad["G_theory_mean"] = cal["G_theory_mean"] * (cal["s_c"] * 2.0 / cal["s_c"]) ** 2
    cal_bad["G_theory_min"] = cal["G_theory_min"] * 4.0
    cal_bad["G_theory_max"] = cal["G_theory_max"] * 4.0
    cal_bad["s_c"] = cal["s_c"] * 2.0
    ok_bad, err_bad = oracle_gf_calibration(cal_bad, Gc)
    assert not ok_bad, "M6 not caught: wrong s_c accepted"
    return {"CAUGHT": True, "err_positive": err, "err_mutated": err_bad}


def m7_double_mass_interface():
    hyb = hybrid.HybridRod1D()
    exact = hyb.rho * hyb.A * hyb.L
    ok, err = oracle_mass(hyb.total_mass(), exact)
    assert ok, f"positive mass control failed {err}"
    bad = hybrid.HybridRod1D(interface_mass_bug=True)
    ok_bad, err_bad = oracle_mass(bad.total_mass(), exact)
    assert not ok_bad, "M7 not caught: doubled interface mass accepted"
    return {"CAUGHT": True, "err_positive": err, "err_mutated": err_bad,
            "extra_mass_kg": bad.total_mass() - exact}


def m8_missed_reaction():
    nodes, elements, bottom, top = fem.build_bridge()
    loads = {bottom[1]: (0.0, -100e3), bottom[3]: (0.0, -100e3)}
    sup = {bottom[0]: "pin", bottom[2]: "roller_y", bottom[4]: "roller_y"}
    r = fem.truss_solve(nodes, elements, sup, loads)
    ok, ry = oracle_truss_balance(r, 200e3)
    assert ok, ry
    rb = dict(r)
    rb["reactions"] = {k: v for k, v in r["reactions"].items() if k != bottom[2]}
    ok_bad, ry_bad = oracle_truss_balance(rb, 200e3)
    assert not ok_bad, "M8 not caught"
    return {"CAUGHT": True, "sumRy_positive": ry, "sumRy_mutated": ry_bad}


def m9_artificial_damage_healing():
    fine = ad.make_fine_chain(n=20)
    fine[10].fine.damage = 0.6
    inv_b = ad.invariants(fine)
    coarse = ad.coarsen(fine, 8, 16)
    bad = ad.refine(coarse, 8, damage_reset_bug=True)
    inv_bad = ad.invariants(bad)
    ok_bad, info_bad = oracle_damage_history(inv_b, inv_bad)
    assert not ok_bad, f"M9 not caught {info_bad}"
    good = ad.refine(coarse, 8, damage_reset_bug=False)
    ok_pos, info_pos = oracle_damage_history(inv_b, ad.invariants(good))
    assert ok_pos, info_pos
    return {"CAUGHT": True, "mutated": info_bad, "positive": info_pos}


def m10_lost_latent_heat():
    mat = phase.PhaseMaterial()
    res = phase.simulate_phase(mat, mode="heat_to_liquid")
    ok, info = oracle_phase_heat(res, mat, 1100.0)
    assert ok, info
    # mutation: latent heat dropped (Lf=0)
    bad_mat = phase.PhaseMaterial(L_f=0.0)
    res_bad = phase.simulate_phase(bad_mat, mode="heat_to_liquid")
    ok_bad, info_bad = oracle_phase_heat(res_bad, mat, 1100.0)
    assert not ok_bad, f"M10 not caught {info_bad}"
    return {"CAUGHT": True, "positive": info, "mutated": info_bad,
            "missing_latent_J": info["expected"] - res_bad["Q_in"]}


def m11_momentum_violation():
    hyb = hybrid.HybridRod1D()
    w = hyb.run_wave(t_end=1.3e-4, v0=1e-3, x0=0.3, w=0.06)
    ok, d = oracle_momentum(w)
    assert ok, f"positive momentum control failed {d}"
    hb = hybrid.HybridRod1D()
    wb = hb.run_wave(t_end=1.3e-4, v0=1e-3, x0=0.3, w=0.06, asym_bug=True)
    ok_bad, db = oracle_momentum(wb)
    assert not ok_bad, f"M11 not caught {db}"
    return {"CAUGHT": True, "positive_dp": d, "mutated_dp": db}


def m12_wrong_surface_correction():
    dx, delta, L, E, eps = 0.025, 0.075, 0.5, 30e9, 0.002
    mesh = pd2.build_strip2(L, L, dx, delta)
    X = mesh["X"]
    x0, x1 = X[:, 0].min(), X[:, 0].max()
    y0, y1 = X[:, 1].min(), X[:, 1].max()
    bw = 0.6 * dx
    left = X[:, 0] <= x0 + bw
    right = X[:, 0] >= x1 - bw
    fixed = {}
    for n in np.where(left)[0]:
        fixed[2 * int(n)] = 0.0
    for n in np.where(right)[0]:
        fixed[2 * int(n)] = eps * (x1 - x0)
    n0 = int(np.argmin(np.sum((X - np.array([x0, 0.5 * (y0 + y1)])) ** 2, axis=1)))
    fixed[2 * n0 + 1] = 0.0
    cal = calibrate_pmb(dx, delta, E)
    nbr = pd2.neighbor_table_for_lattice(dx, delta)[1]
    m_full = float(np.sum(nbr * nbr * mesh["V"][0]))
    intr = ((X[:, 0] > 0.15) & (X[:, 0] < 0.35) & (X[:, 1] > 0.15) & (X[:, 1] < 0.35))

    def ratio_for(sc):
        res = pd2.solve_bond_based_linear(mesh, cal["c"], fixed, surface_correction=sc)
        sim = pd2.PDStrip2(mesh, 2500.0, cal["c"], 1e9, surface_correction=sc)
        sim.y = X + res["u"]
        sig = sim.virial_stress()
        return float(np.mean(sig[intr, 0]) / (E * eps))

    good = ratio_for({"mode": "volume_stiffness", "m_full": m_full})
    ok, r = oracle_surface_stress_ratio(good)
    assert ok, f"positive surface correction control failed ratio={r}"
    bad = ratio_for({"mode": "volume_stiffness", "m_full": m_full, "corrupt_factor": 2.0})
    ok_bad, rb = oracle_surface_stress_ratio(bad)
    assert not ok_bad, f"M12 not caught ratio={rb}"
    return {"CAUGHT": True, "ratio_positive": good, "ratio_mutated": bad}


def main():
    tests = {
        "M6_wrong_gf_calibration": m6_wrong_gf_calibration,
        "M7_double_mass_interface": m7_double_mass_interface,
        "M8_missed_reaction": m8_missed_reaction,
        "M9_artificial_damage_healing": m9_artificial_damage_healing,
        "M10_lost_latent_heat": m10_lost_latent_heat,
        "M11_momentum_violation": m11_momentum_violation,
        "M12_wrong_surface_correction": m12_wrong_surface_correction,
    }
    results = {}
    errors = []
    for name, fn in tests.items():
        try:
            results[name] = {"status": "CAUGHT", "detail": fn()}
        except AssertionError as e:
            results[name] = {"status": "FAIL", "error": str(e)}
            errors.append((name, str(e)))
        except Exception as e:
            results[name] = {"status": "ERROR", "error": repr(e)}
            errors.append((name, repr(e)))
    outdir = ROOT / "results"
    outdir.mkdir(exist_ok=True)
    (outdir / "mutations_rd2.json").write_text(json.dumps(results, indent=1, default=str),
                                               encoding="utf-8")
    for k, v in results.items():
        print(k, v["status"], v.get("error", ""))
    if errors:
        print("ERRORS", errors)
        sys.exit(1)
    print("ALL RD-2 ORACLE/MUTATION TESTS PASSED")


if __name__ == "__main__":
    main()
