# TERRALAB-VISUAL-MATERIAL-TRIAL-1: build APPROXIMATION scene from owner materials
# and render BASELINE / EXPERIMENT / PREVIEW_ONLY states.
# Run: blender.exe --background --python scripts/mt_render_trial.py [-- --fast --only=baseline:01_trees_pair]
import bpy, os, sys, math, json, traceback
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import mt_owner_materials as M
import mt_scene_builder as SB
import mt_tree_geometry as TG

TREE1B_BLEND = os.path.normpath(os.path.join(ROOT, '..', 'TERRALAB-VISUAL-TREE-1B', 'blender', 'TREE1B_leafclusters.blend'))
RD2_BLEND = os.path.normpath(os.path.join(ROOT, '..', 'TERRALAB-BLENDER-RD-2', 'assets', 'RD2_assets.blend'))
ASSETS_OUT = os.path.join(ROOT, 'assets')
for d in (ASSETS_OUT, os.path.join(ROOT, 'renders', 'baseline'), os.path.join(ROOT, 'renders', 'experiment'), os.path.join(ROOT, 'renders', 'states')):
    os.makedirs(d, exist_ok=True)

ONLY = None; FAST = '--fast' in sys.argv
for a in sys.argv:
    if a.startswith('--only='):
        ONLY = a.split('=', 1)[1].split(',')

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1.0

def new_col(name):
    c = bpy.data.collections.new(name)
    scene.collection.children.link(c)
    return c
COL_ENV = new_col('MT_Environment'); COL_TREE = new_col('MT_Trees'); COL_GRASS = new_col('MT_Grass')
COL_METAL = new_col('MT_Metals'); COL_STATE = new_col('MT_States'); COL_STAGE = new_col('MT_Stage')
COL_SRC = new_col('MT_SourceHidden')

# ---------------------------------------------------------------- baseline / experiment materials
def owner_mat(key, state, kind):
    ov = M.EXPERIMENT.get(key) if state == 'experiment' else None
    return M.make_owner_material(key, state, overrides=ov, vertex_kind=kind)

mats = {'baseline': {}, 'experiment': {}}
for st in ('baseline', 'experiment'):
    mats[st]['ground'] = owner_mat('MI_ST_Loam', st, 'meadow')
    mats[st]['bark_acacia'] = owner_mat('MI_ST_Acacia', st, 'bark')
    mats[st]['bark_alder'] = owner_mat('MI_ST_Alder', st, 'flat')
    mats[st]['leaf'] = owner_mat('MI_ST_Leafcrown', st, 'canopy')
    mats[st]['iron'] = owner_mat('MI_ST_Iron', st, 'flat')
    mats[st]['steel'] = owner_mat('MI_ST_MildSteel', st, 'flat')
    mats[st]['alu'] = owner_mat('MI_ST_Aluminium', st, 'flat')
    mats[st]['grass'] = [owner_mat('MI_ST_GroveGrass', st, 'foliage'),
                         owner_mat('MI_ST_GroveFlower', st, 'foliage'),
                         owner_mat('MI_ST_GroveBush', st, 'foliage')]
# copper: vertex colors hold full mineral-shaded color, material holds PBR params
cp_b = dict(M.OWNER['MI_ST_Copper']); cp_e = dict(cp_b); cp_e.update(M.EXPERIMENT['MI_ST_Copper'])
mats['baseline']['copper'] = M.make_attr_tinted_material('MT_Copper_baseline', (1, 1, 1), cp_b['roughness'], cp_b['metallic'], cp_b['fill'], False)
mats['experiment']['copper'] = M.make_attr_tinted_material('MT_Copper_experiment', (1, 1, 1), cp_e['roughness'], cp_e['metallic'], cp_e['fill'], False)
mat_state_base = M.make_attr_tinted_material('MT_StateBase', (1, 1, 1), cp_b['roughness'], cp_b['metallic'], cp_b['fill'], False)
oxp = M.OWNER['MI_PREVIEW_Oxidation_Copper']
mat_state_ox = M.make_attr_tinted_material('MT_PreviewOxidation', (1, 1, 1), oxp['roughness'], oxp['metallic'], oxp['fill'], False)
mat_state_cut = M.make_attr_tinted_material('MT_PreviewCut', (1, 1, 1), cp_b['roughness'], cp_b['metallic'], cp_b['fill'], False)
mat_state_dmg = M.make_attr_tinted_material('MT_PreviewDamage', (1, 1, 1), cp_b['roughness'], cp_b['metallic'], cp_b['fill'], False)
mat_plinth = M.make_flat_material('MT_StagePlinth', (0.035, 0.038, 0.043), 0.72, 0.0)

