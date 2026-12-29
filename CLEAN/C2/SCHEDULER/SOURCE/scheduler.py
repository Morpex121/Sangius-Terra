#!/usr/bin/env python3
"""SCHEDULER · unified adaptivity prototype (CLOUD-LAB-CAMPAIGN-2).

A mixed workload (mechanics, fluid, heat, gas, remote regions, active game objects) is
scheduled in several modes:
  * fixed_frame   — uniform dt = frame dt (shows instability of stiff systems);
  * fixed_safe    — uniform dt = min over all systems of the local step (stable, expensive);
  * independent   — each system picks its own step from stability + accuracy + next event;
  * coordinated   — coupled groups share a step, events are respected, a per-frame compute
                    budget is arbitrated explicitly (tolerance relaxation, then infeasible).

The prototype is a scheduling MODEL: costs are proxy units and the error model is analytic
(explicit Euler on a linear decay), so NO production speedup is claimed.  It shows which
decisions are local and which need coordination.
"""
from __future__ import annotations

import json
import math
from dataclasses import dataclass, field
from pathlib import Path

FRAME_DT = 1.0 / 60.0
HORIZON_S = 10.0
N_FRAMES = int(round(HORIZON_S / FRAME_DT))


@dataclass
class SystemSpec:
    name: str
    kind: str
    cost_per_step: float
    stiffness: float          # 1/s, fastest rate (stability limit ~ cfl / stiffness)
    activity: float           # 0..1, fraction of the tolerance scale that is active
    tol: float                # allowed relative error per frame
    group: int = 0            # coupling group (same group interacts)
    analytic_eligible: bool = False
    events: list = field(default_factory=list)
    cfl: float = 0.5

    def lam(self) -> float:
        return self.stiffness * self.activity


def build_world() -> list[SystemSpec]:
    w: list[SystemSpec] = []
    for i in range(40):
        fast = i < 6
        w.append(SystemSpec(f"mech_{i}", "mechanics", 1.0, 30.0 if fast else 6.0,
                            1.0 if fast else 0.15, 1e-3, group=1,
                            events=[1.003, 2.507, 4.011] if (fast and i == 0) else []))
    w.append(SystemSpec("fluid", "fluid", 8.0, 60.0, 0.9, 5e-3, group=2, analytic_eligible=True,
                        events=[3.003]))
    for i in range(6):
        w.append(SystemSpec(f"heat_{i}", "heat", 0.5, 2.0, 0.25 if i < 2 else 0.05, 2e-3, group=3))
    for i in range(3):
        w.append(SystemSpec(f"gas_{i}", "gas", 1.5, 25.0, 0.4, 4e-3, group=3))
    for i in range(12):
        w.append(SystemSpec(f"remote_{i}", "remote", 0.2, 1.0, 0.01, 1e-2, group=0,
                            analytic_eligible=True))
    for i in range(4):
        w.append(SystemSpec(f"game_{i}", "game", 0.3, 15.0, 0.6, 2e-3, group=1,
                            events=[0.503, 2.003, 3.507, 6.011]))
    return w


def dt_stab(s: SystemSpec) -> float:
    return s.cfl / max(s.stiffness, 1e-9)


def dt_acc(s: SystemSpec, relax: float = 1.0) -> float:
    lam = max(s.lam(), 1e-9)
    return 2.0 * s.tol * relax / lam


def dt_local(s: SystemSpec, relax: float = 1.0) -> float:
    return min(dt_stab(s), dt_acc(s, relax), FRAME_DT)


def frame_error(lam: float, dt: float) -> float:
    """Relative error of explicit Euler vs exact decay over one frame (fraction)."""
    n = max(1, int(math.ceil(FRAME_DT / dt - 1e-12)))
    dt_used = FRAME_DT / n
    num = (1.0 - lam * dt_used) ** n if lam * dt_used < 1.0 else 0.0
    exact = math.exp(-lam * FRAME_DT)
    return abs(num - exact) / exact if exact > 0 else 0.0


def time_to_event(s: SystemSpec, t: float) -> float:
    return min([e - t for e in s.events if e > t] or [math.inf])


def _segs(dt: float):
    n = max(1, int(math.ceil(FRAME_DT / dt - 1e-12)))
    return [(FRAME_DT / n, n)]


def _split_at_events(segs, events_t, dt):
    """Split segments so that every event inside the frame is a step boundary."""
    if not events_t:
        return segs
    out = []
    for (dt_s, n) in segs:
        if n == 0:
            out.append((dt_s, n))
            continue
        cur = 0.0
        remaining_events = sorted(events_t)
        pos = 0.0
        while pos < FRAME_DT - 1e-15 and remaining_events:
            e = remaining_events[0]
            if e <= pos + 1e-15:
                remaining_events.pop(0)
                continue
            if e >= pos + dt_s * n - 1e-15:
                break
            # steps to reach the event
            k = max(1, int(math.ceil((e - pos) / dt_s - 1e-12)))
            out.append(((e - pos) / k, k))
            pos = e
            remaining_events.pop(0)
            cur += k
        if pos < FRAME_DT - 1e-15:
            k = max(1, int(math.ceil((FRAME_DT - pos) / dt_s - 1e-12)))
            out.append(((FRAME_DT - pos) / k, k))
        (void_cur := cur)
    return out


