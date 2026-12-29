# TERRALAB-VISUAL-TREE-1B — reproducible Blender 5.2 R&D lab.
# Builds 3 low-poly leaf-cluster variants, mock tree comparison renders, GLB exports,
# and saves TREE1B_leafclusters.blend. Run:
#   blender.exe --background --python scripts/build_render_tree1b.py
import bpy, bmesh, math, random, os, sys
from mathutils import Vector, Matrix, Euler

LAB = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RENDERS = os.path.join(LAB, 'renders')
EXPORTS = os.path.join(LAB, 'exports')
os.makedirs(RENDERS, exist_ok=True)
os.makedirs(EXPORTS, exist_ok=True)

bpy.ops.wm.read_factory_settings(use_empty=True)
random.seed(1337)

def srgb(r, g, b):
    def f(c):
        c = c / 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    return (f(r), f(g), f(b), 1.0)

PALETTE = {
    'deep':  srgb(38, 86, 58),
    'mid':   srgb(64, 126, 62),
    'leaf':  srgb(92, 154, 72),
    'sun':   srgb(150, 180, 88),
    'olive': srgb(128, 140, 70),
    'bark':  srgb(86, 62, 46),
}

def make_mat(name, rgba, rough=0.72, double_sided=True):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    m.use_backface_culling = not double_sided
    nt = m.node_tree
    bsdf = nt.nodes.get('Principled BSDF')
    if bsdf:
        bsdf.inputs['Base Color'].default_value = rgba
        bsdf.inputs['Roughness'].default_value = rough
        try:
            bsdf.inputs['Specular IOR Level'].default_value = 0.25
        except Exception:
            pass
    m.diffuse_color = rgba
    return m

MATS = {k: make_mat('Leaf_' + k, v) for k, v in PALETTE.items() if k != 'bark'}
MAT_BARK = make_mat('Bark', PALETTE['bark'], 0.86, False)
MAT_LEAVES = [MATS['deep'], MATS['mid'], MATS['leaf'], MATS['sun'], MATS['olive']]

def add_mesh_object(name, verts, faces, face_mats, materials):
    me = bpy.data.meshes.new(name + '_mesh')
    me.from_pydata(verts, [], faces)
    me.validate()
    me.update()
    for m in materials:
        me.materials.append(m)
    for p in me.polygons:
        p.material_index = face_mats[p.index] % len(materials)
        p.use_smooth = False
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob

def leaf_geometry(base, direction, length, width, roll=0.0, lift=0.055):
    # 4-vert diamond leaf, slightly cupped, local Y along direction.
    d = direction.normalized()
    q = d.to_track_quat('Y', 'Z')
    R = q.to_matrix() @ Matrix.Rotation(roll, 3, 'Y')
    local = [Vector((0, 0, 0)), Vector((-width * 0.5, length * 0.44, lift * length)),
             Vector((0, length, 0)), Vector((width * 0.5, length * 0.44, lift * length))]
    return [base + (R @ v) for v in local]

def append_leaf(verts, faces, fmats, base, direction, length, width, mat_idx, roll=0.0):
    pts = leaf_geometry(base, direction, length, width, roll)
    o = len(verts)
    verts.extend([tuple(p) for p in pts])
    faces.extend([(o, o + 1, o + 2), (o, o + 2, o + 3)])
    fmats.extend([mat_idx, mat_idx])

def leaf_mat_index(height_frac, rnd):
    if height_frac > 0.68 and rnd < 0.45:
        return 3 if rnd < 0.20 else 4
    if rnd < 0.27:
        return 0
    if rnd < 0.62:
        return 1
    return 2

