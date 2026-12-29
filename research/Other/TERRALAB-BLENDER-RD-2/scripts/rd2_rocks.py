# TERRALAB-BLENDER-RD-2: rock & fragment family (natural broken forms).
import bmesh, math, random
from mathutils import Vector, Euler, Matrix
from rd2_common import make_material, mesh_object, apply_bevel

def _hull(points):
    bm = bmesh.new()
    for p in points:
        bm.verts.new(Vector(p))
    bm.verts.ensure_lookup_table()
    res = bmesh.ops.convex_hull(bm, input=list(bm.verts))
    dead = list(res.get('geom_interior', [])) + list(res.get('geom_unused', []))
    if dead:
        bmesh.ops.delete(bm, geom=list(set(dead)), context='VERTS')
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.verts.ensure_lookup_table()
    bm.verts.index_update()
    verts = [tuple(v.co) for v in bm.verts]
    faces = [tuple(v.index for v in f.verts) for f in bm.faces]
    bm.free()
    return verts, faces

def _rock_cloud(rng, n, radii, jitter=0.18, flat_bottom=0.0, boxy=1.0):
    pts = []
    def sq(v):
        return math.copysign(abs(v) ** boxy, v) if v != 0.0 else 0.0
    for i in range(n):
        z = rng.uniform(-1.0, 1.0)
        th = rng.uniform(0.0, 2.0 * math.pi)
        r = math.sqrt(max(0.0, 1.0 - z * z))
        scale = rng.uniform(0.82, 1.0)
        cx, cy = r * math.cos(th), r * math.sin(th)
        if boxy != 1.0:
            cx, cy, z = sq(cx), sq(cy), sq(z)
        x = cx * radii[0] * scale
        y = cy * radii[1] * scale
        zz = z * radii[2] * scale
        if jitter:
            x += rng.uniform(-jitter, jitter) * radii[0]
            y += rng.uniform(-jitter, jitter) * radii[1]
            zz += rng.uniform(-jitter, jitter) * radii[2]
        if flat_bottom and zz < -radii[2] * (1.0 - flat_bottom):
            zz = -radii[2] * (1.0 - flat_bottom) + rng.uniform(0.0, 0.02) * radii[2]
        pts.append(Vector((x, y, zz)))
    # cardinal support points keep the silhouette from collapsing inward
    for sx in (-1, 1):
        pts.append(Vector((sx * radii[0] * rng.uniform(0.88, 1.0),
                           rng.uniform(-0.15, 0.15) * radii[1],
                           rng.uniform(-0.12, 0.12) * radii[2])))
    for sy in (-1, 1):
        pts.append(Vector((rng.uniform(-0.15, 0.15) * radii[0],
                           sy * radii[1] * rng.uniform(0.88, 1.0),
                           rng.uniform(-0.12, 0.12) * radii[2])))
    pts.append(Vector((rng.uniform(-0.12, 0.12) * radii[0],
                       rng.uniform(-0.12, 0.12) * radii[1],
                       radii[2] * rng.uniform(0.92, 1.0))))
    return pts

def _add_piece(verts, faces, piece_verts, piece_faces, loc=(0, 0, 0), rot=(0, 0, 0)):
    R = Euler(rot, 'XYZ').to_matrix()
    T = Vector(loc)
    o = len(verts)
    for p in piece_verts:
        verts.append(tuple(R @ Vector(p) + T))
    for f in piece_faces:
        faces.append(tuple(o + i for i in f))

def _finish_rock(name, verts, faces, mats, rock_faces, moss_thresh=0.5, bevel=0.012,
                 coll=None, seed=0):
    # centre XY and rest on Z=0
    xs = [p[0] for p in verts]; ys = [p[1] for p in verts]; zs = [p[2] for p in verts]
    cx, cy, zmin = 0.5 * (min(xs) + max(xs)), 0.5 * (min(ys) + max(ys)), min(zs)
    verts = [(p[0] - cx, p[1] - cy, p[2] - zmin) for p in verts]
    # face material by normal/height/smooth noise
    fmats = []
    rng = random.Random(seed)
    zmax = max(1e-6, max(p[2] for p in verts))
    for fi, f in enumerate(faces):
        p0 = Vector(verts[f[0]]); p1 = Vector(verts[f[1]]); p2 = Vector(verts[f[2]])
        n = (p1 - p0).cross(p2 - p0)
        if n.length < 1e-12:
            fmats.append(0); continue
        n.normalize()
        ctr = Vector((0, 0, 0))
        for i in f:
            ctr += Vector(verts[i])
        ctr /= float(len(f))
        r = rng.random()
        mi = rock_faces(ctr, n, r, zmax)
        fmats.append(mi)
    ob = mesh_object(name, verts, faces, mats, fmats, smooth=False, collection=coll, recalc=True)
    if bevel > 0:
        apply_bevel(ob, bevel, segments=1, angle_deg=28.0)
    return ob

