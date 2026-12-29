# TERRALAB-VISUAL-2: real-RHI PIE frame-time harness.
# Run via Monolith run_python execute_file: terra_visual2_perf.py <tag> [out_json]
# 10 s warmup + 30 s measured per view/rep; wall-clock Slate post-tick intervals.
import unreal as u, time, math, traceback, sys, json

TAG = sys.argv[1] if len(sys.argv) > 1 else 'run'
OUT = sys.argv[2] if len(sys.argv) > 2 else 'C:/Temp/ue-runs/vis2_perf_%s.json' % TAG

w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
p = pc.get_controlled_pawn()
V = u.Vector

cams = list(u.ActorIterator(w, u.CameraActor))
if not cams:
    u.SystemLibrary.execute_console_command(w, 'summon CameraActor', pc)
    cams = list(u.ActorIterator(w, u.CameraActor))
cam = cams[-1]

def cmd(x):
    u.SystemLibrary.execute_console_command(w, x, pc)

def cv_int(name):
    try:
        return int(u.SystemLibrary.get_console_variable_int_value(name))
    except Exception:
        return None

def look(loc, q):
    cam.set_actor_location(loc, False, None)
    cam.set_actor_rotation(u.MathLibrary.find_look_at_rotation(cam.get_actor_location(), q), False)

p.set_actor_hidden_in_game(True)
pc.set_view_target_with_blend(cam, 0)

SPAWN = V(0, 0, 90.15)
VIEWS = {}
def add_view(name, loc, target, reps=1, route=False):
    VIEWS[name] = {'loc': (loc.x, loc.y, loc.z), 'target': (target.x, target.y, target.z),
                   'reps': reps, 'route': route}

add_view('overview', V(-1400, -1500, 1900), V(420, -180, 150), 3)
add_view('grove', V(-360, -430, 250), V(420, 80, 120), 1)
add_view('grass_closeup', V(470, -390, 190), V(620, -260, 95), 1)
add_view('shoreline', V(320, -19200, 190), V(0, -20400, 10), 1)
add_view('route_walk', V(0, 0, 330), V(0, -2500, 40), 1, route=True)

META = {
    'tag': TAG,
    'map': str(w.get_name()),
    'r_ScreenPercentage': cv_int('r.ScreenPercentage'),
    'r_VSync': cv_int('r.VSync'),
    't_MaxFPS': cv_int('t.MaxFPS'),
    'r_DynamicGlobalIlluminationMethod': cv_int('r.DynamicGlobalIlluminationMethod'),
    'r_ReflectionMethod': cv_int('r.ReflectionMethod'),
    'r_AntiAliasingMethod': cv_int('r.AntiAliasingMethod'),
    'r_Shadow_Virtual_Enable': cv_int('r.Shadow.Virtual.Enable'),
    'warmup_s': 10.0,
    'measure_s': 30.0,
    'views': VIEWS,
    'results': []
}

def stats(ms):
    s = sorted(ms)
    n = len(s)
    if n == 0:
        return {}
    def pct(p):
        return s[min(n - 1, int(n * p))]
    return {
        'n': n,
        'mean': round(sum(s) / n, 3),
        'p50': round(pct(0.50), 3),
        'p95': round(pct(0.95), 3),
        'p99': round(pct(0.99), 3),
        'max': round(s[-1], 3),
        'over33_3': sum(1 for x in s if x > 33.3),
        'over50': sum(1 for x in s if x > 50.0),
        'over100': sum(1 for x in s if x > 100.0)
    }

class Bench:
    def __init__(self):
        self.queue = []
        for name, v in VIEWS.items():
            for rep in range(v['reps']):
                self.queue.append((name, rep))
        self.idx = -1
        self.phase = 'warm'
        self.start = time.perf_counter()
        self.last = self.start
        self.samples = []
        self.route_t = 0.0
        self.handle = u.register_slate_post_tick_callback(self.tick)
    def apply_view(self, name):
        v = VIEWS[name]
        p.set_actor_location(SPAWN, False, None)
        if v['route']:
            p.set_actor_location(V(0, 0, 90.15), False, None)
            look(V(0, 0, 330), V(0, -2500, 40))
        else:
            look(V(*v['loc']), V(*v['target']))
        if name == 'grove':
            p.set_actor_hidden_in_game(True)
    def tick(self, dt):
        try:
            now = time.perf_counter()
            elapsed = now - self.start
            if self.phase == 'warm':
                self.apply_view('overview')
                if elapsed >= 10.0:
                    self.start_rep(now)
                self.last = now
                return
            name, rep = self.queue[self.idx]
            v = VIEWS[name]
            if v['route']:
                y = -700.0 * elapsed
                if y < -21000.0:
                    y = -21000.0
                p.set_actor_location(V(0, y, 90.15), False, None)
                look(V(0, y, 330), V(0, y - 2500, 40))
            if self.phase == 'settle':
                if elapsed >= 0.6:
                    self.phase = 'measure'
                    self.start = now
                    self.last = now
                    self.samples = []
                return
            if self.phase == 'measure':
                ms = (now - self.last) * 1000.0
                self.last = now
                if elapsed >= 0.6:
                    self.samples.append(ms)
                elif elapsed == 0:
                    self.last = now
                if (now - self.start) >= 30.0:
                    st = stats(self.samples[2:])
                    st['view'] = name
                    st['rep'] = rep
                    META['results'].append(st)
                    u.log('VIS2PERF %s view=%s rep=%d n=%d p50=%.2f p95=%.2f p99=%.2f max=%.2f' % (
                        TAG, name, rep, st['n'], st['p50'], st['p95'], st['p99'], st['max']))
                    self.save()
                    if self.idx + 1 >= len(self.queue):
                        u.log('VIS2PERF %s DONE' % TAG)
                        u.unregister_slate_post_tick_callback(self.handle)
                        return
                    self.start_rep(now)
                return
        except Exception:
            u.log('VIS2PERF ' + traceback.format_exc())
            self.save()
            u.unregister_slate_post_tick_callback(self.handle)
    def save(self):
        try:
            with open(OUT, 'w') as f:
                json.dump(META, f, indent=1)
        except Exception:
            pass
    def start_rep(self, now):
        self.idx += 1
        if self.idx >= len(self.queue):
            u.log('VIS2PERF %s DONE' % TAG)
            u.unregister_slate_post_tick_callback(self.handle)
            return
        name, rep = self.queue[self.idx]
        self.apply_view(name)
        self.phase = 'settle'
        self.start = now
        self.last = now
        self.samples = []
        u.log('VIS2PERF %s start %s rep=%d' % (TAG, name, rep))

b = Bench()
