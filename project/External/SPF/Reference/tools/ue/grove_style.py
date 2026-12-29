"""Run in the UE editor outside PIE. Specialise only the selected surface instances.
The original catalog master and the material-data references stay intact.
"""
import unreal as u
E=u.MaterialEditingLibrary
A=u.EditorAssetLibrary
P=u.MaterialProperty
ROOT='/Game/SangiusTerra/Materials/Visuals/'
GROUPS={'Bark':['Acacia'], 'Canopy':['Leafcrown'], 'Mineral':['Granite','Basalt','Copper'], 'Frost':['LakeShard'], 'Meadow':['Loam']}
assert not u.EditorLevelLibrary.get_pie_worlds(False)
# Continuous value noise. Local coordinates follow rigid motion. Two
# octaves, no texture samples, translucency, or world-position offset.
COMMON="""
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
float2 uv=float2(LPos.x+.68*LPos.y,LPos.z+.21*LPos.y-.12*LPos.x);
float fade=1.-smoothstep(1.2,6.,length(fwidth(uv)));
"""
STYLE={'Bark':"""
float a=st.n(uv*float2(.094,.021));
float b=st.n(uv*float2(.39,.038)+a*1.6);
float barkBand=smoothstep(.19,.28,b);
float g=.56+.57*smoothstep(.26,.65,a)+.28*barkBand;
float3 shade=lerp(float3(.71,.64,.65),float3(1.22,1.14,.91),smoothstep(.42,.64,b));
return Tone.rgb*lerp(1.,shade*g,fade);
""",'Canopy':"""
float a=st.n(uv*float2(.051,.075));
float b=st.n(uv*float2(.18,.26)+a);
float h=a*.59+b*.41;
float3 shade=lerp(float3(.42,.57,.79),float3(1.04,1.24,.80),smoothstep(.35,.43,h));
shade=lerp(shade,float3(2.6,1.78,.76),smoothstep(.61,.68,h));
return Tone.rgb*lerp(float3(1.1,1.14,.8),shade,fade);
""",'Meadow':"""
// Large terrain sections share absolute coordinates even across LOD seams.
// The gradient on the embankment is tied to height, not to the triangle ID.
float3 w=lerp(LPos,GroundPos,step(900.,SizeCm));
float2 p=w.xy*.01;
float broad=st.n(p*.16);
float tuft=st.n(p*1.52+broad);
float3 turf=lerp(float3(.41,.70,.76),float3(1.05,1.10,.66),smoothstep(.26,.73,broad));
float f=1.-smoothstep(.12,.9,length(fwidth(p)));
turf*=1.+f*(smoothstep(.25,.68,tuft)-.5)*.24;
float slope=smoothstep(.03,1.8,w.z*.01);
float strata=st.n(float2(p.x-p.y,w.z*.012)*.61);
float3 edge=lerp(float3(.66,.65,1.19),float3(.88,.81,1.55),strata);
return Tone.rgb*lerp(turf,edge,slope);
""",'Frost':"""
// A pale rim, blue inclusions and two families of fine fracture lines.
float2 sheet=LPos.xy+.13*LPos.z;
float grain=st.n(sheet*.65);
float bubbles=st.n(sheet*3.1);
float2 seam=abs(frac(float2(.136*sheet.x+.094*sheet.y,.035*sheet.x-.189*sheet.y)
    +.17*grain+.021*bubbles)-.5);
float fissure=(1.-smoothstep(.004,.023,min(seam.x,seam.y)))*smoothstep(.28,.65,grain);
float edge=smoothstep(4.4,7.9,length(sheet)+.86*grain);
float3 mid=lerp(float3(.29,.64,.79),float3(.88,1.08,1.13),grain);
return Tone.rgb*(mid+.16*bubbles+float3(2.,.71,.31)*(fissure+.8*edge));
""",'Mineral':"""
// The terrain is split into local chunks. Anchor only those large primitives
// in world XY to avoid stretched veins and grid seams between chunk origins.
float ground=step(900.,SizeCm);
uv=lerp(uv,GroundPos.xy*.29,ground);
fade=1.-smoothstep(1.2,6.,length(fwidth(uv)));
float a=st.n(uv*.047);
float b=st.n(uv*.32+a);
float strata=abs(frac(uv.y*.062+uv.x*.019+.52*a+.07*b)-.5);
float vein=(1.-smoothstep(.008,.045,strata))*smoothstep(.34,.62,a);
float3 shade=lerp(float3(.56,.64,.72),float3(1.24,1.19,1.07),smoothstep(.24,.69,a));
float3 earth=lerp(float3(.82,.74,.62),float3(.56,.84,.41),smoothstep(.41,.78,a+.14*b));
float3 surface=lerp(shade*(.77+.46*b)+vein*.68,earth*(.87+.28*b)+vein*.14,ground);
return Tone.rgb*lerp(lerp(float3(1.,1.,1.),float3(.72,.79,.51),ground),surface,fade);
"""}
def ground_pins(m,expr):
 pins=list(expr.get_editor_property('inputs'))
 if len(pins)==4:return
 assert len(pins)==2
 for key in ['GroundPos','SizeCm']:
  pin=u.CustomInput();pin.set_editor_property('input_name',key);pins.append(pin)
 expr.set_editor_property('inputs',pins)
 for key,kind,y in [('GroundPos',u.MaterialExpressionWorldPosition,-980),('SizeCm',u.MaterialExpressionObjectRadius,-810)]:
  n=E.create_material_expression(m,kind,-900,y)
  assert E.connect_material_expressions(n,'',expr,key)
