# RESOURCE-BUDGET-CONTRACT

Status: CURRENT_CORE_CONTRACT (standalone C++17 Core). Defaults in `Core/include/sar/Types.h` and `Core/src/Profiles.cpp`.

## Types

- **ResourceSnapshot**: model timestamp, sequence, telemetry age, source, per-axis `Metric` values for `frame_ms, cpu_game_ms, cpu_workers_ms, render_ms, gpu_ms, ram_mb, ram_budget_mb, vram_mb, vram_budget_mb, io_ms`, plus read-only physical/count indicators `grains, grain_cap, vfx_active, vfx_cap, bodies, body_cap, queue_age_ms, backlog`. Missing/invalid metric is UNKNOWN, never zero. Invalid includes NaN/Inf/negative/absurd value; reordered/duplicate snapshots are ignored; stale age holds.
- **BudgetEnvelope**: profile name, device profile, target frame period, soft targets per resource, hard caps, reserves, user quality min/max range per actuator, dwell/cooldown/calm windows, protected obligations, explicit synthetic cost-model constants, read-only physical caps.
- **WorkRequest**: stable id, class (critical/urgent/normal/background), due_ms, total/remaining bounded work units, dependencies, cancellable, required/critical, key+expected_revision for stale rejection, owner, kind.
- **QualityOption**: subsystem, resource, level, resource delta/saving, unit, quality loss model, transition cost, reversibility, readiness, estimate source (`SYNTHETIC_MODEL`).
- **Decision**: sequence/id, timestamp, cause, reason, subsystem, resource, from/to level, projected impact/unit, quality-loss model, status (`REQUESTED/APPLIED/PENDING/UNRESOLVED/HOLD/SUPERSEDED`), protected work, explicit unserved obligations, telemetry status.
- **Acknowledgement**: decision id, actuator, status (`APPLIED/PENDING/REFUSED/FAILED/STALE/UNKNOWN`), freed/applied amount, unit, completion time, revision, duplicate flag, message.

## Resource semantics

- CPU/GPU/RAM/VRAM/IO axes are separate; never summed into one scalar or assumed interchangeable. CPU game, CPU workers and render submission are distinct soft targets.
- FPS cap/VSync/idle/frame generation/editor throttle is never diagnosed as GPU bottleneck by SAR; missing/late GPU telemetry -> conservative hold/UNKNOWN.
- Reserve is mandatory: effective usage must keep reserve; user quality bounds are hard constraints.
- MRAM/VRAM hard cap can shrink below nominal (e.g. 6144 -> 5200 -> 4700 MB). `PENDING` release frees 0; only non-duplicate `APPLIED` credits once.
- Physical caps (grain caps, body budgets, support) are READ-ONLY indicators for SAR; SAR never mutates them.

## Profiles

| profile | target p95 | cpu_game soft | gpu soft | render soft | VRAM hard/reserve | notes |
|---|---|---|---|---|---|---|
| terralab_33ms | 33.3 ms | 8 ms | 12 ms | 6 ms | 6144/320 MB | historical TerraLab reference, caps read-only |
| standalone_60fps | 16.67 ms | 4 ms | 6 ms | 3 ms | 6144/384 MB | extra standalone profile, NOT new game acceptance |
| standalone_33ms | 33.3 ms | same as terralab | | | | standalone label |

Cost-model constants are synthetic estimates for the standalone model; they are not measured game savings. Scenario trace assumptions are in `Data/Traces/INDEX.json`.
