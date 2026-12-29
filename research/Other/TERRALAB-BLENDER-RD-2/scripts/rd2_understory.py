# TERRALAB-BLENDER-RD-2: understory family (ferns + broadleaf rosettes).
import math, random
from mathutils import Vector
from rd2_common import (make_material, mesh_object, add_tube, add_leaf_diamond,
                        add_leaf_strip)

def _fern_mats(scheme):
    if scheme == 'sword':
        return [
            make_material('RD2_Fern_Stem', (72, 68, 42), 0.82, 0.2),
            make_material('RD2_Fern_Deep', (32, 62, 42), 0.68, 0.28, two_sided=True),
            make_material('RD2_Fern_Green', (44, 86, 48), 0.64, 0.30, two_sided=True),
            make_material('RD2_Fern_Tip', (102, 132, 66), 0.60, 0.32, two_sided=True),
        ]
    return [
        make_material('RD2_Fern_Stem', (80, 72, 44), 0.82, 0.2),
        make_material('RD2_Fern_D_Light', (36, 68, 44), 0.66, 0.28, two_sided=True),
        make_material('RD2_Fern_D_Mid', (58, 98, 56), 0.62, 0.30, two_sided=True),
        make_material('RD2_Fern_D_Young', (114, 138, 70), 0.58, 0.32, two_sided=True),
    ]

def build_fern(name, seed=101, scheme='sword', fronds=9, length=0.98,
               reach_scale=0.62, up=1.04, droop=0.55, pinna_scale=0.145,
               pinna_pairs=13, coll=None):
    rng = random.Random(seed)
    mats = _fern_mats(scheme)
    verts, faces, fmats = [], [], []
    stem, deep, mid, tip = range(4)
    for fi in range(fronds):
        az = 2.0 * math.pi * fi / fronds + rng.uniform(-0.22, 0.22)
        radial = Vector((math.cos(az), math.sin(az), 0.0))
        side_world = Vector((-math.sin(az), math.cos(az), 0.0))
        L = length * rng.uniform(0.84, 1.12)
        if fi == 0:
            L = length * 1.08
        base = radial * rng.uniform(0.015, 0.05) + Vector((0, 0, rng.uniform(0.0, 0.025)))
        rscale = reach_scale * rng.uniform(0.88, 1.12)
        upv = up * rng.uniform(0.92, 1.08)
        droopv = droop * rng.uniform(0.9, 1.12)
        npt = 9
        pts = []
        for k in range(npt):
            t = k / float(npt - 1)
            reach = L * rscale * (0.20 * t + 0.80 * (t ** 1.65))
            z = L * (upv * t - droopv * (t ** 2.45))
            pts.append(base + radial * reach + Vector((0, 0, max(-0.02, z))))
        rads = [0.011 * (1.0 - k / (npt - 1.0)) + 0.0018 for k in range(npt)]
        rads[0] = 0.016
        add_tube(verts, faces, fmats, pts, rads, sides=4, mat_idx=stem)
        # pinnae pairs along the rachis
        t0, t1 = 0.14, 0.955
        for pi in range(pinna_pairs):
            f = (pi + 0.5) / pinna_pairs
            t = t0 + (t1 - t0) * f
            idx = min(npt - 2, int(t * (npt - 1)))
            frac = t * (npt - 1) - idx
            pos = pts[idx].lerp(pts[idx + 1], frac)
            tan = (pts[idx + 1] - pts[idx]).normalized()
            prof = math.sin(math.pi * ((t - 0.08) / 0.90) ** 0.72)
            if prof < 0.06:
                continue
            pin_len = L * pinna_scale * (0.20 + 0.80 * prof)
            pin_len *= rng.uniform(0.88, 1.08)
            pin_w = pin_len * rng.uniform(0.44, 0.56)
            for sgn in (-1.0, 1.0):
                dirv = (side_world * (sgn * 0.92) + radial * 0.34 +
                        Vector((0, 0, 0.16 - 0.34 * t))).normalized()
                sv = dirv.cross(Vector((0, 0, 1)))
                if sv.length < 1e-4:
                    sv = side_world
                sv.normalize()
                r = rng.random()
                if t < 0.32 or r < 0.18:
                    mi = deep
                elif t > 0.66 or r > 0.82:
                    mi = tip
                else:
                    mi = mid
                add_leaf_diamond(verts, faces, fmats, pos - dirv * 0.016, dirv, sv,
                                 pin_len * (0.93 if sgn < 0 else 1.0), pin_w, mi,
                                 droop=0.10 + 0.10 * t, lift=0.045)
    ob = mesh_object(name, verts, faces, mats, fmats, smooth=False, collection=coll)
    return ob

