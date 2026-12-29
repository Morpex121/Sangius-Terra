# TERRALAB-VISUAL-QUALITY-RD-3: organic Acacia/Alder generators (B moderate, C quality-first).
import bpy, math, random
from mathutils import Vector, Quaternion

class WoodBuilder:
    def __init__(self):
        self.verts = []; self.faces = []; self.fuvs = []
    def tube(self, points, radii, sides, v_per_m=0.8, u_repeat=1.0, flute=None):
        pts = [Vector(p) for p in points]
        if len(pts) < 2:
            return
        tangents = []
        for i in range(len(pts)):
            if i == 0: t = pts[1] - pts[0]
            elif i == len(pts) - 1: t = pts[-1] - pts[-2]
            else: t = pts[i + 1] - pts[i - 1]
            tangents.append(t.normalized() if t.length > 1e-9 else Vector((0, 0, 1)))
        ref = Vector((0, 0, 1)) if abs(tangents[0].z) < 0.9 else Vector((1, 0, 0))
        normal = tangents[0].cross(ref).normalized()
        vlen = [0.0]
        for i in range(1, len(pts)):
            vlen.append(vlen[-1] + (pts[i] - pts[i - 1]).length)
        ring_start = len(self.verts)
        for i, p in enumerate(pts):
            t = tangents[i]
            if i > 0:
                n = normal - t * normal.dot(t)
                if n.length > 1e-8: normal = n.normalized()
            binormal = t.cross(normal).normalized()
            for j in range(sides):
                a = 2.0 * math.pi * j / sides
                rr = radii[i]
                if flute:
                    strength = flute['strength'] * math.exp(-max(0.0, p.z) / flute['decay'])
                    rr *= 1.0 + strength * math.cos(flute['n'] * a + flute['phase'])
                v = p + (math.cos(a) * normal + math.sin(a) * binormal) * rr
                self.verts.append((v.x, v.y, v.z))
        for i in range(len(pts) - 1):
            v0 = vlen[i] * v_per_m; v1 = vlen[i + 1] * v_per_m
            for j in range(sides):
                a = ring_start + i * sides + j
                b = ring_start + i * sides + (j + 1) % sides
                c = ring_start + (i + 1) * sides + (j + 1) % sides
                d = ring_start + (i + 1) * sides + j
                self.faces.append((a, b, c, d))
                u0 = u_repeat * j / sides; u1 = u_repeat * (j + 1) / sides
                self.fuvs.append([(u0, v0), (u1, v0), (u1, v1), (u0, v1)])

