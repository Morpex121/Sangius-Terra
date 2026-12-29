from __future__ import annotations

from typing import Any

from .active import hot_grid
from .coarse import closure_rel, coarsen, make_fine_chain, max_coarse_temp_error, refine, totals
from .common import Refused, max_abs_diff, measure_ms, peak_bytes, rel_err
from .exp_common import _tstats
from .gas import GasChain, GasVolume
from .reaction import Reactor
from .thermal import OpenThermalBoundary

def _grid_run(nx: int, ny: int, steps: int, chunk: int, active: bool, drop: bool = False):
    g = hot_grid(nx, ny, chunk)
    if active:
        edges, frac = g.run_active(steps, chunk, drop_boundary_mutation=drop)
        return g, edges, frac
    edges = g.run_full(steps)
    return g, edges, None


def _time_grid(nx: int, ny: int, steps: int, chunk: int, active: bool) -> dict:
    def fn():
        g = hot_grid(nx, ny, chunk)
        if active:
            return g.run_active(steps, chunk)
        return g.run_full(steps)
    return _tstats(measure_ms(fn))


def run_e7() -> dict[str, Any]:
    sweep = {}
    for nx, ny in ((16, 16), (32, 32), (64, 64)):
        chunk = 8
        g_full, full_edges, _ = _grid_run(nx, ny, 10, chunk, active=False)
        g_act, act_edges, frac = _grid_run(nx, ny, 10, chunk, active=True)
        diff = max_abs_diff(g_full.temps, g_act.temps)
        sweep[f"{nx}x{ny}"] = {
            "full_edges": full_edges, "active_edges": act_edges,
            "work_reduction": full_edges / max(act_edges, 1),
            "avg_active_chunk_fraction": frac, "max_state_diff_K": diff,
            "full_p50_ms": _time_grid(nx, ny, 10, chunk, False)["p50_ms"],
            "active_p50_ms": _time_grid(nx, ny, 10, chunk, True)["p50_ms"],
        }
    g_mut, _, _ = _grid_run(64, 64, 10, 8, active=True, drop=True)
    g_full, _, _ = _grid_run(64, 64, 10, 8, active=False)
    mut_diff = max_abs_diff(g_full.temps, g_mut.temps)
    main = sweep["64x64"]
    full_t = _time_grid(64, 64, 10, 8, False)
    act_t = _time_grid(64, 64, 10, 8, True)
    p50_ratio = act_t["p50_ms"] / max(full_t["p50_ms"], 1e-12)
    checks = {
        "full_active_diff_K_max_1e-12": main["max_state_diff_K"] <= 1e-12,
        "work_reduction_min_5": main["work_reduction"] >= 5.0,
        "active_chunk_fraction_max_0.25": main["avg_active_chunk_fraction"] <= 0.25,
        "active_p50_ratio_max_0.5": p50_ratio <= 0.5,
        "drop_boundary_mutation_fails": mut_diff > 1e-12,
    }
    return {
        "id": "E7", "name": "active_chunks_vs_full",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {"sweep": sweep, "main_p50_ratio": p50_ratio,
                     "drop_boundary_mutation_diff_K": mut_diff},
        "timing": {"full_64": full_t, "active_64": act_t},
    }


def _e8_case(n: int) -> dict:
    fine = make_fine_chain(n)
    before = totals(fine)
    coarse = coarsen(fine, 2)
    c_closure = closure_rel(before, totals(coarse))
    refined = refine(coarse, 2)
    r_closure = closure_rel(before, totals(refined))
    coarse_err = max_coarse_temp_error(coarse, fine, 2)
    gradient_loss = max(abs(a.temperature() - b.temperature()) for a, b in zip(fine, refined))
    return {"n": n, "fine_closure": c_closure, "refine_closure": r_closure, "coarse_temp_error_K": coarse_err,
            "refined_gradient_loss_K": gradient_loss, "before": before}


