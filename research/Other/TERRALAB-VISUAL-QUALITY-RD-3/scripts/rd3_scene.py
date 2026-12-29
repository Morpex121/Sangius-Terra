# TERRALAB-VISUAL-QUALITY-RD-3: A/B/C scene builder + Cycles GPU renderer.
import bpy, bmesh, math, os, sys, json, time, random, traceback
from mathutils import Vector, Matrix
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
if HERE not in sys.path: sys.path.insert(0, HERE)
import rd3_lib as L
import rd3_layout as LY
import rd3_ground as G
import rd3_trees as T
import rd3_metals as MT

RD2_BLEND = os.path.normpath(os.path.join(ROOT, '..', 'TERRALAB-BLENDER-RD-2', 'assets', 'RD2_assets.blend'))
SIB = os.path.normpath(os.path.join(ROOT, '..', 'TERRALAB-VISUAL-MATERIAL-TRIAL-1'))
ONLY = None; VARIANTS = ['A', 'B', 'C']; FAST = '--fast' in sys.argv
for a in sys.argv:
    if a.startswith('--only='): ONLY = a.split('=', 1)[1].split(',')
    if a.startswith('--variants='): VARIANTS = a.split('=', 1)[1].split(',')

# ---------------------------------------------------------------- render setup
def setup_cycles():
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'GPU'
    try:
        prefs = bpy.context.preferences.addons['cycles'].preferences
        prefs.compute_device_type = 'OPTIX'
        prefs.get_devices()
        for d in prefs.devices:
            d.use = (d.type == 'OPTIX')
    except Exception as ex:
        print('RD3 GPU setup warning', ex)
    sc.cycles.samples = 40
    sc.cycles.use_adaptive_sampling = True
    sc.cycles.adaptive_threshold = 0.015
    sc.cycles.use_denoising = True
    try: sc.cycles.denoiser = 'OPENIMAGEDENOISE'
    except Exception: pass
    sc.cycles.max_bounces = 6
    sc.cycles.diffuse_bounces = 3
    sc.cycles.glossy_bounces = 4
    sc.cycles.transmission_bounces = 4
    sc.cycles.transparent_max_bounces = 16
    sc.cycles.volume_bounces = 0
    sc.cycles.caustics_reflective = False
    sc.cycles.caustics_refractive = False
    sc.render.resolution_x = 1920
    sc.render.resolution_y = 1080
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = 'PNG'
    sc.render.film_transparent = False
    try:
        sc.view_settings.view_transform = 'AgX'
        sc.view_settings.look = 'AgX - Medium High Contrast'
        sc.view_settings.exposure = 0.25
    except Exception: pass

