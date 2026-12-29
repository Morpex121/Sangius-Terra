# TERRALAB-BLENDER-RD-2: build the reusable natural asset library,
# export GLBs, save editable RD2_assets.blend, and render studio variant shots.
# Run: blender.exe --background --python scripts/build_rd2_assets.py
import bpy, math, os, sys, json, traceback
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import rd2_common as C
import rd2_understory as U
import rd2_shrubs as S
import rd2_rocks as R
import rd2_deadwood as D

ASSETS_DIR = os.path.join(ROOT, 'assets')
EXPORTS_DIR = os.path.join(ASSETS_DIR, 'exports')
RENDERS_DIR = os.path.join(ROOT, 'renders', 'variants')
for d in (ASSETS_DIR, EXPORTS_DIR, RENDERS_DIR):
    os.makedirs(d, exist_ok=True)

C.reset_scene()
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1.0

FAMILIES = {}
def col(name):
    if name not in FAMILIES:
        FAMILIES[name] = C.new_collection(name)
    return FAMILIES[name]

SPECS = []
def add_asset(ob, family, seed, generator, notes):
    SPECS.append({'name': ob.name, 'ob': ob, 'family': family, 'seed': seed,
                  'generator': generator, 'notes': notes})

def build_all():
    add_asset(U.build_fern('RD2_Fern_Sword', seed=101, scheme='sword', fronds=11,
                           length=1.02, reach_scale=0.64, up=1.05, droop=0.55,
                           pinna_scale=0.160, pinna_pairs=15, coll=col('RD2_Understory')),
              'Understory', 101, 'rd2_understory.build_fern(sword)',
              'Upright vase sword fern, cool deep-green pinnae, 11 arching fronds')
    add_asset(U.build_fern('RD2_Fern_Lady', seed=203, scheme='lady', fronds=12,
                           length=0.90, reach_scale=0.84, up=0.90, droop=0.60,
                           pinna_scale=0.140, pinna_pairs=16, coll=col('RD2_Understory')),
              'Understory', 203, 'rd2_understory.build_fern(lady)',
              'Low spreading lady fern, brighter young tips, 12 arching fronds')
    add_asset(U.build_hosta('RD2_Broadleaf_Hosta', seed=301, leaves=9,
                            coll=col('RD2_Understory')),
              'Understory', 301, 'rd2_understory.build_hosta',
              'Blue-green hosta rosette, broad folded/wavy ovate leaves + light midrib')
    add_asset(U.build_dock('RD2_Broadleaf_Dock', seed=402, leaves=7,
                           coll=col('RD2_Understory')),
              'Understory', 402, 'rd2_understory.build_dock',
              'Upright wild dock rosette, crinkled olive leaves, reddish petioles')
    add_asset(S.build_hazel('RD2_Shrub_Hazel', seed=501, coll=col('RD2_Shrubs')),
              'Shrubs', 501, 'rd2_shrubs.build_hazel',
              'Multi-stem vase hazel, broad ovate leaves, 6 stems + arching twigs')
    add_asset(S.build_buckthorn('RD2_Shrub_Buckthorn', seed=602, coll=col('RD2_Shrubs')),
              'Shrubs', 602, 'rd2_shrubs.build_buckthorn',
              'Upright twiggy buckthorn, narrow sage/silver leaves')
    add_asset(S.build_juniper('RD2_Shrub_Juniper', seed=703, coll=col('RD2_Shrubs')),
              'Shrubs', 703, 'rd2_shrubs.build_juniper',
              'Low spreading juniper, blue-green needle sprays on 4 main stems')
    add_asset(R.build_boulder('RD2_Rock_Boulder', seed=801, coll=col('RD2_Rocks')),
              'Rocks', 801, 'rd2_rocks.build_boulder',
              'Moss-backed broken boulder, chipped facets, ~1.3 m wide')
    add_asset(R.build_shale('RD2_Rock_Shale', seed=902, coll=col('RD2_Rocks')),
              'Rocks', 902, 'rd2_rocks.build_shale',
              'Layered tilted shale outcrop, 4 overlapping fractured slabs')
    add_asset(R.build_cobble('RD2_Rock_Cobble', seed=1003, coll=col('RD2_Rocks')),
              'Rocks', 1003, 'rd2_rocks.build_cobble',
              'Rounded river cobble, soft facets, warm/cool face variation')
    add_asset(R.build_chip('RD2_Rock_Chip', seed=1104, coll=col('RD2_Rocks')),
              'Rocks', 1104, 'rd2_rocks.build_chip',
              'Small angular rock fragment / scree chip')
    add_asset(D.build_branch('RD2_Deadwood_Branch', seed=1201, coll=col('RD2_Deadwood')),
              'Deadwood', 1201, 'rd2_deadwood.build_branch',
              'Fallen weathered branch with forks, snapped splintered ends')
    add_asset(D.build_stump('RD2_Deadwood_Stump', seed=1302, coll=col('RD2_Deadwood')),
              'Deadwood', 1302, 'rd2_deadwood.build_stump',
              'Old broken stump with jagged heartwood top, buttress roots, moss')

