# CODEX-HANDOFF — SPH-HYDRODYNAMIC-CORRECTION-RD-2

Status: **OFFLINE CPU-ONLY CANDIDATE ASSESSMENT COMPLETE**, independent review
`REVIEW_PENDING`, production SPH stepping `OFF`, production integration not performed,
no merge/push. Old RD-1 package/evidence untouched; foreign worktrees untouched.

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SPH-HYDRODYNAMIC-CORRECTION-RD-2`
- Branch: `terralab/sph-hydrodynamic-correction-rd-2`
- Base: RD-1 final `1d30178d4d621edb0cf54ff137e4eed317d905ba`
- Package: `Game/docs/SPH-HYDRODYNAMIC-CORRECTION-RD-2/`
- Only this package directory added; production Source/Config/Content diff empty.
- Exact package commit candidate SHA is in `manifest.json` (`package_commit_candidate`)
  and `evidence/final-head.txt`; final docs-only evidence commit HEAD is reported in the
  final message. Exact output SHA-256 / git blob hashes and source pins in `manifest.json`.

## Baseline reproduction (A)
`evidence/rd1-repro/` (isolated read-only copy): RD-1 tests 18/18, mutations 9/9;
B2 vmax 11.4513288987 cm/s, bottom p err 87.5513%; B4 front 0.0290869254 vs
0.1188545329 m (75.5273%); B3 finest SWE L1 0.237149%. Matches RD-1 exactly.

## What changed in candidate (PROPOSED_ADAPTER, offline only)
`aw2/sph2.py` + `aw2/init.py` + `aw2/oracles2.py`:
cubic B-spline h=dx (support 2h), Tait B=45000 Pa (weak-compressibility rule),
no-tension P>=0, standard symmetric variational force, Monaghan alpha=0.05 with
corrected dimensional scale/ledger, local per-substep CFL (h=dx, ratio audit <=1),
mirror ghost boundary with hydrostatic pressure extrapolation, complete periodic
images + KD-tree unique pairs (verified vs brute force), hydrostatic-consistent
vertical spacing initializer, symplectic Euler; diagnostics/ablation options for
Poly6, B sweep, alpha sweep, ghost fixed/mirror/off, R0 force, Euler/Verlet, FP32/f64.
Production `WaterSphCore.*` not modified.

## Statuses (details REPORT.md / evidence/exp2.json / diagnostics.json / tests2.json)
- Gate A: PASS_SCOPED (read-only source audit + exact baseline reproduction).
- Gate C diagnostics: mostly PASS_SCOPED; **first-moment gradient consistency 3.47% >
  1e-2 -> PARTIAL** (diagnostic only). Neighbor pair set exact, wall ledger 1.4e-16.
- Gate H hydrostatic: N12 **PASS_SCOPED** (interior rel L1 4.81%, slope 1.93%,
  vmax 0.237 cm/s), N16 **PASS_SCOPED** (3.44%, 1.88%, 0.431), N8 holdout **FAIL**
  (8.09% >5%); Gate H **PARTIAL**. Old uniform zero-pressure 3x3x3 fixture candidate
  vmax 57.9 cm/s / 102004 wall-safety -> requires hydrostatic initialization/relaxation
  (OPEN-BLOCKERS `OLD-BATH-UNRELAXED`; baseline FAIL preserved).
- Gate D dam break: L1 81.1/22.3/16.6% dx=4/2/1 monotone; material front err
  9.6/7.4/5.6% (all <=10% PASS); dry-edge errors reported separately; mass drift 0,
  no leak, CFL max<=1; **finest L1 16.6% >10% and holdout L1 23.7% >15% -> Gate D
  PARTIAL**; dt sweep L1 0.2227 all three (saturation <=0.5%). dx=0.5cm NOT_RUN.
- Gate W wave reflection: L1 vs SWE 1.006, wall depth 0.0067 vs 0.0597 m, reflection
  not observed, wall_safety 6004 -> **PARTIAL/FAIL** (`WALL-IMPACT-BOUNDARY`).
- Gate O: obstacle **PASS_SCOPED** (mass 0, penetration 0.74um, delay 100%),
  thin wall swept 0 tunnels vs naive 3 **PASS_SCOPED**.
- Gate C contact: C1/C2/C4 closures 0, static Archimedes 0 **PASS_SCOPED**;
  full floating SPH body **NOT_RUN** (no scripted push substitute).
- Gate L long run: mass drift 0, count 60, no leak/finite, wall_safety 18744 ->
  **PARTIAL** (boundary-clamp limitation flagged).
- Gate E: FP32/f64 **PASS_SCOPED** (p diff 9.53e-5, dam L1 diff 3.96e-8, front diff
  1.4e-6); moving-wave SPH<->SWE<->REST **PASS_SCOPED** (mass/H/Px ~1e-16, x-COM
  0.00099m <=0.01, lost y/z -0.071043 recorded == actual, reconstructed y/z = 0 not
  recovered, REST moving refused, reload mass/H delta 0).
- Gate F: tests **18/18**, real mutations **9/9** detected (3 repeats); CPU benchmarks
  in BENCHMARKS.csv show candidate Python prototype slower than RD-1 baseline
  (p50 N=64/216/512: 15.29/42.46/116.16 ms vs 1.92/18.91/98.40 ms; RAM peak lower
  0.21/0.81/2.08 MB vs 0.38/4.18/23.39 MB) — no GPU/FPS claim.
- UE/UBT/RHI/GPU/Monolith **NOT_RUN**; WGS water shape **BLOCKED**; WMS native
  **NOT_RUN**; SMS ice load **BLOCKED**; PROPERTY_SOURCE_SPLIT open; independent review
  **REVIEW_PENDING**.

## Decisions/next steps for owner
1. Approve or reject the physics candidate bundle (cubic, B=45000, no-tension,
   standard force, Monaghan alpha=.05, local CFL, ghost boundary, hydrostatic init)
   and provide exclusive UE slot + fresh independent review; production stepping stays
   OFF until then.
2. Fund next focused gates: boundary-particle wall model for wave reflection/long run;
   dx=0.5cm or MLS/free-surface correction to meet dam-break L1<=10%; floating-body
   buoyancy test; first-moment MLS correction; property authority fix (CSV line 3400).
3. Keep WGS/WMS/SMS blockers separate; do not let them block independent gates.

## Files
REPORT.md, SPEC.md, SPEC-CHANGES.md, SOURCE-AUDIT-RD2.md, DIAGNOSTIC-MATRIX.csv,
CONVERGENCE.csv, BENCHMARKS.csv, OPEN-BLOCKERS.json, REPRODUCE.md, manifest.json,
evidence/ (rd1-repro, diagnostics.json, exp2.json, e-adapt-fp32.json, tests2.json,
g-mutations.json, benchmarks-raw.json, logs), tools/ (aw2 + runners + repro + manifest).
Rollback: delete this package directory; production untouched. Never merge/push without
owner acceptance.
