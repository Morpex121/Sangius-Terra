# CODEX HANDOFF — MASTER-INDEPENDENT-AUDIT-1

Status: `BLOCKED_REVIEW`, `BUILD=NOT_RUN`, `CPP_TEST=NOT_RUN`, `UE=NOT_RUN`,
`RUNTIME=NOT_RUN`, `GPU=NOT_MEASURED`, `PRODUCTION_ACCEPTANCE=false`.
This handoff does NOT authorize merge, production activation, lifting default-OFF,
or changing production/config/assets. All checked candidates are read-only.

## 1. What DeepSeek can still fix without compilation (CPU-only follow-up)

1. Remediation aggregator: fail-closed aggregation of checks + mutations + per-row
   verdicts; non-zero exit on any survivor/FAIL; remove hardcoded
   `killed=True` literals (`remediation_lib.py:495-496`) and literal `True` checks
   (`:375,381,574-577`); fix `crack_band_candidate` to honor its mutation argument;
   regenerate raw and manifest; keep summary `PARTIAL`, not `PASS`.
2. R01: stop calling the changed coupon closure; keep original E3/E06 parameters
   (Gc=300000 J/m2, sigma0=30 MPa, A=0.15 m2, dx 0.04/0.025/0.02); build a
   non-circular stress-strain/work ledger with independent buckets, geometric
   ligament/through-crack; preserve FAIL_NO_THROUGH_CRACK.
3. R02: replace 1D linear-chain toy and HIGH05/06/07 tautologies with real
   independent oracles (real PD force/virial, explicit-BC thermal FEM, independent
   lattice enumeration/integration), include raw per-assert evidence, include row
   verdicts in pass; keep native HIGH04 ledger OPEN until ported/compiled.
4. R03: separate boundary-particle and Shepard variables, add consistency/
   conservation/pressure-gradient/tilted-hydrostatic tests on real solver; keep
   S1/S5 FAIL retained and C8 NOT_RUN; do not hardcode solver baseline literals as
   reproduction.
5. R04: correct evidence path (`MaterialProfile.h:290` MakeIceProfile, NOT
   `MaterialProfile.cpp:290`); document Ice/Water authority split; keep owner
   decision A/B/C unratified; independent MNA/Joule/charge oracles and executable
   mutations.
6. R05: rerun quadrupole candidate on original S06 workload + adversarial
   distributions with proper 95th percentile; include mutation in acceptance;
   distinguish Python timing from GPU/native performance; retain original FAIL
   until real rerun.
7. R07: implement stateful E17-E24 tests with real side effects and independent
   oracles; add executable mutations and report SURVIVED honestly (7 known
   survivors in `raw/e17_e24_mutations.json`); stop counting E17-E24 as 16
   independent scenarios (they duplicate S17-S24).
8. Manifest/evidence: split deterministic evidence from timing fields so exact
   replay is byte-stable; add symlink/path-traversal guard to verifier; use
   repo-relative provenance paths; regenerate strict LF-only manifests.

## 2. Native remediation order (source ports; still default OFF)

Use `NATIVE_REMEDIATION_GAP.json` as the per-finding scope. Suggested order:

1. **D1/D2/D3 types, transaction, ledger** in `CROSS-SYSTEM-COUPLING-NATIVE-2/src/cpp/CrossSystemTransaction.h`,
   `CrossSystemLedger.h`, `CrossSystemTypes.h`: verify `std::map<ObjectId,...>`
   ordering, epoch/idempotency, rollback exact hash, single energy commit, charge.
2. **Spacetime S06 candidate** (real quadrupole rerun, percentile, scaling) before
   any clock/portal policy integration; owner decision required for clock/portal.
3. **Water R03** only as test-only candidate (`WaterDfsphR3.h/.cpp`); keep SPH
   production stepping OFF until S1/mixed/C8 pass on real solver.
4. **Matter R04** after owner decision; unify MakeWaterProfile/MakeIceProfile and
   catalog, add versioned save migration, verify enthalpy/latent 1050048 J.
5. **SMS R01/R02**: keep source E3 FAIL preserved; port only test-only aligned
   crack-band/PD candidate; HIGH04 dynamic velocity-ledger kernel port; keep
   HIGH05 native FAIL visible; independent HIGH06/07 native tests.
6. **Character/World/Crafting/AM** static candidates: compile and run native tests;
   keep bStaminaResourcePresent=false and no Reaper special-case; verify LOD
   budget 350, WMS copper-only, SAR/SPF mismatch, ARS/GPU lease risks.
7. **Coupling D6-D12 adapters**: wire only behind default-OFF isolated package;
   no production callsites until all gates pass.

## 3. Compile-risk checklist (not compiled; verify in Codex)

- All `CrossSystem*.h/.cpp` and crafting/native headers: include self-containment
  (`<cstdint>`, `<vector>`, `<string>`, `<map>`, `<set>`, `<algorithm>`), namespace
  consistency `CrossSystemCoupling` / `SmsNative`, no implicit conversions or
  friend/static issues, no duplicate symbols under unity build.
- `CrossSystemNativeTests.cpp` contains only comment skeletons (no UE
  `IMPLEMENT_SIMPLE_AUTOMATION_TEST`); real test registration is missing.
- `CrossSystemAdapters.h` / `.cpp` use `FContactBodyInput::InvMass` vs mass fields
  and `std::map` keys; verify all callers set fields consistently; check ABI/layout
  for persisted/transfer DTOs (no pointers/transient GPU buffers serialized).
- Native SMS headers use UE types in tests (`Misc/AutomationTest.h`); check
  UHT/UCLASS not required for plain structs, and avoid Unity-build token clashes
  (`ESmsStatus`, `EStatus`, `FSms...`).
- Determinism: absence of `unordered_map`/`unordered_set` does not prove order;
  check container iteration, `std::random` usage in SMS, chrono/filesystem in
  WorldSim, platform-dependent path handling, float/double precision boundaries.
- Water profile/save migration and owner policy contracts are not compiled or
  ratified; treat as blocked, do not default to a silent value.

## 4. Required build/runtime gates (Codex only)

- Build `GameEditor` separately in a dedicated worktree (no merge to production);
  record `RESULT=0` log. Run exact automation tests for each native candidate and
  coupling skeleton names listed in `NATIVE_REMEDIATION_GAP.json`.
- Run real `S1`/mixed/C8 hydro tests, original `E3`/`E06`, `HIGH04-07`, `S06`
  original workload + adversarial, nonconvex/volume topology, water profile freeze/
  thaw/save-migration, EM Joule once/MNA/charge, clock/portal policy, WMS/ARS/GPU.
- Measure real GPU/RHI timing only with RHI enabled; Python timing is NOT
  performance evidence. `GPU_NOT_MEASURED` until then.
- Before any production activation: owner decisions (WATER_PROFILE_OPEN,
  clock/portal policy, unratified contracts), all OPEN blockers closed with raw
  evidence, default-OFF feature flags verified, rollback plan (delete package/step).
- Until all above pass: `PRODUCTION_ACCEPTANCE=false`; no merge/push/activation.
