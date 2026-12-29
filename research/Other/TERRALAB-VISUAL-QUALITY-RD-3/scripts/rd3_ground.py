# TERRALAB-VISUAL-QUALITY-RD-3: terrain, rocks, pebbles, grass/flowers (B and C).
import bpy, bmesh, math, random
from mathutils import Vector
import rd3_lib as L
import rd3_layout as LY

def make_terrain(coll, material, nx=156, ny=136):
    x0, x1, y0, y1 = -19.0, 19.0, -9.5, 19.0
    verts = []; faces = []; cols = []
    for iy in range(ny + 1):
        y = y0 + (y1 - y0) * iy / ny
        for ix in range(nx + 1):
            x = x0 + (x1 - x0) * ix / nx
            z = LY.ground_height(x, y)
            verts.append((x, y, z))
            cols.append((LY.soil_weight(x, y), 0.0, 0.0, 1.0))
    for iy in range(ny):
        for ix in range(nx):
            a = iy * (nx + 1) + ix
            faces.append((a, a + 1, a + nx + 2, a + nx + 1))
    me = bpy.data.meshes.new('RD3_Ground_mesh')
    me.from_pydata(verts, [], faces); me.update()
    me.materials.append(material)
    for p in me.polygons: p.use_smooth = True
    uv = me.uv_layers.new(name='UVMap')
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            x, y = verts[vi][0], verts[vi][1]
            uv.data[li].uv = (x / 2.75, y / 2.75)
    cattr = me.color_attributes.new(name='GroundMask', type='FLOAT_COLOR', domain='CORNER')
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            cattr.data[li].color = cols[vi]
    ob = bpy.data.objects.new('RD3_Ground', me)
    coll.objects.link(ob)
    return ob

def make_rock(name, center, radii, seed, coll, material, sink=0.08, subdiv=3, rot_z=0.0, moss_bias=0.55, uv_scale=1.4):
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=subdiv, radius=1.0)
    rnd = random.Random(seed)
    ph = [rnd.uniform(0, 6.28) for _ in range(6)]
    verts = []; normals = []
    for v in bm.verts:
        p = v.co.normalized()
        s = 1.0 + 0.16 * math.sin(p.x * 5.3 + ph[0]) + 0.12 * math.cos(p.y * 6.1 + ph[1]) \
            + 0.10 * math.sin(p.z * 7.4 + p.x * 3.1 + ph[2]) + 0.05 * math.sin(p.x * 13.0 + p.y * 11.0 + ph[3])
        # somewhat faceted blockiness
        s *= 1.0 + 0.07 * math.cos(p.x * 2.2 + p.y * 1.8 + ph[4])
        q = Vector((p.x * radii[0] * s, p.y * radii[1] * s, p.z * radii[2] * s))
        verts.append((q.x, q.y, q.z)); normals.append(p)
    bm.free()
    zmin = min(p[2] for p in verts)
    verts = [(p[0], p[1], p[2] - zmin) for p in verts]
    me = bpy.data.meshes.new(name + '_mesh')
    me.from_pydata(verts, [], [])
    bm = bmesh.new()
    for p in verts: bm.verts.new(p)
    bm.verts.ensure_lookup_table()
    # rebuild ico topology via bmesh create_icosphere is easier; redo deformed ico directly in bm
    bm.free()
    bm2 = bmesh.new()
    bmesh.ops.create_icosphere(bm2, subdivisions=subdiv, radius=1.0)
    for i, v in enumerate(bm2.verts):
        p = v.co.normalized()
        s = 1.0 + 0.16 * math.sin(p.x * 5.3 + ph[0]) + 0.12 * math.cos(p.y * 6.1 + ph[1]) \
            + 0.10 * math.sin(p.z * 7.4 + p.x * 3.1 + ph[2]) + 0.05 * math.sin(p.x * 13.0 + p.y * 11.0 + ph[3])
        s *= 1.0 + 0.07 * math.cos(p.x * 2.2 + p.y * 1.8 + ph[4])
        v.co = Vector((p.x * radii[0] * s, p.y * radii[1] * s, p.z * radii[2] * s))
    zmin = min(v.co.z for v in bm2.verts)
    for v in bm2.verts: v.co.z -= zmin
    bmesh.ops.recalc_face_normals(bm2, faces=bm2.faces)
    me = bpy.data.meshes.new(name + '_mesh')
    bm2.to_mesh(me); bm2.free(); me.update()
    me.materials.append(material)
    for p in me.polygons: p.use_smooth = True
    uv = me.uv_layers.new(name='UVMap')
    cattr = me.color_attributes.new(name='MossMask', type='FLOAT_COLOR', domain='CORNER')
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            p = me.vertices[vi].co
            # spherical-ish UV + planar fallback
            dirv = Vector((p.x / max(radii[0], 1e-4), p.y / max(radii[1], 1e-4), p.z / max(radii[2], 1e-4)))
            if dirv.length > 1e-5: dirv.normalize()
            u = (math.atan2(dirv.y, dirv.x) / (2 * math.pi) + 0.5) * uv_scale
            vv = (math.asin(max(-1.0, min(1.0, dirv.z))) / math.pi + 0.5) * uv_scale
            uv.data[li].uv = (u, vv)
            nz = poly.normal.z
            height_f = p.z / max(1e-4, max(vv2[2] for vv2 in [poly.center])) if False else 0.5
            topf = max(0.0, min(1.0, (p.z / (2.0 * radii[2]))))
            noise = 0.5 + 0.5 * math.sin(p.x * 4.1 + p.y * 3.7 + seed)
            moss = max(0.0, min(1.0, ((nz + 0.15) * 1.15 + (topf - 0.25) * 0.7 + (noise - 0.5) * 0.8) * moss_bias))
            cattr.data[li].color = (moss, 0.0, 0.0, 1.0)
    ob = bpy.data.objects.new(name, me)
    coll.objects.link(ob)
    ob.location = (center[0], center[1], LY.ground_height(center[0], center[1]) - sink)
    ob.rotation_euler = (0.0, 0.0, math.radians(rot_z))
    return ob

