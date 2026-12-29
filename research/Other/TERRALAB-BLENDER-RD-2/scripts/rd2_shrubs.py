# TERRALAB-BLENDER-RD-2: shrub family (hazel, buckthorn, juniper).
import math, random
from mathutils import Vector, Quaternion
from rd2_common import make_material, mesh_object, add_tube, add_leaf_diamond

def _shrub_mats(prefix, bark_rgb, pal, two_sided=True):
    mats = [make_material(prefix + '_Bark', bark_rgb, 0.86, 0.18)]
    for i, rgb in enumerate(pal):
        mats.append(make_material('%s_Leaf%d' % (prefix, i), rgb, 0.62, 0.30, two_sided=two_sided))
    return mats

def add_small_leaf(verts, faces, fmats, base, direction, side, length, width,
                   mat_idx, segments=3, fold=0.10, droop=0.08, shape_pow=0.78):
    d = Vector(direction).normalized()
    s = Vector(side).normalized()
    up = s.cross(d).normalized()
    if up.z < 0:
        up = -up
    p0 = Vector(base)
    o = len(verts)
    for k in range(segments + 1):
        t = k / float(segments)
        prof = math.sin(math.pi * (0.04 + 0.96 * t) ** shape_pow)
        prof = max(0.045, prof)
        centre = p0 + d * (length * t) - up * (length * droop * t * t)
        w = width * prof
        verts.append(tuple(centre + s * (-0.5 * w) + up * (0.15 * fold * w)))
        verts.append(tuple(centre + up * (fold * w * 1.7)))
        verts.append(tuple(centre + s * (0.5 * w) + up * (0.15 * fold * w)))
    for k in range(segments):
        a = o + k * 3
        b = a + 3
        faces.extend([(a, a + 1, b + 1), (a, b + 1, b),
                      (a + 1, a + 2, b + 2), (a + 1, b + 2, b + 1)])
        fmats.extend([mat_idx] * 4)

def _branch(verts, faces, fmats, start, direction, length, r0, r1, bend,
            npts=5, sides=5, mat=0):
    start = Vector(start)
    d = Vector(direction).normalized()
    bend = Vector(bend)
    pts, rads = [], []
    for k in range(npts):
        t = k / float(npts - 1)
        pts.append(start + d * (length * t) + bend * (length * t * t))
        rads.append(r0 + (r1 - r0) * (t ** 0.72))
    add_tube(verts, faces, fmats, pts, rads, sides=sides, mat_idx=mat)
    return pts, rads

def _point_along(pts, rads, t):
    x = max(0.0, min(0.999, t)) * (len(pts) - 1)
    i = int(x)
    f = x - i
    return pts[i].lerp(pts[i + 1], f), rads[i] * (1 - f) + rads[i + 1] * f

