# TERRALAB-VISUAL-2: author fresh M_ST_GroveMineral/M_ST_GroveMeadow assets with
# vertex-color zone edge blend + PREVIEW_ONLY params, then rebind MI_ST_* and
# preview MIs. Run in UE editor OUTSIDE PIE.
import unreal as u
E = u.MaterialEditingLibrary
A = u.EditorAssetLibrary
P = u.MaterialProperty
ROOT = '/Game/SangiusTerra/Materials/Visuals/'
assert not u.EditorLevelLibrary.get_pie_worlds(False), 'stop PIE before authoring'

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
BORDER = """
float edgeW=saturate(VC.r)*step(900.,SizeCm);
if (edgeW > 0.001) {
  float2 g=GroundPos.xy*.01;
  float m=st.n(g*float2(.37,.33));
  float3 border=lerp(float3(.058,.070,.038),float3(.095,.112,.052),smoothstep(.25,.75,m));
  border*=.82+.32*st.n(g*float2(1.9,1.7)+4.1);
  col=lerp(col,border,edgeW);
}
"""
MINERAL = """
float ground=step(900.,SizeCm);
float2 uv=float2(LPos.x+.68*LPos.y,LPos.z+.21*LPos.y-.12*LPos.x);
float fade=1.-smoothstep(1.2,6.,length(fwidth(uv)));
uv=lerp(uv,GroundPos.xy*.29,ground);
fade=1.-smoothstep(1.2,6.,length(fwidth(uv)));
float a=st.n(uv*.047);
float b=st.n(uv*.32+a);
float strata=abs(frac(uv.y*.062+uv.x*.019+.52*a+.07*b)-.5);
float vein=(1.-smoothstep(.008,.045,strata))*smoothstep(.34,.62,a);
float3 shade=lerp(float3(.56,.64,.72),float3(1.24,1.19,1.07),smoothstep(.24,.69,a));
float3 earth=lerp(float3(.82,.74,.62),float3(.56,.84,.41),smoothstep(.41,.78,a+.14*b));
float3 surface=lerp(shade*(.77+.46*b)+vein*.68,earth*(.87+.28*b)+vein*.14,ground);
float3 col=Tone.rgb*lerp(lerp(float3(1.,1.,1.),float3(.72,.79,.51),ground),surface,fade);
""" + BORDER + """
float cut=saturate(CutSurface);
if (cut > 0.001) {
  float3 inner=col*1.65+float3(.025,.018,.012);
  inner*=.88+.20*st.n(GroundPos.xy*.01*7.0+2.3);
  col=lerp(col,inner,cut);
}
float dmg=saturate(Damage);
if (dmg > 0.001) {
  float crack=st.n(GroundPos.xy*.01*float2(22.,20.)+5.1);
  float fissure=1.-smoothstep(.06,.18,abs(crack-.5));
  col=lerp(col,col*float3(.22,.20,.20),fissure*dmg);
}
float ox=saturate(Oxidation);
if (ox > 0.001) {
  float patina=st.n(GroundPos.xy*.01*float2(14.,13.));
  float3 rust=lerp(float3(.006,.055,.065),float3(.02,.11,.13),patina);
  col=lerp(col,rust,ox*.95);
}
return col;
"""
MEADOW = """
float3 w=lerp(LPos,GroundPos,step(900.,SizeCm));
float2 p=w.xy*.01;
float broad=st.n(p*.16);
float tuft=st.n(p*1.52+broad);
float3 turf=lerp(float3(.41,.70,.76),float3(1.05,1.10,.66),smoothstep(.26,.73,broad));
float f=1.-smoothstep(.12,.9,length(fwidth(p)));
turf*=1.+f*(smoothstep(.25,.68,tuft)-.5)*.24;
float slope=smoothstep(.03,1.8,w.z*.01);
float strata=st.n(float2(p.x-p.y,w.z*.012)*.61);
float3 strataCol=lerp(float3(.66,.65,1.19),float3(.88,.81,1.55),strata);
float3 col=Tone.rgb*lerp(turf,strataCol,slope);
""" + BORDER + """
return col;
"""

def node(m, kind, x, y):
    return E.create_material_expression(m, kind, x, y)

def link(m, a, apin, b, bpin):
    assert E.connect_material_expressions(a, apin, b, bpin), (a.get_name(), apin, b.get_name(), bpin)