def make_world_and_lights(coll):
    world = bpy.data.worlds.new('RD3_World'); bpy.context.scene.world = world
    world.use_nodes = True
    wn = world.node_tree
    bg_env = wn.nodes.get('Background'); bg_env.name = 'RD3_Env'
    bg_cam = wn.nodes.new('ShaderNodeBackground'); bg_cam.name = 'RD3_CamSky'
    lp = wn.nodes.new('ShaderNodeLightPath')
    mixw = wn.nodes.new('ShaderNodeMixShader')
    env_tex = wn.nodes.new('ShaderNodeTexEnvironment')
    env_tex.image = L.load_image('sky_neutral_equirect.png', True)
    wn.links.new(env_tex.outputs['Color'], bg_env.inputs['Color'])
    wn.links.new(env_tex.outputs['Color'], bg_cam.inputs['Color'])
    wn.links.new(lp.outputs['Is Camera Ray'], mixw.inputs['Fac'])
    wn.links.new(bg_env.outputs['Background'], mixw.inputs[1])
    wn.links.new(bg_cam.outputs['Background'], mixw.inputs[2])
    wout = wn.nodes.get('World Output')
    if wout: wn.links.new(mixw.outputs['Shader'], wout.inputs['Surface'])
    def sun(name):
        ld = bpy.data.lights.new(name, 'SUN'); ob = bpy.data.objects.new(name, ld); coll.objects.link(ob); return ob
    def area(name, loc, target, energy, size, color):
        ld = bpy.data.lights.new(name, 'AREA'); ld.energy = energy; ld.shape = 'DISK'; ld.size = size; ld.color = color
        ob = bpy.data.objects.new(name, ld); coll.objects.link(ob); ob.location = loc
        d = Vector(target) - Vector(loc)
        ob.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()
        try: ob.visible_camera = False
        except Exception: pass
        return ob
    key = sun('RD3_Key'); fill = sun('RD3_Fill')
    softbox = area('RD3_Softbox', (4.8, -4.6, 5.4), (1.2, 0.2, 0.8), 650.0, 4.2, (1.0, 0.95, 0.88))
    rim = area('RD3_Rim', (-4.6, 4.2, 5.0), (-0.5, 1.2, 1.6), 520.0, 3.5, (0.72, 0.84, 1.0))
    def orient(ob, to_sun):
        d = Vector(to_sun).normalized()
        ob.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
    def set_light(kind):
        sc = bpy.context.scene
        if kind == 'hero':
            env_tex.image = L.load_image('sky_hero_equirect.png', True)
            bg_env.inputs['Strength'].default_value = 0.62
            bg_cam.inputs['Strength'].default_value = 0.95
            orient(key, (-0.68, -0.28, 0.34))
            key.data.energy = 5.4; key.data.color = (1.0, 0.72, 0.42); key.data.angle = 0.05
            orient(fill, (0.62, -0.42, 0.30))
            fill.data.energy = 1.65; fill.data.color = (0.62, 0.76, 1.0); fill.data.angle = 0.55
            softbox.data.energy = 260.0; softbox.data.color = (1.0, 0.82, 0.60)
            orient(rim, (0.22, 0.76, 0.42))
            rim.data.energy = 560.0; rim.data.color = (0.66, 0.78, 1.0)
            sc.view_settings.exposure = 0.52
        else:
            env_tex.image = L.load_image('sky_neutral_equirect.png', True)
            bg_env.inputs['Strength'].default_value = 0.55
            bg_cam.inputs['Strength'].default_value = 1.0
            orient(key, (-0.58, -0.45, 0.68))
            key.data.energy = 5.8; key.data.color = (1.0, 0.93, 0.80); key.data.angle = 0.055
            orient(fill, (0.55, 0.44, 0.40))
            fill.data.energy = 0.65; fill.data.color = (0.68, 0.80, 1.0); fill.data.angle = 0.55
            softbox.data.energy = 520.0; softbox.data.color = (1.0, 0.96, 0.90)
            orient(rim, (-0.40, 0.66, 0.52))
            rim.data.energy = 320.0; rim.data.color = (0.72, 0.84, 1.0)
            sc.view_settings.exposure = 0.16
    return set_light

# ---------------------------------------------------------------- A baseline materials/objects
def make_baseline_materials():
    mats = {}
    mats['ground'] = L.make_flat_material('RD3_A_Ground', (0.115, 0.20, 0.080), 0.86, 0.0)
    mats['rock'] = L.make_flat_material('RD3_A_Rock', (0.23, 0.24, 0.25), 0.86, 0.0)
    mats['grass'] = L.make_flat_material('RD3_A_Grass', (0.045, 0.11, 0.040), 0.78, 0.0, two_sided=True)
    mats['bark_acacia'] = L.make_flat_material('RD3_A_AcaciaBark', (0.048, 0.031, 0.021), 0.62, 0.0)
    mats['bark_alder'] = L.make_flat_material('RD3_A_AlderBark', (0.426, 0.280, 0.207), 0.80, 0.0)
    mats['leaf_acacia'] = L.make_flat_material('RD3_A_Leaf', (0.032, 0.078, 0.026), 0.74, 0.0, two_sided=True)
    mats['leaf_alder'] = mats['leaf_acacia']
    mats['copper'] = L.make_flat_material('RD3_A_Copper', (0.62, 0.24, 0.07), 0.35, 0.65)
    mats['iron'] = L.make_flat_material('RD3_A_Iron', (0.62, 0.65, 0.67), 0.38, 1.0)
    mats['steel'] = L.make_flat_material('RD3_A_MildSteel', (0.68, 0.70, 0.72), 0.35, 1.0)
    mats['alu'] = L.make_flat_material('RD3_A_Alu', (0.60, 0.63, 0.65), 0.38, 1.0)
    mats['stand'] = L.make_flat_material('RD3_A_Stand', (0.075, 0.080, 0.088), 0.72, 0.0)
    mats['copper_oxidized_preview'] = L.make_flat_material('RD3_A_CuOx', (0.12, 0.20, 0.18), 0.55, 0.4)
    return mats