def run_e8() -> dict[str, Any]:
    sweep = {}
    for n in (64, 256, 1024):
        sweep[str(n)] = _e8_case(n)
    # homogeneous roundtrip
    hom = make_fine_chain(64)
    for v in hom:
        v.H_J = v.heat_capacity_J_K * 350.0
    hom_coarse = coarsen(hom, 2)
    hom_ref = refine(hom_coarse, 2)
    max_rt = max(abs(a.temperature() - b.temperature()) for a, b in zip(hom, hom_ref))
    # remainder mutation on odd length
    odd = make_fine_chain(65)
    odd_before = totals(odd)
    mut_coarse = coarsen(odd, 2, drop_remainder=True)
    mut_rel = rel_err(totals(mut_coarse)["mass"], odd_before["mass"])
    mut_res, peak = peak_bytes(lambda: _e8_case(1024))
    timing = _tstats(measure_ms(lambda: _e8_case(1024)))
    max_rel = 0.0
    for row in sweep.values():
        for k in ("mass", "volume", "enthalpy"):
            max_rel = max(max_rel, row["fine_closure"][k], row["refine_closure"][k])
        for v in row["fine_closure"]["species"].values():
            max_rel = max(max_rel, v)
        for v in row["refine_closure"]["species"].values():
            max_rel = max(max_rel, v)
    checks = {
        "mass_rel_max_1e-12": max(row["fine_closure"]["mass"] for row in sweep.values()) <= 1e-12
                               and max(row["refine_closure"]["mass"] for row in sweep.values()) <= 1e-12,
        "volume_rel_max_1e-15": max(row["fine_closure"]["volume"] for row in sweep.values()) <= 1e-15
                                 and max(row["refine_closure"]["volume"] for row in sweep.values()) <= 1e-15,
        "species_rel_max_1e-12": max(max(row["fine_closure"]["species"].values()) for row in sweep.values()) <= 1e-12
                                 and max(max(row["refine_closure"]["species"].values()) for row in sweep.values()) <= 1e-12,
        "enthalpy_rel_max_1e-12": max(row["fine_closure"]["enthalpy"] for row in sweep.values()) <= 1e-12
                                  and max(row["refine_closure"]["enthalpy"] for row in sweep.values()) <= 1e-12,
        "homogeneous_roundtrip_rel_max_1e-12": max_rt / 350.0 <= 1e-12,
        "drop_remainder_mutation_fails": mut_rel > 1e-12,
    }
    return {
        "id": "E8", "name": "fine_coarse_conservative_transfer",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {"sweep": sweep, "max_rel_closure": max_rel,
                     "homogeneous_roundtrip_temp_error_K": max_rt,
                     "mutation_remainder_mass_rel": mut_rel,
                     "coarse_temp_error_K": {str(n): sweep[str(n)]["coarse_temp_error_K"] for n in (64, 256, 1024)},
                     "coarse_temp_error_note": "H/C weighted-mean identity, not an accuracy metric; use refined_gradient_loss_K",
                     "refined_gradient_loss_K": {str(n): sweep[str(n)]["refined_gradient_loss_K"] for n in (64, 256, 1024)},
                     "peak_tracemalloc_bytes": peak},
        "timing": {"n1024": timing},
    }


def run_e9() -> dict[str, Any]:
    results: dict[str, bool] = {}
    hash_unchanged: dict[str, bool] = {}
    # negative mass
    g = GasChain(["N2"], [GasVolume(1.0, {"N2": 1.0}, 300.0)], 1e-4)
    h0 = g.state_hash()
    ok = False
    try:
        g.inject(0, "N2", -0.1, "neg", g.generation)
    except Refused as e:
        ok = e.code == "NEGATIVE_MASS"
    hash_unchanged["negative_mass"] = g.state_hash() == h0
    results["negative_mass"] = ok and hash_unchanged["negative_mass"]
    # gas nonfinite
    h0 = g.state_hash()
    g_nf_ok = False
    try:
        g.inject(0, "N2", float("nan"), "gnf", g.generation)
    except Refused as e:
        g_nf_ok = e.code == "NONFINITE_INPUT"
    hash_unchanged["gas_nonfinite"] = g.state_hash() == h0
    results["gas_nonfinite"] = g_nf_ok and hash_unchanged["gas_nonfinite"]
    # duplicate event (no double heat)
    r = Reactor({"CH4": 1.0, "O2": 2.0})
    r.add_heat_direct(100.0, "h1", r.generation)
    h = r.state_hash()
    dup_ok = False
    try:
        r.add_heat_direct(100.0, "h1", r.generation)
    except Refused as e:
        dup_ok = e.code == "DUPLICATE_EVENT"
    hash_unchanged["duplicate_event"] = r.state_hash() == h
    results["duplicate_event"] = dup_ok and hash_unchanged["duplicate_event"] and r.heat_total_J == 100.0
    # stale generation
    h = r.state_hash()
    stale_ok = False
    try:
        r.add_heat_direct(1.0, "h2", r.generation + 1)
    except Refused as e:
        stale_ok = e.code == "STALE_EVENT"
    hash_unchanged["stale_generation"] = r.state_hash() == h
    results["stale_generation"] = stale_ok and hash_unchanged["stale_generation"]
    # closed boundary: zero conductance and no edges
    b = OpenThermalBoundary(capacity_J_K=10000.0, temperature_K=300.0, reservoir_K=400.0, conductance_W_K=0.0)
    for _ in range(100):
        b.step(0.5)
    results["closed_boundary"] = b.boundary_energy_J == 0.0 and b.temperature_K == 300.0
    # open boundary exact ledger
    b = OpenThermalBoundary(capacity_J_K=10000.0, temperature_K=300.0, reservoir_K=400.0, conductance_W_K=5.0)
    t0 = b.temperature_K
    for _ in range(1000):
        b.step(0.5)
    interior = 10000.0 * (b.temperature_K - t0)
    res_rel = rel_err(interior, b.boundary_energy_J)
    results["open_boundary"] = res_rel <= 1e-10 and abs(b.boundary_energy_J) > 0.0
    # nonfinite (reactor heat path)
    h = r.state_hash()
    nonfinite_ok = False
    try:
        r.add_heat_direct(float("nan"), "nf", r.generation)
    except Refused as e:
        nonfinite_ok = e.code == "NONFINITE_INPUT"
    hash_unchanged["nonfinite"] = r.state_hash() == h
    results["nonfinite"] = nonfinite_ok and hash_unchanged["nonfinite"]
    checks = {
        "all_cases_true": all(results.values()),
        "open_boundary_rel_max_1e-10": res_rel <= 1e-10,
        "rejection_state_hash_unchanged": all(hash_unchanged.values()),
    }
    return {
        "id": "E9", "name": "negative_edge_environment",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {"case_results": results, "rejection_hash_unchanged": hash_unchanged,
                     "open_boundary_rel": res_rel, "open_boundary_energy_J": b.boundary_energy_J},
    }
