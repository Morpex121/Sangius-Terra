# TERRALAB-VISUAL-1: author the stylized material family additions.
# Run in the UE editor OUTSIDE PIE (Monolith run_python execute_file).
# Idempotent: refreshes code/parameters of the authored assets.
# Touches only visual assets under /Game/SangiusTerra/Materials/Visuals.
import unreal as u
E = u.MaterialEditingLibrary
A = u.EditorAssetLibrary
P = u.MaterialProperty
ROOT = '/Game/SangiusTerra/Materials/Visuals/'
assert not u.EditorLevelLibrary.get_pie_worlds(False), 'stop PIE before authoring materials'

# ---------------------------------------------------------------- shared HLSL
COMMON = """
struct STSurface {
 float hash2(float2 p) {
   float3 q=frac(p.xyx*float3(.1031,.1030,.0973));
   q+=dot(q,q.yzx+33.33);
   return frac((q.x+q.y)*q.z);
 }
 float n(float2 p) {
   float2 i=floor(p),f=frac(p);
   f=f*f*(3.-2.*f);
   return lerp(lerp(hash2(i),hash2(i+float2(1,0)),f.x),
               lerp(hash2(i+float2(0,1)),hash2(i+1.),f.x),f.y);
 }
};
STSurface st;
"""

# ---------------------------------------------------------------- 1. cel look PP
def build_post_process():
    name = 'M_ST_CelPostProcess'
    path = ROOT + name
    if A.does_asset_exist(path):
        A.delete_asset(path)
    fac = u.MaterialFactoryNew()
    m = u.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT.rstrip('/'), u.Material, fac)
    assert m
    m.set_editor_property('material_domain', u.MaterialDomain.MD_POST_PROCESS)
    m.set_editor_property('blendable_location', u.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

    def node(kind, x, y):
        return E.create_material_expression(m, kind, x, y)

    def link(a, apin, b, bpin):
        assert E.connect_material_expressions(a, apin, b, bpin), (a.get_name(), apin, b.get_name(), bpin)

    def param_vec(name_, default, x, y):
        p = node(u.MaterialExpressionVectorParameter, x, y)
        p.set_editor_property('parameter_name', name_)
        p.set_editor_property('default_value', default)
        return p

    def param_scalar(name_, default, x, y):
        p = node(u.MaterialExpressionScalarParameter, x, y)
        p.set_editor_property('parameter_name', name_)
        p.set_editor_property('default_value', default)
        return p

    texcoord = node(u.MaterialExpressionTextureCoordinate, -1700, -300)
    # Screen pixel size comes from a PostProcessInput0 SceneTexture node.
    scene_ref = node(u.MaterialExpressionSceneTexture, -1700, -140)
    scene_ref.set_editor_property('scene_texture_id', u.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    link(texcoord, '', scene_ref, 'UVs')

    def offset_uv(dx, dy, x, y):
        vec = node(u.MaterialExpressionConstant2Vector, x, y)
        vec.set_editor_property('r', dx)
        vec.set_editor_property('g', dy)
        mul = node(u.MaterialExpressionMultiply, x + 220, y)
        link(scene_ref, 'InvSize', mul, 'A')
        link(vec, '', mul, 'B')
        add = node(u.MaterialExpressionAdd, x + 420, y)
        link(texcoord, '', add, 'A')
        link(mul, '', add, 'B')
        return add

    uv_l = offset_uv(-1.0, 0.0, -1500, 60)
    uv_r = offset_uv(1.0, 0.0, -1500, 200)
    uv_u = offset_uv(0.0, -1.0, -1500, 340)
    uv_d = offset_uv(0.0, 1.0, -1500, 480)

    def sample(sid, uv_node, x, y, connect_uv):
        s = node(u.MaterialExpressionSceneTexture, x, y)
        s.set_editor_property('scene_texture_id', sid)
        if connect_uv:
            link(uv_node, '', s, 'UVs')
        return s

    # We do not need the default UV on the central samples only because the
    # node falls back to screen UV; connect explicitly for determinism.
    c0 = sample(u.SceneTextureId.PPI_POST_PROCESS_INPUT0, texcoord, -700, -520, True)
    c1 = sample(u.SceneTextureId.PPI_POST_PROCESS_INPUT0, uv_l, -700, -400, True)
    c2 = sample(u.SceneTextureId.PPI_POST_PROCESS_INPUT0, uv_r, -700, -280, True)
    c3 = sample(u.SceneTextureId.PPI_POST_PROCESS_INPUT0, uv_u, -700, -160, True)
    c4 = sample(u.SceneTextureId.PPI_POST_PROCESS_INPUT0, uv_d, -700, -40, True)
    d0 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, texcoord, -700, 100, True)
    d1 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_l, -700, 220, True)
    d2 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_r, -700, 340, True)
    d3 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_u, -700, 460, True)
    d4 = sample(u.SceneTextureId.PPI_SCENE_DEPTH, uv_d, -700, 580, True)

    expr = node(u.MaterialExpressionCustom, -260, -80)
    pins = []
    for key in ['C0', 'C1', 'C2', 'C3', 'C4', 'D0', 'D1', 'D2', 'D3', 'D4',
                'OutlineColor', 'BandStrength', 'BandCount', 'EdgeStrength', 'LumaEdgeStrength']:
        pin = u.CustomInput()
        pin.set_editor_property('input_name', key)
        pins.append(pin)
    expr.set_editor_property('inputs', pins)
    expr.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
    code = r'''
float3 lw = float3(0.2126, 0.7152, 0.0722);
float3 c = C0.rgb;
float l0 = dot(c, lw);
// soft cel luminance banding; hue preserved
float bands = max(BandCount, 2.0);
float q = floor(l0 * bands + 0.5) / bands;
float ql = lerp(l0, q, saturate(BandStrength));
float3 cel = c * (ql / max(l0, 0.0001));
// depth silhouette outline (4-tap)
float dd0 = max(D0.r, 1.0);
float relD = (abs(D1.r - D2.r) + abs(D3.r - D4.r)) / dd0;
float edgeD = smoothstep(0.055, 0.20, relD);
// luminance crease outline (4-tap)
float l1 = dot(C1.rgb, lw), l2 = dot(C2.rgb, lw), l3 = dot(C3.rgb, lw), l4 = dot(C4.rgb, lw);
float relL = (abs(l1 - l2) + abs(l3 - l4)) / max(l0, 0.03);
float edgeL = smoothstep(0.16, 0.55, relL);
float edge = saturate(max(edgeD * EdgeStrength, edgeL * LumaEdgeStrength));
edge *= saturate((l0 - 0.02) * 8.0);
return lerp(cel, OutlineColor.rgb, edge);
'''
    expr.set_editor_property('code', code)

    outline = param_vec('OutlineColor', u.LinearColor(0.018, 0.016, 0.032, 1.0), -200, 280)
    band_s = param_scalar('BandStrength', 0.0, -200, 400)
    band_n = param_scalar('BandCount', 6.0, -200, 480)
    edge_s = param_scalar('EdgeStrength', 0.55, -200, 560)
    luma_s = param_scalar('LumaEdgeStrength', 0.16, -200, 640)

    for i, s in enumerate([c0, c1, c2, c3, c4, d0, d1, d2, d3, d4]):
        link(s, 'Color', expr, 'C' + str(i) if i < 5 else 'D' + str(i - 5))
    link(outline, '', expr, 'OutlineColor')
    link(band_s, '', expr, 'BandStrength')
    link(band_n, '', expr, 'BandCount')
    link(edge_s, '', expr, 'EdgeStrength')
    link(luma_s, '', expr, 'LumaEdgeStrength')
    assert E.connect_material_property(expr, '', P.MP_EMISSIVE_COLOR)
    errs = E.recompile_material(m)
    assert not errs, errs
    assert A.save_loaded_asset(m, False)
    u.log('TVIS style: CelPostProcess rebuilt')