def make_pebbles(coll, material, seed=9303, count=48):
    rng = random.Random(seed)
    bm = bmesh.new()
    # build per pebble into combined arrays
    verts = []; faces = []; uvs = []; moss = []
    # use cached unit icosphere topology
    base_bm = bmesh.new(); bmesh.ops.create_icosphere(base_bm, subdivisions=1, radius=1.0)
    base_bm.verts.ensure_lookup_table(); base_bm.verts.index_update()
    bp = [(v.co.x, v.co.y, v.co.z) for v in base_bm.verts]
    bf = [tuple(v.index for v in f.verts) for f in base_bm.faces]
    base_bm.free()
    placed = 0; tries = 0
    while placed < count and tries < 3000:
        tries += 1
        x = rng.uniform(-7.2, 7.2); y = rng.uniform(-6.8, 7.2)
        sw = LY.soil_weight(x, y)
        if sw < 0.45 and rng.random() < 0.85:
            continue
        r = rng.uniform(0.035, 0.115) * (1.3 if sw > 0.6 else 0.8)
        z0 = LY.ground_height(x, y) + r * 0.18
        rx, ry, rz = r * rng.uniform(0.8, 1.3), r * rng.uniform(0.7, 1.1), r * rng.uniform(0.45, 0.75)
        ang = rng.uniform(0, 6.28)
        ca, sa = math.cos(ang), math.sin(ang)
        o = len(verts)
        for (px, py, pz) in bp:
            qx, qy = px * rx, py * ry
            verts.append((x + qx * ca - qy * sa, y + qx * sa + qy * ca, z0 + pz * rz))
            uvs.append((0.5 + px * 0.35, 0.5 + pz * 0.35))
            moss.append((max(0.0, pz) * 0.25, 0, 0))
        for f in bf:
            faces.append(tuple(o + i for i in f))
        placed += 1
    me = bpy.data.meshes.new('RD3_Pebbles_mesh')
    me.from_pydata(verts, [], faces); me.update()
    bm2 = bmesh.new(); bm2.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm2, faces=bm2.faces); bm2.to_mesh(me); bm2.free(); me.update()
    me.materials.append(material)
    for p in me.polygons: p.use_smooth = True
    uv = me.uv_layers.new(name='UVMap')
    cattr = me.color_attributes.new(name='MossMask', type='FLOAT_COLOR', domain='CORNER')
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            uv.data[li].uv = uvs[vi]
            m = moss[vi][0]
            cattr.data[li].color = (m, 0, 0, 1)
    ob = bpy.data.objects.new('RD3_Pebbles', me)
    coll.objects.link(ob)
    return ob