def plan_frame(world, mode, t, budget, relax):
    """Return {name: [(dt_used, n_steps), ...]}; n==0 marks an analytic call."""
    plan = {}
    if mode == "fixed_frame":
        for s in world:
            plan[s.name] = [(FRAME_DT, 1)]
        return plan
    if mode == "fixed_safe":
        dt = min(dt_local(s) for s in world)
        for s in world:
            plan[s.name] = _segs(dt)
        return plan
    if mode == "independent":
        for s in world:
            if s.analytic_eligible and s.activity < 0.05 and not s.events:
                plan[s.name] = [(FRAME_DT, 0)]
                continue
            dt = dt_local(s, relax)
            plan[s.name] = _segs(dt)
        return plan
    # coordinated
    groups = {}
    for s in world:
        groups.setdefault(s.group, []).append(s)
    for gid, members in groups.items():
        if gid == 0:
            for s in members:
                if s.analytic_eligible and s.activity < 0.05:
                    plan[s.name] = [(FRAME_DT, 0)]
                else:
                    plan[s.name] = _segs(dt_local(s, relax))
            continue
        analytic = [s for s in members if s.analytic_eligible and s.activity < 0.05 and not s.events]
        active = [s for s in members if s not in analytic]
        if not active:
            for s in members:
                plan[s.name] = [(FRAME_DT, 0)]
            continue
        dt_group = min(dt_local(s, relax) for s in active)
        events_t = []
        for s in active:
            for e in s.events:
                if t < e < t + FRAME_DT:
                    events_t.append(e - t)
        segs = _split_at_events(_segs(dt_group), sorted(set(events_t)), dt_group)
        for s in members:
            plan[s.name] = [(FRAME_DT, 0)] if s in analytic else segs
    return plan


def frame_cost(world, plan) -> float:
    c = 0.0
    for s in world:
        for (dt, n) in plan[s.name]:
            c += (1.0 if n == 0 else n) * s.cost_per_step
    return c


def run_mode(world, mode, budget=None) -> dict:
    cost = 0.0
    err_sum = 0.0
    err_frames = 0
    steps = 0
    analytic_calls = 0
    coupling_drift = 0.0
    event_violations = 0
    over_budget_frames = 0
    relaxation_used = 0
    infeasible_frames = 0
    for f in range(N_FRAMES):
        t = f * FRAME_DT
        relax = 1.0
        plan = plan_frame(world, mode, t, budget, relax)
        if budget is not None and mode in ("independent", "coordinated"):
            # arbitrate: relax accuracy (up to 1e4) until the per-frame budget fits
            while frame_cost(world, plan) > budget and relax < 1e4:
                relax *= 2.0
                plan = plan_frame(world, mode, t, budget, relax)
            if frame_cost(world, plan) > budget:
                infeasible_frames += 1
            if relax > 1.0:
                relaxation_used += 1
        c = frame_cost(world, plan)
        cost += c
        if budget is not None and c > budget + 1e-9:
            over_budget_frames += 1
        for s in world:
            segs = plan[s.name]
            if all(n == 0 for (_, n) in segs):
                analytic_calls += 1
                continue
            seg_t0 = t
            for (dt, n) in segs:
                steps += n
                if s.lam() > 0:
                    err_sum += frame_error(s.lam(), dt) * (dt * n / FRAME_DT)
                    err_frames += 1
                for e in s.events:
                    if seg_t0 < e < seg_t0 + dt * n - 1e-12 and abs((e - seg_t0) / dt - round((e - seg_t0) / dt)) > 1e-9:
                        event_violations += 1
                seg_t0 += dt * n
        if mode == "independent":
            groups: dict[int, list[SystemSpec]] = {}
            for s in world:
                groups.setdefault(s.group, []).append(s)
            for gid, members in groups.items():
                if gid == 0:
                    continue
                dts = {plan[s.name][0][0] for s in members if plan[s.name][0][1] > 0}
                if len(dts) > 1:
                    coupling_drift += (max(dts) - min(dts)) / FRAME_DT
    return {"mode": mode, "cost": cost, "steps": steps, "analytic_calls": analytic_calls,
            "mean_error_pct": 100.0 * err_sum / max(err_frames, 1),
            "coupling_drift_frames": coupling_drift, "event_violations": event_violations,
            "over_budget_frames": over_budget_frames, "relaxation_frames": relaxation_used,
            "infeasible_frames": infeasible_frames}


def main() -> None:
    world = build_world()
    fixed_frame = run_mode(world, "fixed_frame")
    fixed_safe = run_mode(world, "fixed_safe")
    indep = run_mode(world, "independent")
    coord = run_mode(world, "coordinated")
    # budget = half of the safe-fixed per-frame cost
    budget = 0.5 * fixed_safe["cost"] / N_FRAMES
    indep_b = run_mode(world, "independent", budget=budget)
    coord_b = run_mode(world, "coordinated", budget=budget)
    coord_tiny = run_mode(world, "coordinated", budget=100.0)
    out = {"horizon_s": HORIZON_S, "frames": N_FRAMES, "systems": len(world),
           "coordinated_tiny_budget": coord_tiny,
           "budget_per_frame_units": budget,
           "fixed_frame": fixed_frame, "fixed_safe": fixed_safe,
           "independent": indep, "coordinated": coord,
           "independent_with_budget": indep_b, "coordinated_with_budget": coord_b,
           "note": "proxy cost units, analytic error model; NOT a production speedup claim"}
    p = Path(__file__).resolve().parent.parent / "RESULTS" / "scheduler_results.json"
    p.parent.mkdir(exist_ok=True)
    p.write_text(json.dumps(out, indent=1), encoding="utf-8")
    for k, v in out.items():
        if isinstance(v, dict):
            print(f"{k:26s} cost={v['cost']:12.0f} steps={v['steps']:9d} err%={v['mean_error_pct']:8.3f} "
                  f"drift={v['coupling_drift_frames']:7.2f} ev={v['event_violations']:4d} "
                  f"relax={v['relaxation_frames']:4d} infeas={v['infeasible_frames']:4d} "
                  f"over={v['over_budget_frames']:4d}")
    print("budget/frame:", budget)


if __name__ == "__main__":
    main()
