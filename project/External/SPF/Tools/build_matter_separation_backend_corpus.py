#!/usr/bin/env python3
"""Build predeclared general-mesh backend-boundary corpus (seed 20261217).

Independent exact Fraction 2D/3D oracles are computed here without calling Manifold.
Generated inputs and expected oracle summaries are stored in the corpus JSON.
"""
from __future__ import annotations

import copy
import hashlib
import json
import math
import random
import sys
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Core" / "python"))
from spf.matter_separation_backend_boundary import validate_general_mesh  # noqa: E402

SPEC_PATH = ROOT / "Data/Reference/matter_separation_backend_boundary_spec.json"
CORPUS_PATH = ROOT / "Data/Reference/matter_separation_backend_corpus.json"
SEED = 20261217
WATER = {"material_id": "Water", "phase": "Liquid", "density_kg_m3": 1000.0, "temperature_K": 300.0,
         "specific_internal_energy_J_per_kg": 100.0, "specific_charge_C_per_kg": 0.002}
COPPER = {"material_id": "Copper", "phase": "Solid", "density_kg_m3": 8960.0, "temperature_K": 350.0,
          "specific_internal_energy_J_per_kg": 200.0, "specific_charge_C_per_kg": 0.001}


# ------------------------- mesh builders -------------------------
def _poly_area_float(poly):
    return 0.5 * sum(poly[i][0] * poly[(i + 1) % len(poly)][1] - poly[(i + 1) % len(poly)][0] * poly[i][1] for i in range(len(poly)))


def _point_in_tri(p, a, b, c):
    def cross(u, v): return (u[0] - p[0]) * (v[1] - p[1]) - (u[1] - p[1]) * (v[0] - p[0])
    d1 = cross(a, b); d2 = cross(b, c); d3 = cross(c, a)
    has_neg = d1 < -1e-12 or d2 < -1e-12 or d3 < -1e-12
    has_pos = d1 > 1e-12 or d2 > 1e-12 or d3 > 1e-12
    return not (has_neg and has_pos)


def ear_clip_polygon(poly):
    n = len(poly)
    idx = list(range(n))
    tris = []
    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        found = False
        for k in range(len(idx)):
            i0, i1, i2 = idx[(k - 1) % len(idx)], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = poly[i0], poly[i1], poly[i2]
            cr = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
            if cr <= 1e-12:
                continue
            if any(_point_in_tri(poly[j], a, b, c) for j in idx if j not in (i0, i1, i2)):
                continue
            tris.append([i0, i1, i2])
            idx.pop(k)
            found = True
            break
        if not found:
            break
    if len(idx) == 3:
        tris.append([idx[0], idx[1], idx[2]])
    if len(tris) != n - 2:
        raise RuntimeError("ear clipping failed")
    return tris


def make_extruded_polygon(poly, z0, z1):
    poly = [(float(x), float(y)) for x, y in poly]
    if _poly_area_float(poly) < 0:
        poly = list(reversed(poly))
    n = len(poly)
    verts = [[x, y, float(z0)] for x, y in poly] + [[x, y, float(z1)] for x, y in poly]
    tris = ear_clip_polygon(poly)
    faces = []
    for a, b, c in tris:
        faces.append([a, c, b])          # bottom -z
        faces.append([n + a, n + b, n + c])  # top +z
    for i in range(n):
        j = (i + 1) % n
        bi, bj, ti, tj = i, j, n + i, n + j
        faces.append([bi, bj, tj])
        faces.append([bi, tj, ti])
    return {"vertices_m": verts, "faces": faces}


def make_frame_prism(x0=0.0, x1=3.0, y0=0.0, y1=3.0, ix0=1.0, ix1=2.0, iy0=1.0, iy1=2.0, z0=0.0, z1=1.0):
    O = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    I = [(ix0, iy0), (ix1, iy0), (ix1, iy1), (ix0, iy1)]
    verts = [[x, y, z0] for x, y in O] + [[x, y, z1] for x, y in O] + [[x, y, z0] for x, y in I] + [[x, y, z1] for x, y in I]
    # indices: O_b 0..3, O_t 4..7, I_b 8..11, I_t 12..15
    faces = []
    def quad_top_ann(k, reverse=False):
        oi, oj = k, (k + 1) % 4
        # quad outer_i bottom? top z plane: O_bottom? top: use top indices 4+oi, 4+oj, 12+oj, 12+oi
        q = [4 + oi, 4 + oj, 12 + oj, 12 + oi]
        if reverse:
            q = list(reversed(q))
        return [[q[0], q[1], q[2]], [q[0], q[2], q[3]]]
    for k in range(4):
        faces.extend(quad_top_ann(k, reverse=False))
        faces.extend(quad_top_ann(k, reverse=True))  # placeholder; fixed below by assigning bottom separately
    # rebuild carefully: top +z uses CCW quads, bottom -z reverse
    faces = []
    for k in range(4):
        oi, oj = k, (k + 1) % 4
        # Outer boundary CCW; annulus cell quad O_i -> O_j -> I_j -> I_i should be CCW? check orientation and flip if needed by signed area in xy
        def orient_quad(indices_xy):
            pts = [(verts[t][0], verts[t][1]) for t in indices_xy]
            return _poly_area_float(pts)
        topq = [4 + oi, 4 + oj, 12 + oj, 12 + oi]
        # If quad is CW viewed from +z, flip ordering
        if orient_quad(topq) < 0:
            topq = list(reversed(topq))
        faces.append([topq[0], topq[1], topq[2]])
        faces.append([topq[0], topq[2], topq[3]])
        botq = [oi, oj, 8 + oj, 8 + oi]
        if orient_quad(botq) > 0:
            botq = list(reversed(botq))
        faces.append([botq[0], botq[1], botq[2]])
        faces.append([botq[0], botq[2], botq[3]])
    # outer side walls: O_b_i, O_b_j, O_t_j, O_t_i (outward)
    for k in range(4):
        j = (k + 1) % 4
        faces.append([k, j, 4 + j]); faces.append([k, 4 + j, 4 + k])
    # inner side walls: solid outside hole; outward normal toward hole => use reversed edge direction
    for k in range(4):
        j = (k + 1) % 4
        bi, bj, ti, tj = 8 + k, 8 + j, 12 + k, 12 + j
        faces.append([bj, bi, ti]); faces.append([bj, ti, tj])
    return {"vertices_m": verts, "faces": faces}


def make_hollow_box(x0=0.0, x1=3.0, y0=0.0, y1=3.0, z0=0.0, z1=3.0, ix0=1.0, ix1=2.0, iy0=1.0, iy1=2.0, iz0=1.0, iz1=2.0):
    from spf.matter_separation import make_box
    outer = make_box(x0, x1, y0, y1, z0, z1)
    inner = make_box(ix0, ix1, iy0, iy1, iz0, iz1)
    # reverse inner faces to form cavity shell (inward-facing boundary of void)
    inner_faces = [[f[0], f[2], f[1]] for f in inner["faces"]]
    verts = outer["vertices_m"] + inner["vertices_m"]
    faces = outer["faces"] + [[f[0] + 8, f[1] + 8, f[2] + 8] for f in inner_faces]
    return {"vertices_m": verts, "faces": faces}


def combine_meshes(meshes):
    verts = []
    faces = []
    off = 0
    for m in meshes:
        verts.extend([list(v) for v in m["vertices_m"]])
        faces.extend([[a + off, b + off, c + off] for a, b, c in m["faces"]])
        off += len(m["vertices_m"])
    return {"vertices_m": verts, "faces": faces}


def transform_mesh(mesh, translate=(0, 0, 0), scale=1, rot90=0):
    def rot(x, y):
        for _ in range(rot90 % 4):
            x, y = -y, x
        return x, y
    verts = []
    for v in mesh["vertices_m"]:
        x, y = rot(v[0], v[1]); x *= scale; y *= scale
        verts.append([x + translate[0], y + translate[1], v[2] * scale + translate[2]])
    return {"vertices_m": verts, "faces": [list(f) for f in mesh["faces"]]}


def retriangulate_face_permutation(mesh, version=1):
    m = copy.deepcopy(mesh)
    if version % 3 == 0:
        m["faces"] = list(reversed(m["faces"]))
    elif version % 3 == 1:
        # rotate each triangle winding start (same orientation)
        m["faces"] = [[f[1], f[2], f[0]] for f in m["faces"]]
    else:
        m["faces"] = [[f[2], f[0], f[1]] for f in m["faces"]]
    return m