def make_grass_material(name, translucency=0.24, rough=0.55):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = False
    nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = L._n(nt, 'ShaderNodeOutputMaterial', 520, 0)
    bsdf = L._n(nt, 'ShaderNodeBsdfPrincipled', 120, 120)
    L._set(bsdf, 'Roughness', rough); L._set(bsdf, 'Metallic', 0.0); L._set(bsdf, 'Specular IOR Level', 0.25)
    attr = L._n(nt, 'ShaderNodeVertexColor', -520, 160); attr.layer_name = 'GrassTint'
    # slight tip warmth / variation via RGB curves not needed; vertex colors already linear
    nt.links.new(attr.outputs['Color'], bsdf.inputs['Base Color'])
    trans = L._n(nt, 'ShaderNodeBsdfTranslucent', 120, -160)
    warm = L._n(nt, 'ShaderNodeMixRGB', -180, -140); warm.blend_type = 'MULTIPLY'; warm.inputs['Fac'].default_value = 1.0
    warm.inputs['Color2'].default_value = (1.18, 1.22, 0.72, 1)
    nt.links.new(attr.outputs['Color'], warm.inputs['Color1'])
    nt.links.new(warm.outputs['Color'], trans.inputs['Color'])
    mix = L._n(nt, 'ShaderNodeMixShader', 320, 0); mix.inputs['Fac'].default_value = translucency
    nt.links.new(bsdf.outputs['BSDF'], mix.inputs[1]); nt.links.new(trans.outputs['BSDF'], mix.inputs[2])
    nt.links.new(mix.outputs['Shader'], out.inputs['Surface'])
    return m

def _grass_color(rng, kind='green'):
    if kind == 'dry':
        root = (0.055, 0.080, 0.024); tip = (0.36, 0.31, 0.115)
    elif kind == 'blue':
        root = (0.030, 0.065, 0.032); tip = (0.17, 0.29, 0.13)
    elif kind == 'warm':
        root = (0.045, 0.075, 0.020); tip = (0.34, 0.36, 0.12)
    else:
        root = (0.032, 0.064, 0.020); tip = (0.21, 0.33, 0.095)
    h = rng.uniform(0.88, 1.12); w = rng.uniform(0.9, 1.1)
    return tuple(c * h for c in root), tuple(c * w for c in tip)

def _add_blade(verts, faces, fcols, base, az, elev, length, width, lean, droop, twist, col_root, col_tip, rng, seg=4, fold=.22):
    out = Vector((math.cos(az), math.sin(az), 0.0))
    side = Vector((-math.sin(az), math.cos(az), 0.0))
    up = Vector((0.0, 0.0, 1.0))
    b = Vector(base)
    rows = seg + 1
    start = len(verts)
    for k in range(rows):
        t = k / float(seg)
        rr = length * (math.cos(elev) * t + lean * (t ** 1.75))
        zz = length * (math.sin(elev) * t - droop * (t ** 2.1))
        # occasional twist on side axis
        tw = twist * t
        sdir = side * math.cos(tw) + up * math.sin(tw) * 0.35
        centre = b + out * rr + up * max(-0.015, zz)
        prof = max(0.025, (1.0 - t ** 2.35) * (0.62 + 0.38 * math.sin(math.pi * min(1.0, t * 1.55))))
        w = width * prof
        for j, a in enumerate((-1.0, 0.0, 1.0)):
            h = (1.0 - abs(a)) * fold * w
            p = centre + sdir * (a * 0.5 * w) + up * h
            verts.append((p.x, p.y, p.z))
    for k in range(seg):
        r0 = start + k * 3; r1 = r0 + 3
        # quads, with vertex colors approximated per corner by row t
        t0 = k / float(seg); t1 = (k + 1) / float(seg)
        c0 = tuple(col_root[i] + (col_tip[i] - col_root[i]) * (t0 ** 0.85) for i in range(3))
        c1 = tuple(col_root[i] + (col_tip[i] - col_root[i]) * (t1 ** 0.85) for i in range(3))
        faces.append((r0, r1, r1 + 1, r0 + 1)); fcols.append([c0, c1, c1, c0])
        faces.append((r0 + 1, r1 + 1, r1 + 2, r0 + 2)); fcols.append([c0, c1, c1, c0])

