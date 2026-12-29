# TERRALAB-VISUAL-2: 30 s overview ablation harness for a single visual toggle.
# Run via Monolith run_python execute_file: terra_visual2_perf_toggle.py <tag> [out_json]
import unreal as u, time, json, traceback, sys

TAG = sys.argv[1] if len(sys.argv) > 1 else 'toggle'
OUT = sys.argv[2] if len(sys.argv) > 2 else 'C:/Temp/ue-runs/vis2_toggle_%s.json' % TAG
w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
p = pc.get_controlled_pawn()
V = u.Vector
cams = list(u.ActorIterator(w, u.CameraActor))
if not cams:
    u.SystemLibrary.execute_console_command(w, 'summon CameraActor', pc)
    cams = list(u.ActorIterator(w, u.CameraActor))
cam = cams[-1]

def cmd(x, use_pc=True):
    u.SystemLibrary.execute_console_command(w, x, pc if use_pc else None)

if TAG == 'outline_off':
    cmd('r.CustomDepth 0')
elif TAG == 'foliage_low':
    cmd('ST.TerraLab.FoliageProfile 0')
elif TAG == 'foliage_high':
    cmd('ST.TerraLab.FoliageProfile 2')
cmd('r.CustomDepthTemporalAAJitter 0')

def cv(name):
    try:
        return int(u.SystemLibrary.get_console_variable_int_value(name))
    except Exception:
        return None

p.set_actor_hidden_in_game(True)
p.set_actor_location(V(0, 0, 90.15), False, None)
cam.set_actor_location(V(-1400, -1500, 1900), False, None)
cam.set_actor_rotation(u.MathLibrary.find_look_at_rotation(cam.get_actor_location(), V(420, -180, 150)), False)
pc.set_view_target_with_blend(cam, 0)

META = {'tag': TAG, 'r_CustomDepth': cv('r.CustomDepth'),
        'r_DynamicGlobalIlluminationMethod': cv('r.DynamicGlobalIlluminationMethod'),
        'r_ReflectionMethod': cv('r.ReflectionMethod'), 'samples': []}

def stats(ms):
    s = sorted(ms)
    n = len(s)
    return {'n': n, 'mean': round(sum(s)/n, 3), 'p50': round(s[n//2], 3),
            'p95': round(s[int(n*0.95)], 3), 'p99': round(s[int(n*0.99)], 3),
            'max': round(s[-1], 3), 'over33_3': sum(1 for x in s if x > 33.3)}

class B:
    def __init__(self):
        self.t0 = time.perf_counter()
        self.phase = 'warm'
        self.last = self.t0
        self.samples = []
        self.h = u.register_slate_post_tick_callback(self.tick)
    def tick(self, dt):
        try:
            now = time.perf_counter()
            elapsed = now - self.t0
            if self.phase == 'warm':
                if elapsed >= 5.0:
                    self.phase = 'measure'; self.t0 = now; self.last = now; self.samples = []
                return
            if elapsed > 0.6:
                self.samples.append((now - self.last) * 1000.0)
            self.last = now
            if elapsed >= 30.0:
                META['stats'] = stats(self.samples[2:])
                with open(OUT, 'w') as f:
                    json.dump(META, f, indent=1)
                u.log('VIS2TOGGLE %s %s' % (TAG, str(META['stats'])))
                u.unregister_slate_post_tick_callback(self.h)
        except Exception:
            META['error'] = traceback.format_exc()
            try:
                with open(OUT, 'w') as f:
                    json.dump(META, f, indent=1)
            except Exception:
                pass
            u.unregister_slate_post_tick_callback(self.h)
b = B()
