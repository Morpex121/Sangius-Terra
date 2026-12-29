# TERRALAB-VISUAL-MATERIAL-TRIAL-1: lightweight validation of own artifacts.
import bpy, os, json, sys

ROOT = r'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-VISUAL-MATERIAL-TRIAL-1'
ok = True
for tag in ('baseline', 'experiment'):
    p = os.path.join(ROOT, 'assets', 'MaterialTrial_%s.blend' % tag)
    if not os.path.exists(p):
        print('MT_VALIDATE MISSING_BLEND', tag); ok = False; continue
    bpy.ops.wm.open_mainfile(filepath=p)
    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    mats = [m.name for m in bpy.data.materials if m.name.startswith('MT_')]
    unassigned = [o.name for o in meshes if len(o.data.materials) == 0 and not o.hide_render]
    print('MT_VALIDATE', tag, 'objects', len(bpy.data.objects), 'meshes', len(meshes),
          'mt_materials', len(mats), 'images', len(bpy.data.images), 'libs', len(bpy.data.libraries))
    if unassigned:
        print('MT_VALIDATE UNASSIGNED', tag, unassigned[:6]); ok = False
    if len(bpy.data.libraries) != 0:
        print('MT_VALIDATE EXTERNAL_LIBS', tag); ok = False
    need = ['MT_Approx_MI_ST_Alder_' + tag, 'MT_Approx_MI_ST_Leafcrown_' + tag,
            'MT_Approx_MI_ST_Iron_' + tag, 'MT_Approx_MI_ST_GroveGrass_' + tag,
            'MT_Approx_MI_ST_Loam_' + tag, 'MT_Approx_MI_ST_Acacia_' + tag,
            'MT_Copper_' + tag]
    for n in need:
        if n not in bpy.data.materials:
            print('MT_VALIDATE MISSING_MAT', tag, n); ok = False
    # recorded proof that experiment blends use the experiment copy materials
    if tag == 'experiment':
        a = bpy.data.objects.get('MT_Tree_Alder_Wood')
        if a and a.data.materials[0].name != 'MT_Approx_MI_ST_Alder_experiment':
            print('MT_VALIDATE Alder experiment slot wrong'); ok = False
    if tag == 'baseline':
        a = bpy.data.objects.get('MT_Tree_Alder_Wood')
        if a and a.data.materials[0].name != 'MT_Approx_MI_ST_Alder_baseline':
            print('MT_VALIDATE Alder baseline slot wrong'); ok = False

du = json.load(open(os.path.join(ROOT, 'material_ue_dump.json'), encoding='utf-8'))
missing = [k for k, v in du['assets'].items() if v.get('missing')]
print('MT_VALIDATE ue_dump_assets', len(du['assets']), 'missing', missing)
if missing:
    ok = False
# all owner masters must report no texture params (texture-free contract)
for k in ('M_ST_Master', 'M_ST_GroveBark', 'M_ST_GroveCanopy', 'M_ST_GroveFoliage', 'M_ST_GroveMeadow', 'M_ST_GroveMineral'):
    tn = str(du['assets'][k].get('texture_names', '')).strip()
    if tn not in ('[]', '', 'None'):
        print('MT_VALIDATE MASTER_HAS_TEXTURES', k, tn); ok = False
print('MT_VALIDATE_RESULT', 'PASS' if ok else 'FAIL')
if not ok:
    sys.exit(1)
