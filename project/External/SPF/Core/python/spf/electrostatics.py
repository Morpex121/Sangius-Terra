"""SPF-ELECTROSTATIC-REFERENCE-1 pure-Python reference implementation.

Scope: stationary point charges in vacuum or homogeneous linear isotropic dielectric.
No self-force/self-energy; near-field/singular queries are explicitly refused.
All public quantities are SI (m, C, V, V/m, N, J). This module is standalone and
does not call the C++ implementation; parity is checked separately by the gate runner.
"""
from __future__ import annotations

import copy
import math
from typing import Any, Iterable

EPSILON0_F_PER_M = 8.8541878128e-12
DEFAULT_NEAR_FIELD_RADIUS_M = 1.0e-6
MIN_NEAR_FIELD_RADIUS_M = 1.0e-12
DEFAULT_MAX_SOURCES = 2048
SPEC_PATH_REL = "Data/Reference/spf_electrostatic_reference_spec.json"


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _vec3(v: Any, label: str) -> tuple[tuple[float, float, float] | None, str | None]:
    if not isinstance(v, (list, tuple)) or len(v) != 3:
        return None, f"{label} must be a 3-vector"
    if not all(_finite(x) for x in v):
        return None, f"{label} must be finite"
    return (float(v[0]), float(v[1]), float(v[2])), None


def _sub(a: tuple[float, float, float], b: tuple[float, float, float]) -> tuple[float, float, float]:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _add(a: tuple[float, float, float], b: tuple[float, float, float]) -> tuple[float, float, float]:
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _scale(a: tuple[float, float, float], s: float) -> tuple[float, float, float]:
    return (a[0] * s, a[1] * s, a[2] * s)


def _dot(a: tuple[float, float, float], b: tuple[float, float, float]) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _norm(a: tuple[float, float, float]) -> float:
    return math.sqrt(_dot(a, a))


def coulomb_constant(epsilon_r: float = 1.0) -> float:
    return 1.0 / (4.0 * math.pi * EPSILON0_F_PER_M * float(epsilon_r))


def _validate_radius(near_field_radius_m: Any) -> str | None:
    if not _finite(near_field_radius_m) or float(near_field_radius_m) < MIN_NEAR_FIELD_RADIUS_M:
        return "near_field_radius_m must be finite and >= 1e-12"
    return None


def validate_sources(
    sources: Iterable[dict[str, Any]],
    *,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_sources: int = DEFAULT_MAX_SOURCES,
) -> tuple[list[dict[str, Any]] | None, str | None]:
    """Validate and deterministically sort sources by ID.

    Returns (normalized_sources, None) or (None, refusal_code:reason).
    Caller splits code/reason via parse_refusal.
    """
    err = _validate_radius(near_field_radius_m)
    if err:
        return None, f"REFUSED_INVALID_NEAR_FIELD_RADIUS:{err}"
    if not isinstance(max_sources, int) or max_sources < 1:
        return None, "REFUSED_BUDGET_EXCEEDED:max_sources must be positive"
    if not isinstance(sources, (list, tuple)):
        return None, "REFUSED_NONFINITE:sources must be a sequence"
    if len(sources) > max_sources:
        return None, "REFUSED_BUDGET_EXCEEDED:source count exceeds max_sources"
    normalized: list[dict[str, Any]] = []
    seen: set[str] = set()
    for idx, src in enumerate(sources):
        if not isinstance(src, dict):
            return None, f"REFUSED_INVALID_SOURCE_ID:source[{idx}] must be an object"
        sid = src.get("id")
        if not isinstance(sid, str) or not sid.strip() or sid in seen:
            return None, f"REFUSED_INVALID_SOURCE_ID:source[{idx}] id must be a unique nonempty string"
        seen.add(sid)
        q = src.get("charge_C")
        if not _finite(q):
            return None, f"REFUSED_NONFINITE:source[{sid}].charge_C must be finite"
        pos, perr = _vec3(src.get("position_m"), f"source[{sid}].position_m")
        if perr or pos is None:
            return None, f"REFUSED_NONFINITE:{perr}"
        normalized.append({"id": sid, "charge_C": float(q), "position_m": list(pos)})
    normalized.sort(key=lambda s: s["id"])
    for i in range(len(normalized)):
        pi = tuple(normalized[i]["position_m"])
        for j in range(i + 1, len(normalized)):
            pj = tuple(normalized[j]["position_m"])
            if _norm(_sub(pi, pj)) <= float(near_field_radius_m):
                return None, "REFUSED_NEAR_FIELD_OR_COINCIDENT:source-source separation is within near_field_radius_m"
    return normalized, None


