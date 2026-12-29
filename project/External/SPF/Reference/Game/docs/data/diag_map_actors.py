import unreal
unreal.EditorLevelLibrary.load_level('/Game/SangiusTerra/Maps/L_TestRoom')
actors = unreal.EditorLevelLibrary.get_all_level_actors()
unreal.log_warning('MAPALL total=%d' % len(actors))
for a in actors:
    loc = a.get_actor_location()
    scl = a.get_actor_scale3d()
    cls = a.get_class().get_name()
    name = a.get_name()
    meshpath = ''
    try:
        comps = a.get_components_by_class(unreal.StaticMeshComponent)
        for c in comps:
            sm = c.get_editor_property('static_mesh')
            if sm:
                meshpath = sm.get_path_name()
                break
    except Exception as e:
        meshpath = 'ERR:%s' % str(e)
    unreal.log_warning('MAPALL %s | %s | loc=(%.0f,%.0f,%.0f) scale=(%.1f,%.1f,%.1f) | mesh=%s' % (
        name, cls, loc.x, loc.y, loc.z, scl.x, scl.y, scl.z, meshpath))

for mp in ['/Game/ARTEMUS_DesertCliffs/Meshes/SM_CliffTower_01.SM_CliffTower_01',
           '/Game/Singapore_Canal/Meshes/SM_BigWood_01.SM_BigWood_01']:
    sm = unreal.load_asset(mp)
    if sm:
        b = sm.get_bounds()
        unreal.log_warning('MESHBOUNDS %s origin=%s ext=%s' % (mp, str(b.origin), str(b.box_extent)))
