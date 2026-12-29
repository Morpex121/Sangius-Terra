# TERRALAB-BLENDER-RD-2: build and render the forest-edge / rocky clearing scene
# from the saved RD2 asset library + TREE-1B local visual rosette prototype.
# Run: blender.exe --background --python scripts/build_rd2_scene.py [-- --only=shot_name]
import bpy, math, os, sys, json, traceback, random
from mathutils import Vector, Euler

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import rd2_common as C
import rd2_scene_helpers as SH

ASSETS_BLEND = os.path.join(ROOT, 'assets', 'RD2_assets.blend')
SCENE_BLEND = os.path.join(ROOT, 'assets', 'RD2_scene.blend')
SCENE_RENDERS = os.path.join(ROOT, 'renders', 'scene')
TREE1B_BLEND = os.path.normpath(os.path.join(ROOT, '..', 'TERRALAB-VISUAL-TREE-1B', 'blender', 'TREE1B_leafclusters.blend'))
os.makedirs(SCENE_RENDERS, exist_ok=True)

ONLY = None
FAST = '--fast' in sys.argv
for a in sys.argv:
    if a.startswith('--only='):
        ONLY = a.split('=', 1)[1].split(',')

C.reset_scene()
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1.0

assets_col = C.new_collection('RD2_Scene_Assets')
trees_col = C.new_collection('RD2_Scene_Trees')
ground_col = C.new_collection('RD2_Scene_Ground')
masters_col = C.new_collection('RD2_Masters')
light_col = C.new_collection('RD2_Scene_Lighting')

# Load masters from the saved asset library.
with bpy.data.libraries.load(ASSETS_BLEND, link=False) as (df, dt):
    dt.objects = [n for n in df.objects if n.startswith('RD2_')]
MASTERS = {}
for ob in dt.objects:
    if ob is None:
        continue
    masters_col.objects.link(ob)
    ob.hide_render = True
    ob.hide_viewport = True
    MASTERS[ob.name] = ob

# Load TREE-1B VariantB rosette as a safe local visual prototype for reference trees.
ROSETTE = None
ROSETTE_CENTER = Vector((0, 0, 0))
if os.path.exists(TREE1B_BLEND):
    with bpy.data.libraries.load(TREE1B_BLEND, link=False) as (df, dt):
        names = [n for n in df.objects if n == 'VariantB_LeafRosettes']
        dt.objects = names
    for ob in dt.objects:
        if ob is not None:
            masters_col.objects.link(ob)
            ob.hide_render = True
            ob.hide_viewport = True
            ROSETTE = ob
            xs = [v.co.x for v in ob.data.vertices]
            ys = [v.co.y for v in ob.data.vertices]
            zs = [v.co.z for v in ob.data.vertices]
            ROSETTE_CENTER = Vector((0.5 * (min(xs) + max(xs)),
                                     0.5 * (min(ys) + max(ys)),
                                     0.5 * (min(zs) + max(zs))))
            print('RD2_SCENE tree1b_rosette_loaded', len(ob.data.vertices))
            break
else:
    print('RD2_SCENE tree1b_blend_missing', TREE1B_BLEND)

ground = SH.build_ground(ground_col)
path = SH.build_path_ribbon(ground_col)
grass = SH.build_grass_scatter(ground_col, seed=2301, clumps=155)

INSTANCES = []
def place(name, x, y, rot=0.0, scale=1.0, sink=0.02, tilt=(0.0, 0.0), scale3=None, label=None):
    if name not in MASTERS:
        print('RD2_SCENE missing_master', name)
        return None
    m = MASTERS[name]
    ob = m.copy()
    ob.data = m.data
    assets_col.objects.link(ob)
    ob.hide_render = False
    ob.hide_viewport = False
    z = SH.height_at(x, y) - sink
    ob.location = (x, y, z)
    ob.rotation_euler = (math.radians(tilt[0]), math.radians(tilt[1]), math.radians(rot))
    ob.scale = scale3 if scale3 else (scale, scale, scale)
    if label:
        ob.name = label
    INSTANCES.append(ob)
    return ob