def _split_refusal(msg: str) -> dict[str, Any]:
    code, _, reason = msg.partition(":")
    return _refuse(code, reason or msg)


def _check_epsilon(epsilon_r: Any) -> str | None:
    if not _finite(epsilon_r) or float(epsilon_r) <= 0.0:
        return "relative permittivity must be finite and > 0"
    return None


def _norm_sources_for_query(
    sources: Iterable[dict[str, Any]],
    near_field_radius_m: float,
    max_sources: int,
) -> tuple[list[dict[str, Any]] | None, dict[str, Any] | None]:
    normalized, err = validate_sources(sources, near_field_radius_m=near_field_radius_m, max_sources=max_sources)
    if err:
        return None, _split_refusal(err)
    return normalized, None


def _potential_validated(
    norm: list[dict[str, Any]], qpos: tuple[float, float, float], epsilon_r: float, near_field_radius_m: float
) -> dict[str, Any]:
    k = coulomb_constant(epsilon_r)
    total = 0.0
    for src in norm:
        rvec = _sub(qpos, (src["position_m"][0], src["position_m"][1], src["position_m"][2]))
        r = _norm(rvec)
        if r <= near_field_radius_m:
            return _refuse("REFUSED_NEAR_FIELD_OR_COINCIDENT", "query point is within near_field_radius_m of a source")
        total += k * src["charge_C"] / r
    if not math.isfinite(total):
        return _refuse("REFUSED_NONFINITE", "potential overflowed finite range")
    return {
        "status": "OK",
        "ok": True,
        "value_V": total,
        "query_m": list(qpos),
        "epsilon_r": float(epsilon_r),
        "gauge": "phi(inf)=0",
    }


def _field_validated(
    norm: list[dict[str, Any]], qpos: tuple[float, float, float], epsilon_r: float, near_field_radius_m: float
) -> dict[str, Any]:
    k = coulomb_constant(epsilon_r)
    total = (0.0, 0.0, 0.0)
    for src in norm:
        p = src["position_m"]
        rvec = _sub(qpos, (p[0], p[1], p[2]))
        r = _norm(rvec)
        if r <= near_field_radius_m:
            return _refuse("REFUSED_NEAR_FIELD_OR_COINCIDENT", "query point is within near_field_radius_m of a source")
        total = _add(total, _scale(rvec, k * src["charge_C"] / (r * r * r)))
    if not all(math.isfinite(x) for x in total):
        return _refuse("REFUSED_NONFINITE", "field overflowed finite range")
    return {
        "status": "OK",
        "ok": True,
        "value_V_per_m": list(total),
        "query_m": list(qpos),
        "epsilon_r": float(epsilon_r),
    }


