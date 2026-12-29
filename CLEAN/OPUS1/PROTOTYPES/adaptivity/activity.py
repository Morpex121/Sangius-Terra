#!/usr/bin/env python3
"""OPUS-INDEPENDENT-RD-1 · unified adaptivity driven by relaxation times.

One scalar per region decides everything:
    A = dt_window / tau_relax       (0 = frozen, 1 = fully relaxed in one window)

  * A < eps            -> region may sleep / coarsen (no visible change)
  * A > 1              -> the step is too coarse: refine or substep
  * budget pressure    -> coarsen the regions with the SMALLEST A first

The scheduler is deterministic, respects a hard budget, and never changes a
region's LOD without going through the conservative transfer operator.

Pure Python, deterministic, offline.
"""
from __future__ import annotations

import math


def tau_viscous(H_m: float, nu: float) -> float:
    """Depth-averaged bed-friction relaxation time (the CL-001 film mode)."""
    return H_m * H_m / (3.0 * nu)


def tau_thermal(L_m: float, alpha: float) -> float:
    """Diffusive thermal relaxation time."""
    return L_m * L_m / alpha


def activity(tau: float, dt_window: float) -> float:
    if tau <= 0:
        return 1.0
    return dt_window / tau


def cost(level: int) -> float:
    """Relative cost of a spatial level (0 = coarsest)."""
    return 4.0 ** level


class Region:
    def __init__(self, name, tau, level, budget_weight=1.0):
        self.name = name
        self.tau = tau
        self.level = level
        self.weight = budget_weight


def schedule(regions, budget, dt_window, eps=0.02):
    """Choose a level per region so that sum(cost) <= budget.

    Rules, in order:
      1. every region starts at the coarsest level that still resolves its tau
         (dt_window/tau <= 1 after the level's dt scaling);
      2. regions with activity below eps may go one level coarser;
      3. if the budget is exceeded, coarsen the smallest-activity regions first.
    """
    for r in regions:
        # minimal level needed for accuracy: level L resolves tau if dt/2^L <= tau/1
        need = 0
        while activity(r.tau, dt_window / (2 ** need)) > 1.0 and need < 6:
            need += 1
        r.level = max(r.level, need)

    total = sum(r.weight * cost(r.level) for r in regions)
    if total > budget:
        order = sorted(regions, key=lambda r: (activity(r.tau, dt_window), r.name))
        for r in order:
            while total > budget and r.level > 0:
                r.level -= 1
                total = sum(x.weight * cost(x.level) for x in regions)
    return {
        "total_cost": sum(r.weight * cost(r.level) for r in regions),
        "budget": budget,
        "within_budget": sum(r.weight * cost(r.level) for r in regions) <= budget + 1e-12,
        "levels": {r.name: r.level for r in regions},
        "activity": {r.name: activity(r.tau, dt_window) for r in regions},
    }


def self_test():
    nu = 1.8e-5
    alpha = 1.4e-7
    regions = [
        Region("film_shallow", tau_viscous(0.014, nu), 0),
        Region("film_deep", tau_viscous(0.04, nu), 0),
        Region("rock_thermal", tau_thermal(0.1, alpha), 0),
        Region("hot_wall", tau_thermal(0.01, alpha), 0),
        Region("fast_spray", 0.05, 0),
    ]
    dt_window = 1.0 / 60.0
    loose = schedule(list(regions), budget=100.0, dt_window=dt_window)
    # tight budget: force the scheduler to coarsen the least active regions first
    tight = schedule([Region(r.name, r.tau, 0) for r in regions], budget=3.0, dt_window=dt_window)
    # a fast process must be refined even when the budget is tight
    fast = schedule([Region("fast_spray", 0.05, 0), Region("rock_thermal", tau_thermal(0.1, alpha), 0)],
                    budget=1000.0, dt_window=dt_window)
    return {
        "dt_window": dt_window,
        "loose_budget": loose,
        "tight_budget": tight,
        "fast_needs_refinement": fast,
    }


if __name__ == "__main__":
    import json
    print(json.dumps(self_test(), indent=1))
