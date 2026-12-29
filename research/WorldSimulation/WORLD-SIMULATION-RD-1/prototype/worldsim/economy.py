"""Production network: explicit sources/sinks, mass ledger, event-driven/full-tick/aggregated models."""
from __future__ import annotations

import copy
import math
from typing import Any

from .canonical import canonical_json, sha256_hex, state_hash
from . import faults

HORIZON_S = 604800.0
EPS = 1e-12


class LedgerError(RuntimeError):
    pass


def _rate_from_schedule(schedule: list[list[float]], t: float) -> float:
    rate = 0.0
    for ts, r in schedule:
        if ts <= t + 1e-9:
            rate = float(r)
        else:
            break
    return rate


def _next_schedule_change(schedule: list[list[float]], t: float, t_end: float) -> float:
    for ts, _ in schedule:
        if ts > t + 1e-9:
            return min(float(ts), t_end)
    return t_end


class Network:
    def __init__(self, cfg: dict):
        self.cfg = copy.deepcopy(cfg)
        self.materials: list[str] = list(cfg["materials"])
        self.initial_stocks = {m: float(cfg["initial_stocks"].get(m, 0.0)) for m in self.materials}
        self.sources = copy.deepcopy(cfg["sources"])
        self.processes = copy.deepcopy(cfg["processes"])
        self.sinks = copy.deepcopy(cfg["sinks"])
        self.horizon_s = float(cfg.get("horizon_s", HORIZON_S))
        self._validate()

    def _validate(self) -> None:
        for s in self.sources:
            if s["material"] not in self.materials:
                raise ValueError(f"unknown source material {s['material']}")
            s["schedule"] = sorted(s["schedule"], key=lambda x: x[0])
        for sk in self.sinks:
            if sk["material"] not in self.materials:
                raise ValueError(f"unknown sink material {sk['material']}")
            sk["schedule"] = sorted(sk["schedule"], key=lambda x: x[0])
        mats = {p["input"] for p in self.processes}
        outs = {m for p in self.processes for m in p["outputs"]}
        produced_by = {p["id"]: set(p["outputs"].keys()) for p in self.processes}
        # Deterministic topological sort of processes by input dependency.
        ordered = []
        remaining = list(self.processes)
        done_mats: set[str] = {s["material"] for s in self.sources}
        guard = 0
        while remaining and guard < 1000:
            guard += 1
            progressed = False
            for p in list(remaining):
                if p["input"] in done_mats:
                    ordered.append(p)
                    done_mats.update(p["outputs"].keys())
                    remaining.remove(p)
                    progressed = True
            if not progressed:
                break
        if remaining:
            raise ValueError(f"process cycle or missing source for inputs: {[p['id'] for p in remaining]}")
        self.processes = ordered
        for p in self.processes:
            total = sum(float(v) for v in p["outputs"].values())
            if abs(total - 1.0) > 1e-12:
                raise ValueError(f"process {p['id']} outputs do not sum to 1: {total}")

    def source_rate(self, src: dict, t: float) -> float:
        return min(float(src["capacity_kg_s"]), max(0.0, _rate_from_schedule(src["schedule"], t)))

    def sink_demand(self, sink: dict, t: float) -> float:
        return max(0.0, _rate_from_schedule(sink["schedule"], t))

    def next_change(self, t: float, t_end: float) -> float:
        nxt = t_end
        for s in self.sources:
            nxt = min(nxt, _next_schedule_change(s["schedule"], t, t_end))
        for sk in self.sinks:
            nxt = min(nxt, _next_schedule_change(sk["schedule"], t, t_end))
        return nxt


def make_default_network(horizon_s: float = HORIZON_S) -> Network:
    cfg = {
        "materials": ["grain", "flour", "bran", "bread"],
        "initial_stocks": {"grain": 0.0, "flour": 0.0, "bran": 0.0, "bread": 0.0},
        "horizon_s": horizon_s,
        "sources": [{
            "id": "grain_field", "material": "grain", "capacity_kg_s": 3.0,
            "schedule": [[0, 1.5], [172800, 0.5], [259200, 1.5]],
        }],
        "processes": [
            {"id": "mill", "input": "grain", "capacity_input_kg_s": 2.0,
             "outputs": {"flour": 0.75, "bran": 0.25}},
            {"id": "bakery", "input": "flour", "capacity_input_kg_s": 1.0,
             "outputs": {"bread": 1.0}},
        ],
        "sinks": [
            {"id": "bran_waste", "material": "bran", "schedule": [[0, 5.0]]},
            {"id": "bread_ration_sink", "material": "bread", "schedule": [[0, 1.0]]},
        ],
    }
    return Network(cfg)


