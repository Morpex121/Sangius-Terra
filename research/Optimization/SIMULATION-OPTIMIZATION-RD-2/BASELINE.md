# BASELINE — SIMULATION-OPTIMIZATION-RD-2

## Repository state (verified 2026-12-26)

- Base commit (master): `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
  (`AM-SPH-PREFLIGHT-1: archive independent review verdict, resolve notes, freeze handoff manifest (docs-only)`, 2026-12-18).
- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SimulationOptimizationRD2`,
  branch `terralab/simulation-optimization-rd-2` (created from base HEAD; no merge/push).
- Production source tree `Game/Source/Game` is byte-identical to base `edf378e7`
  (zero production edits in this session). Only this package directory is added.
- Dirty state in the original main checkout (`Saved/Logs/MonolithCalls.jsonl`,
  `.orch/`, `.qwen/tmp/`, etc.) was left untouched.

## File pins (SHA-256 of base files read by the audit)

| File | SHA-256 |
|---|---|
| `Runes/WaterSphNeighbors.h` | `4e46bf8d3390a1768abc90bfa534fe68d1bc4b11e00a607212825f564d378a31` |
| `Runes/WaterSphCore.h` | `31bb089f5b531baaca9a9f69ed4c1ec5072ff1490a35b534ebb979ff40cb1513` |
| `Runes/WaterSphCore.cpp` | `61b66e5811eb150ad9343e66ac6779d6b203802843ab8de149598c4e61196cec` |
| `Runes/WaterSphCoarsen.cpp` | `0c58b9a935192ef6443d14f5c9a9fa38609f8a9bb323c331cbd97df15a40fca2` |
| `Runes/WaterSphNeighborCost.cpp` | `9013c05fb4ea88f65d8d9e603793299879b4eb83ccd7b310351c7e6f5ef9c478` |
| `Runes/WaterSphNeighborReference.cpp` | `c42d27e37879345df05877cdab70c07d86fdfbcc04f2ebd81ec5429437ae1c4a` |
| `Runes/WaterSphNeighborTests.cpp` | `61162cf56f429ffafecef1ae19b6451ffce11720983ee473e7fca8d6b5a84abd` |
| `World/SimLoadGovernor.h` | `cf0cdcf4d6fd36f1f98c42ab0cad76880527d1aa8a3e98efa92b3bbc48871c92` |
| `World/SimLoadGovernor.cpp` | `55f96117a787a307c149ab517b6e668f85bc8ff3c2b7a699ce84737ce5930206` |
| `World/SimLoadShard.cpp` | `acbc695e77c1d23f647eb6e1e58ecffd5afb8275f8667c221af3892214d3db8a` |
| `Runes/RunePhysicsWorldSubsystem.cpp` | `e1c2fa2e11b4d1b285690ee92ce5c15bd7505d1ea83bf47b2463eda66795fbf9` |
| `Materials/ThermalPropagationSubsystem.cpp` | `bc84f4235736873966599d551901d6d496a10bd5013e407b0a650ce2d31b3c0b` |
| `Runes/FieldResolution.cpp` | `4b711498ad16bd2a2b518423f28fc9d704eec06ae973470a9c1369f2d210bf6c` |
| `Runes/RuneFieldChaos.cpp` | `820996be44dd0def09123947f564be2f03c024beab045d7c605650d3424c3ab9` |
| `Runes/RuneRoomSparseFracture.cpp` | `c4ca68f199ff4a6bf1104c4cacfe96197e44d23fee4c3c128add4e63b6849451` |

## Environment

- CPU: Intel Core i5-10200H @ 2.40 GHz, 4 cores / 8 logical processors.
- RAM: 31.83 GB usable (33,373,556 KB).
- GPU: NVIDIA GeForce RTX 3060 Laptop GPU, 6 GB class — **NOT_RUN**
  (no GPU/RHI job, no UE/UBT run in this session).
- OS: Windows 10.0.19045 (per hardware evidence of prior offline harness); shell PowerShell.
- Compiler: clang 23.1.1 (`C:/Program Files/LLVM/bin/clang++.exe`), target
  x86_64-pc-windows-msvc; Python 3.14.7.