def build_hazel(name='RD2_Shrub_Hazel', seed=501, coll=None):
    rng = random.Random(seed)
    mats = _shrub_mats('RD2_Hazel', (86, 72, 58),
                       [(66, 102, 54), (42, 72, 42), (112, 132, 70)])
    verts, faces, fmats = [], [], []
    stems, twig_specs = 6, []

    def leaves_at(pos, base_dir, count, size_mul=1.0):
        for k in range(count):
            az = rng.uniform(0, 2 * math.pi)
            dirv = (Vector(base_dir) * 0.45 + Vector((math.cos(az) * 0.6, math.sin(az) * 0.6, rng.uniform(0.0, 0.45)))).normalized()
            side = dirv.cross(Vector((0, 0, 1)))
            if side.length < 0.05:
                side = Vector((1, 0, 0))
            side.normalize()
            L = rng.uniform(0.11, 0.155) * size_mul
            W = L * rng.uniform(0.74, 0.94)
            r = rng.random()
            mi = 2 if r < 0.26 else (3 if r > 0.82 else 1)
            add_small_leaf(verts, faces, fmats, pos + dirv * rng.uniform(0.0, 0.025),
                           dirv, side, L, W, mi, segments=3, fold=0.10,
                           droop=rng.uniform(0.05, 0.16), shape_pow=0.72)

    for si in range(stems):
        az = 2.0 * math.pi * si / stems + rng.uniform(-0.3, 0.3)
        radial = Vector((math.cos(az), math.sin(az), 0))
        elev = math.radians(rng.uniform(58, 76))
        d = radial * math.cos(elev) + Vector((0, 0, math.sin(elev)))
        L = rng.uniform(1.55, 1.95)
        start = radial * rng.uniform(0.03, 0.10) + Vector((0, 0, 0.0))
        bend = Vector((-radial.x * 0.22, -radial.y * 0.22, -0.26))
        pts, rads = _branch(verts, faces, fmats, start, d, L, 0.040, 0.008, bend,
                            npts=6, sides=5, mat=0)
        # leaves along upper half of main stems
        for k in range(4):
            t = rng.uniform(0.45, 0.98)
            pos, _ = _point_along(pts, rads, t)
            leaves_at(pos, radial + Vector((0, 0, 0.25)), rng.randint(2, 3), 1.0)
        for tw in range(4):
            t = 0.30 + 0.60 * (tw + rng.uniform(0.2, 0.8)) / 4.0
            pos, r = _point_along(pts, rads, t)
            tdir = (pts[min(5, int(t * 5) + 1)] - pts[min(4, int(t * 5))]).normalized()
            sgn = 1.0 if (si + tw) % 2 == 0 else -1.0
            perp = Vector((-radial.y, radial.x, 0)) * sgn
            wdir = (tdir * 0.38 + perp * 0.55 + radial * 0.22 + Vector((0, 0, 0.25))).normalized()
            tlen = rng.uniform(0.34, 0.58)
            tpts, trads = _branch(verts, faces, fmats, pos, wdir, tlen,
                                  max(0.009, r * 0.55), 0.0035,
                                  Vector((0, 0, -0.14)) + radial * 0.08,
                                  npts=4, sides=4, mat=0)
            for q in range(3):
                lpos, _ = _point_along(tpts, trads, rng.uniform(0.35, 1.0))
                leaves_at(lpos, wdir + Vector((0, 0, 0.15)), rng.randint(2, 3), 0.9)
    return mesh_object(name, verts, faces, mats, fmats, smooth=False, collection=coll,
                       recalc=False)

def build_buckthorn(name='RD2_Shrub_Buckthorn', seed=602, coll=None):
    rng = random.Random(seed)
    mats = _shrub_mats('RD2_Buckthorn', (88, 84, 76),
                       [(82, 108, 76), (54, 80, 58), (120, 136, 96)])
    verts, faces, fmats = [], [], []
    nstems = 8

    def leaves_spray(pos, outdir, count=5):
        for k in range(count):
            dirv = (Vector(outdir) * rng.uniform(0.3, 0.7) +
                    Vector((rng.uniform(-0.45, 0.45), rng.uniform(-0.45, 0.45),
                            rng.uniform(-0.30, 0.55)))).normalized()
            side = dirv.cross(Vector((0, 0, 1)))
            if side.length < 0.03:
                side = Vector((0, 1, 0))
            side.normalize()
            L = rng.uniform(0.075, 0.112)
            W = L * rng.uniform(0.34, 0.48)
            r = rng.random()
            mi = 2 if r < 0.28 else (3 if r > 0.80 else 1)
            add_small_leaf(verts, faces, fmats, pos + dirv * rng.uniform(0.0, 0.02),
                           dirv, side, L, W, mi, segments=2, fold=0.10,
                           droop=rng.uniform(0.04, 0.12), shape_pow=0.62)

    for si in range(nstems):
        az = 2.0 * math.pi * si / nstems + rng.uniform(-0.35, 0.35)
        radial = Vector((math.cos(az), math.sin(az), 0))
        elev = math.radians(rng.uniform(74, 86))
        d = radial * math.cos(elev) + Vector((0, 0, math.sin(elev)))
        L = rng.uniform(1.25, 1.65)
        start = radial * rng.uniform(0.02, 0.07)
        bend = Vector((-radial.x * 0.12, -radial.y * 0.12, -0.18))
        pts, rads = _branch(verts, faces, fmats, start, d, L, 0.026, 0.0045,
                            bend, npts=6, sides=5, mat=0)
        for tw in range(5):
            t = 0.25 + 0.68 * (tw + rng.uniform(0.15, 0.85)) / 5.0
            pos, r = _point_along(pts, rads, t)
            sgn = 1.0 if (si + tw) % 2 == 0 else -1.0
            perp = Vector((-radial.y, radial.x, 0)) * sgn
            wdir = (radial * 0.30 + perp * 0.48 + Vector((0, 0, rng.uniform(0.45, 0.85)))).normalized()
            tlen = rng.uniform(0.24, 0.40)
            tpts, trads = _branch(verts, faces, fmats, pos, wdir, tlen,
                                  max(0.006, r * 0.55), 0.0025,
                                  Vector((0, 0, 0.06)), npts=3, sides=4, mat=0)
            for q in range(2):
                lpos, _ = _point_along(tpts, trads, rng.uniform(0.3, 1.0))
                leaves_spray(lpos, (radial + Vector((0, 0, 0.4))), rng.randint(4, 5))
        tip, _ = _point_along(pts, rads, 0.96)
        leaves_spray(tip, radial + Vector((0, 0, 0.5)), 6)
    return mesh_object(name, verts, faces, mats, fmats, smooth=False, collection=coll)

