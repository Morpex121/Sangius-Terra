# Telemetry Guide

`ResourceSnapshot` fields (CSV trace columns, units ms/MB/counts):
`t_ms, seq, telemetry_age_ms, frame_ms, cpu_game_ms, cpu_workers_ms, render_ms, gpu_ms, ram_mb, ram_budget_mb, vram_mb, vram_budget_mb, io_ms, grains, grain_cap, vfx_active, vfx_cap, bodies, body_cap, queue_age_ms, backlog`.

Rules implemented in Core:
- empty/metric `nan`/`inf` = UNKNOWN; negative/NaN/Inf/absurd values = INVALID metric (counted, excluded from p95, resource holds).
- timestamp non-finite or non-increasing = reordered -> snapshot ignored.
- duplicate/non-increasing sequence = ignored.
- `telemetry_age_ms > max_telemetry_age_ms` (500 ms) = stale -> hold, calm dwell restarts, no upgrades.
- p95 window is time-based (last 2000 ms, at least 8 newest samples, ring capacity 2048). Percentile is nearest-rank p95 over valid samples in window.
- Frame cap/idle: low scopes without pressure produce no actions; `idle_like_samples` counter exists.
- Do not confuse editor background throttle (333 ms plateau) or engine dt clamp with game bottleneck. Real app/present/GPU timings need frame IDs/critical path; future UE adapter must collect real timestamps.

VRAM model: effective usage credits only applied releases (`vram_mb - applied_vram_freed_mb`). Pending release is visible in `pending_vram_freed_mb` but never credited. Real UE adapter must reconcile applied release against measured usage and reject stale ACKs.
