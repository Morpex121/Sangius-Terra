import unreal as u
E=u.MaterialEditingLibrary
A=u.EditorAssetLibrary
ROOT='/Game/SangiusTerra/Materials/Visuals/'
GROUPS={'Bark':['Acacia'], 'Canopy':['Leafcrown'], 'Mineral':['Granite','Basalt','Copper'], 'Meadow':['Loam']}
assert not u.EditorLevelLibrary.get_pie_worlds(False)
items=[]
for group,ids in GROUPS.items():
 parent=u.load_asset(ROOT+'M_ST_Grove'+group)
 assert parent and isinstance(parent,u.Material)
 required={'Metallic','Roughness','EmissiveStrength'}
 assert required.issubset(set(map(str,E.get_scalar_parameter_names(parent))))
 assert {'Tint','EmissiveColor'}.issubset(set(map(str,E.get_vector_parameter_names(parent))))
 for name in ids:
  mi=u.load_asset(ROOT+'MI_ST_'+name)
  assert mi and mi.get_editor_property('parent').get_name() in ('M_ST_Master',parent.get_name())
  items.append((mi,parent))
def values(mi):
 return [tuple(getattr(E.get_material_instance_vector_parameter_value(mi,k),ch) for ch in 'rgba') for k in ('Tint','EmissiveColor')]+[E.get_material_instance_scalar_parameter_value(mi,k) for k in ('Metallic','Roughness','EmissiveStrength')]
for mi,parent in items:
 if mi.get_editor_property('parent')==parent:continue
 old=values(mi)
 E.set_material_instance_parent(mi,parent)
 E.update_material_instance(mi)
 assert values(mi)==old,(mi.get_name(),old,values(mi))
 assert A.save_loaded_asset(mi,False)
 u.log('GROVE-STYLE '+mi.get_name()+' '+str(old))