# ------------------------- exact rational oracle -------------------------
def _f(x) -> Fraction:
    return x if isinstance(x, Fraction) else Fraction(str(x))


def poly_line_split(poly, a, b, c):
    """Exact Fraction split of a simple polygon by line a*x+b*y=c. Returns (neg_polys, pos_polys)."""
    P = [(_f(x), _f(y)) for x, y in poly]
    f = [a * x + b * y - c for x, y in P]
    neg_segs = []; pos_segs = []; crossings = []
    n = len(P)
    for i in range(n):
        p, q = P[i], P[(i + 1) % n]
        fp, fq = f[i], f[(i + 1) % n]
        if fp == 0 and fq == 0:
            continue
        if fp <= 0 and fq <= 0:
            if p != q: neg_segs.append((p, q))
        elif fp >= 0 and fq >= 0:
            if p != q: pos_segs.append((p, q))
        else:
            t = fp / (fp - fq)
            inter = (p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1]))
            crossings.append(inter)
            if fp < 0:
                if p != inter: neg_segs.append((p, inter))
                if inter != q: pos_segs.append((inter, q))
            else:
                if p != inter: pos_segs.append((p, inter))
                if inter != q: neg_segs.append((inter, q))
    # Pair cut intersections along line tangent (-b, a)
    tx, ty = -b, a
    cross_sorted = sorted(crossings, key=lambda p: p[0] * tx + p[1] * ty)
    for i in range(0, len(cross_sorted) - 1, 2):
        p, q = cross_sorted[i], cross_sorted[i + 1]
        if p != q:
            neg_segs.append((p, q)); pos_segs.append((p, q))

    def loops_from_segments(segs):
        adj = {}
        for p, q in segs:
            adj.setdefault(p, []).append(q)
            adj.setdefault(q, []).append(p)
        used = set()
        loops = []
        for start in sorted(adj.keys(), key=lambda pt: (pt[0], pt[1])):
            for nb in list(adj[start]):
                e = tuple(sorted((start, nb)))
                if e in used:
                    continue
                loop = [start]
                prev, cur = start, nb
                used.add(tuple(sorted((prev, cur))))
                guard = 0
                while cur != start and guard < 10000:
                    guard += 1
                    loop.append(cur)
                    nxts = [x for x in adj[cur] if tuple(sorted((cur, x))) not in used]
                    if not nxts:
                        break
                    nxt = nxts[0]
                    used.add(tuple(sorted((cur, nxt))))
                    prev, cur = cur, nxt
                if cur == start and len(loop) >= 3:
                    # compute signed area, normalize CCW
                    area2 = sum(loop[i][0] * loop[(i + 1) % len(loop)][1] - loop[(i + 1) % len(loop)][0] * loop[i][1] for i in range(len(loop)))
                    if area2 < 0:
                        loop = list(reversed(loop))
                    if area2 != 0:
                        loops.append(loop)
        return loops

    return loops_from_segments(neg_segs), loops_from_segments(pos_segs)


def polygon_origin_moments(poly):
    """Exact Fraction A, first moments ∫x, ∫y, second ∫x^2, ∫y^2, ∫xy for CCW polygon."""
    n = len(poly)
    P = [(_f(x), _f(y)) for x, y in poly]
    area2 = Fraction(0); sx = Fraction(0); sy = Fraction(0)
    sxx = Fraction(0); syy = Fraction(0); sxy = Fraction(0)
    for i in range(n):
        x0, y0 = P[i]; x1, y1 = P[(i + 1) % n]
        cr = x0 * y1 - x1 * y0
        area2 += cr
        sx += (x0 + x1) * cr
        sy += (y0 + y1) * cr
        sxx += (x0 * x0 + x0 * x1 + x1 * x1) * cr
        syy += (y0 * y0 + y0 * y1 + y1 * y1) * cr
        sxy += (2 * x0 * y0 + x0 * y1 + x1 * y0 + 2 * x1 * y1) * cr
    A = area2 / 2
    if A < 0:
        A = -A; sx = -sx; sy = -sy; sxx = -sxx; syy = -syy; sxy = -sxy
    return {
        "A": A,
        "fx": sx / 6,
        "fy": sy / 6,
        "∫x": sx / 6, "∫y": sy / 6,
        "Mx2_origin_x2": sxx / 12, "My2_origin_y2": syy / 12, "Mxy_origin_xy": sxy / 24,
        "sxx/12": sxx / 12, "syy/12": syy / 12, "sxy/24": sxy / 24,
    }


def extrusion_moments_origin(poly, z0, z1):
    """Exact Fraction density-1 V, first[3], Q[3][3] (∫xi*xj dV) for extruded polygon."""
    z0 = _f(z0); z1 = _f(z1); H = z1 - z0
    if H <= 0 or abs(_poly_area_float([(float(x), float(y)) for x, y in poly])) == 0:
        if H <= 0: raise ValueError("z0<z1 required")
    m = polygon_origin_moments(poly)
    A = m["sxx/12"] * 0  # initialize
    A = m["A"]
    int_x = m["fx"]; int_y = m["fy"]
    int_x2 = m["Mx2_origin_x2"]; int_y2 = m["My2_origin_y2"]; int_xy = m["Mxy_origin_xy"]
    V = A * H
    first = [H * int_x, H * int_y, A * (z1 * z1 - z0 * z0) / 2]
    Q = [[Fraction(0)] * 3 for _ in range(3)]
    Q[0][0] = H * int_x2
    Q[1][1] = H * int_y2
    Q[2][2] = A * (z1 ** 3 - z0 ** 3) / 3
    Q[0][1] = Q[1][0] = H * int_xy
    Q[0][2] = Q[2][0] = int_x * (z1 * z1 - z0 * z0) / 2
    Q[1][2] = Q[2][1] = int_y * (z1 * z1 - z0 * z0) / 2
    return V, first, Q


def combine_moment_terms(terms):
    V = sum((t[0] for t in terms), Fraction(0))
    first = [sum((t[1][k] for t in terms), Fraction(0)) for k in range(3)]
    Q = [[sum((t[2][i][j] for t in terms), Fraction(0)) for j in range(3)] for i in range(3)]
    return V, first, Q


def moments_to_physical(V, first, Q, density):
    rho = _f(density)
    mass = rho * V
    com = [first[k] / V for k in range(3)]
    Qcm = [[rho * (Q[i][j] - com[j] * first[i] - com[i] * first[j] + V * com[i] * com[j]) for j in range(3)] for i in range(3)]
    tr = Qcm[0][0] + Qcm[1][1] + Qcm[2][2]
    I = [[(tr if i == j else Fraction(0)) - Qcm[i][j] for j in range(3)] for i in range(3)]
    return {
        "volume_m3": float(V), "mass_kg": float(mass),
        "center_of_mass_m": [float(x) for x in com],
        "inertia_tensor_com_kg_m2": [[float(x) for x in row] for row in I],
        "density_kg_m3": float(rho),
    }


