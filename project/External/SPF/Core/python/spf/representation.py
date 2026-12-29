"""SPF-REP-1: isolated representation mapping / physical residency prototype access
and independent Python oracle for the documented region-plan contract.
"""
from __future__ import annotations

import math
from typing import Any

from .experiments import _run_core, core_backend_status
from .knowledge import SpfError


def _box_cells(min_x: float, max_x: float, min_y: float, max_y: float, cell: float) -> set[tuple[int, int]]:
    if max_x < min_x:
        min_x, max_x = max_x, min_x
    if max_y < min_y:
        min_y, max_y = max_y, min_y
    ix0 = math.floor(min_x / cell)
    ix1 = math.floor(max_x / cell)
    iy0 = math.floor(min_y / cell)
    iy1 = math.floor(max_y / cell)
    return {(x, y) for x in range(ix0, ix1 + 1) for y in range(iy0, iy1 + 1)}


def oracle_example_plan(cfg: dict[str, Any]) -> dict[str, list[list[int]]]:
    """Independent reimplementation of the documented region boundaries."""
    cell = float(cfg["cell_size_cm"])
    vr = float(cfg["visual_radius_cm"])
    req_r = float(cfg["required_radius_cm"])
    prep = float(cfg["collision_prepare_seconds"])
    margin_extra = float(cfg["safety_margin_cm"])
    fx, fy = [float(x) for x in cfg["focus_cm"]]
    bx, by = [float(x) for x in cfg["body_position_cm"]]
    vx, vy = [float(x) for x in cfg["body_velocity_cm_s"]]
    radius = float(cfg["body_radius_cm"])

    visual = _box_cells(fx - vr, fx + vr, fy - vr, fy + vr, cell)
    half = radius + req_r
    required = _box_cells(bx - half, bx + half, by - half, by + half, cell)
    px = bx + vx * prep
    py = by + vy * prep
    margin = radius + margin_extra
    if abs(vx) > 1e-9 or abs(vy) > 1e-9:
        predicted = _box_cells(
            min(bx, px) - margin,
            max(bx, px) + margin,
            min(by, py) - margin,
            max(by, py) + margin,
            cell,
        )
    else:
        predicted = set()
    predictive = predicted - required
    return {
        "required": [list(c) for c in sorted(required)],
        "predictive": [list(c) for c in sorted(predictive)],
        "visual": [list(c) for c in sorted(visual)],
    }


def run_prototype_raw() -> dict[str, Any]:
    status = core_backend_status()
    if not status["ready"]:
        raise SpfError("BACKEND_NOT_AVAILABLE", status["reason"] or "backend not ready", status)
    core = _run_core(["representation"])
    if core["result"].get("status") != "OK":
        raise SpfError("CORE_RESULT_ERROR", "representation prototype returned non-OK", {"result": core["result"]})
    return core["result"]


def verify_representation_prototype() -> dict[str, Any]:
    raw = run_prototype_raw()
    checks = raw.get("checks", [])
    failed_checks = [c["name"] for c in checks if not c.get("pass")]
    example_cfg = raw.get("example_plan", {}).get("config", {})
    expected = oracle_example_plan(example_cfg) if example_cfg else {}
    observed = {
        "required": raw.get("example_plan", {}).get("required", []),
        "predictive": raw.get("example_plan", {}).get("predictive", []),
        "visual": raw.get("example_plan", {}).get("visual", []),
    }
    oracle_equal = expected == observed and bool(expected)
    metrics = raw.get("metrics", {})
    invariants = {
        "all_cpp_scenario_checks_pass": bool(raw.get("passed")) and not failed_checks and bool(checks),
        "example_plan_matches_independent_oracle": oracle_equal,
        "visual_change_collider_mutations_zero": metrics.get("visual_change_collider_mutations") == 0,
        "peak_support_within_configured_hard_limit": metrics.get("peak_observed_support_chunks", 999)
        <= metrics.get("max_support_limit", -1),
        "predictive_preload_created_and_used": (metrics.get("predictive_preloads_created", 0) >= 1)
        and (metrics.get("predictive_preloads_used", 0) >= 1),
        "persistent_material_hash_stable": metrics.get("persistent_reentry_hash_stable") == 1,
        "dirty_work_localized_and_idempotent": metrics.get("dirty_cells_recomputed_single_tick") == 9
        and metrics.get("dirty_cells_recomputed_second_tick") == 0,
        "over_budget_required_reported_not_dropped": metrics.get("over_budget_required_count", 0) >= 1,
    }
    passed = all(invariants.values())
    return {
        "status": "PASS" if passed else "FAIL",
        "prototype_id": "SPF-REP-1",
        "prototype_status": raw.get("prototype_status"),
        "scope_note": raw.get("scope_note"),
        "cpp_result": raw,
        "oracle": {
            "oracle_id": "SPF-REP-INDEPENDENT-PYTHON-REGION-ORACLE",
            "pass": oracle_equal,
            "expected": expected,
            "observed": observed,
        },
        "failed_cpp_checks": failed_checks,
        "invariants": invariants,
        "pass": passed,
    }