def make(group):
 name='M_ST_Grove'+group
 if A.does_asset_exist(ROOT+name):
  m=u.load_asset(ROOT+name)
  expr=E.get_material_property_input_node(m,P.MP_BASE_COLOR)
  if not expr:
   expr=next((x for x in u.ObjectIterator(u.MaterialExpressionCustom) if x.get_outer()==m),None)
  assert isinstance(expr,u.MaterialExpressionCustom),name
  if expr.get_editor_property('code')!=COMMON+STYLE[group]:
   if group in ('Mineral','Meadow'):ground_pins(m,expr)
   expr.set_editor_property('code',COMMON+STYLE[group])
   E.recompile_material(m)
   assert A.save_loaded_asset(m,False)
   u.log('GROVE-STYLE updated '+name)
  return m
 m=u.AssetToolsHelpers.get_asset_tools().create_asset(name,ROOT.rstrip('/'),u.Material,u.MaterialFactoryNew())
 assert m
 def node(kind,x,y):
  return E.create_material_expression(m,kind,x,y)
 def param(name,default,y):
  v=isinstance(default,u.LinearColor)
  p=node(u.MaterialExpressionVectorParameter if v else u.MaterialExpressionScalarParameter,-900,y)
  p.set_editor_property('parameter_name',name)
  p.set_editor_property('default_value',default)
  return p
 def link(a,b,pin=''):
  assert E.connect_material_expressions(a,'',b,pin),pin
 def output(a,p):
  assert E.connect_material_property(a,'',p)
 def op(cls,a,b,x,y):
  o=node(cls,x,y);link(a,o,'A');link(b,o,'B');return o
 world=node(u.MaterialExpressionWorldPosition,-1200,-620)
 local=node(u.MaterialExpressionTransformPosition,-900,-620)
 tr=u.MaterialPositionTransformSource
 local.set_editor_property('transform_source_type',tr.TRANSFORMPOSSOURCE_WORLD)
 local.set_editor_property('transform_type',tr.TRANSFORMPOSSOURCE_LOCAL)
 link(world,local)
 tone=param('Tint',u.LinearColor(1,1,1,1),-420)
 expr=node(u.MaterialExpressionCustom,-520,-500)
 pins=[]
 for key in ['LPos','Tone']:
  pin=u.CustomInput();pin.set_editor_property('input_name',key);pins.append(pin)
 expr.set_editor_property('inputs',pins)
 expr.set_editor_property('output_type',u.CustomMaterialOutputType.CMOT_FLOAT3)
 expr.set_editor_property('code',COMMON+STYLE[group])
 link(local,expr,'LPos');link(tone,expr,'Tone')
 if group in ('Mineral','Meadow'):ground_pins(m,expr)
 output(expr,P.MP_BASE_COLOR)
 output(param('Metallic',0.,-180),P.MP_METALLIC)
 output(param('Roughness',.65,0),P.MP_ROUGHNESS)
 heat=op(u.MaterialExpressionMultiply,param('EmissiveColor',u.LinearColor(0,0,0,1),330),param('EmissiveStrength',0.,510),-450,420)
 # Art-directed ambient fill under the canopy in the no-GI render path.
 fill=node(u.MaterialExpressionConstant,-500,155)
 fill.set_editor_property('r',{'Canopy':.95,'Bark':.32,'Mineral':.14,'Frost':.45,'Meadow':.85}[group])
 ambient=op(u.MaterialExpressionMultiply,expr,fill,-255,105)
 output(op(u.MaterialExpressionAdd,ambient,heat,-80,250),P.MP_EMISSIVE_COLOR)
 E.recompile_material(m)
 assert A.save_loaded_asset(m,False)
 u.log('GROVE-STYLE created '+name)
 return m
masters={g:make(g) for g in GROUPS}
if not A.does_asset_exist(ROOT+'MI_ST_LakeShard'):
 shard=u.AssetToolsHelpers.get_asset_tools().create_asset('MI_ST_LakeShard',ROOT.rstrip('/'),u.MaterialInstanceConstant,u.MaterialInstanceConstantFactoryNew())
 assert shard
 E.set_material_instance_parent(shard,masters['Frost'])
else:
 shard=u.load_asset(ROOT+'MI_ST_LakeShard')
assert shard.get_editor_property('parent')==masters['Frost']
E.set_material_instance_vector_parameter_value(shard,'Tint',u.LinearColor(.046,.124,.197,1.))
E.set_material_instance_scalar_parameter_value(shard,'Roughness',.32)
E.update_material_instance(shard)
color=E.get_material_instance_vector_parameter_value(shard,'Tint')
assert max(abs(color.r-.046),abs(color.g-.124),abs(color.b-.197))<1.e-5
assert abs(E.get_material_instance_scalar_parameter_value(shard,'Roughness')-.32)<1.e-5
assert A.save_loaded_asset(shard,False)
