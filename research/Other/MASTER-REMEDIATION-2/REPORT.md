# MASTER-REMEDIATION-2 — REPORT

## Identity / isolation

- Worktree: `C:\Users\Hasee\Desktop\projekt\Game-MasterRemediation-2`
  branch `terralab/master-remediation-2`, based on `7ad3a5fe5e89b9d212842d00f323a383c7770c35` (successor coupling-2).
- Frozen Stage-1 replay/manifest commit: `08dc70b3ba2fac03c5717e6821f84a831416a8d3`; final handoff commit
  reported by agent at end (include manifest + handoff docs).
- Native source-only successor worktree:
  `C:\Users\Hasee\Desktop\projekt\Game-CrossSystemCouplingNative-3`,
  branch `terralab/cross-system-coupling-native-3`, commit
  `936af04d38f6b6d16365742e57046db44d6715df` (5 owned package files, default OFF, NOT compiled).
- Immutable inputs: audit `66c54f00d8e12eae023ea9c7719d8ec8fca9283d`, remediation
  `7016de187604435bdc189cac953cd2180f09c3b6`, predecessor
  `ca49a8b7b7cafe372bc7dc6d412b109415dceff6`, native baseline
  `7abb51be6d543091abc9835c6a63f0f2b225ccae`, crafting RD1
  `84bee5b0e666a9d4793b08fbceccc934ec4dc1cc`, EM RD1
  `3e2d2f22dbdbec86256a8d70f9005b134cebf7ca`.
- Old packages/evidence/manifests not modified (Gate H `git diff` check); no
  production/config/assets edits; no UE/UBT/editor/C++ compile/GPU/cook/runtime;
  no merge/push; SPH stepping OFF; default OFF preserved.

## Gate verdicts

| Gate | Execution | Physical | Checks | Mutations | Failed checks |
|---|---|---|---|---|---|
| A | OK | PASS | 14 | 0 | - |
| B | OK | FAIL | 20 | 7 | B_E3_lattice_through_crack_criterion, B_E3_lattice_gf_criterion, B_E3_fem_through_crack_criterion, B_E3_fem_gf_criterion, B_HIGH05_affine_pass_criterion |
| C | OK | FAIL | 15 | 4 | C_tilted_gravity, C_projection_loss_ledger, C_C8_coupling_criterion |
| D | OK | OWNER_DECISION_REQUIRED | 16 | 3 | D_water_profile_ratified |
| E | OK | FAIL | 13 | 3 | E_S06_original_monopole_p95_le_1pct, E_S06_original_tree_slope_lt_1_5, E_quadrupole_adversarial_cube_criterion |
| F | OK | PASS | 11 | 15 | - |
| G | OK | NOT_RUN | 9 | 0 | G_build_cpp_test_ue_runtime_executed |
| H | OK | PASS | 9 | 0 | - |

Final aggregate `raw/deterministic/final_acceptance.json`: **overall FAIL**
(fail-closed exit 1), `harness_execution_status=PASS`, `physical_verdict=PARTIAL`,
`criteria_status=FAIL`, 27 criteria failures (mandatory retained FAILs/owner
decisions/NOT_RUN); `PRODUCTION_ACCEPTANCE=false`.

## Nine audit findings

| Finding | Sev | Verdict | Root cause / fix | Before | After |
|---|---|---|---|---|---|
| F-AUD-01 | CRITICAL | FIXED_SCOPED | old aggregator fail-open: surviving mutations/FAIL rows ignored, hardcoded killed/True | OVERALL PASS exit 0 with 0/2 crack mutants, quadrupole_off survived, PD rows FAIL | Gate A PASS; full aggregate exit 1 with 27 criteria failures, harness execution PASS, physical PARTIAL |
| F-AUD-02 | CRITICAL | PARTIAL | R01 substituted changed 1D coupon parameters/model and circular work ledger | E3 original FAIL (through_crack=false, Gf/Gc=0.683/0.767/0.812; FEM 0.546/0.387/0.334) | original FAIL retained honestly; no physical closure claimed |
| F-AUD-03 | CRITICAL | PARTIAL | R02 toy 1D PD with FAIL rows; HIGH05/06/07 tautologies; missing raw | raw PD rows verdict=FAIL; HIGH05/06/07 no raw evidence | HIGH04 CPU reference PASS; HIGH05 FAIL retained; native HIGH04 ledger OPEN |
| F-AUD-04 | HIGH | PARTIAL | R03 hardcoded values; Shepard no-op/confounded; literal True checks; S1/mixed unresolved | hardcoded FAIL + fake Shepard improvement | S1/mixed/C8/FAULT retained FAIL/NOT_RUN; Shepard/ledger checks pass CPU only |
| F-AUD-05 | MEDIUM | PARTIAL | R04 wrong path: MaterialProfile.cpp:290 does not exist; 334000 in h:290 MakeIceProfile; WATER_PROFILE_OPEN | misattributed 334000 fallback and owner conflict | evidence corrected; D physical OWNER_DECISION_REQUIRED; WATER_PROFILE_OPEN remains |
| F-AUD-06 | HIGH | PARTIAL | R05 synthetic cloud already <1% monopole, quadrupole_off survived, timing in canonical | synthetic monopole 0.923% and killed=false | original S06 FAIL retained; quadrupole passes original line cloud, fails cube octupole; timing telemetry only |
| F-AUD-07 | HIGH | PARTIAL | native remediation transfer absent; source-only cannot be compiled/accepted | R06 static only, no native transfer | one source-only native successor committed; BUILD/CPP_TEST/UE/RUNTIME NOT_RUN; GPU NOT_MEASURED |
| F-AUD-08 | HIGH | FIXED_SCOPED | E17-E24 duplicated S17-S24 toy checks; seven audit mutants survived | 7 SURVIVED audit mutants | Gate F PASS CPU; source-only C++ port in coupling-native-3 NOT compiled |
| F-AUD-09 | MEDIUM | FIXED_SCOPED | timing fields hashed in manifest; replay broke verify; symlink/path guard missing | timing-only replay diffs and post-replay verify fail | Gate H PASS; canonical bytes identical across two disposables; final manifest strict |

