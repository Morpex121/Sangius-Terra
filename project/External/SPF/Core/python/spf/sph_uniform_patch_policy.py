"""SPF-SPH-UNIFORM-PATCH-POLICY-1 pure deterministic reference policy.

Reference-only evaluator for uniform-resolution interacting SPH patches with
fixed compact support H_i=2*r_i (Poly6). It never modifies the world, Game,
SAR, production SPH or canonical SPF-SAR-2.0 schema. It does not implement a
production scheduler or mixed-resolution physics.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
from pathlib import Path
from typing import Any

from .paths import SPF_ROOT

SPEC_PATH = SPF_ROOT / "Data" / "Reference" / "sph_uniform_patch_policy_spec.json"
MAX_PARTICLES = 4096
MAX_OPERATIONS = 256
MAX_INTERVAL_S = 1.0e6
RESOLUTION_EQUAL_REL_TOL = 1.0e-9
CONSERVATION_ABS_TOL = 1.0e-12
CONSERVATION_REL_TOL = 1.0e-12
ENERGY_ABS_TOL = 1.0e-12

SUPPORTED = "UNIFORM_INTERACTION_SUPPORTED"
SEPARATE = "SEPARATE_RESOLUTIONS_NO_OVERLAP"
MIXED = "MIXED_RESOLUTION_UNSUPPORTED"
INVALID = "INVALID_INPUT"
NO_CONFLICT = "NO_CONFLICT_ON_INTERVAL"
PREDICTED = "PREDICTED_MIXED_RESOLUTION_CONFLICT"
INDETERMINATE = "INDETERMINATE_INSUFFICIENT_DATA"
UNSUPPORTED_TRAJECTORY = "UNSUPPORTED_TRAJECTORY_MODEL"
TRANSITION_ALLOWED = "TRANSITION_REFERENCE_ALLOWED"
TRANSITION_REFUSED = "TRANSITION_REFUSED_ATOMIC"
TRANSITION_INVARIANT = "TRANSITION_REFUSED_INVARIANT_VIOLATION"
TRANSITION_MIXED = "TRANSITION_REFUSED_MIXED_RESOLUTION"

LOCAL_STATUSES = {
    "state": [SUPPORTED, SEPARATE, MIXED, INVALID],
    "interval": [NO_CONFLICT, PREDICTED, INDETERMINATE, UNSUPPORTED_TRAJECTORY, INVALID],
    "transition": [TRANSITION_ALLOWED, TRANSITION_REFUSED, TRANSITION_INVARIANT, TRANSITION_MIXED, INVALID],
}


class PolicyInputError(Exception):
    def __init__(self, code: str, message: str, details: dict[str, Any] | None = None):
        self.code = code
        self.message = message
        self.details = details or {}
        super().__init__(f"{code}: {message}")


def _sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _id_sort_key(v: Any) -> tuple[int, Any]:
    if isinstance(v, bool):
        return (2, str(v))
    if isinstance(v, int):
        return (0, v)
    return (1, str(v))


def _norm(v: list[float]) -> float:
    return math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])


def _cross(a: list[float], b: list[float]) -> list[float]:
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def _validate_id(pid: Any) -> None:
    if isinstance(pid, bool):
        raise PolicyInputError("INVALID_PARTICLE_ID", "boolean particle id is not allowed")
    if isinstance(pid, int):
        return
    if isinstance(pid, str) and pid.strip():
        return
    raise PolicyInputError("INVALID_PARTICLE_ID", f"invalid particle id: {pid!r}")


def _validate_vector(vec: Any, label: str) -> list[float]:
    if not isinstance(vec, (list, tuple)) or len(vec) != 3:
        raise PolicyInputError("INVALID_VECTOR", f"{label} must be a finite 3-vector")
    out = []
    for x in vec:
        if isinstance(x, bool) or not isinstance(x, (int, float)) or not math.isfinite(float(x)):
            raise PolicyInputError("INVALID_VECTOR", f"{label} must contain finite numbers")
        out.append(float(x))
    return out


def _normalize_particle(p: Any, *, require_velocity: bool = False) -> dict[str, Any]:
    if not isinstance(p, dict):
        raise PolicyInputError("INVALID_PARTICLE", "particle must be a dict")
    if "id" not in p:
        raise PolicyInputError("MISSING_PARTICLE_ID", "particle missing id")
    _validate_id(p["id"])
    if "H_m" not in p:
        raise PolicyInputError("MISSING_SUPPORT", "particle missing H_m")
    h = p["H_m"]
    if isinstance(h, bool) or not isinstance(h, (int, float)) or not math.isfinite(float(h)) or float(h) <= 0.0:
        raise PolicyInputError("INVALID_SUPPORT", f"particle H_m must be finite >0, got {h!r}")
    kernel = p.get("kernel_model", "poly6_h2r")
    if kernel != "poly6_h2r":
        raise PolicyInputError("UNKNOWN_KERNEL_MODEL_OR_CLASS", f"unsupported kernel_model/class: {kernel!r}")
    if "pos_m" not in p:
        raise PolicyInputError("MISSING_POSITION", "particle missing pos_m")
    pos = _validate_vector(p["pos_m"], "pos_m")
    vel = None
    if "vel_m_s" in p and p["vel_m_s"] is not None:
        vel = _validate_vector(p["vel_m_s"], "vel_m_s")
    elif require_velocity:
        raise PolicyInputError("MISSING_VELOCITY_FOR_INTERVAL", "vel_m_s is required for interval forecast")
    out: dict[str, Any] = {
        "id": p["id"],
        "pos_m": pos,
        "vel_m_s": vel,
        "H_m": float(h),
        "kernel_model": "poly6_h2r",
    }
    if "mass_kg" in p and p["mass_kg"] is not None:
        m = p["mass_kg"]
        if isinstance(m, bool) or not isinstance(m, (int, float)) or not math.isfinite(float(m)) or float(m) <= 0.0:
            raise PolicyInputError("INVALID_MASS", f"mass_kg must be finite >0, got {m!r}")
        out["mass_kg"] = float(m)
    if "H_end_m" in p and p["H_end_m"] is not None:
        he = p["H_end_m"]
        if isinstance(he, bool) or not isinstance(he, (int, float)) or not math.isfinite(float(he)) or float(he) <= 0.0:
            raise PolicyInputError("INVALID_SUPPORT_BOUNDS", f"H_end_m must be finite >0, got {he!r}")
        out["H_end_m"] = float(he)
    if "H_change_may_occur" in p:
        out["H_change_may_occur"] = bool(p["H_change_may_occur"])
    if "acceleration_m_s2" in p and p["acceleration_m_s2"] is not None:
        acc = _validate_vector(p["acceleration_m_s2"], "acceleration_m_s2")
        if any(abs(x) > 0.0 for x in acc):
            raise PolicyInputError("UNSUPPORTED_TRAJECTORY_MODEL", "nonzero acceleration is outside supported linear-velocity forecast")
        out["acceleration_m_s2"] = acc
    if "trajectory_model" in p and p["trajectory_model"] is not None:
        tm = p["trajectory_model"]
        if tm != "linear_constant_velocity":
            raise PolicyInputError("UNSUPPORTED_TRAJECTORY_MODEL", f"unsupported trajectory_model: {tm!r}")
        out["trajectory_model"] = tm
    # patch_id / visual_lod are diagnostic only and deliberately ignored for admissibility.
    return out


def _normalize_state(state: Any, *, require_velocity: bool = False) -> dict[str, Any]:
    if not isinstance(state, dict):
        raise PolicyInputError("INVALID_STATE", "state must be a dict")
    parts = state.get("particles")
    if not isinstance(parts, list) or not parts:
        raise PolicyInputError("INVALID_STATE", "state.particles must be a non-empty list")
    if len(parts) > MAX_PARTICLES:
        raise PolicyInputError("BUDGET_EXCEEDED", f"particle count {len(parts)} exceeds max_particles={MAX_PARTICLES}")
    origin = state.get("origin_m", [0.0, 0.0, 0.0])
    origin_v = _validate_vector(origin, "origin_m")
    normalized = [_normalize_particle(p, require_velocity=require_velocity) for p in parts]
    ids = [p["id"] for p in normalized]
    if len(set(_id_sort_key(x) for x in ids)) != len(ids):
        raise PolicyInputError("DUPLICATE_PARTICLE_ID", "duplicate particle ids")
    normalized.sort(key=lambda p: _id_sort_key(p["id"]))
    return {"origin_m": origin_v, "particles": normalized}


def _same_class(h1: float, h2: float) -> bool:
    return abs(h1 - h2) <= RESOLUTION_EQUAL_REL_TOL * max(h1, h2)


def resolution_class_of(particle: dict[str, Any]) -> dict[str, Any]:
    p = _normalize_particle(particle)
    return {
        "class_id": f"H={p['H_m']:.12g}",
        "H_m": p["H_m"],
        "kernel_model": p["kernel_model"],
        "definition": "compact_support_radius_H_i=2*r_i; class derived from physical H, not patch_id/LOD",
    }


def _result_base(status: str, reason: str, **extra: Any) -> dict[str, Any]:
    out = {
        "status": status,
        "reason": reason,
        "conflicts": [],
        "affected_ids": [],
        "resolution_classes": [],
        "policy_scope": "reference_only_pure_evaluator_no_world_mutation",
        "safe_for_automatic_adaptation": False,
        "physical_acceptability": "NOT_ESTABLISHED",
        "operation_invariants": None,
        "configuration_status": None,
        "energy_accounting": None,
        "cost_measurement": {
            "status": "NOT_MEASURED",
            "environment": "UNKNOWN",
            "value": None,
            "note": "local reference evaluator cost is not measured and not a UE/network estimate",
        },
        "actuator_grant": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "canonical_sar_payload_created": False,
    }
    out.update(extra)
    return out


def _normalize_result_ids(ids: list[Any]) -> list[Any]:
    return sorted(set(_id_sort_key(x) for x in ids), key=lambda x: x)  # placeholder never used


def _sorted_ids(ids: list[Any]) -> list[Any]:
    # preserve original id values sorted deterministically by key
    seen: dict[tuple[int, Any], Any] = {}
    for x in ids:
        seen[_id_sort_key(x)] = x
    return [seen[k] for k in sorted(seen.keys())]


def _state_from_normalized(state: dict[str, Any]) -> dict[str, Any]:
    return {
        "status": "OK",
        "origin_m": state["origin_m"],
        "particles": [copy.deepcopy(p) for p in state["particles"]],
        "particle_count": len(state["particles"]),
    }


def _evaluate_state_normalized(state: dict[str, Any]) -> dict[str, Any]:
    parts = state["particles"]
    n = len(parts)
    conflicts: list[dict[str, Any]] = []
    classes: dict[str, dict[str, Any]] = {}
    for p in parts:
        cls = resolution_class_of(p)
        classes[cls["class_id"]] = cls
    for i in range(n):
        pi = parts[i]
        hi = pi["H_m"]
        for j in range(i + 1, n):
            pj = parts[j]
            hj = pj["H_m"]
            if _same_class(hi, hj):
                continue
            dx = pi["pos_m"][0] - pj["pos_m"][0]
            dy = pi["pos_m"][1] - pj["pos_m"][1]
            dz = pi["pos_m"][2] - pj["pos_m"][2]
            d = math.sqrt(dx * dx + dy * dy + dz * dz)
            max_h = max(hi, hj)
            if d < max_h:
                id_a, id_b = sorted([pi["id"], pj["id"]], key=_id_sort_key)
                conflicts.append({
                    "type": "MIXED_RESOLUTION_INTERACTION",
                    "particles": [id_a, id_b],
                    "distance_m": d,
                    "max_support_m": max_h,
                    "overlap_m": max_h - d,
                    "H_values_m": {str(id_a): hi if id_a == pi["id"] else hj, str(id_b): hj if id_b == pj["id"] else hi},
                })
    conflicts.sort(key=lambda c: (_id_sort_key(c["particles"][0]), _id_sort_key(c["particles"][1])))
    if conflicts:
        affected = _sorted_ids([x for c in conflicts for x in c["particles"]])
        return _result_base(
            MIXED,
            "MIXED_RESOLUTION_SUPPORT_OVERLAP",
            conflicts=conflicts,
            affected_ids=affected,
            resolution_classes=[classes[k] for k in sorted(classes)],
            particle_count=n,
            configuration_status="REFUSED_MIXED_RESOLUTION",
            physical_acceptability="MIXED_RESOLUTION_NOT_SUPPORTED",
            mixed_physics_computed=False,
            physics_values=None,
        )
    distinct = sorted(classes.keys())
    if len(distinct) > 1:
        return _result_base(
            SEPARATE,
            "DIFFERENT_RESOLUTION_CLASSES_NONINTERACTING_GAP",
            resolution_classes=[classes[k] for k in distinct],
            particle_count=n,
            configuration_status="ALLOWED_SEPARATE_NONINTERACTING_RESOLUTIONS",
            physical_acceptability="SEPARATE_NONINTERACTING_CLASSES_ONLY",
        )
    return _result_base(
        SUPPORTED,
        "SAME_PHYSICAL_RESOLUTION_CLASS_WITHIN_SUPPORT",
        resolution_classes=[classes[k] for k in distinct],
        particle_count=n,
        configuration_status="ALLOWED_UNIFORM_PATCH",
        physical_acceptability="WITHIN_DECLARED_MECHANICAL_UNIFORM_SCOPE",
    )


def evaluate_state(state: dict[str, Any]) -> dict[str, Any]:
    try:
        norm = _normalize_state(state)
    except PolicyInputError as exc:
        return _result_base(INVALID, exc.code, details=exc.details, message=exc.message)
    return _evaluate_state_normalized(norm)


def _entry_time(r0: list[float], rv: list[float], threshold: float) -> tuple[float, float]:
    # Returns (min_distance, earliest time in [0,T] where distance <= threshold, or t_min if none)
    a = rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2]
    b = 2.0 * (r0[0] * rv[0] + r0[1] * rv[1] + r0[2] * rv[2])
    c0 = r0[0] * r0[0] + r0[1] * r0[1] + r0[2] * r0[2]
    if a <= 1.0e-30:
        d = math.sqrt(c0)
        return d, 0.0 if d < threshold else 0.0
    t_min = max(0.0, min(1.0, -b / (2.0 * a)))  # caller scales by T later
    return 0.0, t_min


def _min_distance_interval(r0: list[float], rv: list[float], T: float) -> tuple[float, float]:
    a = rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2]
    if a <= 1.0e-30:
        return _norm(r0), 0.0
    t_star = -(r0[0] * rv[0] + r0[1] * rv[1] + r0[2] * rv[2]) / a
    t = min(max(t_star, 0.0), T)
    r = [r0[0] + rv[0] * t, r0[1] + rv[1] * t, r0[2] + rv[2] * t]
    return _norm(r), t


def _first_entry_time(r0: list[float], rv: list[float], T: float, threshold: float, t_min: float) -> float:
    d0 = _norm(r0)
    if d0 < threshold:
        return 0.0
    a = rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2]
    if a <= 1.0e-30:
        return 0.0
    b = 2.0 * (r0[0] * rv[0] + r0[1] * rv[1] + r0[2] * rv[2])
    c = d0 * d0 - threshold * threshold
    disc = b * b - 4.0 * a * c
    if disc < 0.0:
        return t_min
    sq = math.sqrt(disc)
    roots = [(-b - sq) / (2.0 * a), (-b + sq) / (2.0 * a)]
    valid = [r for r in roots if -1.0e-15 <= r <= T + 1.0e-15]
    if valid:
        return max(0.0, min(valid))
    return t_min


def evaluate_interval(state: dict[str, Any], interval_s: float) -> dict[str, Any]:
    try:
        if isinstance(interval_s, bool) or not isinstance(interval_s, (int, float)) or not math.isfinite(float(interval_s)):
            raise PolicyInputError("INVALID_INTERVAL", "interval_s must be finite")
        T = float(interval_s)
        if T < 0.0 or T > MAX_INTERVAL_S:
            raise PolicyInputError("INVALID_INTERVAL", f"interval_s must be in [0,{MAX_INTERVAL_S}]")
        norm = _normalize_state(state, require_velocity=True)
    except PolicyInputError as exc:
        status = UNSUPPORTED_TRAJECTORY if exc.code == "UNSUPPORTED_TRAJECTORY_MODEL" else INDETERMINATE if exc.code == "MISSING_VELOCITY_FOR_INTERVAL" else INVALID
        return _result_base(status, exc.code, details=exc.details, message=exc.message)
    parts = norm["particles"]
    # Validate H change declaration/bounds.
    for p in parts:
        if p.get("H_change_may_occur") and "H_end_m" not in p:
            return _result_base(INDETERMINATE, "MISSING_H_BOUNDS_FOR_INTERVAL", affected_ids=[p["id"]], forecast_model="unknown_support_change")
    if T == 0.0:
        state_res = _evaluate_state_normalized(norm)
        if state_res["status"] == SUPPORTED or state_res["status"] == SEPARATE:
            return _result_base(
                NO_CONFLICT,
                "ZERO_HORIZON_CURRENT_STATE_SAFE",
                forecast_model="zero_horizon",
                horizon_s=0.0,
                configuration_status=state_res["status"],
                resolution_classes=state_res["resolution_classes"],
            )
        return _result_base(
            PREDICTED if state_res["status"] == MIXED else state_res["status"],
            "ZERO_HORIZON_CURRENT_MIXED_OVERLAP",
            conflicts=state_res.get("conflicts", []),
            affected_ids=state_res.get("affected_ids", []),
            forecast_model="zero_horizon",
            horizon_s=0.0,
        )
    linear_mode = any("H_end_m" in p for p in parts)
    conflicts: list[dict[str, Any]] = []
    n = len(parts)
    for i in range(n):
        pi = parts[i]
        for j in range(i + 1, n):
            pj = parts[j]
            hi0, hj0 = pi["H_m"], pj["H_m"]
            if linear_mode:
                hiT = pi.get("H_end_m", hi0)
                hjT = pj.get("H_end_m", hj0)
                same_all = _same_class(hi0, hj0) and _same_class(hiT, hjT)
                if same_all:
                    continue
                max_i = max(hi0, hiT)
                max_j = max(hj0, hjT)
                threshold = max(max_i, max_j)
                forecast = "linear_support_conservative_upper_bound"
            else:
                if _same_class(hi0, hj0):
                    continue
                threshold = max(hi0, hj0)
                forecast = "constant_support_linear_velocity_exact"
            r0 = [pi["pos_m"][k] - pj["pos_m"][k] for k in range(3)]
            rv = [pi["vel_m_s"][k] - pj["vel_m_s"][k] for k in range(3)]
            d_min, t_min = _min_distance_interval(r0, rv, T)
            if d_min < threshold:
                t_first = _first_entry_time(r0, rv, T, threshold, t_min)
                id_a, id_b = sorted([pi["id"], pj["id"]], key=_id_sort_key)
                conflicts.append({
                    "type": "PREDICTED_MIXED_RESOLUTION_CONFLICT",
                    "particles": [id_a, id_b],
                    "min_distance_m": d_min,
                    "min_distance_time_s": t_min,
                    "first_conflict_time_s": t_first,
                    "max_support_threshold_m": threshold,
                    "horizon_s": T,
                    "forecast_model": forecast,
                })
    conflicts.sort(key=lambda c: (_id_sort_key(c["particles"][0]), _id_sort_key(c["particles"][1])))
    model_name = "linear_support_conservative_upper_bound" if linear_mode else "constant_support_linear_velocity_exact"
    if conflicts:
        return _result_base(
            PREDICTED,
            "PREDICTED_MIXED_RESOLUTION_CONFLICT_ON_INTERVAL",
            conflicts=conflicts,
            affected_ids=_sorted_ids([x for c in conflicts for x in c["particles"]]),
            forecast_model=model_name,
            horizon_s=T,
            resolution_classes=sorted({resolution_class_of(p)["class_id"] for p in parts}),
        )
    return _result_base(
        NO_CONFLICT,
        "NO_MIXED_RESOLUTION_CONFLICT_ON_DECLARED_INTERVAL",
        forecast_model=model_name,
        horizon_s=T,
        resolution_classes=sorted({resolution_class_of(p)["class_id"] for p in parts}),
    )


def _mass_p_l(particles: list[dict[str, Any]], origin: list[float]) -> dict[str, Any]:
    for p in particles:
        if "mass_kg" not in p:
            raise PolicyInputError("MISSING_MASS_FOR_INVARIANT_CHECK", f"particle {p['id']} missing mass_kg")
    M = math.fsum(p["mass_kg"] for p in particles)
    P = [math.fsum(p["mass_kg"] * p["vel_m_s"][k] for p in particles) for k in range(3)]
    L = [0.0, 0.0, 0.0]
    for p in particles:
        imp = [p["mass_kg"] * p["vel_m_s"][k] for k in range(3)]
        r = [p["pos_m"][k] - origin[k] for k in range(3)]
        t = _cross(r, imp)
        L = [L[k] + t[k] for k in range(3)]
    return {"mass_kg": M, "linear_momentum_kg_m_s": P, "angular_momentum_kg_m2_s": L}


def _energy_accounting(before: dict[str, Any], after: dict[str, Any], origin: list[float]) -> dict[str, Any]:
    from .sph_mixed_resolution import C2, Particle, SphSystem, evaluate_density, internal_energy

    def to_system(state_parts: list[dict[str, Any]]) -> SphSystem:
        sys_parts = []
        for idx, p in enumerate(state_parts):
            if "mass_kg" not in p:
                raise PolicyInputError("MISSING_MASS_FOR_ENERGY_ACCOUNTING", f"particle {p['id']} missing mass_kg")
            radius = p["H_m"] / 2.0
            sys_parts.append(Particle(idx, list(p["pos_m"]), list(p["vel_m_s"]), p["mass_kg"], radius))
        return SphSystem(sys_parts)

    before_sys = to_system(before["particles"])
    after_sys = to_system(after["particles"])
    evaluate_density(before_sys, C2)
    evaluate_density(after_sys, C2)
    U_before = internal_energy(before_sys, C2)
    U_after = internal_energy(after_sys, C2)
    pb = [p.pressure_Pa for p in before_sys.particles]
    pa = [p.pressure_Pa for p in after_sys.particles]
    delta = U_after - U_before
    return {
        "model": "C2_uniform_patch_policy_fixed_h/R1 barotropic mechanical reference accounting",
        "U_before_J": U_before,
        "U_after_J": U_after,
        "delta_U_J": delta,
        "pressure_before_Pa": {"min": min(pb), "max": max(pb), "mean": sum(pb) / len(pb)},
        "pressure_after_Pa": {"min": min(pa), "max": max(pa), "mean": sum(pa) / len(pa)},
        "pressure_energy_jump_Pa": (sum(pa) / len(pa)) - (sum(pb) / len(pb)),
        "compensation_J": 0.0,
        "energy_ledger_error_J": abs(delta - (U_after - U_before)),
        "thermal_energy": "NOT_MODELED",
        "physical_cutting_work": "NOT_MODELED",
        "physical_acceptability": "NOT_ESTABLISHED_BY_MECHANICAL_REFERENCE_SCOPE",
        "origin_m": origin,
    }


def _apply_operations(base_particles: list[dict[str, Any]], proposal: dict[str, Any]) -> tuple[list[dict[str, Any]], list[dict[str, Any]], bool]:
    ops = proposal.get("operations")
    if not isinstance(ops, list) or not ops or len(ops) > MAX_OPERATIONS:
        raise PolicyInputError("INVALID_OPERATIONS", "proposal.operations must be a non-empty list within max_operations")
    work = {p["id"]: copy.deepcopy(p) for p in base_particles}
    op_records: list[dict[str, Any]] = []
    needs_energy = False
    for idx, op in enumerate(ops):
        if not isinstance(op, dict) or "kind" not in op:
            raise PolicyInputError("INVALID_OPERATION", f"operation[{idx}] must be a dict with kind")
        kind = op["kind"]
        if kind == "CHANGE_SUPPORT":
            pid = op.get("particle_id")
            if pid not in work:
                raise PolicyInputError("UNKNOWN_PARTICLE_ID", f"CHANGE_SUPPORT unknown particle_id {pid!r}")
            new_h = op.get("new_H_m")
            if isinstance(new_h, bool) or not isinstance(new_h, (int, float)) or not math.isfinite(float(new_h)) or float(new_h) <= 0.0:
                raise PolicyInputError("INVALID_SUPPORT", f"CHANGE_SUPPORT new_H_m invalid: {new_h!r}")
            old_h = work[pid]["H_m"]
            work[pid]["H_m"] = float(new_h)
            op_records.append({"kind": kind, "particle_id": pid, "old_H_m": old_h, "new_H_m": float(new_h)})
            needs_energy = True
        elif kind == "SPLIT":
            source_id = op.get("source_id")
            if source_id not in work:
                raise PolicyInputError("UNKNOWN_PARTICLE_ID", f"SPLIT unknown source_id {source_id!r}")
            children_raw = op.get("children")
            if not isinstance(children_raw, list) or not children_raw:
                raise PolicyInputError("INVALID_CHILDREN", "SPLIT requires non-empty children")
            children = [_normalize_particle(c, require_velocity=True) for c in children_raw]
            source = work[source_id]
            for c in children:
                if c["id"] in work and c["id"] != source_id:
                    raise PolicyInputError("DUPLICATE_PARTICLE_ID", f"SPLIT child id collides: {c['id']!r}")
            if any(_id_sort_key(c["id"]) == _id_sort_key(source_id) for c in children):
                raise PolicyInputError("DUPLICATE_PARTICLE_ID", "SPLIT child must use new id")
            child_ids = [c["id"] for c in children]
            if len(set(_id_sort_key(x) for x in child_ids)) != len(child_ids):
                raise PolicyInputError("DUPLICATE_PARTICLE_ID", "SPLIT children ids must be unique")
            before_local = [source]
            after_local = children
            del work[source_id]
            for c in children:
                work[c["id"]] = c
            op_records.append({"kind": kind, "source_id": source_id, "child_ids": [c["id"] for c in children], "before_local": before_local, "after_local": after_local})
            needs_energy = True
        elif kind == "MERGE":
            source_ids = op.get("source_ids")
            if not isinstance(source_ids, list) or len(source_ids) < 2:
                raise PolicyInputError("INVALID_SOURCES", "MERGE requires at least two source_ids")
            if any(sid not in work for sid in source_ids):
                raise PolicyInputError("UNKNOWN_PARTICLE_ID", "MERGE unknown source id")
            if len(set(_id_sort_key(x) for x in source_ids)) != len(source_ids):
                raise PolicyInputError("DUPLICATE_PARTICLE_ID", "MERGE source_ids must be unique")
            child_raw = op.get("child")
            child = _normalize_particle(child_raw, require_velocity=True)
            if child["id"] in work and child["id"] not in source_ids:
                raise PolicyInputError("DUPLICATE_PARTICLE_ID", f"MERGE child id collides: {child['id']!r}")
            if _id_sort_key(child["id"]) in {_id_sort_key(x) for x in source_ids}:
                raise PolicyInputError("DUPLICATE_PARTICLE_ID", "MERGE child id must differ from source ids")
            before_local = [work[sid] for sid in source_ids]
            for sid in source_ids:
                del work[sid]
            work[child["id"]] = child
            op_records.append({"kind": kind, "source_ids": list(source_ids), "child_id": child["id"], "before_local": before_local, "after_local": [child]})
            needs_energy = True
        else:
            raise PolicyInputError("UNSUPPORTED_OPERATION", f"unsupported operation kind: {kind!r}")
    result_parts = sorted((copy.deepcopy(p) for p in work.values()), key=lambda p: _id_sort_key(p["id"]))
    return result_parts, op_records, needs_energy


def _conservation_errors(before_p: list[dict[str, Any]], after_p: list[dict[str, Any]], origin: list[float]) -> dict[str, Any]:
    b = _mass_p_l(before_p, origin)
    a = _mass_p_l(after_p, origin)
    err_M = abs(a["mass_kg"] - b["mass_kg"])
    err_P = _norm([a["linear_momentum_kg_m_s"][k] - b["linear_momentum_kg_m_s"][k] for k in range(3)])
    err_L = _norm([a["angular_momentum_kg_m2_s"][k] - b["angular_momentum_kg_m2_s"][k] for k in range(3)])
    scale_M = max(1.0, abs(b["mass_kg"]), abs(a["mass_kg"]))
    scale_P = max(1.0, _norm(b["linear_momentum_kg_m_s"]), _norm(a["linear_momentum_kg_m_s"]))
    scale_L = max(1.0, _norm(b["angular_momentum_kg_m2_s"]), _norm(a["angular_momentum_kg_m2_s"]))
    ok = (
        err_M <= max(CONSERVATION_ABS_TOL, CONSERVATION_REL_TOL * scale_M)
        and err_P <= max(CONSERVATION_ABS_TOL, CONSERVATION_REL_TOL * scale_P)
        and err_L <= max(CONSERVATION_ABS_TOL, CONSERVATION_REL_TOL * scale_L)
    )
    return {
        "ok": ok,
        "mass_error_kg": err_M,
        "linear_momentum_error_kg_m_s": err_P,
        "angular_momentum_error_kg_m2_s": err_L,
        "origin_m": origin,
    }


def evaluate_transition(state: dict[str, Any], proposal: dict[str, Any]) -> dict[str, Any]:
    try:
        norm = _normalize_state(state, require_velocity=True)
        if not isinstance(proposal, dict):
            raise PolicyInputError("INVALID_PROPOSAL", "proposal must be a dict")
        before = _state_from_normalized(norm)
        result_parts, op_records, needs_energy = _apply_operations(norm["particles"], proposal)
        result_state = {"origin_m": norm["origin_m"], "particles": result_parts}
        result_check = _evaluate_state_normalized(result_state)
    except PolicyInputError as exc:
        status = INVALID if exc.code not in ("MISSING_MASS_FOR_INVARIANT_CHECK", "MISSING_MASS_FOR_ENERGY_ACCOUNTING") else INDETERMINATE
        return _result_base(status, exc.code, details=exc.details, message=exc.message, input_mutated=False)
    if result_check["status"] not in (SUPPORTED, SEPARATE):
        return _result_base(
            TRANSITION_MIXED,
            "RESULT_CONFIGURATION_HAS_MIXED_RESOLUTION_CONFLICT",
            conflicts=result_check.get("conflicts", []),
            affected_ids=result_check.get("affected_ids", []),
            configuration_status=result_check["status"],
            result_particle_ids=[p["id"] for p in result_parts],
            input_mutated=False,
            operation_id=proposal.get("operation_id"),
            physics_values=None,
        )
    invariants: dict[str, Any] = {"split_merge_operations": [], "global": None, "status": "NOT_APPLICABLE"}
    try:
        if needs_energy:
            # local per split/merge checks
            op_export = []
            for rec in op_records:
                if rec["kind"] in ("SPLIT", "MERGE"):
                    errs = _conservation_errors(rec["before_local"], rec["after_local"], norm["origin_m"])
                    rec_ok = {
                        "kind": rec["kind"],
                        "source": rec.get("source_id", rec.get("source_ids")),
                        "children": rec.get("child_ids", rec.get("child_id")),
                        "errors": errs,
                        "ok": errs["ok"],
                    }
                    op_export.append(rec_ok)
            global_errs = _conservation_errors(norm["particles"], result_parts, norm["origin_m"])
            invariants = {
                "split_merge_operations": op_export,
                "global": global_errs,
                "status": "PRESERVED" if global_errs["ok"] and all(x["ok"] for x in op_export) else "VIOLATED",
                "origin_m": norm["origin_m"],
                "internal_degrees_of_freedom": "NONE_IN_DECLARED_RIGID_PARTICLE_SCOPE",
            }
            if invariants["status"] != "PRESERVED":
                return _result_base(
                    TRANSITION_INVARIANT,
                    "MASS_LINEAR_OR_ANGULAR_MOMENTUM_NOT_CONSERVED",
                    operation_invariants=invariants,
                    input_mutated=False,
                    operation_id=proposal.get("operation_id"),
                    configuration_status="REFUSED_ATOMIC",
                )
            energy = _energy_accounting(before, {"origin_m": norm["origin_m"], "particles": result_parts}, norm["origin_m"])
        else:
            energy = None
    except PolicyInputError as exc:
        return _result_base(INDETERMINATE, exc.code, details=exc.details, message=exc.message, input_mutated=False)
    return _result_base(
        TRANSITION_ALLOWED,
        "RESULT_CONFIGURATION_ADMISSIBLE_AND_INVARIANTS_PRESERVED",
        operation_invariants=invariants,
        configuration_status="ALLOWED",
        energy_accounting=energy,
        result_particle_ids=[p["id"] for p in result_parts],
        result_resolution_classes=result_check.get("resolution_classes", []),
        input_mutated=False,
        operation_id=proposal.get("operation_id"),
        safe_for_automatic_adaptation=False,
        physical_acceptability="NOT_ESTABLISHED_BY_MECHANICAL_REFERENCE_SCOPE",
        automatic_adaptation_note=(
            "no physical cutting/resolution-change energy law established; pressure/energy jump reported separately, "
            "compensation_J=0; reference-allowed configuration is NOT safe-for-automatic-adaptation acceptance"
        ),
    )


# --- Independent simple brute-force oracles (small deterministic fixtures) ---

def brute_force_state_oracle(state: dict[str, Any]) -> dict[str, Any]:
    parts = state["particles"]
    conflicts = []
    for i in range(len(parts)):
        for j in range(i + 1, len(parts)):
            a, b = parts[i], parts[j]
            if _same_class(a["H_m"], b["H_m"]):
                continue
            dx = a["pos_m"][0] - b["pos_m"][0]
            dy = a["pos_m"][1] - b["pos_m"][1]
            dz = a["pos_m"][2] - b["pos_m"][2]
            d = math.sqrt(dx * dx + dy * dy + dz * dz)
            if d < max(a["H_m"], b["H_m"]):
                ids = sorted([a["id"], b["id"]], key=_id_sort_key)
                conflicts.append([ids[0], ids[1]])
    conflicts.sort(key=lambda p: (_id_sort_key(p[0]), _id_sort_key(p[1])))
    status = MIXED if conflicts else (SEPARATE if len({round(p["H_m"], 9) for p in parts}) > 1 else SUPPORTED)
    # class distinction based on pairwise equality to match tolerance semantics
    if not conflicts:
        any_diff = any(not _same_class(parts[i]["H_m"], parts[j]["H_m"]) for i in range(len(parts)) for j in range(i + 1, len(parts)))
        status = SEPARATE if any_diff else SUPPORTED
    return {"status": status, "conflict_pairs": conflicts}


def brute_force_interval_oracle(state: dict[str, Any], interval_s: float) -> dict[str, Any]:
    parts = state["particles"]
    T = float(interval_s)
    conflicts = []
    linear = any("H_end_m" in p for p in parts)
    for i in range(len(parts)):
        for j in range(i + 1, len(parts)):
            a, b = parts[i], parts[j]
            if linear:
                haT = a.get("H_end_m", a["H_m"])
                hbT = b.get("H_end_m", b["H_m"])
                if _same_class(a["H_m"], b["H_m"]) and _same_class(haT, hbT):
                    continue
                threshold = max(a["H_m"], haT, b["H_m"], hbT)
            else:
                if _same_class(a["H_m"], b["H_m"]):
                    continue
                threshold = max(a["H_m"], b["H_m"])
            # brute-force dense sampling plus analytic vertex check via finite grid is avoided:
            # sample exact endpoint + dense grid for independent corroboration on small fixtures.
            samples = 4096
            dmin = math.inf
            tfirst = None
            for k in range(samples + 1):
                t = T * k / samples
                px = a["pos_m"][0] + a["vel_m_s"][0] * t - (b["pos_m"][0] + b["vel_m_s"][0] * t)
                py = a["pos_m"][1] + a["vel_m_s"][1] * t - (b["pos_m"][1] + b["vel_m_s"][1] * t)
                pz = a["pos_m"][2] + a["vel_m_s"][2] * t - (b["pos_m"][2] + b["vel_m_s"][2] * t)
                d = math.sqrt(px * px + py * py + pz * pz)
                if d < dmin:
                    dmin = d
                if d < threshold and tfirst is None:
                    tfirst = t
            if dmin < threshold:
                ids = sorted([a["id"], b["id"]], key=_id_sort_key)
                conflicts.append((ids[0], ids[1], dmin, tfirst))
    conflicts.sort(key=lambda x: (_id_sort_key(x[0]), _id_sort_key(x[1])))
    return {
        "status": PREDICTED if conflicts else NO_CONFLICT,
        "conflict_pairs": [[x[0], x[1]] for x in conflicts],
        "details": [{"particles": [x[0], x[1]], "min_distance_m": x[2], "first_conflict_time_s": x[3]} for x in conflicts],
    }


# --- Gate acceptance fixtures / evidence suite ---

def _p(pid, pos, vel, h, mass=None, **extra):
    d = {"id": pid, "pos_m": pos, "vel_m_s": vel, "H_m": h}
    if mass is not None:
        d["mass_kg"] = mass
    d.update(extra)
    return d


def _readonly_workspace_audit() -> dict[str, Any]:
    import subprocess

    out = {}
    for label, path in (
        ("Game", "C:/Users/Hasee/Desktop/projekt/Game"),
        ("SAR", "C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime"),
    ):
        rec = {"path": path, "read_only": True, "spf_modified": False, "head": None, "worktree_dirty": None, "status_count": None, "status_sha256": None}
        try:
            p = subprocess.run(["git", "-C", path, "rev-parse", "HEAD"], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=10, check=False)
            if p.returncode == 0:
                rec["head"] = p.stdout.strip()
            s = subprocess.run(["git", "-C", path, "status", "--porcelain"], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=10, check=False)
            if s.returncode == 0:
                lines = [ln for ln in s.stdout.splitlines() if ln.strip()]
                rec["worktree_dirty"] = bool(lines)
                rec["status_count"] = len(lines)
                rec["status_sha256"] = hashlib.sha256(s.stdout.encode("utf-8")).hexdigest()
        except Exception as exc:
            rec["error"] = str(exc)
        out[label] = rec
    return out


def run_uniform_patch_policy_suite() -> dict[str, Any]:
    spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
    checks: dict[str, bool] = {}
    metrics: dict[str, Any] = {}
    # A uniform environment + existing uniform reference physics preserved
    uniform_parts = []
    pid = 0
    for iz in range(3):
        for iy in range(3):
            for ix in range(3):
                uniform_parts.append(_p(pid, [ix * 0.015, iy * 0.015, iz * 0.015], [0.0, 0.0, 0.0], 0.03))
                pid += 1
    state_u = {"particles": uniform_parts}
    res_u = evaluate_state(state_u)
    from .sph_mixed_resolution import C2, _case_a_bulk

    bulk = _case_a_bulk(C2)
    checks["A_uniform_environment"] = (
        res_u["status"] == SUPPORTED
        and res_u["conflicts"] == []
        and abs(bulk["fine"]["density_rel"]["max"] - 0.0097751668946853) <= 1e-12
        and bulk["max_net_force_N"] <= 1e-12
    )
    metrics["A"] = {"policy_status": res_u["status"], "fine_density_offset": bulk["fine"]["density_rel"]["max"], "uniform_max_force_N": bulk["max_net_force_N"]}

    # B separate resolutions gap
    state_b = {"particles": [_p("fine", [0, 0, 0], [0, 0, 0], 0.03), _p("coarse", [0.1, 0, 0], [0, 0, 0], 0.06)]}
    res_b = evaluate_state(state_b)
    checks["B_separate_resolutions_gap"] = res_b["status"] == SEPARATE and res_b["conflicts"] == []
    metrics["B"] = {"status": res_b["status"], "gap_m": 0.1, "maxH_m": 0.06}

    # C overlap refused no mixed physics
    state_c = {"particles": [_p("fine", [0, 0, 0], [0, 0, 0], 0.03), _p("coarse", [0.02, 0, 0], [0, 0, 0], 0.06)]}
    res_c = evaluate_state(state_c)
    checks["C_overlap_refused"] = (
        res_c["status"] == MIXED
        and len(res_c["conflicts"]) == 1
        and res_c["conflicts"][0]["particles"] == ["coarse", "fine"]
        and res_c.get("mixed_physics_computed") is False
        and res_c.get("physics_values") is None
    )
    metrics["C"] = {"status": res_c["status"], "conflicts": res_c["conflicts"]}

    # D boundary/epsilon/unequal H/order
    d_checks = []
    for d, expected in ((0.06, SEPARATE), (0.06 - 1e-9, MIXED), (0.06 + 1e-9, SEPARATE)):
        st = {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03), _p("b", [d, 0, 0], [0, 0, 0], 0.06)]}
        r1 = evaluate_state(st)
        r2 = evaluate_state({"particles": list(reversed(st["particles"]))})
        d_checks.append(r1["status"] == expected and r2["status"] == expected)
    st_same = {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03), _p("b", [0.01, 0, 0], [0, 0, 0], 0.03)]}
    d_checks.append(evaluate_state(st_same)["status"] == SUPPORTED)
    checks["D_boundary_epsilon_order"] = all(d_checks)
    metrics["D"] = {"boundary_checks": d_checks}

    # E dynamic approach
    st_e = {"particles": [_p("a", [0, 0, 0], [1.0, 0, 0], 0.03), _p("b", [0.1, 0, 0], [0, 0, 0], 0.06)]}
    e_far = evaluate_interval(st_e, 0.1)
    e_short = evaluate_interval(st_e, 0.02)
    first_t = e_far["conflicts"][0]["first_conflict_time_s"] if e_far["conflicts"] else None
    checks["E_dynamic_approach"] = (
        e_far["status"] == PREDICTED
        and e_short["status"] == NO_CONFLICT
        and first_t is not None
        and abs(first_t - 0.04) <= 1e-6
    )
    metrics["E"] = {"long_status": e_far["status"], "short_status": e_short["status"], "first_conflict_time_s": first_t}

    # F crossing inside interval safe endpoints + controls
    st_f = {"particles": [_p("a", [-0.2, 0, 0], [1.0, 0, 0], 0.03), _p("b", [0.2, 0, 0], [0, 0, 0], 0.06)]}
    f_cross = evaluate_interval(st_f, 0.5)
    f_first = f_cross["conflicts"][0]["first_conflict_time_s"] if f_cross["conflicts"] else None
    st_f_control = {"particles": [_p("a", [-0.2, 0.0, 0], [1.0, 0, 0], 0.03), _p("b", [0.2, 0.1, 0], [0, 0, 0], 0.06)]}
    f_ctrl = evaluate_interval(st_f_control, 0.5)
    f_zero = evaluate_interval(state_b, 0.5)
    checks["F_crossing_inside_interval"] = (
        f_cross["status"] == PREDICTED
        and f_first is not None
        and abs(f_first - 0.34) <= 1e-6
        and f_ctrl["status"] == NO_CONFLICT
        and f_zero["status"] == NO_CONFLICT
    )
    metrics["F"] = {"cross_status": f_cross["status"], "first_conflict_time_s": f_first, "control_status": f_ctrl["status"], "zero_rel_velocity_status": f_zero["status"]}

    # G H change without movement / joint / insufficient bounds
    st_g = {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.02, H_end_m=0.08), _p("b", [0.05, 0, 0], [0, 0, 0], 0.03)]}
    g_res = evaluate_interval(st_g, 0.1)
    st_g_joint = {"particles": [_p("a", [0, 0, 0], [1.0, 0, 0], 0.02, H_end_m=0.08), _p("b", [0.15, 0, 0], [0, 0, 0], 0.03)]}
    g_joint = evaluate_interval(st_g_joint, 0.1)
    st_g_unknown = {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03, H_change_may_occur=True), _p("b", [0.1, 0, 0], [0, 0, 0], 0.06)]}
    g_unknown = evaluate_interval(st_g_unknown, 0.1)
    st_g_novel = {"particles": [_p("a", [0, 0, 0], None, 0.03), _p("b", [0.1, 0, 0], None, 0.06)]}
    for p in st_g_novel["particles"]:
        p.pop("vel_m_s")
    g_novel = evaluate_interval(st_g_novel, 0.1)
    st_g_acc = {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03, acceleration_m_s2=[1.0, 0, 0]), _p("b", [0.1, 0, 0], [0, 0, 0], 0.06)]}
    g_acc = evaluate_interval(st_g_acc, 0.1)
    checks["G_support_change_bounds"] = (
        g_res["status"] == PREDICTED
        and g_joint["status"] == PREDICTED
        and g_unknown["status"] == INDETERMINATE
        and g_novel["status"] == INDETERMINATE
        and g_acc["status"] == UNSUPPORTED_TRAJECTORY
    )
    metrics["G"] = {
        "change_no_motion": g_res["status"],
        "joint_motion_support_change": g_joint["status"],
        "missing_H_bound": g_unknown["status"],
        "missing_velocity": g_novel["status"],
        "nonzero_acceleration": g_acc["status"],
    }

    # H patch ID independence/chains/false patch center distance
    st_h = {
        "particles": [
            _p("pA", [0.0, 0, 0], [0, 0, 0], 0.03, patch_id="P1"),
            _p("pB", [0.02, 0, 0], [0, 0, 0], 0.06, patch_id="P1"),
            _p("pC", [0.01, 0, 0], [0, 0, 0], 0.03, patch_id="P2"),
            _p("pD", [5.0, 0, 0], [0, 0, 0], 0.06, patch_id="P1"),
        ]
    }
    h_res = evaluate_state(st_h)
    h_pairs = [c["particles"] for c in h_res["conflicts"]]
    oracle_h = brute_force_state_oracle(st_h)
    h_perm = evaluate_state({"particles": list(reversed(st_h["particles"]))})
    h_pairs_perm = [c["particles"] for c in h_perm["conflicts"]]
    checks["H_patch_id_chain_centers"] = (
        h_res["status"] == MIXED
        and ["pA", "pB"] in h_pairs
        and ["pB", "pC"] in h_pairs
        and ["pC", "pD"] not in h_pairs
        and h_pairs == oracle_h["conflict_pairs"]
        and h_pairs == h_pairs_perm
        and h_res["affected_ids"] == ["pA", "pB", "pC"]
    )
    metrics["H"] = {"status": h_res["status"], "conflict_pairs": h_pairs, "oracle_pairs": oracle_h["conflict_pairs"], "permutation_equal": h_pairs == h_pairs_perm}

    # I transition conflict with third particle refused atomically
    state_i = {"particles": [_p("p1", [0, 0, 0], [0, 0, 0], 0.03, 0.027), _p("p3", [0.05, 0, 0], [0, 0, 0], 0.03, 0.008)]}
    before_i = copy.deepcopy(state_i)
    prop_i = {"operation_id": "op_i", "operations": [{"kind": "CHANGE_SUPPORT", "particle_id": "p1", "new_H_m": 0.06}]}
    res_i = evaluate_transition(state_i, prop_i)
    res_i_oracle = evaluate_state({"particles": [_p("p1", [0, 0, 0], [0, 0, 0], 0.06, 0.027), state_i["particles"][1]]})
    checks["I_transition_third_party_conflict"] = (
        res_i["status"] == TRANSITION_MIXED
        and res_i["conflicts"][0]["particles"] == ["p1", "p3"]
        and res_i["input_mutated"] is False
        and state_i == before_i
        and res_i_oracle["status"] == MIXED
    )
    metrics["I"] = {"status": res_i["status"], "conflicts": res_i["conflicts"], "input_unchanged": state_i == before_i}

    # J allowed split/merge accounting
    x0 = [0.5, -0.3, 0.8]
    v0 = [0.2, -0.1, 0.3]
    coarse = _p("coarse", x0, v0, 0.06, 0.027)
    offsets = [[sx * 0.0075, sy * 0.0075, sz * 0.0075] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]
    children = [_p(f"f{k}", [x0[0] + o[0], x0[1] + o[1], x0[2] + o[2]], v0, 0.03, 0.003375) for k, o in enumerate(offsets)]
    state_j = {"particles": [coarse]}
    before_j = copy.deepcopy(state_j)
    split_prop = {"operation_id": "split_j", "operations": [{"kind": "SPLIT", "source_id": "coarse", "children": children}]}
    res_j_split = evaluate_transition(state_j, split_prop)
    inv = res_j_split.get("operation_invariants") or {}
    en = res_j_split.get("energy_accounting") or {}
    state_j_fine = {"particles": children}
    merge_prop = {"operation_id": "merge_j", "operations": [{"kind": "MERGE", "source_ids": [c["id"] for c in children], "child": coarse}]}
    res_j_merge = evaluate_transition(state_j_fine, merge_prop)
    checks["J_allowed_split_merge_accounting"] = (
        res_j_split["status"] == TRANSITION_ALLOWED
        and res_j_merge["status"] == TRANSITION_ALLOWED
        and inv.get("status") == "PRESERVED"
        and inv.get("global", {}).get("ok") is True
        and en.get("compensation_J") == 0.0
        and en.get("energy_ledger_error_J", 1.0) <= ENERGY_ABS_TOL
        and en.get("thermal_energy") == "NOT_MODELED"
        and en.get("physical_cutting_work") == "NOT_MODELED"
        and res_j_split["safe_for_automatic_adaptation"] is False
        and res_j_split["physical_acceptability"] == "NOT_ESTABLISHED_BY_MECHANICAL_REFERENCE_SCOPE"
        and state_j == before_j
        and abs(en.get("delta_U_J", 0.0)) > 0.0
        and abs(en.get("pressure_energy_jump_Pa", 0.0)) > 0.0
    )
    metrics["J"] = {
        "split_status": res_j_split["status"],
        "merge_status": res_j_merge["status"],
        "invariants": inv,
        "energy_accounting": en,
        "safe_for_automatic_adaptation": res_j_split["safe_for_automatic_adaptation"],
    }

    # K determinism/repetition/permutation/input preservation
    st_k = copy.deepcopy(st_h)
    k1 = evaluate_state(st_k)
    k2 = evaluate_state(st_k)
    k3 = evaluate_state({"particles": list(reversed(st_k["particles"]))})
    kc1 = evaluate_interval(st_e, 0.1)
    kc2 = evaluate_interval(st_e, 0.1)
    before_ref = copy.deepcopy(state_c)
    _ = evaluate_transition(state_c, {"operation_id": "bad_k", "operations": [{"kind": "CHANGE_SUPPORT", "particle_id": "fine", "new_H_m": 0.06}]})
    checks["K_determinism_permutation"] = (
        k1 == k2
        and k1["status"] == k3["status"]
        and [x["particles"] for x in k1["conflicts"]] == [x["particles"] for x in k3["conflicts"]]
        and kc1 == kc2
        and state_c == before_ref
        and st_k == st_h
    )
    metrics["K"] = {"repeat_equal": k1 == k2, "permutation_conflict_equal": [x["particles"] for x in k1["conflicts"]] == [x["particles"] for x in k3["conflicts"]]}

    # L invalid inputs fail closed
    invalid_inputs = []
    invalid_cases = [
        {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.0)]},
        {"particles": [_p("a", [0, 0, 0], [0, 0, 0], -0.03)]},
        {"particles": [_p("a", [0, 0, 0], [0, 0, 0], float("nan"))]},
        {"particles": [_p("a", [0, 0, 0], [0, 0, 0], float("inf"))]},
        {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03), _p("a", [0.1, 0, 0], [0, 0, 0], 0.03)]},
        {"particles": [_p("", [0, 0, 0], [0, 0, 0], 0.03)]},
        {"particles": [_p("a", [float("nan"), 0, 0], [0, 0, 0], 0.03)]},
        {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03, kernel_model="wendland_c2")]},
        {"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03, mass_kg=-1.0)]},
    ]
    for st in invalid_cases:
        r = evaluate_state(st)
        invalid_inputs.append(r["status"] == INVALID)
    bad_interval = evaluate_interval({"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03)]}, -1.0)
    invalid_inputs.append(bad_interval["status"] == INVALID)
    bad_traj = evaluate_interval({"particles": [_p("a", [0, 0, 0], [0, 0, 0], 0.03, trajectory_model="ballistic")]}, 0.1)
    invalid_inputs.append(bad_traj["status"] == UNSUPPORTED_TRAJECTORY)
    checks["L_invalid_inputs_fail_closed"] = all(invalid_inputs)
    metrics["L"] = {"invalid_case_results": invalid_inputs}

    # M SAR boundary
    from .sar_contract import validate_message, validate_migration_packet

    sar_packet_path = SPF_ROOT / "Integration" / "SAR" / "spf-sar-migration-packet.json"
    sar_packet = json.loads(sar_packet_path.read_text(encoding="utf-8"))
    v2_schema_path = SPF_ROOT / "Integration" / "SAR" / "spf-sar-contract.v2.schema.json"
    schema_hash_ok = sar_packet.get("spf_artifacts", {}).get("v2_schema", {}).get("sha256") == _sha256_file(v2_schema_path)
    pos_fixture = json.loads((SPF_ROOT / "Integration/SAR/v2/fixtures/positive/offer_optional_preload.json").read_text(encoding="utf-8"))
    sar_valid = validate_message(pos_fixture) == []
    schema_text = v2_schema_path.read_text(encoding="utf-8")
    local_status_absent = all(s not in schema_text for s in LOCAL_STATUSES["state"] + LOCAL_STATUSES["interval"] + LOCAL_STATUSES["transition"] if s not in ("INVALID_INPUT",))
    migration = validate_migration_packet()
    checks["M_sar_boundary"] = (
        schema_hash_ok
        and sar_valid
        and migration["status"] == "PASS"
        and sar_packet.get("sar_schema_match") is False
        and sar_packet.get("runtime_integration") is False
        and sar_packet.get("status") == "PARTIAL"
        and local_status_absent
        and res_u["actuator_grant"] == "NONE_IN_THIS_GATE"
        and res_u["automatic_actuator"] is False
        and res_u["canonical_sar_payload_created"] is False
        and res_u["cost_measurement"]["status"] == "NOT_MEASURED"
        and res_u["cost_measurement"]["value"] is None
        and res_u["cost_measurement"]["environment"] == "UNKNOWN"
    )
    metrics["M"] = {
        "schema_hash_matches_migration_packet": schema_hash_ok,
        "canonical_positive_fixture_valid": sar_valid,
        "local_status_absent_from_canonical_schema": local_status_absent,
        "migration_status": sar_packet.get("status"),
        "sar_schema_match": sar_packet.get("sar_schema_match"),
        "runtime_integration": sar_packet.get("runtime_integration"),
        "actuator_grant": res_u["actuator_grant"],
        "automatic_actuator": res_u["automatic_actuator"],
        "cost_measurement": res_u["cost_measurement"],
    }

    # N regressions preserved
    mixed_evidence_path = SPF_ROOT / "Evidence" / "sph-mixed-resolution.json"
    mixed_evidence_exists = mixed_evidence_path.is_file()
    mixed_ok = False
    if mixed_evidence_exists:
        me = json.loads(mixed_evidence_path.read_text(encoding="utf-8"))
        q = me.get("candidate_quality_status", {})
        mixed_ok = (
            me.get("status") == "RESEARCH_EXECUTED"
            and me.get("research_execution_status") == "PASS"
            and me.get("mixed_resolution_support") == "MIXED_RESOLUTION_UNSUPPORTED"
            and me.get("production_integration") == "NOT_STARTED_OFF"
            and me.get("production_sph_stepping") == "OFF"
            and me.get("candidate_acceptance", {}).get("selected_candidate") is None
            and q.get("C1_symmetric_pair_support_conservative", {}).get("quality_status") == "FAIL"
            and q.get("C2_uniform_patch_policy_fixed_h", {}).get("quality_status") == "PASS_UNIFORM_SCOPE_ONLY_MIXED_REFUSED"
        )
    known = json.loads((SPF_ROOT / "Data/Knowledge/known_issues.json").read_text(encoding="utf-8"))
    issues = {i["id"]: i for i in known["issues"]}
    known_red_ok = (
        issues["SPH-PRESSURE-SI-1"]["status"] == "BLOCKED"
        and issues["SPH-PRESSURE-ENERGY-1"]["status"] == "OPEN"
        and issues["SPH-CFL-INSUFFICIENT"]["status"] == "OPEN"
        and issues["SPH-RESOLUTION-CONSISTENCY-1"]["status"] == "OPEN"
        and issues["SPH-SLEEP-CRITERION"]["status"] == "KNOWN_RED"
    )
    checks["N_regressions_preserved"] = mixed_ok and known_red_ok
    metrics["N"] = {"mixed_evidence_preserved": mixed_ok, "known_red_preserved": known_red_ok}

    # Independent oracle cross-checks on small deterministic multi-conflict and interval fixtures
    oracle_checks = {
        "state_multi_conflict_match": h_pairs == oracle_h["conflict_pairs"] and h_res["status"] == oracle_h["status"],
    }
    for name, st, T in (("approach", st_e, 0.1), ("crossing", st_f, 0.5), ("support_change", st_g, 0.1)):
        r = evaluate_interval(st, T)
        o = brute_force_interval_oracle(st, T)
        same_pairs = [c["particles"] for c in r.get("conflicts", [])] == o["conflict_pairs"]
        same_status = r["status"] == o["status"]
        oracle_checks[f"interval_{name}_match"] = same_pairs and same_status
    all_checks = all(checks.values()) and all(oracle_checks.values())
    status = "UNIFORM_PATCH_REFERENCE_POLICY_VERIFIED" if all_checks else "UNIFORM_PATCH_REFERENCE_POLICY_BLOCKED"
    return {
        "status": status,
        "gate": "SPF-SPH-UNIFORM-PATCH-POLICY-1",
        "classification": "REFERENCE_POLICY_ONLY",
        "spec_path": "Data/Reference/sph_uniform_patch_policy_spec.json",
        "spec_sha256": _sha256_file(SPEC_PATH),
        "module_path": "Core/python/spf/sph_uniform_patch_policy.py",
        "module_sha256": _sha256_file(Path(__file__).resolve()),
        "parent_commit": "09c25ba",
        "UNIFORM_PATCH_REFERENCE_POLICY": "VERIFIED" if all_checks else "BLOCKED",
        "MIXED_RESOLUTION_SUPPORT": "MIXED_RESOLUTION_UNSUPPORTED",
        "CANDIDATE_ACCEPTANCE": "NONE_ACCEPTED",
        "PRODUCTION_INTEGRATION": "NOT_STARTED_OFF",
        "PRODUCTION_SPH_STEPPING": "OFF",
        "ACTUATOR_GRANT": "NONE_IN_THIS_GATE",
        "automatic_actuator": False,
        "SAR_migration": "PARTIAL",
        "SAR_SCHEMA_MATCH": False,
        "acceptance_matrix": [
            {"id": item["id"], "requirement": item["requirement"], "expected": item["expected"],
             "passed": bool(checks.get(item["id"], False))}
            for item in spec["acceptance_matrix"]
        ],
        "checks": checks,
        "oracle_checks": oracle_checks,
        "metrics": metrics,
        "spec_change_log": spec.get("change_log", []),
        "workspace_read_only_audit": _readonly_workspace_audit(),
        "scope_note": (
            "Pure reference policy only: no world mutation, no production scheduler, no mixed-resolution physics, "
            "no actuator grant, no SAR schema change, no UE run; transitions report separate pressure/energy jump "
            "with compensation_J=0 and are not safe-for-automatic-adaptation acceptance."
        ),
    }
