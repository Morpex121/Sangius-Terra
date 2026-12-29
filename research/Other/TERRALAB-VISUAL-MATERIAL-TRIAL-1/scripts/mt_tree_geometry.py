# TERRALAB-VISUAL-MATERIAL-TRIAL-1: Blender approximation of TREE-1/TREE-1B
# tree geometry (MakeTreeCompound wood + TREE-1B rosette overlay layout).
import bpy, math
from mathutils import Vector, Matrix

def rot_z(v, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return (v[0] * c - v[1] * s, v[0] * s + v[1] * c, v[2])

def ellipsoid_local(radii, longitudes=8, latitudes=6):
    rx, ry, rz = radii
    verts = [(0.0, 0.0, -rz)]
    for k in range(latitudes):
        phi = -0.5 * math.pi + math.pi * (k + 1) / (latitudes + 1)
        R = math.cos(phi); Z = math.sin(phi)
        for i in range(longitudes):
            A = 2.0 * math.pi * i / longitudes
            verts.append((rx * R * math.cos(A), ry * R * math.sin(A), rz * Z))
    verts.append((0.0, 0.0, rz))
    return verts

def crown_parts_cm(H):
    tips = [(.16, .04), (.165, .10), (.05, .165), (-.14, -.10), (-.17, .04), (-.05, -.165)]
    heights = [.696, .723, .795, .751, .644, .672]
    Phase = math.sin(H * 0.041)
    Yaw = 17.0 * Phase
    def tip_offset(i):
        v = (tips[i][0] * H, tips[i][1] * H,
             (heights[i] + 0.016 * Phase * (1.0 if i % 2 else -1.0)) * H)
        return rot_z(v, Yaw)
    R = 85.0 * 0.948732
    VScale = R * R * (75.0 * 0.948732)
    RadiusZ = [49., 49., 61., 55., 44., 51.]
    Aspect = [1.05, 1.54, 1.24, 1.39, 1.48, 1.19]
    parts = []
    for K in range(6):
        Z = RadiusZ[K]
        X = math.sqrt(VScale * Aspect[K] / Z)
        Y = VScale / (X * Z)
        Branch = tuple(0.5 * (tip_offset(0)[i] + tip_offset(1)[i]) for i in range(3)) if K == 1 else tip_offset(K)
        if K == 0:
            Center = (0.0, 0.0, H + 4.0 - Z)
            Angle = Yaw
        else:
            Center = (Branch[0], Branch[1], Branch[2] + Z * 0.35)
            # FVector::Rotation().Yaw: atan2(Y, X) in degrees
            Angle = math.degrees(math.atan2(Branch[1], Branch[0])) + 73.0 + 13.0 * Phase
        verts = []
        for V in ellipsoid_local((X, Y, Z)):
            vx, vy, vz = V
            if K != 0:
                vx += (0.28 if K % 2 else -0.24) * vz
                vz += 0.11 * vy
            rx, ry, rz = rot_z((vx, vy, vz), Angle)
            verts.append((Center[0] + rx, Center[1] + ry, Center[2] + rz))
        mn = [min(v[i] for v in verts) for i in range(3)]
        mx = [max(v[i] for v in verts) for i in range(3)]
        ctr = tuple(0.5 * (mn[i] + mx[i]) for i in range(3))
        ext = tuple(0.5 * (mx[i] - mn[i]) for i in range(3))
        parts.append({'center_m': tuple(x / 100.0 for x in ctr),
                      'extent_m': tuple(x / 100.0 for x in ext)})
    return parts, Phase, Yaw, tip_offset, heights

def _tube(points, radii, sides, cap_start=True, cap_end=True):
    pts = [Vector(p) for p in points]
    tangents = []
    for i in range(len(pts)):
        if i == 0:
            t = pts[1] - pts[0]
        elif i == len(pts) - 1:
            t = pts[-1] - pts[-2]
        else:
            t = pts[i + 1] - pts[i - 1]
        tangents.append(t.normalized() if t.length > 1e-9 else Vector((0, 0, 1)))
    ref = Vector((0, 0, 1)) if abs(tangents[0].z) < 0.9 else Vector((1, 0, 0))
    normal = tangents[0].cross(ref).normalized()
    verts, faces = [], []
    for i, p in enumerate(pts):
        t = tangents[i]
        if i > 0:
            n = normal - t * normal.dot(t)
            if n.length > 1e-8:
                normal = n.normalized()
        binormal = t.cross(normal).normalized()
        for j in range(sides):
            a = 2.0 * math.pi * j / sides
            v = p + (math.cos(a) * normal + math.sin(a) * binormal) * radii[i]
            verts.append((v.x, v.y, v.z))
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

def wood_geometry(H_m):
    H = H_m  # production formulas were cm; converting all radii/lengths to m is linear
    Tip = 0.80
    Foot = 0.5 * (math.sqrt(12.0 - 3.0 * Tip * Tip) - Tip)
    verts, faces = [], []
    # trunk: 14 rings, 20 sides, same taper as MakeTreeCompound
    rings = 14
    pts, rads = [], []
    for k in range(rings):
        t = k / float(rings - 1)
        pts.append((0.0, 0.0, H * t))
        rads.append((0.05 * H * Foot) * (1.0 - t) + (0.05 * H * Tip) * t)
    tv, tf = _tube(pts, rads, 20)
    o = len(verts); verts.extend(tv)
    faces.extend(tuple(o + i for i in f) for f in tf)
    # six limbs from MakeTreeCompound
    _, _, _, tip_offset, _ = crown_parts_cm(H * 100.0)
    tips2d = [(.16, .04), (.165, .10), (.05, .165), (-.14, -.10), (-.17, .04), (-.05, -.165)]
    for B in range(6):
        Start_cm = (0.0, 0.0, H * 100.0 * (0.39 + 0.023 * B))
        Tipv_cm = tip_offset(B)
        D_cm = Vector(Tipv_cm) - Vector(Start_cm)
        OldLen_cm = Vector((tips2d[B][0], tips2d[B][1], 0.21)).length * H * 100.0
        Scale = math.sqrt(OldLen_cm / max(1e-6, D_cm.length))
        r0 = 0.02 * H * Scale
        r1 = 0.01 * H * Scale
        Start = Vector(Start_cm) / 100.0
        Dir = D_cm / 100.0
        lrings = 9
        pts, rads = [], []
        for k in range(lrings):
            t = k / float(lrings - 1)
            p = Start + Dir * t
            pts.append((p.x, p.y, p.z))
            rads.append(r0 * (1.0 - t) + r1 * t)
        lv, lf = _tube(pts, rads, 12)
        o = len(verts); verts.extend(lv)
        faces.extend(tuple(o + i for i in f) for f in lf)
    return verts, faces

def set_color_attribute_from_vertex(obj, attr_name, vertex_eval):
    me = obj.data
    col = me.color_attributes.get(attr_name) or me.color_attributes.new(name=attr_name, type='FLOAT_COLOR', domain='CORNER')
    cache = {}
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            if vi not in cache:
                v = me.vertices[vi].co
                cache[vi] = vertex_eval((v.x, v.y, v.z))
            c = cache[vi]
            col.data[li].color = (c[0], c[1], c[2], 1.0)

def make_wood_object(name, H_m, loc, coll, material, vertex_eval):
    verts, faces = wood_geometry(H_m)
    me = bpy.data.meshes.new(name + '_mesh')
    me.from_pydata(verts, [], faces)
    me.validate(); me.update()
    me.materials.append(material)
    for p in me.polygons:
        p.use_smooth = True
    ob = bpy.data.objects.new(name, me)
    coll.objects.link(ob)
    ob.location = loc
    import bmesh
    bm = bmesh.new(); bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me); bm.free(); me.update()
    set_color_attribute_from_vertex(ob, 'MT_Base', vertex_eval)
    return ob

