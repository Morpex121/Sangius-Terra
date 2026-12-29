"""SPF-MAGNETOSTATIC-REFERENCE-1 standalone Python reference.

Scope: prescribed ideal point dipoles (far-field only), closed polyline current
loops via analytic segment Biot-Savart, weak linear induced dipole in a prescribed
field, linear inductance held-current/held-flux convention, and bounded
geometry/source probes. SI units throughout: m, A, A m^2, T, H/m, N, N m, J.

Unsupported/refused: magnetic monopoles/scalar magnet strength, finite magnet
near-field validity, wire singularity/inside conductor, nonlinear/hysteresis
materials approximated by constant chi, mutual induced moments, blanket
conservation of magnetic moment or field energy across arbitrary cuts,
production cutting law changes, electrodynamics/radiation/backreaction.
"""
from __future__ import annotations

import copy
import csv
import math
from typing import Any, Iterable

MU0_H_PER_M = 4.0 * math.pi * 1.0e-7
DEFAULT_NEAR_FIELD_RADIUS_M = 1.0e-6
MIN_RADIUS_M = 1.0e-12
DEFAULT_FAR_FIELD_FACTOR = 5.0
DEFAULT_WIRE_RADIUS_M = 1.0e-6
MAX_ABS_CHI_WEAK_LINEAR = 0.1
DEFAULT_MAX_DIPOLES = 512
DEFAULT_MAX_LOOP_SEGMENTS = 4096
SPEC_PATH_REL = "Data/Reference/spf_magnetostatic_reference_spec.json"


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _vec(v: Any, label: str) -> tuple[tuple[float, float, float] | None, str | None]:
    if not isinstance(v, (list, tuple)) or len(v) != 3:
        return None, f"{label} must be a 3-vector"
    if not all(_finite(x) for x in v):
        return None, f"{label} must be finite"
    return (float(v[0]), float(v[1]), float(v[2])), None


