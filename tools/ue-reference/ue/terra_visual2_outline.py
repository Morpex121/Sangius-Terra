# TERRALAB-VISUAL-2: selective outline post-process material.
# SceneDepth provides smooth silhouette edges; CustomDepth+Stencil gate it to
# marked targets/terrain and reject pixels covered by unmarked grass/water/props.
# Run in UE editor OUTSIDE PIE. Idempotent: rebuilds M_ST_CelPostProcess.
import unreal as u
E = u.MaterialEditingLibrary
A = u.EditorAssetLibrary
P = u.MaterialProperty
ROOT = '/Game/SangiusTerra/Materials/Visuals/'
assert not u.EditorLevelLibrary.get_pie_worlds(False), 'stop PIE before authoring'

name = 'M_ST_CelPostProcess'
path = ROOT + name
if A.does_asset_exist(path):
    A.delete_asset(path)
m = u.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT.rstrip('/'), u.Material, u.MaterialFactoryNew())
assert m
m.set_editor_property('material_domain', u.MaterialDomain.MD_POST_PROCESS)
m.set_editor_property('blendable_location', u.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

def node(kind, x, y):
    return E.create_material_expression(m, kind, x, y)

def link(a, apin, b, bpin):
    assert E.connect_material_expressions(a, apin, b, bpin), (a.get_name(), apin, b.get_name(), bpin)

def pvec(nm, default, x, y):
    p = node(u.MaterialExpressionVectorParameter, x, y)
    p.set_editor_property('parameter_name', nm)
    p.set_editor_property('default_value', default)
    return p

def pscalar(nm, default, x, y):
    p = node(u.MaterialExpressionScalarParameter, x, y)
    p.set_editor_property('parameter_name', nm)
    p.set_editor_property('default_value', default)
    return p

tc = node(u.MaterialExpressionTextureCoordinate, -1800, -300)
ref = node(u.MaterialExpressionSceneTexture, -1800, -140)
ref.set_editor_property('scene_texture_id', u.SceneTextureId.PPI_POST_PROCESS_INPUT0)
link(tc, '', ref, 'UVs')

def offset_uv(dx, dy, x, y):
    v = node(u.MaterialExpressionConstant2Vector, x, y)
    v.set_editor_property('r', dx)
    v.set_editor_property('g', dy)
    mul = node(u.MaterialExpressionMultiply, x + 220, y)
    link(ref, 'InvSize', mul, 'A')
    link(v, '', mul, 'B')
    add = node(u.MaterialExpressionAdd, x + 420, y)
    link(tc, '', add, 'A')
    link(mul, '', add, 'B')
    return add

uv_l = offset_uv(-1.0, 0.0, -1600, 60)
uv_r = offset_uv(1.0, 0.0, -1600, 200)
uv_u = offset_uv(0.0, -1.0, -1600, 340)
uv_d = offset_uv(0.0, 1.0, -1600, 480)

def sample(sid, uv_node, x, y):
    s = node(u.MaterialExpressionSceneTexture, x, y)
    s.set_editor_property('scene_texture_id', sid)
    link(uv_node, '', s, 'UVs')
    return s

c0 = sample(u.SceneTextureId.PPI_POST_PROCESS_INPUT0, tc, -800, -620)
sd0 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, tc, -800, -480)
sd1 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_l, -800, -360)
sd2 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_r, -800, -240)
sd3 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_u, -800, -120)
sd4 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_d, -800, 0)
cd0 = sample(u.SceneTextureId.PPI_CUSTOM_DEPTH, tc, -800, 120)
st0 = sample(u.SceneTextureId.PPI_CUSTOM_STENCIL, tc, -800, 240)

expr = node(u.MaterialExpressionCustom, -260, -80)
pins = []
for key in ['C0', 'SD0', 'SD1', 'SD2', 'SD3', 'SD4', 'CD0', 'ST0',
            'OutlineColor', 'EdgeStrength', 'DepthLow', 'DepthHigh', 'StencilFloor']:
    pin = u.CustomInput()
    pin.set_editor_property('input_name', key)
    pins.append(pin)
expr.set_editor_property('inputs', pins)
expr.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
expr.set_editor_property('code', r'''
float3 c = C0.rgb;
float sv = max(max(ST0.r, ST0.g), max(ST0.b, ST0.a));
float marked = saturate((sv - StencilFloor) * 8.0);
float sd0 = max(SD0.r, 1.0);
// CustomDepth equals the visible SceneDepth only on the marked surface; an
// unmarked blade/water/prop in front makes the ratios diverge and is excluded.
float visible = saturate(1.0 - abs(sd0 - CD0.r) / sd0 * 20.0);
float relD = (abs(SD1.r - SD2.r) + abs(SD3.r - SD4.r)) / sd0;
float edge = smoothstep(DepthLow, DepthHigh, relD) * marked * visible;
return lerp(c, OutlineColor.rgb, saturate(edge * EdgeStrength));
''')

outline = pvec('OutlineColor', u.LinearColor(0.018, 0.016, 0.032, 1.0), -200, 340)
edge_s = pscalar('EdgeStrength', 0.62, -200, 460)
dlow = pscalar('DepthLow', 0.04, -200, 540)
dhigh = pscalar('DepthHigh', 0.16, -200, 620)
sfloor = pscalar('StencilFloor', 0.25, -200, 700)

for s, key in [(c0, 'C0'), (sd0, 'SD0'), (sd1, 'SD1'), (sd2, 'SD2'), (sd3, 'SD3'),
               (sd4, 'SD4'), (cd0, 'CD0'), (st0, 'ST0')]:
    link(s, 'Color', expr, key)
link(outline, '', expr, 'OutlineColor')
link(edge_s, '', expr, 'EdgeStrength')
link(dlow, '', expr, 'DepthLow')
link(dhigh, '', expr, 'DepthHigh')
link(sfloor, '', expr, 'StencilFloor')
assert E.connect_material_property(expr, '', P.MP_EMISSIVE_COLOR)
errs = E.recompile_material(m)
assert not errs, errs
assert A.save_loaded_asset(m, False)
u.log('TVIS2 outline: selective SceneDepth+CustomStencil PP rebuilt')