# Exact convex polyhedron clipping (Fraction) for oblique L-prism oracle.
def _clip_convex_poly_fraction(verts, faces, normal, offset):
    """Clip convex closed triangle mesh by d=dot(n,x)-offset<=0; returns (V,first,Q,cap_area_frac)."""
    n = [_f(x) for x in normal]; off = _f(offset)
    Vf = [tuple(_f(c) for c in v) for v in verts]
    d = [sum(n[k] * v[k] for k in range(3)) - off for v in Vf]
    if all(x <= 0 for x in d):
        # whole polyhedron side
        return _polyhedron_moments_fraction(Vf, faces) + (Fraction(0),)
    if all(x >= 0 for x in d):
        return Fraction(0), [Fraction(0)] * 3, [[Fraction(0)] * 3 for _ in range(3)], Fraction(0)
    new_pts = []
    def add_pt(p):
        for i, q in enumerate(new_pts):
            if all(p[k] == q[k] for k in range(3)): return i
        new_pts.append(p); return len(new_pts) - 1
    edge_cache = {}
    def edge_idx(i, j):
        key = (min(i, j), max(i, j))
        if key in edge_cache: return edge_cache[key]
        p, q = Vf[i], Vf[j]; dp, dq = d[i], d[j]
        if dp <= 0 and dq <= 0:
            idx = add_pt(p)
        elif dp >= 0 and dq >= 0:
            idx = add_pt(q)
        elif dp == 0:
            idx = add_pt(p)
        elif dq == 0:
            idx = add_pt(q)
        else:
            t = dp / (dp - dq)
            inter = tuple(p[k] + t * (q[k] - p[k]) for k in range(3))
            idx = add_pt(inter)
        edge_cache[key] = idx
        return idx
    out_faces = []
    for f in faces:
        poly = []
        for k in range(3):
            i, j = f[k], f[(k + 1) % 3]
            if d[i] <= 0:
                poly.append(add_pt(Vf[i]))
            if (d[i] < 0 < d[j]) or (d[i] > 0 > d[j]):
                poly.append(edge_idx(i, j))
        # remove consecutive duplicates
        clean = []
        for x in poly:
            if not clean or clean[-1] != x: clean.append(x)
        if len(clean) > 1 and clean[0] == clean[-1]: clean.pop()
        if len(clean) >= 3:
            for k in range(1, len(clean) - 1):
                tri = [clean[0], clean[k], clean[k + 1]]
                if len(set(tri)) == 3: out_faces.append(tri)
    # Cap section points: vertices on plane from new_pts
    cap_pts = [i for i, p in enumerate(new_pts) if sum(n[k] * p[k] for k in range(3)) == off]
    cap_area = Fraction(0)
    if len(cap_pts) >= 3:
        pts = [new_pts[i] for i in cap_pts]
        c = tuple(sum(p[k] for p in pts) / len(pts) for k in range(3))
        # sort around normal using robust float atan2 basis
        nf = [float(x) for x in n]
        ln = math.sqrt(sum(x * x for x in nf)); nn = [x / ln for x in nf]
        u = [1.0, 0.0, 0.0] if abs(nn[0]) < 0.9 else [0.0, 1.0, 0.0]
        ud = sum(u[k] * nn[k] for k in range(3)); u = [u[k] - ud * nn[k] for k in range(3)]
        lu = math.sqrt(sum(x * x for x in u)); u = [x / lu for x in u]
        w = [nn[1] * u[2] - nn[2] * u[1], nn[2] * u[0] - nn[0] * u[2], nn[0] * u[1] - nn[1] * u[0]]
        def ang(p):
            dv = [float(p[k] - c[k]) for k in range(3)]
            return math.atan2(sum(dv[k] * w[k] for k in range(3)), sum(dv[k] * u[k] for k in range(3)))
        pts_sorted = sorted(pts, key=ang)
        # Ensure cap orientation outward (+normal) relative to clipped solid; for side A keep <=0, outward normal is +n.
        def tri_area_vec(a, b, cpt):
            ab = [b[k] - a[k] for k in range(3)]; ac = [cpt[k] - a[k] for k in range(3)]
            cr = [ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0]]
            return sum(cr[k] * n[k] for k in range(3)) / 2
        # order CCW around +n -> tri area dot n positive
        signed = sum(tri_area_vec(pts_sorted[i], pts_sorted[(i + 1) % len(pts_sorted)], pts_sorted[(i + 2) % len(pts_sorted)]) for i in range(len(pts_sorted) - 2))
        if signed < 0:
            pts_sorted = list(reversed(pts_sorted))
        cap_indices = [add_pt(p) for p in pts_sorted]
        for k in range(1, len(cap_indices) - 1):
            out_faces.append([cap_indices[0], cap_indices[k], cap_indices[k + 1]])
        # cap area exact via triangle fan (vectors Fraction)
        for k in range(1, len(pts_sorted) - 1):
            a, b, cpt = pts_sorted[0], pts_sorted[k], pts_sorted[k + 1]
            ab = [b[t] - a[t] for t in range(3)]; ac = [cpt[t] - a[t] for t in range(3)]
            cr = [ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0]]
            # area norm of cross fraction -> sqrt not rational; use float later; store squared? use positive dot normal /2 (normal rational)
            cap_area += abs(sum(cr[t] * n[t] for t in range(3)) / 2) / math.sqrt(float(sum(x * x for x in n)))
    V, first, Q = _polyhedron_moments_fraction(new_pts, out_faces)
    return V, first, Q, cap_area


def _polyhedron_moments_fraction(verts, faces):
    if not faces: return Fraction(0), [Fraction(0)] * 3, [[Fraction(0)] * 3 for _ in range(3)]
    # Use signed tetrahedra relative to vertex 0? Use origin for closed mesh; clipped faces closed oriented outward.
    V = Fraction(0); first = [Fraction(0)] * 3; Q = [[Fraction(0)] * 3 for _ in range(3)]
    for a_i, b_i, c_i in faces:
        a, b, c = verts[a_i], verts[b_i], verts[c_i]
        vt = (a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0])) / 6
        if vt == 0: continue
        V += vt
        s = [a[k] + b[k] + c[k] for k in range(3)]
        for i in range(3):
            first[i] += vt * s[i] / 4
            for j in range(3):
                Q[i][j] += vt * (a[i] * a[j] + b[i] * b[j] + c[i] * c[j] + s[i] * s[j]) / 20
    if V < 0:
        V = -V; first = [-x for x in first]; Q = [[-Q[i][j] for j in range(3)] for i in range(3)]
    return V, first, Q


def exact_section_area(geom_spec, plane_spec):
    p = plane_spec["point_m"]; n = plane_spec["normal"]
    def poly_area(poly):
        return abs(polygon_origin_moments(poly)["A"])
    total = Fraction(0)
    if n[2] != 0 and n[0] == 0 and n[1] == 0:
        zcut = _f(p[2])
        def iter_extrudes(spec):
            for t in spec:
                if t["kind"] == "extrude":
                    yield t
                elif t["kind"] == "boxes":
                    for (x0, x1, y0, y1, z0, z1) in t["boxes"]:
                        yield {"kind": "extrude", "poly": [(x0, y0), (x1, y0), (x1, y1), (x0, y1)],
                               "z0": z0, "z1": z1, "sign": 1}
                else:
                    raise NotImplementedError(t["kind"])
        for term in iter_extrudes(geom_spec):
            sign = term.get("sign", 1); z0, z1 = _f(term["z0"]), _f(term["z1"])
            if z0 < zcut < z1:
                total += sign * poly_area(term["poly"])
    else:
        a, b = _f(n[0]), _f(n[1]); c = a * _f(p[0]) + b * _f(p[1])
        tx, ty = -b, a
        def iter_extrudes(spec):
            for t in spec:
                if t["kind"] == "extrude":
                    yield t
                elif t["kind"] == "boxes":
                    for (x0, x1, y0, y1, z0, z1) in t["boxes"]:
                        yield {"kind": "extrude", "poly": [(x0, y0), (x1, y0), (x1, y1), (x0, y1)],
                               "z0": z0, "z1": z1, "sign": 1}
                else:
                    raise NotImplementedError(t["kind"])
        for term in iter_extrudes(geom_spec):
            poly = [(_f(x), _f(y)) for x, y in term["poly"]]
            sign = term.get("sign", 1); z0, z1 = _f(term["z0"]), _f(term["z1"])
            pts = []
            for i in range(len(poly)):
                q0, q1 = poly[i], poly[(i + 1) % len(poly)]
                f0 = a * q0[0] + b * q0[1] - c; f1 = a * q1[0] + b * q1[1] - c
                if (f0 < 0 < f1) or (f0 > 0 > f1):
                    t = f0 / (f0 - f1)
                    pts.append((q0[0] + t * (q1[0] - q0[0]), q0[1] + t * (q1[1] - q0[1])))
            pts.sort(key=lambda q: q[0] * tx + q[1] * ty)
            length = 0.0
            for i in range(0, len(pts) - 1, 2):
                dx = float(pts[i + 1][0] - pts[i][0]); dy = float(pts[i + 1][1] - pts[i][1])
                length += math.hypot(dx, dy)
            total += sign * Fraction(length).limit_denominator(10 ** 12) * (z1 - z0)
    return float(2 * total)