def prepare_rosette_mesh(src_obj, material, vertex_eval):
    me = src_obj.data.copy()
    me.materials.clear()
    me.materials.append(material)
    for p in me.polygons:
        p.material_index = 0
    if 'MT_Base' in me.color_attributes:
        me.color_attributes.remove(me.color_attributes['MT_Base'])
    col = me.color_attributes.new(name='MT_Base', type='FLOAT_COLOR', domain='CORNER')
    cache = {}
    for poly in me.polygons:
        for li in poly.loop_indices:
            vi = me.loops[li].vertex_index
            if vi not in cache:
                v = me.vertices[vi].co
                cache[vi] = vertex_eval((v.x, v.y, v.z))
            c = cache[vi]
            col.data[li].color = (c[0], c[1], c[2], 1.0)
    xs = [v.co.x for v in me.vertices]; ys = [v.co.y for v in me.vertices]; zs = [v.co.z for v in me.vertices]
    center = (0.5 * (min(xs) + max(xs)), 0.5 * (min(ys) + max(ys)), 0.5 * (min(zs) + max(zs)))
    extent = (0.5 * (max(xs) - min(xs)), 0.5 * (max(ys) - min(ys)), 0.5 * (max(zs) - min(zs)))
    return me, center, extent

def add_crown_clusters(rosette_me, mesh_center, mesh_extent, H_m, tree_loc, coll, prefix, material):
    parts, _, _, _, _ = crown_parts_cm(H_m * 100.0)
    out = []
    for K, part in enumerate(parts):
        PartIndex = K + 1
        YawDeg = 0.0 if PartIndex == 1 else float((PartIndex * 67 + 23) % 360)
        c, s = abs(math.cos(math.radians(YawDeg))), abs(math.sin(math.radians(YawDeg)))
        FitX = c * mesh_extent[0] + s * mesh_extent[1]
        FitY = s * mesh_extent[0] + c * mesh_extent[1]
        Target = part['extent_m']
        ScaleXY = min(Target[0] / FitX if FitX > 1e-6 else 0.0,
                      Target[1] / FitY if FitY > 1e-6 else 0.0)
        ScaleZ = Target[2] / mesh_extent[2] if mesh_extent[2] > 1e-6 else 0.0
        R = Matrix.Rotation(math.radians(YawDeg), 3, 'Z')
        scaled_center = Vector((mesh_center[0] * ScaleXY, mesh_center[1] * ScaleXY, mesh_center[2] * ScaleZ))
        rotated_center = R @ scaled_center
        local_c = Vector(part['center_m']) - rotated_center
        ob = bpy.data.objects.new('%s_Crown%d' % (prefix, K), rosette_me)
        coll.objects.link(ob)
        ob.location = Vector(tree_loc) + local_c
        ob.rotation_euler = (0.0, 0.0, math.radians(YawDeg))
        ob.scale = (ScaleXY, ScaleXY, ScaleZ)
        out.append(ob)
    return out
