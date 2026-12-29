# TERRALAB-BLENDER-RD-2: scene-only helpers (ground, grass, TREE-1B reference prototypes).
import bpy, math, random
from mathutils import Vector, Euler
import rd2_common as C

SCENE_GROUND_SIZE = 46.0
SCENE_GROUND_RES = 116

def path_x(y):
    return 0.10 + 0.28 * math.sin((y + 1.2) * 0.55) + 0.08 * (y + 1.0)

def height_at(x, y):
    h = 0.07 * math.sin(x * 0.55 + y * 0.20) * math.cos(y * 0.42) + 0.04 * math.sin(x * 1.1 - y * 0.9)
    h += 0.38 * math.exp(-((x + 2.6) ** 2 / 4.0 + (y - 1.5) ** 2 / 3.5))
    h += 0.26 * math.exp(-((x - 1.35) ** 2 / 2.4 + (y - 0.75) ** 2 / 1.8))
    h += 0.30 * math.exp(-((x - 3.8) ** 2 / 5.0 + (y - 3.2) ** 2 / 4.5))
    h += 0.22 * math.exp(-((x + 4.8) ** 2 / 5.0 + (y - 4.0) ** 2 / 4.0))
    h += 0.22 * max(0.0, (y - 3.0) / 4.0) ** 1.3
    px = path_x(y)
    dip = math.exp(-((x - px) ** 2) / 0.85)
    dip *= max(0.0, min(1.0, (y + 6.5) / 2.0)) * max(0.0, min(1.0, (4.4 - y) / 1.5))
    h -= 0.055 * dip
    if y > 5.0:
        h += 0.10 * ((y - 5.0) ** 1.15)
    if abs(x) > 10.0:
        h += 0.05 * ((abs(x) - 10.0) ** 1.1)
    dist = math.sqrt((x * 0.85) ** 2 + ((y - 1.0) * 0.9) ** 2)
    if dist > 10.0:
        r = dist - 10.0
        h += 0.028 * (r ** 1.75) + 0.8 * math.sin(x * 0.14 + y * 0.09) * min(1.0, r / 8.0)
    return h

