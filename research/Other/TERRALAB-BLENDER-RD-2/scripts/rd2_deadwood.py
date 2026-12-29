# TERRALAB-BLENDER-RD-2: deadwood & roots family (fallen branch, old stump).
import math, random
from mathutils import Vector
from rd2_common import make_material, mesh_object, add_tube

def _deadwood_mats():
    return [
        make_material('RD2_Deadwood_Bark', (94, 86, 74), 0.88, 0.16),
        make_material('RD2_Deadwood_BarkLight', (124, 112, 94), 0.86, 0.16),
        make_material('RD2_Deadwood_Heart', (172, 143, 104), 0.78, 0.18),
        make_material('RD2_Deadwood_Moss', (82, 102, 66), 0.90, 0.14),
    ]

def build_branch(name='RD2_Deadwood_Branch', seed=1201, coll=None):
    rng = random.Random(seed)
    mats = _deadwood_mats()
    verts, faces, fmats = [], [], []
    # main fallen limb with gentle S curve along +X
    main = []
    for k in range(9):
        t = k / 8.0
        x = -0.85 + 1.75 * t
        y = 0.16 * math.sin(t * math.pi * 1.4) + 0.05 * math.sin(t * 11.0)
        z = 0.075 + 0.065 * math.sin(t * math.pi * 1.1) + 0.025 * t
        main.append(Vector((x, y, z)))
    rads = [0.072 * (1.0 - 0.55 * (k / 8.0)) + 0.010 for k in range(9)]
    rads[0] = 0.082
    add_tube(verts, faces, fmats, main, rads, sides=6, mat_idx=0)
    # forks
    for fi, (t0, yaw, length, up) in enumerate([(0.32, 48, 0.55, 0.30),
                                                (0.58, -62, 0.46, 0.36),
                                                (0.76, 35, 0.32, 0.24)]):
        idx = min(7, int(t0 * 8))
        base = main[idx].lerp(main[idx + 1], t0 * 8 - idx)
        ang = math.radians(yaw)
        d = Vector((0.35 + 0.3 * math.cos(ang), math.sin(ang), up)).normalized()
        L = length * rng.uniform(0.88, 1.08)
        pts = [base + d * (L * k / 3.0) + Vector((0, 0, -0.07 * (k / 3.0) ** 2)) for k in range(4)]
        r0 = max(0.018, rads[idx] * 0.52)
        add_tube(verts, faces, fmats, pts, [r0, r0 * 0.72, r0 * 0.42, 0.006],
                 sides=5, mat_idx=0 if fi < 2 else 1)
        # small broken splinter at tip
        tip = pts[-1]
        for s in range(2):
            sd = (d + Vector((rng.uniform(-0.4, 0.4), rng.uniform(-0.4, 0.4), 0.25))).normalized()
            add_tube(verts, faces, fmats, [tip - sd * 0.02, tip + sd * rng.uniform(0.05, 0.09)],
                     [0.010, 0.002], sides=4, mat_idx=2)
    # broken/splintered end of main limb
    end = main[-1]
    edir = (main[-1] - main[-2]).normalized()
    for s in range(4):
        sd = (edir + Vector((rng.uniform(-0.35, 0.35), rng.uniform(-0.35, 0.35),
                             rng.uniform(-0.1, 0.3)))).normalized()
        add_tube(verts, faces, fmats, [end - sd * 0.045, end + sd * rng.uniform(0.08, 0.14)],
                 [0.016, 0.0025], sides=4, mat_idx=2)
    # a snapped side stub
    b = main[4]
    add_tube(verts, faces, fmats, [b, b + Vector((0.02, 0.16, 0.14))], [0.030, 0.022],
             sides=5, mat_idx=0)
    add_tube(verts, faces, fmats, [b + Vector((0.02, 0.16, 0.14)),
                                   b + Vector((0.05, 0.19, 0.20))], [0.022, 0.014],
             sides=4, mat_idx=2)
    # rest on ground plane, centre XY
    zs = [p[2] for p in verts]; zmin = min(zs)
    xs = [p[0] for p in verts]; ys = [p[1] for p in verts]
    cx = 0.5 * (min(xs) + max(xs)); cy = 0.5 * (min(ys) + max(ys))
    verts = [(p[0] - cx, p[1] - cy, p[2] - zmin) for p in verts]
    return mesh_object(name, verts, faces, mats, fmats, smooth=True, collection=coll, recalc=True)

