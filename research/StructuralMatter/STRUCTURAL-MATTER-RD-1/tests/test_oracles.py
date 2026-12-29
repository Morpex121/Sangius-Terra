"""Oracle and mutation tests (CPU offline, no UE).

Run: python tests/test_oracles.py
Writes results/mutations.json with M1..M5 CAUGHT/PASS statuses.
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve()
ROOT = HERE.parents[1]  # Game/docs/STRUCTURAL-MATTER-RD-1
sys.path.insert(0, str(ROOT / "src"))

from structural_rd import adaptive as ad  # noqa: E402
from structural_rd import catalog as cat  # noqa: E402
from structural_rd import contact as ct  # noqa: E402
from structural_rd import fem  # noqa: E402
from structural_rd import peridynamics as pd  # noqa: E402

SPEC_CATALOG = {
    "Iron": (7874, 130.810e9, 1.658e-05, 516.90e6, 518, 80),
    "Copper": (8960, 217.426e9, 2.476e-05, 374.90e6, 889, 401),
    "Granite": (2700, 38.424e9, 5.073e-06, 15.78e6, 769, 2.5),
    "Basalt": (2950, 60.608e9, 7.568e-06, 17.49e6, 852, 1.7),
    "Limestone": (2600, 42.032e9, 5.479e-06, 10.83e6, 783, 1.7),
    "Sandstone": (2300, 69.184e9, 8.533e-06, 9.00e6, 884, 1.6),
    "Acacia": (850, 8.012e9, 2.602e-05, 119.21e6, 1361, 0.175),
    "Oak": (873, 10.660e9, 3.132e-05, 106.50e6, 1502, 0.175),
    "Water": (1000, 0.0, 3.501e-04, 0.0, 2217, 0.6),
}


def _rel(a, b, eps=1e-30):
    return abs(a - b) / max(abs(b), eps)


def test_catalog_slice():
    c = cat.load_catalog()
    # DATA-COUNT-FREE: no pinned row/category counts here; observed counts recorded only.
    assert len(c["rows"]) > 0 and len(c["categories"]) > 0
    sl = cat.required_slice(c)
    for mid, (dens, E, alpha, ten, cp, kth) in SPEC_CATALOG.items():
        m = sl[mid]
        assert _rel(m["density_kgm3"], dens) < 1e-12, mid
        assert _rel(m["young_modulus_pa"], E) < 1e-9 or (E == 0 and m["young_modulus_pa"] == 0), mid
        assert _rel(m["thermal_expansion_1perk"], alpha) < 1e-9, mid
        assert _rel(m["tensile_strength_pa"], ten) < 1e-9 or (ten == 0 and m["tensile_strength_pa"] == 0), mid
        assert _rel(m["cp_solid_jkgk"], cp) < 1e-9, mid
        assert _rel(m["kth_wmk"], kth) < 1e-9, mid
    return {"observed_rows": len(c["rows"]), "observed_categories": len(c["categories"]),
            "slice_rows_checked": len(SPEC_CATALOG)}


# ---------------------------------------------------------------------------
# Oracles
# ---------------------------------------------------------------------------

def oracle_pd_mass(sim, rho_stated):
    """Mass ledger: particle mass must equal rho_stated * V."""
    err = float(np.max(np.abs(sim.m - rho_stated * sim.V) / (rho_stated * sim.V)))
    return err <= 1e-12, err


def oracle_truss_balance(res, loads, supports, total_load_magnitude=None):
    ry = sum(v[1] for v in res["reactions"].values())
    if total_load_magnitude is None:
        # downward loads along y
        total_load_magnitude = -sum(fy for (fx, fy) in loads.values())
    sum_ok = _rel(ry, total_load_magnitude) <= 1e-9
    return sum_ok, {"sum_Ry": ry, "total_load": total_load_magnitude}


def oracle_contact_energy(Jn, Jt, dKE, tol=1e-12):
    """Passive restitution cannot create kinetic energy: dKE <= 0 (+tol)."""
    return dKE <= tol, {"dKE": float(dKE), "tolerance": tol}


def oracle_damage_history(before, after, tol=1e-12):
    ok = (after["damage_max"] >= before["damage_max"] - tol and
          after["damage_integral"] >= before["damage_integral"] - tol and
          after["strength_min"] <= before["strength_min"] + tol * max(before["strength_min"], 1.0))
    return ok, {"damage_before": before["damage_max"], "damage_after": after["damage_max"],
                "strength_before": before["strength_min"], "strength_after": after["strength_min"]}


# ---------------------------------------------------------------------------
# Mutation tests
# ---------------------------------------------------------------------------

def mutation_m1_wrong_units_or_density():
    """M1: density/unit error (x1000) must be caught by mass ledger oracle."""
    rho = 2500.0
    cal = pd.calibrate_pmb(0.025, 0.075, 30e9)
    mesh = pd.build_strip(0.1, 0.08, 0.025, 0.075)
    sim = pd.PDStrip(mesh, rho, cal["c"], 0.02)
    ok, err = oracle_pd_mass(sim, rho)
    assert ok, f"positive control failed: {err}"
    # mutate: wrong density/unit interpretation applied to particle masses
    sim_bad = pd.PDStrip(mesh, rho * 1000.0, cal["c"], 0.02)
    ok_bad, err_bad = oracle_pd_mass(sim_bad, rho)
    assert not ok_bad, "mutation not caught: density x1000 accepted"
    # also dimensional scaling oracle on FEM: wrong E by 1000x
    _, _, _, u_base, _, _ = _fem_uniaxial(70e9, 100e6)
    _, _, _, u_bad, _, _ = _fem_uniaxial(70e6, 100e6)
    caught_scale = not _rel(np.max(np.abs(u_bad)), np.max(np.abs(u_base))) <= 1e-12
    assert caught_scale
    return {"CAUGHT": True, "mass_err_positive": err, "mass_err_mutated": err_bad,
            "unit_scaling_caught": caught_scale}


def _fem_uniaxial(E, sigma):
    nodes, tets = fem.box_mesh(1.0, 1.0, 1.0, 2, 1, 1)
    K, D = fem.assemble_stiffness(nodes, tets, E, 0.33)
    f = fem.traction_loads(nodes, tets, 0, 1.0, np.array([sigma, 0.0, 0.0]))
    left = np.where(np.isclose(nodes[:, 0], 0.0))[0]
    origin = int(np.argmin(np.sum(nodes ** 2, axis=1)))
    cand = left[np.isclose(nodes[left, 2], 0.0)]
    n_y = int(cand[np.argmax(nodes[cand, 1])])
    fixed = sorted(set([3 * int(n) for n in left] + [3 * origin + 1, 3 * origin + 2, 3 * n_y + 2]))
    u, R = fem.solve_dirichlet(K, f, fixed)
    return u, None, None, u.reshape(-1, 3), nodes, tets


def mutation_m2_mass_loss():
    """M2: mass loss in adaptive coarsen must be caught by mass invariant."""
    fine = ad.make_fine_chain(n=32)
    inv_b = ad.invariants(fine)
    coarse = ad.coarsen(fine, 8, 24, mass_loss_fraction=0.01)
    inv_a = ad.invariants(coarse)
    caught = _rel(inv_a["mass"], inv_b["mass"]) > 1e-12
    assert caught, "mutation not caught: 1% mass loss accepted"
    # positive control
    ok_b = ad.coarsen(fine, 8, 24)
    assert _rel(ad.invariants(ok_b)["mass"], inv_b["mass"]) <= 1e-12
    return {"CAUGHT": True, "mass_rel_err_mutated": _rel(inv_a["mass"], inv_b["mass"]),
            "mass_err_positive": _rel(ad.invariants(ok_b)["mass"], inv_b["mass"])}


def mutation_m3_missed_reaction():
    """M3: dropped support reaction must be caught by truss equilibrium oracle."""
    nodes, elements, bottom, top = fem.build_bridge()
    loads = {bottom[1]: (0.0, -100e3), bottom[3]: (0.0, -100e3)}
    sup = {bottom[0]: "pin", bottom[2]: "roller_y", bottom[4]: "roller_y"}
    r = fem.truss_solve(nodes, elements, sup, loads)
    ok, info = oracle_truss_balance(r, loads, sup)
    assert ok, info
    # mutate: forget the middle support reaction
    r_bad = dict(r)
    r_bad["reactions"] = {k: v for k, v in r["reactions"].items() if k != bottom[2]}
    ok_bad, info_bad = oracle_truss_balance(r_bad, loads, sup)
    assert not ok_bad, "mutation not caught: missing reaction accepted"
    return {"CAUGHT": True, "sum_Ry_positive": info["sum_Ry"],
            "sum_Ry_mutated": info_bad["sum_Ry"]}


def mutation_m4_energy_creation():
    """M4: restitution e>1 creates energy; energy ledger oracle must catch it."""
    b1 = ct.make_disk(2.0, 0.1, [-1.0, 0.0], [5.0, 0.0])
    b2 = ct.make_disk(1.0, 0.1, [1.0, 0.0], [-3.0, 0.0])
    Jn, Jt, dKE = ct.resolve_disk_contact(b1, b2, [1.0, 0.0], e=1.2, mu=0.0)
    ok_bad, info_bad = oracle_contact_energy(Jn, Jt, dKE)
    assert not ok_bad, f"mutation not caught: e=1.2 created energy dKE={dKE}"
    b1 = ct.make_disk(2.0, 0.1, [-1.0, 0.0], [5.0, 0.0])
    b2 = ct.make_disk(1.0, 0.1, [1.0, 0.0], [-3.0, 0.0])
    Jn2, Jt2, dKE2 = ct.resolve_disk_contact(b1, b2, [1.0, 0.0], e=0.8, mu=0.0)
    ok_pos, info_pos = oracle_contact_energy(Jn2, Jt2, dKE2)
    assert ok_pos, info_pos
    return {"CAUGHT": True, "dKE_mutated": float(dKE), "dKE_positive": float(dKE2)}


def mutation_m5_lost_damage_history():
    """M5: damage reset on refine must be caught by monotonicity oracle."""
    fine = ad.make_fine_chain(n=20)
    fine[10].fine.damage = 0.6
    inv_b = ad.invariants(fine)
    coarse = ad.coarsen(fine, 8, 16)
    segs_bad = ad.refine(coarse, 8, damage_reset_bug=True)
    inv_bad = ad.invariants(segs_bad)
    ok_bad, info_bad = oracle_damage_history(inv_b, inv_bad)
    assert not ok_bad, f"mutation not caught: damage reset accepted {info_bad}"
    segs_ok = ad.refine(coarse, 8, damage_reset_bug=False)
    inv_ok = ad.invariants(segs_ok)
    ok_pos, info_pos = oracle_damage_history(inv_b, inv_ok)
    assert ok_pos, info_pos
    return {"CAUGHT": True, "before": info_bad, "positive": info_pos}


def main():
    results = {}
    errors = []
    tests = {
        "catalog_slice": test_catalog_slice,
        "M1_wrong_units_or_density": mutation_m1_wrong_units_or_density,
        "M2_mass_loss": mutation_m2_mass_loss,
        "M3_missed_reaction": mutation_m3_missed_reaction,
        "M4_energy_creation": mutation_m4_energy_creation,
        "M5_lost_damage_history": mutation_m5_lost_damage_history,
    }
    for name, fn in tests.items():
        try:
            res = fn()
            results[name] = {"status": "CAUGHT" if name.startswith("M") else "PASS",
                             "detail": res}
        except AssertionError as e:
            results[name] = {"status": "FAIL", "error": str(e)}
            errors.append((name, str(e)))
        except Exception as e:
            results[name] = {"status": "ERROR", "error": repr(e)}
            errors.append((name, repr(e)))
    outdir = ROOT / "results"
    outdir.mkdir(exist_ok=True)
    with open(outdir / "mutations.json", "w", encoding="utf-8") as f:
        json.dump(results, f, indent=1, default=str)
    for k, v in results.items():
        print(k, v["status"])
    if errors:
        print("ERRORS:", errors)
        sys.exit(1)
    print("ALL ORACLE/MUTATION TESTS PASSED")


if __name__ == "__main__":
    main()
