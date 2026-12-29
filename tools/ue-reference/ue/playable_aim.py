# TERRALAB-PLAYABLE-EXPERIENCE-1: aim the PIE player's first-person view at a world point.
# Run via Monolith run_python execute_file: playable_aim.py <x> <y> <z>
import unreal as u, sys, math

x, y, z = float(sys.argv[1]), float(sys.argv[2]), float(sys.argv[3])
w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
pawn = pc.get_controlled_pawn()
loc, rot = pc.get_player_view_point()
target = u.Vector(x, y, z)
new_rot = u.MathLibrary.find_look_at_rotation(loc, target)
pc.set_control_rotation(new_rot)
u.log('PLAYABLE_AIM loc=%s target=%s yaw=%.2f pitch=%.2f' % (str(loc), str(target), new_rot.yaw, new_rot.pitch))
print('PLAYABLE_AIM yaw=%.2f pitch=%.2f' % (new_rot.yaw, new_rot.pitch))
