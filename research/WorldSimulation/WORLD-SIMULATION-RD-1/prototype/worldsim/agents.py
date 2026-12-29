"""Autonomous agents with needs, bounded per-day action budget and explicit food ledger."""
from __future__ import annotations

import copy
import heapq
import math

from .canonical import blake2b_hex, canonical_json, state_hash, stable_id
from . import faults

HOUR_S = 3600.0
DAY_S = 86400.0

NEED_RATES = {"hunger": 0.08333333333333333, "fatigue": 0.0625, "social": 0.041666666666666664}
THRESHOLDS = {"hunger": 0.6, "fatigue": 0.7, "social": 0.8}
BUDGET_AP_PER_DAY = 24
MAX_DECISIONS_PER_FRAME = 32
INITIAL_FOOD_KG_PER_AGENT = 10.0

ACTIONS = {
    "eat": {"duration_s": 300.0, "ap": 2, "food_kg": 0.5, "need": "hunger", "delta": -0.5},
    "rest": {"duration_s": 1800.0, "ap": 3, "need": "fatigue", "delta": -0.8},
    "social": {"duration_s": 600.0, "ap": 2, "need": "social", "delta": -0.8},
    "work": {"duration_s": 1800.0, "ap": 8},
    "idle": {"duration_s": 600.0, "ap": 0},
}


def _rand01(seed: int, index: int, salt: str) -> float:
    h = int(blake2b_hex(f"ag\x1f{seed}\x1f{index}\x1f{salt}", 8), 16)
    return (h >> 11) / float(1 << 53)


def agent_id(seed: int, index: int) -> str:
    return stable_id("agt", "worldsim/agent/v1", {"seed": seed, "index": index})


def make_agents(n: int, seed: int) -> list[dict]:
    out = []
    for i in range(n):
        # Initial needs deterministic in [0.2, 0.8] so some agents act immediately.
        needs = {k: 0.2 + 0.6 * _rand01(seed, i, k) for k in ("hunger", "fatigue", "social")}
        out.append({
            "id": agent_id(seed, i),
            "index": i,
            "needs": needs,
            "last_update_s": 0.0,
            "ap_day": 0,
            "ap_day_spent": 0,
            "ap_total": 0,
            "next_decision_s": 0.0,
            "actions_done": 0,
            "work_s": 0.0,
            "eat_count": 0,
            "rest_count": 0,
            "social_count": 0,
            "idle_count": 0,
            "actions": {},
        })
    return out


def _advance_needs(agent: dict, t: float) -> None:
    dt = t - agent["last_update_s"]
    if dt > 0:
        hours = dt / HOUR_S
        for k, rate in NEED_RATES.items():
            v = agent["needs"][k] + rate * hours
            agent["needs"][k] = 1.0 if v > 1.0 else (0.0 if v < 0.0 else v)
        agent["last_update_s"] = t


def _reset_day(agent: dict, t: float) -> None:
    day = int(math.floor(t / DAY_S))
    if day != agent["ap_day"]:
        agent["ap_day"] = day
        agent["ap_day_spent"] = 0


def _choose_action(agent: dict, store_food_kg: float) -> str:
    n = agent["needs"]
    if n["hunger"] >= THRESHOLDS["hunger"]:
        desired = "eat"
    elif n["fatigue"] >= THRESHOLDS["fatigue"]:
        desired = "rest"
    elif n["social"] >= THRESHOLDS["social"]:
        desired = "social"
    else:
        desired = "work"
    if desired == "eat" and store_food_kg < ACTIONS["eat"]["food_kg"]:
        return "idle"
    remaining = BUDGET_AP_PER_DAY - agent["ap_day_spent"]
    cost = ACTIONS[desired]["ap"]
    if not faults.is_fault("agents_ignore_budget"):
        if cost > remaining:
            return "idle"
    return desired


def _apply_decision(agent: dict, t: float, action: str, store: dict) -> None:
    spec = ACTIONS[action]
    if action == "eat":
        store["food_store_kg"] -= spec["food_kg"]
        store["food_consumed_kg"] += spec["food_kg"]
        agent["eat_count"] += 1
    elif action == "rest":
        agent["rest_count"] += 1
    elif action == "social":
        agent["social_count"] += 1
    elif action == "work":
        agent["work_s"] += spec["duration_s"]
    else:
        agent["idle_count"] += 1
    if "need" in spec:
        nk = spec["need"]
        agent["needs"][nk] = max(0.0, agent["needs"][nk] + spec["delta"])
    agent["ap_day_spent"] += spec["ap"]
    agent["ap_total"] += spec["ap"]
    agent["actions_done"] += 1
    agent["actions"][action] = agent["actions"].get(action, 0) + 1
    agent["next_decision_s"] = t + spec["duration_s"]