build_all()
bpy.context.view_layer.update()

manifest = {'units': 'metres (Blender metric, scale 1.0)', 'assets': []}
for s in SPECS:
    ob = s['ob']
    st = C.obj_stats(ob)
    st.update({'name': s['name'], 'family': s['family'], 'seed': s['seed'],
               'generator': s['generator'], 'blend_path': 'assets/RD2_assets.blend',
               'export_path': 'assets/exports/%s.glb' % s['name'],
               'notes': s['notes'],
               'two_sided_materials': [m.name for m in ob.data.materials if not m.use_backface_culling],
               'opaque': True, 'textures': []})
    manifest['assets'].append(st)
    print('RD2_ASSET', s['name'], st['verts_blender'], st['tris_blender'],
          st['dims_m'], st['material_slots'])

# Export GLBs with object at origin, identity transform.
bpy.ops.object.select_all(action='DESELECT')
for s in SPECS:
    ob = s['ob']
    ob.location = (0, 0, 0)
for s in SPECS:
    ob = s['ob']
    bpy.ops.object.select_all(action='DESELECT')
    ob.hide_set(False)
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    try:
        bpy.ops.export_scene.gltf(filepath=os.path.join(EXPORTS_DIR, s['name'] + '.glb'),
                                  export_format='GLB', use_selection=True, export_apply=True)
        print('RD2_EXPORT', s['name'])
    except Exception as e:
        print('RD2_EXPORT_ERR', s['name'], e)
    ob.select_set(False)

# Layout assets in rows for the editable display .blend.
row_y = {'Understory': 0.0, 'Shrubs': 3.4, 'Rocks': 6.6, 'Deadwood': 9.0}
cursor = {'Understory': 0.0, 'Shrubs': 0.0, 'Rocks': 0.0, 'Deadwood': 0.0}
for s in SPECS:
    ob = s['ob']
    me = ob.data
    xs = [v.co.x for v in me.vertices]; ys = [v.co.y for v in me.vertices]
    w = max(xs) - min(xs); d = max(ys) - min(ys)
    gap = 0.55
    ob.location = (cursor[s['family']] - min(xs), row_y[s['family']] - min(ys), 0.0)
    cursor[s['family']] += w + gap
# Add a title-friendly simple ground plane to the display blend? Keep only assets, clean.
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(ASSETS_DIR, 'RD2_assets.blend'))
print('RD2_SAVED_BLEND')

# ---------------------------------------------------------------- studio renders
# Reset objects to origin for per-asset renders; add stage/lights/camera.
for s in SPECS:
    s['ob'].location = (0, 0, 0)