# ---------------------------------------------------------------- Variant B: leaf rosettes (cards)
def build_variant_b():
    rng = random.Random(1337)
    verts, faces, fmats = [], [], []
    # asymmetric sub-cluster centers inside a flattened crown ellipsoid (x,y,z)
    centers = [
        Vector((0.0, 0.0, 0.18)), Vector((0.55, 0.12, 0.10)), Vector((-0.48, 0.25, 0.05)),
        Vector((0.10, -0.55, 0.02)), Vector((-0.15, 0.50, 0.16)), Vector((0.35, 0.42, 0.24)),
        Vector((-0.42, -0.36, -0.02)),
    ]
    for ci, c in enumerate(centers):
        leaves = 26 if ci < 4 else 22
        for k in range(leaves):
            th = rng.uniform(0, 2 * math.pi)
            # broadleaf rosette: mostly lifted fan leaves, few side outliers
            d = Vector((math.cos(th) * rng.uniform(0.35, 0.75) + c.x * 0.45,
                        math.sin(th) * rng.uniform(0.35, 0.75) + c.y * 0.45,
                        rng.uniform(0.45, 0.95))).normalized()
            base = c + Vector((rng.uniform(-0.22, 0.22), rng.uniform(-0.22, 0.22), rng.uniform(-0.08, 0.08))) + d * rng.uniform(0.05, 0.26)
            length = rng.uniform(0.32, 0.48) * (0.92 if ci == 0 else 1.0)
            width = length * rng.uniform(0.64, 0.82)
            roll = rng.uniform(-0.75, 0.75)
            append_leaf(verts, faces, fmats, base, d, length, width,
                        leaf_mat_index(max(0.0, min(1.0, base.z * 0.9 + 0.35)), rng.random()), roll)
    # TREE1B: crown-cap rosette (upward fill + near-horizontal leaf lid)
    # so the trunk tip is covered in UE while staying in the same bounds.
    for k in range(12):
        th = rng.uniform(0, 2 * math.pi)
        r = rng.uniform(0.0, 0.22)
        base = Vector((math.cos(th) * r, math.sin(th) * r, rng.uniform(0.30, 0.42)))
        d = Vector((math.cos(th) * rng.uniform(0.10, 0.32),
                    math.sin(th) * rng.uniform(0.10, 0.32),
                    rng.uniform(0.80, 0.96))).normalized()
        length = rng.uniform(0.34, 0.42)
        width = length * rng.uniform(0.68, 0.84)
        append_leaf(verts, faces, fmats, base, d, length, width,
                    leaf_mat_index(rng.uniform(0.45, 0.9), rng.random()), rng.uniform(-0.6, 0.6))
    for k in range(36):
        th = rng.uniform(0, 2 * math.pi)
        r = rng.uniform(0.0, 0.30)
        base = Vector((math.cos(th) * r, math.sin(th) * r, rng.uniform(0.70, 0.78)))
        az = th + rng.uniform(-0.6, 0.6)
        d = Vector((math.cos(az), math.sin(az), rng.uniform(0.02, 0.10))).normalized()
        length = rng.uniform(0.34, 0.44)
        width = length * rng.uniform(0.66, 0.82)
        append_leaf(verts, faces, fmats, base, d, length, width,
                    leaf_mat_index(rng.uniform(0.55, 0.95), rng.random()), rng.uniform(-0.4, 0.4))
    return add_mesh_object('VariantB_LeafRosettes', verts, faces, fmats, MAT_LEAVES)

# ico sphere data (subdiv 1) via bmesh
def ico_lobe(center, scale, rot_euler, rng, deform=0.16):
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=1, radius=1.0)
    R = Euler(rot_euler, 'XYZ').to_matrix()
    verts, faces, fmats = [], [], []
    for v in bm.verts:
        p = Vector((v.co.x * scale[0], v.co.y * scale[1], v.co.z * scale[2]))
        n = 1.0 + deform * math.sin(v.co.x * 5.3 + v.co.z * 7.1 + rng.uniform(0, 2 * math.pi))
        p *= n
        p = R @ p + center
        verts.append(tuple(p))
    bm.verts.index_update()
    for f in bm.faces:
        faces.append(tuple(v.index for v in f.verts))
        c = sum((f.verts[i].co for i in range(len(f.verts))), Vector()) / len(f.verts)
        fmats.append(leaf_mat_index(max(0.0, min(1.0, c.z * 0.45 + 0.38)), rng.random()))
    bm.free()
    return verts, faces, fmats

def append_geo(verts, faces, fmats, gv, gf, gfm):
    o = len(verts)
    verts.extend(gv)
    faces.extend([tuple(o + i for i in f) for f in gf])
    fmats.extend(gfm)