class LeafBuilder:
    def __init__(self):
        self.verts = []; self.faces = []; self.fuvs = []; self.colors = []
    def add_card(self, center, normal, size, cell, rng, tint_scale=1.0, aspect=1.0):
        n = Vector(normal)
        if n.length < 1e-5: n = Vector((0, 0, 1))
        n.normalize()
        ref = Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), 1.0))
        up = ref - n * ref.dot(n)
        if up.length < 1e-4: up = Vector((1, 0, 0)) - n * n.x
        up.normalize()
        roll = rng.uniform(0, 2 * math.pi)
        right0 = up.cross(n).normalized()
        q = Quaternion(n, roll)
        right = q @ right0; up = q @ up
        w = size * rng.uniform(0.85, 1.15)
        h = size * aspect * rng.uniform(0.85, 1.15)
        c = Vector(center)
        corners = [c - right * (w * 0.5) - up * (h * 0.5),
                   c + right * (w * 0.5) - up * (h * 0.5),
                   c + right * (w * 0.5) + up * (h * 0.5),
                   c - right * (w * 0.5) + up * (h * 0.5)]
        o = len(self.verts)
        for p in corners:
            self.verts.append((p.x, p.y, p.z))
        self.faces.append((o, o + 1, o + 2, o + 3))
        col = cell % 2; row = (cell // 2) % 2
        u0 = col * 0.5; u1 = u0 + 0.5
        vb = 1.0 - (row + 1) * 0.5; vt = 1.0 - row * 0.5
        self.fuvs.append([(u0, vb), (u1, vb), (u1, vt), (u0, vt)])
        wc = rng.uniform(0.86, 1.12) * tint_scale
        tint = (wc * rng.uniform(0.92, 1.08), wc * rng.uniform(0.94, 1.06), wc * rng.uniform(0.86, 1.04))
        for _ in range(4):
            self.colors.append(tint)

def make_mesh_object(name, verts, faces, fuvs, material, coll, smooth=True, attr=None, attr_name='LeafTint', recalc=False):
    me = bpy.data.meshes.new(name + '_mesh')
    me.from_pydata(verts, [], faces)
    me.validate(); me.update()
    me.materials.append(material)
    for p in me.polygons:
        p.use_smooth = smooth
    if fuvs is not None:
        uv = me.uv_layers.new(name='UVMap')
        # from_pydata may drop invalid faces; assume no drops (generators emit valid faces)
        for pi, poly in enumerate(me.polygons):
            fu = fuvs[pi] if pi < len(fuvs) else [(0, 0)] * poly.loop_total
            for k, li in enumerate(poly.loop_indices):
                uv.data[li].uv = fu[k % len(fu)]
    if attr is not None:
        col = me.color_attributes.new(name=attr_name, type='FLOAT_COLOR', domain='CORNER')
        for pi, poly in enumerate(me.polygons):
            for k, li in enumerate(poly.loop_indices):
                # attr is per-vertex? leaf colors were appended per corner in face order; map corner index
                ci = pi * 4 + k
                c = attr[ci] if ci < len(attr) else (1, 1, 1)
                col.data[li].color = (c[0], c[1], c[2], 1.0)
    if recalc:
        bm = bmesh_from_mesh(me)
        bmesh_recalc(bm)
    ob = bpy.data.objects.new(name, me)
    coll.objects.link(ob)
    return ob

import bmesh
def bmesh_from_mesh(me):
    bm = bmesh.new(); bm.from_mesh(me); return bm
def bmesh_recalc(bm):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    # caller must write back; helper unused in favor of direct below

def finalize_mesh(me):
    bm = bmesh.new(); bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me); bm.free(); me.update()

def _trunk_points(H, split_z, r_base, r_top, lean_x, lean_y, nrings, rng, wob=0.0, base_bury=0.18):
    pts = []; rads = []
    for k in range(nrings):
        t = k / float(nrings - 1)
        z = -base_bury + (split_z + base_bury) * t
        frac = max(0.0, min(1.0, z / max(0.1, split_z)))
        x = lean_x * (frac ** 1.35) + wob * math.sin(frac * math.pi * 1.6 + 0.4) * frac
        y = lean_y * (frac ** 1.35) + wob * 0.6 * math.cos(frac * math.pi * 1.3) * frac
        r = r_top + (r_base - r_top) * ((1.0 - frac) ** 1.25)
        r += 0.11 * math.exp(-max(0.0, z) / 0.32) * (r_base / 0.35)
        pts.append(Vector((x, y, z)))
        rads.append(max(r, 0.012))
    return pts, rads

def _root_points(angle, start_r, end_r, z0=0.20, length=1.0, rng=None):
    radial = Vector((math.cos(angle), math.sin(angle), 0))
    side = Vector((-math.sin(angle), math.cos(angle), 0))
    pts = []
    n = 7
    for k in range(n):
        t = k / float(n - 1)
        r = start_r + (end_r - start_r) * t + 0.10 * math.sin(t * 3.1 + (rng.uniform(0, 1) if rng else 0)) * t
        z = z0 * (1 - t) + 0.02 - 0.10 * t + 0.05 * math.sin(t * math.pi) * (rng.uniform(0.3, 1.0) if rng else 0.5)
        sway = side * (0.16 * math.sin(t * math.pi * 1.2) + (rng.uniform(-0.12, 0.12) if rng else 0)) * (length / 1.0)
        pts.append(radial * r + sway + Vector((0, 0, z)))
    return pts

def _add_foliage_pad(leaf, center, radii, count, size_range, rng, cell_bias=None):
    c = Vector(center)
    rx, ry, rz = radii
    for i in range(count):
        d = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1)))
        if d.length < 1e-4: d = Vector((0, 0, 1))
        d.normalize()
        # bias upward hemisphere slightly for crown shape
        if d.z < -0.35 and rng.random() < 0.7:
            d.z *= -0.6
            d.normalize()
        rfrac = rng.uniform(0.25, 1.0) ** 0.55
        pos = c + Vector((d.x * rx, d.y * ry, d.z * rz)) * rfrac
        normal = (d * 0.55 + Vector((rng.gauss(0, 0.65), rng.gauss(0, 0.65), rng.gauss(0, 0.55)))).normalized()
        cell = rng.randrange(4) if cell_bias is None else cell_bias
        size = rng.uniform(size_range[0], size_range[1])
        leaf.add_card(pos, normal, size, cell, rng, tint_scale=rng.uniform(0.92, 1.06), aspect=rng.uniform(0.9, 1.12))

