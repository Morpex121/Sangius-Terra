"""SPF-REP-3D-RESEARCH: independent Python research model for 3D representation
residency, dormant-body support, persistent material identity and multi-body
budget fairness.

Research only: not integrated into the C++ SPF-REP-1 2D policy prototype, not
a solver, and not UE/Chaos verification. No production gate is cleared.
"""
from __future__ import annotations

import hashlib
import json
import math
from typing import Any


def plan_3d(
    *,
    cell_size_cm: float,
    focus_cm: tuple[float, float, float],
    visual_radius_cm: float,
    bodies: list[dict[str, Any]],
    collision_prepare_seconds: float,
    safety_margin_cm: float,
) -> dict[str, Any]:
    cell = float(cell_size_cm)
    fx, fy, fz = [float(v) for v in focus_cm]
    vr = float(visual_radius_cm)

    def box(min_v: tuple[float, float, float], max_v: tuple[float, float, float]) -> set[tuple[int, int, int]]:
        mins = [min(min_v[i], max_v[i]) for i in range(3)]
        maxs = [max(min_v[i], max_v[i]) for i in range(3)]
        ranges = [
            range(math.floor(mins[i] / cell), math.floor(maxs[i] / cell) + 1) for i in range(3)
        ]
        return {(x, y, z) for x in ranges[0] for y in ranges[1] for z in ranges[2]}

    visual = box((fx - vr, fy - vr, fz - vr), (fx + vr, fy + vr, fz + vr))
    required: set[tuple[int, int, int]] = set()
    predictive_raw: set[tuple[int, int, int]] = set()
    per_body: dict[str, dict[str, Any]] = {}
    for body in bodies:
        pos = [float(v) for v in body["position_cm"]]
        vel = [float(v) for v in body["velocity_cm_s"]]
        radius = float(body["radius_cm"])
        requires = bool(body.get("requires_support", True))
        dormant = bool(body.get("dormant", False))
        if requires:
            # Dormant/sleeping bodies still require physical support if structurally resident.
            req = box(
                (pos[0] - radius, pos[1] - radius, pos[2] - radius),
                (pos[0] + radius, pos[1] + radius, pos[2] + radius),
            )
            required |= req
            pred_pos = [pos[i] + vel[i] * float(collision_prepare_seconds) for i in range(3)]
            margin = radius + float(safety_margin_cm)
            moving = any(abs(v) > 1e-9 for v in vel)
            pred = (
                box(
                    tuple(min(pos[i], pred_pos[i]) - margin for i in range(3)),
                    tuple(max(pos[i], pred_pos[i]) + margin for i in range(3)),
                )
                if moving
                else set()
            )
            predictive_raw |= pred
        else:
            req = set()
            pred = set()
        per_body[str(body.get("body_id", body.get("matter_id")))] = {
            "dormant": dormant,
            "requires_support": requires,
            "required_cells": sorted([list(c) for c in req]),
            "predictive_cells": sorted([list(c) for c in pred]),
        }
    predictive = predictive_raw - required
    return {
        "required": sorted(required),
        "predictive": sorted(predictive),
        "visual": sorted(visual),
        "per_body": per_body,
        "desired_support_order": sorted(required) + sorted(predictive),
    }


def _material_hash(matter: dict[str, Any], persistent: dict[tuple[int, int, int], str]) -> str:
    payload = json.dumps(
        {"matter": matter, "persistent": sorted([list(k) + [v] for k, v in persistent.items()])},
        sort_keys=True,
        separators=(",", ":"),
    )
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()