def build_baseline_tree(name, species, loc, coll, mats):
    rng = random.Random(11 if species == 'acacia' else 22)
    H = 5.65 if species == 'acacia' else 6.85
    wb = T.WoodBuilder()
    # straight old-style trunk
    pts = [Vector((0, 0, -0.1 + (H * 0.62 if species == 'acacia' else H * 0.86) * k / 7.0)) for k in range(8)]
    r0 = 0.30 if species == 'acacia' else 0.24
    rads = [r0 * (1.0 - 0.62 * k / 7.0) for k in range(8)]
    wb.tube(pts, rads, 12, v_per_m=0.8)
    # few plain limbs
    top = pts[-1]
    nb = 4
    for i in range(nb):
        az = 2 * math.pi * i / nb + rng.uniform(-0.2, 0.2)
        radial = Vector((math.cos(az), math.sin(az), 0))
        p1 = top + radial * 1.25 + Vector((0, 0, rng.uniform(0.5, 0.9)))
        wb.tube([top, top.lerp(p1, 0.5) + Vector((0, 0, -0.05)), p1], [0.12, 0.085, 0.045], 8)
    wob = T.make_mesh_object(name + '_Wood', wb.verts, wb.faces, wb.fuvs, mats['bark_' + species], coll, smooth=True)
    T.finalize_mesh(wob.data); wob.location = loc
    # low-poly faceted crown blobs
    bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=1, radius=1.0)
    base_v = [(v.co.x, v.co.y, v.co.z) for v in bm.verts]; bm.verts.ensure_lookup_table()
    bf = [tuple(v.index for v in f.verts) for f in bm.faces]; bm.free()
    verts = []; faces = []
    centers = []
    if species == 'acacia':
        for i in range(6):
            az = 2 * math.pi * i / 6; rr = rng.uniform(0.5, 1.4)
            centers.append((math.cos(az) * rr, math.sin(az) * rr, H * rng.uniform(0.68, 0.90), rng.uniform(0.65, 0.95)))
    else:
        for i in range(7):
            az = 2 * math.pi * i / 7; z = H * (0.52 + 0.34 * i / 6.0); rr = rng.uniform(0.3, 0.75) * (1.1 - 0.4 * i / 6.0)
            centers.append((math.cos(az) * rr, math.sin(az) * rr, z, rng.uniform(0.5, 0.72)))
    for (cx, cy, cz, rad) in centers:
        o = len(verts)
        for (x, y, z) in base_v:
            verts.append((cx + x * rad * 1.1, cy + y * rad, cz + z * rad * 0.8))
        for f in bf: faces.append(tuple(o + i for i in f))
    lob = T.make_mesh_object(name + '_Leaves', verts, faces, None, mats['leaf_' + species], coll, smooth=False)
    lob.location = loc
    return {'wood': wob, 'leaves': lob, 'wood_tris': sum(len(f) - 2 for f in wb.faces), 'leaf_tris': sum(len(f) - 2 for f in faces),
            'cards': 0, 'pads': len(centers)}

def build_grass_A(coll, mats):
    rng = random.Random(3303)
    verts = []; faces = []
    placed = 0; tries = 0
    while placed < 180 and tries < 2500:
        tries += 1
        x = rng.uniform(-6.5, 6.5); y = rng.uniform(-6.5, 6.8)
        d = LY.grass_density(x, y)
        if rng.random() > d * 0.55: continue
        for b in range(rng.randint(3, 6)):
            az = rng.uniform(0, 6.28); rad = rng.uniform(0, 0.12)
            bx, by = x + math.cos(az) * rad, y + math.sin(az) * rad
            bz = LY.ground_height(bx, by) - 0.005
            H = rng.uniform(0.16, 0.34); W = rng.uniform(0.010, 0.018)
            out = Vector((math.cos(az), math.sin(az), 0)); side = Vector((-math.sin(az), math.cos(az), 0)); up = Vector((0, 0, 1))
            base = Vector((bx, by, bz)); o = len(verts)
            for k in range(3):
                t = k / 2.0
                c = base + out * (H * 0.18 * t + H * 0.12 * t * t) + up * (H * t)
                w = W * (1.0 - 0.85 * t)
                verts.extend([tuple(c - side * w * 0.5), tuple(c + side * w * 0.5)])
            faces.extend([(o, o + 1, o + 3, o + 2), (o + 2, o + 3, o + 5, o + 4)])
        placed += 1
    ob = T.make_mesh_object('RD3_A_Grass', verts, faces, None, mats['grass'], coll, smooth=False)
    return ob, {'clumps': placed, 'verts': len(verts), 'tris': sum(len(f) - 2 for f in faces)}

def append_rd2(coll):
    out = []
    if not os.path.exists(RD2_BLEND):
        print('RD3 RD2 blend missing'); return out
    with bpy.data.libraries.load(RD2_BLEND, link=False) as (df, dt):
        names = [n for n in df.objects if n in ('RD2_Fern_Sword', 'RD2_Broadleaf_Hosta')]
        dt.objects = names
    for ob in dt.objects:
        if ob is None: continue
        coll.objects.link(ob)
        if ob.name.startswith('RD2_Fern_Sword'):
            x, y, sc, rz = LY.RD2_FERN_POS[0], LY.RD2_FERN_POS[1], 1.10, 25.0
        else:
            x, y, sc, rz = LY.RD2_HOSTA_POS[0], LY.RD2_HOSTA_POS[1], 0.74, -15.0
        ob.location = (x, y, LY.ground_height(x, y) - 0.02)
        ob.rotation_euler = (0, 0, math.radians(rz)); ob.scale = (sc, sc, sc)
        ob.hide_render = False
        out.append(ob)
    return out

