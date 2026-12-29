# BASELINE — SPARSE-FIELD-FINAL-RD-1

## Repository state

- Base/master at session: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
  (`AM-SPH-PREFLIGHT-1`, 2026-12-18).
- Branch: `terralab/sparse-field-final-rd-1`; sparse worktree:
  `C:/Users/Hasee/Desktop/projekt/Game-SparseFieldFinalRD1`
  (`git sparse-checkout set Game/docs/R&D`; no Content/DerivedDataCache/
  Intermediate/Binaries/UE artifacts copied).
- Production `Game/Source/Game` is **unchanged**: `git diff --name-only edf378e7
  -- Game/Source` is empty; package test checks this.
- Disk free before: 44.55 GB (44,547,129,344 bytes). Final disk/package/worktree
  sizes are recorded in manifest and final report; package budget <=20 MB
  (measured ~1.1 MB, no large binary dumps beyond two small harness executables).
- Pre-existing worktrees/untracked files in other directories untouched; no
  merge/push/object deletion.

## Prior package provenance (read-only, not merged)

| Package | Worktree / commit observed |
|---|---|
| SIMULATION-OPTIMIZATION-RD-2 | `Game-SimulationOptimizationRD2` `ab4f3497` (base `edf378e7`); C1+C2/C3, 19 parity, 14 mutants, dense negative |
| ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 | `Game-AdaptiveTimeRD1` `1ea59078e705505bae039c16026f05a441c04bf0`; multirate/remainder/queue/snapshot; E3 energy FAIL, E2 adaptive FAIL, E10 churn fallback, E9 SURROGATE_NOT_SMS |
| MatterInteraction RD-1 | `Game-MatterInteraction-RD-1` `becf3ed7` (`terralab/matter-interaction-rd-1`) |
| WorldSimulation RD-1 | `Game-WorldSimulation-RD1` `f774594c` (`terralab/world-simulation-rd-1`) |
| Structural Matter RD-1 / RD-2 / Reference / Remediation | `f9d4885e` / `cd4ef790` / `61db3d35` / `0313e4eb` |
| ARS-02 / WMS-01C-R2 / WGS | `f7a0f533` / `d46865db` / `4da50c0d` (RD-only, not linked) |
| Water RD-3 / SPH adaptive RD-1 | `b51c5ea7` / `1d30178d` (offline prototypes) |
| SAR / SPF | `SangiusAdaptiveRuntime` `20b3162`; `SangiusPhysicsFramework` `f57118e` (read-only) |

## Environment

- Intel Core i5-10200H @2.40 GHz, 4C/8T; 31.83 GB RAM; Windows 10 19045.
- GPU: RTX 3060 Laptop 6 GB — **NOT_RUN**; no GPU/RHI/UE/UBT/editor/monolith
  invocation; no exclusive lease requested.
- clang++ 23.1.1 (`C:/Program Files/LLVM/bin/clang++.exe`), flags
  `-std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra
  -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter`.
- Python 3.14.7 for aggregation and self-check.

## Reproducible commands

From package directory `Game/docs/R&D/SPARSE-FIELD-FINAL-RD-1/`:

```
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter tools/sparse_bench.cpp -o tools/bin/sparse_bench.exe -lpsapi
clang++ -std=c++17 -march=native -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter tools/sparse_mutations.cpp -o tools/bin/sparse_mutations.exe
$lines = & tools/bin/sparse_bench.exe
$lines | Set-Content -Encoding ascii evidence/bench-raw.ndjson
$mlines = & tools/bin/sparse_mutations.exe
$mlines | Set-Content -Encoding ascii evidence/mutations-raw.ndjson
python tools/analyze_bench.py | Set-Content -Encoding ascii evidence/analysis-summary.json
python tools/make_mutation_doc.py
python tools/make_manifest.py
python tests/test_package.py
```

Expected: 58 result rows + meta; 20/20 mutants detected; 18/18 controls pass;
acceptance S1–S12 PASS (with recorded negative/time caveats); self-check PASS.
Smoke filter: `tools/bin/sparse_bench.exe E6` (E1..E12; E5/E11 share emitter).

## Prototype scope

`tools/sparse2d.hpp` (2-D sparse tiled FV heat/enthalpy-phase/chemical scalar +
dense SoA), `tools/adaptive1d.hpp` (1-D 2:1 conservative adaptive refinement),
`tools/elliptic.hpp` (matrix-free SPD operator, Jacobi/CG/MG/MGPCG),
`tools/sparse_snapshot.hpp` (version/checksum/generation snapshot with pending
flux, remainder, event tail), `tools/common.hpp`/`event_queue.hpp` (provenance
RD-1 `1ea59078`, with header comments), `tools/exp_*.hpp` experiment drivers,
`tools/report.hpp`/`exp_common.hpp` (timing/allocation aggregation).
All measurements are offline CPU `SYNTHETIC_REFERENCE`, not UE/TerraLab FPS;
VRAM/GPU are NOT_RUN and byte budgets are estimates only.

## Sanity anchors

- E6 manufactured Poisson: order estimate 1.974; CG residual <=1e-10 and
  solution error checked separately (`err_N63 = 3.40e-4`, exact convergence);
  false-residual mutation is detected even when solver reports converged.
- Closed conservation max relative error across tested thermal/phase/chemical/
  queue/snapshot scenarios: `1.85e-14`; flux pair residual `0`.
- E5 constant field exact error `0`; E5 mass conservation `3.46e-16`; E11
  conservation `0`, final L2 `4.44e-3`.
- Sparse-vs-dense same-operator equivalence E2/E3/E4/E8/E12: max error `0`
  (within deterministic double operation order; no tolerance relaxation).
- Mutation summary: 20/20 detected, 18/18 controls pass.
- Peak process working set recorded in `BENCHMARKS.json.meta` (~6 MB offline).
