# TERRALAB-VISUAL-MATERIAL-TRIAL-1: read-only Unreal asset parameter dump.
# Run in the project's own worktree via UnrealEditor-Cmd -run=pythonscript -script=this.
import unreal as u, json, os, traceback

ROOT = '/Game/SangiusTerra/Materials/Visuals/'
OUT = r'C:/Users/Hasee/Desktop/projekt/Game-Tree1B/Game/docs/TERRALAB-VISUAL-MATERIAL-TRIAL-1/material_ue_dump.json'
NAMES = [
    'M_ST_Master', 'M_ST_GroveBark', 'M_ST_GroveCanopy', 'M_ST_GroveFoliage',
    'M_ST_GroveMeadow', 'M_ST_GroveMineral',
    'MI_ST_Copper', 'MI_ST_Iron', 'MI_ST_MildSteel', 'MI_ST_Aluminium',
    'MI_ST_Acacia', 'MI_ST_Alder', 'MI_ST_Leafcrown', 'MI_ST_Loam',
    'MI_ST_GroveGrass', 'MI_ST_GroveFlower', 'MI_ST_GroveBush',
    'MI_PREVIEW_Cut_Granite', 'MI_PREVIEW_Damage_Granite', 'MI_PREVIEW_Oxidation_Copper',
]
E = u.MaterialEditingLibrary
res = {'engine': u.SystemLibrary.get_engine_version(), 'assets': {}}

def safe(fn, *a, **k):
    try:
        v = fn(*a, **k)
        if isinstance(v, (u.LinearColor, u.LinearColor, u.Vector, u.Color)):
            return [round(v.r, 5), round(v.g, 5), round(v.b, 5), round(getattr(v, 'a', 1.0), 5)]
        if isinstance(v, (int, float, str, bool)) or v is None:
            return v
        return str(v)
    except Exception as ex:
        return 'ERR:' + str(ex)

for name in NAMES:
    path = ROOT + name + '.' + name
    ent = {'path': path}
    try:
        a = u.load_asset(path)
        if not a:
            ent['missing'] = True
        else:
            ent['class'] = a.get_class().get_name()
            if isinstance(a, u.MaterialInstanceConstant):
                parent = safe(lambda: a.get_editor_property('parent'))
                if hasattr(parent, 'get_path_name'):
                    parent = parent.get_path_name()
                ent['parent'] = str(parent)
                ent['scalars'] = {}
                ent['vectors'] = {}
                ent['textures'] = {}
                for p in ['Roughness', 'Metallic', 'UVScale', 'NormalStrength', 'EmissiveStrength', 'Opacity',
                          'CutSurface', 'Damage', 'Oxidation']:
                    ent['scalars'][p] = safe(E.get_material_instance_scalar_parameter_value, a, p)
                for p in ['Tint', 'Accent', 'EmissiveColor']:
                    ent['vectors'][p] = safe(E.get_material_instance_vector_parameter_value, a, p)
                for p in ['BaseColorTexture', 'NormalTexture', 'ORMTexture']:
                    val = safe(E.get_material_instance_texture_parameter_value, a, p) if hasattr(E, 'get_material_instance_texture_parameter_value') else 'API_MISSING'
                    ent['textures'][p] = val
                try:
                    tp = a.get_editor_property('texture_parameter_values')
                    ent['texture_parameter_values'] = [
                        [str(t.get_editor_property('parameter_info').get_editor_property('name')),
                         str(t.get_editor_property('parameter_value').get_path_name()) if t.get_editor_property('parameter_value') else None]
                        for t in tp]
                except Exception as ex:
                    ent['texture_parameter_values'] = 'ERR:' + str(ex)
            elif isinstance(a, u.Material):
                ent['blend_mode'] = safe(lambda: a.get_editor_property('blend_mode'))
                ent['two_sided'] = safe(lambda: a.get_editor_property('two_sided'))
                ent['scalar_names'] = safe(E.get_scalar_parameter_names, a)
                ent['vector_names'] = safe(E.get_vector_parameter_names, a)
                ent['texture_names'] = safe(E.get_texture_parameter_names, a)
            else:
                ent['note'] = 'not a material/material instance'
        ent['ok'] = True
    except Exception:
        ent['error'] = traceback.format_exc()
    res['assets'][name] = ent

try:
    res['material_editing_methods'] = [m for m in dir(E) if not m.startswith('_')][:120]
except Exception:
    pass
os.makedirs(os.path.dirname(OUT), exist_ok=True)
with open(OUT, 'w', encoding='utf-8') as f:
    json.dump(res, f, ensure_ascii=False, indent=2)
print('MT1_UE_DUMP_DONE ' + OUT)
