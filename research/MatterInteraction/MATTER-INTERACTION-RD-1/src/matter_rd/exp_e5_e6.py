from __future__ import annotations

from typing import Any

from .common import max_abs_diff, measure_ms
from .exp_common import _tstats
from .order import ArchivedChain, NaiveInplaceChain, initial_temps, make_orders, state_hash
from .reaction import CP_MOLAR, FireCascade, GasCell

def _make_cascade(o2: float = 0.30, hot: bool = True) -> FireCascade:
    cells = []
    for i in range(12):
        moles = {"CH4": 0.15, "O2": o2, "N2": 5.0, "CO2": 0.0, "H2O": 0.0}
        c = sum(n * CP_MOLAR[s] for s, n in moles.items())
        t = 900.0 if (hot and i == 0) else 300.0
        cells.append(GasCell(volume_m3=0.001, moles=moles, U_J=c * t, temperature_K=t))
    return FireCascade(cells=cells, edge_G_W_K=10.0, dt_s=0.02, t_ign_K=600.0, rate_cap_per_s=5.0)


def _run_cascade(cas: FireCascade, steps: int = 20000) -> dict:
    return cas.run(steps)


def run_e5() -> dict[str, Any]:
    cas = _make_cascade()
    res = cas.run(20000)
    el_res = max(res["elements_rel"].values())
    last_burned = res["final_fuel_consumed"][-1]
    ctrl_o2 = _make_cascade(o2=0.0).run(20000)
    ctrl_cold = _make_cascade(hot=False).run(20000)
    ctrl_ok = max(ctrl_o2["final_fuel_consumed"]) == 0.0 and max(ctrl_cold["final_fuel_consumed"]) == 0.0
    mut = _make_cascade()
    mut.mutation = "double_apply_heat"
    mut_res = mut.run(2000)
    mutation_detected = mut_res["energy_rel"] > 1e-10
    timing = _tstats(measure_ms(lambda: _make_cascade().run(20000)))
    checks = {
        "closed_energy_rel_max_1e-10": res["energy_rel"] <= 1e-10,
        "elements_rel_max_1e-10": el_res <= 1e-10,
        "mass_rel_max_1e-10": res["mass_rel"] <= 1e-10,
        "last_cell_fuel_consumed_min_0.5": last_burned >= 0.5,
        "controls_no_burn": ctrl_ok,
        "double_heat_mutation_fails": mutation_detected,
    }
    return {
        "id": "E5", "name": "fire_heat_cascade_abstract",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {"energy_rel": res["energy_rel"], "elements_rel": res["elements_rel"],
                     "mass_rel": res["mass_rel"], "fuel_consumed": res["final_fuel_consumed"],
                     "final_T_K": res["final_T_K"], "control_o2_max_burn": max(ctrl_o2["final_fuel_consumed"]),
                     "control_cold_max_burn": max(ctrl_cold["final_fuel_consumed"]),
                     "mutation_double_heat_energy_rel": mut_res["energy_rel"]},
        "timing": {"main": timing},
    }


def _run_archived(seed: int = 1, steps: int = 20) -> list[float]:
    chain = ArchivedChain(initial_temps(32, hot=(15, 16), hot_t=400.0), fraction=0.1)
    orders = make_orders(32)
    return chain.run(orders[f"seed_{seed}"], steps)


def run_e6() -> dict[str, Any]:
    orders = make_orders(32)
    base_t = initial_temps(32, hot=(15, 16), hot_t=400.0)
    archived_results = {}
    naive_results = {}
    for name, order in orders.items():
        archived_results[name] = ArchivedChain(list(base_t), 0.1).run(order, 20)
        naive_results[name] = NaiveInplaceChain(list(base_t), 0.1).run(order, 20)
    ref = archived_results["forward"]
    cvg_diff = max(max_abs_diff(v, ref) for v in archived_results.values())
    naive_ref = naive_results["forward"]
    naive_diff = max(max_abs_diff(v, naive_ref) for v in naive_results.values())
    h1 = state_hash(_run_archived(1))
    h2 = state_hash(_run_archived(1))
    timing = _tstats(measure_ms(lambda: _run_archived(1, 20)))
    checks = {
        "cvg_order_diff_K_max_1e-12": cvg_diff <= 1e-12,
        "naive_inplace_diff_K_min_1e-3": naive_diff >= 1e-3,
        "replay_hash_identical": h1 == h2,
    }
    return {
        "id": "E6", "name": "update_order_permutation",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {"cvg_order_diff_K": cvg_diff, "naive_order_diff_K": naive_diff,
                     "replay_hash": h1, "orders": list(orders.keys())},
        "timing": {"main": timing},
    }