# ---------------------------------------------------------------- Variant A: lobed volume
def build_variant_a():
    rng = random.Random(2027)
    verts, faces, fmats = [], [], []
    lobes = [
        ((0.0, 0.0, 0.16), (0.78, 0.68, 0.42), (0.1, 0.2, 0.0)),
        ((0.62, 0.15, 0.06), (0.52, 0.44, 0.30), (0.4, 0.1, 0.5)),
        ((-0.55, 0.22, 0.08), (0.54, 0.46, 0.31), (-0.3, 0.4, 0.3)),
        ((0.12, -0.62, 0.02), (0.56, 0.42, 0.28), (0.2, -0.5, 0.7)),
        ((-0.18, 0.58, 0.15), (0.50, 0.46, 0.30), (-0.4, 0.2, 0.1)),
        ((0.36, 0.44, 0.24), (0.46, 0.40, 0.27), (0.5, 0.3, 0.2)),
        ((-0.42, -0.40, 0.00), (0.48, 0.42, 0.27), (-0.5, -0.3, 0.4)),
        ((0.15, 0.05, 0.42), (0.50, 0.44, 0.24), (0.2, 0.2, 0.0)),
        ((0.75, -0.30, -0.02), (0.34, 0.30, 0.22), (0.3, 0.5, 0.9)),
        ((-0.72, -0.18, 0.05), (0.35, 0.30, 0.21), (-0.6, 0.1, 0.2)),
    ]
    for c, s, r in lobes:
        gv, gf, gfm = ico_lobe(Vector(c), s, r, rng)
        append_geo(verts, faces, fmats, gv, gf, gfm)
    return add_mesh_object('VariantA_LobedVolume', verts, faces, fmats, MAT_LEAVES)

# ---------------------------------------------------------------- Variant C: hybrid core + leaf cards
def build_variant_c():
    rng = random.Random(3851)
    verts, faces, fmats = [], [], []
    cores = [
        ((0.0, 0.0, 0.16), (0.58, 0.50, 0.30), (0.1, 0.2, 0.0)),
        ((0.46, 0.10, 0.06), (0.40, 0.34, 0.23), (0.3, 0.1, 0.4)),
        ((-0.42, 0.18, 0.07), (0.41, 0.35, 0.23), (-0.2, 0.3, 0.3)),
        ((0.10, -0.46, 0.03), (0.42, 0.33, 0.22), (0.2, -0.4, 0.5)),
        ((-0.12, 0.42, 0.13), (0.37, 0.34, 0.22), (-0.3, 0.2, 0.1)),
        ((0.06, 0.02, 0.36), (0.38, 0.33, 0.21), (0.2, 0.1, 0.0)),
    ]
    for c, s, r in cores:
        gv, gf, gfm = ico_lobe(Vector(c), s, r, rng, 0.12)
        append_geo(verts, faces, fmats, gv, gf, gfm)
    # outer leaf cards on the shell and rim
    for k in range(96):
        th = rng.uniform(0, 2 * math.pi)
        ph = rng.uniform(-0.30, 1.15)
        shell = Vector((math.cos(th) * math.cos(ph) * 0.97, math.sin(th) * math.cos(ph) * 0.92, math.sin(ph) * 0.52 + 0.15))
        d = (shell * 0.55 + Vector((rng.uniform(-0.22, 0.22), rng.uniform(-0.22, 0.22), 0.70))).normalized()
        base = shell * rng.uniform(0.60, 0.92)
        length = rng.uniform(0.30, 0.45)
        width = length * rng.uniform(0.64, 0.82)
        append_leaf(verts, faces, fmats, base, d, length, width,
                    leaf_mat_index(max(0.0, min(1.0, base.z * 0.9 + 0.42)), rng.random()), rng.uniform(-0.7, 0.7))
    return add_mesh_object('VariantC_Hybrid', verts, faces, fmats, MAT_LEAVES)

# simple normalized mock tree (physical hull unchanged — only R&D visual)
def make_frustum_verts_faces(p0, p1, r0, r1, segments=10):
    p0 = Vector(p0); p1 = Vector(p1)
    axis = (p1 - p0).normalized()
    quat = axis.to_track_quat('Z', 'Y'); R = quat.to_matrix()
    verts, faces = [], []
    for i in range(segments):
        a = 2 * math.pi * i / segments
        v = R @ Vector((math.cos(a) * r0, math.sin(a) * r0, 0)) + p0
        verts.append(tuple(v))
    for i in range(segments):
        a = 2 * math.pi * i / segments
        v = R @ Vector((math.cos(a) * r1, math.sin(a) * r1, 0)) + p0 + (p1 - p0)
        verts.append(tuple(v))
    for i in range(segments):
        j = (i + 1) % segments
        faces.append((i, j, segments + j, segments + i))
    faces.append(tuple(range(segments - 1, -1, -1)))
    faces.append(tuple(range(segments, segments * 2)))
    return verts, faces

