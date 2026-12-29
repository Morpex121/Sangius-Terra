"""LOG-44 feature 4: remove redundant inert placed cubes from L_TestRoom.

The code-spawned parkour course (9 wired Stone cubes at Y=-300, tag ParkourCube)
is the real interactable parkour. The placed StaticMeshActor_1..4 (scale 2 cubes
at Y=0, z=100, NO RunePhysics) are old inert duplicates the owner wants gone.
Keep StaticMeshActor_0 (floor), lights, PlayerStart, NPCs, RuneVoxelBlock demos.
Run headless: UnrealEditor-Cmd.exe Game.uproject -run=pythonscript -script=".../remove_inert_cubes.py" ...
"""
import unreal
unreal.EditorLevelLibrary.load_level('/Game/SangiusTerra/Maps/L_TestRoom')
targets = {'StaticMeshActor_1', 'StaticMeshActor_2', 'StaticMeshActor_3', 'StaticMeshActor_4'}
removed = 0
for a in unreal.EditorLevelLibrary.get_all_level_actors():
    name = a.get_name()
    if name in targets:
        loc = a.get_actor_location()
        scl = a.get_actor_scale3d()
        # defensive: only the inert scale-2 cubes near z=100, not the floor
        if abs(scl.x - 2.0) < 0.1 and loc.z > 0:
            unreal.log_warning('REMOVECUBE %s loc=(%.0f,%.0f,%.0f) scale=%.1f' % (name, loc.x, loc.y, loc.z, scl.x))
            unreal.EditorLevelLibrary.destroy_actor(a)
            removed += 1
        else:
            unreal.log_warning('REMOVECUBE_SKIP %s (not inert cube)' % name)
unreal.EditorLevelLibrary.save_current_level()
unreal.log_warning('REMOVECUBE_DONE removed=%d' % removed)
