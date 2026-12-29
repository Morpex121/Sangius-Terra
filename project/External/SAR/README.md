# Sangius Adaptive Runtime (SAR)

Standalone adaptive budget/queue runtime for Sangius Terra. **SAR** coordinates resource budgets, admissible quality options and bounded cooperative work; **SPF** owns physical admissibility/matter contracts; **Unreal** owns native execution, GPU resources, Chaos and local visual controllers. SAR is not a second physics engine or Unreal scheduler.

Version 0.2.2 — gate: SAR-UE-SHADOW-RHI-1 is **PARTIAL (BLOCKED_PROCESS_CONFLICT)**: real RHI OFF/ON blocked by foreign original Game UnrealEditor PID 11856/LiveCodingConsole PID 4128; previous SAR-UE-SHADOW-1-CONTINUATION verified: standalone Core/SPF-audit/MCP/OpenCode verified; independent UE plugin **COMPILED + LOADED**, scoped **NullRHI automation 5/5 PASS**; real D3D12/RHI shadow off/on run not completed (foreign original Game UnrealEditor-Cmd active; no foreign process stopped). `SHADOW_RHI_VERIFIED=false`, `ACTUATOR_VERIFIED=false`. See `SAR-STATUS.md`, `Evidence/ue-shadow-status.json`, `Data/Knowledge/spf-sar-compatibility.json`.

## Quick start

```
powershell -ExecutionPolicy Bypass -File Tools/build_core.ps1
python CLI/sar.py describe
python CLI/sar.py test --suite all
python -m unittest discover -s Tests -v
python Tools/verify_all.py
```

MCP: `python MCP/Server/server.py` (stdio; `mcp==1.30.0`); local OpenCode example `MCP/OpenCode/opencode.example.json`.
Onboarding guides: `Data/Guides/START_HERE.md`.

## What is implemented (standalone, verified by tests)

- C++17 Core (standard library only, no UE/GPU/Python dependency):
  - `AdaptiveController` — bidirectional multi-resource controller (separate CPU game/workers/render/GPU/RAM/VRAM/IO axes; fast hard-cap lane + slow hysteresis/dwell/cooldown lane; unknown/stale/invalid telemetry holds; gradual upgrades with headroom/reserve/user ceiling; no physical cap mutation).
  - `LegacyGovernor` — `BASELINE_MODEL` port of historical SIM-LOAD-C2 L0-L3 policy, not the UE runtime.
  - `WorkScheduler` — DRR bounded cooperative queues, protected reserve, reserve-before-allocate hard cap, dependencies, aging, cancellation, stale generation rejection, transactional publication, backpressure, explicit impossible load.
  - `MockActuator` — SYNTHETIC CPU quota, GPU decorative quality, VRAM streaming (400 ms pending release); idempotent decision ids, owner conflict refusal, pending/failed no false release.
- CLI (`Core/bin/sar-core.exe`, `CLI/sar.py`), independent Python oracle, fixed synthetic traces A-L under `Data/Traces`, benchmarks in `Evidence/`.
- Local stdio MCP server (`sangius-adaptive-runtime`) with allowlisted read/compute tools and safe trace boundary.
- Committed snapshots of original Game/SPF sources in `Reference/` with `SOURCE-MANIFEST.json` and historical originals in `HistoricalResearch/`.

## What is NOT proven (read this)

- UE plugin is source skeleton only (`Unreal/`); not compiled/loaded; no UE telemetry or real RHI evidence.
- All trace/benchmark figures are SYNTHETIC standalone model measurements, **not game FPS** and not RTX 3060 Laptop measurements.
- No real UE actuators; VFX admission/RAM/IO are explicit `UNRESOLVED` in default traces.
- Historical SIM-LOAD pass records are not transferred as current runtime evidence; SPF blockers are not fixed here.
- Original Game and SPF repositories were treated strictly read-only; their working trees may contain other sessions' changes (working-tree edits excluded from SAR snapshots).

## Layout

`Core/`, `CLI/`, `MCP/`, `Data/`, `Reference/`, `HistoricalResearch/`, `Evidence/`, `Tests/`, `Tools/`, `Unreal/` (skeleton), root docs. License of original project is unchanged; SAR license is owner decision (no license file added without owner decision). Third-party notices: `THIRD-PARTY-NOTICES/`.
