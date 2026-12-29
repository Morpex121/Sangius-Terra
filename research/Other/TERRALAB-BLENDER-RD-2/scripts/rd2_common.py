# TERRALAB-BLENDER-RD-2 common helpers (Blender 5.2 Python).
import bpy, bmesh, math, random
from mathutils import Vector, Matrix, Quaternion

def srgb(r, g, b):
    def f(c):
        c = c / 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    return (f(r), f(g), f(b), 1.0)

def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)

def new_collection(name):
    col = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(col)
    return col

def make_material(name, rgb, rough=0.72, spec=0.25, two_sided=False, metallic=0.0):
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.use_backface_culling = not two_sided
    nt = m.node_tree
    bsdf = nt.nodes.get('Principled BSDF')
    if bsdf:
        bsdf.inputs['Base Color'].default_value = srgb(*rgb)
        bsdf.inputs['Roughness'].default_value = rough
        bsdf.inputs['Metallic'].default_value = metallic
        try:
            bsdf.inputs['Specular IOR Level'].default_value = spec
        except Exception:
            pass
    m.diffuse_color = srgb(*rgb)
    return m

def mesh_object(name, verts, faces, mats, face_mats=None, smooth=False,
                collection=None, recalc=False):
    me = bpy.data.meshes.new(name + '_mesh')
    me.from_pydata([tuple(v) for v in verts], [], [tuple(f) for f in faces])
    me.validate()
    me.update()
    for m in mats:
        me.materials.append(m)
    if face_mats is not None:
        for i, p in enumerate(me.polygons):
            p.material_index = face_mats[i] % len(mats)
    for p in me.polygons:
        p.use_smooth = smooth
    ob = bpy.data.objects.new(name, me)
    (collection or bpy.context.scene.collection).objects.link(ob)
    if recalc:
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.to_mesh(me)
        bm.free()
        me.update()
    return ob

def tube_geometry(points, radii, sides=5, cap_start=True, cap_end=True):
    pts = [Vector(p) for p in points]
    if len(pts) < 2:
        return [], []
    if len(radii) == 1:
        radii = [radii[0]] * len(pts)
    tangents = []
    for i in range(len(pts)):
        if i == 0:
            t = pts[1] - pts[0]
        elif i == len(pts) - 1:
            t = pts[-1] - pts[-2]
        else:
            t = pts[i + 1] - pts[i - 1]
        tangents.append(t.normalized() if t.length > 1e-8 else Vector((0, 0, 1)))
    ref = Vector((0, 0, 1)) if abs(tangents[0].z) < 0.9 else Vector((1, 0, 0))
    normal = tangents[0].cross(ref).normalized()
    verts, faces = [], []
    for i, p in enumerate(pts):
        t = tangents[i]
        if i > 0:
            n = normal - t * normal.dot(t)
            if n.length > 1e-6:
                normal = n.normalized()
        binormal = t.cross(normal).normalized()
        for j in range(sides):
            a = 2.0 * math.pi * j / sides
            v = p + (math.cos(a) * normal + math.sin(a) * binormal) * radii[i]
            verts.append(tuple(v))
    for i in range(len(pts) - 1):
        for j in range(sides):
            a = i * sides + j
            b = i * sides + (j + 1) % sides
            c = (i + 1) * sides + (j + 1) % sides
            d = (i + 1) * sides + j
            faces.append((a, b, c, d))
    if cap_start:
        faces.append(tuple(reversed(range(sides))))
    if cap_end:
        base = (len(pts) - 1) * sides
        faces.append(tuple(range(base, base + sides)))
    return verts, faces

def add_tube(verts, faces, fmats, points, radii, sides=5, mat_idx=0, cap_start=True, cap_end=True):
    tv, tf = tube_geometry(points, radii, sides, cap_start, cap_end)
    o = len(verts)
    verts.extend(tv)
    for f in tf:
        faces.append(tuple(o + i for i in f))
        fmats.append(mat_idx)

def add_leaf_diamond(verts, faces, fmats, base, direction, side, length, width, mat_idx,
                     droop=0.0, lift=0.03):
    d = Vector(direction).normalized()
    s = Vector(side).normalized()
    up = s.cross(d).normalized()
    p0 = Vector(base)
    mid = 0.42
    left = p0 + d * (length * mid) + s * (width * 0.5) + up * (lift * length)
    right = p0 + d * (length * mid) - s * (width * 0.5) + up * (lift * length)
    tip = p0 + d * length - up * (droop * length)
    o = len(verts)
    verts.extend([tuple(p0), tuple(left), tuple(right), tuple(tip)])
    faces.extend([(o, o + 1, o + 3), (o, o + 3, o + 2)])
    fmats.extend([mat_idx, mat_idx])