# ---------------------------------------------------------------- terrain + grass + neighbor RD2 plants
ground = SB.make_ground(COL_ENV)
ground.data.materials.append(mats['baseline']['ground'])
grass, grass_counts = SB.make_grass(COL_GRASS, seed=4242, sparse_count=16, dense_count=58)
for m in mats['baseline']['grass']:
    grass.data.materials.append(m)

# RD2 neighbor plants (read-only local copy from RD2 blend)
if os.path.exists(RD2_BLEND):
    with bpy.data.libraries.load(RD2_BLEND, link=False) as (df, dt):
        names = [n for n in df.objects if n in ('RD2_Fern_Sword', 'RD2_Broadleaf_Hosta')]
        dt.objects = names
    for ob in dt.objects:
        if ob is None:
            continue
        COL_ENV.objects.link(ob)
        if ob.name.startswith('RD2_Fern_Sword'):
            x, y, sc, rz = -2.72, -2.68, 0.52, 25.0
        else:
            x, y, sc, rz = 2.62, -2.72, 0.46, -20.0
        ob.location = (x, y, SB.ground_height(x, y) - 0.015)
        ob.rotation_euler = (0.0, 0.0, math.radians(rz))
        ob.scale = (sc, sc, sc)
        ob.hide_render = False
        print('MT_RD2_NEIGHBOR', ob.name, sc)

# ---------------------------------------------------------------- trees (approximation of TREE-1B stack)
if not os.path.exists(TREE1B_BLEND):
    raise RuntimeError('TREE-1B blend missing: ' + TREE1B_BLEND)
with bpy.data.libraries.load(TREE1B_BLEND, link=False) as (df, dt):
    names = [n for n in df.objects if n == 'VariantB_LeafRosettes']
    dt.objects = names
src_rosette = dt.objects[0]
COL_SRC.objects.link(src_rosette)
src_rosette.hide_render = True
leaf_me, rose_center, rose_extent = TG.prepare_rosette_mesh(
    src_rosette, mats['baseline']['leaf'], lambda co: M.eval_canopy(co, (1.0, 1.0, 1.0)))

acacia_loc = (-3.0, 2.2, SB.ground_height(-3.0, 2.2) - 0.02)
alder_loc = (3.05, 2.45, SB.ground_height(3.05, 2.45) - 0.02)
acacia_wood = TG.make_wood_object('MT_Tree_Acacia_Wood', 5.35, acacia_loc, COL_TREE,
    mats['baseline']['bark_acacia'], lambda co: M.eval_bark(co, (1.0, 1.0, 1.0)))
alder_wood = TG.make_wood_object('MT_Tree_Alder_Wood', 6.70, alder_loc, COL_TREE,
    mats['baseline']['bark_alder'], lambda co: (1.0, 1.0, 1.0))
TG.add_crown_clusters(leaf_me, rose_center, rose_extent, 5.35, acacia_loc, COL_TREE, 'MT_Acacia', mats['baseline']['leaf'])
TG.add_crown_clusters(leaf_me, rose_center, rose_extent, 6.70, alder_loc, COL_TREE, 'MT_Alder', mats['baseline']['leaf'])