def _ground_material(name, c1, c2, scale=0.55, rough=0.93):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes.get('Principled BSDF')
    bsdf.inputs['Roughness'].default_value = rough
    try:
        bsdf.inputs['Specular IOR Level'].default_value = 0.16
    except Exception:
        pass
    tc = nt.nodes.new('ShaderNodeTexCoord')
    noise = nt.nodes.new('ShaderNodeTexNoise')
    noise.inputs['Scale'].default_value = scale
    noise.inputs['Detail'].default_value = 4.0
    noise.inputs['Roughness'].default_value = 0.58
    ramp = nt.nodes.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].position = 0.30
    ramp.color_ramp.elements[0].color = C.srgb(*c1)
    ramp.color_ramp.elements[1].position = 0.74
    ramp.color_ramp.elements[1].color = C.srgb(*c2)
    nt.links.new(tc.outputs['Object'], noise.inputs['Vector'])
    nt.links.new(noise.outputs['Fac'], ramp.inputs['Fac'])
    nt.links.new(ramp.outputs['Color'], bsdf.inputs['Base Color'])
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = 0.22
    bump.inputs['Distance'].default_value = 0.08
    nt.links.new(noise.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    return m

def _ground_blend_material():
    m = bpy.data.materials.new('RD2_Scene_GroundBlend')
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes.get('Principled BSDF')
    bsdf.inputs['Roughness'].default_value = 0.93
    try:
        bsdf.inputs['Specular IOR Level'].default_value = 0.14
    except Exception:
        pass
    tc = nt.nodes.new('ShaderNodeTexCoord')
    n1 = nt.nodes.new('ShaderNodeTexNoise')
    n1.inputs['Scale'].default_value = 0.28
    n1.inputs['Detail'].default_value = 5.0
    n1.inputs['Roughness'].default_value = 0.58
    r1 = nt.nodes.new('ShaderNodeValToRGB')
    r1.color_ramp.elements[0].position = 0.30
    r1.color_ramp.elements[0].color = C.srgb(56, 46, 34)
    r1.color_ramp.elements[1].position = 0.68
    r1.color_ramp.elements[1].color = C.srgb(50, 82, 44)
    el = r1.color_ramp.elements.new(0.49)
    el.color = C.srgb(78, 68, 48)
    n2 = nt.nodes.new('ShaderNodeTexNoise')
    n2.inputs['Scale'].default_value = 2.4
    n2.inputs['Detail'].default_value = 4.0
    r2 = nt.nodes.new('ShaderNodeValToRGB')
    r2.color_ramp.elements[0].position = 0.28
    r2.color_ramp.elements[0].color = C.srgb(176, 172, 150)
    r2.color_ramp.elements[1].position = 0.72
    r2.color_ramp.elements[1].color = C.srgb(255, 250, 236)
    mix = nt.nodes.new('ShaderNodeMixRGB')
    mix.blend_type = 'MULTIPLY'
    mix.inputs['Fac'].default_value = 0.42
    nt.links.new(tc.outputs['Object'], n1.inputs['Vector'])
    nt.links.new(tc.outputs['Object'], n2.inputs['Vector'])
    nt.links.new(n1.outputs['Fac'], r1.inputs['Fac'])
    nt.links.new(n2.outputs['Fac'], r2.inputs['Fac'])
    nt.links.new(r1.outputs['Color'], mix.inputs['Color1'])
    nt.links.new(r2.outputs['Color'], mix.inputs['Color2'])
    nt.links.new(mix.outputs['Color'], bsdf.inputs['Base Color'])
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = 0.28
    bump.inputs['Distance'].default_value = 0.09
    nt.links.new(n2.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    return m

def build_ground(col):
    mat = _ground_blend_material()
    n = SCENE_GROUND_RES
    size = SCENE_GROUND_SIZE
    def stretch(u):
        return math.copysign(abs(u) ** 1.75 * size, u)
    verts = []
    for iy in range(n + 1):
        y = 1.0 + stretch(-1.0 + 2.0 * iy / n)
        for ix in range(n + 1):
            x = stretch(-1.0 + 2.0 * ix / n)
            z = height_at(x, y)
            verts.append((x, y, z))
    faces = []
    for iy in range(n):
        for ix in range(n):
            a = iy * (n + 1) + ix
            faces.append((a, a + 1, a + (n + 1) + 1, a + (n + 1)))
    return C.mesh_object('RD2_SceneGround', verts, faces, [mat], None, smooth=True, collection=col)

def build_path_ribbon(col):
    mat = _ground_material('RD2_Scene_PathMat', (116, 102, 79), (150, 132, 102), 1.15)
    rows, across = 56, 7
    verts, faces = [], []
    for r in range(rows):
        y = -7.4 + (4.5 + 7.4) * r / (rows - 1)
        width = 0.86 + 0.16 * math.sin(y * 0.82) + 0.07 * math.sin(y * 2.3 + 0.4)
        cx = path_x(y) + 0.05 * math.sin(y * 1.4)
        for j in range(across):
            t = -1.0 + 2.0 * j / (across - 1)
            x = cx + t * width
            z = height_at(x, y) + 0.018 + 0.006 * math.sin(y * 3.7 + t * 2.3)
            if r >= rows - 3:
                z -= 0.012 * (r - (rows - 4))
            verts.append((x, y, z))
    for r in range(rows - 1):
        for j in range(across - 1):
            a = r * across + j
            faces.append((a, a + 1, a + across + 1, a + across))
    return C.mesh_object('RD2_ScenePath', verts, faces, [mat], None, smooth=True, collection=col)

def _grass_mats():
    return [
        C.make_material('RD2_Grass_Green', (58, 86, 44), 0.72, 0.22, two_sided=True),
        C.make_material('RD2_Grass_Olive', (104, 108, 58), 0.72, 0.22, two_sided=True),
        C.make_material('RD2_Grass_Dry', (134, 116, 74), 0.76, 0.18, two_sided=True),
        C.make_material('RD2_Grass_Deep', (44, 66, 38), 0.74, 0.20, two_sided=True),
    ]

def build_grass_scatter(col, seed=2301, clumps=72):
    rng = random.Random(seed)
    mats = _grass_mats()
    verts, faces, fmats = [], [], []
    placed = 0
    tries = 0
    while placed < clumps and tries < 8000:
        tries += 1
        x = rng.uniform(-8.5, 8.5)
        y = rng.uniform(-7.0, 6.0)
        px = path_x(y)
        dist_path = abs(x - px)
        # edge clumps and meadow patches, avoid open path centre
        edge = 0.62 < dist_path < 2.1 and -6.4 < y < 4.0
        patch = rng.random() < 0.24 and dist_path > 0.75
        if not (edge or patch):
            continue
        z = height_at(x, y) - 0.01
        scale = rng.uniform(0.65, 1.15)
        if dist_path < 1.05:
            scale *= 0.78
        nblades = rng.randint(4, 7)
        for b in range(nblades):
            az = rng.uniform(0, 2 * math.pi)
            d = Vector((math.cos(az) * rng.uniform(0.15, 0.55), math.sin(az) * rng.uniform(0.15, 0.55),
                        rng.uniform(0.75, 1.0))).normalized()
            side = d.cross(Vector((0, 0, 1)))
            if side.length < 0.03:
                side = Vector((1, 0, 0))
            side.normalize()
            base = Vector((x + rng.uniform(-0.04, 0.04), y + rng.uniform(-0.04, 0.04), z))
            L = rng.uniform(0.20, 0.38) * scale
            W = rng.uniform(0.013, 0.024) * scale
            mi = [0, 0, 1, 3, 2][rng.randint(0, 4)]
            C.add_blade_taper(verts, faces, fmats, base, d, side, L, W, mi,
                              segments=2, bend=rng.uniform(-0.12, 0.12),
                              twist=rng.uniform(-0.5, 0.5), fold=0.08)
        placed += 1
    return C.mesh_object('RD2_SceneGrass', verts, faces, mats, fmats, smooth=False, collection=col)

def build_reference_tree(rosette_master, rosette_center, col, loc, height, seed, scale=1.0):
    rng = random.Random(seed)
    bark = C.make_material('RD2_RefTree_Bark', (80, 60, 44), 0.86, 0.16)
    bark2 = C.make_material('RD2_RefTree_BarkLight', (104, 82, 60), 0.84, 0.16)
    H = height
    base = Vector((loc[0], loc[1], height_at(loc[0], loc[1]) - 0.05))
    lean = Vector((rng.uniform(-0.15, 0.15), rng.uniform(-0.15, 0.15), 0))
    verts, faces, fmats = [], [], []
    npt = 6
    trunk_pts = [base + Vector((0, 0, H * t)) + lean * t + Vector((0, 0, 0)) for t in [k / (npt - 1) for k in range(npt)]]
    trunk_pts[0].z -= 0.08
    rads = [0.050 * H * (1.0 - 0.55 * k / (npt - 1)) for k in range(npt)]
    rads[0] *= 1.18
    C.add_tube(verts, faces, fmats, trunk_pts, rads, sides=8, mat_idx=0)
    tips = []
    for bi in range(6):
        az = 2 * math.pi * bi / 6.0 + 0.35 + rng.uniform(-0.22, 0.22)
        radial = Vector((math.cos(az), math.sin(az), 0))
        elev = rng.uniform(0.45, 0.82)
        tstart = 0.42 + 0.035 * bi + rng.uniform(-0.03, 0.03)
        start = base + Vector((0, 0, H * tstart)) + lean * tstart
        L = H * rng.uniform(0.26, 0.34)
        d = (radial * (1.0 - 0.35 * elev) + Vector((0, 0, elev))).normalized()
        pts = [start + d * (L * k / 3.0) + Vector((0, 0, 0.05 * H * (k / 3.0) ** 2)) for k in range(4)]
        r0 = 0.022 * H * rng.uniform(0.85, 1.1)
        C.add_tube(verts, faces, fmats, pts, [r0, r0 * 0.72, r0 * 0.45, r0 * 0.22], sides=5,
                   mat_idx=0 if bi % 3 else 1)
        tips.append(pts[-1])
    wood = C.mesh_object('RD2_RefTree_%d_Wood' % seed, verts, faces,
                         [bark, bark2], fmats, smooth=True, collection=col, recalc=True)
    top = base + Vector((0, 0, H * 0.90)) + lean * 0.9
    # reference leaf clusters: TREE-1B VariantB rosette used as a visual prototype only
    cluster_targets = [(top, scale * 1.18, rng.uniform(0, 360))]
    for ti, tip in enumerate(tips):
        c = tip + (tip - (base + Vector((0, 0, H * 0.60)))) * 0.20 + Vector((0, 0, 0.10))
        cluster_targets.append((c, scale * rng.uniform(0.86, 1.04), rng.uniform(0, 360)))
    clusters = []
    for ci, (target, sc, yaw) in enumerate(cluster_targets):
        ob = rosette_master.copy()
        ob.data = rosette_master.data
        col.objects.link(ob)
        ob.hide_render = False
        ob.hide_viewport = False
        ob.name = 'RD2_RefTree_%d_Rosette%d' % (seed, ci)
        R = Euler((rng.uniform(-0.10, 0.10), rng.uniform(-0.10, 0.10), math.radians(yaw)), 'XYZ').to_matrix()
        ob.rotation_euler = R.to_euler()
        ob.scale = (sc, sc, sc)
        local_c = Vector(rosette_center)
        ob.location = Vector(target) - R @ (local_c * sc)
        clusters.append(ob)
    return wood, clusters
