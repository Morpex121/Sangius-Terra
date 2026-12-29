# TERRALAB-VISUAL-2: explicit PREVIEW_ONLY visual fixture (never saved, no collision).
# Run via Monolith run_python execute_file: terra_visual2_preview_fixture.py <baseline|preview>
# In PIE Python cannot spawn arbitrary actors directly, so use console `summon`.
import unreal as u, sys

MODE = sys.argv[1] if len(sys.argv) > 1 else 'preview'
w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
V = u.Vector

hits = u.SystemLibrary.line_trace_single(w, V(620, 40, 600), V(620, 40, -300),
    u.TraceTypeQuery.ECC_VISIBILITY, False, [], u.DrawDebugTrace.NONE, True)
gz = 0.0
if hits is not None:
    try:
        hd = hits.to_dict()
        if hd.get('impact_point') is not None:
            gz = hd['impact_point'].z
    except Exception:
        pass
u.log('VIS2 fixture ground=%.1f mode=%s' % (gz, MODE))

mesh = u.load_asset('/Engine/BasicShapes/Sphere')
if MODE == 'baseline':
    mats = ['/Game/SangiusTerra/Materials/Visuals/MI_ST_Granite.MI_ST_Granite',
            '/Game/SangiusTerra/Materials/Visuals/MI_ST_Basalt.MI_ST_Basalt',
            '/Game/SangiusTerra/Materials/Visuals/MI_ST_Copper.MI_ST_Copper']
else:
    mats = ['/Game/SangiusTerra/Materials/Visuals/MI_PREVIEW_Cut_Granite.MI_PREVIEW_Cut_Granite',
            '/Game/SangiusTerra/Materials/Visuals/MI_PREVIEW_Damage_Granite.MI_PREVIEW_Damage_Granite',
            '/Game/SangiusTerra/Materials/Visuals/MI_PREVIEW_Oxidation_Copper.MI_PREVIEW_Oxidation_Copper']

for i, mp in enumerate(mats):
    before = set(a.get_name() for a in u.ActorIterator(w, u.StaticMeshActor))
    u.SystemLibrary.execute_console_command(w, 'summon StaticMeshActor', pc)
    after = [a for a in u.ActorIterator(w, u.StaticMeshActor) if a.get_name() not in before]
    if not after:
        u.log('VIS2 fixture SPAWN FAILED %d' % i)
        continue
    a = after[-1]
    a.set_actor_label('VIS2_PREVIEW_%d' % i)
    c = a.static_mesh_component
    c.set_mobility(u.ComponentMobility.MOVABLE)
    c.set_static_mesh(mesh)
    a.set_actor_location(V(600 + i * 42, 40, gz + 16), False, None)
    c.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
    try:
        c.set_simulate_physics(False)
    except Exception:
        pass
    if MODE != 'baseline':
        c.set_render_custom_depth(True)
        c.set_custom_depth_stencil_value(200)
    mat = u.load_asset(mp)
    if mat:
        c.set_material(0, mat)
        u.log('VIS2 fixture %d mat=%s' % (i, mat.get_name()))
    else:
        u.log('VIS2 fixture %d MATERIAL MISSING %s' % (i, mp))
    a.set_actor_scale3d(V(0.28, 0.28, 0.28))
u.log('VIS2 fixture done mode=' + MODE)