def add_background_trees(coll, leaf_ac, leaf_al, bark, quality, ncards_range=(9, 14)):
    rng = random.Random(4242)
    specs = [(-13.0, 8.6, 6.8, 'alder'), (-9.4, 10.2, 7.8, 'acacia'), (-5.8, 10.8, 7.2, 'alder'),
             (-1.8, 12.4, 8.0, 'alder'), (2.2, 12.8, 8.4, 'acacia'), (6.2, 11.8, 7.4, 'alder'),
             (10.2, 10.4, 7.8, 'acacia'), (13.4, 8.0, 6.8, 'alder'), (15.0, 4.8, 6.0, 'acacia'),
             (-14.5, 4.4, 6.2, 'acacia'), (-7.5, 14.0, 8.4, 'acacia'), (4.5, 14.5, 8.8, 'alder')]
    for i, (x, y, H, sp) in enumerate(specs):
        wb = T.WoodBuilder(); leaf = T.LeafBuilder()
        pts = []; rads = []
        for k in range(9):
            t = k / 8.0
            lx = 0.20 * math.sin(t * 1.5 + i); ly = 0.14 * math.cos(t * 1.7 + i * 1.3)
            pts.append(Vector((lx, ly, H * 0.80 * t)))
            rads.append(max(0.008, 0.026 * H * (1.0 - 0.80 * t)))
        wb.tube(pts, rads, 8, v_per_m=0.5)
        pads = []
        nb = 7
        for bi in range(nb):
            tt = 0.32 + 0.58 * (bi + 0.5) / nb
            z = H * 0.80 * tt
            az = 2 * math.pi * bi / nb + i * 0.7 + rng.uniform(-0.3, 0.3)
            radial = Vector((math.cos(az), math.sin(az), 0))
            start = Vector((0.20 * math.sin(tt * 1.5 + i), 0.14 * math.cos(tt * 1.7 + i * 1.3), z))
            Lb = H * rng.uniform(0.22, 0.34) * (1.05 - 0.36 * tt)
            p1 = start + radial * (Lb * 0.80) + Vector((0, 0, Lb * rng.uniform(0.24, 0.50)))
            pm = start.lerp(p1, 0.5) + Vector((0, 0, 0.08 * Lb))
            wb.tube([start, pm, p1], [max(0.008, 0.020 * H * (1.0 - 0.6 * tt)), max(0.007, 0.012 * H * (1.0 - 0.55 * tt)), 0.006], 6, v_per_m=0.5)
            pads.append((p1 + Vector((0, 0, 0.12)), H * rng.uniform(0.15, 0.23)))
            pads.append((pm + radial * 0.16 + Vector((0, 0, 0.14)), H * rng.uniform(0.12, 0.18)))
        # crown interior pads so the background silhouette reads as a full canopy
        for _ in range(5):
            az = rng.uniform(0, 2 * math.pi); rr = rng.uniform(0.10, 0.32) * H
            cz = H * rng.uniform(0.56, 0.86)
            pads.append((Vector((math.cos(az) * rr, math.sin(az) * rr, cz)), H * rng.uniform(0.13, 0.20)))
        pads.append((Vector((0.08, 0, H * 0.86)), H * 0.24))
        for center, pr in pads:
            radii = (pr * rng.uniform(0.9, 1.3), pr * rng.uniform(0.9, 1.3), pr * rng.uniform(0.5, 0.72))
            ncards = rng.randint(*ncards_range)
            for _ in range(ncards):
                d = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1)))
                if d.length < 1e-4: d = Vector((0, 0, 1))
                d.normalize()
                pos = center + Vector((d.x * radii[0], d.y * radii[1], d.z * radii[2])) * rng.uniform(0.25, 1.0)
                normal = (d * 0.5 + Vector((rng.gauss(0, 0.6), rng.gauss(0, 0.6), rng.gauss(0, 0.5)))).normalized()
                leaf.add_card(pos, normal, rng.uniform(0.72, 1.12), rng.randrange(4), rng, tint_scale=rng.uniform(0.75, 0.95))
        loc = (x, y, LY.ground_height(x, y) - 0.18)
        w = T.make_mesh_object('RD3_BG_%d_Wood' % i, wb.verts, wb.faces, wb.fuvs, bark, coll, smooth=True)
        T.finalize_mesh(w.data); w.location = loc
        l = T.make_mesh_object('RD3_BG_%d_Leaves' % i, leaf.verts, leaf.faces, leaf.fuvs,
                               leaf_ac if sp == 'acacia' else leaf_al, coll, smooth=False, attr=leaf.colors, attr_name='LeafTint')
        l.location = loc