def build_mock_tree(cluster_mesh, name, offset_x=0.0):
    # Replicates MakeTreeCompound layout (H=535cm) as a visual mock only.
    H = 5.35
    base = Vector((offset_x, 0, 0))
    verts, faces, fmats = [], [], []
    tv, tf = make_frustum_verts_faces((offset_x, 0, 0), (offset_x, 0, H), 0.05 * H * 1.187, 0.05 * H * 0.80, 12)
    append_geo(verts, faces, fmats, tv, tf, [0] * len(tf))
    tips = [(.16, .04), (.165, .10), (.05, .165), (-.14, -.10), (-.17, .04), (-.05, -.165)]
    heights = [.696, .723, .795, .751, .644, .672]
    phase = math.sin(535.0 * 0.041)
    yaw = 17.0 * phase
    def tip_offset(i):
        v = Vector((tips[i][0] * H, tips[i][1] * H, (heights[i] + .016 * phase * (1 if i % 2 else -1)) * H))
        return Matrix.Rotation(math.radians(yaw), 3, 'Z') @ v
    # branches
    for b in range(6):
        start = Vector((offset_x, 0, H * (.39 + .023 * b)))
        end = Vector((offset_x, 0, 0)) + tip_offset(b)
        d = end - start
        old = math.sqrt(tips[b][0] ** 2 + tips[b][1] ** 2 + .21 ** 2) * H
        scale = math.sqrt(old / d.length)
        bv, bf = make_frustum_verts_faces(start, end, .02 * H * scale, .01 * H * scale, 8)
        append_geo(verts, faces, fmats, bv, bf, [0] * len(bf))
    trunk = add_mesh_object(name + '_Trunk', verts, faces, fmats, [MAT_BARK])
    # crown clusters
    R = 85.0 * .948732
    VScale = R * R * (75.0 * .948732)
    RadiusZ = [49., 49., 61., 55., 44., 51.]
    Aspect = [1.05, 1.54, 1.24, 1.39, 1.48, 1.19]
    clusters = []
    for k in range(6):
        Z = RadiusZ[k]
        X = math.sqrt(VScale * Aspect[k] / Z)
        Y = VScale / (X * Z)
        Branch = 0.5 * (tip_offset(0) + tip_offset(1)) if k == 1 else tip_offset(k)
        if k == 0:
            center = Vector((offset_x, 0, H + 0.04 - Z * 0.01))
        else:
            center = Vector((offset_x, 0, 0)) + Branch + Vector((0, 0, Z * 0.01 * 0.35))
        ang = (yaw if k == 0 else math.degrees(Branch.rotation_euler.y if hasattr(Branch, 'rotation_euler') else 0))
        # yaw from branch vector
        ang = yaw if k == 0 else math.degrees(math.atan2(Branch.y, Branch.x)) + 73.0 + 13.0 * phase
        ob = bpy.data.objects.new(name + '_Crown%d' % k, cluster_mesh)
        bpy.context.scene.collection.objects.link(ob)
        ob.location = (offset_x + center.x if k == 0 else center.x, center.y, center.z)
        ob.rotation_euler = (0, 0, math.radians(ang))
        sx = X * 0.01 / 0.80
        sy = Y * 0.01 / 0.78
        sz = Z * 0.01 / 0.36
        ob.scale = (sx * 1.30, sy * 1.30, sz * 1.25)
        clusters.append(ob)
    return trunk, clusters

# ---------------------------------------------------------------- build assets
objB = build_variant_b()
objA = build_variant_a()
objC = build_variant_c()
VARIANTS = [('A_LobedVolume', objA), ('B_LeafRosettes', objB), ('C_Hybrid', objC)]
for ob in [objA, objB, objC]:
    ob.hide_render = True

# export GLBs (visual-only candidate assets)
try:
    bpy.ops.preferences.addon_enable(module='io_scene_gltf2')
except Exception:
    pass
for vname, ob in VARIANTS:
    export_ob = ob
    temp_ob = None
    try:
        if vname == 'B_LeafRosettes':
            # Selected UE candidate: one material slot in GLB -> one draw call
            # per component; UE material supplies tonal variation, the Blender
            # multi-tone materials stay on the .blend object for comparison renders.
            tme = ob.data.copy()
            tme.materials.clear()
            tme.materials.append(MATS['mid'])
            for poly in tme.polygons:
                poly.material_index = 0
            temp_ob = bpy.data.objects.new('B_LeafRosettes_GLB', tme)
            bpy.context.scene.collection.objects.link(temp_ob)
            temp_ob.matrix_world = ob.matrix_world.copy()
            export_ob = temp_ob
        bpy.ops.object.select_all(action='DESELECT')
        export_ob.hide_render = False
        export_ob.hide_set(False)
        export_ob.select_set(True)
        bpy.context.view_layer.objects.active = export_ob
        bpy.ops.export_scene.gltf(filepath=os.path.join(EXPORTS, vname + '.glb'),
                                  export_format='GLB', use_selection=True, export_apply=True)
        print('EXPORTED', vname)
    except Exception as e:
        print('EXPORT_ERR', vname, e)
    if export_ob:
        export_ob.select_set(False)
    if temp_ob is not None:
        bpy.data.objects.remove(temp_ob, do_unlink=True)
    ob.hide_render = True