def _add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def _sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def _scale(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def _dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def _cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def _norm(a): return math.sqrt(_dot(a, a))


def identity_matrix() -> list[list[float]]:
    return [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]


def rotation_z(angle_rad: float) -> list[list[float]]:
    c, s = math.cos(angle_rad), math.sin(angle_rad)
    return [[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]


def rotation_from_axis_angle(axis: Any, angle_rad: float) -> list[list[float]]:
    a, err = _vec(axis, "axis")
    if err or a is None:
        raise ValueError(err or "invalid axis")
    n = _norm(a)
    if n == 0.0 or not _finite(angle_rad):
        raise ValueError("axis must be nonzero and angle finite")
    x, y, z = (a[0] / n, a[1] / n, a[2] / n)
    c, s = math.cos(float(angle_rad)), math.sin(float(angle_rad))
    t = 1.0 - c
    return [
        [t * x * x + c, t * x * y - s * z, t * x * z + s * y],
        [t * x * y + s * z, t * y * y + c, t * y * z - s * x],
        [t * x * z - s * y, t * y * z + s * x, t * z * z + c],
    ]


def validate_rotation(rotation: Any) -> tuple[list[list[float]] | None, str | None]:
    if rotation is None:
        return identity_matrix(), None
    if not isinstance(rotation, (list, tuple)) or len(rotation) != 3:
        return None, "REFUSED_INVALID_ROTATION:orientation_matrix must be 3x3"
    R: list[list[float]] = []
    for row in rotation:
        if not isinstance(row, (list, tuple)) or len(row) != 3 or not all(_finite(x) for x in row):
            return None, "REFUSED_NONFINITE:orientation_matrix must be finite 3x3"
        R.append([float(x) for x in row])
    for i in range(3):
        for j in range(3):
            s = sum(R[k][i] * R[k][j] for k in range(3))
            expected = 1.0 if i == j else 0.0
            if abs(s - expected) > 1.0e-9:
                return None, "REFUSED_INVALID_ROTATION:orientation_matrix is not orthonormal within 1e-9"
    det = (R[0][0] * (R[1][1] * R[2][2] - R[1][2] * R[2][1])
           - R[0][1] * (R[1][0] * R[2][2] - R[1][2] * R[2][0])
           + R[0][2] * (R[1][0] * R[2][1] - R[1][1] * R[2][0]))
    if abs(det - 1.0) > 1.0e-9:
        return None, "REFUSED_INVALID_ROTATION:orientation_matrix determinant must be +1 within 1e-9"
    return R, None


def _mat_vec(R: list[list[float]], v: tuple[float, float, float]) -> tuple[float, float, float]:
    return (
        R[0][0] * v[0] + R[0][1] * v[1] + R[0][2] * v[2],
        R[1][0] * v[0] + R[1][1] * v[1] + R[1][2] * v[2],
        R[2][0] * v[0] + R[2][1] * v[1] + R[2][2] * v[2],
    )


def validate_dipoles(
    dipoles: Iterable[dict[str, Any]],
    *,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    max_dipoles: int = DEFAULT_MAX_DIPOLES,
) -> tuple[list[dict[str, Any]] | None, str | None]:
    if not _finite(near_field_radius_m) or float(near_field_radius_m) < MIN_RADIUS_M:
        return None, "REFUSED_INVALID_NEAR_FIELD_RADIUS:near_field_radius_m must be >= 1e-12"
    if not isinstance(max_dipoles, int) or max_dipoles < 1:
        return None, "REFUSED_BUDGET_EXCEEDED:max_dipoles must be positive"
    if not isinstance(dipoles, (list, tuple)):
        return None, "REFUSED_NONFINITE:dipoles must be a sequence"
    if len(dipoles) > max_dipoles:
        return None, "REFUSED_BUDGET_EXCEEDED:dipole count exceeds budget"
    out: list[dict[str, Any]] = []
    seen: set[str] = set()
    for idx, d in enumerate(dipoles):
        if not isinstance(d, dict):
            return None, f"REFUSED_INVALID_SOURCE_ID:dipole[{idx}] must be object"
        sid = d.get("id")
        if not isinstance(sid, str) or not sid.strip() or sid in seen:
            return None, f"REFUSED_INVALID_SOURCE_ID:dipole[{idx}] id must be unique nonempty string"
        seen.add(sid)
        mbody, merr = _vec(d.get("moment_body_A_m2"), f"dipole[{sid}].moment_body_A_m2")
        if merr or mbody is None:
            return None, f"REFUSED_NONFINITE:{merr}"
        pos, perr = _vec(d.get("position_m"), f"dipole[{sid}].position_m")
        if perr or pos is None:
            return None, f"REFUSED_NONFINITE:{perr}"
        size = d.get("characteristic_size_m", 0.0)
        if not _finite(size) or float(size) < 0.0:
            return None, f"REFUSED_NONFINITE:dipole[{sid}].characteristic_size_m must be finite >= 0"
        R, rerr = validate_rotation(d.get("orientation_matrix"))
        if rerr or R is None:
            return None, rerr or "invalid rotation"
        out.append({
            "id": sid, "moment_body_A_m2": list(mbody), "position_m": list(pos),
            "orientation_matrix": R, "characteristic_size_m": float(size),
        })
    out.sort(key=lambda x: x["id"])
    for i in range(len(out)):
        for j in range(i + 1, len(out)):
            if _norm(_sub(tuple(out[i]["position_m"]), tuple(out[j]["position_m"]))) <= float(near_field_radius_m):
                return None, "REFUSED_NEAR_FIELD_OR_COINCIDENT:dipole pair separation within near_field_radius_m"
    return out, None


def _split_refusal(msg: str) -> dict[str, Any]:
    code, _, reason = msg.partition(":")
    return _refuse(code, reason or msg)


def dipole_world_moment(dipole: dict[str, Any]) -> list[float]:
    m, err = _vec(dipole.get("moment_body_A_m2"), "moment_body_A_m2")
    if err or m is None:
        raise ValueError(err)
    R, rerr = validate_rotation(dipole.get("orientation_matrix"))
    if rerr or R is None:
        raise ValueError(rerr)
    return list(_mat_vec(R, m))


def _mu_factor() -> float:
    return MU0_H_PER_M / (4.0 * math.pi)


def _field_and_gradient_from_moment(
    m: tuple[float, float, float], rvec: tuple[float, float, float],
    near_field_radius_m: float, characteristic_size_m: float, far_field_factor: float,
) -> tuple[tuple[float, float, float] | None, list[list[float]] | None, str | None]:
    r = _norm(rvec)
    if r <= near_field_radius_m:
        return None, None, "REFUSED_NEAR_FIELD_OR_COINCIDENT:query/source separation within near_field_radius_m"
    if characteristic_size_m > 0.0 and r <= far_field_factor * characteristic_size_m:
        return None, None, "REFUSED_NEAR_FIELD_DIPOLE_VALIDITY:point-dipole field outside declared far-field radius"
    r2 = r * r
    r3 = r2 * r
    r5 = r3 * r2
    r7 = r5 * r2
    mdotr = _dot(m, rvec)
    term = _sub(_scale(rvec, 3.0 * mdotr / r5), _scale(m, 1.0 / r3))
    B = _scale(term, _mu_factor())
    J = [[0.0] * 3 for _ in range(3)]
    for i in range(3):
        for j in range(3):
            delta = 1.0 if i == j else 0.0
            val = (3.0 * (m[j] * rvec[i] + m[i] * rvec[j]) / r5
                   + 3.0 * mdotr * delta / r5
                   - 15.0 * mdotr * rvec[i] * rvec[j] / r7)
            J[i][j] = _mu_factor() * val
    if not all(math.isfinite(x) for x in B) or not all(math.isfinite(x) for row in J for x in row):
        return None, None, "REFUSED_NONFINITE:dipole field/gradient overflowed"
    return B, J, None


def dipole_field_at(
    dipoles: Iterable[dict[str, Any]],
    query_m: Any,
    *,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    far_field_factor: float = DEFAULT_FAR_FIELD_FACTOR,
    max_dipoles: int = DEFAULT_MAX_DIPOLES,
) -> dict[str, Any]:
    q, qerr = _vec(query_m, "query_m")
    if qerr or q is None:
        return _refuse("REFUSED_NONFINITE", qerr or "query finite required")
    if not _finite(far_field_factor) or float(far_field_factor) <= 0.0:
        return _refuse("REFUSED_INVALID_NEAR_FIELD_RADIUS", "far_field_factor must be finite > 0")
    norm, err = validate_dipoles(dipoles, near_field_radius_m=near_field_radius_m, max_dipoles=max_dipoles)
    if err:
        return _split_refusal(err)
    assert norm is not None
    total = (0.0, 0.0, 0.0)
    for d in norm:
        m = tuple(dipole_world_moment(d))
        B, _, berr = _field_and_gradient_from_moment(
            m, _sub(q, tuple(d["position_m"])), float(near_field_radius_m),
            float(d["characteristic_size_m"]), float(far_field_factor),
        )
        if berr:
            return _split_refusal(berr)
        assert B is not None
        total = _add(total, B)
    if not all(math.isfinite(x) for x in total):
        return _refuse("REFUSED_NONFINITE", "field overflowed")
    return {"status": "OK", "ok": True, "value_T": list(total), "query_m": list(q)}


def dipole_pair_energy_forces(
    dipoles: Iterable[dict[str, Any]],
    *,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    far_field_factor: float = DEFAULT_FAR_FIELD_FACTOR,
    max_dipoles: int = DEFAULT_MAX_DIPOLES,
) -> dict[str, Any]:
    if not _finite(far_field_factor) or float(far_field_factor) <= 0.0:
        return _refuse("REFUSED_INVALID_NEAR_FIELD_RADIUS", "far_field_factor must be finite > 0")
    norm, err = validate_dipoles(dipoles, near_field_radius_m=near_field_radius_m, max_dipoles=max_dipoles)
    if err:
        return _split_refusal(err)
    assert norm is not None
    ids = [d["id"] for d in norm]
    moments = {d["id"]: tuple(dipole_world_moment(d)) for d in norm}
    pos = {d["id"]: tuple(d["position_m"]) for d in norm}
    size = {d["id"]: float(d["characteristic_size_m"]) for d in norm}
    forces = {sid: [0.0, 0.0, 0.0] for sid in ids}
    tau_int = {sid: [0.0, 0.0, 0.0] for sid in ids}
    orbital = (0.0, 0.0, 0.0)
    energy = 0.0
    for i in range(len(ids)):
        id_i = ids[i]
        for j in range(i + 1, len(ids)):
            id_j = ids[j]
            rvec = _sub(pos[id_i], pos[id_j])
            r = _norm(rvec)
            if r <= float(near_field_radius_m):
                return _refuse("REFUSED_NEAR_FIELD_OR_COINCIDENT", "dipole pair separation within near_field_radius_m")
            if r <= float(far_field_factor) * max(size[id_i], size[id_j]):
                return _refuse("REFUSED_NEAR_FIELD_DIPOLE_VALIDITY", "dipole pair outside declared far-field radius")
            Bj, Jj, e1 = _field_and_gradient_from_moment(moments[id_j], rvec, float(near_field_radius_m), size[id_i], float(far_field_factor))
            if e1:
                return _split_refusal(e1)
            Bi, Ji, e2 = _field_and_gradient_from_moment(moments[id_i], _scale(rvec, -1.0), float(near_field_radius_m), size[id_j], float(far_field_factor))
            if e2:
                return _split_refusal(e2)
            assert Bj is not None and Jj is not None and Bi is not None
            mi, mj = moments[id_i], moments[id_j]
            f = (sum(mi[k] * Jj[k][0] for k in range(3)),
                 sum(mi[k] * Jj[k][1] for k in range(3)),
                 sum(mi[k] * Jj[k][2] for k in range(3)))
            for c in range(3):
                forces[id_i][c] += f[c]
                forces[id_j][c] -= f[c]
            energy += -_dot(mi, Bj)
            ti = _cross(mi, Bj)
            tj = _cross(mj, Bi)
            for c in range(3):
                tau_int[id_i][c] += ti[c]
                tau_int[id_j][c] += tj[c]
            orbital = _add(orbital, _cross(pos[id_i], f))
            orbital = _add(orbital, _cross(pos[id_j], _scale(f, -1.0)))
    if not math.isfinite(energy) or not all(math.isfinite(x) for v in forces.values() for x in v):
        return _refuse("REFUSED_NONFINITE", "pair result overflowed")
    if not all(math.isfinite(x) for v in tau_int.values() for x in v):
        return _refuse("REFUSED_NONFINITE", "torque overflowed")
    total_int = (sum(tau_int[s][0] for s in ids), sum(tau_int[s][1] for s in ids), sum(tau_int[s][2] for s in ids))
    total_t = _add(total_int, orbital)
    total_f = (sum(forces[s][0] for s in ids), sum(forces[s][1] for s in ids), sum(forces[s][2] for s in ids))
    return {
        "status": "OK", "ok": True,
        "sources": ids,
        "energy_J": energy,
        "forces_N": forces,
        "intrinsic_torque_Nm": tau_int,
        "orbital_torque_Nm": list(orbital),
        "total_torque_about_origin_Nm": list(total_t),
        "total_force_N": list(total_f),
    }


def uniform_field_torque_energy(dipole: dict[str, Any], field_T: Any) -> dict[str, Any]:
    norm, err = validate_dipoles([dipole])
    if err:
        return _split_refusal(err)
    assert norm is not None
    B, berr = _vec(field_T, "field_T")
    if berr or B is None:
        return _refuse("REFUSED_NONFINITE", berr or "field finite required")
    m = tuple(dipole_world_moment(norm[0]))
    torque = _cross(m, B)
    U = -_dot(m, B)
    if not all(math.isfinite(x) for x in torque) or not math.isfinite(U):
        return _refuse("REFUSED_NONFINITE", "uniform field result overflowed")
    return {
        "status": "OK", "ok": True,
        "moment_world_A_m2": list(m),
        "torque_Nm": list(torque),
        "energy_J": U,
        "source_authority": "PRESCRIBED_UNIFORM_EXTERNAL_MAGNETIC_FIELD_OPEN_SYSTEM",
        "compensation_J": 0.0,
    }


# ---------------- closed finite polyline wire loops ----------------

def _normalize_loop(loop: Any) -> tuple[dict[str, Any] | None, str | None]:
    if not isinstance(loop, dict):
        return None, "REFUSED_INVALID_LOOP_GEOMETRY:loop must be object"
    lid = loop.get("id")
    if not isinstance(lid, str) or not lid.strip():
        return None, "REFUSED_INVALID_SOURCE_ID:loop id must be nonempty"
    cur = loop.get("current_A")
    if not _finite(cur):
        return None, "REFUSED_NONFINITE:loop current_A must be finite"
    verts_raw = loop.get("vertices_m")
    if not isinstance(verts_raw, (list, tuple)):
        return None, "REFUSED_INVALID_LOOP_GEOMETRY:vertices_m must be a sequence"
    verts: list[tuple[float, float, float]] = []
    for idx, v in enumerate(verts_raw):
        p, perr = _vec(v, f"vertices_m[{idx}]")
        if perr or p is None:
            return None, f"REFUSED_NONFINITE:{perr}"
        verts.append(p)
    if len(verts) >= 2 and _norm(_sub(verts[0], verts[-1])) == 0.0:
        verts.pop()
    if len(verts) < 3:
        return None, "REFUSED_INVALID_LOOP_GEOMETRY:closed loop requires at least 3 distinct vertices"
    for i in range(len(verts)):
        if _norm(_sub(verts[(i + 1) % len(verts)], verts[i])) == 0.0:
            return None, "REFUSED_INVALID_LOOP_GEOMETRY:loop has zero-length segment"
    return {"id": lid, "current_A": float(cur), "vertices_m": [list(p) for p in verts]}, None


def validate_loop(
    loop: Any,
    *,
    wire_radius_m: float = DEFAULT_WIRE_RADIUS_M,
    max_segments: int = DEFAULT_MAX_LOOP_SEGMENTS,
) -> tuple[dict[str, Any] | None, str | None]:
    if not _finite(wire_radius_m) or float(wire_radius_m) < MIN_RADIUS_M:
        return None, "REFUSED_INVALID_WIRE_RADIUS:wire_radius_m must be finite and >= 1e-12"
    norm, err = _normalize_loop(loop)
    if err:
        return None, err
    assert norm is not None
    if len(norm["vertices_m"]) > max_segments:
        return None, "REFUSED_BUDGET_EXCEEDED:loop segment count exceeds budget"
    return norm, None


def _distance_point_segment(p, a, b) -> float:
    d = _sub(b, a)
    d2 = _dot(d, d)
    if d2 <= 0.0:
        return _norm(_sub(p, a))
    t = max(0.0, min(1.0, _dot(_sub(p, a), d) / d2))
    return _norm(_sub(p, _add(a, _scale(d, t))))


def loop_field_at(
    loops: Iterable[dict[str, Any]],
    query_m: Any,
    *,
    wire_radius_m: float = DEFAULT_WIRE_RADIUS_M,
    max_segments: int = DEFAULT_MAX_LOOP_SEGMENTS,
) -> dict[str, Any]:
    q, qerr = _vec(query_m, "query_m")
    if qerr or q is None:
        return _refuse("REFUSED_NONFINITE", qerr or "query finite required")
    if not isinstance(loops, (list, tuple)):
        return _refuse("REFUSED_INVALID_LOOP_GEOMETRY", "loops must be a sequence")
    total = (0.0, 0.0, 0.0)
    for loop in loops:
        norm, err = validate_loop(loop, wire_radius_m=wire_radius_m, max_segments=max_segments)
        if err:
            return _split_refusal(err)
        assert norm is not None
        verts = [tuple(v) for v in norm["vertices_m"]]
        c = _mu_factor() * norm["current_A"]
        for i in range(len(verts)):
            A = verts[i]
            B = verts[(i + 1) % len(verts)]
            if _distance_point_segment(q, A, B) <= float(wire_radius_m):
                return _refuse("REFUSED_INSIDE_WIRE_OR_SINGULAR", "query within wire_radius_m of loop segment")
            d = _sub(B, A)
            av = _sub(q, A)
            bv = _sub(q, B)
            cr = _cross(d, av)
            cr2 = _dot(cr, cr)
            d2 = _dot(d, d)
            a2 = _dot(av, av)
            if cr2 <= 1.0e-24 * d2 * a2:
                continue
            la, lb = _norm(av), _norm(bv)
            if la <= 0.0 or lb <= 0.0:
                return _refuse("REFUSED_INSIDE_WIRE_OR_SINGULAR", "query coincides with wire vertex")
            bracket = _dot(av, d) / la - _dot(bv, d) / lb
            total = _add(total, _scale(cr, c * bracket / cr2))
    if not all(math.isfinite(x) for x in total):
        return _refuse("REFUSED_NONFINITE", "loop field overflowed")
    return {"status": "OK", "ok": True, "value_T": list(total), "query_m": list(q)}


def loop_magnetic_moment(loop: dict[str, Any]) -> dict[str, Any]:
    norm, err = validate_loop(loop)
    if err:
        return _split_refusal(err)
    assert norm is not None
    verts = [tuple(v) for v in norm["vertices_m"]]
    s = (0.0, 0.0, 0.0)
    for i in range(len(verts)):
        s = _add(s, _cross(verts[i], verts[(i + 1) % len(verts)]))
    m = _scale(s, 0.5 * norm["current_A"])
    if not all(math.isfinite(x) for x in m):
        return _refuse("REFUSED_NONFINITE", "loop moment overflowed")
    return {"status": "OK", "ok": True, "moment_A_m2": list(m)}


def make_circular_loop(
    radius_m: float, n_segments: int, center_m: Any, axis: Any, current_A: float, loop_id: str = "loop"
) -> dict[str, Any]:
    """Build a regular N-gon approximation of a circular loop; right-hand moment along axis."""
    if not _finite(radius_m) or float(radius_m) <= 0.0 or not isinstance(n_segments, int) or n_segments < 3:
        return _refuse("REFUSED_INVALID_LOOP_GEOMETRY", "radius_m > 0 and n_segments >= 3 required")
    if not _finite(current_A):
        return _refuse("REFUSED_NONFINITE", "current_A must be finite")
    c, cerr = _vec(center_m, "center_m")
    ax, aerr = _vec(axis, "axis")
    if cerr or aerr or c is None or ax is None:
        return _refuse("REFUSED_NONFINITE", cerr or aerr or "center/axis finite required")
    nlen = _norm(ax)
    if nlen == 0.0:
        return _refuse("REFUSED_INVALID_LOOP_GEOMETRY", "axis must be nonzero")
    n = _scale(ax, 1.0 / nlen)
    ref = (1.0, 0.0, 0.0) if abs(n[0]) < 0.9 else (0.0, 1.0, 0.0)
    u = _cross(ref, n)
    un = _norm(u)
    u = _scale(u, 1.0 / un)
    v = _cross(n, u)  # u x v = n
    verts = []
    for k in range(n_segments):
        ang = 2.0 * math.pi * k / n_segments
        p = _add(c, _add(_scale(u, float(radius_m) * math.cos(ang)), _scale(v, float(radius_m) * math.sin(ang))))
        verts.append(list(p))
    loop = {"id": loop_id, "current_A": float(current_A), "vertices_m": verts}
    _, err = validate_loop(loop)
    if err:
        return _split_refusal(err)
    area = 0.5 * n_segments * float(radius_m) ** 2 * math.sin(2.0 * math.pi / n_segments)
    return {
        "status": "OK", "ok": True, "loop": loop,
        "polygon_area_m2": area,
        "axis_unit": list(n),
        "moment_A_m2": list(_scale(n, float(current_A) * area)),
    }


# ---------------- weak linear induced dipole ----------------

def effective_polarizability_sphere(radius_m: float, volume_susceptibility: float) -> dict[str, Any]:
    if not _finite(radius_m) or float(radius_m) <= 0.0:
        return _refuse("REFUSED_NONFINITE", "radius_m must be finite and > 0")
    if not _finite(volume_susceptibility):
        return _refuse("REFUSED_NONFINITE", "volume_susceptibility must be finite")
    chi = float(volume_susceptibility)
    if abs(chi) > MAX_ABS_CHI_WEAK_LINEAR:
        return _refuse("REFUSED_OUT_OF_WEAK_LINEAR_REGIME", "abs(volume_susceptibility) exceeds weak linear limit 0.1")
    volume = 4.0 / 3.0 * math.pi * float(radius_m) ** 3
    demag = 1.0 / 3.0
    denom = 1.0 + demag * chi
    if denom <= 0.0:
        return _refuse("REFUSED_OUT_OF_WEAK_LINEAR_REGIME", "demagnetization denominator nonpositive")
    alpha = volume * chi / denom
    return {
        "status": "OK", "ok": True,
        "volume_m3": volume,
        "demagnetization_factor": demag,
        "volume_susceptibility": chi,
        "effective_polarizability_m3": alpha,
        "formula": "alpha_m = V*chi/(1+N*chi), sphere N=1/3",
        "regime": "WEAK_LINEAR_ISOTROPIC_FIXED_GEOMETRY",
    }


def induced_dipole_in_source_field(
    alpha_m3: float,
    source_dipole: dict[str, Any],
    query_m: Any,
    *,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    far_field_factor: float = DEFAULT_FAR_FIELD_FACTOR,
    max_abs_H_Am: float = 1.0e6,
) -> dict[str, Any]:
    if not _finite(alpha_m3) or not _finite(max_abs_H_Am) or float(max_abs_H_Am) <= 0.0:
        return _refuse("REFUSED_OUT_OF_WEAK_LINEAR_REGIME", "alpha_m3 finite and max_abs_H_Am > 0 required")
    norm, err = validate_dipoles([source_dipole], near_field_radius_m=near_field_radius_m)
    if err:
        return _split_refusal(err)
    assert norm is not None
    q, qerr = _vec(query_m, "query_m")
    if qerr or q is None:
        return _refuse("REFUSED_NONFINITE", qerr or "query finite required")
    src = norm[0]
    m = tuple(dipole_world_moment(src))
    B, J, berr = _field_and_gradient_from_moment(
        m, _sub(q, tuple(src["position_m"])), float(near_field_radius_m),
        float(src["characteristic_size_m"]), float(far_field_factor),
    )
    if berr:
        return _split_refusal(berr)
    assert B is not None and J is not None
    Hnorm = _norm(B) / MU0_H_PER_M
    if Hnorm > float(max_abs_H_Am):
        return _refuse("REFUSED_OUT_OF_WEAK_LINEAR_REGIME", "external |H| exceeds declared weak linear regime limit")
    mind = _scale(B, float(alpha_m3) / MU0_H_PER_M)
    U = -0.5 * _dot(mind, B)
    f = tuple((float(alpha_m3) / MU0_H_PER_M) * sum(B[k] * J[k][axis] for k in range(3)) for axis in range(3))
    if not all(math.isfinite(x) for x in mind) or not math.isfinite(U) or not all(math.isfinite(x) for x in f):
        return _refuse("REFUSED_NONFINITE", "induced dipole result overflowed")
    return {
        "status": "OK", "ok": True,
        "induced_moment_A_m2": list(mind),
        "energy_J": U,
        "force_N": list(f),
        "external_B_T": list(B),
        "external_H_A_per_m": list(_scale(B, 1.0 / MU0_H_PER_M)),
        "external_H_norm_A_per_m": Hnorm,
        "max_abs_H_Am": float(max_abs_H_Am),
        "energy_formula": "U = -1/2 m_ind.B_ext = -1/2 alpha_m |B|^2/mu0",
        "source_energy_authority": "PRESCRIBED_EXTERNAL_FIELD_OPEN_SYSTEM",
    }


def material_response_fixture(
    fixture: dict[str, Any],
    source_dipole: dict[str, Any],
    query_m: Any,
    *,
    max_abs_H_Am: float = 1.0e6,
    near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
    far_field_factor: float = DEFAULT_FAR_FIELD_FACTOR,
) -> dict[str, Any]:
    """Explicit material fixture probe; catalogue material names are never inferred."""
    if not isinstance(fixture, dict):
        return _refuse("REFUSED_INVALID_MATERIAL_RESPONSE", "explicit fixture object required")
    kind = fixture.get("kind")
    if kind == "FERROMAGNETIC_HYSTERETIC" or fixture.get("remanence_T") is not None or fixture.get("coercivity_A_per_m") is not None:
        return _refuse("REFUSED_NONLINEAR_HYSTERESIS_UNSUPPORTED",
                       "strong/nonlinear/hysteretic material cannot be approximated by constant susceptibility")
    if kind not in ("WEAK_PARAMAGNETIC", "WEAK_DIAMAGNETIC", "NONMAGNETIC"):
        return _refuse("REFUSED_INVALID_MATERIAL_RESPONSE", "explicit supported fixture kind required")
    chi = fixture.get("volume_susceptibility")
    radius = fixture.get("radius_m", 1.0)
    pol = effective_polarizability_sphere(radius, chi)
    if not pol.get("ok"):
        return pol
    alpha = pol["effective_polarizability_m3"]
    if kind == "NONMAGNETIC" and alpha != 0.0:
        return _refuse("REFUSED_INVALID_MATERIAL_RESPONSE", "NONMAGNETIC fixture must have chi=0")
    res = induced_dipole_in_source_field(
        alpha, source_dipole, query_m, near_field_radius_m=near_field_radius_m,
        far_field_factor=far_field_factor, max_abs_H_Am=max_abs_H_Am,
    )
    if not res.get("ok"):
        return res
    res.update({
        "material_fixture_kind": kind,
        "alpha_m3": alpha,
        "fixture_explicit_only": True,
    })
    return res


def mutual_induced_response(*_args: Any, **_kwargs: Any) -> dict[str, Any]:
    return _refuse("REFUSED_MUTUAL_INDUCED_MOMENTS_UNSUPPORTED",
                   "mutual coupled induced moments require converged coupled solve/energy checks; not implemented in this bounded probe")


def catalog_magnetic_data_audit(csv_path: Any) -> dict[str, Any]:
    path = str(csv_path)
    with open(path, "r", encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f)
        fields = list(reader.fieldnames or [])
        rows = list(reader)
    magnetic_numeric_columns = [c for c in fields if c.lower() in {
        "mu_r", "relative_permeability", "magnetic_permeability", "susceptibility", "chi",
        "remanence", "remanence_t", "coercivity", "coercivity_a_per_m", "magnetization",
        "magnetic_moment", "magnetic_moment_a_m2"}]
    paramagnetic_flag_rows = sum(1 for r in rows if "paramagnetic" in (r.get("flags") or "").lower())
    return {
        "status": "AUDITED",
        "catalog_path": path,
        "row_count": len(rows),
        "columns_present": fields,
        "verified_si_magnetic_property_columns": magnetic_numeric_columns,
        "paramagnetic_flag_row_count": paramagnetic_flag_rows,
        "paramagnetic_flag_column": "flags (boolean tag only; not susceptibility/permeability/remanence/coercivity)",
        "magic_cond_column_note": "magic_cond is game magical conductivity, not SI electromagnetic conductivity/permeability",
        "all_catalog_magnetic_material_properties": "UNKNOWN_NOT_INFERRED",
        "metals_promoted_to_ferromagnetic": [],
        "explicit_fixture_values_allowed_separately": True,
        "catalog_modified": False,
    }


# ---------------- geometry / source-accounting probes ----------------

def uniform_magnetization_moment(magnetization_A_per_m: Any, volume_m3: float) -> dict[str, Any]:
    M, merr = _vec(magnetization_A_per_m, "magnetization_A_per_m")
    if merr or M is None:
        return _refuse("REFUSED_NONFINITE", merr or "magnetization finite required")
    if not _finite(volume_m3) or float(volume_m3) <= 0.0:
        return _refuse("REFUSED_NONFINITE", "volume_m3 must be finite > 0")
    m = _scale(M, float(volume_m3))
    return {
        "status": "OK", "ok": True,
        "moment_A_m2": list(m),
        "intrinsic_magnetization": "M_UNIFORM_A_PER_M",
        "derived_field_energy": "NOT_A_STATE_FUNCTION_OF_VOLUME_ALONE",
        "production_cutting_law": "NOT_MODELED",
    }


def magnetic_split_probe(
    magnetization_A_per_m: Any, volume_total_m3: float, volume_a_m3: float
) -> dict[str, Any]:
    if not _finite(volume_total_m3) or volume_total_m3 <= 0.0 or not _finite(volume_a_m3) or not (0.0 < volume_a_m3 < volume_total_m3):
        return _refuse("REFUSED_NONFINITE", "positive volumes with 0 < V_a < V_total required")
    va = float(volume_a_m3)
    vb = float(volume_total_m3) - va
    mt = uniform_magnetization_moment(magnetization_A_per_m, volume_total_m3)
    ma = uniform_magnetization_moment(magnetization_A_per_m, va)
    mb = uniform_magnetization_moment(magnetization_A_per_m, vb)
    if not (mt.get("ok") and ma.get("ok") and mb.get("ok")):
        return _refuse("REFUSED_NONFINITE", "split moment computation failed")
    mtv = tuple(mt["moment_A_m2"])
    mav = tuple(ma["moment_A_m2"])
    mbv = tuple(mb["moment_A_m2"])
    err = _norm(_sub(mtv, _add(mav, mbv)))
    M, _ = _vec(magnetization_A_per_m, "M")
    assert M is not None
    Mn = _norm(M)
    nhat = _scale(M, 1.0 / Mn) if Mn > 0.0 else (0.0, 0.0, 1.0)
    energies = {}
    for sep in (0.5, 1.0, 2.0):
        d1 = {"id": "a", "moment_body_A_m2": list(mav), "position_m": [0.0, 0.0, 0.0]}
        d2 = {"id": "b", "moment_body_A_m2": list(mbv), "position_m": list(_scale(nhat, sep))}
        r = dipole_pair_energy_forces([d1, d2])
        energies[str(sep)] = r.get("energy_J") if r.get("ok") else None
    return {
        "status": "OK", "ok": True,
        "uniform_moment_additive": err <= 1e-12 * max(1.0, _norm(mtv)),
        "moment_additivity_error_A_m2": err,
        "half_moment_pair_energy_by_separation_J": energies,
        "field_energy_constant_across_geometry_change": False,
        "note": "Uniform magnetization moment integral m=M V is additive under volume-conserving split, but derived pair/field energy depends on separation/geometry and requires work; no blanket magnetic field-energy conservation across cuts.",
        "production_cutting_law": "NOT_MODELED",
        "compensation_J": 0.0,
    }


def magnetic_state_transfer_probe(state: Any, volume_fraction: float = 0.5) -> dict[str, Any]:
    if not _finite(volume_fraction) or not (0.0 < float(volume_fraction) < 1.0):
        return _refuse("REFUSED_NONFINITE", "volume_fraction in (0,1) required")
    if not isinstance(state, dict):
        return _refuse("REFUSED_MAGNETIC_STATE_TRANSFER_UNSUPPORTED", "state object with possible magnetic state required")
    magnetic_keys = ("magnetization_A_per_m", "magnetic_moment_A_m2", "remanence_T", "coercivity_A_per_m", "magnetic_state")
    present = [k for k in magnetic_keys if k in state and state[k] is not None]
    if present:
        return _refuse("REFUSED_MAGNETIC_STATE_TRANSFER_UNSUPPORTED",
                       f"existing matter separation state cannot transfer unsupported magnetic state fields: {present}")
    return {"status": "NO_MAGNETIC_STATE_PRESENT", "ok": True, "transfer_applicable": False,
            "note": "No magnetic state present; production matter separation state schema left unchanged."}


def inductance_convention(L_H: float, current_A: float, dLdx_H_per_m: float) -> dict[str, Any]:
    if not all(_finite(x) for x in (L_H, current_A, dLdx_H_per_m)) or float(L_H) <= 0.0:
        return _refuse("REFUSED_NONFINITE", "L_H must be finite > 0 and other quantities finite")
    L, I, d = float(L_H), float(current_A), float(dLdx_H_per_m)
    lam = L * I
    W = 0.5 * L * I * I
    F = 0.5 * I * I * d
    F_flux = 0.5 * (lam * lam / (L * L)) * d
    supp_i = I * I * d
    supp_lam = 0.0
    dW_i = 0.5 * I * I * d
    dW_lam = -0.5 * I * I * d
    bal_i = supp_i - (dW_i + F)
    bal_lam = supp_lam - (dW_lam + F_flux)
    tol = 1e-9 * max(1.0, abs(F), abs(supp_i))
    return {
        "status": "OK", "ok": True,
        "L_H": L, "current_A": I, "dLdx_H_per_m": d,
        "flux_linkage_Wb": lam,
        "field_energy_J": W,
        "coenergy_J": W,
        "force_held_current_N": F,
        "force_held_flux_N": F_flux,
        "supplied_electrical_per_dx_held_current_J_per_m": supp_i,
        "supplied_electrical_per_dx_held_flux_J_per_m": supp_lam,
        "field_energy_change_per_dx_held_current_J_per_m": dW_i,
        "field_energy_change_per_dx_held_flux_J_per_m": dW_lam,
        "mechanical_work_per_dx_held_current_J_per_m": F,
        "mechanical_work_per_dx_held_flux_J_per_m": F_flux,
        "held_current_balance_residual_J_per_m": bal_i,
        "held_flux_balance_residual_J_per_m": bal_lam,
        "held_current_balance_ok": abs(bal_i) <= tol,
        "held_flux_balance_ok": abs(bal_lam) <= tol,
        "held_current_convention": "fixed current source supplies I*dlambda = I^2 dL; field gains 1/2 I^2 dL; mechanical 1/2 I^2 dL",
        "held_flux_convention": "fixed flux source supplies zero electrical work; field loses 1/2 I^2 dL; mechanical +1/2 I^2 dL",
        "free_energy_from_field_switching": False,
        "source_authority": "EXPLICIT_EXTERNAL_CURRENT_OR_FLUX_SOURCE",
    }


# ---------------- optional Boris Lorentz uniform-field test particle ----------------

def _cross_vec(a, b): return _cross(a, b)


def boris_uniform_field_test(
    charge_C: float,
    mass_kg: float,
    initial_velocity_m_s: Any,
    magnetic_field_T: Any,
    dt_s: float,
    steps: int,
    electric_field_V_per_m: Any = (0.0, 0.0, 0.0),
) -> dict[str, Any]:
    """Nonrelativistic Boris push in uniform prescribed E/B. Optional diagnostic only."""
    if not all(_finite(x) for x in (charge_C, mass_kg, dt_s)) or float(mass_kg) <= 0.0 or float(dt_s) <= 0.0:
        return _refuse("REFUSED_NONFINITE", "mass>0, dt>0 and finite charge required")
    if not isinstance(steps, int) or steps < 1 or steps > 1000000:
        return _refuse("REFUSED_BUDGET_EXCEEDED", "steps must be int in [1,1e6]")
    v0, verr = _vec(initial_velocity_m_s, "initial_velocity_m_s")
    B, berr = _vec(magnetic_field_T, "magnetic_field_T")
    E, eerr = _vec(electric_field_V_per_m, "electric_field_V_per_m")
    if verr or berr or eerr or v0 is None or B is None or E is None:
        return _refuse("REFUSED_NONFINITE", verr or berr or eerr or "fields/velocity finite required")
    q, m, dt = float(charge_C), float(mass_kg), float(dt_s)
    v = list(v0)
    x = [0.0, 0.0, 0.0]
    ke0 = 0.5 * m * _dot(v0, v0)
    max_ke_drift = 0.0
    max_distance_from_start = 0.0
    tvec = _scale(B, q * dt / (2.0 * m))
    t2 = _dot(tvec, tvec)
    svec = _scale(tvec, 2.0 / (1.0 + t2))
    for _ in range(steps):
        v_minus = _add(tuple(v), _scale(E, q * dt / (2.0 * m)))
        v_prime = _add(v_minus, _cross(v_minus, tuple(tvec)))
        v_plus = _add(v_minus, _cross(v_prime, tuple(svec)))
        v_new = _add(v_plus, _scale(E, q * dt / (2.0 * m)))
        x = list(_add(tuple(x), _scale(_add(tuple(v), v_new), 0.5 * dt)))
        v = list(v_new)
        max_distance_from_start = max(max_distance_from_start, _norm(tuple(x)))
        ke = 0.5 * m * _dot(tuple(v), tuple(v))
        max_ke_drift = max(max_ke_drift, abs(ke - ke0) / max(ke0, 1e-300) if ke0 > 0 else abs(ke - ke0))
    ke = 0.5 * m * _dot(tuple(v), tuple(v))
    speed = math.sqrt(_dot(tuple(v), tuple(v)))
    Bnorm = _norm(B)
    result = {
        "status": "OK", "ok": True,
        "final_position_m": x,
        "final_velocity_m_s": v,
        "kinetic_energy_initial_J": ke0,
        "kinetic_energy_final_J": ke,
        "relative_kinetic_energy_drift": abs(ke - ke0) / max(ke0, 1e-300) if ke0 > 0 else abs(ke - ke0),
        "max_relative_kinetic_energy_drift": max_ke_drift,
        "max_distance_from_start_m": max_distance_from_start,
        "dt_s": dt, "steps": steps,
        "magnetic_field_norm_T": Bnorm,
        "electric_field_norm_V_per_m": _norm(E),
        "scope": "UNIFORM_PRESCRIBED_TEST_PARTICLE_NO_BACKREACTION_NO_RADIATION",
    }
    if Bnorm > 0.0 and _norm(E) == 0.0 and abs(q) > 0.0:
        omega = abs(q) * Bnorm / m
        period = 2.0 * math.pi / omega
        vperp = _norm(_cross(v0, B)) / Bnorm
        result.update({
            "analytic_gyro_period_s": period,
            "analytic_gyro_radius_m": m * vperp / (abs(q) * Bnorm),
            "simulated_time_s": dt * steps,
            "magnetic_work_J": 0.0,
        })
    return result


class MagnetostaticModel:
    """Immutable-revision model for prescribed dipoles and loops."""

    def __init__(
        self, dipoles: Iterable[dict[str, Any]], *,
        near_field_radius_m: float = DEFAULT_NEAR_FIELD_RADIUS_M,
        far_field_factor: float = DEFAULT_FAR_FIELD_FACTOR,
        revision: int = 1,
        max_dipoles: int = DEFAULT_MAX_DIPOLES,
    ) -> None:
        if not isinstance(revision, int) or isinstance(revision, bool) or revision < 1:
            raise ValueError("revision must be positive integer")
        norm, err = validate_dipoles(copy.deepcopy(list(dipoles)), near_field_radius_m=near_field_radius_m, max_dipoles=max_dipoles)
        if err:
            code, _, reason = err.partition(":")
            raise ValueError(f"{code}:{reason}")
        self._dipoles = norm or []
        self.near_field_radius_m = float(near_field_radius_m)
        self.far_field_factor = float(far_field_factor)
        self.revision = revision
        self.max_dipoles = max_dipoles

    def _stale(self, expected_revision: int | None):
        if expected_revision is not None and expected_revision != self.revision:
            return _refuse("REFUSED_STALE_REVISION", f"expected revision {expected_revision}, model has {self.revision}")
        return None

    def dipole_field_at(self, query_m: Any, expected_revision: int | None = None) -> dict[str, Any]:
        stale = self._stale(expected_revision)
        if stale:
            return stale
        res = dipole_field_at(self._dipoles, query_m, near_field_radius_m=self.near_field_radius_m,
                              far_field_factor=self.far_field_factor, max_dipoles=self.max_dipoles)
        if res.get("ok"):
            res["revision"] = self.revision
        return res

    def pair_energy_forces(self, expected_revision: int | None = None) -> dict[str, Any]:
        stale = self._stale(expected_revision)
        if stale:
            return stale
        res = dipole_pair_energy_forces(self._dipoles, near_field_radius_m=self.near_field_radius_m,
                                        far_field_factor=self.far_field_factor, max_dipoles=self.max_dipoles)
        if res.get("ok"):
            res["revision"] = self.revision
        return res