def _add_branch_curve(wb, start, direction, length, r0, r1, elev, spread, droop, npts, sides, radial, up_curve=0.0, vper=0.8, rng=None):
    pts = []; rads = []
    d = Vector(direction).normalized()
    horiz = Vector((radial.x, radial.y, 0)).normalized() if radial.length > 1e-5 else Vector((d.x, d.y, 0)).normalized()
    if horiz.length < 1e-5: horiz = Vector((1, 0, 0))
    dir_h = horiz
    off = d - horiz * d.dot(horiz)
    if off.length < 1e-4: off = Vector((0, 0, 1))
    off.normalize()
    for k in range(npts):
        t = k / float(npts - 1)
        radial_dist = length * math.cos(elev) * t + spread * length * (t ** 1.7)
        z = start.z + length * math.sin(elev) * t - droop * length * (t ** 2.15) + up_curve * length * (t ** 2)
        wob = 0.04 * length * math.sin(t * math.pi * 1.3 + (rng.uniform(0, 2) if rng else 0))
        p = Vector((start.x, start.y, start.z)) + dir_h * (radial_dist - (d - off * d.z - horiz * d.dot(horiz)).length * 0) + Vector((0, 0, z - start.z))
        # lateral wobble perpendicular to horiz
        perp = Vector((-horiz.y, horiz.x, 0))
        p += perp * wob
        pts.append(p)
        rad = r0 * (1 - t) + r1 * t
        rad *= 1.0 + 0.06 * math.sin(t * 9.0 + (rng.uniform(0, 6.28) if rng else 0))
        if k == npts - 1: rad *= 0.55
        rads.append(max(rad, 0.004))
    wb.tube(pts, rads, sides, v_per_m=vper, u_repeat=1.0)
    return pts, rads

def _sub_branch(wb, anchor, horiz, length, r0, r1, elev, spread, droop, sides, rng, vper=0.9):
    d = (horiz * math.cos(elev) + Vector((0, 0, math.sin(elev)))).normalized()
    return _add_branch_curve(wb, anchor, d, length, r0, r1, elev, spread, droop, 6, sides, horiz, rng=rng, vper=vper)

