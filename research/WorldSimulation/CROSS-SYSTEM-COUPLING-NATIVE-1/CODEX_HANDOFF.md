# CODEX_HANDOFF — CROSS-SYSTEM-COUPLING-NATIVE-1

## Baseline and candidate
- Frozen baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae`
  (`codex/central-integration-1`), `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
  is a verified ancestor.
- Task branch: `terralab/cross-system-coupling-native-1` (new worktree
  `Game-CrossSystemCouplingNative-1`).
- Candidate inputs (16) and full SHAs: `INPUT_LOCK.json`. No candidate branch
  was merged, pushed, compiled or imported wholesale.
- No native build/test/UE/GPU/runtime result exists: BUILD=NOT_RUN,
  TEST_EXECUTION_CPP=NOT_RUN, UE_NOT_RUN, GPU_NOT_MEASURED, RUNTIME_NOT_RUN,
  PRODUCTION_ACCEPTANCE=false, INDEPENDENT_REVIEW_PENDING=true. OVERALL=PARTIAL.

## Dependency DAG / patch order (details in INTEGRATION_DAG.json)
1. common types/units (`CrossSystemTypes.h` D1). Feature flag: none, default OFF.
2. ledger/ownership (`CrossSystemLedger.h` D3, `CrossSystemTransaction.h` D2).
   Flag suggestion `CrossSystem.Ledger.ObserveOnly`.
3. field/clock (`CrossSystemFields.h` D5, `CrossSystemClock.h` D4). Policy
   A/B unaccepted -> OWNER_DECISION_REQUIRED; keep OFF.
4. isolated adapters D6–D12 (`CrossSystemAdapters.h/.cpp`). Flags
   `CrossSystem.Adapter.*=OFF`.
5. scoped UE automation tests (`CrossSystemNativeTests.cpp` skeleton -> real
   automation test file). Exact test names from `src/cpp/CrossSystemNativeTests.cpp`
   comment (`Game.CrossSystem.Native.*`). No wildcard.
6. WMS providers test-only first (copper provider unchanged).
7. ARS observe + SAR advisory only; no actuator.
8. real GPU/RHI adapter (RD3 HLSL stays separate; no HLSL added here).
9. TerraLab scene last.

Cycles are resolved via DTO/snapshot/proposal-commit boundaries. Minimal compile
units: header-only D1/D3/D2/D4/D5 + `CrossSystemAdapters.cpp` + future tests.

## File ownership
Only files under `Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-1/` are authored here.
Production `Source`, `Config`, `Content`, `Build.cs`, `Tools` and other docs
packages are untouched. See `FILE_OWNERSHIP.md`.

## Compile/test matrix (to execute, NOT done here)
- Build: `GameEditor` via project tooling (not run here; do not run UBT in this
  task). C++ standard C++17; standard library only in `src/cpp`.
- Static watch items: unity-build collisions (use `CrossSystem*` prefix, no
  file-level `using namespace`), `EFailure`/`EResult` name collisions
  (qualified namespace `CrossSystemCoupling`), no UE headers in DTOs, explicit
  cm/float conversion once.
- UE automation tests to create/wire later:
  `Game.CrossSystem.Native.D1UnitsTypes`, `D2TransactionRollback`,
  `D3LedgerBuckets`, `D4ClockPolicies`, `D5FieldGeneration`,
  `D6ContactFractureSplit`, `D7WaterTransferLedger`, `D8CraftingHistory`,
  `D9JouleOnce`, `D10PortalTopology`, `D11WorldSimHandoff`,
  `D12ArsBudgetObserveOnly`.
- Python replay (done):
  `python -B scripts/run_all.py` -> 16/16 PASS;
  `python -B scripts/run_mutations.py` -> 16/16 killed;
  `python -B scripts/verify_manifest.py` -> VERIFY OK.

## Acceptance criteria
- C++ compiles in isolated compile unit without touching production call sites;
  all D1–D12 adapters default-OFF and behavior matches `SPEC.json` tolerances.
- No threshold weakened; manifest verifier passes hard; first raw evidence kept.
- Feature flags/rollback per step: see `INTEGRATION_DAG.json` and
  `ADAPTER_MATRIX.json`; each step has its own rollback.
- Production gates: `PRODUCTION_ACCEPTANCE=false` until build, tests, UE/PIE,
  GPU/RHI and owner decisions pass separately.

## Known blockers / owner decisions
See `OPEN_BLOCKERS.json`. Key: E3/E06 objectivity, HIGH04 dynamic PD ledger,
nonconvex/volume topology NOT_READY, water S1 vmax/surface/cohesion, mixed
resolution, tilted hydrostatic, projection loss, C8 real coupling,
WATER_PROFILE_OPEN, WMS copper-only + missing structural/water providers,
SAR/SPF mismatch, ARS native/lease, WGS production, EM B-H/PIC/MHD/FDTD
deferred, S06 monopole p95 FAIL, local-clock/portal policy
OWNER_DECISION_REQUIRED, 273.15/373.15 K is proposal not migration, all
native build/test/GPU/runtime NOT_RUN.

## Conflicts not resolvable source-only
- Clock/portal physical policy and energy/impulse transform for non-isometric
  portals (mathematical/physics choice).
- Single active water solver selection and WATER_PROFILE_OPEN ratification.
- Material EM/biological properties missing for catalog (5286 rows): must stay
  UNKNOWN/fail closed until data provenance exists.
- E3/E06 mesh objectivity / HIGH04 PD ledger need research/CI validation, not a
  source-only patch; S06 accuracy needs a new candidate and measurement.
- WMS structural/water provider scope and ARS native/lease acquisition.
- GPU/RHI layout/barriers/readback/FPS require real editor/GPU execution.
No fabricated results: none of the above is claimed done.

## Rollback
- Whole package: delete `Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-1/` (new files
  only) or revert this branch's commits; no production file touched.
- Per integration step: disable/remove that step's compile unit/flag; baseline
  R3 stays unchanged (production SPH stepping OFF, 2 km PolygonGameMode and rune
  44 pipeline untouched).
