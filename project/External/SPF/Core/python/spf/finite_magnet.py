"""SPF-EM-FINITE-MAGNET-REFERENCE-1 Python reference.

Bounded finite uniformly prescribed permanent magnets in vacuum:
- axially uniformly magnetized finite circular cylinder (radius R, height L)
- uniformly magnetized cuboid (Lx, Ly, Lz), magnetization along body-local z
- explicit body center + proper rotation matrix; SI M A/m / J=mu0 M T
- primary deterministic tensor-product Gauss-Legendre surface magnetic-charge
  quadrature over the two end faces (caps); surface charge is an equivalent
  mathematical source representation, not physical magnetic monopoles.
- exterior field queries and interior queries away from a declared boundary
  band; near-boundary/edge/surface queries refused (no epsilon smoothing).
- fixed prescribed-M pair interaction energy U_int and force/torque from
  consistent surface-charge source integrals in a conservative bounding-sphere
  separated domain; action-reaction and torque balance; no induced response,
  no self-consistent demagnetization, no cutting/state transfer.
"""
from __future__ import annotations

import math
from functools import lru_cache
from typing import Any

MU0 = 4.0e-7 * math.pi
INV4PI = 1.0 / (4.0 * math.pi)
MIN_DIM_M = 1.0e-9
MAX_DIM_M = 1.0e4
MAX_ABS_M_A_PER_M = 1.0e9
MAX_ABS_COORD_M = 1.0e9
MAX_BODIES = 16
NEAR_BOUNDARY_REL = 0.02
NEAR_GAP_REL = 0.05
ROT_ORTHO_TOL = 1.0e-6
ROT_DET_TOL = 1.0e-6
MAX_ABS_B_T = 1.0e9
MAX_ABS_ENERGY_J = 1.0e12
MAX_ABS_FORCE_N = 1.0e12
MAX_ABS_TORQUE_NM = 1.0e12
SPEC_PATH_REL = "Data/Reference/spf_em_finite_magnet_spec.json"

FIELD_CUBOID_ORDER = 16
FIELD_CYL_RADIAL_ORDER = 16
FIELD_CYL_ANGULAR_ORDER = 32
PAIR_CUBOID_ORDER = 8
PAIR_CYL_RADIAL_ORDER = 8
PAIR_CYL_ANGULAR_ORDER = 16