def _summarize(agents: list[dict], store: dict, steps: int, max_frame: int, mode: str) -> dict:
    total_actions = sum(a["actions_done"] for a in agents)
    work_s = sum(a["work_s"] for a in agents)
    eats = sum(a["eat_count"] for a in agents)
    rests = sum(a["rest_count"] for a in agents)
    socials = sum(a["social_count"] for a in agents)
    idles = sum(a["idle_count"] for a in agents)
    max_ap_day = 0
    for a in agents:
        max_ap_day = max(max_ap_day, a["ap_day_spent"])
    initial_store = store["initial_food_kg"]
    predicted = initial_store - store["food_consumed_kg"]
    residual = abs(predicted - store["food_store_kg"]) / max(1.0, initial_store)
    final_state = sorted([
        [a["id"], a["actions_done"], a["work_s"], a["ap_total"],
         round(a["needs"]["hunger"], 12), round(a["needs"]["fatigue"], 12), round(a["needs"]["social"], 12)]
        for a in agents
    ], key=lambda x: x[0])
    return {
        "mode": mode,
        "n_agents": len(agents),
        "steps": steps,
        "total_actions": total_actions,
        "work_s": work_s,
        "eat_count": eats,
        "rest_count": rests,
        "social_count": socials,
        "idle_count": idles,
        "food_consumed_kg": store["food_consumed_kg"],
        "food_store_final_kg": store["food_store_kg"],
        "food_ledger_residual_rel": residual,
        "max_ap_spent_in_a_day": max_ap_day,
        "max_decisions_in_frame": max_frame,
        "needs_min": min(v for a in agents for v in a["needs"].values()),
        "needs_max": max(v for a in agents for v in a["needs"].values()),
        "state_hash": state_hash({"final": final_state}),
    }


def run_event_driven(n: int, seed: int, horizon_s: float = DAY_S) -> dict:
    agents = make_agents(n, seed)
    store = {"initial_food_kg": INITIAL_FOOD_KG_PER_AGENT * n,
             "food_store_kg": INITIAL_FOOD_KG_PER_AGENT * n, "food_consumed_kg": 0.0}
    heap = [(0.0, a["id"], a["index"]) for a in agents]
    heapq.heapify(heap)
    steps = 0
    max_frame = 0
    while heap:
        # One frame processes at most MAX_DECISIONS_PER_FRAME earliest decisions.
        batch = []
        while heap and len(batch) < MAX_DECISIONS_PER_FRAME:
            t, aid, idx = heapq.heappop(heap)
            if t >= horizon_s - 1e-12:
                heapq.heappush(heap, (t, aid, idx))
                break
            batch.append((t, aid, idx))
        if not batch:
            break
        max_frame = max(max_frame, len(batch))
        for t, aid, idx in batch:
            a = agents[idx]
            _advance_needs(a, t)
            _reset_day(a, t)
            action = _choose_action(a, store["food_store_kg"])
            _apply_decision(a, t, action, store)
            steps += 1
            if a["next_decision_s"] < horizon_s - 1e-12:
                heapq.heappush(heap, (a["next_decision_s"], aid, idx))
    for a in agents:
        _advance_needs(a, horizon_s)
    return _summarize(agents, store, steps, max_frame, "event_driven")


def run_full_tick(n: int, seed: int, dt: float, horizon_s: float = DAY_S) -> dict:
    agents = make_agents(n, seed)
    store = {"initial_food_kg": INITIAL_FOOD_KG_PER_AGENT * n,
             "food_store_kg": INITIAL_FOOD_KG_PER_AGENT * n, "food_consumed_kg": 0.0}
    if dt <= 0:
        raise ValueError("dt must be positive")
    steps = 0
    checks = 0
    t = 0.0
    while t < horizon_s - 1e-12:
        for a in agents:
            checks += 1
            _advance_needs(a, t)
            if t >= a["next_decision_s"] - 1e-9:
                _reset_day(a, t)
                action = _choose_action(a, store["food_store_kg"])
                _apply_decision(a, t, action, store)
                steps += 1
        t += dt
    last_t = t - dt
    for a in agents:
        _advance_needs(a, horizon_s)
    res = _summarize(agents, store, steps, 0, "full_tick")
    res["dt_s"] = dt
    res["step_checks"] = checks
    return res


def scale_event_driven(ns: list[int], seed: int, horizon_s: float = DAY_S) -> dict:
    return {str(n): run_event_driven(n, seed, horizon_s) for n in ns}