def add_leaf_strip(verts, faces, fmats, base, direction, side, length, width, profile,
                   mat_idx, mat_edge=None, segments=5, fold=0.12, curl=0.0,
                   wave=0.0, wave_cycles=2.0):
    """5-vert-wide folded leaf: edgeL, midL, centre, midR, edgeR.
    profile(t) -> width multiplier in [0,1]. Material index can differ on
    centre strip vs outer blade via mat_edge. Returns nothing (appends)."""
    d = Vector(direction).normalized()
    s = Vector(side).normalized()
    up = s.cross(d).normalized()
    if up.z < 0:
        up = -up
    p0 = Vector(base)
    across = [-1.0, -0.48, 0.0, 0.48, 1.0]
    rows = []
    o = len(verts)
    for k in range(segments):
        t = k / float(segments - 1)
        w = width * max(0.0, profile(t))
        centre = p0 + d * (length * t) + up * (length * curl * t * t)
        if wave:
            centre = centre + s * (math.sin(t * math.pi * wave_cycles) * wave * width)
        for j, a in enumerate(across):
            # V-fold with centre raised slightly; edges droop and wave a touch.
            z = (1.0 - abs(a)) * (fold * w)
            if abs(a) > 0.6 and wave:
                z += math.sin(t * math.pi * wave_cycles + a * 2.0) * wave * 0.25 * w
            v = centre + s * (a * w * 0.5) + up * z
            verts.append(tuple(v))
        rows.append(k)
    for k in range(segments - 1):
        for j in range(4):
            a = o + k * 5 + j
            b = a + 1
            c = a + 5 + 1
            d2 = a + 5
            faces.extend([(a, b, c), (a, c, d2)])
            mi = mat_idx
            if mat_edge is not None and j in (1, 2):
                mi = mat_edge
            fmats.extend([mi, mi])

def add_blade_taper(verts, faces, fmats, base, direction, side, length, width, mat_idx,
                    segments=3, bend=0.0, twist=0.0, fold=0.06):
    """Grass/sedge blade as a narrow 3-vert strip; cheap 4-6 tris."""
    d = Vector(direction).normalized()
    s = Vector(side).normalized()
    up = s.cross(d).normalized()
    p0 = Vector(base)
    o = len(verts)
    for k in range(segments + 1):
        t = k / float(segments)
        w = width * (1.0 - 0.92 * t) * (0.55 + 0.45 * math.sin(min(1.0, t * 2.2) * math.pi * 0.5))
        w = max(w, 0.002)
        c = p0 + d * (length * t) + up * (length * bend * t * t)
        ss = s
        if twist:
            q = Quaternion(d, twist * t)
            ss = q @ s
        for a in (-1.0, 0.0, 1.0):
            z = (1.0 - abs(a)) * fold * w * 2.0
            verts.append(tuple(c + ss * (a * w * 0.5) + up * z))
    for k in range(segments):
        for j in range(2):
            a = o + k * 3 + j
            b = a + 1
            c = a + 4
            d2 = a + 3
            faces.extend([(a, b, c), (a, c, d2)])
            fmats.extend([mat_idx, mat_idx])

def obj_stats(ob):
    me = ob.data
    me.calc_loop_triangles()
    xs = [v.co.x for v in me.vertices]
    ys = [v.co.y for v in me.vertices]
    zs = [v.co.z for v in me.vertices]
    return {
        'verts_blender': len(me.vertices),
        'tris_blender': len(me.loop_triangles),
        'bounds_min': [round(min(xs), 4), round(min(ys), 4), round(min(zs), 4)],
        'bounds_max': [round(max(xs), 4), round(max(ys), 4), round(max(zs), 4)],
        'dims_m': [round(max(xs) - min(xs), 4), round(max(ys) - min(ys), 4), round(max(zs) - min(zs), 4)],
        'material_slots': [m.name for m in me.materials],
    }

def apply_bevel(ob, width, segments=1, angle_deg=30.0):
    mod = ob.modifiers.new('RD2_Bevel', 'BEVEL')
    mod.width = width
    mod.segments = segments
    mod.limit_method = 'ANGLE'
    mod.angle_limit = math.radians(angle_deg)
    mod.harden_normals = False
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.modifier_apply(modifier=mod.name)
    ob.select_set(False)

def parent_keep_transform(child, parent):
    mw = child.matrix_world.copy()
    child.parent = parent
    child.matrix_world = mw