# ---------------------------------------------------------------- metal showcase plinth + plates
PLINTH_TOP = 0.22
plinth = SB.make_box('MT_StagePlinth', (0.0, 0.72, 0.0), (1.95, 1.12, PLINTH_TOP), COL_STAGE, mat_plinth, bevel=0.022)
front_names = ['Copper', 'Iron', 'MildSteel', 'Aluminium']
front_x = [-0.57, -0.19, 0.19, 0.57]
plates = {}
for nm, x in zip(front_names, front_x):
    mat0 = mats['baseline']['copper'] if nm == 'Copper' else mats['baseline'][{'Iron': 'iron', 'MildSteel': 'steel', 'Aluminium': 'alu'}[nm]]
    ob = SB.make_box('MT_Plate_' + nm, (x, 0.47, PLINTH_TOP), (0.27, 0.20, 0.065), COL_METAL, mat0, bevel=0.008, cuts=6)
    plates[nm] = ob
SB.paint_mineral_plate(plates['Copper'], M.OWNER['MI_ST_Copper']['tint'], 0.0, 0.0, 0.0)

state_x = [-0.57, -0.19, 0.19, 0.57]
state_plates = {}
for nm, x in zip(('Base', 'CutPreview', 'DamagePreview', 'OxidationPreview'), state_x):
    ob = SB.make_box('MT_State_' + nm, (x, 0.90, PLINTH_TOP), (0.27, 0.20, 0.065), COL_STATE,
                     mat_state_base, bevel=0.008, cuts=6)
    state_plates[nm] = ob
    if nm == 'Base':
        SB.paint_mineral_plate(ob, cp_b['tint'], 0.0, 0.0, 0.0)
        ob.data.materials[0] = mat_state_base
    elif nm == 'CutPreview':
        SB.paint_mineral_plate(ob, cp_b['tint'], cut=1.0, damage=0.0, oxidation=0.0)
        ob.data.materials[0] = mat_state_cut
    elif nm == 'DamagePreview':
        SB.paint_mineral_plate(ob, cp_b['tint'], cut=0.0, damage=0.9, oxidation=0.0)
        ob.data.materials[0] = mat_state_dmg
    else:
        SB.paint_mineral_plate(ob, oxp['tint'], cut=0.0, damage=0.0, oxidation=0.9)
        ob.data.materials[0] = mat_state_ox

def apply_state(state):
    ground.data.materials[0] = mats[state]['ground']
    leaf_me.materials[0] = mats[state]['leaf']
    acacia_wood.data.materials[0] = mats[state]['bark_acacia']
    alder_wood.data.materials[0] = mats[state]['bark_alder']
    for i in range(3):
        grass.data.materials[i] = mats[state]['grass'][i]
    plates['Copper'].data.materials[0] = mats[state]['copper']
    plates['Iron'].data.materials[0] = mats[state]['iron']
    plates['MildSteel'].data.materials[0] = mats[state]['steel']
    plates['Aluminium'].data.materials[0] = mats[state]['alu']

# ---------------------------------------------------------------- world, lights, camera
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
try:
    scene.cycles.use_denoising = True
except Exception:
    pass
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = 'PNG'
try:
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'
except Exception:
    pass

world = bpy.data.worlds.new('MT_World')
scene.world = world
world.use_nodes = True
wn = world.node_tree
bg_env = wn.nodes.get('Background'); bg_env.name = 'MT_Env'
bg_cam = wn.nodes.new('ShaderNodeBackground'); bg_cam.name = 'MT_CamSky'
lp = wn.nodes.new('ShaderNodeLightPath')
mixw = wn.nodes.new('ShaderNodeMixShader')
wn.links.new(lp.outputs['Is Camera Ray'], mixw.inputs['Fac'])
wn.links.new(bg_env.outputs['Background'], mixw.inputs[1])
wn.links.new(bg_cam.outputs['Background'], mixw.inputs[2])
wout = wn.nodes.get('World Output')
if wout:
    wn.links.new(mixw.outputs['Shader'], wout.inputs['Surface'])