# ---------------------------------------------------------------- 2. foliage master + MIs
def build_foliage_master():
    name = 'M_ST_GroveFoliage'
    path = ROOT + name
    if A.does_asset_exist(path):
        A.delete_asset(path)
    fac = u.MaterialFactoryNew()
    m = u.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT.rstrip('/'), u.Material, fac)
    assert m
    m.set_editor_property('blend_mode', u.BlendMode.BLEND_OPAQUE)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('used_with_instanced_static_meshes', True)

    def node(kind, x, y):
        return E.create_material_expression(m, kind, x, y)

    def param_vec(nm, default, x, y):
        p = node(u.MaterialExpressionVectorParameter, x, y)
        p.set_editor_property('parameter_name', nm)
        p.set_editor_property('default_value', default)
        return p

    def param_scalar(nm, default, x, y):
        p = node(u.MaterialExpressionScalarParameter, x, y)
        p.set_editor_property('parameter_name', nm)
        p.set_editor_property('default_value', default)
        return p

    world = node(u.MaterialExpressionWorldPosition, -1100, -560)
    uv = node(u.MaterialExpressionTextureCoordinate, -1100, -380)
    tint = param_vec('Tint', u.LinearColor(0.08, 0.2, 0.05, 1.0), -1100, -220)
    accent = param_vec('Accent', u.LinearColor(0.3, 0.5, 0.12, 1.0), -1100, -60)
    expr = node(u.MaterialExpressionCustom, -560, -380)
    pins = []
    for key in ['World', 'UV', 'Tone', 'Accent']:
        pin = u.CustomInput()
        pin.set_editor_property('input_name', key)
        pins.append(pin)
    expr.set_editor_property('inputs', pins)
    expr.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
    expr.set_editor_property('code', COMMON + """
float2 wp = World.xy * 0.01;
float n = st.n(wp * float2(1.7, 1.5));
float n2 = st.n(wp * float2(5.3, 4.7) + 3.1);
float tip = smoothstep(0.15, 0.9, UV.y);
float accentMix = saturate(tip * 0.85 + (n - 0.5) * 0.55 + (n2 - 0.5) * 0.22);
float3 col = lerp(Tone.rgb, Accent.rgb, accentMix);
col *= 0.80 + 0.35 * n2;
return col;
""")
    assert E.connect_material_expressions(world, '', expr, 'World')
    assert E.connect_material_expressions(uv, '', expr, 'UV')
    assert E.connect_material_expressions(tint, '', expr, 'Tone')
    assert E.connect_material_expressions(accent, '', expr, 'Accent')
    assert E.connect_material_property(expr, '', P.MP_BASE_COLOR)
    rough = param_scalar('Roughness', 0.86, -300, -160)
    assert E.connect_material_property(rough, '', P.MP_ROUGHNESS)
    metal = param_scalar('Metallic', 0.0, -300, -60)
    assert E.connect_material_property(metal, '', P.MP_METALLIC)
    # ambient fill + emissive hook (same contract as M_ST_Master / Grove*)
    fill = node(u.MaterialExpressionConstant, -560, 120)
    fill.set_editor_property('r', 0.25)
    ambient = node(u.MaterialExpressionMultiply, -300, 80)
    assert E.connect_material_expressions(expr, '', ambient, 'A')
    assert E.connect_material_expressions(fill, '', ambient, 'B')
    ecol = param_vec('EmissiveColor', u.LinearColor(0, 0, 0, 1), -560, 280)
    estr = param_scalar('EmissiveStrength', 0.0, -560, 420)
    emul = node(u.MaterialExpressionMultiply, -300, 320)
    assert E.connect_material_expressions(ecol, '', emul, 'A')
    assert E.connect_material_expressions(estr, '', emul, 'B')
    eadd = node(u.MaterialExpressionAdd, -90, 200)
    assert E.connect_material_expressions(ambient, '', eadd, 'A')
    assert E.connect_material_expressions(emul, '', eadd, 'B')
    assert E.connect_material_property(eadd, '', P.MP_EMISSIVE_COLOR)
    errs = E.recompile_material(m)
    assert not errs, errs
    assert A.save_loaded_asset(m, False)
    u.log('TVIS style: GroveFoliage master built')
    return m