def build_acacia(quality, mats, coll, name='RD3_Acacia', base_loc=(0, 0, 0), seed=7101):
    rng = random.Random(seed)
    C = (quality == 'C')
    wb = WoodBuilder(); leaf = LeafBuilder()
    H = 5.65; split_z = 1.62 if not C else 1.55
    lean_x, lean_y = 0.30, -0.14
    tp, tr = _trunk_points(H, split_z, 0.36 if not C else 0.34, 0.185, lean_x, lean_y, 20, rng, wob=0.05)
    flute = {'n': 5, 'strength': 0.23, 'decay': 0.50, 'phase': 0.6}
    wb.tube(tp, tr, 16, v_per_m=0.72, u_repeat=1.0, flute=flute)
    # roots flaring from base
    nroots = 6 if not C else 7
    for ri in range(nroots):
        ang = 2 * math.pi * ri / nroots + rng.uniform(-0.25, 0.25)
        length = rng.uniform(0.85, 1.25) * (1.0 if not C else 1.08)
        pts = _root_points(ang, 0.22, 0.22 + length, z0=rng.uniform(0.18, 0.30), length=length, rng=rng)
        rads = [0.115, 0.10, 0.082, 0.064, 0.045, 0.026, 0.010]
        wb.tube(pts, rads, 8 if not C else 9, v_per_m=0.8)
    top_idx = len(tp) - 1
    trunk_top = tp[top_idx]
    pads = []
    scaffold_count = 3 if not C else 4
    base_az = rng.uniform(0, 2 * math.pi)
    scaffold_az = [base_az + 2 * math.pi * i / scaffold_count + rng.uniform(-0.18, 0.18) for i in range(scaffold_count)]
    sc_starts = []
    for i in range(scaffold_count):
        az0 = scaffold_az[i]
        rr = Vector((math.cos(az0), math.sin(az0), 0))
        sc_starts.append(trunk_top + rr * 0.035 + Vector((rng.uniform(-0.025, 0.025), rng.uniform(-0.025, 0.025), rng.uniform(-0.28, -0.20))))
    for si, az in enumerate(scaffold_az):
        radial = Vector((math.cos(az), math.sin(az), 0))
        elev = math.radians(rng.uniform(48, 61))
        L = rng.uniform(1.9, 2.45) * (1.0 if not C else 1.08) + 0.24
        spread = rng.uniform(0.44, 0.62) * (1.05 if C else 1.0)
        droop = rng.uniform(0.10, 0.18)
        pts, rads = _add_branch_curve(wb, sc_starts[si], radial * math.cos(elev) + Vector((0, 0, math.sin(elev))),
                                      L, 0.145 if not C else 0.138, 0.064, elev, spread, droop,
                                      10 if not C else 12, 12 if not C else 13, radial, rng=rng, vper=0.76)
        # pad at scaffold tip
        pads.append((pts[-1] + Vector((0, 0, rng.uniform(0.05, 0.18))), rng.uniform(0.55, 0.78) * (1.05 if C else 1.0)))
        # secondary branches off scaffold
        ns = 3 if not C else 4
        for bi in range(ns):
            t = 0.36 + 0.58 * (bi + rng.uniform(0.25, 0.75)) / ns
            idx = min(len(pts) - 2, int(t * (len(pts) - 1)))
            frac = t * (len(pts) - 1) - idx
            anchor = pts[idx].lerp(pts[idx + 1], frac)
            side_sign = 1.0 if (bi + si) % 2 == 0 else -1.0
            perp = Vector((-radial.y, radial.x, 0)) * side_sign
            sub_az = (perp * 0.65 + radial * rng.uniform(0.1, 0.45) + Vector((rng.uniform(-0.15, 0.15), rng.uniform(-0.15, 0.15), 0))).normalized()
            sub_elev = math.radians(rng.uniform(22, 44))
            sub_len = rng.uniform(0.95, 1.5) * (1.0 if not C else 1.06)
            sub_pts, _ = _add_branch_curve(wb, anchor, sub_az * math.cos(sub_elev) + Vector((0, 0, math.sin(sub_elev))),
                                           sub_len, 0.060, 0.024, sub_elev, rng.uniform(0.20, 0.40), rng.uniform(0.12, 0.25),
                                           7 if not C else 8, 7, sub_az, rng=rng, vper=0.9)
            pads.append((sub_pts[-1] + Vector((0, 0, rng.uniform(0.02, 0.15))), rng.uniform(0.46, 0.68)))
            nt = 2 if not C else 3
            for ti in range(nt):
                tt = 0.42 + 0.52 * (ti + rng.uniform(0.2, 0.8)) / nt
                j = min(len(sub_pts) - 2, int(tt * (len(sub_pts) - 1)))
                fr = tt * (len(sub_pts) - 1) - j
                a2 = sub_pts[j].lerp(sub_pts[j + 1], fr)
                turn = rng.uniform(-1.3, 1.3)
                ted = Vector((sub_az.x * math.cos(turn) - sub_az.y * math.sin(turn), sub_az.x * math.sin(turn) + sub_az.y * math.cos(turn), 0))
                t_elev = math.radians(rng.uniform(18, 42))
                t_len = rng.uniform(0.45, 0.8) * (1.0 if not C else 1.05)
                t_pts, _ = _add_branch_curve(wb, a2, ted * math.cos(t_elev) + Vector((0, 0, math.sin(t_elev))),
                                             t_len, 0.022, 0.0055, t_elev, rng.uniform(0.15, 0.35), rng.uniform(0.05, 0.16),
                                             5 if not C else 6, 5, ted, rng=rng, vper=1.0)
                pads.append((t_pts[-1] + Vector((0, 0, rng.uniform(0.0, 0.10))), rng.uniform(0.40, 0.62)))
    # distribute cards in foliage pads
    card_count = 0
    cards_per_pad_base = 14 if not C else 18
    for pi, (center, prad) in enumerate(pads):
        ncards = cards_per_pad_base + rng.randint(0, 5 if not C else 9)
        # pad ellipsoid: flattened umbrella shape
        pr = prad * (1.08 if not C else 1.10)
        radii = (pr * rng.uniform(0.95, 1.25), pr * rng.uniform(0.90, 1.20), pr * rng.uniform(0.46, 0.65))
        size_range = (0.43, 0.70) if not C else (0.42, 0.76)
        _add_foliage_pad(leaf, center, radii, ncards, size_range, rng)
        card_count += ncards
    # extra filling pads between secondary tips for C (airy but full)
    if C:
        for _ in range(8):
            az = rng.uniform(0, 2 * math.pi); rr = rng.uniform(0.8, 2.0)
            center = Vector((math.cos(az) * rr, math.sin(az) * rr, H * rng.uniform(0.58, 0.82)))
            _add_foliage_pad(leaf, center, (rng.uniform(0.42, 0.62), rng.uniform(0.42, 0.62), rng.uniform(0.24, 0.36)),
                             rng.randint(14, 20), (0.36, 0.58), rng)
            card_count += 18
    wood_mat = mats['bark_acacia']
    leaf_mat = mats['leaf_acacia']
    wob = make_mesh_object(name + '_Wood', wb.verts, wb.faces, wb.fuvs, wood_mat, coll, smooth=True)
    finalize_mesh(wob.data)
    wob.location = base_loc
    lob = make_mesh_object(name + '_Leaves', leaf.verts, leaf.faces, leaf.fuvs, leaf_mat, coll, smooth=False,
                           attr=leaf.colors, attr_name='LeafTint')
    lob.location = base_loc
    return {'wood': wob, 'leaves': lob, 'cards': card_count, 'pads': len(pads),
            'wood_verts': len(wb.verts), 'wood_tris': sum(len(f) - 2 for f in wb.faces),
            'leaf_verts': len(leaf.verts), 'leaf_tris': len(leaf.faces) * 2}