def _forces_energy_validated(
    norm: list[dict[str, Any]], epsilon_r: float
) -> tuple[dict[str, list[float]], dict[str, float], float] | None:
    k = coulomb_constant(epsilon_r)
    n = len(norm)
    ids = [s["id"] for s in norm]
    charges = [s["charge_C"] for s in norm]
    points = [(s["position_m"][0], s["position_m"][1], s["position_m"][2]) for s in norm]
    forces: dict[str, list[float]] = {sid: [0.0, 0.0, 0.0] for sid in ids}
    phi: dict[str, float] = {sid: 0.0 for sid in ids}
    energy = 0.0
    for i in range(n):
        pi = points[i]
        qi = charges[i]
        fi = forces[ids[i]]
        for j in range(i + 1, n):
            pj = points[j]
            qj = charges[j]
            rij = _sub(pi, pj)
            r = _norm(rij)
            inv_r = 1.0 / r
            factor = k * qi * qj * inv_r * inv_r * inv_r
            fx = rij[0] * factor; fy = rij[1] * factor; fz = rij[2] * factor
            fi[0] += fx; fi[1] += fy; fi[2] += fz
            fj = forces[ids[j]]
            fj[0] -= fx; fj[1] -= fy; fj[2] -= fz
            energy += k * qi * qj * inv_r
            phi[ids[i]] += k * qj * inv_r
            phi[ids[j]] += k * qi * inv_r
    if not math.isfinite(energy) or not all(math.isfinite(x) for f in forces.values() for x in f) or not all(math.isfinite(x) for x in phi.values()):
        return None
    return forces, phi, energy


def potential_at(
    sources: Iterable[dict[str, Any]],
    query_m: Any,
    *,
    epsilon_r: float = 1.0,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_sources: int = DEFAULT_MAX_SOURCES,
) -> dict[str, Any]:
    """Electric potential phi(query), gauge phi(infinity)=0, in volts."""
    err = _check_epsilon(epsilon_r)
    if err:
        return _refuse("REFUSED_INVALID_EPSILON_R", err)
    err = _validate_radius(near_field_radius_m)
    if err:
        return _refuse("REFUSED_INVALID_NEAR_FIELD_RADIUS", err)
    qpos, perr = _vec3(query_m, "query_m")
    if perr or qpos is None:
        return _refuse("REFUSED_NONFINITE", perr or "query must be finite")
    norm, refusal = _norm_sources_for_query(sources, near_field_radius_m, max_sources)
    if refusal:
        return refusal
    assert norm is not None
    res = _potential_validated(norm, qpos, float(epsilon_r), float(near_field_radius_m))
    if res.get("ok"):
        res["max_sources"] = max_sources
    return res


def electric_field_at(
    sources: Iterable[dict[str, Any]],
    query_m: Any,
    *,
    epsilon_r: float = 1.0,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_sources: int = DEFAULT_MAX_SOURCES,
) -> dict[str, Any]:
    """Electric field E(query) in V/m, superposition of point charges."""
    err = _check_epsilon(epsilon_r)
    if err:
        return _refuse("REFUSED_INVALID_EPSILON_R", err)
    err = _validate_radius(near_field_radius_m)
    if err:
        return _refuse("REFUSED_INVALID_NEAR_FIELD_RADIUS", err)
    qpos, perr = _vec3(query_m, "query_m")
    if perr or qpos is None:
        return _refuse("REFUSED_NONFINITE", perr or "query must be finite")
    norm, refusal = _norm_sources_for_query(sources, near_field_radius_m, max_sources)
    if refusal:
        return refusal
    assert norm is not None
    return _field_validated(norm, qpos, float(epsilon_r), float(near_field_radius_m))


