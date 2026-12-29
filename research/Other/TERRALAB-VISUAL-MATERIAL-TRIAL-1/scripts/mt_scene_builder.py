# TERRALAB-VISUAL-MATERIAL-TRIAL-1: scene geometry builders (APPROXIMATION).
import bpy, bmesh, math, random
from mathutils import Vector
import mt_owner_materials as M
import mt_tree_geometry as TG

def ground_height(x, y):
    return 0.035 * math.sin(x * 0.7 + y * 0.4) + 0.020 * math.cos(y * 1.1 - x * 0.3)

def _color_attr_from_verts(me, attr_name, per_vertex_colors):
    col = me.color_attributes.new(name=attr_name, type='FLOAT_COLOR', domain='CORNER')
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            c = per_vertex_colors[vi]
            col.data[li].color = (c[0], c[1], c[2], 1.0)

def make_ground(coll, nx=150, ny=120):
    x0, x1, y0, y1 = -14.0, 14.0, -10.5, 11.5
    verts, faces, cols = [], [], []
    for iy in range(ny + 1):
        y = y0 + (y1 - y0) * iy / ny
        for ix in range(nx + 1):
            x = x0 + (x1 - x0) * ix / nx
            z = ground_height(x, y)
            verts.append((x, y, z))
            cols.append(M.eval_meadow((x, y), z, (1.0, 1.0, 1.0)))
    for iy in range(ny):
        for ix in range(nx):
            a = iy * (nx + 1) + ix
            faces.append((a, a + 1, a + nx + 2, a + nx + 1))
    me = bpy.data.meshes.new('MT_Ground_mesh')
    me.from_pydata(verts, [], faces)
    me.update()
    for p in me.polygons:
        p.use_smooth = True
    ob = bpy.data.objects.new('MT_Ground', me)
    coll.objects.link(ob)
    _color_attr_from_verts(me, 'MT_Base', cols)
    return ob

def _add_blade(verts, faces, fmats, uvs_per_vert, base, az, elev, H, W, curve, droop,
               twist, mat_idx, rng, segments=3):
    out = Vector((math.cos(az), math.sin(az), 0.0))
    side = Vector((-math.sin(az), math.cos(az), 0.0))
    up = Vector((0.0, 0.0, 1.0))
    base = Vector(base)
    rows = segments + 1
    start = len(verts)
    for k in range(rows):
        t = k / float(segments)
        tw = twist * t
        sdir = side * math.cos(tw) + up * math.sin(tw)
        reach = H * curve * (t ** 1.55) * math.cos(max(0.15, elev))
        rise = H * (math.sin(elev) * t - droop * t * t)
        centre = base + out * reach + up * max(-0.02, rise)
        # width profile: narrow base, widest 35%, pointed tip
        prof = math.sin(math.pi * (0.08 + 0.92 * t) ** 0.72) if t < 1.0 else 0.04
        prof = max(0.035, prof)
        w = W * prof
        for j, a in enumerate((-1.0, 0.0, 1.0)):
            fold = (1.0 - abs(a)) * 0.7 * w
            p = centre + sdir * (a * 0.5 * w) + up * fold
            verts.append((p.x, p.y, p.z))
            uvs_per_vert.append((0.5 + 0.5 * a, t))
    for k in range(segments):
        a = start + k * 3
        b = a + 3
        faces.extend([(a, b, b + 1), (a, b + 1, a + 1),
                      (a + 1, b + 1, b + 2), (a + 1, b + 2, a + 2)])
        fmats.extend([mat_idx] * 4)

