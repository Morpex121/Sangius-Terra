"""Exact zero-kerf plane clipping of closed convex polyhedra (SI metres).

Scope: strictly closed convex polyhedra with outward-oriented polygon faces.
Every failure is fail-closed: outputs are untouched and a typed EFailure is returned.
No claim is made for non-convex, self-intersecting, open or non-manifold input.
"""
import math

EPS_SIGN = 1e-12
EPS_MERGE = 1e-10


class EFailure:
    None_ = "None"
    InvalidInput = "InvalidInput"
    NoSplit = "NoSplit"
    NoSplitDegenerate = "NoSplitDegenerate"
    OpenOutput = "OpenOutput"


class Poly:
    __slots__ = ("verts", "faces")

    def __init__(self, verts, faces):
        self.verts = [tuple(float(x) for x in v) for v in verts]
        self.faces = [list(f) for f in faces]

    def copy(self):
        return Poly(self.verts, self.faces)

    def to_dict(self):
        return {"verts": [list(v) for v in self.verts],
                "faces": [list(f) for f in self.faces]}


def vadd(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def vsub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def vmul(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def norm(a):
    return math.sqrt(dot(a, a))


def normalize(a):
    n = norm(a)
    if n == 0.0:
        return None
    return vmul(a, 1.0 / n)


def face_normal(verts, face):
    # Newell normal (robust for polygons slightly non-planar after clipping)
    nx = ny = nz = 0.0
    m = len(face)
    for i in range(m):
        a = verts[face[i]]
        b = verts[face[(i + 1) % m]]
        nx += (a[1] - b[1]) * (a[2] + b[2])
        ny += (a[2] - b[2]) * (a[0] + b[0])
        nz += (a[0] - b[0]) * (a[1] + b[1])
    return (nx, ny, nz)


def volume(poly):
    total = 0.0
    v = poly.verts
    for f in poly.faces:
        a = v[f[0]]
        for k in range(1, len(f) - 1):
            total += dot(a, cross(v[f[k]], v[f[k + 1]])) / 6.0
    return total


def centroid(poly):
    vol = 0.0
    acc = [0.0, 0.0, 0.0]
    v = poly.verts
    for f in poly.faces:
        a = v[f[0]]
        for k in range(1, len(f) - 1):
            b, c = v[f[k]], v[f[k + 1]]
            tv = dot(a, cross(b, c)) / 6.0
            vol += tv
            for d in range(3):
                acc[d] += tv * (a[d] + b[d] + c[d]) / 4.0
    return (acc[0] / vol, acc[1] / vol, acc[2] / vol), vol


def surface_area(poly):
    area = 0.0
    v = poly.verts
    for f in poly.faces:
        a = v[f[0]]
        for k in range(1, len(f) - 1):
            area += 0.5 * norm(cross(vsub(v[f[k]], a), vsub(v[f[k + 1]], a)))
    return area


def orient_outward(poly):
    """Orient all input faces outward assuming a closed polyhedron with positive volume."""
    c, _ = centroid_any(poly)
    fixed = []
    for f in poly.faces:
        n = face_normal(poly.verts, f)
        if dot(n, vsub(poly.verts[f[0]], c)) < 0.0:
            f = list(reversed(f))
        fixed.append(f)
    return Poly(poly.verts, fixed)


def centroid_any(poly):
    # mean of vertices is safe for convex polyhedra interior point
    n = len(poly.verts)
    return (sum(v[0] for v in poly.verts) / n,
            sum(v[1] for v in poly.verts) / n,
            sum(v[2] for v in poly.verts) / n), 0.0


def is_closed_oriented(poly):
    """Every directed edge (a,b) appears once and its reverse (b,a) appears once."""
    directed = {}
    for f in poly.faces:
        if len(f) < 3:
            return False, "degenerate_face"
        seen = set()
        for i in range(len(f)):
            a, b = f[i], f[(i + 1) % len(f)]
            if a == b or (a, b) in seen:
                return False, "repeated_edge"
            seen.add((a, b))
            directed[(a, b)] = directed.get((a, b), 0) + 1
    for (a, b), n in directed.items():
        if n != 1 or directed.get((b, a), 0) != 1:
            return False, "edge_pairing"
    return True, "ok"


def is_convex(poly, tol=1e-9):
    c, _ = centroid(poly)
    for f in poly.faces:
        n = normalize(face_normal(poly.verts, f))
        if n is None:
            return False
        for p in poly.verts:
            if dot(n, vsub(p, poly.verts[f[0]])) > tol:
                return False
    return True


def cube(size=1.0, center=(0.0, 0.0, 0.0)):
    h = 0.5 * size
    cx, cy, cz = center
    v = [(cx + sx * h, cy + sy * h, cz + sz * h)
         for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]
    # index = 4*ix + 2*iy + iz with ix,iy,iz in {0,1}
    faces = [
        [0, 2, 3, 1],  # -z
        [4, 5, 7, 6],  # +z
        [0, 1, 5, 4],  # -y
        [2, 6, 7, 3],  # +y
        [0, 4, 6, 2],  # -x
        [1, 3, 7, 5],  # +x
    ]
    return orient_outward(Poly(v, faces))


def tetrahedron(edge=1.0):
    s = edge
    h = s * math.sqrt(2.0 / 3.0)
    r = s / math.sqrt(3.0)
    v = [(r * math.cos(2 * math.pi * k / 3), r * math.sin(2 * math.pi * k / 3), 0.0)
         for k in range(3)]
    v.append((0.0, 0.0, h))
    faces = [[0, 1, 2], [0, 3, 1], [1, 3, 2], [2, 3, 0]]
    return orient_outward(Poly(v, faces))


def _merge_verts(points, tol=EPS_MERGE):
    inv = 1.0 / tol
    index = {}
    out = []
    remap = []
    for p in points:
        key = (round(p[0] * inv), round(p[1] * inv), round(p[2] * inv))
        if key in index:
            remap.append(index[key])
        else:
            index[key] = len(out)
            out.append(p)
            remap.append(index[key])
    return out, remap


def _basis_on_plane(n):
    a = (1.0, 0.0, 0.0) if abs(n[0]) < 0.9 else (0.0, 1.0, 0.0)
    u = normalize(cross(n, a))
    w = normalize(cross(n, u))
    return u, w


def _split_point(a, b, fa, fb):
    t = fa / (fa - fb)
    return vadd(a, vmul(vsub(b, a), t))


def clip_by_plane(poly, point, normal):
    """Return (neg, pos, failure). neg = {n.(x-point) <= 0}, pos = {>= 0}."""
    n = normalize(normal)
    if n is None or len(poly.verts) < 4 or len(poly.faces) < 4:
        return None, None, EFailure.InvalidInput
    d = dot(n, point)
    f = [dot(n, v) - d for v in poly.verts]
    scale = max(1.0, max(abs(x) for x in f))
    eps = EPS_SIGN * scale
    has_pos = any(x > eps for x in f)
    has_neg = any(x < -eps for x in f)
    if not (has_pos and has_neg):
        return None, None, EFailure.NoSplit

    def clip_side(sign):
        # sign = -1 keeps f <= eps (negative side); +1 keeps f >= -eps
        verts = []
        faces = []
        cap_pts = []
        for face in poly.faces:
            out = []
            m = len(face)
            for i in range(m):
                ia, ib = face[i], face[(i + 1) % m]
                fa, fb = f[ia], f[ib]
                a, b = poly.verts[ia], poly.verts[ib]
                ina = fa * sign >= -eps
                inb = fb * sign >= -eps
                if ina:
                    out.append(a)
                if (fa > eps and fb < -eps) or (fa < -eps and fb > eps):
                    p = _split_point(a, b, fa, fb)
                    out.append(p)
                    cap_pts.append(p)
            if len(out) >= 3:
                # remove consecutive duplicate points
                clean = []
                for p in out:
                    if not clean or norm(vsub(p, clean[-1])) > EPS_MERGE:
                        clean.append(p)
                if len(clean) > 1 and norm(vsub(clean[0], clean[-1])) <= EPS_MERGE:
                    clean.pop()
                if len(clean) >= 3:
                    faces.append(clean)
        if len(cap_pts) < 3:
            return None
        # deduplicate cap points
        uniq = []
        for p in cap_pts:
            if all(norm(vsub(p, q)) > EPS_MERGE for q in uniq):
                uniq.append(p)
        if len(uniq) < 3:
            return None
        # Add all original vertices exactly on the plane (classify zero) to cap set
        for i, fi in enumerate(f):
            if abs(fi) <= eps:
                p = poly.verts[i]
                if all(norm(vsub(p, q)) > EPS_MERGE for q in uniq):
                    uniq.append(p)
        c = tuple(sum(q[k] for q in uniq) / len(uniq) for k in range(3))
        cap_normal = vmul(n, -sign)  # neg side cap points along +n, pos side -n
        u, w = _basis_on_plane(cap_normal)
        uniq.sort(key=lambda p: math.atan2(dot(vsub(p, c), w), dot(vsub(p, c), u)))
        # remove collinear interior cap points (keep corners only)
        corners = []
        m = len(uniq)
        for i in range(m):
            p0, p1, p2 = uniq[(i - 1) % m], uniq[i], uniq[(i + 1) % m]
            cr = cross(vsub(p1, p0), vsub(p2, p1))
            if norm(cr) > 1e-12 * max(1.0, norm(vsub(p2, p0))):
                corners.append(p1)
        cap = corners if len(corners) >= 3 else uniq
        # merge all vertices: face points + cap
        all_pts = []
        for face in faces:
            all_pts.extend(face)
        all_pts.extend(cap)
        mv, remap = _merge_verts(all_pts)
        new_faces = []
        cursor = 0
        for face in faces:
            nf = []
            for k in range(len(face)):
                idx = remap[cursor + k]
                if not nf or nf[-1] != idx:
                    nf.append(idx)
            cursor += len(face)
            if len(nf) > 1 and nf[0] == nf[-1]:
                nf.pop()
            if len(nf) >= 3:
                new_faces.append(nf)
        cap_idx = []
        for k in range(len(cap)):
            idx = remap[cursor + k]
            if not cap_idx or cap_idx[-1] != idx:
                cap_idx.append(idx)
        if len(cap_idx) >= 3:
            if cap_idx[0] == cap_idx[-1]:
                cap_idx.pop()
            if len(cap_idx) >= 3:
                new_faces.append(cap_idx)
        return Poly(mv, new_faces)

    neg = clip_side(-1)
    pos = clip_side(+1)
    if neg is None or pos is None:
        return None, None, EFailure.NoSplitDegenerate
    # validate output closure and positive volume; on failure fail-closed
    for q in (neg, pos):
        cl, _ = is_closed_oriented(q)
        if not cl:
            return None, None, EFailure.OpenOutput
        if volume(q) <= 1e-12:
            return None, None, EFailure.NoSplitDegenerate
    return neg, pos, EFailure.None_


def poly_from_boxes(boxes):
    """Compound helper: separate convex parts (returns list[Poly])."""
    return [cube(size, center) for size, center in boxes]


def inertia_volume(poly):
    """Exact volume, centroid and second-moment integral about centroid (tensor 3x3)."""
    v = poly.verts
    vol = 0.0
    first = [0.0, 0.0, 0.0]
    second = [[0.0] * 3 for _ in range(3)]
    for f in poly.faces:
        a = v[f[0]]
        for k in range(1, len(f) - 1):
            b, c = v[f[k]], v[f[k + 1]]
            tv = dot(a, cross(b, c)) / 6.0
            vol += tv
            s = [a[d] + b[d] + c[d] for d in range(3)]
            for d in range(3):
                first[d] += tv * s[d] / 4.0
            for d in range(3):
                for e in range(3):
                    # int x_d x_e dV over tet(0,a,b,c):
                    # V/20 * (a_d a_e + b_d b_e + c_d c_e + s_d s_e)
                    q = (a[d] * a[e] + b[d] * b[e] + c[d] * c[e] + s[d] * s[e])
                    second[d][e] += tv * q / 20.0
    cen = [first[d] / vol for d in range(3)]
    cov = [[second[d][e] - vol * cen[d] * cen[e] for e in range(3)] for d in range(3)]
    return vol, tuple(cen), cov