stage_col = bpy.data.collections.new('RD2_Studio')
scene.collection.children.link(stage_col)
gm = C.mesh_object('RD2_StudioGround', [(-12, -12, 0), (12, -12, 0), (12, 12, 0), (-12, 12, 0)],
                   [(0, 1, 2, 3)],
                   [C.make_material('RD2_StudioGroundMat', (98, 104, 94), 0.92, 0.12)],
                   collection=stage_col, recalc=False)
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = 28
try:
    scene.cycles.use_denoising = True
except Exception:
    pass
scene.render.resolution_x = 640
scene.render.resolution_y = 400
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = 'PNG'
scene.render.film_transparent = False
try:
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'
    scene.view_settings.exposure = 0.05
except Exception:
    pass
world = bpy.data.worlds.new('RD2_StudioWorld')
scene.world = world
world.use_nodes = True
bg = world.node_tree.nodes.get('Background')
if bg:
    bg.inputs['Color'].default_value = (0.44, 0.54, 0.64, 1.0)
    bg.inputs['Strength'].default_value = 0.65

def add_light(name, loc, rot, energy, color=(1, 1, 1), angle=0.15):
    ld = bpy.data.lights.new(name, 'SUN')
    ld.energy = energy
    ld.color = color
    ld.angle = angle
    ob = bpy.data.objects.new(name, ld)
    stage_col.objects.link(ob)
    ob.location = loc
    ob.rotation_euler = rot
    return ob

add_light('RD2_Key', (4, -5, 8), (math.radians(48), 0, math.radians(32)), 3.3, (1.0, 0.94, 0.84), 0.12)
add_light('RD2_Fill', (-5, 3, 5), (math.radians(55), 0, math.radians(-130)), 0.9, (0.66, 0.80, 1.0), 0.5)

cam_data = bpy.data.cameras.new('RD2_StudioCam')
cam = bpy.data.objects.new('RD2_StudioCam', cam_data)
stage_col.objects.link(cam)
scene.camera = cam

def look_at(ob, target):
    d = Vector(target) - ob.location
    ob.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()

scene.render.filepath = os.path.join(RENDERS_DIR, 'preview')
for s in SPECS:
    ob = s['ob']
    for t in SPECS:
        t['ob'].hide_render = (t is not s)
    st = C.obj_stats(ob)
    dx, dy, dz = st['dims_m']
    bx0, by0, bz0 = st['bounds_min']
    cx, cy, cz = bx0 + dx * 0.5, by0 + dy * 0.5, bz0 + dz * 0.5
    lens = 50.0
    hfov = 2.0 * math.atan(18.0 / lens)
    vfov = 2.0 * math.atan(math.tan(hfov * 0.5) * (400.0 / 640.0))
    az = math.radians(-38.0) if s['family'] != 'Deadwood' else math.radians(-48.0)
    elev = math.radians(23.0)
    proj_w = dx * abs(math.cos(az)) + dy * abs(math.sin(az))
    dist = max(proj_w / (2.0 * math.tan(hfov * 0.5)),
               dz / (2.0 * math.tan(vfov * 0.5))) * 1.14
    tgt = Vector((cx, cy, cz))
    cam_data.lens = lens
    cam.location = tgt + Vector((math.sin(az) * math.cos(elev), -math.cos(az) * math.cos(elev), math.sin(elev))) * dist
    look_at(cam, tgt)
    scene.render.filepath = os.path.join(RENDERS_DIR, s['name'] + '.png')
    try:
        bpy.ops.render.render(write_still=True)
        print('RD2_RENDERED', s['name'])
    except Exception:
        print('RD2_RENDER_ERR', s['name'], traceback.format_exc())

manifest['family_display_rows'] = row_y
with open(os.path.join(ASSETS_DIR, 'manifest_assets.json'), 'w', encoding='utf-8') as f:
    json.dump(manifest, f, ensure_ascii=False, indent=2)
print('RD2_BUILD_DONE', len(SPECS))