# ---------------------------------------------------------------- render setup
scene = bpy.context.scene
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = 32
scene.cycles.use_denoising = False
scene.render.resolution_x = 640
scene.render.resolution_y = 400
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = 'PNG'
scene.render.film_transparent = False
try:
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'
    scene.view_settings.exposure = 1.35
except Exception:
    pass
world = bpy.data.worlds.new('LabWorld')
scene.world = world
world.use_nodes = True
bg = world.node_tree.nodes.get('Background')
if bg:
    bg.inputs['Color'].default_value = (0.20, 0.27, 0.34, 1.0)
    bg.inputs['Strength'].default_value = 1.25

def add_light(name, kind, loc, rot, energy, color, angle=0.15):
    ld = bpy.data.lights.new(name, kind)
    ld.energy = energy
    ld.color = color
    if kind == 'SUN':
        ld.angle = angle
    ob = bpy.data.objects.new(name, ld)
    bpy.context.scene.collection.objects.link(ob)
    ob.location = loc
    ob.rotation_euler = rot
    return ob

sun = add_light('KeySun', 'SUN', (4, -5, 10), (math.radians(48), 0, math.radians(32)), 5.0, (1.0, 0.94, 0.82), 0.12)
fill = add_light('FillSun', 'SUN', (-5, 3, 6), (math.radians(55), 0, math.radians(-130)), 2.0, (0.62, 0.76, 1.0), 0.4)

cam_data = bpy.data.cameras.new('LabCamera')
cam = bpy.data.objects.new('LabCamera', cam_data)
scene.collection.objects.link(cam)
scene.camera = cam

def look_at(obj, target):
    d = Vector(target) - obj.location
    obj.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()

def render_to(name, cam_loc, target, lens=50):
    cam.location = cam_loc
    cam_data.lens = lens
    look_at(cam, target)
    scene.render.filepath = os.path.join(RENDERS, name + '.png')
    bpy.ops.render.render(write_still=True)

# standalone studio ground
ground_bm = bmesh.new()
bmesh.ops.create_grid(ground_bm, x_segments=1, y_segments=1, size=12)
gm = bpy.data.meshes.new('StudioGround'); ground_bm.to_mesh(gm); ground_bm.free()
gm.materials.append(make_mat('StudioGroundMat', srgb(66, 78, 62), 0.9, False))
gnd = bpy.data.objects.new('StudioGround', gm); scene.collection.objects.link(gnd)
gnd.location = (0, 0, -0.65)

# standalone close-up renders
for vname, ob in VARIANTS:
    ob.hide_render = False
    ob.location = (0, 0, 0.1)
    render_to('cluster_' + vname, (2.4, -3.5, 1.5), (0, 0, 0.05), 55)
    ob.hide_render = True

# mock tree renders per variant at close/mid/far
prefixes = {'A_LobedVolume': 'A', 'B_LeafRosettes': 'B', 'C_Hybrid': 'C'}
for vname, ob in VARIANTS:
    ob.hide_render = True
    trunk, clusters = build_mock_tree(ob.data, 'MockTree_' + vname, 0.0)
    # temporarily re-link variant mesh data on clusters
    for c in clusters:
        c.data = ob.data
        c.hide_render = False
        c.hide_set(False)
    for c in [trunk] + clusters:
        c.hide_render = False
    render_to('tree_%s_close' % vname, (3.0, -6.4, 4.7), (0.0, 0.0, 3.85), 46)
    render_to('tree_%s_mid' % vname, (6.8, -9.2, 3.3), (0.0, 0.0, 2.75), 48)
    render_to('tree_%s_far' % vname, (16.0, -23.0, 5.5), (0.0, 0.0, 2.8), 55)
    for c in [trunk] + clusters:
        bpy.data.objects.remove(c, do_unlink=True)
    ob.hide_render = True

# restore save-friendly workspace: variants spaced side by side, mock tree hidden removed
for i, (vname, ob) in enumerate(VARIANTS):
    ob.hide_render = False
    ob.hide_set(False)
    ob.location = ((i - 1) * 3.0, 0, 0.25)
gnd.hide_render = True
scene.render.filepath = os.path.join(RENDERS, 'render_')
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(LAB, 'TREE1B_leafclusters.blend'))
print('TREE1B_BUILD_DONE', len(bpy.data.objects))
