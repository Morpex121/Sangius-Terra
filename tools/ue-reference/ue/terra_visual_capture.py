# TERRALAB-VISUAL-1: comparable RHI PIE screenshots + wall-clock frame sampling.
# Run via Monolith run_python execute_file with L_TerraLab already in PIE.
# Looks at the same 7 anchors as the baseline; verifies look-at dot per shot.
import unreal as u, time, math, traceback

OUT = 'C:/Users/Hasee/Desktop/projekt/Game/Game/Saved/TerraVis/vis1_after/'
if len(__import__('sys').argv) > 1:
    OUT = __import__('sys').argv[1].rstrip('/') + '/'

w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
p = pc.get_controlled_pawn()

def cmd(x):
    u.SystemLibrary.execute_console_command(w, x, pc)

cmd('summon CameraActor')
cam = list(u.ActorIterator(w, u.CameraActor))[-1]

def aim(loc, q):
    cam.set_actor_location(loc, False, None)
    cam.set_actor_rotation(u.MathLibrary.find_look_at_rotation(cam.get_actor_location(), q), False)
    pc.set_view_target_with_blend(cam, 0)

def verify(q):
    m = u.GameplayStatics.get_player_camera_manager(w, 0)
    d = q - m.get_camera_location()
    v = u.MathLibrary.get_forward_vector(m.get_camera_rotation())
    return (v.x*d.x + v.y*d.y + v.z*d.z) / max(1e-6, math.hypot(d.x, d.y, d.z))

targets = [a for a in u.ActorIterator(w) if 'TerraTarget' in map(str, a.tags)]
tree0 = min([a for a in targets if 'Acacia' in map(str, a.tags)], key=lambda a: a.get_actor_location().x)
V = u.Vector
t0 = tree0.get_actor_location()

SHOTS = [
    ('01_spawn',    V(-360, -430, 250),  V(420, 80, 120)),
    ('02_forest',   V(230, 190, 240),    V(820, -40, 170)),
    ('03_rocks_metals', V(120, -230, 150), V(465, 95, 45)),
    ('04_trees',    V(330, -560, 300),   V(t0.x, t0.y, t0.z + 55)),
    ('05_shore',    V(150, -18800, 260), V(0, -26000, 0)),
    ('06_lake',     V(2600, -22500, 900), V(0, -26000, 0)),
    ('07_overview', V(-1400, -1500, 1900), V(420, -180, 150)),
]

class Runner:
    def __init__(self):
        self.i = -1
        self.phase = 'warm'
        self.start = time.perf_counter()
        self.last = self.start
        self.wait = 0.0
        self.shot_requested = False
        self.frames = []
        self.handle = u.register_slate_post_tick_callback(self.tick)
    def tick(self, dt):
        try:
            now = time.perf_counter()
            if self.phase == 'warm':
                if now - self.start > 4.0:
                    p.set_actor_hidden_in_game(True)
                    self.phase = 'shot'
                    self.i = 0
                    self.aim_current()
                    self.wait = 1.0
                self.last = now
                return
            if self.phase == 'shot':
                self.frames.append((now - self.last) * 1000.0)
                self.last = now
                self.wait -= dt
                if self.wait <= 0:
                    name, loc, q = SHOTS[self.i]
                    if not self.shot_requested:
                        self.shot_requested = True
                        dot = verify(q)
                        u.log('VIS1 aim %s dot=%.4f' % (name, dot))
                        cmd('HighResShot 1 filename=' + OUT + name + '.png')
                        self.wait = 1.5
                    else:
                        self.shot_requested = False
                        self.i += 1
                        if self.i >= len(SHOTS):
                            self.phase = 'perf'
                            self.perf_start = now
                            self.perf_last = now
                            self.perf = []
                            return
                        self.aim_current()
                        self.wait = 1.0
            elif self.phase == 'perf':
                self.perf.append((now - self.perf_last) * 1000.0)
                self.perf_last = now
                if now - self.perf_start > 8.0:
                    s = sorted(self.perf[2:])
                    u.log('VIS1 perf n=%d p50=%.2f p95=%.2f max=%.2f' % (
                        len(s), s[len(s)//2], s[int(len(s)*0.95)], s[-1]))
                    self.phase = 'done'
                    u.unregister_slate_post_tick_callback(self.handle)
        except Exception:
            u.log('VIS1 ' + traceback.format_exc())
            u.unregister_slate_post_tick_callback(self.handle)
    def aim_current(self):
        name, loc, q = SHOTS[self.i]
        aim(loc, q)

r = Runner()