def _refuse(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


@lru_cache(maxsize=64)
def _gauss_legendre(n: int) -> tuple[tuple[float, float], ...]:
    pairs: list[tuple[float, float]] = []
    m = (n + 1) // 2
    for i in range(1, m + 1):
        z = math.cos(math.pi * (i - 0.25) / (n + 0.5))
        for _ in range(30):
            p0 = 1.0
            p1 = z
            for k in range(2, n + 1):
                pk = ((2 * k - 1) * z * p1 - (k - 1) * p0) / k
                p0, p1 = p1, pk
            if n == 1:
                p1 = z
            pp = n * (z * p1 - p0) / (z * z - 1.0)
            dz = p1 / pp
            z -= dz
            if abs(dz) <= 1.0e-16:
                break
        w = 2.0 / ((1.0 - z * z) * pp * pp)
        pairs.append((z, w))
        if i != n + 1 - i:
            pairs.append((-z, w))
    pairs.sort(key=lambda t: t[0])
    return tuple(pairs)


@lru_cache(maxsize=256)
def _local_nodes(shape: str, dims: tuple[float, ...], cub_ord: int, rad_ord: int, ang_ord: int) -> tuple[tuple[float, float, float, float], ...]:
    """Return (x,y,z, unit_charge_area_weight) local face nodes for M=+1.

    Top face (+z) faces have +1 sign, bottom face (-z) have -1 sign; multiplying
    unit area weight by signed M gives magnetic charge q_node = sigma*dS.
    """
    nodes: list[tuple[float, float, float, float]] = []
    if shape == "cuboid":
        lx, ly, lz = dims
        ax, ay, az = 0.5 * lx, 0.5 * ly, 0.5 * lz
        g = _gauss_legendre(cub_ord)
        for sign, zface in ((1.0, az), (-1.0, -az)):
            for xi, wi in g:
                x = ax * xi
                wx = ax * wi
                for eta, wj in g:
                    y = ay * eta
                    wy = ay * wj
                    nodes.append((x, y, zface, sign * wx * wy))
    else:
        r, length = dims
        h = 0.5 * length
        gr = _gauss_legendre(rad_ord)
        gp = _gauss_legendre(ang_ord)
        radial: list[tuple[float, float]] = []
        for xi, wi in gr:
            s = 0.5 * r * (xi + 1.0)
            ws = 0.5 * r * wi
            radial.append((s, s * ws))
        angular: list[tuple[float, float]] = []
        for eta, wj in gp:
            phi = math.pi * (eta + 1.0)
            angular.append((phi, math.pi * wj))
        for sign, zface in ((1.0, h), (-1.0, -h)):
            for s, wr in radial:
                for phi, wp in angular:
                    nodes.append((s * math.cos(phi), s * math.sin(phi), zface, sign * wr * wp))
    return tuple(nodes)


def _field_nodes(body: dict[str, Any]):
    return _local_nodes(body["shape"], body["dims"], FIELD_CUBOID_ORDER, FIELD_CYL_RADIAL_ORDER, FIELD_CYL_ANGULAR_ORDER)


def _pair_nodes(body: dict[str, Any]):
    return _local_nodes(body["shape"], body["dims"], PAIR_CUBOID_ORDER, PAIR_CYL_RADIAL_ORDER, PAIR_CYL_ANGULAR_ORDER)


def _mat_vec(R: list[list[float]], v: list[float]) -> list[float]:
    return [R[i][0] * v[0] + R[i][1] * v[1] + R[i][2] * v[2] for i in range(3)]


def _mat_t_vec(R: list[list[float]], v: list[float]) -> list[float]:
    return [R[0][i] * v[0] + R[1][i] * v[1] + R[2][i] * v[2] for i in range(3)]


def _mat_mul(A: list[list[float]], B: list[list[float]]) -> list[list[float]]:
    return [[sum(A[i][k] * B[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def _mat_t(R: list[list[float]]) -> list[list[float]]:
    return [[R[j][i] for j in range(3)] for i in range(3)]


def _cross(a: list[float], b: list[float]) -> list[float]:
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def _norm(v: list[float]) -> float:
    return math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])


def _validate_vector(v: Any, label: str) -> tuple[list[float] | None, dict[str, Any] | None]:
    if not isinstance(v, (list, tuple)) or len(v) != 3:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", f"{label} must be 3-vector")
    if not all(_finite(x) for x in v):
        return None, _refuse("REFUSED_NONFINITE", f"{label} must be finite")
    out = [float(x) for x in v]
    if any(abs(x) > MAX_ABS_COORD_M for x in out):
        return None, _refuse("REFUSED_NUMERIC_DOMAIN", f"{label} exceeds coordinate bound")
    return out, None


def _validate_rotation(raw: Any, label: str) -> tuple[list[list[float]] | None, dict[str, Any] | None]:
    if raw is None:
        return [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]], None
    if not isinstance(raw, (list, tuple)) or len(raw) != 3 or any(not isinstance(r, (list, tuple)) or len(r) != 3 for r in raw):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", f"{label} must be 3x3 matrix")
    R: list[list[float]] = []
    for r in raw:
        if not all(_finite(x) for x in r):
            return None, _refuse("REFUSED_NONFINITE", f"{label} must be finite")
        R.append([float(x) for x in r])
    # orthogonality max abs(R^T R - I)
    max_ortho = 0.0
    for i in range(3):
        for j in range(3):
            dot = sum(R[k][i] * R[k][j] for k in range(3))
            max_ortho = max(max_ortho, abs(dot - (1.0 if i == j else 0.0)))
    det = (R[0][0] * (R[1][1] * R[2][2] - R[1][2] * R[2][1])
           - R[0][1] * (R[1][0] * R[2][2] - R[1][2] * R[2][0])
           + R[0][2] * (R[1][0] * R[2][1] - R[1][1] * R[2][0]))
    if max_ortho > ROT_ORTHO_TOL or abs(det - 1.0) > ROT_DET_TOL:
        return None, _refuse("REFUSED_INVALID_ROTATION", f"{label} must be proper orthonormal rotation (ortho_err={max_ortho}, det={det})")
    return R, None


def _validate_body(raw: Any, label: str) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(raw, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", f"{label} must be object")
    if raw.get("cut") or raw.get("slice") or raw.get("state_transfer") or raw.get("operation") in ("cut", "slice", "state_transfer"):
        return None, _refuse("REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED",
                             "magnet cutting/slicing/state transfer is not supported for prescribed finite magnets")
    shape = raw.get("shape")
    if not isinstance(shape, str):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", f"{label}.shape must be string")
    if shape not in ("cylinder", "cuboid"):
        return None, _refuse("REFUSED_UNSUPPORTED_SHAPE", f"{label}.shape '{shape}' unsupported; only cylinder/cuboid")
    dim_keys = ["R_m", "L_m"] if shape == "cylinder" else ["Lx_m", "Ly_m", "Lz_m"]
    dims: list[float] = []
    for k in dim_keys:
        if k not in raw:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", f"{label} missing {k}")
        val = raw[k]
        if not _finite(val):
            return None, _refuse("REFUSED_NONFINITE", f"{label}.{k} must be finite")
        val = float(val)
        if val <= 0.0 or val < MIN_DIM_M or val > MAX_DIM_M:
            return None, _refuse("REFUSED_INVALID_DIMENSION", f"{label}.{k} must be >0 in [{MIN_DIM_M},{MAX_DIM_M}] m")
        dims.append(val)
    if "M_A_per_m" not in raw:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", f"{label} missing M_A_per_m")
    M = raw.get("M_A_per_m")
    if not _finite(M):
        return None, _refuse("REFUSED_NONFINITE", f"{label}.M_A_per_m must be finite")
    M = float(M)
    if M == 0.0 or abs(M) > MAX_ABS_M_A_PER_M:
        return None, _refuse("REFUSED_INVALID_MAGNETIZATION", f"{label}.M_A_per_m must be nonzero and <= {MAX_ABS_M_A_PER_M} A/m")
    center_raw = raw.get("center_m", [0.0, 0.0, 0.0])
    center, err = _validate_vector(center_raw, f"{label}.center_m")
    if err:
        return None, err
    assert center is not None
    R, err = _validate_rotation(raw.get("rotation"), f"{label}.rotation")
    if err:
        return None, err
    assert R is not None
    if shape == "cylinder":
        Rr, L = dims
        volume = math.pi * Rr * Rr * L
        char = min(Rr, L)
        bound_r = math.sqrt(Rr * Rr + 0.25 * L * L)
    else:
        lx, ly, lz = dims
        volume = lx * ly * lz
        char = min(lx, ly, lz)
        bound_r = 0.5 * math.sqrt(lx * lx + ly * ly + lz * lz)
    return {
        "shape": shape, "dims": tuple(dims), "M": M, "center": center, "R": R,
        "volume_m3": volume, "characteristic_length_m": char, "bounding_radius_m": bound_r,
        "near_band_m": NEAR_BOUNDARY_REL * char,
        "magnetic_moment_Am2": M * volume,
        "polarization_T": MU0 * M,
    }, None


def _local_signed_distance_and_region(body: dict[str, Any], p_local: list[float]) -> tuple[float, bool]:
    """Signed distance positive outside, negative inside; second = inside bool."""
    x, y, z = p_local
    if body["shape"] == "cuboid":
        lx, ly, lz = body["dims"]
        ax, ay, az = 0.5 * lx, 0.5 * ly, 0.5 * lz
        dx, dy, dz = abs(x) - ax, abs(y) - ay, abs(z) - az
        if dx <= 0.0 and dy <= 0.0 and dz <= 0.0:
            return max(dx, dy, dz), True
        return math.sqrt(max(dx, 0.0) ** 2 + max(dy, 0.0) ** 2 + max(dz, 0.0) ** 2), False
    Rr, L = body["dims"]
    h = 0.5 * L
    rho = math.hypot(x, y)
    dr = rho - Rr
    dz = abs(z) - h
    if dr <= 0.0 and dz <= 0.0:
        return max(dr, dz), True
    return math.hypot(max(dr, 0.0), max(dz, 0.0)), False


def _field_local(body: dict[str, Any], p_local: list[float]) -> tuple[list[float], list[float]]:
    """Return local H (A/m) and B (T) for one validated body at a validated clear point."""
    M = body["M"]
    nodes = _field_nodes(body)
    px, py, pz = p_local
    hx = hy = hz = 0.0
    for nx, ny, nz, uw in nodes:
        q = M * uw
        rx, ry, rz = px - nx, py - ny, pz - nz
        r2 = rx * rx + ry * ry + rz * rz
        invr3 = 1.0 / (r2 * math.sqrt(r2))
        coeff = INV4PI * q * invr3
        hx += coeff * rx
        hy += coeff * ry
        hz += coeff * rz
    H_local = [hx, hy, hz]
    _, inside = _local_signed_distance_and_region(body, p_local)
    M_local = [0.0, 0.0, M if inside else 0.0]
    B_local = [MU0 * (H_local[i] + M_local[i]) for i in range(3)]
    return H_local, B_local


def _validate_operation(raw: Any) -> tuple[dict[str, Any] | None, dict[str, Any] | None]:
    if not isinstance(raw, dict):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "protocol must be object")
    if raw.get("cut") or raw.get("slice") or raw.get("state_transfer") or raw.get("operation") in ("cut", "slice", "state_transfer"):
        return None, _refuse("REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED",
                             "magnet cutting/slicing/state transfer is not supported")
    op = raw.get("operation", "field")
    if op not in ("field", "pair"):
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "operation must be field or pair")
    if op == "field":
        bodies_raw = raw.get("bodies")
        if bodies_raw is None:
            if "body" in raw:
                bodies_raw = [raw["body"]]
            else:
                return None, _refuse("REFUSED_INVALID_PROTOCOL", "field requires body or bodies")
        if not isinstance(bodies_raw, (list, tuple)) or len(bodies_raw) == 0:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "bodies must be nonempty list")
        if len(bodies_raw) > MAX_BODIES:
            return None, _refuse("REFUSED_BUDGET_EXCEEDED", f"body count exceeds {MAX_BODIES}")
        bodies = []
        for idx, b in enumerate(bodies_raw):
            vb, err = _validate_body(b, f"bodies[{idx}]")
            if err:
                return None, err
            assert vb is not None
            bodies.append(vb)
        point, err = _validate_vector(raw.get("point_m"), "point_m")
        if err:
            return None, err
        assert point is not None
        # multi-body conservative separation (superposition of non-overlapping prescribed sources)
        for i in range(len(bodies)):
            for j in range(i + 1, len(bodies)):
                err = _pair_domain_error(bodies[i], bodies[j])
                if err:
                    return None, err
        return {"operation": "field", "bodies": bodies, "point_m": point}, None
    # pair
    bodies_raw = raw.get("bodies")
    if bodies_raw is None:
        if "body_a" in raw and "body_b" in raw:
            bodies_raw = [raw["body_a"], raw["body_b"]]
        else:
            return None, _refuse("REFUSED_INVALID_PROTOCOL", "pair requires bodies[2] or body_a/body_b")
    if not isinstance(bodies_raw, (list, tuple)) or len(bodies_raw) != 2:
        return None, _refuse("REFUSED_INVALID_PROTOCOL", "pair requires exactly 2 bodies")
    bodies = []
    for idx, b in enumerate(bodies_raw):
        vb, err = _validate_body(b, f"bodies[{idx}]")
        if err:
            return None, err
        assert vb is not None
        bodies.append(vb)
    err = _pair_domain_error(bodies[0], bodies[1])
    if err:
        return None, err
    return {"operation": "pair", "bodies": bodies}, None


