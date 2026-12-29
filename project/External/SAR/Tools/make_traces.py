#!/usr/bin/env python3
"""Deterministic fixed traces for SAR-CORE-1 scenarios A-L.

SYNTHETIC model traces, not real UE/runtime logs. Units: ms / MB / counts.
Row timestamps advance by frame_ms (real wall interval = frame service time), so the
BASELINE_MODEL (which advances model time by frame_ms) and SAR (snapshot time)
observe the same time base.
"""
from __future__ import annotations

import json
from pathlib import Path

SAR = Path(__file__).resolve().parents[1]
TRACES = SAR / "Data" / "Traces"
TRACES.mkdir(parents=True, exist_ok=True)

HEADER = ["t_ms", "seq", "telemetry_age_ms", "frame_ms", "cpu_game_ms", "cpu_workers_ms",
          "render_ms", "gpu_ms", "ram_mb", "ram_budget_mb", "vram_mb", "vram_budget_mb",
          "io_ms", "grains", "grain_cap", "vfx_active", "vfx_cap", "bodies", "body_cap",
          "queue_age_ms", "backlog"]

DEFAULTS = dict(telemetry_age_ms=0, frame_ms=16.5, cpu_game_ms=3, cpu_workers_ms=2,
                render_ms=2, gpu_ms=5, ram_mb=4096, ram_budget_mb=16384,
                vram_mb=4000, vram_budget_mb=6144, io_ms=1, grains=100, grain_cap=512,
                vfx_active=100, vfx_cap=3000, bodies=50, body_cap=350, queue_age_ms=0, backlog=0)


def fmt(v):
    if isinstance(v, str):
        return v
    if isinstance(v, float):
        return f"{v:.4f}".rstrip("0").rstrip(".") if v == v else str(v)
    return str(v)


class TraceBuilder:
    def __init__(self):
        self.rows = []
        self.t = 0.0
        self.seq = 1

    def emit(self, advance=None, **kw):
        r = dict(DEFAULTS)
        r.update(kw)
        r["t_ms"] = self.t
        r["seq"] = self.seq
        vals = [fmt(r[h]) for h in HEADER]
        self.rows.append(",".join(vals))
        if advance is None:
            fv = r["frame_ms"]
            advance = fv if isinstance(fv, (int, float)) else 40.0
        self.t += float(advance)
        self.seq += 1

    def phase(self, seconds, fn, advance_override=None):
        end = self.t + seconds * 1000.0
        while self.t < end - 1e-9:
            kw = fn(self.t, len(self.rows))
            self.emit(advance=advance_override, **kw)


def write_trace(name, builder):
    path = TRACES / name
    with path.open("w", encoding="utf-8", newline="\n") as f:
        f.write(",".join(HEADER) + "\n")
        for r in builder.rows:
            f.write(r + "\n")
    return len(builder.rows)