def forces_and_pair_energy(
    sources: Iterable[dict[str, Any]],
    *,
    epsilon_r: float = 1.0,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_sources: int = DEFAULT_MAX_SOURCES,
) -> dict[str, Any]:
    """Net force per source (self excluded) and total pair energy U=sum_{i<j}."""
    err = _check_epsilon(epsilon_r)
    if err:
        return _refuse("REFUSED_INVALID_EPSILON_R", err)
    err = _validate_radius(near_field_radius_m)
    if err:
        return _refuse("REFUSED_INVALID_NEAR_FIELD_RADIUS", err)
    norm, refusal = _norm_sources_for_query(sources, near_field_radius_m, max_sources)
    if refusal:
        return refusal
    assert norm is not None
    solved = _forces_energy_validated(norm, float(epsilon_r))
    if solved is None:
        return _refuse("REFUSED_NONFINITE", "forces/energy overflowed finite range")
    forces, potential_due, energy = solved
    charge_map = {s["id"]: s["charge_C"] for s in norm}
    return {
        "status": "OK",
        "ok": True,
        "sources": [s["id"] for s in norm],
        "forces_N": [[forces[s["id"]][c] for c in range(3)] for s in norm],
        "net_force_per_source_N": {sid: forces[sid] for sid in sorted(forces)},
        "potential_due_to_others_V": {sid: potential_due[sid] for sid in sorted(potential_due)},
        "charge_times_potential_J": {sid: charge_map[sid] * potential_due[sid] for sid in sorted(potential_due)},
        "total_potential_energy_J": energy,
        "self_terms": "EXCLUDED",
        "epsilon_r": float(epsilon_r),
    }


def pair_energy(
    sources: Iterable[dict[str, Any]],
    *,
    epsilon_r: float = 1.0,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_sources: int = DEFAULT_MAX_SOURCES,
) -> dict[str, Any]:
    res = forces_and_pair_energy(
        sources, epsilon_r=epsilon_r, near_field_radius_m=near_field_radius_m, max_sources=max_sources
    )
    if not res.get("ok"):
        return res
    return {
        "status": "OK",
        "ok": True,
        "total_potential_energy_J": res["total_potential_energy_J"],
        "epsilon_r": res["epsilon_r"],
        "self_terms": "EXCLUDED",
    }


def force_on_source(
    sources: Iterable[dict[str, Any]],
    source_id: str,
    *,
    epsilon_r: float = 1.0,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_sources: int = DEFAULT_MAX_SOURCES,
) -> dict[str, Any]:
    res = forces_and_pair_energy(
        sources, epsilon_r=epsilon_r, near_field_radius_m=near_field_radius_m, max_sources=max_sources
    )
    if not res.get("ok"):
        return res
    if source_id not in res["net_force_per_source_N"]:
        return _refuse("REFUSED_UNKNOWN_SOURCE_ID", f"unknown source id: {source_id}")
    return {
        "status": "OK",
        "ok": True,
        "id": source_id,
        "force_N": res["net_force_per_source_N"][source_id],
        "potential_due_to_others_V": res["potential_due_to_others_V"][source_id],
        "charge_times_potential_J": res["charge_times_potential_J"][source_id],
    }


def potential_energy_of_charge(sources: Iterable[dict[str, Any]], source_id: str) -> dict[str, Any]:
    f = force_on_source(sources, source_id)
    if not f.get("ok"):
        return f
    return {
        "status": "OK",
        "ok": True,
        "id": source_id,
        "potential_due_to_others_V": f["potential_due_to_others_V"],
        "charge_times_potential_J": f["charge_times_potential_J"],
        "share_of_total_pair_energy_J": 0.5 * f["charge_times_potential_J"],
    }


def pair_energy_analytic(q1_C: float, q2_C: float, separation_m: float, epsilon_r: float = 1.0) -> float:
    if not all(_finite(x) for x in (q1_C, q2_C, separation_m, epsilon_r)):
        raise ValueError("all quantities must be finite")
    if separation_m <= 0.0 or epsilon_r <= 0.0:
        raise ValueError("separation_m and epsilon_r must be > 0")
    return coulomb_constant(epsilon_r) * float(q1_C) * float(q2_C) / float(separation_m)