def build_alder(quality, mats, coll, name='RD3_Alder', base_loc=(0, 0, 0), seed=8202):
    rng = random.Random(seed)
    C = (quality == 'C')
    wb = WoodBuilder(); leaf = LeafBuilder()
    H = 6.85; Htrunk = 6.15
    tp, tr = _trunk_points(H, Htrunk, 0.30 if not C else 0.28, 0.022, 0.28, 0.12, 24, rng, wob=0.07)
    flute = {'n': 5, 'strength': 0.19, 'decay': 0.42, 'phase': 1.7}
    wb.tube(tp, tr, 14, v_per_m=0.65, u_repeat=1.0, flute=flute)
    for ri in range(5 if not C else 6):
        ang = 2 * math.pi * ri / (5 if not C else 6) + rng.uniform(-0.3, 0.3)
        length = rng.uniform(0.65, 1.0) * (1.0 if not C else 1.08)
        pts = _root_points(ang, 0.19, 0.19 + length, z0=rng.uniform(0.14, 0.24), length=length, rng=rng)
        rads = [0.095, 0.082, 0.066, 0.050, 0.034, 0.019, 0.008]
        wb.tube(pts, rads, 8 if not C else 9, v_per_m=0.8)
    pads = []
    def trunk_point_at(z):
        t = max(0.0, min(1.0, (z + 0.18) / (Htrunk + 0.18)))
        idx = t * (len(tp) - 1); i = min(len(tp) - 2, int(idx)); fr = idx - i
        return tp[i].lerp(tp[i + 1], fr), t
    tiers = 8 if not C else 10
    z0 = 1.85; z1 = 5.65
    golden = 2.39996323
    for ti in range(tiers):
        z = z0 + (z1 - z0) * (ti / float(tiers - 1)) ** 0.95 + rng.uniform(-0.08, 0.08)
        tpos, t = trunk_point_at(z)
        frac_up = ti / float(max(1, tiers - 1))
        nb = 3 if not C else 4
        if frac_up > 0.86: nb = 2
        for bi in range(nb):
            az = ti * golden + bi * (2 * math.pi / nb) + rng.uniform(-0.25, 0.25)
            radial = Vector((math.cos(az), math.sin(az), 0))
            elev = math.radians(rng.uniform(28, 48) + 6 * (1 - frac_up))
            L = rng.uniform(0.75, 1.55) * (1.05 - 0.35 * frac_up) * (1.0 if not C else 1.06)
            r0 = max(0.022, 0.058 * (1.0 - 0.55 * frac_up)) if not C else max(0.020, 0.054 * (1.0 - 0.55 * frac_up))
            pts, rads = _add_branch_curve(wb, tpos, radial * math.cos(elev) + Vector((0, 0, math.sin(elev))),
                                          L, r0, 0.010, elev, rng.uniform(0.14, 0.30), rng.uniform(-0.02, 0.08),
                                          6 if not C else 7, 7 if not C else 8, radial, up_curve=0.16, rng=rng, vper=0.9)
            pads.append((pts[-1] + Vector((0, 0, rng.uniform(0.0, 0.10))), rng.uniform(0.36, 0.55)))
            nt = 2 if not C else 3
            for k in range(nt):
                tt = 0.45 + 0.45 * (k + rng.uniform(0.2, 0.8)) / nt
                j = min(len(pts) - 2, int(tt * (len(pts) - 1)))
                fr = tt * (len(pts) - 1) - j
                a2 = pts[j].lerp(pts[j + 1], fr)
                turn = rng.uniform(-1.1, 1.1)
                ted = Vector((radial.x * math.cos(turn) - radial.y * math.sin(turn), radial.x * math.sin(turn) + radial.y * math.cos(turn), 0))
                te = math.radians(rng.uniform(20, 45))
                tl = rng.uniform(0.35, 0.62) * (1.0 if not C else 1.05)
                tp2, _ = _add_branch_curve(wb, a2, ted * math.cos(te) + Vector((0, 0, math.sin(te))),
                                           tl, 0.016, 0.0045, te, rng.uniform(0.1, 0.25), rng.uniform(0.0, 0.10),
                                           5 if not C else 6, 5, ted, up_curve=0.12, rng=rng, vper=1.0)
                pads.append((tp2[-1] + Vector((0, 0, rng.uniform(0.0, 0.08))), rng.uniform(0.32, 0.50)))
                if C and rng.random() < 0.55:
                    # small tertiary twig + tiny pad
                    j2 = min(len(tp2) - 2, len(tp2) // 2)
                    a3 = tp2[j2]
                    turn2 = rng.uniform(-1.4, 1.4)
                    ted2 = Vector((ted.x * math.cos(turn2) - ted.y * math.sin(turn2), ted.x * math.sin(turn2) + ted.y * math.cos(turn2), 0))
                    te2 = math.radians(rng.uniform(15, 40)); tl2 = rng.uniform(0.25, 0.42)
                    tp3, _ = _add_branch_curve(wb, a3, ted2 * math.cos(te2) + Vector((0, 0, math.sin(te2))),
                                               tl2, 0.009, 0.0035, te2, 0.15, 0.02, 4, 4, ted2, rng=rng, vper=1.0)
                    pads.append((tp3[-1], rng.uniform(0.26, 0.40)))
    # terminal leader pad
    pads.append((tp[-1] + Vector((0, 0, 0.05)), 0.42 if not C else 0.48))
    card_count = 0
    base_cards = 12 if not C else 18
    for center, prad in pads:
        ncards = base_cards + rng.randint(0, 4 if not C else 8)
        radii = (prad * rng.uniform(0.9, 1.2), prad * rng.uniform(0.9, 1.2), prad * rng.uniform(0.55, 0.8))
        _add_foliage_pad(leaf, center, radii, ncards, (0.36, 0.58) if not C else (0.35, 0.62), rng)
        card_count += ncards
    wood_mat = mats['bark_alder']; leaf_mat = mats['leaf_alder']
    wob = make_mesh_object(name + '_Wood', wb.verts, wb.faces, wb.fuvs, wood_mat, coll, smooth=True)
    finalize_mesh(wob.data); wob.location = base_loc
    lob = make_mesh_object(name + '_Leaves', leaf.verts, leaf.faces, leaf.fuvs, leaf_mat, coll, smooth=False,
                           attr=leaf.colors, attr_name='LeafTint')
    lob.location = base_loc
    return {'wood': wob, 'leaves': lob, 'cards': card_count, 'pads': len(pads),
            'wood_verts': len(wb.verts), 'wood_tris': sum(len(f) - 2 for f in wb.faces),
            'leaf_verts': len(leaf.verts), 'leaf_tris': len(leaf.faces) * 2}
