# TERRALAB-PLAYABLE-EXPERIENCE-1: real-RHI PIE screenshot through the player view (HUD included).
# Run via Monolith run_python execute_file: playable_shot.py <out_png> [warmup_seconds]
import unreal as u, sys, time, traceback

OUT = sys.argv[1] if len(sys.argv) > 1 else 'C:/Users/Hasee/Desktop/projekt/Game-Playable/Game/Saved/TerraPlay/shot.png'
WARM = float(sys.argv[2]) if len(sys.argv) > 2 else 1.2

w = u.EditorLevelLibrary.get_pie_worlds(False)[0]
pc = u.GameplayStatics.get_player_controller(w, 0)

class ShotRunner:
    def __init__(self):
        self.start = time.perf_counter()
        self.requested = False
        self.done_at = 0.0
        self.handle = u.register_slate_post_tick_callback(self.tick)
    def tick(self, dt):
        try:
            now = time.perf_counter()
            if not self.requested:
                if now - self.start >= WARM:
                    self.requested = True
                    u.SystemLibrary.execute_console_command(w, 'SHOT showui filename=' + OUT + ' nosuffix', pc)
                    self.done_at = now + 1.5
            else:
                if now >= self.done_at:
                    u.log('PLAYABLE_SHOT ' + OUT)
                    print('PLAYABLE_SHOT_OK ' + OUT)
                    u.unregister_slate_post_tick_callback(self.handle)
        except Exception:
            u.log('PLAYABLE_SHOT_ERR ' + traceback.format_exc())
            u.unregister_slate_post_tick_callback(self.handle)

ShotRunner()
print('PLAYABLE_SHOT_QUEUED ' + OUT)
