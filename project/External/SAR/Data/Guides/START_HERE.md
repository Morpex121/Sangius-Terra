# SAR START HERE (onboarding)

SAR (Sangius Adaptive Runtime) is the standalone adaptive budget/queue runtime for Sangius Terra.
SAR honors the separation: **SPF** owns physical admissibility and matter contracts; **SAR** owns cost, priorities, admissible quality options, capacity and queues; **Unreal** owns native execution, GPU resources, Chaos and local visual controllers. SAR is not a second physics engine, second Unreal scheduler or competing governor.

## First 5 minutes (no project history needed)

```
powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1
python CLI/sar.py describe
python CLI/sar.py profiles
python CLI/sar.py simulate --profile terralab_33ms --trace trace_a_cpu_only.csv --scenario A
python CLI/sar.py test --suite all
python CLI/sar.py issues
```

MCP (stdio): `python MCP/Server/server.py`; example local config in `MCP/OpenCode/opencode.example.json`.
Use MCP tools `simload_describe`, `simload_get_contract`, `simload_simulate`, `simload_known_issues`.

## What is real today

- C++17 standalone Core (standard library only): multi-resource AdaptiveController, LegacyGovernor BASELINE_MODEL, bounded DRR WorkScheduler, SYNTHETIC mock actuators (CPU quota, GPU decorative quality, VRAM streaming with pending latency).
- Fixed synthetic traces A-L under `Data/Traces`, Python oracle invariants, CLI, MCP.
- No real UE/RHI timing, no real UE actuator, no production SPH. UE plugin is source skeleton only.

## Common questions

- Why did overload happen? Check decision `cause`/`reason`, `last_p95_*`, `stats.physical_pressure_observations`, trace `analyze-trace`.
- Why did VFX pool full not reduce SPH/CPU/GPU? By contract VFX admission is separate; missing actuator is explicit `UNRESOLVED`; physical caps are read-only for SAR.
- Why did nothing happen on NaN/stale/reordered telemetry? Conservative hold: no invalid decisions/upgrades; inspect `stats.invalid_metric_count`, `stale_samples`, `snapshots_rejected_*`.
- Where is historical evidence? `Reference/Game`, `Reference/SPF`, `HistoricalResearch` are committed snapshots, never auto-synced; historical PASS is not current runtime PASS.