def work_by_field_on_test_charge(
    sources: Iterable[dict[str, Any]],
    test_charge_C: float,
    start_m: Any,
    end_m: Any,
    *,
    epsilon_r: float = 1.0,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_sources: int = DEFAULT_MAX_SOURCES,
) -> dict[str, Any]:
    """Work by electric field on a test charge moved along any path between fixed external sources.

    Path-independent for an electrostatic field: W_field = q * (phi(start) - phi(end)).
    External work is the negative of field work; the prescribed-source field is external authority.
    """
    if not _finite(test_charge_C):
        return _refuse("REFUSED_NONFINITE", "test_charge_C must be finite")
    before = potential_at(
        sources, start_m, epsilon_r=epsilon_r, near_field_radius_m=near_field_radius_m, max_sources=max_sources
    )
    if not before.get("ok"):
        return before
    after = potential_at(
        sources, end_m, epsilon_r=epsilon_r, near_field_radius_m=near_field_radius_m, max_sources=max_sources
    )
    if not after.get("ok"):
        return after
    work_field = float(test_charge_C) * (before["value_V"] - after["value_V"])
    if not math.isfinite(work_field):
        return _refuse("REFUSED_NONFINITE", "work overflowed finite range")
    return {
        "status": "OK",
        "ok": True,
        "work_by_field_J": work_field,
        "work_by_external_agent_J": -work_field,
        "potential_start_V": before["value_V"],
        "potential_end_V": after["value_V"],
        "test_charge_C": float(test_charge_C),
        "epsilon_r": float(epsilon_r),
        "energy_accounting": {
            "authority": "PRESCRIBED_FIXED_EXTERNAL_SOURCES_OPEN_SYSTEM",
            "closed_system": False,
            "work_source": "external_agent_or_prescribed_source",
            "compensation_J": 0.0,
        },
    }


def work_by_field_isolated_pair(
    q1_C: float,
    q2_C: float,
    start_distance_m: float,
    end_distance_m: float,
    epsilon_r: float = 1.0,
) -> dict[str, Any]:
    """Work by the electric field in an isolated two-charge pair moving from separation start to end."""
    for value in (q1_C, q2_C, start_distance_m, end_distance_m, epsilon_r):
        if not _finite(value):
            return _refuse("REFUSED_NONFINITE", "all quantities must be finite")
    if start_distance_m <= 0.0 or end_distance_m <= 0.0 or epsilon_r <= 0.0:
        return _refuse("REFUSED_INVALID_QUANTITY", "distances and epsilon_r must be > 0")
    u_start = pair_energy_analytic(q1_C, q2_C, start_distance_m, epsilon_r)
    u_end = pair_energy_analytic(q1_C, q2_C, end_distance_m, epsilon_r)
    w_field = u_start - u_end
    return {
        "status": "OK",
        "ok": True,
        "U_start_J": u_start,
        "U_end_J": u_end,
        "work_by_field_J": w_field,
        "work_by_external_agent_J": -w_field,
        "energy_accounting": {
            "authority": "ISOLATED_FIXED_PAIR_QUASISTATIC",
            "closed_system": True,
            "delta_potential_energy_J": u_end - u_start,
            "work_by_field_plus_delta_U_J": w_field + (u_end - u_start),
            "compensation_J": 0.0,
        },
    }