def exact_oracle_for_case(geom_spec, plane_spec, density, mode="physical"):
    """geom_spec: list of {'kind':'extrude','poly':..., 'z0':..,'z1':.., 'sign': +1/-1} or 'hollow' etc."""
    # Determine plane type z-horizontal or XY vertical; all new oracle cases are axis/vertical.
    p = plane_spec["point_m"]; n = plane_spec["normal"]
    nl = math.sqrt(sum(float(x) ** 2 for x in n))
    nf = [float(x) / nl for x in n]
    nx, ny, nz = nf
    if abs(nz) > 1e-12 and (abs(nx) > 1e-12 or abs(ny) > 1e-12):
        raise NotImplementedError("oblique oracle handled separately")
    # Vertical plane: line a*x+b*y = c, where point on plane gives c = nx*px+ny*py
    a = _f(nx if False else n[0]) / _f(1)
    # For exact rational input plane entries, use Fraction(n[0])/|n| would be irrational if normal not normalized rational; corpus planes use axis unit normals or rational normal? For vertical planes normal is axis unit or maybe (1,1,0) etc; use raw plane normal normalized only if unit? We'll use plane normal as Fraction exact and line using raw nx,ny,nz: if nz=0, line n_x*x+n_y*y = n_x*px+n_y*py; side A dot(N,x-P)<=0. Avoid normalization irrational; Manifold normalizes; sign same. So require plane_spec["normal"] rational and nz==0 or horizontal.
    orig_nz = n[2]
    if orig_nz == 0:
        a = _f(n[0]); b = _f(n[1]); c = a * _f(p[0]) + b * _f(p[1])
        sideA_terms = []; sideB_terms = []
        pieceA = []; pieceB = []
        for term in geom_spec:
            if term["kind"] == "extrude":
                neg_polys, pos_polys = poly_line_split(term["poly"], a, b, c)
                sign = term.get("sign", 1)
                z0, z1 = term["z0"], term["z1"]
                for poly in neg_polys:
                    v, f, q = extrusion_moments_origin(poly, z0, z1)
                    sideA_terms.append((v * sign, [x * sign for x in f], [[q[i][j] * sign for j in range(3)] for i in range(3)]))
                    pieceA.append(poly)
                for poly in pos_polys:
                    v, f, q = extrusion_moments_origin(poly, z0, z1)
                    sideB_terms.append((v * sign, [x * sign for x in f], [[q[i][j] * sign for j in range(3)] for i in range(3)]))
                    pieceB.append(poly)
            elif term["kind"] == "boxes":
                # axis-aligned boxes sum; vertical cut axis-aligned line maybe arbitrary; fall back polygon split per box rect
                for box in term["boxes"]:
                    x0, x1, y0, y1, z0, z1 = box
                    poly = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
                    neg, pos = poly_line_split(poly, a, b, c)
                    for pp in neg:
                        v, f, q = extrusion_moments_origin(pp, z0, z1)
                        sideA_terms.append((v, f, q)); pieceA.append(pp)
                    for pp in pos:
                        v, f, q = extrusion_moments_origin(pp, z0, z1)
                        sideB_terms.append((v, f, q)); pieceB.append(pp)
            else:
                raise NotImplementedError(term["kind"])
        VA, fA, QA = combine_moment_terms(sideA_terms)
        VB, fB, QB = combine_moment_terms(sideB_terms)
        # component counts: number of polygons after splitting (for boxes, roughly counts; may need dedup connectivity; our analytic cases use extrude mostly)
        return {
            "side_A": moments_to_physical(VA, fA, QA, density) | {"component_count": len(pieceA)},
            "side_B": moments_to_physical(VB, fB, QB, density) | {"component_count": len(pieceB)},
            "parent_volume_m3": float(VA + VB),
            "new_surface_area_m2": exact_section_area(geom_spec, plane_spec),
            "density": float(density),
        }
    else:
        # horizontal plane n=(0,0,nz): side A condition nz*(z-pz)<=0
        zcut = _f(p[2]); nz_sign = 1 if float(n[2]) > 0 else -1
        # side A: z<=zcut if nz_sign>0 else z>=zcut; compute by clipping z ranges
        def clip_z(z0, z1, low_cut):
            # returns z interval for side A/B
            if nz_sign > 0:
                A = (z0, min(z1, zcut)); B = (max(z0, zcut), z1)
            else:
                A = (max(z0, zcut), z1); B = (z0, min(z1, zcut))
            return A, B
        sideA_terms = []; sideB_terms = []; pieceA = []; pieceB = []
        for term in geom_spec:
            if term["kind"] == "extrude":
                sign = term.get("sign", 1)
                Aint, Bint = clip_z(_f(term["z0"]), _f(term["z1"]), zcut)
                for interval, terms, pieces in ((Aint, sideA_terms, pieceA), (Bint, sideB_terms, pieceB)):
                    if interval[1] > interval[0]:
                        v, f, q = extrusion_moments_origin(term["poly"], interval[0], interval[1])
                        terms.append((v * sign, [x * sign for x in f], [[q[i][j] * sign for j in range(3)] for i in range(3)]))
                        pieces.append(term["poly"])
            else:
                raise NotImplementedError(term["kind"])
        VA, fA, QA = combine_moment_terms(sideA_terms)
        VB, fB, QB = combine_moment_terms(sideB_terms)
        return {
            "side_A": moments_to_physical(VA, fA, QA, density) | {"component_count": len(pieceA)},
            "side_B": moments_to_physical(VB, fB, QB, density) | {"component_count": len(pieceB)},
            "parent_volume_m3": float(VA + VB),
            "new_surface_area_m2": exact_section_area(geom_spec, plane_spec),
            "density": float(density),
        }


def exact_oracle_oblique_l_prism(density):
    """Independent exact oracle for L prism cut by plane x+y+z=3/2 (side A sum<=3/2, B >=3/2)."""
    # L prism = box1 [0,1]x[0,3]x[0,2] + box2 [1,3]x[0,1]x[0,2] (shared face x=1,y in[0,1])
    from spf.matter_separation import make_box
    b1 = make_box(0, 1, 0, 3, 0, 2); b2 = make_box(1, 3, 0, 1, 0, 2)
    n = [1, 1, 1]; off = Fraction(3, 2)
    VA = Fraction(0); fA = [Fraction(0)] * 3; QA = [[Fraction(0)] * 3 for _ in range(3)]; capA = 0.0
    VB = Fraction(0); fB = [Fraction(0)] * 3; QB = [[Fraction(0)] * 3 for _ in range(3)]; capB = 0.0
    for b in (b1, b2):
        verts = [tuple(_f(c) for c in v) for v in b["vertices_m"]]
        faces = [tuple(f) for f in b["faces"]]
        # side A <=0 d=sum-off; clip by normal n offset off
        V, first, Q, cap = _clip_convex_poly_fraction(verts, faces, n, off)
        VA += V; fA = [fA[k] + first[k] for k in range(3)]
        QA = [[QA[i][j] + Q[i][j] for j in range(3)] for i in range(3)]; capA += cap
        # side B >=0 => clip by -n offset -off
        V2, f2, Q2, cap2 = _clip_convex_poly_fraction(verts, faces, [-1, -1, -1], -off)
        VB += V2; fB = [fB[k] + f2[k] for k in range(3)]
        QB = [[QB[i][j] + Q2[i][j] for j in range(3)] for i in range(3)]; capB += cap2
    return {
        "side_A": moments_to_physical(VA, fA, QA, density) | {"component_count": 1},
        "side_B": moments_to_physical(VB, fB, QB, density) | {"component_count": 1},
        "parent_volume_m3": float(VA + VB),
        "new_surface_area_m2": float(capA + capB),
        "density": float(density),
    }


def make_request(op_id, mesh, plane_point, plane_normal, state, mode_context="homogeneous", extra=None):
    req = {"schema_version": "1.0", "operation_id": op_id, "version": "1.0", "units": "SI",
           "coordinate_system": "SPF_WORLD", "coordinate_system_version": "v1",
           "geometry": mesh, "plane": {"point_m": list(plane_point), "normal": list(plane_normal)},
           "state": {"homogeneous": copy.deepcopy(state)}}
    if extra:
        req.update(copy.deepcopy(extra))
    return req


