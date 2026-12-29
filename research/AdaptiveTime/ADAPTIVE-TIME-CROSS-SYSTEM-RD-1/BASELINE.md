# BASELINE — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

## Repository / worktree

- Base commit (master): `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
  (`AM-SPH-PREFLIGHT-1`, 2026-12-18), identical to the parent of previous
  `SIMULATION-OPTIMIZATION-RD-2` commit `ab4f3497`.
- Branch: `terralab/adaptive-time-cross-system-rd-1`; worktree:
  `C:/Users/Hasee/Desktop/projekt/Game-AdaptiveTimeRD1`.
- Sparse worktree (`git sparse-checkout set Game/docs/R&D`) — only docs/R&D
  material is checked out (~0.9 MB), no duplication of Content/Intermediate/Saved
  UE artifacts. Production `Game/Source/Game` is **not modified** in this session
  (`git diff --name-only edf378e7 -- Game/Source` empty; verified by package test).
- Previous RD-2 package (`C:/Users/Hasee/Desktop/projekt/Game-SimulationOptimizationRD2/.../SIMULATION-OPTIMIZATION-RD-2`,
  commit `ab4f3497`) was read, not copied or re-researched. Its verdicts are
  carried forward unchanged: C1+C2/C3 ADOPT_WITH_CONDITIONS (offline parity 19/19,
  14/14 mutants), UE/GPU NOT_RUN, independent review BLOCKED_REVIEW.

## Environment (measured this session)

- CPU: Intel Core i5-10200H @ 2.40 GHz, 4C/8T; RAM 31.83 GB; Windows 10 19045.
- GPU: RTX 3060 Laptop 6 GB class — **NOT_RUN** (no GPU/RHI/UE job).
- Compiler: clang 23.1.1 (`clang++`), C++17, flags
  `-std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra
  -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter`, single thread.
- Python 3.14.7 for aggregation and package self-check.
- `manifest.json` also records package file hashes; disk usage of the package is
  in the final report (under 1 MB source/evidence + docs; no binary dumps).
- UE 5.8 installed on disk was not started; UBT/editor/GPU/monolith commands were
  not issued. No lease was requested.

## Read-only source pins (SHA-256, base `edf378e7`)

| File | SHA-256 |
|---|---|
| `Runes/RunePhysicsWorldSubsystem.cpp` | `e1c2fa2e11b4d1b285690ee92ce5c15bd7505d1ea83bf47b2463eda66795fbf9` |
| `Runes/RunePhysicsTypes.h` | `09fb6d85ae4ae5d54a8bfa1ffdd9633c534517aaa3259dee1e0cb48e82f72044` |
| `Runes/RunePhysicsStepTime.h` | `680987302768d4235c3368d625986ce3f3cc5deb4ea1a1528c3916acb601e53d` |
| `World/GameTimeSubsystem.cpp` | `6b3c218a61cf71948092b14ecdb051ac2e2132d7a1438b7f36825af0c6ae0a35` |
| `World/SimLoadGovernor.cpp` | `55f96117a787a307c149ab517b6e668f85bc8ff3c2b7a699ce84737ce5930206` |
| `World/SimLoadShard.cpp` | `acbc695e77c1d23f647eb6e1e58ecffd5afb8275f8667c221af3892214d3db8a` |
| `Materials/ThermalPropagationSubsystem.cpp` | `bc84f4235736873966599d551901d6d496a10bd5013e407b0a650ce2d31b3c0b` |
| `Materials/MaterialContactReactions.cpp` | `6431ecc2b6c2d33370141caf1d9bffe91b674a95a6302f7c409799a8c680a038` |
| `World/ZoneDisk.cpp` | `4f875e46c8e75e5d7c73a1dd24d7db7c1e7a34296add1a753755a74cd178de15` |
| `World/ZoneSaveGame.h` | `86446086ff85e681ec2df5059023c0515479f541263e2ffc50f6b57dc872af24` |
| `World/ZoneStateSubsystem.h` | `ac8178ca056c1f148f2ad53816ef28b9c9d7bcebfdb4be749a73e9fcc1169a8e` |
| `Runes/WaterSphCore.cpp` | `61b66e5811eb150ad9343e66ac6779d6b203802843ab8de149598c4e61196cec` |
| `Runes/RuneShallowWaterSubsystem.cpp` | `3d7ae481fb0d0e9419b50f10a9b5c813686e4850779832ae1e50b6e242814cc1` |
| `Runes/RunePhysicsComponent.cpp` | `ff8ef2118e64a767551dbe1aa6f6d6c785fe94c6af1a2db81a2d013b379752e0` |
| `Terrain/StTerrainLakeContact.cpp` | `9f77b8542cb2c19531f58c7c7e2494ae8b851f909fccb762ddf34f7c0b703c27` |

Previous worktrees/packages were read-only sources of prior RD evidence (paths
cited in `ALGORITHM-MATRIX.md` and `CROSS-SYSTEM-PROFILE.md`).

## Commands / reproducibility

From package directory
`Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/`:

```
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math ^
  -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter ^
  tools/adaptive_bench.cpp -o tools/bin/adaptive_bench.exe -lpsapi

clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math ^
  -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter ^
  tools/adaptive_mutations.cpp -o tools/bin/adaptive_mutations.exe

tools\bin\adaptive_bench.exe | Set-Content -Encoding ascii evidence/bench-raw.ndjson
tools\bin\adaptive_mutations.exe | Set-Content -Encoding ascii evidence/mutations-raw.ndjson
python tools/analyze_bench.py > evidence/analysis-summary.json
python tools/make_manifest.py
python tests/test_package.py
```

PowerShell `^` is cmd-style; use backtick line continuation in PowerShell or run
each command on one line (see `REPRODUCE.md`). Expected: 46 result rows + meta;
mutation summary 18/18 detected + 10 controls pass; `tests/test_package.py`
prints `RESULT: PASS`.

## Prototype scope and method

- **All models are offline synthetic/surrogate** implemented in standalone C++17
  under `tools/`:
  - `grid_stepper.hpp`: 1-D synchronous multirate conservative face scheduler
    (integer step multipliers 1/2/4, sleeping level 0, cross-level pending
    conservative deltas, exact pending on wake; deterministic face/cell order).
  - `thermal_model.hpp`: explicit finite-volume heat + enthalpy phase
    (`Tm=273.15`, `Latent=350016 J/kg`, `CpSolid=2090`, `CpLiquid=4217`; surrogate
    for contact conduction/enthalpy; not UE/Chaos).
  - `wave_model.hpp`: periodic 1-D linear acoustics with first-order Rusanov flux
    (surrogate for WaterSph motion/CFL/wake; linear invariants conserved
    identically, quadratic energy dissipative and reported).
  - `reaction_model.hpp`: conservative advection-diffusion + exact exponential
    first-order `A->B`, immobile product `B`, reaction enthalpy ledger.
  - `event_queue.hpp`: bounded deterministic queue with priority classes, aging,
    exact due ticks, additive coalescing, backpressure/extended ledgers.
  - `remote_store.hpp`: versioned/checksummed GridSnapshot, Active/Remote
    serialize/restore/migration surrogate (WMS/ZoneSaveGame pattern).
  - `controllers.hpp`: hysteresis activity controllers for thermal gradient,
    wave pressure activity, reaction global change; power-of-two levels; calm
    hold/min dwell; physical wake only through pending flux or external event.
- Measurement protocol: `steady_clock` around total run, kernel `AdvanceTick`
  calls, controller calls, event queue processing, and snapshot serialization;
  global `operator new` counters; process peak working set via
  `GetProcessMemoryInfo`; per scenario samples 3–15 (recorded in results), no CPU
  pinning; no perf-counter/thermal telemetry. Accuracy metrics are deterministic
  across repeated samples; timing uses median/p95/p99/min/max/spread.
- Acceptance thresholds were frozen in `ACCEPTANCE.md` before final evidence;
  two design-time amendments (A5 quadratic energy for dissipative Rusanov, A6
  explicit-dt accuracy) are recorded in that file with reasons and a rerun of
  the baseline after amendment. Negative results are kept verbatim.

## Golden / baseline sanity

- E2 fixed-fine vs 4x finer reference max error 1.71e-4 K, analytic cosine max
  error 5.32e-4 K; E4 phase cycle peak liquid 0.429 kg and final liquid 0
  (genuine melt/freeze) with conservation 5.3e-16; E5 reaction stoichiometry
  residual 2.8e-16 and heat ledger 5.6e-16; E3/E6 linear invariants ~1e-16.
- Extracted baseline CPU timings are consistent in scale with prior RD-2/UE
  evidence (e.g., E8 queue operations; E2/E3/E5 N=64–128 microsecond-scale
  kernels), but are **not** UE timings and not a production FPS claim.

## Status

CPU RD: **PASS** with recorded negative sub-results (E3 quadratic-energy drift
bound FAIL; E2 adaptive controller not a gain at N=64; E10 churn no-fallback
slower). UE integration: **NOT_RUN**. GPU/RHI: **NOT_RUN**. Production readiness:
**PARTIAL** (offline handoff only). Independent review: **BLOCKED_REVIEW**.