def _broadleaf_mats(scheme):
    if scheme == 'hosta':
        return [
            make_material('RD2_Hosta_Green', (48, 90, 54), 0.56, 0.32, two_sided=True),
            make_material('RD2_Hosta_Blue', (54, 94, 78), 0.54, 0.34, two_sided=True),
            make_material('RD2_Hosta_Vein', (100, 132, 78), 0.52, 0.34, two_sided=True),
            make_material('RD2_Hosta_Deep', (36, 68, 44), 0.58, 0.30, two_sided=True),
            make_material('RD2_Hosta_Stem', (102, 128, 78), 0.60, 0.28),
        ]
    return [
        make_material('RD2_Dock_Green', (52, 80, 42), 0.62, 0.28, two_sided=True),
        make_material('RD2_Dock_Deep', (34, 58, 34), 0.64, 0.26, two_sided=True),
        make_material('RD2_Dock_Vein', (108, 122, 72), 0.58, 0.30, two_sided=True),
        make_material('RD2_Dock_Stem', (98, 64, 48), 0.66, 0.24),
    ]

def build_hosta(name='RD2_Broadleaf_Hosta', seed=301, leaves=9, coll=None):
    rng = random.Random(seed)
    mats = _broadleaf_mats('hosta')
    verts, faces, fmats = [], [], []
    for li in range(leaves):
        az = 2.0 * math.pi * li / leaves + rng.uniform(-0.28, 0.28)
        radial = Vector((math.cos(az), math.sin(az), 0))
        side = Vector((-math.sin(az), math.cos(az), 0))
        inner = li % 3 == 0
        L = rng.uniform(0.46, 0.59) if not inner else rng.uniform(0.38, 0.46)
        pet_h = rng.uniform(0.14, 0.26) if not inner else rng.uniform(0.22, 0.30)
        pet_r = rng.uniform(0.04, 0.16)
        p0 = radial * 0.018 + Vector((0, 0, 0.015))
        p1 = radial * (pet_r * 0.55) + Vector((0, 0, pet_h * 0.62))
        p2 = radial * pet_r + Vector((0, 0, pet_h))
        add_tube(verts, faces, fmats, [p0, p1, p2], [0.013, 0.011, 0.008],
                 sides=5, mat_idx=4)
        elev = rng.uniform(0.18, 0.36) if not inner else rng.uniform(0.40, 0.55)
        d = (radial + Vector((0, 0, elev))).normalized()
        w = L * rng.uniform(0.54, 0.66)
        blade_mat = 1 if (li % 4 == 2) else 0
        if li == 0:
            blade_mat = 0
        def prof(t):
            return max(0.025, math.sin(math.pi * min(1.0, 0.09 + 0.91 * t) ** 0.78) ** 0.92)
        add_leaf_strip(verts, faces, fmats, p2 - d * 0.025, d, side, L, w, prof,
                       blade_mat, mat_edge=2, segments=8, fold=0.16,
                       curl=-rng.uniform(0.18, 0.28), wave=rng.uniform(0.035, 0.065),
                       wave_cycles=2.2)
    return mesh_object(name, verts, faces, mats, fmats, smooth=True, collection=coll)

def build_dock(name='RD2_Broadleaf_Dock', seed=402, leaves=7, coll=None):
    rng = random.Random(seed)
    mats = _broadleaf_mats('dock')
    verts, faces, fmats = [], [], []
    for li in range(leaves):
        az = 2.0 * math.pi * li / leaves + rng.uniform(-0.4, 0.4)
        radial = Vector((math.cos(az), math.sin(az), 0))
        side = Vector((-math.sin(az), math.cos(az), 0))
        L = rng.uniform(0.52, 0.68) * (0.86 if li % 4 == 0 else 1.0)
        pet_r = rng.uniform(0.03, 0.11)
        pet_h = rng.uniform(0.08, 0.16)
        p0 = radial * 0.01 + Vector((0, 0, 0.01))
        p1 = radial * (pet_r * 0.5) + Vector((0, 0, pet_h * 0.65))
        p2 = radial * pet_r + Vector((0, 0, pet_h))
        add_tube(verts, faces, fmats, [p0, p1, p2], [0.014, 0.011, 0.008],
                 sides=5, mat_idx=3)
        d = (radial * rng.uniform(0.55, 0.85) + Vector((0, 0, rng.uniform(0.62, 0.86)))).normalized()
        w = L * rng.uniform(0.42, 0.52)
        blade_mat = 1 if li % 3 == 1 else 0
        def prof(t):
            return max(0.025, math.sin(math.pi * min(1.0, 0.05 + 0.95 * t) ** 0.70) ** 0.85)
        add_leaf_strip(verts, faces, fmats, p2 - d * 0.02, d, side, L, w, prof,
                       blade_mat, mat_edge=2, segments=8, fold=0.14,
                       curl=-rng.uniform(0.10, 0.18), wave=rng.uniform(0.075, 0.12),
                       wave_cycles=3.0)
    return mesh_object(name, verts, faces, mats, fmats, smooth=True, collection=coll)