def new_ledger(net: Network) -> dict:
    return {m: {"initial": net.initial_stocks[m], "source_in": 0.0, "process_in": 0.0,
                "process_out": 0.0, "sink_out": 0.0, "final": net.initial_stocks[m]}
            for m in net.materials}


def compute_rates(net: Network, stocks: dict, t: float) -> dict:
    """Instantaneous rates. At zero stock a consumer passes through at most available inflow."""
    avail = {m: 0.0 for m in net.materials}
    consumption = {m: 0.0 for m in net.materials}
    source_flows = {}
    for src in net.sources:
        q = net.source_rate(src, t)
        source_flows[src["id"]] = q
        avail[src["material"]] += q
    process_flows = {}
    for p in net.processes:
        mat = p["input"]
        cap = float(p["capacity_input_kg_s"])
        if stocks[mat] > EPS:
            q = cap
        else:
            q = min(cap, max(0.0, avail[mat] - consumption[mat]))
        process_flows[p["id"]] = q
        consumption[mat] += q
        for om, frac in p["outputs"].items():
            avail[om] += q * float(frac)
    sink_flows = {}
    for sk in net.sinks:
        mat = sk["material"]
        dem = net.sink_demand(sk, t)
        if stocks[mat] > EPS:
            q = dem
        else:
            q = min(dem, max(0.0, avail[mat] - consumption[mat]))
        sink_flows[sk["id"]] = q
        consumption[mat] += q
    derivative = {m: avail[m] - consumption[m] for m in net.materials}
    return {"sources": source_flows, "processes": process_flows, "sinks": sink_flows,
            "avail": avail, "consumption": consumption, "derivative": derivative}


def _apply_rates_dt(net: Network, stocks: dict, ledger: dict, rates: dict, dt: float) -> None:
    for m in net.materials:
        stocks[m] = stocks[m] + rates["derivative"][m] * dt
        if -1e-9 < stocks[m] < 0.0:
            stocks[m] = 0.0
    for src in net.sources:
        q = rates["sources"][src["id"]]
        ledger[src["material"]]["source_in"] += q * dt
    for p in net.processes:
        q = rates["processes"][p["id"]]
        ledger[p["input"]]["process_in"] += q * dt
        fac = 1.05 if faults.is_fault("economy_create_mass") else 1.0
        for om, frac in p["outputs"].items():
            ledger[om]["process_out"] += q * float(frac) * fac * dt
    for sk in net.sinks:
        q = rates["sinks"][sk["id"]]
        ledger[sk["material"]]["sink_out"] += q * dt


def ledger_residual(net: Network, stocks: dict, ledger: dict) -> dict:
    per = {}
    worst = 0.0
    for m in net.materials:
        L = ledger[m]
        predicted = L["initial"] + L["source_in"] + L["process_out"] - L["process_in"] - L["sink_out"]
        scale = max(1.0, abs(L["initial"]) + L["source_in"] + L["process_out"] + L["process_in"] + L["sink_out"])
        r = abs(predicted - stocks[m]) / scale
        per[m] = {"predicted": predicted, "actual": stocks[m], "residual_rel": r}
        worst = max(worst, r)
    total_initial = sum(ledger[m]["initial"] for m in net.materials)
    total_source = sum(ledger[m]["source_in"] for m in net.materials)
    total_sink = sum(ledger[m]["sink_out"] for m in net.materials)
    total_stock = sum(stocks[m] for m in net.materials)
    total_pred = total_initial + total_source - total_sink
    total_scale = max(1.0, abs(total_initial) + total_source + total_sink)
    total_res = abs(total_pred - total_stock) / total_scale
    return {"worst_rel": max(worst, total_res), "per_material": per,
            "total_mass_residual_rel": total_res,
            "min_stock": min(stocks.values()) if stocks else 0.0}