# ---------------------------------------------------------------- composition
# hero boulder and fractured shale group
place('RD2_Rock_Boulder', -2.45, 1.15, rot=28, scale=1.30, sink=0.08)
place('RD2_Rock_Shale', 1.30, 0.55, rot=-22, scale=1.22, sink=0.035)
place('RD2_Rock_Shale', 2.28, -0.18, rot=64, scale=0.72, sink=0.025)
place('RD2_Rock_Cobble', -1.25, 0.38, rot=30, scale=1.05, sink=0.025)
place('RD2_Rock_Cobble', 1.98, 0.74, rot=112, scale=0.75, sink=0.02)
place('RD2_Rock_Cobble', -3.42, 0.22, rot=-40, scale=0.66, sink=0.018)
place('RD2_Rock_Cobble', 3.45, 0.15, rot=-15, scale=0.58, sink=0.018)
place('RD2_Rock_Chip', -0.75, -0.45, rot=20, scale=1.0, sink=0.012)
place('RD2_Rock_Chip', 0.72, -0.08, rot=75, scale=1.25, sink=0.012)
place('RD2_Rock_Chip', 1.72, 0.12, rot=140, scale=0.85, sink=0.010)
place('RD2_Rock_Chip', -1.72, -1.05, rot=190, scale=0.9, sink=0.010)
place('RD2_Rock_Chip', 0.20, -2.55, rot=55, scale=0.7, sink=0.010)

# deadwood transition
place('RD2_Deadwood_Branch', -0.78, -1.55, rot=22, scale=1.05, sink=0.018)
place('RD2_Deadwood_Branch', 4.15, 0.85, rot=72, scale=0.80, sink=0.016)
place('RD2_Deadwood_Stump', 3.38, 1.95, rot=15, scale=1.05, sink=0.10)

# shrubs - layered backdrop and midground accents
place('RD2_Shrub_Hazel', -4.35, 2.75, rot=15, scale=1.25, sink=0.04)
place('RD2_Shrub_Hazel', 4.35, 2.65, rot=140, scale=1.28, sink=0.04)
place('RD2_Shrub_Hazel', 5.95, 0.60, rot=75, scale=1.08, sink=0.04)
place('RD2_Shrub_Buckthorn', -2.35, 3.45, rot=60, scale=1.12, sink=0.04)
place('RD2_Shrub_Buckthorn', 1.75, 3.20, rot=190, scale=1.15, sink=0.04)
place('RD2_Shrub_Buckthorn', -5.60, 1.10, rot=20, scale=0.98, sink=0.04)
place('RD2_Shrub_Juniper', 2.95, 0.95, rot=-15, scale=0.74, sink=0.04)
place('RD2_Shrub_Juniper', -3.95, -0.45, rot=40, scale=0.78, sink=0.04)