def build(group, code, fill_value, preview):
    name = 'M_ST_Grove' + group
    path = ROOT + name
    if A.does_asset_exist(path):
        A.delete_asset(path)
    m = u.AssetToolsHelpers.get_asset_tools().create_asset(
        name, ROOT.rstrip('/'), u.Material, u.MaterialFactoryNew())
    assert m
    world = node(m, u.MaterialExpressionWorldPosition, -1300, -720)
    local = node(m, u.MaterialExpressionTransformPosition, -1060, -720)
    tr = u.MaterialPositionTransformSource
    local.set_editor_property('transform_source_type', tr.TRANSFORMPOSSOURCE_WORLD)
    local.set_editor_property('transform_type', tr.TRANSFORMPOSSOURCE_LOCAL)
    link(m, world, '', local, '')
    gp = node(m, u.MaterialExpressionWorldPosition, -1060, -540)
    size = node(m, u.MaterialExpressionObjectRadius, -1060, -400)
    vc = node(m, u.MaterialExpressionVertexColor, -1060, -260)
    tone = node(m, u.MaterialExpressionVectorParameter, -1060, -100)
    tone.set_editor_property('parameter_name', 'Tint')
    tone.set_editor_property('default_value', u.LinearColor(1, 1, 1, 1))
    custom = node(m, u.MaterialExpressionCustom, -520, -380)
    names = ['LPos', 'Tone', 'GroundPos', 'SizeCm', 'VC']
    if preview:
        names += ['CutSurface', 'Damage', 'Oxidation']
    pins = []
    for key in names:
        p = u.CustomInput()
        p.set_editor_property('input_name', key)
        pins.append(p)
    custom.set_editor_property('inputs', pins)
    custom.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property('code', COMMON + code)
    link(m, local, '', custom, 'LPos')
    link(m, tone, '', custom, 'Tone')
    link(m, gp, '', custom, 'GroundPos')
    link(m, size, '', custom, 'SizeCm')
    outs = list(E.get_material_expression_output_names(vc))
    link(m, vc, 'RGB' if 'RGB' in outs else outs[0], custom, 'VC')
    if preview:
        for key, y in [('CutSurface', 120), ('Damage', 210), ('Oxidation', 300)]:
            p = node(m, u.MaterialExpressionScalarParameter, -900, y)
            p.set_editor_property('parameter_name', key)
            p.set_editor_property('default_value', 0.0)
            link(m, p, '', custom, key)
    assert E.connect_material_property(custom, '', P.MP_BASE_COLOR)
    metal = node(m, u.MaterialExpressionScalarParameter, -300, -220)
    metal.set_editor_property('parameter_name', 'Metallic')
    metal.set_editor_property('default_value', 0.0)
    assert E.connect_material_property(metal, '', P.MP_METALLIC)
    rough = node(m, u.MaterialExpressionScalarParameter, -300, -120)
    rough.set_editor_property('parameter_name', 'Roughness')
    rough.set_editor_property('default_value', 0.65)
    assert E.connect_material_property(rough, '', P.MP_ROUGHNESS)
    fill = node(m, u.MaterialExpressionConstant, -520, 120)
    fill.set_editor_property('r', fill_value)
    amb = node(m, u.MaterialExpressionMultiply, -300, 60)
    link(m, custom, '', amb, 'A')
    link(m, fill, '', amb, 'B')
    ecol = node(m, u.MaterialExpressionVectorParameter, -520, 280)
    ecol.set_editor_property('parameter_name', 'EmissiveColor')
    ecol.set_editor_property('default_value', u.LinearColor(0, 0, 0, 1))
    estr = node(m, u.MaterialExpressionScalarParameter, -520, 420)
    estr.set_editor_property('parameter_name', 'EmissiveStrength')
    estr.set_editor_property('default_value', 0.0)
    emul = node(m, u.MaterialExpressionMultiply, -300, 320)
    link(m, ecol, '', emul, 'A')
    link(m, estr, '', emul, 'B')
    eadd = node(m, u.MaterialExpressionAdd, -90, 200)
    link(m, amb, '', eadd, 'A')
    link(m, emul, '', eadd, 'B')
    assert E.connect_material_property(eadd, '', P.MP_EMISSIVE_COLOR)
    errs = E.recompile_material(m)
    assert not errs, errs
    assert A.save_loaded_asset(m, False)
    u.log('TVIS2 materials: built ' + name)
    return m

def set_mi(name, parent, tint, rough, metal_, extra=None):
    p = ROOT + name
    mi = u.load_asset(p)
    if not mi:
        mi = u.AssetToolsHelpers.get_asset_tools().create_asset(
            name, ROOT.rstrip('/'), u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
    E.set_material_instance_parent(mi, parent)
    E.set_material_instance_vector_parameter_value(mi, 'Tint', u.LinearColor(*tint))
    E.set_material_instance_vector_parameter_value(mi, 'EmissiveColor', u.LinearColor(0, 0, 0, 1))
    E.set_material_instance_scalar_parameter_value(mi, 'EmissiveStrength', 0.0)
    E.set_material_instance_scalar_parameter_value(mi, 'Roughness', rough)
    E.set_material_instance_scalar_parameter_value(mi, 'Metallic', metal_)
    if extra:
        for k, v in extra.items():
            E.set_material_instance_scalar_parameter_value(mi, k, v)
    E.update_material_instance(mi)
    assert A.save_loaded_asset(mi, False)
    u.log('TVIS2 materials: MI ' + name)

mineral = build('Mineral', MINERAL, 0.14, True)
meadow = build('Meadow', MEADOW, 0.85, False)
set_mi('MI_ST_Granite', mineral, (0.082, 0.095, 0.115, 1.0), 0.58, 0.0)
set_mi('MI_ST_Basalt', mineral, (0.013, 0.019, 0.030, 1.0), 0.52, 0.0)
set_mi('MI_ST_Copper', mineral, (0.78, 0.32, 0.10, 1.0), 0.26, 0.70)
set_mi('MI_ST_Loam', meadow, (0.049, 0.082, 0.021, 1.0), 0.6113763, 0.0)
set_mi('MI_PREVIEW_Cut_Granite', mineral, (0.082, 0.095, 0.115, 1.0), 0.68, 0.0,
       {'CutSurface': 1.0, 'Damage': 0.0, 'Oxidation': 0.0})
set_mi('MI_PREVIEW_Damage_Granite', mineral, (0.082, 0.095, 0.115, 1.0), 0.64, 0.0,
       {'CutSurface': 0.0, 'Damage': 0.9, 'Oxidation': 0.0})
set_mi('MI_PREVIEW_Oxidation_Copper', mineral, (0.78, 0.32, 0.10, 1.0), 0.38, 0.40,
       {'CutSurface': 0.0, 'Damage': 0.0, 'Oxidation': 0.9})
u.log('TVIS2 materials: done')