def make():
    index = {"schema_version": "1.0", "kind": "SYNTHETIC_MODEL_TRACES",
             "note": "Not real UE/runtime measurements. Fixed inputs for deterministic replay and oracle checks. Row t_ms advances by frame_ms so baseline model time and SAR snapshot time share one time base.",
             "traces": []}

    def add(name, scenario, desc, b, assumptions=""):
        n = write_trace(name, b)
        index["traces"].append({"file": f"Data/Traces/{name}", "scenario": scenario, "rows": n,
                                "description": desc, "assumptions": assumptions})

    # A: CPU-only overload, GPU headroom.
    b = TraceBuilder()
    b.phase(10.0, lambda t, i: dict(frame_ms=45.0, cpu_game_ms=20.0, cpu_workers_ms=2.0,
                                    render_ms=2.0, gpu_ms=4.0))
    add("trace_a_cpu_only.csv", "A",
        "CPU-only overload (cpu_game p95 ~20 ms > 8 ms soft), GPU/render headroom; no physical pressure", b,
        "synthetic fixed per-frame scopes; CPU actuator immediate mock; physical caps read-only")

    # B: GPU-only overload, CPU headroom.
    b = TraceBuilder()
    b.phase(10.0, lambda t, i: dict(frame_ms=45.0, cpu_game_ms=3.0, cpu_workers_ms=2.0,
                                    render_ms=3.0, gpu_ms=20.0))
    add("trace_b_gpu_only.csv", "B",
        "GPU-only overload (gpu p95 ~20 ms > 12 ms soft), CPU headroom; physical caps must stay unchanged", b,
        "synthetic; GPU decorative actuator immediate mock; no physical identity/cap change")

    # C: VRAM budget shrinking below nominal 6 GB; pending release semantics.
    b = TraceBuilder()
    def cfn(t, i):
        budget = 6144 if t < 3000 else (5200 if t < 10000 else 4700)
        return dict(vram_mb=5550.0, vram_budget_mb=budget)
    b.phase(16.0, cfn)
    add("trace_c_vram_shrink.csv", "C",
        "VRAM usage 5550 MB constant; DXGI-like budget shrinks 6144 -> 5200 -> 4700 MB; mock VRAM actuator has 400 ms pending release", b,
        "trace vram_mb stays high on purpose to prove applied-release credit only; real adapter reconciles actual usage; pending release not credited before APPLIED")

    # D: VFX pool full at normal frame time; missing actuator -> unresolved.
    b = TraceBuilder()
    b.phase(12.0, lambda t, i: dict(vfx_active=3000, vfx_cap=3000))
    add("trace_d_vfx_full.csv", "D",
        "VFX pool full (3000/3000) at normal 16.5 ms frame time; no VFX actuator registered -> explicit unresolved, physical caps untouched", b,
        "synthetic; baseline legacy model will escalate L0-L3 because VFX full was a trigger; SAR isolates VFX admission")

    # F: Bursty load and noise near threshold; compare oscillations/time-to-recover.
    b = TraceBuilder()
    b.phase(2.0, lambda t, i: dict(frame_ms=16.5, cpu_game_ms=3.0, gpu_ms=5.0))
    b.phase(10.0, lambda t, i: dict(frame_ms=40.0, cpu_game_ms=11.0, gpu_ms=5.0))
    b.phase(8.0, lambda t, i: dict(frame_ms=(34.0 if i % 2 == 0 else 16.0),
                                   cpu_game_ms=(9.2 if i % 2 == 0 else 6.0), gpu_ms=5.0))
    b.phase(20.0, lambda t, i: dict(frame_ms=16.5, cpu_game_ms=3.0, gpu_ms=5.0))
    add("trace_f_bursty_noise.csv", "F",
        "Bursty CPU overload 10 s, 8 s noise straddling threshold, 20 s calm recovery; compare transitions/oscillation vs legacy baseline", b,
        "synthetic; near-threshold noise alternates 34/16 ms frames and cpu 9.2/6.0 ms")

    # G: Calm headroom upgrade with user ceiling and stale telemetry.
    b = TraceBuilder()
    b.phase(8.0, lambda t, i: dict(frame_ms=48.0, gpu_ms=22.0, render_ms=2.0))
    b.phase(6.0, lambda t, i: dict(frame_ms=16.5, gpu_ms=5.0, render_ms=2.0))
    b.phase(4.0, lambda t, i: dict(telemetry_age_ms=2500.0, frame_ms=16.5, gpu_ms=5.0, render_ms=2.0))
    b.phase(37.0, lambda t, i: dict(frame_ms=16.5, gpu_ms=5.0, render_ms=2.0))
    add("trace_g_calm_upgrade_stale.csv", "G",
        "8 s GPU overload downgrade, 6 s calm, 4 s stale telemetry (age 2500 ms) where no upgrade is allowed, then 37 s fresh calm recovery; gradual upgrades to user ceiling gpu_decor_max=4", b,
        "synthetic; stale telemetry holds and restarts calm dwell; upgrades require headroom, reserve and fresh telemetry")

    # H: Invalid/late telemetry, NaN/Inf/negative/invalid units, reordered/duplicate seq, frame cap/idle.
    b = TraceBuilder()
    for i in range(500):
        kw = dict(frame_ms=16.5, cpu_game_ms=3.0, gpu_ms=5.0, render_ms=2.0)
        if i % 7 == 0:
            kw["gpu_ms"] = "nan"
        if i % 11 == 0:
            kw["render_ms"] = "inf"
        if i % 13 == 0:
            kw["gpu_ms"] = -5
        if i % 17 == 0:
            kw["gpu_ms"] = 1234567890
        if i % 9 == 0:
            kw["telemetry_age_ms"] = 2000
        if i % 19 == 0:
            kw["frame_ms"] = "nan"
        if i % 23 == 0:
            kw["queue_age_ms"] = "inf"
        if 250 <= i < 320:
            kw = dict(frame_ms=16.67, cpu_game_ms=1.0, cpu_workers_ms=0.5, render_ms=0.5,
                      gpu_ms=2.0, telemetry_age_ms=0)
        b.emit(**kw)
        if i == 80:
            # Reordered timestamp snapshot (ignored by controller).
            saved_t = b.t
            b.t = saved_t - 300.0
            b.emit(advance=0.0, frame_ms=16.5, gpu_ms=5.0)
            b.t = saved_t
        if i == 160:
            # Duplicate sequence with a later timestamp (ignored by controller).
            saved_seq = b.seq
            saved_t2 = b.t
            b.t = saved_t2 - 5.0
            b.seq = saved_seq - 1
            b.emit(advance=0.0, frame_ms=16.5, gpu_ms=5.0)
            b.seq = saved_seq
            b.t = saved_t2
    add("trace_h_invalid_late.csv", "H",
        "GPU telemetry late/missing, NaN/Inf/negative/absurd units, reordered timestamp, duplicate sequence, frame-capped idle segment: no invalid decisions", b,
        "synthetic malformed telemetry; parser marks invalid metrics, controller holds on unknown/stale/reordered")

    # K: Fixed trace replay, deterministic ordering, bounded ring (>2048 samples), overflow handling.
    b = TraceBuilder()
    for seg in range(5):
        def kfn(t, i, seg=seg):
            if seg == 0 and 1000 <= (i % 500) * 40 < 7000:
                return dict(frame_ms=44.0, cpu_game_ms=19.0, gpu_ms=4.0)
            if seg == 1 and (i % 500) * 40 < 5000:
                return dict(frame_ms=44.0, cpu_game_ms=3.0, gpu_ms=19.0, render_ms=3.0)
            if seg == 2 and 1500 <= (i % 500) * 40 < 4500:
                return dict(vram_mb=5550.0, vram_budget_mb=4900.0)
            if seg == 3 and 2500 <= (i % 500) * 40 < 6000:
                return dict(vfx_active=3000, vfx_cap=3000)
            return dict(frame_ms=16.5, cpu_game_ms=3.0, gpu_ms=5.0)
        # 5 segments x 20 s = 100 s total; phase durations measured in real model time.
        b.phase(20.0, kfn)
    add("trace_k_replay_long.csv", "K",
        "100 s fixed mixed trace (>2048 samples) for deterministic replay and bounded-memory check", b,
        "synthetic repeating phases; same input must produce identical decision/state hashes across runs")

    index["scenarios"] = {
        "A": "CPU-only overload -> CPU action, GPU/physical untouched",
        "B": "GPU-only overload -> visual action, physical caps unchanged",
        "C": "VRAM budget shrinking -> explicit pending releases, no double credit",
        "D": "VFX pool full normal frame -> VFX admission/unresolved only",
        "E": "Required physical support conflict -> protected old support, reject new (CLI scenario-e)",
        "F": "Bursty load/noise near threshold -> baseline vs SAR oscillation/recovery",
        "G": "Calm headroom -> gradual upgrade, reserve/user ceiling, no upgrades on stale telemetry",
        "H": "Invalid/late/missing telemetry, frame cap/idle -> no invalid decisions",
        "I": "Queue flood/urgent/long/cancel/stale/deps/impossible -> explicit (CLI scenario-i)",
        "J": "Multiple actuators/pending/failed/repeated id/conflicting owners -> no double action (CLI scenario-j)",
        "K": "Fixed trace replay, deterministic order, bounded ring/overflow",
        "L": "Overhead scaling 10/100/1000/10000 -> benchmark (CLI benchmark)",
    }
    (TRACES / "INDEX.json").write_text(json.dumps(index, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({"traces": len(index["traces"]), "rows": {t["file"].split("/")[-1]: t["rows"] for t in index["traces"]}}, indent=2))


if __name__ == "__main__":
    make()