# understory - ferns, hostas, dock
place('RD2_Fern_Sword', -3.45, 1.85, rot=20, scale=1.02, sink=0.025)
place('RD2_Fern_Sword', -1.75, 1.55, rot=130, scale=0.86, sink=0.025)
place('RD2_Fern_Sword', -3.60, 0.00, rot=250, scale=0.90, sink=0.025)
place('RD2_Fern_Sword', -1.35, 2.45, rot=60, scale=0.76, sink=0.025)
place('RD2_Fern_Sword', 1.20, 1.95, rot=150, scale=0.78, sink=0.025)
place('RD2_Fern_Sword', 4.95, 1.55, rot=30, scale=0.92, sink=0.025)
place('RD2_Fern_Lady', -2.00, -1.85, rot=25, scale=1.05, sink=0.025)
place('RD2_Fern_Lady', -3.05, -0.75, rot=160, scale=0.86, sink=0.025)
place('RD2_Fern_Lady', 3.55, -0.28, rot=70, scale=0.96, sink=0.025)
place('RD2_Fern_Lady', 0.18, 2.70, rot=220, scale=0.82, sink=0.025)
place('RD2_Fern_Lady', 4.60, 4.20, rot=300, scale=0.80, sink=0.025)
place('RD2_Broadleaf_Hosta', -0.75, -2.15, rot=25, scale=1.0, sink=0.025)
place('RD2_Broadleaf_Hosta', -3.35, -1.35, rot=75, scale=0.86, sink=0.025)
place('RD2_Broadleaf_Hosta', 1.50, -1.78, rot=-25, scale=0.82, sink=0.025)
place('RD2_Broadleaf_Hosta', 3.95, -1.20, rot=120, scale=0.80, sink=0.025)
place('RD2_Broadleaf_Dock', 1.10, -2.45, rot=-10, scale=0.90, sink=0.025)
place('RD2_Broadleaf_Dock', -2.70, 2.25, rot=60, scale=0.78, sink=0.025)
place('RD2_Broadleaf_Dock', -3.90, -2.05, rot=100, scale=0.80, sink=0.025)
place('RD2_Broadleaf_Dock', 4.40, 0.32, rot=200, scale=0.86, sink=0.025)
# extra understory scatter toward the forest edge
place('RD2_Fern_Sword', -6.20, 3.60, rot=10, scale=0.90, sink=0.025)
place('RD2_Fern_Sword', 3.20, 3.40, rot=100, scale=0.84, sink=0.025)
place('RD2_Fern_Sword', -0.45, 4.30, rot=240, scale=0.90, sink=0.025)
place('RD2_Fern_Sword', 6.00, 2.35, rot=50, scale=0.82, sink=0.025)
place('RD2_Fern_Lady', -5.40, -1.40, rot=120, scale=0.80, sink=0.025)
place('RD2_Fern_Lady', 4.80, -2.10, rot=20, scale=0.78, sink=0.025)
place('RD2_Broadleaf_Hosta', -4.90, -0.40, rot=45, scale=0.80, sink=0.025)
place('RD2_Broadleaf_Hosta', 5.40, 0.50, rot=160, scale=0.76, sink=0.025)
place('RD2_Broadleaf_Dock', -1.90, -3.50, rot=30, scale=0.80, sink=0.025)
place('RD2_Fern_Sword', -4.90, 0.70, rot=300, scale=0.82, sink=0.025)
place('RD2_Fern_Lady', -0.90, 1.70, rot=90, scale=0.72, sink=0.025)
place('RD2_Broadleaf_Hosta', 3.30, -2.35, rot=200, scale=0.78, sink=0.025)
place('RD2_Broadleaf_Dock', -4.20, 2.05, rot=20, scale=0.76, sink=0.025)

# TREE-1B reference trees (visual prototypes only, no UE integration here)
trees = []
if ROSETTE is not None:
    tree_specs = [
        ((-5.00, 5.25), 5.60, 3101, 1.22),
        ((0.25, 6.70), 6.10, 3102, 1.32),
        ((4.95, 4.85), 5.35, 3103, 1.18),
        ((-1.80, 7.45), 6.40, 3104, 1.36),
        ((6.55, 6.15), 5.30, 3105, 1.12),
        ((-8.60, 8.00), 5.80, 3106, 1.25),
        ((8.80, 8.20), 5.70, 3107, 1.25),
        ((-4.50, 10.20), 6.60, 3108, 1.35),
        ((2.60, 10.80), 6.80, 3109, 1.40),
        ((7.20, 11.00), 6.00, 3110, 1.28),
        ((-6.90, 2.90), 5.20, 3111, 1.15),
    ]
    for loc, H, seed, sc in tree_specs:
        wood, clusters = SH.build_reference_tree(ROSETTE, ROSETTE_CENTER, trees_col, loc, H, seed, scale=sc)
        trees.append((wood, clusters))

# ---------------------------------------------------------------- world / lights / camera
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
try:
    scene.cycles.use_denoising = True
except Exception:
    pass
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = 'PNG'
scene.render.film_transparent = False
try:
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'
except Exception:
    pass

world = bpy.data.worlds.new('RD2_SceneWorld')
scene.world = world
world.use_nodes = True
wn = world.node_tree
bg_env = wn.nodes.get('Background')
bg_env.name = 'RD2_EnvLight'
bg_cam = wn.nodes.new('ShaderNodeBackground')
bg_cam.name = 'RD2_CamSky'
lp = wn.nodes.new('ShaderNodeLightPath')
mixw = wn.nodes.new('ShaderNodeMixShader')
wn.links.new(lp.outputs['Is Camera Ray'], mixw.inputs['Fac'])
wn.links.new(bg_env.outputs['Background'], mixw.inputs[1])
wn.links.new(bg_cam.outputs['Background'], mixw.inputs[2])
world_out = wn.nodes.get('World Output')
if world_out is not None:
    wn.links.new(mixw.outputs['Shader'], world_out.inputs['Surface'])

def add_sun(name):
    ld = bpy.data.lights.new(name, 'SUN')
    ob = bpy.data.objects.new(name, ld)
    light_col.objects.link(ob)
    return ob