class ElectrostaticModel:
    """Immutable-revision source model with optional stale-revision rejection."""

    def __init__(
        self,
        sources: Iterable[dict[str, Any]],
        *,
        epsilon_r: float = 1.0,
        revision: int = 1,
        near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
        max_sources: int = DEFAULT_MAX_SOURCES,
    ) -> None:
        if not isinstance(revision, int) or isinstance(revision, bool) or revision < 1:
            raise ValueError("revision must be a positive integer")
        normalized, err = validate_sources(
            copy.deepcopy(list(sources)), near_field_radius_m=near_field_radius_m, max_sources=max_sources
        )
        eps_err = _check_epsilon(epsilon_r)
        if eps_err:
            raise ValueError(eps_err)
        if err:
            code, _, reason = err.partition(":")
            raise ValueError(f"{code}:{reason}")
        self._sources = normalized or []
        self.epsilon_r = float(epsilon_r)
        self.revision = revision
        self.near_field_radius_m = float(near_field_radius_m)
        self.max_sources = max_sources

    @property
    def sources(self) -> list[dict[str, Any]]:
        return copy.deepcopy(self._sources)

    def _stale(self, expected_revision: int | None) -> dict[str, Any] | None:
        if expected_revision is not None and expected_revision != self.revision:
            return _refuse("REFUSED_STALE_REVISION", f"expected revision {expected_revision}, model has {self.revision}")
        return None

    def potential_at(self, query_m: Any, expected_revision: int | None = None) -> dict[str, Any]:
        stale = self._stale(expected_revision)
        if stale:
            return stale
        qpos, perr = _vec3(query_m, "query_m")
        if perr or qpos is None:
            return _refuse("REFUSED_NONFINITE", perr or "query must be finite")
        res = _potential_validated(self._sources, qpos, self.epsilon_r, self.near_field_radius_m)
        if res.get("ok"):
            res["revision"] = self.revision
            res["model_id"] = "electrostatic_point_charge"
            res["max_sources"] = self.max_sources
        return res

    def electric_field_at(self, query_m: Any, expected_revision: int | None = None) -> dict[str, Any]:
        stale = self._stale(expected_revision)
        if stale:
            return stale
        qpos, perr = _vec3(query_m, "query_m")
        if perr or qpos is None:
            return _refuse("REFUSED_NONFINITE", perr or "query must be finite")
        res = _field_validated(self._sources, qpos, self.epsilon_r, self.near_field_radius_m)
        if res.get("ok"):
            res["revision"] = self.revision
        return res

    def forces_and_pair_energy(self, expected_revision: int | None = None) -> dict[str, Any]:
        stale = self._stale(expected_revision)
        if stale:
            return stale
        solved = _forces_energy_validated(self._sources, self.epsilon_r)
        if solved is None:
            return _refuse("REFUSED_NONFINITE", "forces/energy overflowed finite range")
        forces, potential_due, energy = solved
        charge_map = {s["id"]: s["charge_C"] for s in self._sources}
        res = {
            "status": "OK",
            "ok": True,
            "sources": [s["id"] for s in self._sources],
            "forces_N": [[forces[s["id"]][c] for c in range(3)] for s in self._sources],
            "net_force_per_source_N": {sid: forces[sid] for sid in sorted(forces)},
            "potential_due_to_others_V": {sid: potential_due[sid] for sid in sorted(potential_due)},
            "charge_times_potential_J": {sid: charge_map[sid] * potential_due[sid] for sid in sorted(potential_due)},
            "total_potential_energy_J": energy,
            "self_terms": "EXCLUDED",
            "epsilon_r": self.epsilon_r,
            "revision": self.revision,
        }
        return res

    def pair_energy(self, expected_revision: int | None = None) -> dict[str, Any]:
        res = self.forces_and_pair_energy(expected_revision)
        if not res.get("ok"):
            return res
        return {
            "status": "OK",
            "ok": True,
            "total_potential_energy_J": res["total_potential_energy_J"],
            "epsilon_r": self.epsilon_r,
            "self_terms": "EXCLUDED",
            "revision": self.revision,
        }

    def force_on(self, source_id: str, expected_revision: int | None = None) -> dict[str, Any]:
        stale = self._stale(expected_revision)
        if stale:
            return stale
        res = force_on_source(
            self._sources, source_id, epsilon_r=self.epsilon_r,
            near_field_radius_m=self.near_field_radius_m, max_sources=self.max_sources,
        )
        if res.get("ok"):
            res["revision"] = self.revision
        return res

    def work_on_test_charge(
        self, test_charge_C: float, start_m: Any, end_m: Any, expected_revision: int | None = None
    ) -> dict[str, Any]:
        stale = self._stale(expected_revision)
        if stale:
            return stale
        res = work_by_field_on_test_charge(
            self._sources, test_charge_C, start_m, end_m, epsilon_r=self.epsilon_r,
            near_field_radius_m=self.near_field_radius_m, max_sources=self.max_sources,
        )
        if res.get("ok"):
            res["revision"] = self.revision
        return res
