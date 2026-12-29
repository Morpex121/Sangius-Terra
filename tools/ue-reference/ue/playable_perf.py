# TERRALAB-PLAYABLE-EXPERIENCE-2: comparable RHI PIE frame-time harness.
# Run via Monolith run_python execute_file: playable_perf.py <pair:calm|active> <out_json>
# Wall-clock Slate post-tick intervals; 10 s warmup + 30 s measured per HUD state.
import unreal as u, time, sys, json, traceback

PAIR = sys.argv[1] if len(sys.argv) > 1 else 'calm'
OUT = sys.argv[2] if len(sys.argv) > 2 else 'C:/Users/Hasee/Desktop/projekt/Game-Playable/Game/Saved/TerraPlay/perf_%s.json' % PAIR

w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)
p = pc.get_controlled_pawn()
V = u.Vector

director = None
for a in u.ActorIterator(w):
    if a.get_class().get_name() == 'PlayableLabDirector':
        director = a
        break
if director is None:
    raise RuntimeError('PlayableLabDirector not found in PIE world')

def cmd(x):
    u.SystemLibrary.execute_console_command(w, x, pc)

def cv_int(name):
    try:
        return int(u.SystemLibrary.get_console_variable_int_value(name))
    except Exception:
        return None

def set_hud(on):
    try:
        director.set_guide_hud_diagnostics_visible(bool(on))
    except Exception:
        u.log('PLAYPERF set_hud err ' + traceback.format_exc())

def aim_world(target):
    loc, rot = pc.get_player_view_point()
    pc.set_control_rotation(u.MathLibrary.find_look_at_rotation(loc, target))

def cast_slot(slot):
    try:
        loadout = p.get_component_by_class(u.RuneLoadoutComponent)
        caster = p.get_component_by_class(u.RuneCasterComponent)
        loadout.clear_chain()
        loadout.add_slot_to_chain(slot)
        return bool(caster.cast_at_cursor())
    except Exception:
        u.log('PLAYPERF cast err ' + traceback.format_exc())
        return False

# Fixed comparable settings (do not change project configs).
cmd('r.VSync 0')
cmd('t.MaxFPS 0')
cmd('r.ScreenPercentage 100')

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
        'over100': sum(1 for x in s if x > 100.0),
    }

RES_X = RES_Y = None
try:
    vs = pc.get_viewport_size()
    RES_X, RES_Y = int(vs.x), int(vs.y)
except Exception:
    pass

META = {
    'tag': PAIR,
    'map': str(w.get_name()),
    'hud_control': 'UPlayableLabDirector.SetGuideHudDiagnosticsVisible (collapses Playable HUD + skips text builds)',
    'warmup_s': 10.0,
    'measure_s': 30.0,
    'resolution': [RES_X, RES_Y],
    'r_VSync': cv_int('r.VSync'),
    't_MaxFPS': cv_int('t.MaxFPS'),
    'r_ScreenPercentage': cv_int('r.ScreenPercentage'),
    'r_DynamicGlobalIlluminationMethod': cv_int('r.DynamicGlobalIlluminationMethod'),
    'r_ReflectionMethod': cv_int('r.ReflectionMethod'),
    'results': [],
    'prep': [],
}

REPEATS = 3
scenarios = []
for rep in range(REPEATS):
    order = ['off', 'on'] if (rep % 2 == 0) else ['on', 'off']
    for st in order:
        scenarios.append('%s_r%d_%s' % (PAIR if PAIR == 'active' else 'calm', rep + 1, st))
META['repeats'] = REPEATS
META['scenario_order'] = scenarios

class Bench:
    def __init__(self):
        self.phase = 'settle_view'
        self.stage = 0
        self.scenario = None
        self.start = time.perf_counter()
        self.last = self.start
        self.samples = []
        self.cast_log = []
        self.handle = u.register_slate_post_tick_callback(self.tick)
    def save(self):
        try:
            with open(OUT, 'w', encoding='utf-8') as f:
                json.dump(META, f, indent=1)
        except Exception:
            pass
    def begin_scenario(self, name):
        self.scenario = name
        self.phase = 'warm'
        self.start = time.perf_counter()
        self.last = self.start
        self.samples = []
        on = name.endswith('_on')
        set_hud(on)
        try:
            if PAIR == 'active':
                pass
            else:
                pc.set_control_rotation(u.Rotator(pitch=0.0, yaw=0.0, roll=0.0))
        except Exception:
            pass
        u.log('PLAYPERF %s start %s hud=%d' % (PAIR, name, 1 if on else 0))
    def next_scenario(self, now):
        if self.scenario is None:
            idx = 0
        else:
            idx = scenarios.index(self.scenario) + 1
        if idx >= len(scenarios):
            set_hud(True)
            u.log('PLAYPERF %s DONE' % PAIR)
            self.save()
            u.unregister_slate_post_tick_callback(self.handle)
            return
        self.begin_scenario(scenarios[idx])
    def tick(self, dt):
        try:
            now = time.perf_counter()
            elapsed = now - self.start
            if self.phase == 'settle_view':
                if elapsed >= 1.0:
                    if PAIR == 'active':
                        self.phase = 'prep'
                        self.stage = 0
                        self.start = now
                    else:
                        self.next_scenario(now)
                return
            if self.phase == 'prep':
                # Staged aim (one frame) then cast: Isa water, Claw log, Fehu copper slab.
                if self.stage == 0 and elapsed >= 0.3:
                    aim_world(u.Vector(-260, -260, 30))
                    self.stage = 1
                    self.start = now
                elif self.stage == 1 and elapsed >= 0.25:
                    self.cast_log.append(['Isa->water', cast_slot(1)])
                    self.stage = 2
                    self.start = now
                elif self.stage == 2 and elapsed >= 0.4:
                    aim_world(u.Vector(125, 430, 62))
                    self.stage = 3
                    self.start = now
                elif self.stage == 3 and elapsed >= 0.25:
                    self.cast_log.append(['Claw->log', cast_slot(3)])
                    self.stage = 4
                    self.start = now
                elif self.stage == 4 and elapsed >= 0.4:
                    aim_world(u.Vector(-280, 220, 30))
                    self.stage = 5
                    self.start = now
                elif self.stage == 5 and elapsed >= 0.25:
                    self.cast_log.append(['Fehu->copper', cast_slot(0)])
                    self.stage = 6
                    self.start = now
                elif self.stage == 6 and elapsed >= 25.0:
                    META['prep'] = self.cast_log
                    self.save()
                    self.next_scenario(now)
                return
            if self.phase == 'warm':
                if elapsed >= 10.0:
                    self.phase = 'measure'
                    self.start = now
                    self.last = now
                    self.samples = []
                return
            if self.phase == 'measure':
                ms = (now - self.last) * 1000.0
                self.last = now
                self.samples.append(ms)
                if elapsed >= 30.0:
                    st = stats(self.samples[2:])
                    st['scenario'] = self.scenario
                    st['hud_on'] = self.scenario.endswith('_on')
                    META['results'].append(st)
                    u.log('PLAYPERF %s %s n=%d p50=%.2f p95=%.2f p99=%.2f max=%.2f over33=%.2f%%' % (
                        PAIR, self.scenario, st['n'], st['p50'], st['p95'], st['p99'], st['max'],
                        100.0 * st['over33_3'] / max(1, st['n'])))
                    self.save()
                    self.next_scenario(now)
                return
        except Exception:
            u.log('PLAYPERF ' + traceback.format_exc())
            self.save()
            u.unregister_slate_post_tick_callback(self.handle)

Bench()
print('PLAYPERF_QUEUED ' + PAIR + ' ' + OUT)