def build_juniper(name='RD2_Shrub_Juniper', seed=703, coll=None):
    rng = random.Random(seed)
    mats = _shrub_mats('RD2_Juniper', (82, 64, 50),
                       [(34, 64, 48), (58, 90, 62), (94, 122, 84)])
    verts, faces, fmats = [], [], []
    nstems = 4
    for si in range(nstems):
        az = 2.0 * math.pi * si / nstems + rng.uniform(-0.35, 0.35)
        radial = Vector((math.cos(az), math.sin(az), 0))
        elev = math.radians(rng.uniform(18, 42))
        d = radial * math.cos(elev) + Vector((0, 0, math.sin(elev)))
        L = rng.uniform(1.10, 1.45)
        start = radial * 0.05 + Vector((0, 0, 0.02))
        bend = Vector((-radial.x * 0.10, -radial.y * 0.10, -0.30))
        pts, rads = _branch(verts, faces, fmats, start, d, L, 0.042, 0.009,
                            bend, npts=6, sides=5, mat=0)
        for tw in range(8):
            t = 0.18 + 0.78 * (tw + rng.uniform(0.1, 0.9)) / 8.0
            pos, r = _point_along(pts, rads, t)
            sgn = 1.0 if (si + tw) % 2 == 0 else -1.0
            perp = Vector((-radial.y, radial.x, 0)) * sgn
            wdir = (radial * rng.uniform(0.1, 0.45) + perp * rng.uniform(0.25, 0.55) +
                    Vector((0, 0, rng.uniform(0.35, 0.85)))).normalized()
            tlen = rng.uniform(0.32, 0.58)
            tpts, trads = _branch(verts, faces, fmats, pos, wdir, tlen,
                                  max(0.010, r * 0.55), 0.0028,
                                  Vector((0, 0, 0.10)), npts=4, sides=4, mat=0)
            # needle whorls along twig, plus tip spray
            for q in range(7):
                u = 0.15 + 0.85 * (q + rng.uniform(0.0, 0.7)) / 7.0
                if u > 1.0:
                    u = 1.0
                npos, _ = _point_along(tpts, trads, u)
                base_tan = (tpts[min(3, int(u * 3) + 1)] - tpts[int(u * 3)]).normalized()
                for n in range(4):
                    a = 2.0 * math.pi * (n / 4.0) + rng.uniform(-0.4, 0.4) + q * 1.7
                    # perpendicular plane around twig tangent
                    ref = Vector((0, 0, 1)) if abs(base_tan.z) < 0.85 else Vector((1, 0, 0))
                    uax = base_tan.cross(ref).normalized()
                    vax = base_tan.cross(uax).normalized()
                    ndir = (uax * math.cos(a) + vax * math.sin(a) +
                            base_tan * rng.uniform(0.25, 0.65) + Vector((0, 0, 0.25))).normalized()
                    ns = ndir.cross(Vector((0, 0, 1)))
                    if ns.length < 0.05:
                        ns = Vector((1, 0, 0))
                    ns.normalize()
                    nl = rng.uniform(0.085, 0.125)
                    nw = nl * rng.uniform(0.20, 0.28)
                    rnd = rng.random()
                    mi = 2 if rnd < 0.30 else (3 if rnd > 0.80 else 1)
                    add_leaf_diamond(verts, faces, fmats, npos, ndir, ns, nl, nw, mi,
                                     droop=rng.uniform(-0.04, 0.06), lift=0.04)
    return mesh_object(name, verts, faces, mats, fmats, smooth=False, collection=coll)