def main() -> int:
    rng = random.Random(SEED)
    cases = []
    def add(case_id, family, mode, request, expected, oracle_kind="exact", metamorphic_group=None):
        cases.append({"case_id": case_id, "family": family, "mode": mode, "input": request,
                      "expected": expected, "oracle_kind": oracle_kind,
                      "metamorphic_group": metamorphic_group})

    # Shape polygons (CCW) with rational integer coordinates
    L_poly = [(0, 0), (3, 0), (3, 1), (1, 1), (1, 3), (0, 3)]
    U_poly = [(0, 0), (3, 0), (3, 2), (2, 2), (2, 1), (1, 1), (1, 2), (0, 2)]
    step_poly = [(0, 0), (3, 0), (3, 1), (2, 1), (2, 2), (1, 2), (1, 3), (0, 3)]
    comb_poly = [(0, 0), (5, 0), (5, 2), (4, 2), (4, 1), (3, 1), (3, 2), (2, 2), (2, 1), (1, 1), (1, 2), (0, 2)]
    plus_poly = [(1, 0), (2, 0), (2, 1), (3, 1), (3, 2), (2, 2), (2, 3), (1, 3), (1, 2), (0, 2), (0, 1), (1, 1)]

    def state_for(name="water"):
        return WATER if name == "water" else COPPER

    def add_extruded_analytic(cid, poly, z0, z1, plane_pt, plane_n, state=None, translate=(0,0,0), scale=1, rot90=0):
        mesh = transform_mesh(make_extruded_polygon(poly, z0, z1), translate, scale, rot90)
        validate_general_mesh(mesh)
        # transform plane point/normal by same rigid/scale/rot90 transform
        def tr_pt(p):
            x, y = p[0], p[1]
            for _ in range(rot90 % 4): x, y = -y, x
            return [x * scale + translate[0], y * scale + translate[1], p[2] * scale + translate[2]]
        def tr_n(n):
            x, y = n[0], n[1]
            for _ in range(rot90 % 4): x, y = -y, x
            return [x, y, n[2]]
        # transform oracle geometry terms: transform polygon points and z0/z1; easier oracle via transformed polygon & plane transformed back?
        # For exact oracle, compute in original coordinates then transform moments if rigid/scale; use helper transform oracle.
        st = copy.deepcopy(state or WATER)
        # Build request in transformed coords; oracle in original coords with transformed expectations via rigid transform.
        pt = tr_pt(plane_pt); pn = tr_n(plane_n)
        req = make_request(cid, mesh, pt, pn, st)
        # oracle: transform inverse plane? Instead transform mesh input back? All transforms are integer scale/rot/translate; apply exact moments transform.
        # Compute oracle in original polygon/plane by inverse transforming plane point/normal to base frame.
        def inv_pt(p):
            x, y = (p[0] - translate[0]) / scale, (p[1] - translate[1]) / scale
            for _ in range((4 - rot90 % 4) % 4): x, y = -y, x
            return [x, y, (p[2] - translate[2]) / scale]
        def inv_n(n):
            x, y = n[0], n[1]
            for _ in range((4 - rot90 % 4) % 4): x, y = -y, x
            return [x, y, n[2]]
        invp = inv_pt(pt); invn = inv_n(pn)
        exp = exact_oracle_for_case([{"kind": "extrude", "poly": [(Fraction(str(x)), Fraction(str(y))) for x, y in poly], "z0": Fraction(str(z0)), "z1": Fraction(str(z1))}],
                                    {"point_m": invp, "normal": invn}, st["density_kg_m3"])
        # transform oracle physical outputs to world frame
        def tr_vec(v): return tr_pt(v)
        # apply transform to COM/P? COM transform direct; inertia tensor for scale/rot90 (no reflection) transforms R diag scale? For uniform scale s inertia scales s^5; rotation 90 integer swaps; here scale s and rot90 orientation-preserving.
        # compute exact inertia transform for rot90/scale
        R = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
        for _ in range(rot90 % 4):
            R = [[0, -1, 0], [1, 0, 0], [0, 0, 1]] if False else R
        # construct integer rotation matrix explicitly
        c, s_ = 1, 0
        if rot90 % 4 == 1: R = [[0, -1, 0], [1, 0, 0], [0, 0, 1]]
        elif rot90 % 4 == 2: R = [[-1, 0, 0], [0, -1, 0], [0, 0, 1]]
        elif rot90 % 4 == 3: R = [[0, 1, 0], [-1, 0, 0], [0, 0, 1]]
        else: R = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
        for side in ("side_A", "side_B"):
            e = exp[side]
            e["center_of_mass_m"] = [float(x) for x in tr_pt(e["center_of_mass_m"])]
            e["volume_m3"] *= scale ** 3
            e["mass_kg"] = e["mass_kg"] * (scale ** 3)
            I = e["inertia_tensor_com_kg_m2"]
            # rotate I: R I R^T * scale^5
            IR = [[sum(R[i][a] * I[a][b] * R[j][b] for a in range(3) for b in range(3)) * (scale ** 5) for j in range(3)] for i in range(3)]
            e["inertia_tensor_com_kg_m2"] = IR
        exp["parent_volume_m3"] *= scale ** 3
        if "new_surface_area_m2" in exp:
            exp["new_surface_area_m2"] *= scale ** 2
        exp["density"] = st["density_kg_m3"]
        add(cid, "analytic_valid", "physical", req, exp, "exact_fraction_extrusion")

    # 1-3 L prism vertical/horizontal
    add_extruded_analytic("analytic_L_vertical_x", L_poly, 0, 2, [1.5, 0, 0], [1, 0, 0])
    add_extruded_analytic("analytic_L_vertical_y", L_poly, 0, 2, [0, 0.5, 0], [0, 1, 0])
    add_extruded_analytic("analytic_L_horizontal_z", L_poly, 0, 2, [0, 0, 0.75], [0, 0, 1])
    # 4 L prism oblique exact box-decomposition oracle (plane x+y+z=1.5)
    L_mesh = make_extruded_polygon(L_poly, 0, 2); validate_general_mesh(L_mesh)
    L_obl = exact_oracle_oblique_l_prism(WATER["density_kg_m3"])
    # section cap area compare uses new_surface_area_m2 = capA+capB? Our oracle capA+capB sum over both sides gives 2*section area = new surface area (area children - parent area) yes.
    add("analytic_L_oblique_plane", "analytic_valid", "physical",
        make_request("analytic_L_oblique_plane", L_mesh, [0.5, 0.5, 0.5], [1, 1, 1], WATER), L_obl, "exact_fraction_convex_box_clip")
    # 5 U vertical y=1.25 -> 2 fragments side B (legs)
    add_extruded_analytic("analytic_U_vertical_y_two_fragments", U_poly, 0, 1.5, [0, 1.25, 0], [0, 1, 0])
    # 6 U vertical x=1.5 -> 1 each
    add_extruded_analytic("analytic_U_vertical_x", U_poly, 0, 1.5, [1.5, 0, 0], [1, 0, 0])
    # 7 U horizontal z=0.5
    add_extruded_analytic("analytic_U_horizontal_z", U_poly, 0, 1.5, [0, 0, 0.5], [0, 0, 1])
    # 8-10 frame/annulus outer 3x3 minus inner 1x1; oracle outer box minus inner box via signed extrude terms
    frame_mesh = make_frame_prism(); validate_general_mesh(frame_mesh)
    def frame_oracle(plane_pt, plane_n, state):
        terms = [
            {"kind": "extrude", "poly": [(0,0),(3,0),(3,3),(0,3)], "z0": 0, "z1": 1, "sign": 1},
            {"kind": "extrude", "poly": [(1,1),(2,1),(2,2),(1,2)], "z0": 0, "z1": 1, "sign": -1},
        ]
        exp = exact_oracle_for_case(terms, {"point_m": plane_pt, "normal": plane_n}, state["density_kg_m3"])
        exp["side_A"]["component_count"] = 1 if exp["side_A"]["volume_m3"] > 1e-12 else 0
        exp["side_B"]["component_count"] = 1 if exp["side_B"]["volume_m3"] > 1e-12 else 0
        exp["parent_volume_m3"] = 8.0
        return exp
    add("analytic_frame_vertical_x", "analytic_valid", "physical",
        make_request("analytic_frame_vertical_x", frame_mesh, [1.5, 0, 0], [1, 0, 0], WATER), frame_oracle([1.5, 0, 0], [1, 0, 0], WATER), "exact_fraction_outer_minus_inner")
    add("analytic_frame_vertical_y", "analytic_valid", "physical",
        make_request("analytic_frame_vertical_y", frame_mesh, [0, 1.5, 0], [0, 1, 0], WATER), frame_oracle([0, 1.5, 0], [0, 1, 0], WATER), "exact_fraction_outer_minus_inner")
    add("analytic_frame_horizontal_z", "analytic_valid", "physical",
        make_request("analytic_frame_horizontal_z", frame_mesh, [0, 0, 0.5], [0, 0, 1], WATER), frame_oracle([0, 0, 0.5], [0, 0, 1], WATER), "exact_fraction_outer_minus_inner")
    # 11 hollow box cavity outer 3x3x3 minus inner 1x1x1; exact via signed extrude outer/inner full boxes split by plane
    hollow_mesh = make_hollow_box(); validate_general_mesh(hollow_mesh)
    def hollow_oracle(plane_pt, plane_n, state):
        terms = [
            {"kind": "extrude", "poly": [(0,0),(3,0),(3,3),(0,3)], "z0": 0, "z1": 3, "sign": 1},
            {"kind": "extrude", "poly": [(1,1),(2,1),(2,2),(1,2)], "z0": 1, "z1": 2, "sign": -1},
        ]
        exp = exact_oracle_for_case(terms, {"point_m": plane_pt, "normal": plane_n}, state["density_kg_m3"])
        exp["side_A"]["component_count"] = 1 if exp["side_A"]["volume_m3"] > 1e-12 else 0
        exp["side_B"]["component_count"] = 1 if exp["side_B"]["volume_m3"] > 1e-12 else 0
        exp["parent_volume_m3"] = 26.0
        return exp
    add("analytic_hollow_box_cavity_vertical", "analytic_valid", "physical",
        make_request("analytic_hollow_box_cavity_vertical", hollow_mesh, [1.5, 0, 0], [1, 0, 0], WATER),
        hollow_oracle([1.5, 0, 0], [1, 0, 0], WATER), "exact_fraction_outer_minus_inner")
    # 12 two disjoint cubes cut together (plane outside between them) and 13 two disjoint L prisms cut into both
    from spf.matter_separation import make_box
    two_cubes = combine_meshes([make_box(0,1,0,1,0,1), make_box(2,3,0,1,0,1)])
    validate_general_mesh(two_cubes)
    exp_two_cubes = exact_oracle_for_case([{"kind": "boxes", "boxes": [(0,1,0,1,0,1),(2,3,0,1,0,1)]}], {"point_m": [1.5,0,0], "normal": [1,0,0]}, WATER["density_kg_m3"])
    # boxes poly split gives pieces count; each cube uncut gives 1 per side => 1 component each side (side A cube1, side B cube2)
    exp_two_cubes["side_A"]["component_count"] = 1; exp_two_cubes["side_B"]["component_count"] = 1
    add("analytic_two_disjoint_cubes", "analytic_valid", "physical",
        make_request("analytic_two_disjoint_cubes", two_cubes, [1.5, 0, 0], [1, 0, 0], WATER), exp_two_cubes, "exact_fraction_boxes")
    L2 = transform_mesh(make_extruded_polygon(L_poly, 0, 2), translate=(5, 0, 0))
    two_L = combine_meshes([make_extruded_polygon(L_poly, 0, 2), L2]); validate_general_mesh(two_L)
    exp_two_L = exact_oracle_for_case([
        {"kind": "extrude", "poly": [(Fraction(x), Fraction(y)) for x, y in L_poly], "z0": 0, "z1": 2},
        {"kind": "extrude", "poly": [(Fraction(x) + 5, Fraction(y)) for x, y in L_poly], "z0": 0, "z1": 2},
    ], {"point_m": [1.5, 0, 0], "normal": [1, 0, 0]}, WATER["density_kg_m3"])
    exp_two_L["side_A"]["component_count"] = 1; exp_two_L["side_B"]["component_count"] = 2
    add("analytic_two_disjoint_L_prisms", "analytic_valid", "physical",
        make_request("analytic_two_disjoint_L_prisms", two_L, [1.5, 0, 0], [1, 0, 0], WATER), exp_two_L, "exact_fraction_extrusion")
    # 14 step and comb (one case each plus translated scaled already? we have 13 now including L oblique; add step and comb -> 15? count)
    add_extruded_analytic("analytic_step_vertical", step_poly, 0, 1, [1.5, 0, 0], [1, 0, 0], COPPER)
    add_extruded_analytic("analytic_comb_vertical", comb_poly, 0, 1, [2.5, 0, 0], [1, 0, 0], WATER)
    add_extruded_analytic("analytic_L_translated_scaled", L_poly, 0, 2, [1.5, 0, 0], [1, 0, 0], WATER, translate=(2, -1, 0), scale=2, rot90=1)

    # Boundary / invalid cases (16+ planned, exact expected outcome/refusal code).
    def boundary_case(cid, req, mode, expected_status, expected_code=None, family="boundary_invalid", oracle="typed_refusal"):
        add(cid, family, mode, req, {"status": expected_status, "refusal_code": expected_code}, oracle)

    cube_mesh = make_box(0,1,0,1,0,1)
    L_mesh_small = make_extruded_polygon(L_poly, 0, 1)
    L_snap = make_request("b", L_mesh_small, [0.5, 0.5, 0.5], [1, 0, 0], WATER)
    # plane through vertex/edge/face/outside/tangent => NO_OP
    boundary_case("boundary_plane_through_vertex", make_request("boundary_plane_through_vertex", L_mesh_small, [0, 0, 0], [1, 1, 0], WATER), "geometry", "NO_OP_PLANE_OUTSIDE_OR_TANGENT", None)
    boundary_case("boundary_plane_through_face", make_request("boundary_plane_through_face", L_mesh_small, [0, 0, 0], [1, 0, 0], WATER), "geometry", "NO_OP_PLANE_OUTSIDE_OR_TANGENT", None)
    boundary_case("boundary_plane_outside", make_request("boundary_plane_outside", L_mesh_small, [10, 0, 0], [1, 0, 0], WATER), "geometry", "NO_OP_PLANE_OUTSIDE_OR_TANGENT", None)
    boundary_case("boundary_plane_tangent", make_request("boundary_plane_tangent", cube_mesh, [1, 0, 0], [1, 0, 0], WATER), "geometry", "NO_OP_PLANE_OUTSIDE_OR_TANGENT", None)
    boundary_case("boundary_plane_within_tol", make_request("boundary_plane_within_tol", cube_mesh, [1 - 5e-13, 0, 0], [1, 0, 0], WATER), "geometry", "NO_OP_PLANE_OUTSIDE_OR_TANGENT", None)
    # near-coplanar 1e-10 extreme thin refusal
    boundary_case("boundary_near_coplanar_thin", make_request("boundary_near_coplanar_thin", L_mesh_small, [1e-10, 0, 0], [1, 0, 0], WATER), "geometry", "REFUSED_THIN_PART", "REFUSED_THIN_PART")
    # thin valid 1e-6 exact oracle
    req_thin = make_request("boundary_thin_valid_1e-6", L_mesh_small, [1e-6, 0, 0], [1, 0, 0], WATER)
    exp_thin = exact_oracle_for_case([{"kind": "extrude", "poly": [(Fraction(x), Fraction(y)) for x, y in L_poly], "z0": 0, "z1": 1}],
                                     {"point_m": [1e-6, 0, 0], "normal": [1, 0, 0]}, WATER["density_kg_m3"])
    add("boundary_thin_valid_1e-6", "boundary_invalid", "physical", req_thin, exp_thin, "exact_fraction_extrusion")
    # invalid meshes
    open_mesh = copy.deepcopy(cube_mesh); open_mesh["faces"] = open_mesh["faces"][:-1]
    boundary_case("boundary_open_mesh", make_request("boundary_open_mesh", open_mesh, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_OPEN_OR_NONMANIFOLD_MESH", "REFUSED_OPEN_OR_NONMANIFOLD_MESH")
    nonmanifold = copy.deepcopy(cube_mesh); nonmanifold["faces"].append([0, 1, 2])
    # extra face shares edges causing edge count >2; remove duplicate face check may catch duplicate first? face [0,1,2] not in cube maybe; check directed edges -> nonmanifold
    boundary_case("boundary_nonmanifold_edge", make_request("boundary_nonmanifold_edge", nonmanifold, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_OPEN_OR_NONMANIFOLD_MESH", "REFUSED_OPEN_OR_NONMANIFOLD_MESH")
    flipped = copy.deepcopy(cube_mesh); flipped["faces"][0] = [flipped["faces"][0][0], flipped["faces"][0][2], flipped["faces"][0][1]]
    boundary_case("boundary_inconsistent_winding", make_request("boundary_inconsistent_winding", flipped, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_INCONSISTENT_ORIENTATION", "REFUSED_INCONSISTENT_ORIENTATION")
    dup_face = copy.deepcopy(cube_mesh); dup_face["faces"].append(list(dup_face["faces"][0]))
    boundary_case("boundary_duplicate_face", make_request("boundary_duplicate_face", dup_face, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_DUPLICATE_FACE_OR_VERTEX", "REFUSED_DUPLICATE_FACE_OR_VERTEX")
    deg_face = copy.deepcopy(cube_mesh)
    # find actual edge endpoints differing only in x and insert midpoint -> zero-area triangle
    ei, ej = 0, 1
    for i in range(len(cube_mesh["vertices_m"])):
        for j in range(i + 1, len(cube_mesh["vertices_m"])):
            vi, vj = cube_mesh["vertices_m"][i], cube_mesh["vertices_m"][j]
            if vi[1] == vj[1] and vi[2] == vj[2] and vi[0] != vj[0]:
                ei, ej = i, j; break
        if ei != 0 or ej != 1: break
    mid = [(cube_mesh["vertices_m"][ei][k] + cube_mesh["vertices_m"][ej][k]) / 2 for k in range(3)]
    deg_face["vertices_m"].append(mid)
    deg_face["faces"].append([ei, ej, len(deg_face["vertices_m"]) - 1])
    boundary_case("boundary_degenerate_face", make_request("boundary_degenerate_face", deg_face, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_DEGENERATE_FACE", "REFUSED_DEGENERATE_FACE")
    self_int = combine_meshes([make_box(0,1,0,1,0,1), make_box(0.5,1.5,0.5,1.5,0.5,1.5)])
    boundary_case("boundary_self_intersecting", make_request("boundary_self_intersecting", self_int, [0.75,0,0], [1,0,0], WATER), "geometry", "REFUSED_SELF_INTERSECTION", "REFUSED_SELF_INTERSECTION")
    empty = {"vertices_m": [], "faces": []}
    boundary_case("boundary_empty_mesh", make_request("boundary_empty_mesh", empty, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_EMPTY_MESH", "REFUSED_EMPTY_MESH")
    # excessive vertices/triangles
    too_many = copy.deepcopy(cube_mesh); too_many["vertices_m"] = too_many["vertices_m"] + [[0.0,0.0,0.0]]*(2001-8)
    boundary_case("boundary_excessive_vertices", make_request("boundary_excessive_vertices", too_many, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_INPUT_BUDGET_EXCEEDED", "REFUSED_INPUT_BUDGET_EXCEEDED")
    too_many_f = copy.deepcopy(cube_mesh); too_many_f["faces"] = (too_many_f["faces"]*400)[:4001]
    boundary_case("boundary_excessive_triangles", make_request("boundary_excessive_triangles", too_many_f, [0.5,0,0], [1,0,0], WATER), "geometry", "REFUSED_INPUT_BUDGET_EXCEEDED", "REFUSED_INPUT_BUDGET_EXCEEDED")
    # nonfinite injection marker on coordinate
    nf_req = make_request("boundary_nonfinite_nan", cube_mesh, [0.5,0,0], [1,0,0], WATER)
    nf_req["nonfinite_injection"] = {"path": "geometry.vertices_m.0.0", "value": "NaN"}
    boundary_case("boundary_nonfinite_nan", nf_req, "geometry", "REFUSED_NONFINITE_INPUT", "REFUSED_NONFINITE_INPUT")
    nf_inf = make_request("boundary_nonfinite_inf", cube_mesh, [0.5,0,0], [1,0,0], WATER)
    nf_inf["nonfinite_injection"] = {"path": "geometry.vertices_m.1.1", "value": "Infinity"}
    boundary_case("boundary_nonfinite_inf", nf_inf, "geometry", "REFUSED_NONFINITE_INPUT", "REFUSED_NONFINITE_INPUT")
    # unsupported heterogeneous non-convex physical request (L prism with regions)
    het_req = make_request("boundary_hetero_nonconvex_physical", L_mesh_small, [0.5,0,0], [1,0,0], WATER)
    het_req["state"] = {"regions": [{"id": "r1", "geometry": cube_mesh, "state": copy.deepcopy(WATER)},
                                    {"id": "r2", "geometry": make_box(1,3,1,3,0,1), "state": copy.deepcopy(COPPER)}]}
    boundary_case("boundary_hetero_nonconvex_physical", het_req, "physical", "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN", "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN")
    # region coverage gap/overlap on convex parent (geometry mode)
    gap_req = make_request("boundary_region_gap", cube_mesh, [0.5,0,0], [1,0,0], WATER)
    gap_req["state"] = {"regions": [
        {"id": "a", "geometry": make_box(0,0.4,0,1,0,1), "state": copy.deepcopy(WATER)},
        {"id": "b", "geometry": make_box(0.6,1,0,1,0,1), "state": copy.deepcopy(COPPER)}]}
    # note convex cube parent region validation uses reference _normalize_snapshot which requires known catalog; Water/Copper yes
    boundary_case("boundary_region_gap_convex", gap_req, "geometry", "REFUSED_REGION_COVERAGE_GAP_OR_OVERLAP", "REFUSED_REGION_COVERAGE_GAP_OR_OVERLAP")
    # geometry-only heterogeneous nonconvex request allowed (tested in harness as positive geometry-only variant with expected exact geometry)
    het_geom_req = make_request("boundary_hetero_nonconvex_geometry_only", L_mesh_small, [0.5,0,0], [1,0,0], WATER)
    het_geom_req["state"] = copy.deepcopy(het_req["state"])
    exp_het_geom = exact_oracle_for_case([{"kind": "extrude", "poly": [(Fraction(x), Fraction(y)) for x, y in L_poly], "z0": 0, "z1": 1}],
                                         {"point_m": [0.5,0,0], "normal": [1,0,0]}, WATER["density_kg_m3"])
    add("boundary_hetero_nonconvex_geometry_only", "boundary_invalid", "geometry", het_geom_req, exp_het_geom, "exact_fraction_extrusion")
    # geometry-only general mesh with homogeneous state also tested by analytic valid physical/geometry; good.

    # Seeded valid corpus (35) + seeded metamorphic/malformed (10) = 45 fixed seed.
    shape_makers = [
        lambda r: L_poly,
        lambda r: U_poly,
        lambda r: step_poly,
        lambda r: comb_poly,
        lambda r: plus_poly,
        lambda r: [(0,0),(4,0),(4,1),(3,1),(3,2),(2,2),(2,1),(1,1),(1,3),(0,3)],
    ]
    seeded_valid = 0
    for i in range(35):
        base = shape_makers[i % len(shape_makers)](rng)
        # ensure integer simple polygon; scale dims optionally by integer 1/2? keep integer 1..3 scaling for exact rational
        sc = rng.choice([1, 1, 2])
        poly = [(Fraction(x) * sc, Fraction(y) * sc) for x, y in base]
        z0 = rng.choice([0, 1]); z1 = z0 + rng.choice([1, 2, 3])
        st = copy.deepcopy(WATER if i % 2 == 0 else COPPER)
        # random cut: half vertical arbitrary rational line (px,py rational based on line normal axis/45) or horizontal z
        use_z = (i % 5 == 4)
        mesh = make_extruded_polygon(poly, z0, z1)
        if use_z:
            zcut = Fraction(z0) + Fraction(z1 - z0) * Fraction(rng.randint(1, 3), 4)
            plane_pt = [0, 0, float(zcut)]; plane_n = [0, 0, rng.choice([1, -1])]
            terms = [{"kind": "extrude", "poly": poly, "z0": Fraction(z0), "z1": Fraction(z1)}]
        else:
            # vertical line: axis x/y or 45deg integer normal (1,1) with rational offset not through vertex
            mode_line = rng.choice(["x", "y", "diag"])
            xs = [p[0] for p in poly]; ys = [p[1] for p in poly]
            if mode_line == "x":
                lo, hi = min(xs), max(xs); c = lo + (hi - lo) * Fraction(rng.randint(1, 4), 5)
                step = Fraction(1, 11)
                while any(p[0] == c for p in poly):
                    c = c + step if c + step < hi else c - step
                plane_n = [rng.choice([1, -1]), 0, 0]; plane_pt = [float(c), 0, 0]
            elif mode_line == "y":
                lo, hi = min(ys), max(ys); c = lo + (hi - lo) * Fraction(rng.randint(1, 4), 5)
                step = Fraction(1, 11)
                while any(p[1] == c for p in poly):
                    c = c + step if c + step < hi else c - step
                plane_n = [0, rng.choice([1, -1]), 0]; plane_pt = [0, float(c), 0]
            else:
                sums = [p[0] + p[1] for p in poly]
                lo, hi = min(sums), max(sums)
                c = lo + (hi - lo) * Fraction(rng.randint(1, 4), 5)
                step = Fraction(1, 13)
                while any(p[0] + p[1] == c for p in poly):
                    c = c + step if c + step < hi else c - step
                plane_n = [1, 1, 0]
                plane_pt = [float(c), 0, 0]
            terms = [{"kind": "extrude", "poly": poly, "z0": Fraction(z0), "z1": Fraction(z1)}]
        validate_general_mesh(mesh)
        # metamorphic variants for subset
        group = None
        base_pt = list(plane_pt); base_n = list(plane_n)
        if i % 7 == 0:
            translate = (rng.randint(-3, 3), rng.randint(-3, 3), rng.randint(-2, 2)); group = f"seed_meta_{i//7}"
            mesh = transform_mesh(mesh, translate=translate)
            plane_pt = [base_pt[0] + translate[0], base_pt[1] + translate[1], base_pt[2] + translate[2]]
            plane_n = list(base_n)
            terms = [{"kind": "extrude", "poly": [(p[0] + translate[0], p[1] + translate[1]) for p in t["poly"]],
                      "z0": t["z0"] + translate[2], "z1": t["z1"] + translate[2]} for t in terms]
            exp = exact_oracle_for_case(terms, {"point_m": plane_pt, "normal": plane_n}, st["density_kg_m3"])
        elif i % 7 == 1:
            scale = rng.choice([1, 2]); rot90 = rng.choice([0, 1, 2, 3]); group = f"seed_meta_{i//7}"
            R = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
            if rot90 % 4 == 1: R = [[0, -1, 0], [1, 0, 0], [0, 0, 1]]
            elif rot90 % 4 == 2: R = [[-1, 0, 0], [0, -1, 0], [0, 0, 1]]
            elif rot90 % 4 == 3: R = [[0, 1, 0], [-1, 0, 0], [0, 0, 1]]
            def tp(p):
                x, y, z = p[0] * scale, p[1] * scale, p[2] * scale
                return [R[0][0] * x + R[0][1] * y, R[1][0] * x + R[1][1] * y, z]
            def tn(n):
                return [R[0][0] * n[0] + R[0][1] * n[1], R[1][0] * n[0] + R[1][1] * n[1], n[2]]
            exp = exact_oracle_for_case(terms, {"point_m": base_pt, "normal": base_n}, st["density_kg_m3"])
            for side in ("side_A", "side_B"):
                e = exp[side]
                e["center_of_mass_m"] = tp(e["center_of_mass_m"])
                e["volume_m3"] *= scale ** 3
                e["mass_kg"] *= scale ** 3
                I = e["inertia_tensor_com_kg_m2"]
                e["inertia_tensor_com_kg_m2"] = [[sum(R[i][a] * I[a][b] * R[j][b] for a in range(3) for b in range(3)) * (scale ** 5) for j in range(3)] for i in range(3)]
            exp["parent_volume_m3"] *= scale ** 3
            if "new_surface_area_m2" in exp:
                exp["new_surface_area_m2"] *= scale ** 2
            mesh = transform_mesh(mesh, scale=scale, rot90=rot90)
            plane_pt = tp(base_pt); plane_n = tn(base_n)
        else:
            if i % 7 == 2:
                group = f"seed_meta_{i//7}"
                mesh = retriangulate_face_permutation(mesh, i)
            exp = exact_oracle_for_case(terms, {"point_m": base_pt, "normal": base_n}, st["density_kg_m3"])
        exp["density"] = st["density_kg_m3"]
        cid = f"seeded_{i:02d}"
        req = make_request(cid, mesh, plane_pt, plane_n, st)
        add(cid, "seeded_valid", "physical" if i % 3 != 0 else "geometry", req, exp, "exact_fraction_extrusion", group)
        seeded_valid += 1

    # 10 seeded malformed/budget/near-degenerate cases (deterministic from seed)
    seeded_bad = 0
    for j in range(10):
        cid = f"seeded_bad_{j:02d}"
        kind = j % 5
        if kind == 0:
            req = make_request(cid, copy.deepcopy(open_mesh), [0.5,0,0], [1,0,0], WATER)
            add(cid, "seeded_boundary_invalid", "geometry", req, {"status": "REFUSED_OPEN_OR_NONMANIFOLD_MESH", "refusal_code": "REFUSED_OPEN_OR_NONMANIFOLD_MESH"}, "typed_refusal")
        elif kind == 1:
            bad = copy.deepcopy(cube_mesh); bad["vertices_m"][rng.randrange(8)][0] = "NaN"
            req = make_request(cid, bad, [0.5,0,0], [1,0,0], WATER)
            req["nonfinite_injection"] = {"path": "geometry.vertices_m.0.0", "value": "NaN"}
            add(cid, "seeded_boundary_invalid", "geometry", req, {"status": "REFUSED_NONFINITE_INPUT", "refusal_code": "REFUSED_NONFINITE_INPUT"}, "typed_refusal")
        elif kind == 2:
            req = make_request(cid, make_extruded_polygon(L_poly, 0, 1), [1e-10 * (j + 1), 0, 0], [1, 0, 0], WATER)
            add(cid, "seeded_boundary_invalid", "geometry", req, {"status": "REFUSED_THIN_PART", "refusal_code": "REFUSED_THIN_PART"}, "typed_refusal")
        elif kind == 3:
            req = make_request(cid, copy.deepcopy(cube_mesh), [0.5,0,0], [0,0,0], WATER)
            add(cid, "seeded_boundary_invalid", "geometry", req, {"status": "REFUSED_INVALID_INPUT", "refusal_code": "REFUSED_INVALID_INPUT"}, "typed_refusal")
        else:
            req = make_request(cid, copy.deepcopy(cube_mesh), [0.5,0,0], [1,0,0], WATER)
            req["kerf_m"] = 0.01
            add(cid, "seeded_boundary_invalid", "geometry", req, {"status": "REFUSED_INVALID_INPUT", "refusal_code": "REFUSED_INVALID_INPUT"}, "typed_refusal")
        seeded_bad += 1

    corpus = {
        "schema_version": "1.0", "gate": "SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1", "seed": SEED,
        "generation": "Tools/build_matter_separation_backend_corpus.py deterministic seeded before Manifold execution; no result-based filtering",
        "spec_path": "Data/Reference/matter_separation_backend_boundary_spec.json",
        "spec_sha256": hashlib.sha256(SPEC_PATH.read_bytes()).hexdigest(),
        "existing_convex_corpus": {"path": "Data/Reference/matter_separation_core_corpus.json", "sha256": "7e4cf18a4f83eb302381d2d9cfbb54588e3bbbf55855ff756d05eff0a263c495", "case_count": 176},
        "counts": {"analytic_valid": sum(1 for c in cases if c["family"] == "analytic_valid"),
                   "boundary_invalid": sum(1 for c in cases if c["family"] == "boundary_invalid"),
                   "seeded_valid": sum(1 for c in cases if c["family"] == "seeded_valid"),
                   "seeded_boundary_invalid": sum(1 for c in cases if c["family"] == "seeded_boundary_invalid")},
        "case_count": len(cases), "cases": cases,
    }
    out = json.dumps(corpus, ensure_ascii=False, indent=1, allow_nan=False) + "\n"
    CORPUS_PATH.write_text(out, encoding="utf-8", newline="\n")
    print(json.dumps({"path": str(CORPUS_PATH.relative_to(ROOT)).replace("\\", "/"),
                      "sha256": hashlib.sha256(CORPUS_PATH.read_bytes()).hexdigest(),
                      "case_count": len(cases), "counts": corpus["counts"], "size_bytes": CORPUS_PATH.stat().st_size}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