# ---------------------------------------------------------------- scene build
def build_scene(quality):
    L.reset_scene(); setup_cycles()
    sc = bpy.context.scene
    c_ground = L.new_col('RD3_Ground'); c_trees = L.new_col('RD3_Trees'); c_grass = L.new_col('RD3_Grass')
    c_rocks = L.new_col('RD3_Rocks'); c_metals = L.new_col('RD3_Metals'); c_rd2 = L.new_col('RD3_RD2'); c_stage = L.new_col('RD3_Stage')
    set_light = make_world_and_lights(c_stage)
    info = {'variant': quality}
    if quality == 'A':
        mats = make_baseline_materials()
        ground_mat = mats['ground']
        ground = G.make_terrain(c_ground, ground_mat, nx=80, ny=70)
        c_bg = L.new_col('RD3_Background')
        bg_leaf = L.make_flat_material('RD3_A_BGLeaf', (0.12, 0.20, 0.12), 0.82, 0.0, two_sided=True)
        bg_bark = L.make_flat_material('RD3_A_BGBark', (0.080, 0.070, 0.062), 0.86, 0.0)
        add_background_trees(c_bg, bg_leaf, bg_leaf, bg_bark, 'A', ncards_range=(4, 7))
        t_ac = build_baseline_tree('RD3_A_Acacia', 'acacia', (LY.ACACIA_POS[0], LY.ACACIA_POS[1], LY.ground_height(*LY.ACACIA_POS) - 0.02), c_trees, mats)
        t_al = build_baseline_tree('RD3_A_Alder', 'alder', (LY.ALDER_POS[0], LY.ALDER_POS[1], LY.ground_height(*LY.ALDER_POS) - 0.02), c_trees, mats)
        info['trees'] = {'acacia': clean_tree_info(t_ac), 'alder': clean_tree_info(t_al)}
        grass, ginfo = build_grass_A(c_grass, mats); info['grass'] = ginfo
        rock_mat = mats['rock']
        rock_specs = [('RD3_A_Boulder', LY.BOULDER_POS, (1.15, 0.95, 0.78), 12, 25), ('RD3_A_Rock2', (1.55, -3.95), (0.46, 0.36, 0.28), 31, -30),
                      ('RD3_A_Rock3', (-3.3, -3.2), (0.62, 0.44, 0.32), 44, 18), ('RD3_A_Rock4', (4.55, -0.4), (0.72, 0.55, 0.39), 55, 60)]
        rocks = [G.make_rock(n, c, r, sd, c_rocks, rock_mat, sink=0.10, subdiv=1, rot_z=rz, moss_bias=0.0) for n, c, r, sd, rz in rock_specs]
        info['rocks'] = len(rocks); info['pebbles'] = 0
        rd2 = append_rd2(c_rd2)
        metal_mats = {k: mats[k] for k in ('copper', 'iron', 'steel', 'alu', 'copper_oxidized_preview')}
        stand = MT.make_stand(c_metals, mats['stand'])
        stand_top = stand.location.z + 0.16
        metal_objs = build_ingots(c_metals, metal_mats, stand, stand_top, quality='A', simple=True)
        info['metal'] = {'mats': metal_mats, 'stand': stand, 'ingots': metal_objs}
    else:
        ground_mat = L.make_ground_material('RD3_Ground_' + quality, 'ground_soil_basecolor.png', 'ground_soil_normal.png',
                                            'ground_moss_basecolor.png', 'ground_moss_normal.png', uv_scale=1.0, rough=0.86,
                                            normal_strength=1.0 if quality == 'B' else 1.15)
        ground = G.make_terrain(c_ground, ground_mat, nx=150 if quality == 'B' else 190, ny=132 if quality == 'B' else 166)
        bark_c = L.make_bark_material('RD3_BarkAcacia_' + quality, 'bark_acacia_basecolor.png', 'bark_acacia_normal.png',
                                      'bark_acacia_rough.png', normal_strength=1.05 if quality == 'B' else 1.35,
                                      rough_mul=1.0 if quality == 'B' else 0.92, moss_at_base=True)
        bark_a = L.make_bark_material('RD3_BarkAlder_' + quality, 'bark_alder_basecolor.png', 'bark_alder_normal.png',
                                      'bark_alder_rough.png', normal_strength=0.85 if quality == 'B' else 1.15,
                                      rough_mul=0.95, moss_at_base=True, tint=(1.0, 0.98, 0.94))
        leaf_ac = L.make_leaf_material('RD3_LeafAcacia_' + quality, 'leaf_acacia_atlas.png',
                                       tint=(1.0, 1.0, 0.98) if quality == 'B' else (1.02, 1.02, 0.96),
                                       translucency=0.17 if quality == 'B' else 0.27,
                                       roughness=0.72 if quality == 'B' else 0.62, alpha_threshold=0.42,
                                       spec=0.18 if quality == 'B' else 0.22)
        leaf_al = L.make_leaf_material('RD3_LeafAlder_' + quality, 'leaf_alder_atlas.png',
                                       tint=(0.98, 1.0, 1.0) if quality == 'B' else (0.95, 1.0, 1.03),
                                       translucency=0.16 if quality == 'B' else 0.25,
                                       roughness=0.70 if quality == 'B' else 0.60, alpha_threshold=0.42,
                                       spec=0.18 if quality == 'B' else 0.22)
        tm = {'bark_acacia': bark_c, 'bark_alder': bark_a, 'leaf_acacia': leaf_ac, 'leaf_alder': leaf_al}
        t_ac = T.build_acacia(quality, tm, c_trees, 'RD3_Acacia_' + quality,
                              (LY.ACACIA_POS[0], LY.ACACIA_POS[1], LY.ground_height(*LY.ACACIA_POS) - 0.02))
        t_al = T.build_alder(quality, tm, c_trees, 'RD3_Alder_' + quality,
                             (LY.ALDER_POS[0], LY.ALDER_POS[1], LY.ground_height(*LY.ALDER_POS) - 0.02))
        info['trees'] = {'acacia': clean_tree_info(t_ac), 'alder': clean_tree_info(t_al)}
        c_bg = L.new_col('RD3_Background')
        bg_leaf_ac = L.make_leaf_material('RD3_BGLeafAc_' + quality, 'leaf_acacia_atlas.png',
                                          tint=(0.76, 0.88, 0.86), translucency=0.12, roughness=0.82, spec=0.08)
        bg_leaf_al = L.make_leaf_material('RD3_BGLeafAl_' + quality, 'leaf_alder_atlas.png',
                                          tint=(0.66, 0.82, 0.82), translucency=0.12, roughness=0.82, spec=0.08)
        bg_bark = L.make_flat_material('RD3_BGBark_' + quality, (0.095, 0.082, 0.072), 0.86, 0.0)
        add_background_trees(c_bg, bg_leaf_ac, bg_leaf_al, bg_bark, quality, ncards_range=(9, 14) if quality == 'B' else (13, 19))
        grass_mat = G.make_grass_material('RD3_Grass_' + quality, translucency=0.24 if quality == 'B' else 0.34,
                                          rough=0.55 if quality == 'B' else 0.50)
        grass, ginfo = G.make_grass(c_grass, grass_mat, quality=quality)
        info['grass'] = ginfo
        rock_mat = L.make_rock_material('RD3_Rock_' + quality, normal_strength=1.0 if quality == 'B' else 1.35)
        rock_specs = [('RD3_Boulder', LY.BOULDER_POS, (1.15, 0.95, 0.78), 12, 25, 0.12, 0.70),
                      ('RD3_Rock2', (1.55, -3.95), (0.48, 0.38, 0.29), 31, -30, 0.07, 0.55),
                      ('RD3_Rock3', (-3.3, -3.2), (0.64, 0.46, 0.33), 44, 18, 0.08, 0.60),
                      ('RD3_Rock4', (4.55, -0.4), (0.74, 0.57, 0.40), 55, 60, 0.09, 0.65),
                      ('RD3_Rock5', (-1.05, 1.7), (0.34, 0.29, 0.22), 66, 41, 0.05, 0.45),
                      ('RD3_Rock6', (0.55, -5.9), (0.27, 0.21, 0.16), 77, 10, 0.04, 0.45)]
        if quality == 'C':
            rock_specs += [('RD3_Rock7', (2.0, 2.0), (0.42, 0.34, 0.26), 88, 113, 0.05, 0.55),
                           ('RD3_Rock8', (-2.5, -1.6), (0.30, 0.25, 0.19), 99, 222, 0.04, 0.50)]
        subdiv = 2 if quality == 'B' else 3
        rocks = [G.make_rock(n, c, r, sd, c_rocks, rock_mat, sink=sink, subdiv=subdiv, rot_z=rz, moss_bias=mb)
                 for n, c, r, sd, rz, sink, mb in rock_specs]
        pebbles = G.make_pebbles(c_rocks, rock_mat, seed=9303, count=48 if quality == 'B' else 95)
        info['rocks'] = len(rocks); info['pebbles'] = 48 if quality == 'B' else 95
        rd2 = append_rd2(c_rd2)
        metal_mats = MT.make_metal_materials(quality)
        stand = MT.make_stand(c_metals, MT.make_stand_material())
        stand_top = stand.location.z + 0.16
        metal_objs = build_ingots(c_metals, metal_mats, stand, stand_top, quality=quality, simple=False)
        info['metal'] = {'mats': metal_mats, 'stand': stand, 'ingots': metal_objs}
    info['rd2'] = [o.name for o in rd2]
    # state preview ingot (hidden unless states shot)
    preview = info['metal']['ingots'].get('preview')
    if preview is not None:
        preview.hide_render = True
        preview.hide_viewport = True
    return {'set_light': set_light, 'info': info, 'objects': {'ground': ground, 'grass': grass}}