def make_grass(coll, seed=4242, sparse_count=16, dense_count=58):
    rng = random.Random(seed)
    verts, faces, fmats, uvs = [], [], [], []
    placed = {'sparse': 0, 'dense': 0, 'variants': [0, 0, 0]}
    def add_clump(cx, cy, sparse):
        z = ground_height(cx, cy) - 0.005
        r = rng.random()
        variant = 0 if r < 0.74 else (1 if r < 0.92 else 2)
        placed['variants'][variant] += 1
        if variant == 0:
            nblades = rng.randint(7, 10)
            baseH = rng.uniform(0.21, 0.30)
            baseW = rng.uniform(0.014, 0.020)
            spread = rng.uniform(0.16, 0.27)
        elif variant == 1:
            nblades = rng.randint(7, 9)
            baseH = rng.uniform(0.25, 0.34)
            baseW = rng.uniform(0.018, 0.026)
            spread = rng.uniform(0.18, 0.28)
        else:
            nblades = rng.randint(9, 13)
            baseH = rng.uniform(0.52, 0.72)
            baseW = rng.uniform(0.026, 0.038)
            spread = rng.uniform(0.26, 0.38)
        if sparse:
            nblades = max(5, nblades - 2)
            baseH *= 0.92
        for b in range(nblades):
            az = 2.0 * math.pi * b / nblades + rng.uniform(-0.35, 0.35)
            elev = math.radians(rng.uniform(58, 82) if variant < 2 else rng.uniform(62, 80))
            rad = rng.uniform(0.015, 0.075) * (spread / 0.22)
            bx = cx + math.cos(az) * rad
            by = cy + math.sin(az) * rad
            bz = ground_height(bx, by) - 0.005
            Hh = baseH * rng.uniform(0.75, 1.15) * (0.80 + 0.35 * sparse)
            Ww = baseW * rng.uniform(0.8, 1.2)
            curve = rng.uniform(0.25, 0.55) if variant < 2 else rng.uniform(0.16, 0.38)
            droop = rng.uniform(0.08, 0.30) if variant < 2 else rng.uniform(0.05, 0.20)
            _add_blade(verts, faces, fmats, uvs, (bx, by, bz), az, elev, Hh, Ww,
                       curve, droop, rng.uniform(-0.5, 0.5), variant, rng, segments=3)
    # sparse left ellipse, dense right ellipse, bare soil strip between and around
    for i in range(sparse_count):
        ang = rng.uniform(0, 2 * math.pi); rr = math.sqrt(rng.random()) * 0.94
        add_clump(-1.25 + math.cos(ang) * 0.95 * rr, -2.15 + math.sin(ang) * 0.88 * rr, True)
        placed['sparse'] += 1
    for i in range(dense_count):
        ang = rng.uniform(0, 2 * math.pi); rr = math.sqrt(rng.random()) * 0.97
        add_clump(1.25 + math.cos(ang) * 1.02 * rr, -2.15 + math.sin(ang) * 0.91 * rr, False)
        placed['dense'] += 1
    me = bpy.data.meshes.new('MT_Grass_mesh')
    me.from_pydata(verts, [], faces)
    me.update()
    for p in me.polygons:
        p.use_smooth = False
    uv_layer = me.uv_layers.new(name='UVMap')
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            uv_layer.data[li].uv = uvs[vi]
    cols = []
    for vi, p in enumerate(verts):
        uv_y = uvs[vi][1]
        wx, wy = p[0], p[1]
        n1 = M.st_n(wx * 1.7, wy * 1.5)
        n2 = M.st_n(wx * 5.3 + 3.1, wy * 4.7 + 3.1)
        tip = M.smoothstep(0.15, 0.90, uv_y)
        accent_mix = max(0.0, min(1.0, tip * 0.85 + (n1 - 0.5) * 0.55 + (n2 - 0.5) * 0.22))
        cols.append((accent_mix, 0.80 + 0.35 * n2, 0.0))
    _color_attr_from_verts(me, 'MT_Base', cols)
    for i in range(len(me.polygons)):
        me.polygons[i].material_index = fmats[i] % 3
    ob = bpy.data.objects.new('MT_Grass', me)
    coll.objects.link(ob)
    return ob, placed

def make_box(name, center, dims, coll, material, bevel=0.012, cuts=0):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    if cuts > 0:
        bmesh.ops.subdivide_edges(bm, edges=list(bm.edges), cuts=cuts, use_grid_fill=True)
    sx, sy, sz = dims
    for v in bm.verts:
        v.co.x *= sx; v.co.y *= sy; v.co.z = (v.co.z + 0.5) * sz
    me = bpy.data.meshes.new(name + '_mesh')
    bm.to_mesh(me); bm.free(); me.update()
    ob = bpy.data.objects.new(name, me)
    coll.objects.link(ob)
    ob.location = center
    me.materials.append(material)
    if bevel > 0:
        mod = ob.modifiers.new('MT_Bevel', 'BEVEL')
        mod.width = bevel; mod.segments = 2; mod.limit_method = 'ANGLE'
        mod.angle_limit = math.radians(28.0)
        bpy.context.view_layer.objects.active = ob
        ob.select_set(True)
        bpy.ops.object.modifier_apply(modifier=mod.name)
        ob.select_set(False)
    return ob

def paint_mineral_plate(ob, tint, cut=0.0, damage=0.0, oxidation=0.0):
    bpy.context.view_layer.update()
    mw = ob.matrix_world.copy()
    me = ob.data
    col = me.color_attributes.get('MT_Base') or me.color_attributes.new(name='MT_Base', type='FLOAT_COLOR', domain='CORNER')
    cache = {}
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            if vi not in cache:
                lv = me.vertices[vi].co
                wv = mw @ lv
                cache[vi] = M.eval_mineral((lv.x, lv.y, lv.z), (wv.x, wv.y), tint,
                                           cut=cut, damage=damage, oxidation=oxidation)
            c = cache[vi]
            col.data[li].color = (c[0], c[1], c[2], 1.0)
    for p in me.polygons:
        p.use_smooth = True
