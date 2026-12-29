# TERRALAB-VISUAL-TREE-1: comparable tree/foliage screenshots (6 shots).
# Run via Monolith run_python execute_file: terra_tree1_capture.py <out_dir>
import unreal as u, time, math, traceback, sys
OUT = sys.argv[1].rstrip('/\\') + '/' if len(sys.argv) > 1 else 'C:/Users/Hasee/Desktop/projekt/Game/Game/Saved/TerraVis/tree1_after/'
w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
p = pc.get_controlled_pawn()
V = u.Vector
def cmd(x):
    u.SystemLibrary.execute_console_command(w, x, pc)
cams = list(u.ActorIterator(w, u.CameraActor))
if not cams:
    cmd('summon CameraActor')
    cams = list(u.ActorIterator(w, u.CameraActor))
cam = cams[-1]
def aim(loc, q):
    cam.set_actor_location(loc, False, None)
    cam.set_actor_rotation(u.MathLibrary.find_look_at_rotation(cam.get_actor_location(), q), False)
    pc.set_view_target_with_blend(cam, 0)
def verify(q):
    m = u.GameplayStatics.get_player_camera_manager(w, 0)
    d = q - m.get_camera_location(); v = u.MathLibrary.get_forward_vector(m.get_camera_rotation())
    return (v.x*d.x + v.y*d.y + v.z*d.z) / max(1e-6, math.hypot(d.x, d.y, d.z))
targets = [a for a in u.ActorIterator(w) if 'TerraTarget' in map(str, a.tags)]
tree0 = min([a for a in targets if 'Acacia' in map(str, a.tags)], key=lambda a: a.get_actor_location().x)
t0 = tree0.get_actor_location()
SHOTS = [
    ('01_spawn',        V(-360, -430, 250),  V(420, 80, 120)),
    ('02_tree_mid',     V(150, -720, 260),   V(t0.x, t0.y, t0.z - 10)),
    ('03_crown_close',  V(330, -560, 300),   V(t0.x, t0.y, t0.z + 55)),
    ('04_grove_overview', V(-1400, -1500, 1900), V(420, -180, 150)),
    ('05_forest_trees', V(230, 190, 240),    V(820, -40, 170)),
    ('06_variants_wide', V(60, -980, 430),   V(820, -120, 265)),
]
class R:
    def __init__(self):
        self.i = -1; self.phase = 'warm'; self.start = time.perf_counter(); self.wait = 0.0
        self.req = False; self.h = u.register_slate_post_tick_callback(self.tick)
    def tick(self, dt):
        try:
            now = time.perf_counter()
            if self.phase == 'warm':
                if now - self.start > 4.0:
                    p.set_actor_hidden_in_game(True)
                    self.phase = 'shot'; self.i = 0; self.aim_cur(); self.wait = 1.0
                return
            self.wait -= dt
            if self.wait <= 0:
                name, loc, q = SHOTS[self.i]
                if not self.req:
                    self.req = True
                    u.log('TREE1 aim %s dot=%.4f' % (name, verify(q)))
                    cmd('HighResShot 1 filename=' + OUT + name + '.png')
                    self.wait = 1.4
                else:
                    self.req = False; self.i += 1
                    if self.i >= len(SHOTS):
                        u.log('TREE1 capture done n=%d' % len(SHOTS))
                        u.unregister_slate_post_tick_callback(self.h); return
                    self.aim_cur(); self.wait = 0.9
        except Exception:
            u.log('TREE1 capture ' + traceback.format_exc())
            u.unregister_slate_post_tick_callback(self.h)
    def aim_cur(self):
        name, loc, q = SHOTS[self.i]; aim(loc, q)
r = R()