Detailed rows with original evidence, reproduction, patch, oracle, mutation and
exact SHA: `REMEDIATION_MATRIX.json`; native trace: `NATIVE_REMEDIATION_GAP.json`.

## Retained original FAILs / OPEN blockers

- **R-E3-E06** [FAIL_RETAINED_OPEN]: original E3 lattice/FEM FAIL retained: through_crack=false; Gf/Gc=0.683/0.767/0.812 (LAT), 0.546/0.387/0.334 (FEM)
- **R-HIGH04-NATIVE** [OPEN]: full RD-2 dynamic PD velocity-ledger kernel not ported; CPU reference 2D PD fixture passes only CPU
- **R-HIGH05** [FAIL_RETAINED]: native-derived state-based affine FAIL 14.68% preserved; criterion B_HIGH05_affine_pass_criterion false
- **R-WATER-S1** [FAIL_RETAINED_OPEN]: reproduced V0 0.1364, V2 0.0884 > 0.01 m/s; full DFSPH unresolved
- **R-WATER-MIXED** [FAIL_RETAINED_OPEN]: reproduced interface accel 611.608/191.1853 > 0.981 m/s2; M2 pressure/vmax criteria fail; projection loss criterion fail
- **R-C8** [NOT_RUN]: locked RD3 C8 floating body status NOT_RUN; no rigid coupling fixture pass
- **R-WATER-PROFILE** [OWNER_DECISION]: WATER_PROFILE_OPEN: catalog 273/373/350016 vs tests 273.15/373.15 and Ice 334000 at MaterialProfile.h:290
- **R-S06** [FAIL_RETAINED_OPEN]: original monopole p95 2.3879% >1%, tree slope >1.5; quadrupole CPU passes original cloud 0.99% but fails cube adversarial 4.69%; no GPU measurement
- **R-NATIVE-BUILD** [NOT_RUN]: BUILD/CPP_TEST/UE/RUNTIME NOT_RUN; coupling-native-3 source-only not compiled; other native transfers OPEN
- **R-GPU** [NOT_MEASURED]: GPU/RHI NOT_MEASURED; Python timing only telemetry
- **R-TOPOLOGY** [OPEN]: arbitrary nonconvex/volume topology not claimed verified; Gate F split is contract-level only
- **R-CLOCK-PORTAL** [OWNER_DECISION]: min vs symmetric mean policies tested separately as test-only; not ratified
- **R-EM-DEFERRED** [DEFERRED]: B-H/PIC/MHD/FDTD not expanded; UNKNOWN fail closed
- **R-WMS-ARS** [OPEN]: WMS copper-only, SAR/SPF mismatch, ARS/GPU lease not resolved in this round

## Reproduction / manifest

- `raw/deterministic/` canonical evidence (contains no timing keys; verified by
  Gate H recursive scan); `raw/telemetry/timings.json` timing telemetry with
  explicit non-deterministic provenance and excluded from manifest.
- Gate H: Stage-1 commit `08dc70b3ba2fac03c5717e6821f84a831416a8d3` extracted twice via `git archive` into
  disposable copies; `run_all.py` run twice; canonical `raw/deterministic` bytes
  identical; `verify_manifest.py` exit 0 before and after replay without checkout
  or reset; EOL mutation, tampered byte, missing file and extra canonical artifact
  all fail; old remediation/successor manifests unchanged.
- Manifest: raw SHA256 + git blob SHA1, LF-only, self-excluded, no fallback,
  telemetry explicitly excluded; final manifest verified after handoff docs.
- Commands: `python -B scripts/verify_manifest.py`, `scripts/run_all.py`,
  `scripts/finalize.py`, `scripts/run_gate_h.py --commit=08dc70b3ba2fac03c5717e6821f84a831416a8d3`.
- Original 16 packages were **not content-reaudited** this round; only lock/head/
  clean/manifest and specific locked inputs used by Gates B/C/E/F/G were verified.
  See `ACCEPTANCE_MATRIX.json`.

## Owner decisions required

1. `WATER_PROFILE_OPEN`: choose A/B/C with migration impact (Gate D options);
   production untouched.
2. Clock/portal policy: min vs symmetric mean / fictional laws / crossing
   semantics (Gate E tests policies separately, does not ratify).
3. Unratified structural/thermal/contract decisions recorded in OPEN_BLOCKERS.

Overall: **PARTIAL_BLOCKED** pending independent re-audit and Codex build/runtime
gates. This report does not authorize merge, production activation or lifting
default-OFF.
