"""Fast standalone tests/oracles for STRUCTURAL-REFERENCE-RD-1 (CPU only)."""
from __future__ import annotations

import json
import math
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

from structural_ref import connectivity as conn, fem, lattice as lat, lifecycle as life, nodebeam as nb, oracles as orc, peridynamics as pd  # noqa: E402

E = 30e9
NU = 1.0 / 3.0
GC = 300e3
SIGMA0 = 30e6


def check_one_element():
    rows = []
    ok = True
    eps0 = SIGMA0 / E
    for h in (0.05, 0.03, 0.02):
        epsc = fem.epsc_from_energy_consistency(E, eps0, GC, h)
        d = orc.exact_one_element_dissipation(E, eps0, epsc)
        target = GC / h
        rel_closed = abs(d["closed_form"] - target) / target
        ok_h = rel_closed <= 1e-12 and d["rel_diff"] <= 1e-10
        rows.append({"h": h, "epsc": epsc, "closed_form": d["closed_form"], "target": target, "rel_closed": rel_closed, "simpson_rel_diff": d["rel_diff"], "ok": ok_h})
        ok = ok and ok_h
    return {"name": "one_element_dissipation_energy_consistency", "pass": ok, "rows": rows}


def check_affine():
    l = lat.affine_patch_test()
    f = fem.fem_affine_patch_test()
    p = pd.pd_affine_patch_test()
    ok = all(r["displacement_rel_error"] <= 1e-10 and r["stress_rel_error"] <= 1e-8 and r["rigid_motion_stress_rel"] <= 1e-12 for r in (l, f, p))
    return {"name": "affine_patch_models", "pass": bool(ok), "details": {
        "lattice": {k: l[k] for k in ("displacement_rel_error", "stress_rel_error", "rigid_motion_stress_rel")},
        "fem": {k: f[k] for k in ("displacement_rel_error", "stress_rel_error", "rigid_motion_stress_rel")},
        "pd": {k: p[k] for k in ("displacement_rel_error", "stress_rel_error", "rigid_motion_stress_rel")},
    }}


def check_collision():
    c = life.disk_collision(2.0, 1.0, 0.5, 0.5, np.array([0.0, 0.0]), np.array([5.0, 0.0]), np.array([1.0, 0.0]), np.array([-3.0, 0.0]), e=0.8)
    ok = c["collided"] and c["p_conserved_rel"] <= 1e-12 and c["KE_loss_rel_error"] <= 1e-10 and abs(c["penetration_m"]) <= 1e-9
    return {"name": "disk_collision_identity", "pass": bool(ok), "details": {k: c[k] for k in ("p_conserved_rel", "KE_loss_pred", "KE_loss_actual", "KE_loss_rel_error", "penetration_m")}}


def check_fragment_conservation():
    x = np.array([[0.0, 0.0], [1.0, 0.2], [0.1, 1.0], [1.3, 1.1]])
    v = np.array([[0.5, -0.2], [1.0, 0.4], [-0.3, 0.7], [0.2, -0.5]])
    m = np.array([1.0, 2.0, 1.5, 0.8])
    edges = np.array([[0, 1], [2, 3]])
    cons = life.conservation_from_edges(x, v, m, edges)
    ok = cons["n_fragments"] == 2 and cons["mass_rel_error"] <= 1e-12 and cons["p_rel_error"] <= 1e-12 and cons["L_rel_error"] <= 1e-12
    return {"name": "fragment_conservation", "pass": bool(ok), "details": {k: cons[k] for k in ("n_fragments", "mass_rel_error", "p_rel_error", "L_rel_error", "com_rel_error")}}


def check_connectivity_small():
    n = 12
    edges = np.array([[i, i + 1] for i in range(n - 1)], dtype=int)
    loc = conn.LocalGraphConnectivity(n, edges)
    loc.remove_edge(5, 6)
    full, nc = conn.components_full(n, np.array([[i, i + 1] for i in range(n - 1) if i != 5]))
    ok_g = loc.ncomp == 2 and nc == 2 and np.array_equal(conn.canonical_partition(loc.comp), conn.canonical_partition(full))
    # voxel 5x5x5 solid, remove full x=2 plane (25 voxels) -> two components
    mask = np.ones((5, 5, 5), dtype=bool)
    vloc = conn.LocalVoxelConnectivity(mask)
    for y in range(5):
        for z in range(5):
            vloc.remove(2, y, z)
    fullv, ncv = conn.voxel_full_components(vloc.active)
    ok_v = vloc.ncomp == 2 and ncv == 2 and np.array_equal(vloc.canonical(), _canon(fullv))
    return {"name": "connectivity_partition_small", "pass": bool(ok_g and ok_v), "details": {"graph_ok": bool(ok_g), "voxel_ok": bool(ok_v), "voxel_ncomp": vloc.ncomp}}


def _canon(lab):
    out = np.full_like(lab, -1)
    for l in np.unique(lab):
        if l < 0:
            continue
        idx = np.nonzero(lab == l)
        out[idx] = int(np.ravel_multi_index(idx, lab.shape).min())
    return out


def check_lifecycle():
    lm = life.LifecycleManager(sleep_speed=0.1, sleep_dwell=5, wake_impulse=0.5)
    b = lm.add_body("b", 2.0, 0.1, [0.0, 1.0], [0.4, 0.0], state="static")
    s0 = b.state
    s1 = lm.break_support("b")
    for _ in range(1000):
        lm.step(0.01)
        if b.state == "sleeping":
            break
    s_sleep = b.state
    upd = b.updates
    lm.step(0.01)
    zero_updates = b.updates == upd
    s_wake = lm.apply_impulse("b", [0.0, 1.0])
    ok = s0 == "static" and s1 == "dynamic" and s_sleep == "sleeping" and zero_updates and s_wake == "dynamic"
    return {"name": "lifecycle_static_dynamic_sleep_wake", "pass": bool(ok), "details": {"s0": s0, "s1": s1, "sleep": s_sleep, "zero_updates_while_sleep": bool(zero_updates), "wake": s_wake}}


def check_impact_small():
    r = nb.run_impact(a=0.02, v_impact=150.0, dt_factor=1.0, n_steps=400, break_strain=0.02)
    ok = r["bonds_broken"] > 0 and r["fragments"] >= 2 and r["E_frac_J"] > 0 and r["closure_rel"] <= 1e-3
    return {"name": "impact_fracture_energy_closure", "pass": bool(ok), "details": {k: r[k] for k in ("bonds_broken", "fragments", "E_frac_J", "closure_rel", "momentum_rel_error")}}


def main() -> int:
    checks = [check_one_element(), check_affine(), check_collision(), check_fragment_conservation(), check_connectivity_small(), check_lifecycle(), check_impact_small()]
    ok = all(c["pass"] for c in checks)
    out_path = ROOT / "results" / "raw" / "tests.json"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out = {"status": "PASS" if ok else "FAIL", "checks": checks}
    out_path.write_text(json.dumps(out, indent=2, ensure_ascii=True) + "\n", encoding="utf-8", newline="\n")
    for c in checks:
        print(("PASS" if c["pass"] else "FAIL"), c["name"])
    print("OVERALL", out["status"])
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