def add_sun(name):
    ld = bpy.data.lights.new(name, 'SUN'); ob = bpy.data.objects.new(name, ld); COL_STAGE.objects.link(ob); return ob
def add_area(name, loc, target, energy, size, color):
    ld = bpy.data.lights.new(name, 'AREA'); ld.energy = energy; ld.shape = 'DISK'; ld.size = size; ld.color = color
    ob = bpy.data.objects.new(name, ld); COL_STAGE.objects.link(ob); ob.location = loc
    d = Vector(target) - Vector(loc)
    ob.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()
    try:
        ob.visible_camera = False
    except Exception:
        pass
    return ob

key = add_sun('MT_Key'); fill = add_sun('MT_Fill')
soft = add_area('MT_Softbox', (2.8, -4.0, 4.2), (0.0, 0.6, 0.5), 420.0, 3.8, (1.0, 0.97, 0.92))
rim = add_area('MT_RimPanel', (-3.6, 2.8, 4.6), (0.0, 1.2, 1.2), 300.0, 3.0, (0.72, 0.84, 1.0))

def orient_sun(ob, to_sun):
    d = Vector(to_sun).normalized()
    ob.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()

def set_lighting(kind):
    if kind == 'hero':
        bg_env.inputs['Color'].default_value = (0.55, 0.59, 0.66, 1.0)
        bg_env.inputs['Strength'].default_value = 0.78
        bg_cam.inputs['Color'].default_value = (0.80, 0.70, 0.56, 1.0)
        bg_cam.inputs['Strength'].default_value = 0.85
        orient_sun(key, (-0.72, 0.30, 0.38))
        key.data.energy = 4.6; key.data.color = (1.0, 0.76, 0.48); key.data.angle = 0.08
        orient_sun(fill, (0.40, -0.70, 0.36))
        fill.data.energy = 1.0; fill.data.color = (0.68, 0.78, 1.0); fill.data.angle = 0.6
        soft.data.energy = 260.0; soft.data.color = (1.0, 0.86, 0.68)
        rim.data.energy = 240.0
        scene.view_settings.exposure = 0.30
    else:
        bg_env.inputs['Color'].default_value = (0.60, 0.70, 0.80, 1.0)
        bg_env.inputs['Strength'].default_value = 1.0
        bg_cam.inputs['Color'].default_value = (0.62, 0.72, 0.82, 1.0)
        bg_cam.inputs['Strength'].default_value = 1.0
        orient_sun(key, (-0.32, -0.45, 0.83))
        key.data.energy = 3.6; key.data.color = (1.0, 0.96, 0.88); key.data.angle = 0.16
        orient_sun(fill, (0.55, 0.40, 0.38))
        fill.data.energy = 0.75; fill.data.color = (0.68, 0.80, 1.0); fill.data.angle = 0.55
        soft.data.energy = 420.0; soft.data.color = (1.0, 0.97, 0.92)
        rim.data.energy = 300.0
        scene.view_settings.exposure = 0.18

cam_data = bpy.data.cameras.new('MT_Camera')
cam = bpy.data.objects.new('MT_Camera', cam_data)
COL_STAGE.objects.link(cam)
scene.camera = cam

def aim(loc, target, lens):
    cam.location = Vector(loc); cam_data.lens = lens
    d = Vector(target) - cam.location
    cam.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()

def set_visibility(mode):
    for ob in state_plates.values():
        ob.hide_render = (mode != 'states')
    for ob in plates.values():
        ob.hide_render = (mode == 'states')