def _pair_domain_error(a: dict[str, Any], b: dict[str, Any]) -> dict[str, Any] | None:
    diff = [b["center"][i] - a["center"][i] for i in range(3)]
    d = _norm(diff)
    rb1, rb2 = a["bounding_radius_m"], b["bounding_radius_m"]
    gap = d - rb1 - rb2
    margin = NEAR_GAP_REL * max(rb1, rb2)
    if d <= 0.0 or gap < margin:
        return _refuse("REFUSED_NEAR_CONTACT_OR_OVERLAP",
                       f"bodies outside conservative separated domain: bounding-sphere gap {gap:.6g} m < {margin:.6g} m")
    return None


def evaluate_finite_magnet(protocol: dict[str, Any]) -> dict[str, Any]:
    """Evaluate bounded finite uniformly magnetized field or pair interaction."""
    p, err = _validate_operation(protocol)
    if err:
        return err
    assert p is not None
    if p["operation"] == "field":
        point = p["point_m"]
        H_world = [0.0, 0.0, 0.0]
        B_world = [0.0, 0.0, 0.0]
        regions: list[str] = []
        clearances: list[float] = []
        for body in p["bodies"]:
            delta = [point[i] - body["center"][i] for i in range(3)]
            p_local = _mat_t_vec(body["R"], delta)
            dist, inside = _local_signed_distance_and_region(body, p_local)
            if abs(dist) < body["near_band_m"] or (not inside and dist < body["near_band_m"]) or (inside and -dist < body["near_band_m"]):
                return _refuse("REFUSED_NEAR_BOUNDARY",
                               f"query point within near-boundary band {body['near_band_m']:.6g} m of body surface (signed distance {dist:.6g} m)")
            H_l, B_l = _field_local(body, p_local)
            H_w = _mat_vec(body["R"], H_l)
            B_w = _mat_vec(body["R"], B_l)
            for i in range(3):
                H_world[i] += H_w[i]
                B_world[i] += B_w[i]
            regions.append("interior" if inside else "exterior")
            clearances.append(-dist if inside else dist)
        if not all(math.isfinite(x) for x in H_world + B_world):
            return _refuse("REFUSED_OVERFLOW", "field evaluation overflowed/nonfinite")
        if max(abs(x) for x in B_world) > MAX_ABS_B_T:
            return _refuse("REFUSED_OVERFLOW", "B exceeds declared bound")
        return {
            "status": "OK", "ok": True, "operation": "field",
            "H_A_per_m": H_world, "B_T": B_world,
            "regions": regions, "clearances_m": clearances,
            "bodies_count": len(p["bodies"]),
            "source_representation": "EQUIVALENT_MAGNETIC_SURFACE_CHARGE_PRESCRIBED_M_NO_PHYSICAL_MONOPOLES",
            "inside_B_relation": "B=mu0*(H+M) inside; B=mu0*H outside",
            "quadrature": {"cuboid_order": [FIELD_CUBOID_ORDER, FIELD_CUBOID_ORDER],
                           "cylinder_orders": [FIELD_CYL_RADIAL_ORDER, FIELD_CYL_ANGULAR_ORDER],
                           "far_field_switch": "NOT_IMPLEMENTED_NO_TRUNCATION", "conservative_error_bound": "NOT_PROVEN"},
        }
    # pair interaction
    a, b = p["bodies"]
    Ra, Rb, ca, cb = a["R"], b["R"], a["center"], b["center"]
    Rrel = _mat_mul(_mat_t(Ra), Rb)
    delta_c = [cb[i] - ca[i] for i in range(3)]
    crel = _mat_t_vec(Ra, delta_c)
    nodes_a = _pair_nodes(a)
    nodes_b = _pair_nodes(b)
    # Transform body B nodes into body A local frame.
    b_rel: list[tuple[float, float, float, float]] = []
    for nx, ny, nz, uw in nodes_b:
        v = [Rrel[0][0] * nx + Rrel[0][1] * ny + Rrel[0][2] * nz + crel[0],
             Rrel[1][0] * nx + Rrel[1][1] * ny + Rrel[1][2] * nz + crel[1],
             Rrel[2][0] * nx + Rrel[2][1] * ny + Rrel[2][2] * nz + crel[2]]
        b_rel.append((v[0], v[1], v[2], uw))
    qfac1 = a["M"]
    qfac2 = b["M"]
    U = 0.0
    F1 = [0.0, 0.0, 0.0]
    tau1 = [0.0, 0.0, 0.0]
    tau2 = [0.0, 0.0, 0.0]
    # U = mu0/(4pi) sum q1 q2 / r ; F1 = mu0/(4pi) sum q1 q2 R/r^3
    pref = MU0 * INV4PI
    for x1, y1, z1, uw1 in nodes_a:
        q1 = qfac1 * uw1
        for x2, y2, z2, uw2 in b_rel:
            q2 = qfac2 * uw2
            rx = x1 - x2
            ry = y1 - y2
            rz = z1 - z2
            r2 = rx * rx + ry * ry + rz * rz
            if r2 <= 0.0:
                return _refuse("REFUSED_NEAR_CONTACT_OR_OVERLAP", "coincident quadrature nodes")
            r = math.sqrt(r2)
            qq = pref * q1 * q2
            U += qq / r
            invr3 = 1.0 / (r2 * r)
            fx = qq * rx * invr3
            fy = qq * ry * invr3
            fz = qq * rz * invr3
            F1[0] += fx; F1[1] += fy; F1[2] += fz
            # torque on A about A center (cA is local origin): r1 x dF
            tau1[0] += y1 * fz - z1 * fy
            tau1[1] += z1 * fx - x1 * fz
            tau1[2] += x1 * fy - y1 * fx
            # force on B is -dF; lever about B center is (r2_rel - crel)
            lx = x2 - crel[0]
            ly = y2 - crel[1]
            lz = z2 - crel[2]
            tau2[0] += ly * (-fz) - lz * (-fy)
            tau2[1] += lz * (-fx) - lx * (-fz)
            tau2[2] += lx * (-fy) - ly * (-fx)
    F2 = [-F1[0], -F1[1], -F1[2]]
    F1_w = _mat_vec(Ra, F1)
    F2_w = _mat_vec(Ra, F2)
    tau1_w = _mat_vec(Ra, tau1)
    tau2_w = _mat_vec(Ra, tau2)
    vals = [U] + F1_w + F2_w + tau1_w + tau2_w
    if not all(math.isfinite(x) for x in vals):
        return _refuse("REFUSED_OVERFLOW", "pair interaction evaluation nonfinite/overflow")
    if abs(U) > MAX_ABS_ENERGY_J or max(abs(x) for x in F1_w) > MAX_ABS_FORCE_N or max(abs(x) for x in tau1_w + tau2_w) > MAX_ABS_TORQUE_NM:
        return _refuse("REFUSED_OVERFLOW", "pair interaction exceeds declared bounds")
    total_torque_about_origin = [tau1_w[i] + tau2_w[i] + _cross(ca, F1_w)[i] + _cross(cb, F2_w)[i] for i in range(3)]
    return {
        "status": "OK", "ok": True, "operation": "pair",
        "interaction_energy_J": U,
        "force_on_a_N": F1_w, "force_on_b_N": F2_w,
        "torque_on_a_Nm": tau1_w, "torque_on_b_Nm": tau2_w,
        "total_torque_about_origin_Nm": total_torque_about_origin,
        "action_reaction_force_residual_N": [F1_w[i] + F2_w[i] for i in range(3)],
        "torque_balance_residual_Nm": total_torque_about_origin,
        "centers_m": [ca, cb],
        "bounding_radii_m": [a["bounding_radius_m"], b["bounding_radius_m"]],
        "bounding_gap_m": _norm(delta_c) - a["bounding_radius_m"] - b["bounding_radius_m"],
        "self_energy": "SEPARATE_CONSTANT_NOT_INCLUDED_IN_U_INT",
        "source_constraint": "FIXED_PRESCRIBED_MAGNETIZATION_EXTERNAL_HOLDER_SOURCE_WORK_EQUALS_DELTA_U_INT",
        "no_double_counting": "U_INT pairwise interaction only; self energies excluded; no magnet cutting/state transfer",
        "quadrature_nodes": [len(nodes_a), len(nodes_b)],
    }


def finite_magnet_field(body: dict[str, Any], point_m: list[float]) -> dict[str, Any]:
    return evaluate_finite_magnet({"operation": "field", "body": body, "point_m": point_m})


def finite_magnet_pair(body_a: dict[str, Any], body_b: dict[str, Any]) -> dict[str, Any]:
    return evaluate_finite_magnet({"operation": "pair", "body_a": body_a, "body_b": body_b})