def clean_tree_info(t):
    return {k: v for k, v in t.items() if k in ('cards', 'pads', 'wood_verts', 'wood_tris', 'leaf_verts', 'leaf_tris')}

def build_ingots(coll, mats, stand, stand_top, quality, simple=False):
    gx, gy = stand.location.x, stand.location.y
    ang = math.radians(stand.rotation_euler.z)
    ca, sa = math.cos(ang), math.sin(ang)
    specs = [('Copper', -0.48, 'copper'), ('Iron', -0.16, 'iron'), ('MildSteel', 0.16, 'steel'), ('Aluminium', 0.48, 'alu')]
    out = {}
    for nm, lx, mk in specs:
        wx = gx + lx * ca - 0.0 * sa
        wy = gy + lx * sa + 0.0 * ca
        ob = MT.make_ingot('RD3_' + nm, {'copper': mats.get(mk) if mk == 'copper' else mats.get('copper'),
                                          'iron': mats.get('iron'), 'steel': mats.get('steel'), 'alu': mats.get('alu')},
                           coll, (wx, wy, stand_top + 0.001), rot_z=math.degrees(ang), quality=quality)
        out[nm] = ob
    # PREVIEW_ONLY oxidized copper sample (at Iron slot, hidden unless requested)
    wx = gx + (-0.16) * ca; wy = gy + (-0.16) * sa
    out['preview'] = MT.make_ingot('RD3_Copper_OxidizedPreview', {'copper': mats['copper_oxidized_preview'], 'iron': mats['iron'], 'steel': mats['steel'], 'alu': mats['alu']},
                                   coll, (wx, wy, stand_top + 0.001), rot_z=math.degrees(ang), quality=quality)
    for k in ('Copper', 'Iron', 'MildSteel', 'Aluminium'):
        # make_ingot chooses material by substring; preview fallback
        pass
    return out

