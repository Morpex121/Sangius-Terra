from __future__ import annotations

from typing import Any

from .common import Refused, measure_ms, rel_err
from .exp_common import _tstats
from .gas import GasChain, GasVolume

def _gas_chain(n: int = 8, conductance: float = 1e-4) -> GasChain:
    vols: list[GasVolume] = []
    for i in range(n):
        n2 = 5.0 if i == 0 else (2.0 if i == min(3, n - 1) else (1.0 if i == n - 1 and n > 1 else 0.0))
        o2 = 1.0 if i == 0 else (0.5 if i == min(2, n - 1) else (0.25 if i == min(5, n - 1) else 0.0))
        vols.append(GasVolume(volume_m3=1.0, moles={"N2": n2, "O2": o2}, temperature_K=300.0))
    return GasChain(species=["N2", "O2"], volumes=vols, conductance_mol_per_Pa_s=conductance)


def _run_gas_chain(chain: GasChain) -> GasChain:
    chain.step(1200.0)
    return chain


def run_e2() -> dict[str, Any]:
    sweep = {}
    for n in (4, 8, 16):
        chain = _gas_chain(n)
        init = {s: chain.total_moles(s) for s in chain.species}
        _run_gas_chain(chain)
        closure = {s: rel_err(chain.total_moles(s), init[s]) for s in chain.species}
        pressures = [chain.pressure(i) for i in range(n)]
        spread = (max(pressures) - min(pressures)) / (sum(pressures) / n)
        nonneg = all(v.moles[s] >= 0.0 for v in chain.volumes for s in chain.species)
        sweep[str(n)] = {"species_closure": closure, "pressure_spread_rel": spread, "nonnegative": nonneg}
    main = _gas_chain(8)
    init8 = {s: main.total_moles(s) for s in main.species}
    _run_gas_chain(main)
    closure8 = {s: rel_err(main.total_moles(s), init8[s]) for s in main.species}
    p8 = [main.pressure(i) for i in range(8)]
    spread8 = (max(p8) - min(p8)) / (sum(p8) / 8)
    nonneg8 = all(v.moles[s] >= 0.0 for v in main.volumes for s in main.species)

    # negative and stale event guards
    g = _gas_chain(4)
    h0 = g.state_hash()
    negative_rejected = False
    try:
        g.inject(0, "N2", -1.0, "neg1", g.generation)
    except Refused as e:
        negative_rejected = e.code == "NEGATIVE_MASS"
    unchanged_neg = g.state_hash() == h0
    g.generation = 2
    stale_rejected = False
    h1 = g.state_hash()
    try:
        g.inject(0, "N2", -0.0 + 1.0, "stale1", 1)
    except Refused as e:
        stale_rejected = e.code == "STALE_EVENT"
    unchanged_stale = g.state_hash() == h1
    g.inject(0, "N2", 0.5, "ok1", 2)
    h2 = g.state_hash()
    dup_rejected = False
    try:
        g.inject(0, "N2", 0.5, "ok1", 2)
    except Refused as e:
        dup_rejected = e.code == "DUPLICATE_EVENT"
    unchanged_dup = g.state_hash() == h2

    # open boundary ledger (fixed reservoir volume at index 0)
    res = GasChain(
        species=["N2", "O2"],
        volumes=[
            GasVolume(1.0, {"N2": 10.0, "O2": 2.0}, 300.0, fixed=True),
            GasVolume(1.0, {"N2": 0.0, "O2": 0.0}, 300.0),
            GasVolume(1.0, {"N2": 0.0, "O2": 0.0}, 300.0),
        ],
        conductance_mol_per_Pa_s=1e-4,
    )
    init_sys = {s: res.total_moles(s) for s in res.species}
    res.step(1200.0)
    end_sys = {s: res.total_moles(s) for s in res.species}
    bound_rel = max(
        abs((end_sys[s] - init_sys[s]) - res.boundary_net_mol[s]) / max(abs(res.boundary_net_mol[s]), 1e-30)
        for s in res.species
    )

    # zone-average information comparison
    zone = _gas_chain(8)
    zone_tot = zone.zone_average_equalize()
    zone_p = [zone.pressure(i) for i in range(8)]
    zone_spread = (max(zone_p) - min(zone_p)) / (sum(zone_p) / 8)

    timing = _tstats(measure_ms(lambda: _run_gas_chain(_gas_chain(8))))
    checks = {
        "species_closure_rel_max_1e-10": max(closure8.values()) <= 1e-10,
        "final_pressure_spread_rel_max_1e-9": spread8 <= 1e-9,
        "nonnegative": nonneg8,
        "open_boundary_ledger_rel_max_1e-10": bound_rel <= 1e-10,
        "negative_injection_rejected": negative_rejected and unchanged_neg,
        "stale_event_rejected": stale_rejected and unchanged_stale,
        "duplicate_event_rejected": dup_rejected and unchanged_dup,
    }
    return {
        "id": "E2", "name": "gas_exchange_mass_conservation",
        "status": "PASS" if all(checks.values()) else "FAIL",
        "checks": checks,
        "measured": {
            "closure_main": closure8, "pressure_spread_rel_main": spread8,
            "open_boundary_rel": bound_rel, "open_boundary_net_mol": res.boundary_net_mol,
            "sweep": sweep, "zone_average_ref": {"closure": {s: rel_err(zone.total_moles(s), init8[s]) for s in zone.species}, "pressure_spread_rel": zone_spread, "total_moles": zone_tot},
        },
        "timing": {"main": timing},
    }