key = add_sun('RD2_SceneKey')
fill = add_sun('RD2_SceneFill')

def orient_sun(ob, to_sun):
    d = Vector(to_sun).normalized()
    ob.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()

def set_lighting(kind):
    if kind == 'hero':
        bg_env.inputs['Color'].default_value = (0.56, 0.60, 0.68, 1.0)
        bg_env.inputs['Strength'].default_value = 0.88
        bg_cam.inputs['Color'].default_value = (0.82, 0.72, 0.58, 1.0)
        bg_cam.inputs['Strength'].default_value = 0.95
        orient_sun(key, (-0.68, 0.28, 0.42))
        key.data.energy = 5.0
        key.data.color = (1.0, 0.78, 0.50)
        key.data.angle = 0.08
        orient_sun(fill, (0.45, -0.65, 0.38))
        fill.data.energy = 1.10
        fill.data.color = (0.70, 0.80, 1.0)
        fill.data.angle = 0.65
        scene.view_settings.exposure = 0.32
    else:
        bg_env.inputs['Color'].default_value = (0.62, 0.72, 0.82, 1.0)
        bg_env.inputs['Strength'].default_value = 1.15
        bg_cam.inputs['Color'].default_value = (0.62, 0.74, 0.86, 1.0)
        bg_cam.inputs['Strength'].default_value = 1.05
        orient_sun(key, (-0.32, -0.42, 0.85))
        key.data.energy = 3.6
        key.data.color = (1.0, 0.96, 0.88)
        key.data.angle = 0.20
        orient_sun(fill, (0.50, 0.35, 0.40))
        fill.data.energy = 0.75
        fill.data.color = (0.65, 0.78, 1.0)
        fill.data.angle = 0.60
        scene.view_settings.exposure = 0.22

cam_data = bpy.data.cameras.new('RD2_SceneCamera')
cam = bpy.data.objects.new('RD2_SceneCamera', cam_data)
light_col.objects.link(cam)
scene.camera = cam

def aim(loc, target, lens):
    cam.location = Vector(loc)
    cam_data.lens = lens
    d = Vector(target) - cam.location
    cam.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()

SHOTS = [
    ('scene_01_overview_neutral', (6.4, -12.8, 5.3), (-0.25, 0.7, 2.15), 38, 1152, 720, 'neutral', 48),
    ('scene_02_eye_level_neutral', (0.15, -7.4, 1.68), (-0.15, 1.0, 1.55), 33, 1152, 720, 'neutral', 48),
    ('scene_03_close_understory', (-1.85, -3.55, 0.88), (-1.75, -0.65, 0.38), 43, 1152, 720, 'neutral', 48),
    ('scene_04_close_rocks_shrub', (3.55, -3.65, 1.15), (1.35, 0.55, 0.62), 48, 1152, 720, 'neutral', 48),
    ('scene_05_close_deadwood', (1.20, -3.70, 1.20), (-0.45, -1.10, 0.34), 48, 1152, 720, 'neutral', 48),
    ('scene_06_hero_golden', (5.3, -9.6, 3.05), (-0.2, 0.8, 1.62), 40, 1280, 720, 'hero', 64),
]

# Save editable scene blend with neutral lighting and overview camera.
set_lighting('neutral')
aim(SHOTS[0][1], SHOTS[0][2], SHOTS[0][3])
scene.render.resolution_x = 1152
scene.render.resolution_y = 720
scene.cycles.samples = 48
bpy.ops.wm.save_as_mainfile(filepath=SCENE_BLEND)
print('RD2_SCENE_SAVED', SCENE_BLEND)

for name, loc, target, lens, rx, ry, kind, samples in SHOTS:
    if ONLY and name not in ONLY:
        continue
    set_lighting(kind)
    aim(loc, target, lens)
    if FAST:
        rx = int(rx * 0.7); ry = int(ry * 0.7); samples = max(8, int(samples * 0.5))
    scene.render.resolution_x = rx
    scene.render.resolution_y = ry
    scene.cycles.samples = samples
    scene.render.filepath = os.path.join(SCENE_RENDERS, name + '.png')
    try:
        bpy.ops.render.render(write_still=True)
        print('RD2_SCENE_RENDERED', name)
    except Exception:
        print('RD2_SCENE_RENDER_ERR', name, traceback.format_exc())
print('RD2_SCENE_DONE')