def save_blend(path):
    try:
        bpy.context.preferences.filepaths.save_version = 0
    except Exception:
        pass
    bpy.ops.wm.save_as_mainfile(filepath=path, compress=True)
    changed = False
    for img in bpy.data.images:
        if img.source == 'FILE' and img.filepath and not img.filepath.startswith('//'):
            img.filepath = '//../textures/' + os.path.basename(img.filepath.replace('\\', '/'))
            changed = True
    if changed:
        bpy.ops.wm.save_mainfile()

# ---------------------------------------------------------------- cameras/shots
CAM_SPECS = [
    ('01_wide', (5.0, -11.4, 3.7), (0.0, 1.5, 2.65), 30, 1920, 1080, 'neutral'),
    ('02_eye_level', (0.15, -8.7, 1.68), (-0.1, 1.3, 2.25), 27, 1920, 1080, 'neutral'),
    ('03_acacia_close', (2.05, -4.15, 2.10), (-3.15, 2.35, 2.35), 31, 1920, 1080, 'neutral'),
    ('04_alder_close', (0.05, -6.55, 2.95), (3.35, 2.75, 3.55), 28, 1920, 1080, 'neutral'),
    ('05_grass_soil_close', (-1.15, -5.15, 0.70), (-0.55, -2.35, 0.24), 40, 1920, 1080, 'neutral'),
    ('06_metals_close', (1.35, -4.05, 1.48), (2.55, -1.55, 0.30), 58, 1920, 1080, 'neutral'),
]
HERO_CAM = ((3.7, -9.6, 2.55), (-0.15, 1.05, 2.15), 29, 1920, 1080, 'hero')
STATES_CAM = ((1.60, -3.35, 1.22), (2.25, -1.50, 0.28), 66, 1920, 1080, 'neutral')

def make_camera(coll):
    cd = bpy.data.cameras.new('RD3_Camera'); cam = bpy.data.objects.new('RD3_Camera', cd)
    coll.objects.link(cam); bpy.context.scene.camera = cam
    return cam, cd