def build_boulder(name='RD2_Rock_Boulder', seed=801, coll=None):
    rng = random.Random(seed)
    mats = [
        make_material('RD2_Rock_Grey', (98, 96, 88), 0.86, 0.20),
        make_material('RD2_Rock_Warm', (116, 106, 90), 0.88, 0.18),
        make_material('RD2_Rock_Moss', (62, 86, 50), 0.92, 0.12),
    ]
    radii = (0.68, 0.52, 0.44)
    pts = _rock_cloud(rng, 46, radii, jitter=0.10, flat_bottom=0.22, boxy=0.72)
    # anisotropic rotation tilt
    R = Euler((rng.uniform(-0.15, 0.15), rng.uniform(-0.12, 0.12), rng.uniform(0, 6.28)), 'XYZ').to_matrix()
    pts = [R @ p for p in pts]
    verts, faces = _hull(pts)
    def faces_fn(ctr, n, r, zmax):
        relz = ctr.z / zmax
        moss_noise = math.sin(ctr.x * 4.1 + seed * 0.13) + math.cos(ctr.y * 3.7 + ctr.x * 1.3)
        if n.z > 0.34 and relz > 0.55 and moss_noise > 0.15:
            return 2
        warm_noise = math.sin(ctr.x * 2.7 + ctr.y * 2.1 + seed) + math.cos(ctr.z * 3.9 - ctr.x)
        return 1 if warm_noise > 0.55 else 0
    return _finish_rock(name, verts, faces, mats, faces_fn, bevel=0.020, coll=coll, seed=seed)

def build_shale(name='RD2_Rock_Shale', seed=902, coll=None):
    rng = random.Random(seed)
    mats = [
        make_material('RD2_Shale_Slate', (66, 71, 74), 0.80, 0.22),
        make_material('RD2_Shale_Warm', (94, 90, 82), 0.84, 0.18),
        make_material('RD2_Shale_Moss', (64, 86, 52), 0.92, 0.12),
    ]
    verts, faces = [], []
    specs = [
        ((0.62, 0.42, 0.085), (0.00, 0.00, 0.02), (0.04, -0.05, 0.25), 28),
        ((0.48, 0.34, 0.065), (0.10, 0.05, 0.115), (-0.08, 0.10, -0.55), 24),
        ((0.35, 0.24, 0.055), (-0.18, 0.10, 0.19), (0.06, -0.12, 0.85), 20),
        ((0.27, 0.20, 0.045), (0.28, -0.17, 0.06), (-0.04, 0.06, 1.9), 18),
    ]
    for radii, loc, rot, npts in specs:
        pts = _rock_cloud(rng, npts, radii, jitter=0.24, flat_bottom=0.35)
        pv, pf = _hull(pts)
        _add_piece(verts, faces, pv, pf, loc=loc, rot=rot)
    def faces_fn(ctr, n, r, zmax):
        relz = ctr.z / zmax
        moss_noise = math.sin(ctr.x * 5.4 + ctr.y * 4.1 + seed * 0.09) + math.cos(ctr.y * 6.0 - ctr.x * 2.0)
        if n.z > 0.62 and relz > 0.56 and moss_noise > 0.50:
            return 2
        warm_noise = math.sin(ctr.x * 4.2 + ctr.y * 3.1 + seed) + math.cos(ctr.z * 5.6 + ctr.x)
        return 1 if warm_noise > 0.55 else 0
    return _finish_rock(name, verts, faces, mats, faces_fn, bevel=0.010, coll=coll, seed=seed)

def build_cobble(name='RD2_Rock_Cobble', seed=1003, coll=None):
    rng = random.Random(seed)
    mats = [
        make_material('RD2_Cobble_Grey', (108, 110, 104), 0.72, 0.26),
        make_material('RD2_Cobble_Warm', (128, 118, 102), 0.76, 0.22),
    ]
    radii = (0.17, 0.14, 0.105)
    pts = _rock_cloud(rng, 46, radii, jitter=0.07, flat_bottom=0.30)
    pts = [Euler((0.05, 0.08, rng.uniform(0, 6.28)), 'XYZ').to_matrix() @ p for p in pts]
    verts, faces = _hull(pts)
    def faces_fn(ctr, n, r, zmax):
        warm_noise = math.sin(ctr.x * 9.0 + ctr.y * 6.0 + seed) + math.cos(ctr.y * 8.0 - ctr.x * 2.0)
        return 1 if warm_noise > 0.85 else 0
    return _finish_rock(name, verts, faces, mats, faces_fn, bevel=0.014, coll=coll, seed=seed)

def build_chip(name='RD2_Rock_Chip', seed=1104, coll=None):
    rng = random.Random(seed)
    mats = [
        make_material('RD2_Chip_Pale', (124, 122, 112), 0.80, 0.22),
        make_material('RD2_Chip_Dark', (90, 88, 80), 0.84, 0.20),
    ]
    radii = (0.105, 0.078, 0.055)
    pts = _rock_cloud(rng, 24, radii, jitter=0.28, flat_bottom=0.32, boxy=0.72)
    pts = [Euler((rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3), rng.uniform(0, 6.28)), 'XYZ').to_matrix() @ p for p in pts]
    verts, faces = _hull(pts)
    def faces_fn(ctr, n, r, zmax):
        shade_noise = math.sin(ctr.x * 16.0 + ctr.y * 11.0 + seed) + math.cos(ctr.z * 22.0)
        return 1 if (n.z < 0.15 and shade_noise > 0.35) else 0
    return _finish_rock(name, verts, faces, mats, faces_fn, bevel=0.006, coll=coll, seed=seed)