class EconomySim:
    """Single-owner clock simulation over a Network (event-driven, active tick, aggregated tick)."""

    def __init__(self, net: Network):
        self.net = net
        self.stocks = dict(net.initial_stocks)
        self.ledger = new_ledger(net)
        self.time_s = 0.0
        self.total_integrated_s = 0.0
        self.steps = 0
        self.intervals: list[dict] = []
        self._last_mode: str | None = None
        self._last_dt: float = 0.0

    def _maybe_double_tick_on_switch(self, mode: str) -> None:
        if faults.is_fault("transition_double_tick") and self._last_mode is not None and self._last_mode != mode:
            # Mutant: rewind the clock and integrate the previous interval a second time.
            self.time_s = max(0.0, self.time_s - self._last_dt)

    def _record_interval(self, t0: float, t1: float, rates: dict, stocks_start: dict) -> None:
        self.intervals.append({
            "t0": t0, "t1": t1,
            "rates": copy.deepcopy(rates),
            "stocks_start": copy.deepcopy(stocks_start),
            "stocks_end": copy.deepcopy(self.stocks),
        })

    def advance_event(self, t_target: float) -> int:
        net = self.net
        if t_target < self.time_s - 1e-9:
            raise ValueError("time must not go backwards")
        self._maybe_double_tick_on_switch("event")
        start_time = self.time_s
        t = self.time_s
        steps_before = self.steps
        while t < t_target - 1e-9:
            rates = compute_rates(net, self.stocks, t)
            t_next = min(t_target, net.next_change(t, t_target))
            exhausting: set[str] = set()
            for m in net.materials:
                d = rates["derivative"][m]
                if d < -1e-15 and self.stocks[m] > EPS:
                    te = t + self.stocks[m] / (-d)
                    if te > t + 1e-15:
                        if te <= t_next + 1e-9:
                            exhausting.add(m)
                        t_next = min(t_next, te)
            if t_next <= t + 1e-13:
                # Snap near-zero negative-derivative stocks to zero to guarantee progress.
                for m in net.materials:
                    if rates["derivative"][m] < 0 and self.stocks[m] <= EPS:
                        self.stocks[m] = 0.0
                t_next = min(t_target, t + 1e-9)
            dt = t_next - t
            st0 = copy.deepcopy(self.stocks)
            _apply_rates_dt(net, self.stocks, self.ledger, rates, dt)
            for m in exhausting:
                if abs(self.stocks[m]) < 1e-6 * max(1.0, abs(rates["derivative"][m])):
                    self.stocks[m] = 0.0
            for m in net.materials:
                if self.stocks[m] < 0.0 and self.stocks[m] > -1e-8:
                    self.stocks[m] = 0.0
            self.steps += 1
            self._record_interval(t, t_next, rates, st0)
            self.total_integrated_s += dt
            t = t_next
        self.time_s = t_target
        self._last_mode = "event"
        self._last_dt = t_target - start_time
        return self.steps - steps_before

    def advance_active(self, t_target: float, dt: float) -> int:
        """Full tick / coarse aggregated tick: processes, sinks, then end-of-step sources."""
        net = self.net
        if dt <= 0:
            raise ValueError("dt must be positive")
        if t_target < self.time_s - 1e-9:
            raise ValueError("time must not go backwards")
        self._maybe_double_tick_on_switch("active")
        start_time = self.time_s
        t = self.time_s
        steps_before = self.steps
        fac = 1.05 if faults.is_fault("economy_create_mass") else 1.0
        stocks = self.stocks
        ledger = self.ledger
        materials = net.materials
        while t < t_target - 1e-12:
            step = min(dt, t_target - t)
            # Processes in topological order draw from stocks present at step start.
            for p in net.processes:
                mat = p["input"]
                planned = float(p["capacity_input_kg_s"]) * step
                avail = stocks[mat]
                if planned > avail:
                    planned = avail if avail > 0.0 else 0.0
                stocks[mat] = avail - planned
                ledger[mat]["process_in"] += planned
                for om, frac in p["outputs"].items():
                    out = planned * float(frac) * fac
                    stocks[om] += out
                    ledger[om]["process_out"] += out
            # Sinks draw after processes.
            for sk in net.sinks:
                mat = sk["material"]
                demand = net.sink_demand(sk, t) * step
                avail = stocks[mat]
                take = demand if demand < avail else (avail if avail > 0.0 else 0.0)
                stocks[mat] = avail - take
                ledger[mat]["sink_out"] += take
            # Sources add at end of step (explicit tick lag O(dt)).
            for src in net.sources:
                amt = net.source_rate(src, t) * step
                stocks[src["material"]] += amt
                ledger[src["material"]]["source_in"] += amt
            self.steps += 1
            self.total_integrated_s += step
            t += step
        self.time_s = t_target
        self._last_mode = "active"
        self._last_dt = t_target - start_time
        return self.steps - steps_before

    def snapshot(self) -> dict:
        state = {
            "schema_version": 1, "kind": "economy", "time_s": self.time_s,
            "total_integrated_s": self.total_integrated_s, "steps": self.steps,
            "stocks": copy.deepcopy(self.stocks), "ledger": copy.deepcopy(self.ledger),
        }
        return {"state": state, "state_hash": state_hash(state)}


def simulate_full_tick(net: Network, dt: float, horizon: float | None = None) -> dict:
    sim = EconomySim(net)
    target = net.horizon_s if horizon is None else horizon
    sim.advance_active(target, dt)
    return result_dict(sim)


def simulate_event_driven(net: Network, horizon: float | None = None) -> dict:
    sim = EconomySim(net)
    target = net.horizon_s if horizon is None else horizon
    sim.advance_event(target)
    return result_dict(sim)