def aim(cam, cd, loc, target, lens):
    cam.location = Vector(loc); cd.lens = lens
    d = Vector(target) - cam.location
    cam.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()

def render_variant(quality):
    built = build_scene(quality)
    sc = bpy.context.scene
    cam_col = L.new_col('RD3_CameraRig')
    cam, cd = make_camera(cam_col)
    out_dir = os.path.join(ROOT, 'renders', quality); os.makedirs(out_dir, exist_ok=True)
    # save blend at neutral wide camera
    built['set_light']('neutral')
    aim(cam, cd, CAM_SPECS[0][1], CAM_SPECS[0][2], CAM_SPECS[0][3])
    sc.render.resolution_x = 1920; sc.render.resolution_y = 1080
    save_blend(os.path.join(ROOT, 'assets', 'RD3_scene_%s.blend' % quality))
    print('RD3_SAVED', quality)
    for name, loc, target, lens, rx, ry, light_kind in CAM_SPECS:
        if ONLY and name not in ONLY and (quality + ':' + name) not in ONLY:
            continue
        built['set_light'](light_kind); aim(cam, cd, loc, target, lens)
        rxx, ryy, smp = rx, ry, sc.cycles.samples
        if FAST: rxx = 960; ryy = 540; smp = 16
        sc.render.resolution_x = rxx; sc.render.resolution_y = ryy; sc.cycles.samples = smp
        sc.render.filepath = os.path.join(out_dir, name + '.png')
        t0 = time.time()
        try:
            bpy.ops.render.render(write_still=True)
            print('RD3_RENDERED', quality, name, round(time.time() - t0, 1))
        except Exception:
            print('RD3_RENDER_ERR', quality, name, traceback.format_exc())
    # states preview shot for B/C
    if quality in ('B', 'C') and (not ONLY or '07_metals_states_preview' in ONLY):
        ing = built['info']['metal']['ingots']; prev = ing.get('preview')
        if prev is not None:
            for k in ('Iron', 'MildSteel', 'Aluminium'):
                ing[k].hide_render = True
            prev.hide_render = False; prev.hide_viewport = False
            built['set_light']('neutral'); aim(cam, cd, STATES_CAM[0], STATES_CAM[1], STATES_CAM[2])
            rxx, ryy, smp = STATES_CAM[3], STATES_CAM[4], (16 if FAST else 36)
            if FAST: rxx, ryy = 960, 540
            sc.render.resolution_x = rxx; sc.render.resolution_y = ryy; sc.cycles.samples = smp
            sc.render.filepath = os.path.join(out_dir, '07_metals_states_preview.png')
            try:
                bpy.ops.render.render(write_still=True); print('RD3_RENDERED', quality, '07_metals_states_preview')
            except Exception:
                print('RD3_RENDER_ERR states', traceback.format_exc())
            for k in ('Iron', 'MildSteel', 'Aluminium'):
                ing[k].hide_render = False
            prev.hide_render = True; prev.hide_viewport = True
    # hero for B/C
    if quality in ('B', 'C') and (not ONLY or 'hero' in ONLY):
        built['set_light']('hero'); aim(cam, cd, HERO_CAM[0], HERO_CAM[1], HERO_CAM[2])
        rxx, ryy, smp = HERO_CAM[3], HERO_CAM[4], (18 if FAST else 44)
        if FAST: rxx, ryy = 960, 540
        sc.render.resolution_x = rxx; sc.render.resolution_y = ryy; sc.cycles.samples = smp
        hd = os.path.join(ROOT, 'renders', 'hero'); os.makedirs(hd, exist_ok=True)
        sc.render.filepath = os.path.join(hd, 'hero_%s.png' % quality)
        try:
            bpy.ops.render.render(write_still=True); print('RD3_RENDERED', quality, 'hero')
        except Exception:
            print('RD3_RENDER_ERR hero', traceback.format_exc())
    return clean_meta(built['info'])

def clean_meta(info):
    out = {'variant': info.get('variant')}
    for k in ('trees', 'grass', 'rocks', 'pebbles', 'rd2'):
        out[k] = info.get(k)
    return out

if __name__ == '__main__':
    all_meta = {}
    for q in VARIANTS:
        all_meta[q] = render_variant(q)
    mp = os.path.join(ROOT, 'assets', 'rd3_meta.json')
    prev = {}
    if os.path.exists(mp):
        try: prev = json.load(open(mp, encoding='utf-8'))
        except Exception: prev = {}
    prev.update(all_meta)
    json.dump(prev, open(mp, 'w', encoding='utf-8'), ensure_ascii=False, indent=2)
    print('RD3_ALL_DONE')