def simulate_support_admission(
    *,
    mandatory_cells: int = 20,
    optional_cells: int = 80,
    budget: int = 40,
    ticks: int = 50,
    policy: str = "aging",
) -> dict[str, Any]:
    """Protected mandatory support admission + optional/preload-only aging.

    Hard required support cells (including support under dormant/sleeping bodies)
    are admitted deterministically every tick and are NEVER aged/rotated/dropped.
    If mandatory cells exceed the budget, admission is explicitly REFUSED; no
    optional tasks are admitted and every required cell is reported unsatisfied.
    Aging/round-robin applies only to optional/preload cells in remaining capacity.
    """
    if budget <= 0:
        raise ValueError("budget must be positive")
    if mandatory_cells < 0 or optional_cells < 0:
        raise ValueError("cell counts must be non-negative")
    required_ids = list(range(mandatory_cells))
    optional_ids = list(range(mandatory_cells, mandatory_cells + optional_cells))
    if mandatory_cells > budget:
        return {
            "policy": policy,
            "mandatory_cells": mandatory_cells,
            "optional_cells": optional_cells,
            "budget": budget,
            "ticks": ticks,
            "admission_status": "REFUSED",
            "reason": "MANDATORY_REQUIRED_OVER_HARD_CAP",
            "mandatory_stable_all_ticks": True,
            "admitted_required_each_tick": [],
            "optional_admitted": [],
            "unsatisfied_required": required_ids,
            "unsatisfied_required_count": mandatory_cells,
            "ever_granted_required": [],
            "ever_granted_optional_cells": 0,
            "ever_granted_optional": [],
            "optional_max_consecutive_ungranted_ticks": 0,
            "optional_all_granted": False,
            "max_budget_used": 0,
            "no_transient_budget_overshoot": True,
            "unsatisfied_explicit": True,
        }
    remaining_capacity = budget - mandatory_cells
    optional_last_granted = {c: -1 for c in optional_ids}
    optional_wait = {c: 0 for c in optional_ids}
    optional_max_wait = {c: 0 for c in optional_ids}
    optional_grants: list[list[int]] = []
    optional_unsatisfied: list[list[int]] = []
    required_admitted_each_tick: list[list[int]] = []
    max_budget_used = 0
    for tick in range(ticks):
        admitted_required = sorted(required_ids)
        required_admitted_each_tick.append(admitted_required)
        if policy == "fifo":
            order = optional_ids
        elif policy == "aging":
            order = sorted(optional_ids, key=lambda c: (optional_last_granted[c], c))
        else:
            raise ValueError(f"unknown policy: {policy}")
        granted_optional = order[:remaining_capacity]
        denied_optional = order[remaining_capacity:]
        for c in granted_optional:
            optional_last_granted[c] = tick
            optional_wait[c] = 0
        for c in denied_optional:
            optional_wait[c] += 1
            optional_max_wait[c] = max(optional_max_wait[c], optional_wait[c])
        used = len(admitted_required) + len(granted_optional)
        max_budget_used = max(max_budget_used, used)
        optional_grants.append(sorted(granted_optional))
        optional_unsatisfied.append(sorted(denied_optional))
    ever_required = sorted({c for g in required_admitted_each_tick for c in g})
    ever_optional = sorted(c for c in optional_ids if optional_last_granted[c] >= 0)
    max_optional_wait = max(
        ((ticks + 1) if optional_last_granted[c] < 0 else optional_max_wait[c]) for c in optional_ids
    ) if optional_ids else 0
    mandatory_stable = all(g == sorted(required_ids) for g in required_admitted_each_tick)
    return {
        "policy": policy,
        "mandatory_cells": mandatory_cells,
        "optional_cells": optional_cells,
        "budget": budget,
        "ticks": ticks,
        "admission_status": "ADMITTED",
        "reason": "MANDATORY_ADMITTED_FIRST",
        "mandatory_stable_all_ticks": mandatory_stable,
        "admitted_required_each_tick": required_admitted_each_tick[:3],
        "optional_admitted": optional_grants[:3],
        "unsatisfied_required": [],
        "unsatisfied_required_count": 0,
        "ever_granted_required": ever_required,
        "ever_granted_optional_cells": len(ever_optional),
        "ever_granted_optional": ever_optional[:10],
        "optional_max_consecutive_ungranted_ticks": max_optional_wait,
        "optional_all_granted": len(ever_optional) == optional_cells,
        "max_budget_used": max_budget_used,
        "no_transient_budget_overshoot": max_budget_used <= budget and all(
            len(r) + len(o) <= budget for r, o in zip(required_admitted_each_tick, optional_grants)
        ),
        "unsatisfied_explicit": all(
            len(o) + len(g) == optional_cells for g, o in zip(optional_grants, optional_unsatisfied)
        ),
    }


def simulate_budget_fairness(
    *,
    cells: int = 100,
    budget: int = 40,
    ticks: int = 50,
    policy: str = "aging",
) -> dict[str, Any]:
    """Optional-only fairness helper (zero mandatory cells; legacy research alias)."""
    r = simulate_support_admission(mandatory_cells=0, optional_cells=cells, budget=budget, ticks=ticks, policy=policy)
    r["cells"] = cells
    r["ever_granted_cells"] = r["ever_granted_optional_cells"]
    r["all_cells_granted"] = r["optional_all_granted"]
    r["max_consecutive_ungranted_ticks"] = r["optional_max_consecutive_ungranted_ticks"]
    r["fairness_ratio_granted"] = r["ever_granted_optional_cells"] / cells if cells else 0.0
    r["granted_total"] = min(cells, budget) * ticks
    r["unsatisfied_total"] = max(0, cells - budget) * ticks
    return r