def _add_seed_head(verts, faces, fcols, base, az, height, rng):
    out = Vector((math.cos(az), math.sin(az), 0.0))
    up = Vector((0, 0, 1))
    # thin stem
    stem_w = 0.004
    pts = [Vector(base) + out * (height * 0.06 * t) + up * (height * t) for t in (0, 0.4, 0.7, 1.0)]
    for i in range(3):
        a = pts[i]; b = pts[i + 1]
        side = Vector((-out.y, out.x, 0)) * stem_w * (1.0 - 0.4 * i / 3.0)
        o = len(verts)
        verts.extend([tuple(a - side), tuple(a + side), tuple(b + side), tuple(b - side)])
        faces.append((o, o + 1, o + 2, o + 3))
        col = (0.11, 0.14, 0.055)
        fcols.append([col, col, col, col])
    # grains / seeds cluster
    top = pts[-1]
    col = (0.34, 0.27, 0.13)
    col2 = (0.26, 0.28, 0.12)
    for g in range(7):
        off = Vector((rng.uniform(-0.045, 0.045), rng.uniform(-0.045, 0.045), rng.uniform(-0.02, 0.07)))
        c = top + off
        s = rng.uniform(0.016, 0.028)
        # octahedron-ish grain
        o = len(verts)
        verts.extend([tuple(c + Vector((0, 0, s))), tuple(c + Vector((s, 0, 0))), tuple(c + Vector((0, s, 0))),
                      tuple(c + Vector((-s, 0, 0))), tuple(c + Vector((0, -s, 0))), tuple(c + Vector((0, 0, -s)))])
        for f in ((0, 1, 2), (0, 2, 3), (0, 3, 4), (0, 4, 1), (5, 2, 1), (5, 3, 2), (5, 4, 3), (5, 1, 4)):
            faces.append(tuple(o + i for i in f))
            cc = col if g % 2 else col2
            fcols.append([cc, cc, cc])

def _add_flower(verts, faces, fcols, base, az, height, rng):
    out = Vector((math.cos(az), math.sin(az), 0.0))
    up = Vector((0, 0, 1))
    side = Vector((-out.y, out.x, 0))
    top = Vector(base) + out * (height * 0.10) + up * height
    stem_col = (0.075, 0.13, 0.055)
    for i in range(3):
        t0 = i / 3.0; t1 = (i + 1) / 3.0
        a = Vector(base) + up * (height * t0); b = Vector(base) + up * (height * t1)
        sw = 0.004
        o = len(verts)
        verts.extend([tuple(a - side * sw), tuple(a + side * sw), tuple(b + side * sw), tuple(b - side * sw)])
        faces.append((o, o + 1, o + 2, o + 3)); fcols.append([stem_col] * 4)
    petal_cols = [(0.68, 0.66, 0.54), (0.72, 0.62, 0.34), (0.56, 0.54, 0.68), (0.76, 0.74, 0.66), (0.64, 0.70, 0.54)]
    pc = rng.choice(petal_cols)
    center_col = (0.56, 0.42, 0.10)
    npet = rng.choice((5, 6, 7))
    for k in range(npet):
        a = 2 * math.pi * k / npet + rng.uniform(-0.15, 0.15)
        radial = Vector((math.cos(a), math.sin(a), 0))
        tang = Vector((-math.sin(a), math.cos(a), 0))
        p0 = top + radial * 0.012
        p1 = top + radial * (0.028 + rng.uniform(0, .008))
        w = 0.022 + rng.uniform(0, .008)
        o = len(verts)
        verts.extend([tuple(p0), tuple(p1 - tang * w * .5), tuple(p1 + radial * 0.02), tuple(p1 + tang * w * .5)])
        faces.append((o, o + 1, o + 2, o + 3))
        c = tuple(min(1.0, x * rng.uniform(.92, 1.08)) for x in pc)
        fcols.append([c, c, c, c])
    # centre
    o = len(verts)
    r = 0.015
    verts.extend([tuple(top + up * r), tuple(top + Vector((r, 0, 0))), tuple(top + Vector((0, r, 0))),
                  tuple(top + Vector((-r, 0, 0))), tuple(top + Vector((0, -r, 0)))])
    for f in ((0, 1, 2), (0, 2, 3), (0, 3, 4), (0, 4, 1)):
        faces.append(tuple(o + i for i in f)); fcols.append([center_col] * 3)