def result_dict(sim: EconomySim) -> dict:
    led = ledger_residual(sim.net, sim.stocks, sim.ledger)
    snap = sim.snapshot()
    return {"stocks": copy.deepcopy(sim.stocks), "ledger": copy.deepcopy(sim.ledger),
            "time_s": sim.time_s, "total_integrated_s": sim.total_integrated_s,
            "steps": sim.steps, "ledger_residual": led, "state_hash": snap["state_hash"],
            "intervals": sim.intervals}


def single_tank_analytic(initial: float, inflow: float, outflow: float, t_end: float) -> dict:
    """Closed-form tank with constant rates, non-negative stock and constant outflow demand."""
    if outflow <= inflow:
        stock = initial + (inflow - outflow) * t_end
        cum_out = outflow * t_end
    else:
        t_empty = initial / (outflow - inflow)
        if t_end <= t_empty:
            stock = initial + (inflow - outflow) * t_end
            cum_out = outflow * t_end
        else:
            stock = 0.0
            cum_out = initial + inflow * t_end
    return {"stock": max(0.0, stock), "cum_in": inflow * t_end, "cum_out": cum_out,
            "t_empty_s": (initial / (outflow - inflow)) if outflow > inflow else None}


def single_tank_network(initial: float, inflow: float, outflow: float, horizon: float) -> Network:
    cfg = {
        "materials": ["water"],
        "initial_stocks": {"water": initial},
        "horizon_s": horizon,
        "sources": [{"id": "spring", "material": "water", "capacity_kg_s": inflow,
                     "schedule": [[0, inflow]]}],
        "processes": [],
        "sinks": [{"id": "drain", "material": "water", "schedule": [[0, outflow]]}],
    }
    return Network(cfg)


def causal_trace(net: Network, sim_result: dict, sink_id: str = "bread_ration_sink",
                 source_id: str = "grain_field") -> dict:
    """Attribute sink deficit to the upstream source shortfall through conversion yields."""
    path_materials = ["bread", "flour", "grain"]
    processes_by_output = {}
    for p in net.processes:
        for om, frac in p["outputs"].items():
            if om in path_materials:
                processes_by_output[om] = (p["id"], p["input"], float(frac))
    sink = next(s for s in net.sinks if s["id"] == sink_id)
    src = next(s for s in net.sources if s["id"] == source_id)
    nominal = net.source_rate(src, 0.0)
    deficit_kg = 0.0
    converted_grain_kg = 0.0
    observed_shortfall_kg = 0.0
    deficit_start = None
    per_interval = []
    for iv in sim_result["intervals"]:
        t0, t1 = iv["t0"], iv["t1"]
        dt = t1 - t0
        dem = net.sink_demand(sink, t0)
        actual = iv["rates"]["sinks"][sink_id]
        d_rate = max(0.0, dem - actual)
        if d_rate > 1e-12:
            d = d_rate * dt
            deficit_kg += d
            # Convert sink deficit back along the process chain using output fractions.
            amount = d
            chain_nodes = []
            mat = sink["material"]
            while mat in processes_by_output:
                pid, in_mat, frac = processes_by_output[mat]
                amount_needed = amount / frac
                chain_nodes.append({"node": pid, "input_material": in_mat, "output_fraction": frac,
                                    "input_shortfall_kg": amount_needed})
                mat = in_mat
            grain_equiv = amount_needed  # final amount is grain-equivalent after loop
            if faults.is_fault("economy_mutate_causal_root"):
                grain_equiv *= 0.5
            converted_grain_kg += grain_equiv
            src_rate = iv["rates"]["sources"][source_id]
            shortfall = max(0.0, nominal - src_rate) * dt
            observed_shortfall_kg += shortfall
            if deficit_start is None:
                deficit_start = t0
            per_interval.append({"t0": t0, "t1": t1, "demand_kg_s": dem, "actual_kg_s": actual,
                                 "deficit_kg": d, "grain_equiv_kg": grain_equiv,
                                 "source_rate_kg_s": src_rate, "source_shortfall_kg": shortfall})
    chain_path = [sink_id]
    mat = sink["material"]
    while mat in processes_by_output:
        pid, in_mat, _ = processes_by_output[mat]
        chain_path.append(pid)
        mat = in_mat
    chain_path.append(source_id)
    # Deficit starts exactly when the flour buffer is exhausted (stocks[flour] hits zero).
    return {
        "root_cause": source_id,
        "path": chain_path,
        "sink_deficit_kg": deficit_kg,
        "converted_grain_kg": converted_grain_kg,
        "observed_source_shortfall_kg": observed_shortfall_kg,
        "deficit_start_s": deficit_start,
        "nominal_source_rate_kg_s": nominal,
        "intervals": per_interval,
        "attribution_complete": abs(converted_grain_kg * 0.75 - deficit_kg) <= 1e-6 * max(1.0, deficit_kg),
    }