SHOTS = [
    ('01_trees_pair', (0.2, -10.2, 2.9), (0.0, 2.2, 3.0), 32, 960, 600, 'neutral', 24, 'all'),
    ('02_acacia_close', (-1.0, -1.75, 2.3), (-2.95, 2.2, 2.85), 35, 960, 600, 'neutral', 24, 'all'),
    ('03_alder_close', (1.05, -2.05, 2.4), (3.0, 2.45, 3.0), 35, 960, 600, 'neutral', 24, 'all'),
    ('04_metals_showcase', (0.0, -2.35, 1.78), (0.0, 0.50, 0.40), 55, 960, 600, 'neutral', 24, 'all'),
    ('05_copper_states_preview', (0.0, -1.75, 1.62), (0.0, 0.90, 0.40), 60, 960, 600, 'neutral', 24, 'states'),
    ('06_grass_close', (0.05, -4.55, 0.72), (0.0, -2.15, 0.20), 38, 960, 600, 'neutral', 24, 'all'),
    ('07_grass_player', (0.0, -5.7, 1.65), (0.0, -1.8, 0.48), 31, 960, 600, 'neutral', 24, 'all'),
    ('08_grass_overview', (2.7, -6.9, 3.8), (0.0, -1.55, 0.22), 34, 960, 600, 'neutral', 24, 'all'),
    ('09_scene_neutral', (0.3, -9.8, 3.3), (0.0, 0.9, 2.1), 32, 960, 600, 'neutral', 24, 'all'),
    ('10_scene_hero', (3.7, -8.5, 2.8), (-0.1, 0.9, 1.7), 37, 1152, 720, 'hero', 32, 'all'),
]

# save baseline and experiment editable blends
apply_state('baseline')
set_lighting('neutral'); aim(SHOTS[0][1], SHOTS[0][2], SHOTS[0][3])
scene.render.resolution_x = 960; scene.render.resolution_y = 600; scene.cycles.samples = 28
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(ASSETS_OUT, 'MaterialTrial_baseline.blend'))
apply_state('experiment')
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(ASSETS_OUT, 'MaterialTrial_experiment.blend'))
print('MT_SAVED_BLENDS')

for base_name, loc, target, lens, rx, ry, light_kind, samples, mode in SHOTS:
    variants = [('baseline', 'baseline')] if base_name == '05_copper_states_preview' else [('baseline', 'baseline'), ('experiment', 'experiment')]
    for state, folder in variants:
        key_name = state + ':' + base_name
        if ONLY and key_name not in ONLY and base_name not in ONLY:
            continue
        apply_state(state); set_visibility(mode); set_lighting(light_kind); aim(loc, target, lens)
        rxx, ryy, smp = rx, ry, samples
        if FAST:
            rxx = int(rx * 0.7); ryy = int(ry * 0.7); smp = max(8, samples // 3)
        scene.render.resolution_x = rxx; scene.render.resolution_y = ryy; scene.cycles.samples = smp
        outdir = os.path.join(ROOT, 'renders', 'states' if mode == 'states' else folder)
        outfile = ('05_copper_states_preview' if mode == 'states' else base_name) + '_' + state + '.png'
        scene.render.filepath = os.path.join(outdir, outfile)
        try:
            bpy.ops.render.render(write_still=True)
            print('MT_RENDERED', state, base_name)
        except Exception:
            print('MT_RENDER_ERR', state, base_name, traceback.format_exc())
with open(os.path.join(ASSETS_OUT, 'scene_meta.json'), 'w', encoding='utf-8') as f:
    json.dump({'grass_counts': grass_counts, 'tree_heights_m': {'Acacia': 5.35, 'Alder': 6.70},
               'preview_states': {'CutPreview': 'MID-like over MI_ST_Copper with CutSurface=1.0 (PREVIEW_ONLY)',
                                  'DamagePreview': 'MID-like over MI_ST_Copper with Damage=0.9 (PREVIEW_ONLY)',
                                  'OxidationPreview': 'MI_PREVIEW_Oxidation_Copper params: Oxidation=0.9, Roughness=0.38, Metallic=0.40 (PREVIEW_ONLY)'},
               'owner_params': M.OWNER, 'experiment_overrides': M.EXPERIMENT}, f, ensure_ascii=False, indent=2)
print('MT_DONE')
