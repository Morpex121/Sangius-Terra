# TERRALAB-VISUAL-TREE-1: quick real-RHI overview + grove 30 s perf check.
# Run: terra_tree1_perf.py <tag> [out_json]
import unreal as u, time, json, traceback, sys
TAG = sys.argv[1] if len(sys.argv) > 1 else 'after'
OUT = sys.argv[2] if len(sys.argv) > 2 else 'C:/Temp/ue-runs/tree1_perf_%s.json' % TAG
w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
p = pc.get_controlled_pawn()
V = u.Vector
cams = list(u.ActorIterator(w, u.CameraActor))
if not cams:
    u.SystemLibrary.execute_console_command(w, 'summon CameraActor', pc)
    cams = list(u.ActorIterator(w, u.CameraActor))
cam = cams[-1]
p.set_actor_hidden_in_game(True)
p.set_actor_location(V(0, 0, 90.15), False, None)
VIEWS = [('overview', V(-1400, -1500, 1900), V(420, -180, 150)),
         ('grove', V(-360, -430, 250), V(420, 80, 120))]
META = {'tag': TAG, 'results': []}
def stats(ms):
    s = sorted(ms); n = len(s)
    return {'n': n, 'mean': round(sum(s)/n, 3), 'p50': round(s[n//2], 3),
            'p95': round(s[int(n*0.95)], 3), 'p99': round(s[int(n*0.99)], 3),
            'max': round(s[-1], 3), 'over33_3': sum(1 for x in s if x > 33.3)}
class B:
    def __init__(self):
        self.idx = 0; self.phase = 'warm'; self.start = time.perf_counter(); self.last = self.start
        self.samples = []; self.h = u.register_slate_post_tick_callback(self.tick)
    def aim(self, i):
        _, loc, q = VIEWS[i]
        cam.set_actor_location(loc, False, None)
        cam.set_actor_rotation(u.MathLibrary.find_look_at_rotation(loc, q), False)
        pc.set_view_target_with_blend(cam, 0)
    def tick(self, dt):
        try:
            now = time.perf_counter(); elapsed = now - self.start
            if self.phase == 'warm':
                self.aim(0)
                if elapsed >= 5.0:
                    self.phase = 'measure'; self.start = now; self.last = now; self.samples = []
                return
            if elapsed > 0.6:
                self.samples.append((now - self.last) * 1000.0)
            self.last = now
            if elapsed >= 30.0:
                st = stats(self.samples[2:]); st['view'] = VIEWS[self.idx][0]
                META['results'].append(st)
                with open(OUT, 'w') as f: json.dump(META, f, indent=1)
                u.log('TREE1PERF %s %s p50=%.2f p95=%.2f' % (TAG, st['view'], st['p50'], st['p95']))
                self.idx += 1
                if self.idx >= len(VIEWS):
                    u.unregister_slate_post_tick_callback(self.h); return
                self.aim(self.idx); self.phase = 'measure'; self.start = now; self.last = now; self.samples = []
        except Exception:
            META['error'] = traceback.format_exc()
            try:
                with open(OUT, 'w') as f: json.dump(META, f, indent=1)
            except Exception: pass
            u.unregister_slate_post_tick_callback(self.h)
b = B()
