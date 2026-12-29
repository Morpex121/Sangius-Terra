"""Experimental convex geometry, removal ledger and analytic oracles.

Units are SI (metres, kilograms, seconds, kelvin). Geometry here is convex by
construction; non-convex / inhomogeneous cases are explicitly out of scope and
must not be declared solved from these tests.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import List, Tuple, Dict, Optional

Vec3 = Tuple[float, float, float]


def v_add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def v_sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def v_mul(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def v_dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def v_cross(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])
def v_norm(a): return math.sqrt(v_dot(a, a))
def v_unit(a):
    n = v_norm(a)
    if n <= 0.0:
        raise ValueError("degenerate vector")
    return v_mul(a, 1.0 / n)


@dataclass
class Mesh:
    verts: List[Vec3]
    faces: List[List[int]]
    material: str = "generic"


def make_box(sx: float, sy: float, sz: float, center=(0.0, 0.0, 0.0)) -> Mesh:
    if sx <= 0.0 or sy <= 0.0 or sz <= 0.0:
        raise ValueError("degenerate_box")
    cx, cy, cz = center
    hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
    v = [
        (cx - hx, cy - hy, cz - hz), (cx + hx, cy - hy, cz - hz),
        (cx + hx, cy + hy, cz - hz), (cx - hx, cy + hy, cz - hz),
        (cx - hx, cy - hy, cz + hz), (cx + hx, cy - hy, cz + hz),
        (cx + hx, cy + hy, cz + hz), (cx - hx, cy + hy, cz + hz),
    ]
    f = [
        [0, 3, 2, 1], [4, 5, 6, 7],
        [0, 1, 5, 4], [2, 3, 7, 6],
        [0, 4, 7, 3], [1, 2, 6, 5],
    ]
    return Mesh(v, f)


def clip_convex(mesh: Mesh, normal: Vec3, offset: float, eps: float = 1e-12) -> Mesh:
    """Clip a convex closed mesh by half-space normal . x <= offset."""
    n = v_unit(normal)
    s = [v_dot(n, v) - offset for v in mesh.verts]
    if all(x <= eps for x in s):
        return Mesh(list(mesh.verts), [list(f) for f in mesh.faces], mesh.material)
    if all(x >= -eps for x in s):
        return Mesh([], [], mesh.material)
    new_verts: List[Vec3] = []
    base = len(mesh.verts)
    cache: Dict[int, int] = {}
    cap_points: List[Vec3] = []

    def add_vertex(p: Vec3) -> int:
        new_verts.append(p)
        return base + len(new_verts) - 1

    new_faces: List[List[int]] = []
    for face in mesh.faces:
        poly: List[int] = []
        m = len(face)
        for i in range(m):
            ia, ib = face[i], face[(i + 1) % m]
            sa, sb = s[ia], s[ib]
            pa, pb = mesh.verts[ia], mesh.verts[ib]
            if sa <= eps:
                if not poly or poly[-1] != ia:
                    poly.append(ia)
            if (sa < -eps and sb > eps) or (sa > eps and sb < -eps):
                t = sa / (sa - sb)
                p = (pa[0] + t * (pb[0] - pa[0]),
                     pa[1] + t * (pb[1] - pa[1]),
                     pa[2] + t * (pb[2] - pa[2]))
                # exact projection onto plane to avoid drift
                dist = v_dot(n, p) - offset
                p = (p[0] - dist * n[0], p[1] - dist * n[1], p[2] - dist * n[2])
                key = add_vertex(p)
                poly.append(key)
                cap_points.append(p)
        # remove consecutive duplicates
        cleaned: List[int] = []
        for vid in poly:
            if not cleaned or cleaned[-1] != vid:
                cleaned.append(vid)
        if len(cleaned) > 1 and cleaned[0] == cleaned[-1]:
            cleaned.pop()
        if len(cleaned) >= 3:
            # drop collinear faces
            area = 0.0
            # use new_verts lookup for all vertices
            def pos(i):
                return mesh.verts[i] if i < len(mesh.verts) else new_verts[i - len(mesh.verts)]
            for j in range(1, len(cleaned) - 1):
                area += v_norm(v_cross(v_sub(pos(cleaned[j]), pos(cleaned[0])),
                                       v_sub(pos(cleaned[j + 1]), pos(cleaned[0]))))
            if area > 1e-18:
                new_faces.append(cleaned)

    # deduplicate cap points
    unique: List[Vec3] = []
    for p in cap_points:
        if all(v_norm(v_sub(p, q)) > 1e-10 for q in unique):
            unique.append(p)
    if len(unique) >= 3:
        c = (sum(p[0] for p in unique) / len(unique),
             sum(p[1] for p in unique) / len(unique),
             sum(p[2] for p in unique) / len(unique))
        # basis u, v on plane with u x v = n (so atan2 sort is CCW seen from +n)
        helper = (0.0, 0.0, 1.0) if abs(n[2]) < 0.9 else (1.0, 0.0, 0.0)
        u = v_unit(v_cross(helper, n))
        v = v_cross(n, u)
        unique.sort(key=lambda p: math.atan2(v_dot(v_sub(p, c), v),
                                             v_dot(v_sub(p, c), u)))
        cap_idx: List[int] = []
        for p in unique:
            # reuse an existing coincident new vertex if present
            found = None
            for idx, q in enumerate(new_verts):
                if v_norm(v_sub(p, q)) <= 1e-10:
                    found = base + idx
                    break
            if found is None:
                found = add_vertex(p)
            cap_idx.append(found)
        if len(cap_idx) >= 3:
            new_faces.append(cap_idx)

    # compact unused vertices
    remap: Dict[int, int] = {}
    out_verts: List[Vec3] = []
    out_faces: List[List[int]] = []
    for face in new_faces:
        nf = []
        for i in face:
            if i not in remap:
                remap[i] = len(out_verts)
                out_verts.append(new_verts[i - base] if i >= base else mesh.verts[i])
            nf.append(remap[i])
        out_faces.append(nf)
    return Mesh(out_verts, out_faces, mesh.material)


def volume(mesh: Mesh) -> float:
    if not mesh.faces:
        return 0.0
    v = 0.0
    for face in mesh.faces:
        a = mesh.verts[face[0]]
        for i in range(1, len(face) - 1):
            b = mesh.verts[face[i]]
            c = mesh.verts[face[i + 1]]
            v += v_dot(a, v_cross(b, c)) / 6.0
    return v


def surface_area(mesh: Mesh) -> float:
    area = 0.0
    for face in mesh.faces:
        a = mesh.verts[face[0]]
        for i in range(1, len(face) - 1):
            b = mesh.verts[face[i]]
            c = mesh.verts[face[i + 1]]
            area += 0.5 * v_norm(v_cross(v_sub(b, a), v_sub(c, a)))
    return area


def mass_properties(mesh: Mesh, density: float) -> Dict[str, object]:
    """Exact polynomial integration over a closed triangle fan/tetra decomposition."""
    first = [0.0, 0.0, 0.0]
    second = [[0.0] * 3 for _ in range(3)]
    vol = 0.0
    for face in mesh.faces:
        a = mesh.verts[face[0]]
        for i in range(1, len(face) - 1):
            b = mesh.verts[face[i]]
            c = mesh.verts[face[i + 1]]
            vt = v_dot(a, v_cross(b, c)) / 6.0
            if abs(vt) < 1e-30:
                continue
            vol += vt
            pts = (a, b, c)
            # signed tetra (origin,a,b,c)
            for k in range(3):
                first[k] += vt * (a[k] + b[k] + c[k]) / 4.0
            for r in range(3):
                for s in range(3):
                    acc = 0.0
                    for p in pts:
                        for q in pts:
                            acc += p[r] * q[s]
                    for p in pts:
                        acc += p[r] * p[s]
                    second[r][s] += vt * acc / 20.0
    if abs(vol) < 1e-18:
        return {"volume": 0.0, "mass": 0.0, "com": (0.0, 0.0, 0.0),
                "inertia": [[0.0] * 3 for _ in range(3)], "area": surface_area(mesh)}
    # orientation correction: if signed volume negative, flip signs
    sign = 1.0 if vol > 0 else -1.0
    vol = abs(vol)
    if sign < 0:
        first = [-x for x in first]
        second = [[-x for x in row] for row in second]
    mass = density * vol
    com = tuple(first[k] / vol for k in range(3))
    # central second moment tensor (about COM), per density, then rho
    C = [[density * (second[r][s] - vol * com[r] * com[s]) for s in range(3)] for r in range(3)]
    tr = C[0][0] + C[1][1] + C[2][2]
    inertia = [[(tr if r == s else 0.0) - C[r][s] for s in range(3)] for r in range(3)]
    return {"volume": vol, "mass": mass, "com": com, "inertia": inertia,
            "area": surface_area(mesh)}


def apply_material(mesh: Mesh, material: str) -> Mesh:
    return Mesh(list(mesh.verts), [list(f) for f in mesh.faces], material)


def remove_material(stock: Mesh, density: float, clip_plane: Tuple[Vec3, float]) -> Dict[str, object]:
    """One planar material-removal op. Returns retained + chips and explicit ledger."""
    n, d = clip_plane
    retained = clip_convex(stock, n, d)
    chips = clip_convex(stock, (-n[0], -n[1], -n[2]), -d)
    m_src = mass_properties(stock, density)
    m_a = mass_properties(retained, density)
    m_b = mass_properties(chips, density)
    ledger = {
        "source_mass_kg": m_src["mass"],
        "retained_mass_kg": m_a["mass"],
        "chips_mass_kg": m_b["mass"],
        "sink_mass_kg": 0.0,
    }
    ledger["closure_residual_kg"] = (ledger["source_mass_kg"]
                                     - (ledger["retained_mass_kg"] + ledger["chips_mass_kg"] + ledger["sink_mass_kg"]))
    return {"retained": retained, "chips": chips, "ledger": ledger,
            "src_props": m_src, "retained_props": m_a, "chips_props": m_b}


def polygonal_cylinder_volume(radius: float, height: float, sides: int) -> float:
    return 0.5 * sides * math.sin(2.0 * math.pi / sides) * radius * radius * height


def analytic_cylinder_volume(radius: float, height: float) -> float:
    return math.pi * radius * radius * height


def voxel_cylinder_in_block_error(side: float, radius: float, height: float, n: int) -> Dict[str, float]:
    """Midpoint voxel occupancy of (block minus through-hole) vs analytic volume.

    Midpoint rule relative error ~ O(1/n^2) on the smooth indicator boundary.
    """
    dx = side / n
    inside = 0
    for iz in range(n):
        z = (iz + 0.5) * dx
        if z > height:
            continue
        for iy in range(n):
            y = (iy + 0.5) * dx - side * 0.5
            for ix in range(n):
                x = (ix + 0.5) * dx - side * 0.5
                if x * x + y * y > radius * radius:
                    inside += 1
    voxel_vol = inside * dx ** 3
    exact = side * side * height - analytic_cylinder_volume(radius, height)
    return {"n": n, "volume": voxel_vol, "analytic": exact,
            "rel_error": abs(voxel_vol - exact) / exact}


def cylinder_hole_block_volume(density: float, block_side: float, radius: float, height: float,
                               sides: int) -> Dict[str, float]:
    """Analytic-oracle test of a through-hole modelled as a polygonal prism."""
    block_v = block_side * block_side * block_side
    hole_v = polygonal_cylinder_volume(radius, height, sides)
    retained_v = block_v - hole_v
    exact_retained_v = block_v - analytic_cylinder_volume(radius, height)
    return {
        "retained_volume_m3": retained_v,
        "analytic_retained_volume_m3": exact_retained_v,
        "rel_error": abs(retained_v - exact_retained_v) / abs(exact_retained_v),
        "retained_mass_kg": retained_v * density,
        "removed_mass_kg": hole_v * density,
        "source_mass_kg": block_v * density,
        "mass_closure_residual_kg": block_v * density - (retained_v + hole_v) * density,
    }


def check_finite_state(state: Dict[str, object]) -> None:
    def walk(x):
        if isinstance(x, bool):
            return
        if isinstance(x, (int, float)):
            if not math.isfinite(x):
                raise ValueError("non_finite_value")
        elif isinstance(x, (list, tuple)):
            for y in x:
                walk(y)
        elif isinstance(x, dict):
            for y in x.values():
                walk(y)
    walk(state)
