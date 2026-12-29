# TERRALAB-BLENDER-RD-2: open .blend files, verify mesh/material consistency and GLB readability.
import bpy, os, sys, json, struct

ROOT = r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-BLENDER-RD-2'
MAN = json.load(open(os.path.join(ROOT, 'assets', 'manifest_assets.json'), encoding='utf-8'))
ok = True

bpy.ops.wm.open_mainfile(filepath=os.path.join(ROOT, 'assets', 'RD2_assets.blend'))
print('RD2_VALIDATE assets_blend_objects', len(bpy.data.objects))
for a in MAN['assets']:
    ob = bpy.data.objects.get(a['name'])
    if ob is None or ob.type != 'MESH':
        print('RD2_VALIDATE_MISSING', a['name']); ok = False; continue
    me = ob.data
    me.calc_loop_triangles()
    if len(me.vertices) != a['verts_blender'] or len(me.loop_triangles) != a['tris_blender']:
        print('RD2_VALIDATE_MISMATCH', a['name'], len(me.vertices), len(me.loop_triangles)); ok = False
    if [m.name for m in me.materials] != a['material_slots']:
        print('RD2_VALIDATE_MAT_MISMATCH', a['name']); ok = False
    if len(me.materials) == 0:
        print('RD2_VALIDATE_NO_MAT', a['name']); ok = False
if len(bpy.data.images) != 0:
    print('RD2_VALIDATE_UNEXPECTED_IMAGES', len(bpy.data.images)); ok = False
if len(bpy.data.libraries) != 0:
    print('RD2_VALIDATE_EXTERNAL_LIBS', len(bpy.data.libraries)); ok = False
print('RD2_VALIDATE_ASSETS', 'OK' if ok else 'FAIL')

bpy.ops.wm.open_mainfile(filepath=os.path.join(ROOT, 'assets', 'RD2_scene.blend'))
sc = bpy.context.scene
names = [o.name for o in bpy.data.objects]
req = ['RD2_SceneGround', 'RD2_ScenePath', 'RD2_SceneGrass', 'RD2_SceneCamera', 'RD2_SceneKey']
for r in req:
    if r not in names:
        print('RD2_VALIDATE_SCENE_MISSING', r); ok = False
meshes = [o for o in bpy.data.objects if o.type == 'MESH']
unassigned = [o.name for o in meshes if len(o.data.materials) == 0]
if unassigned:
    print('RD2_VALIDATE_SCENE_UNASSIGNED', unassigned[:5]); ok = False
print('RD2_VALIDATE scene_objects', len(names), 'meshes', len(meshes),
      'lights', len([o for o in bpy.data.objects if o.type == 'LIGHT']),
      'collections', len(bpy.data.collections))
if len(bpy.data.libraries) != 0:
    print('RD2_VALIDATE_SCENE_EXTERNAL_LIBS', len(bpy.data.libraries)); ok = False
ref_trees = [o for o in names if o.startswith('RD2_RefTree_') and o.endswith('_Wood')]
ros = [o for o in names if 'RefTree_' in o and 'Rosette' in o]
print('RD2_VALIDATE reference_trees', len(ref_trees), 'reference_rosettes', len(ros))
if len(ref_trees) < 5:
    ok = False

# quick binary/JSON check of every exported GLB
for a in MAN['assets']:
    gp = os.path.join(ROOT, a['export_path'].replace('/', os.sep))
    data = open(gp, 'rb').read()
    magic, ver, length = struct.unpack('<4sII', data[:12])
    if magic != b'glTF' or ver != 2 or length != len(data):
        print('RD2_VALIDATE_GLB_BAD', a['name']); ok = False; continue
    clen, ctype = struct.unpack('<I4s', data[12:20])
    j = json.loads(data[20:20 + clen].decode('utf-8'))
    if not j.get('meshes') or not j.get('materials'):
        print('RD2_VALIDATE_GLB_EMPTY', a['name']); ok = False
print('RD2_VALIDATE_SCENE', 'OK' if ok else 'FAIL')
print('RD2_VALIDATE_RESULT', 'PASS' if ok else 'FAIL')
if not ok:
    sys.exit(1)