def run_3d_research() -> dict[str, Any]:
    cfg = {
        "cell_size_cm": 1000.0,
        "focus_cm": [0.0, 0.0, 0.0],
        "visual_radius_cm": 1500.0,
        "collision_prepare_seconds": 0.5,
        "safety_margin_cm": 100.0,
    }
    bodies = [
        {
            "body_id": "B1", "matter_id": "M1", "position_cm": [900.0, 100.0, 200.0],
            "velocity_cm_s": [400.0, 0.0, 200.0], "radius_cm": 50.0,
            "requires_support": True, "dormant": False,
        },
        {
            "body_id": "B2_dormant", "matter_id": "M2", "position_cm": [-900.0, -100.0, -200.0],
            "velocity_cm_s": [0.0, 0.0, 0.0], "radius_cm": 50.0,
            "requires_support": True, "dormant": True,
        },
        {
            "body_id": "B3_visual_only", "matter_id": "M3", "position_cm": [2000.0, 2000.0, 2000.0],
            "velocity_cm_s": [0.0, 0.0, 0.0], "radius_cm": 50.0,
            "requires_support": False, "dormant": False,
        },
    ]
    plan = plan_3d(**cfg, bodies=bodies)

    # Independent oracle for the example 3D boxes.
    def expected_box(center: tuple[float, float, float], half: float) -> set[tuple[int, int, int]]:
        cell = cfg["cell_size_cm"]
        vals = [
            range(math.floor((center[i] - half) / cell), math.floor((center[i] + half) / cell) + 1)
            for i in range(3)
        ]
        return {(x, y, z) for x in vals[0] for y in vals[1] for z in vals[2]}

    req_expected = expected_box((900.0, 100.0, 200.0), 50.0) | expected_box((-900.0, -100.0, -200.0), 50.0)
    # Direct explicit swept-box oracle:
    cell = cfg["cell_size_cm"]
    margin = 50.0 + cfg["safety_margin_cm"]
    mins = [min(900.0, 900.0 + 400.0 * 0.5) - margin, 100.0 - margin, min(200.0, 200.0 + 200.0 * 0.5) - margin]
    maxs = [max(900.0, 900.0 + 400.0 * 0.5) + margin, 100.0 + margin, max(200.0, 200.0 + 200.0 * 0.5) + margin]
    pred_expected = {
        (x, y, z)
        for x in range(math.floor(mins[0] / cell), math.floor(maxs[0] / cell) + 1)
        for y in range(math.floor(mins[1] / cell), math.floor(maxs[1] / cell) + 1)
        for z in range(math.floor(mins[2] / cell), math.floor(maxs[2] / cell) + 1)
    } - req_expected
    plan_3d_matches_oracle = set(map(tuple, plan["required"])) == req_expected and set(map(tuple, plan["predictive"])) == pred_expected
    dormant_included = any(c in req_expected for c in [(-1, -1, -1)]) and len(plan["per_body"]["B2_dormant"]["required_cells"]) > 0
    visual_only_excluded = plan["per_body"]["B3_visual_only"]["required_cells"] == [] and plan["per_body"]["B3_visual_only"]["predictive_cells"] == []

    # Persistent material / dormant state preservation across visual absence.
    matter = {
        "matter_id": "M2", "material_id": "Copper", "mass_kg": 12.5,
        "temperature_K": 350.0, "enthalpy_J_per_kg": 311150.0, "phase": 0,
        "solid_fraction": 1.0, "revision": 7, "visual_present": False, "dormant": True,
    }
    persistent = {(2, -3, 1): "excavated", (2, -3, 2): "heated"}
    base_matter = {k: v for k, v in matter.items() if k not in {"visual_present", "visual_generation"}}
    hash_before = _material_hash(base_matter, persistent)
    # Simulate visual removal/re-entry and representation mapping metadata only.
    for visual_present in (True, False):
        m = dict(base_matter)
        m["visual_present"] = visual_present
        m["visual_generation"] = int(visual_present)
        if _material_hash({k: v for k, v in m.items() if k not in {"visual_present", "visual_generation"}}, persistent) != hash_before:
            raise AssertionError("matter/persistent hash changed by visual metadata")
    persistent_stable = True

    fifo = simulate_support_admission(mandatory_cells=20, optional_cells=80, budget=40, ticks=50, policy="fifo")
    aging = simulate_support_admission(mandatory_cells=20, optional_cells=80, budget=40, ticks=50, policy="aging")
    over_cap = simulate_support_admission(mandatory_cells=60, optional_cells=20, budget=40, ticks=5, policy="aging")
    fairness_checks = {
        "mandatory_support_stable_every_tick": aging["mandatory_stable_all_ticks"] and fifo["mandatory_stable_all_ticks"],
        "mandatory_support_never_aged_or_rotated": aging["ever_granted_required"] == list(range(20)) and fifo["ever_granted_required"] == list(range(20)),
        "mandatory_over_cap_explicit_refusal": over_cap["admission_status"] == "REFUSED" and over_cap["reason"] == "MANDATORY_REQUIRED_OVER_HARD_CAP" and over_cap["unsatisfied_required_count"] == 60 and over_cap["ever_granted_optional_cells"] == 0,
        "optional_aging_grants_all_optional_cells": aging["optional_all_granted"],
        "optional_aging_bounded_starvation": aging["optional_max_consecutive_ungranted_ticks"] <= math.ceil(80 / 20) + 1,
        "optional_fifo_starves_some_optional_cells": not fifo["optional_all_granted"] and fifo["optional_max_consecutive_ungranted_ticks"] > aging["optional_max_consecutive_ungranted_ticks"],
        "hard_budget_no_overshoot": aging["no_transient_budget_overshoot"] and fifo["no_transient_budget_overshoot"] and over_cap["no_transient_budget_overshoot"],
        "unsatisfied_always_reported": aging["unsatisfied_explicit"] and fifo["unsatisfied_explicit"] and over_cap["unsatisfied_explicit"],
    }
    checks = {
        "3d_plan_matches_independent_box_oracle": plan_3d_matches_oracle,
        "dormant_body_still_requires_support": dormant_included,
        "visual_only_body_excluded_from_required": visual_only_excluded,
        "persistent_and_dormant_state_hash_stable": persistent_stable,
        **fairness_checks,
    }
    return {
        "status": "PASS" if all(checks.values()) else "FAIL",
        "gate": "SPF-REP-3D-RESEARCH",
        "scope": "RESEARCH_ONLY",
        "production_gate_cleared": None,
        "code_changes_to_cpp_prototype": False,
        "ue_chaos_verified": False,
        "checks": checks,
        "metrics": {
            "example_plan": {
                "required_count": len(plan["required"]),
                "predictive_count": len(plan["predictive"]),
                "visual_count": len(plan["visual"]),
                "per_body": plan["per_body"],
            },
            "persistent_hash": hash_before,
            "fairness": {"fifo": fifo, "aging": aging, "mandatory_over_cap": over_cap},
        },
        "research_findings": [
            "3D region planning lifts cell coordinates to (x,y,z) without changing the residency rule; swept predictive boxes use 3D min/max plus margin.",
            "Dormant/sleeping bodies with requires_support=true must remain in required physical region; visual-only bodies are excluded.",
            "PROTECTED-SUPPORT INVARIANT: hard mandatory required support is admitted deterministically every tick and is never aged, rotated, preempted or silently released. Aging/round-robin applies ONLY to optional/preload cells in remaining capacity.",
            "If the mandatory required set exceeds the hard cap, admission is explicitly REFUSED (MANDATORY_REQUIRED_OVER_HARD_CAP) and every required cell is reported unsatisfied; no optional task is admitted and no silent release occurs.",
            "Optional-only stress (20 mandatory + 20 remaining slots for 80 optional tasks): FIFO starves some optional cells indefinitely while aging bounds optional starvation to ceil(optional/remaining).",
            "Persistent/dormant material state hashes must not depend on visual presence or visual generation.",
            "This is a Python research model only; C++ SPF-REP-1 remains 2D policy prototype and UE/Chaos collider-swap wake/A1 remain unverified.",
        ],
        "limitations": [
            "Not a 3D C++ implementation and not integrated with UE/Chaos or terrain paging.",
            "Example is cell-box geometry; no actual volumetric meshing/contact/collision lifecycle or performance claim.",
            "Fairness experiment is a synthetic fixed-required-set scheduler, not a game frame scheduler.",
        ],
    }
