# INTEGRATION-HANDOFF — SPARSE-FIELD-FINAL-RD-1 (package-specific)

## Status and boundary

Base `edf378e7f6949f5e3a51b5ea863ffaf34461367d`; branch
`terralab/sparse-field-final-rd-1`; package `Game/docs/R&D/SPARSE-FIELD-FINAL-RD-1/`.
Production `Game/Source/Game` is **untouched**; UE/UBT/RHI/GPU **NOT_RUN**;
independent review **BLOCKED_REVIEW**. Prototypes are offline
`SYNTHETIC_REFERENCE`; not production baseline or TerraLab runtime.

## Sparse field candidate (prototype only; no production seam yet)

- Reference: `tools/sparse2d.hpp` (`SparseField2D`) and `tools/sparse_snapshot.hpp`
  (`SparseSnapshot`, `ApplySnapshot`), experiments `tools/exp_sparse.hpp`,
  `tools/exp_time_adverse.hpp`.
- Production candidate targets (if a future owner-approved field target exists):
  **none on master**. Existing room sparse voxel `Runes/RuneRoomSparseVoxel.*`
  is geometry/fracture budget code — do not retrofit it with this field solver.
  Existing `Runes/FieldResolution.*` is coverage math with zero non-test callers;
  `Runes/RuneFieldChaos.*` is a force callback on point `FFieldState` — neither
  is a general grid solver. Do not invent magic equations or change 44-rune canon.
- Conditions from evidence: use sparse tiled blocks only in low-fill regime
  (measured gain at 4/64 blocks: 3.50 vs16.07 B/cell and 2.97x kernel time;
  crossover runtime >6.25%..25% fill; full fill 0.197x dense); retain dense
  fallback and block memory cap (MaxBlocks rejection tested: 8 rejects, active4);
  block/memory budgets must be declared; no global manager.
- Verification if ever integrated: bitwise/numerical sparse-vs-dense equivalence
  for same operator/BC/source, conservation <=1e-10, halo boundary mutation
  tests, memory cap, dense fallback overhead <=10%, deterministic order; full UE
  test run + profile required.
- Rollback: remove prototype/policy; production unaffected. Feature flag if any:
  default-off per subsystem, never global manager.

## Adaptive resolution candidate

- Reference: `tools/adaptive1d.hpp` `Adaptive1D`; E5/E11.
- Target production: none (no production AMR mesh). Conditions: conservative
  restriction/prolongation verified (constant exact0, conservation<=3.5e-16),
  positivity preserved, nonconservative coarsen mutation killed; but adaptive
  prototype is **slower** than fixed fine (E5 0.723 vs0.174 ms; E11 1.366 ms)
  and nonlinear averaging closure diagnostic 0.1166 must not be bypassed.
- Verdict: **DEFER** speed/production; no production code.

## Elliptic solver candidate

- Reference: `tools/elliptic.hpp` `Op2D`, `SolveCG`, `SolveJacobi`, `MG2D`;
  E6/E7; `tools/exp_elliptic.hpp`.
- Target production: none on master. Conditions: CG only on SPD (guard rejects
  non-SPD), residual AND solution error checked (E6 order 1.974, residual
  <=1e-10, solution error 3.4e-4 at N=63), harmonic variable-k coefficient,
  pure Neumann compatible RHS/constant nullspace, incompatible RHS rejected.
  MGPCG reduces iterations 15->8 (-47%) but is slower in wall time (1.67 vs0.94
  ms) at this size; MG standalone slower (2.28 ms); Jacobi 5735 iter/117 ms.
- Verdict: **DEFER** production (no target); keep CG/error reference for any
  future elliptic field. Do not claim multigrid universal speedup.

## Time/snapshot bridge (C5)

- Reference: `tools/sparse_snapshot.hpp` + `tools/event_queue.hpp` (RD-1
  provenance `1ea59078`); E9/E12. Snapshot includes tick, time remainder,
  pending flux, event tail, version/generation/checksum; missing pending/event
  tail/remainder or stale generation is rejected (statuses tested); E9 valid
  replay parity true, wake1/event processed1, 4548 B. E12 offline combined
  snapshot 33916 B, conservation1.85e-14, positivity5.04e-13, error vs dense0,
  25 events processed, budget 92160/300000 updates.
- Conditions/limitations: pending event Items/NextSeq serialized; processed
  event history/OrderHash not serialized; production WMS/ZoneDisk event-tail
  contract not implemented. Do not use E3 wave energy-FAIL modes or E2 adaptive
  failing mode from RD-1; use only passed time contracts (exact remainder,
  passed multirate/sleep modes with fallback).
- Integration belongs to Codex step 3 only after a real production event/snapshot
  target; no new central manager.

## Explicitly NOT to integrate from this package

- No new global field manager, no new solver subsystem, no OpenVDB/NanoVDB/
  PETSc/HYPRE dependency, no GPU/RHI residency code (NOT_RUN; estimates only).
- No production SPH stepping/CFL/EOS/REST changes; no SMS surrogate as fracture;
  no changes to 44-rune canon/field equations; no existing test weakening.
- No automatic production fallback without memory/occupancy policy and profile.

## Exact acceptance commands

```
tools\bin\sparse_bench.exe | Set-Content -Encoding ascii evidence/bench-raw.ndjson
tools\bin\sparse_mutations.exe | Set-Content -Encoding ascii evidence/mutations-raw.ndjson
python tools\analyze_bench.py | Set-Content -Encoding ascii evidence/analysis-summary.json
python tools\make_mutation_doc.py
python tools\make_manifest.py
python tests\test_package.py
```
Expected: 58 results, 20/20 mutants, 18/18 controls, acceptance S1-S12 PASS
(each with recorded caveats), self-check PASS.
