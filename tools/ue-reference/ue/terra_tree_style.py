# TERRALAB-VISUAL-TREE-1: rebuild M_ST_GroveCanopy with natural stylized leaf
# palette/pattern (no acid camo), rebind MI_ST_Leafcrown, tune Acacia bark tint.
# Run in UE editor OUTSIDE PIE.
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
CANOPY = """
float3 p=LPos*.01;
float2 uv=float2(LPos.x+.68*LPos.y,LPos.z+.21*LPos.y-.12*LPos.x);
float fade=1.-smoothstep(1.2,6.,length(fwidth(uv)));
float h=saturate(p.z*.0019);
float big=st.n(float2(p.x+p.y*.55,p.z*.92));
float clump=st.n(float2(p.x*.86-p.y*.42,p.z*1.15)+big*.75);
float fleck=st.n(float2(p.x*4.4-p.y*3.2,p.z*4.9+p.y*2.1));
float luma=.44+.15*h+.12*big+.08*clump+.05*fleck;
float3 shade=lerp(float3(.52,.66,.46),float3(.94,1.04,.80),smoothstep(.34,.47,luma));
shade=lerp(shade,float3(1.50,1.31,.78),smoothstep(.62,.72,luma));
shade*=.87+.27*fleck;
float leaf=smoothstep(.66,.78,fleck)*smoothstep(.50,.62,clump);
shade=lerp(shade,float3(1.52,1.34,.80),leaf*.30);
return Tone.rgb*lerp(float3(.82,.90,.84),shade,fade);
"""

def node(m, kind, x, y):
    return E.create_material_expression(m, kind, x, y)

def link(m, a, apin, b, bpin):
    assert E.connect_material_expressions(a, apin, b, bpin), (a.get_name(), apin, b.get_name(), bpin)

name = 'M_ST_GroveCanopy'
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
tone = node(m, u.MaterialExpressionVectorParameter, -1060, -360)
tone.set_editor_property('parameter_name', 'Tint')
tone.set_editor_property('default_value', u.LinearColor(1, 1, 1, 1))
custom = node(m, u.MaterialExpressionCustom, -520, -420)
pins = []
for key in ['LPos', 'Tone']:
    p = u.CustomInput()
    p.set_editor_property('input_name', key)
    pins.append(p)
custom.set_editor_property('inputs', pins)
custom.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
custom.set_editor_property('code', COMMON + CANOPY)
link(m, local, '', custom, 'LPos')
link(m, tone, '', custom, 'Tone')
assert E.connect_material_property(custom, '', P.MP_BASE_COLOR)
metal = node(m, u.MaterialExpressionScalarParameter, -300, -220)
metal.set_editor_property('parameter_name', 'Metallic')
metal.set_editor_property('default_value', 0.0)
assert E.connect_material_property(metal, '', P.MP_METALLIC)
rough = node(m, u.MaterialExpressionScalarParameter, -300, -120)
rough.set_editor_property('parameter_name', 'Roughness')
rough.set_editor_property('default_value', 0.74)
assert E.connect_material_property(rough, '', P.MP_ROUGHNESS)
fill = node(m, u.MaterialExpressionConstant, -520, 120)
fill.set_editor_property('r', 0.55)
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
u.log('TREE1 style: built M_ST_GroveCanopy')

leaf = u.load_asset(ROOT + 'MI_ST_Leafcrown')
assert leaf
E.set_material_instance_parent(leaf, m)
E.set_material_instance_vector_parameter_value(leaf, 'Tint', u.LinearColor(0.032, 0.078, 0.026, 1.0))
E.set_material_instance_vector_parameter_value(leaf, 'EmissiveColor', u.LinearColor(0, 0, 0, 1))
E.set_material_instance_scalar_parameter_value(leaf, 'EmissiveStrength', 0.0)
E.set_material_instance_scalar_parameter_value(leaf, 'Roughness', 0.74)
E.set_material_instance_scalar_parameter_value(leaf, 'Metallic', 0.0)
E.update_material_instance(leaf)
assert A.save_loaded_asset(leaf, False)
u.log('TREE1 style: MI_ST_Leafcrown rebound')

bark = u.load_asset(ROOT + 'MI_ST_Acacia')
assert bark
E.set_material_instance_vector_parameter_value(bark, 'Tint', u.LinearColor(0.048, 0.031, 0.021, 1.0))
E.set_material_instance_scalar_parameter_value(bark, 'Roughness', 0.62)
E.update_material_instance(bark)
assert A.save_loaded_asset(bark, False)
u.log('TREE1 style: MI_ST_Acacia tuned')
u.log('TREE1 style: done')
