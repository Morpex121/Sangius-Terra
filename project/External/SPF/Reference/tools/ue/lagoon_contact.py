"""Add two event inputs to the existing lagoon, retaining its authored shading."""
import unreal as u
E=u.MaterialEditingLibrary
assert not u.EditorLevelLibrary.get_pie_worlds(False)
m=u.load_asset('/Game/SangiusTerra/Materials/M_TerraLagoon')
rgb=E.get_material_property_input_node(m,u.MaterialProperty.MP_EMISSIVE_COLOR)
node=next(x for x in E.get_inputs_for_material_expression(m,rgb) if isinstance(x,u.MaterialExpressionCustom))
code=node.get_editor_property('code')
pins=list(node.get_editor_property('inputs'))
keys=[str(k.get_editor_property('input_name')) for k in pins]
anchor='return float4(max(col,0)*.62,'
assert code.count(anchor)==1
names=['ImpactXYT','ThermalXYT']
if keys==['UV0','WorldPos','ClockSec']:
 for k in names:
  pin=u.CustomInput();pin.set_editor_property('input_name',k);pins.append(pin)
 node.set_editor_property('inputs',pins)
 for i,k in enumerate(names):
  v=E.create_material_expression(m,u.MaterialExpressionVectorParameter,-950,590+220*i)
  v.set_editor_property('parameter_name',k)
  v.set_editor_property('default_value',u.LinearColor(0,0,0,0))
  assert E.connect_material_expressions(v,'',node,k)
else:
 assert keys==['UV0','WorldPos','ClockSec']+names
patch="""
// ST_LAKE_CONTACT_BEGIN
// XY metres, B = sign * (game seconds + 1). Zero is the inactive sentinel.
float impactAge=t+1.-ImpactXYT.z;
[branch] if (ImpactXYT.z>0. && impactAge>=0. && impactAge<2.1) {
 float d=distance(p,ImpactXYT.xy);
 float q=d-impactAge*1.72;
 float env=saturate(1.-impactAge/2.1);
 float crest=(1.-smoothstep(.012,.065,abs(q+.009*w)))+
              .53*(1.-smoothstep(.008,.04,abs(q+.19)));
 col=lerp(col,float3(.63,.95,1.),saturate(crest*env));
 col*=1.-.23*env*(1.-smoothstep(.04,.125,abs(q+.09)));
}
float thermalAge=t+1.-abs(ThermalXYT.z);
[branch] if (abs(ThermalXYT.z)>.5 && thermalAge>=0. && thermalAge<2.8) {
 float d=distance(p,ThermalXYT.xy);
 float q=d-.085-thermalAge*.54;
 float env=1.-smoothstep(.18,2.8,thermalAge);
 float crest=1.-smoothstep(.007,.032,abs(q));
 float wake=1.-smoothstep(.004,.019,abs(q+.12));
 float halo=(1.-smoothstep(.085,.32,d))*env;
 float3 hue=ThermalXYT.z<0.?float3(.60,.94,1.):float3(1.,.72,.34);
 col=lerp(col,hue,saturate((crest+.44*wake)*env+.52*halo));
}
// ST_LAKE_CONTACT_END
"""
if '// ST_LAKE_CONTACT_BEGIN' not in code:
 node.set_editor_property('code',code.replace(anchor,patch+anchor))
E.recompile_material(m)
assert set(names).issubset(set(map(str,E.get_vector_parameter_names(m))))
assert u.EditorAssetLibrary.save_loaded_asset(m,False)
u.log('ST_LAKE_CONTACT saved')