def build_stump(name='RD2_Deadwood_Stump', seed=1302, coll=None):
    rng = random.Random(seed)
    mats = _deadwood_mats()
    verts, faces, fmats = [], [], []
    sides = 9
    levels = [
        (0.00, 0.285, 0.00),
        (0.16, 0.250, 0.015),
        (0.34, 0.220, -0.010),
        (0.52, 0.195, 0.020),
    ]
    ring_start = []
    for li, (z, r, lean) in enumerate(levels):
        ring_start.append(len(verts))
        for j in range(sides):
            a = 2.0 * math.pi * j / sides
            rr = r * (1.0 + 0.10 * math.sin(a * 3.0 + li * 0.8 + seed))
            zz = z + (0.10 * math.sin(a * 2.0 + 1.3) + rng.uniform(-0.02, 0.02) if li == len(levels) - 1 else 0.0)
            verts.append((math.cos(a) * rr + lean, math.sin(a) * rr, zz))
    for li in range(len(levels) - 1):
        for j in range(sides):
            a = ring_start[li] + j
            b = ring_start[li] + (j + 1) % sides
            c = ring_start[li + 1] + (j + 1) % sides
            d = ring_start[li + 1] + j
            faces.append((a, b, c, d))
            if li == 0 and rng.random() < 0.25:
                fmats.append(3)
            else:
                fmats.append(1 if rng.random() < 0.22 else 0)
    # jagged broken top: inner concentric ring slightly lower + cap fan
    top0 = ring_start[-1]
    inner = len(verts)
    for j in range(sides):
        a = 2.0 * math.pi * j / sides
        rr = 0.12 * (1.0 + 0.15 * math.sin(a * 4.0 + seed))
        zz = 0.47 + 0.05 * math.sin(a * 3.0 + 0.7)
        verts.append((math.cos(a) * rr, math.sin(a) * rr, zz))
    for j in range(sides):
        a = top0 + j
        b = top0 + (j + 1) % sides
        c = inner + (j + 1) % sides
        d = inner + j
        faces.append((a, b, c, d))
        fmats.append(2 if rng.random() < 0.78 else 3)
    centre = len(verts)
    verts.append((0.0, 0.0, 0.455))
    for j in range(sides):
        faces.append((inner + j, inner + (j + 1) % sides, centre))
        fmats.append(2)
    # buttress roots curving out from base, partly above ground
    for ri in range(5):
        az = 2.0 * math.pi * ri / 5.0 + rng.uniform(-0.25, 0.25)
        radial = Vector((math.cos(az), math.sin(az), 0))
        L = rng.uniform(0.48, 0.82)
        p0 = radial * 0.20 + Vector((0, 0, 0.13))
        pts = []
        for k in range(5):
            t = k / 4.0
            out = 0.19 + L * t
            z = 0.13 * (1.0 - t) ** 1.4 + 0.012 + 0.05 * math.sin(t * math.pi) * rng.uniform(0.4, 0.9)
            side = Vector((-radial.y, radial.x, 0)) * (0.10 * math.sin(t * math.pi * 1.3 + ri))
            pts.append(radial * out + side + Vector((0, 0, z)))
        rr = [0.095, 0.078, 0.060, 0.040, 0.012]
        add_tube(verts, faces, fmats, pts, rr, sides=5, mat_idx=0)
        if ri == 1:
            # short snapped root stub
            p = pts[2]
            add_tube(verts, faces, fmats, [p, p + radial * 0.12 + Vector((0, 0, 0.10))],
                     [0.036, 0.018], sides=4, mat_idx=2)
    return mesh_object(name, verts, faces, mats, fmats, smooth=True, collection=coll, recalc=True)