def make_grass(coll, material, quality='B', seed=5505):
    rng = random.Random(seed)
    C = (quality == 'C')
    verts = []; faces = []; fcols = []
    target_clumps = 1550 if not C else 2600
    placed = 0; tries = 0
    xmin, xmax, ymin, ymax = -9.0, 9.5, -6.8, 8.2
    kinds = ['turf', 'meadow', 'sedge', 'flower']
    while placed < target_clumps and tries < target_clumps * 25:
        tries += 1
        x = rng.uniform(xmin, xmax); y = rng.uniform(ymin, ymax)
        if y > 7.1: continue
        d = LY.grass_density(x, y)
        if rng.random() > d: continue
        z = LY.ground_height(x, y) - 0.008
        r = rng.random()
        if r < 0.42: kind = 'turf'
        elif r < 0.78: kind = 'meadow'
        elif r < 0.94: kind = 'sedge'
        else: kind = 'flower'
        clump_scale = 0.85 + 0.35 * d + rng.uniform(-0.15, 0.25)
        pal = rng.choice(['green', 'green', 'green', 'warm', 'blue', rng.choice(['dry', 'warm'])])
        rootc, tipc = _grass_color(rng, pal)
        if kind == 'turf':
            nblades = rng.randint(9, 14) if not C else rng.randint(12, 18)
            maxL, maxW = (0.17, 0.28) if not C else (0.17, 0.32)
            wrange = (0.011, 0.019); leanr = (0.20, 0.50)
        elif kind == 'meadow':
            nblades = rng.randint(10, 15) if not C else rng.randint(13, 19)
            maxL, maxW = (0.30, 0.58) if not C else (0.30, 0.66)
            wrange = (0.013, 0.025) if not C else (0.014, 0.029); leanr = (0.25, 0.62)
        elif kind == 'sedge':
            nblades = rng.randint(8, 12) if not C else rng.randint(10, 15)
            maxL, maxW = (0.24, 0.45) if not C else (0.24, 0.52)
            wrange = (0.024, 0.042); leanr = (0.32, 0.70)
        else:
            nblades = rng.randint(8, 11) if not C else rng.randint(10, 14)
            maxL, maxW = (0.22, 0.40); wrange = (0.012, 0.020); leanr = (0.20, 0.45)
        for b in range(nblades):
            az = 2 * math.pi * rng.random()
            rad = rng.uniform(0.0, 0.16) * clump_scale
            bx = x + math.cos(az) * rad; by = y + math.sin(az) * rad
            bz = LY.ground_height(bx, by) - 0.008
            elev = math.radians(rng.uniform(62, 86) if kind != 'sedge' else rng.uniform(55, 80))
            Lb = rng.uniform(maxL * 0.65, maxL) * clump_scale
            Wb = rng.uniform(wrange[0], wrange[1]) * clump_scale
            lean = rng.uniform(*leanr) * (1.0 if not C else 1.08)
            droop = rng.uniform(0.10, 0.42) if kind != 'sedge' else rng.uniform(0.16, 0.45)
            twist = rng.uniform(-0.6, 0.6)
            cr = tuple(c * rng.uniform(0.85, 1.12) for c in rootc)
            ct = tuple(c * rng.uniform(0.86, 1.15) for c in tipc)
            _add_blade(verts, faces, fcols, (bx, by, bz), az + rng.uniform(-0.5, 0.5), elev, Lb, Wb, lean, droop, twist,
                       cr, ct, rng, seg=4 if not C else 5, fold=0.22)
        if kind == 'flower' or (C and rng.random() < 0.10):
            nfl = rng.randint(1, 2) if not C else rng.randint(1, 3)
            for _ in range(nfl):
                a = rng.uniform(0, 6.28); rad = rng.uniform(0.02, 0.12)
                px, py = x + math.cos(a) * rad, y + math.sin(a) * rad
                _add_flower(verts, faces, fcols, (px, py, LY.ground_height(px, py) - 0.005), a,
                            rng.uniform(0.22, 0.36) * clump_scale, rng)
        if kind == 'meadow' and rng.random() < (0.16 if not C else 0.24):
            a = rng.uniform(0, 6.28); rad = rng.uniform(0.02, 0.12)
            px, py = x + math.cos(a) * rad, y + math.sin(a) * rad
            _add_seed_head(verts, faces, fcols, (px, py, LY.ground_height(px, py) - 0.005), a,
                           rng.uniform(0.34, 0.48) * clump_scale, rng)
        placed += 1
    me = bpy.data.meshes.new('RD3_Grass_mesh')
    me.from_pydata(verts, [], faces); me.update()
    me.materials.append(material)
    for p in me.polygons: p.use_smooth = True
    cattr = me.color_attributes.new(name='GrassTint', type='FLOAT_COLOR', domain='CORNER')
    # fcols aligned with input faces; mesh.validate may have dropped nothing
    ci = 0
    for pi, poly in enumerate(me.polygons):
        fc = fcols[pi] if pi < len(fcols) else [(0.1, 0.2, 0.05)]
        for k, li in enumerate(poly.loop_indices):
            c = fc[k % len(fc)]
            cattr.data[li].color = (c[0], c[1], c[2], 1.0)
    ob = bpy.data.objects.new('RD3_Grass', me)
    coll.objects.link(ob)
    return ob, {'clumps': placed, 'verts': len(verts), 'tris': sum(len(f) - 2 for f in faces)}