- UE 5.8 is installed (`C:/Program Files/Epic Games/UE_5.8`) but was **NOT_RUN**:
  no build/editor/monolith command was issued; no exclusive UE lease was used.

## What was measured

Offline C++17 extraction of the **production WaterSph neighbor algorithm** and the
two step passes that consume it (`ComputeDensityPressure`, `StepForces`, `Step`,
`CflSubstepCount`, boundary resolve), compiled stand-alone with:

```
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math \
  -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter \
  tools/sph_opt_bench.cpp -o tools/bin/sph_opt_bench.exe -lpsapi
clang++ -std=c++17 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra \
  -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter \
  tools/sph_mutations.cpp -o tools/bin/sph_mutations.exe
```

Baseline replica files: `tools/sph_baseline.hpp` (grid `Build/Row/PressureRow`,
`BaselineCore`), `tools/sph_math.hpp` (Poly6, Poly6GradW, Tait, FNV hash),
`tools/sph_scenarios.hpp`. Reference all-pairs `ReferenceDensity/ReferenceForces`
is ported from `WaterSphNeighborReference.cpp` (`WITH_DEV_AUTOMATION_TESTS` path).

Run:

```
tools/bin/sph_opt_bench.exe | Set-Content -Encoding ascii evidence/sph-opt-raw.ndjson
tools/bin/sph_mutations.exe | Set-Content -Encoding ascii evidence/sph-mutations-raw.ndjson
python tools/analyze_bench.py > evidence/analysis-summary.json
```

Outputs: `BENCHMARKS.json`, `BENCHMARKS.csv` (raw per-row medians, p95, max, min,
allocation counts, probe counters, parity flags, hashes), plus raw NDJSON in `evidence/`.

## Protocol and validity

- Static layouts reproduce `WaterSphNeighborCost.cpp::LayoutCost` layouts
  (uniform / cluster / variable / dense at N=128,512; uniform at N=2048,4096);
  each sample runs fresh `ComputeDensityPressure()` then `StepForces(1e-4)`.
- Dynamic scenarios use `Step(1/60)` with deterministic lattice + sin-profile
  velocities (no RNG): `kin_slow/kin_fast` use `StiffnessPa=0` to isolate
  kinematic drift/rebuild cost; `pressure_*` use production Tait `StiffnessPa=2000`
  and the documented pressure-expansion motion. Every frame is compared bitwise
  against the baseline (all fields in `FirstStateDiff` + `HashState()`).
- Warm-up: layout loop has one unmeasured warm-up run; dynamic samples have no
  dedicated warm-up and include process cache warmup in the first run. Sample counts
  are recorded in `BENCHMARKS.csv` (3–15). No CPU pinning / no perf counters.
- Timer: `std::chrono::steady_clock`; allocation counters: global `operator new`
  overrides (`calls`, `bytes`); peak process working set from `GetProcessMemoryInfo`.
- Short batch caveat: no thermal telemetry; ratios are the primary metric, absolute
  microseconds are host-load dependent. GPU/VRAM/RHI/UE are explicitly NOT_RUN.

## Golden sanity

`tools/bin/sph_opt_bench.exe` first runs the all-pairs reference check:
density fields bitwise equal and forces fields bitwise equal on a 64-particle
variable-radius scene (`BENCHMARKS.json.golden_brute_parity` both `true`).
The extracted baseline also produces N=512 uniform layout cost ~1.04 ms for the
density+forces pair and ~19.6 ms at N=4096, the same order as documented UE
`Game.Water.SphNeighbor.LayoutCost` numbers (`SPH-NEIGHBOR-2.csv`: 1.76 ms
uniform 512, 33.5 ms uniform 4096); this is a consistency check, not a claim of
byte-identical UE timings.

## Reproducibility status

- CPU RD: **PASS** (offline harness built and ran, golden parity true, 14/14 mutants).
- UE integration: **NOT_RUN** (no UBT/editor).
- GPU/RHI: **NOT_RUN**.
- Independent review: **BLOCKED_REVIEW** (no independent reviewer available in session).