def set_mi(name, parent, tint, accent, roughness=0.86, emissive_color=(0, 0, 0, 1), emissive=0.0):
    p = ROOT + name
    if A.does_asset_exist(p):
        mi = u.load_asset(p)
    else:
        mi = u.AssetToolsHelpers.get_asset_tools().create_asset(
            name, ROOT.rstrip('/'), u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
    assert mi
    E.set_material_instance_parent(mi, parent)
    E.set_material_instance_vector_parameter_value(mi, 'Tint', u.LinearColor(*tint))
    E.set_material_instance_vector_parameter_value(mi, 'Accent', u.LinearColor(*accent))
    E.set_material_instance_scalar_parameter_value(mi, 'Roughness', roughness)
    E.set_material_instance_vector_parameter_value(mi, 'EmissiveColor', u.LinearColor(*emissive_color))
    E.set_material_instance_scalar_parameter_value(mi, 'EmissiveStrength', emissive)
    E.update_material_instance(mi)
    assert A.save_loaded_asset(mi, False)
    u.log('TVIS style: ' + name + ' authored')
    return mi


# ---------------------------------------------------------------- 3. bark material: terrain ground mode
def refresh_bark_ground(master):
    expr = next((e for e in u.ObjectIterator(u.MaterialExpressionCustom) if e.get_outer() == master), None)
    assert expr, 'M_ST_GroveBark custom node missing'
    pins = list(expr.get_editor_property('inputs'))
    names = [str(p.get_editor_property('input_name')) for p in pins]
    for key in ['GroundPos', 'SizeCm']:
        if key not in names:
            pin = u.CustomInput()
            pin.set_editor_property('input_name', key)
            pins.append(pin)
    expr.set_editor_property('inputs', pins)
    for key, kind, y in [('GroundPos', u.MaterialExpressionWorldPosition, -980),
                         ('SizeCm', u.MaterialExpressionObjectRadius, -810)]:
        if key not in names:
            n = E.create_material_expression(master, kind, -900, y)
            assert E.connect_material_expressions(n, '', expr, key)
    code = COMMON + """
// Large primitives (terrain chunks) are forest FLOOR, not a stretched trunk.
float ground=step(900.,SizeCm);
if (ground > 0.5) {
  float2 p=GroundPos.xy*.01;
  float broad=st.n(p*float2(.21,.23));
  float tuft=st.n(p*float2(1.71,1.63)+broad*.9);
  float litter=smoothstep(.58,.76,st.n(p*float2(2.7,2.3)+7.3));
  float3 floorCol=lerp(float3(.040,.062,.026),float3(.085,.135,.044),smoothstep(.25,.75,broad));
  floorCol=lerp(floorCol,float3(.125,.082,.034),smoothstep(.55,.78,tuft)*.62);
  floorCol=lerp(floorCol,float3(.16,.115,.040),litter*.45);
  floorCol*=.78+.42*tuft;
  return floorCol;
}
float2 uv=float2(LPos.x+.68*LPos.y,LPos.z+.21*LPos.y-.12*LPos.x);
float fade=1.-smoothstep(1.2,6.,length(fwidth(uv)));
float a=st.n(uv*float2(.094,.021));
float b=st.n(uv*float2(.39,.038)+a*1.6);
float barkBand=smoothstep(.19,.28,b);
float g=.56+.57*smoothstep(.26,.65,a)+.28*barkBand;
float3 shade=lerp(float3(.71,.64,.65),float3(1.22,1.14,.91),smoothstep(.42,.64,b));
return Tone.rgb*lerp(1.,shade*g,fade);
"""
    expr.set_editor_property('code', code)
    errs = E.recompile_material(master)
    assert not errs, errs
    assert A.save_loaded_asset(master, False)
    u.log('TVIS style: GroveBark ground mode refreshed')


# ---------------------------------------------------------------- run
build_post_process()
foliage = build_foliage_master()
set_mi('MI_ST_GroveGrass', foliage, (0.016, 0.045, 0.012, 1.0), (0.040, 0.085, 0.020, 1.0), 0.86)
set_mi('MI_ST_GroveFlower', foliage, (0.030, 0.045, 0.012, 1.0), (0.145, 0.085, 0.015, 1.0), 0.80)
set_mi('MI_ST_GroveBush', foliage, (0.010, 0.030, 0.016, 1.0), (0.022, 0.060, 0.024, 1.0), 0.90)
bark = u.load_asset(ROOT + 'M_ST_GroveBark')
assert bark, 'M_ST_GroveBark missing'
refresh_bark_ground(bark)
u.log('TVIS style: done')
