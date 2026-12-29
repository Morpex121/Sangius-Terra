# CODEX HANDOFF — MASTER-REMEDIATION-2

Status: `PARTIAL_BLOCKED`; `BUILD=NOT_RUN`, `CPP_TEST=NOT_RUN`, `UE=NOT_RUN`,
`RUNTIME=NOT_RUN`, `GPU=NOT_MEASURED`, `PRODUCTION_ACCEPTANCE=false`.
No merge/push/activation/default-OFF lift.

## 1. What is already done / what DeepSeek can still do without building

Done (CPU Python only):
- Gate A fail-closed aggregator/registry with 11 negative controls and AST lint.
- Gate B independent E3/E06 + HIGH04-07 CPU reference; original FAILs retained.
- Gate C locked Water RD2/RD3 replay + Shepard/boundary separation + ledger.
- Gate D real profile/catalog/CSV evidence + independent oracles; owner options.
- Gate E original S06 replay + quadrupole/adversarial/direct oracle/policies.
- Gate F stateful E17-E24 + seven audit survivors closed; E01-E16 replay.
- Gate G trace + `Game-CrossSystemCouplingNative-3` source-only commit `936af04d38f6b6d16365742e57046db44d6715df`.
- Gate H deterministic/telemetry split, strict manifest, replay twice, controls.

Still possible without C++ build (only after independent review):
- fix any audit finding in Python reference; do not change frozen old packages;
- add further adversarial Gate B/E fixtures and independent oracles;
- prepare owner-decision migration tests (not apply);
- extend source-only native tests/contracts for confirmed fixes, never compile claim.

## 2. Native compile/runtime gates (Codex only)

1. Compile `Game-CrossSystemCouplingNative-3` package
   `Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2Contracts.h/.cpp`
   in isolated build; run source-only tests names in `PORT_MATRIX.json` /
   `NATIVE_REMEDIATION_GAP.json`; verify E17-E24 invariants in real C++ execution.
2. Verify compile-risk: standard C++17 self-contained includes (`<map>`, `<set>`,
   `<vector>`, `<string>`, `<sstream>`, `<iomanip>`, `<cmath>`, `<limits>`,
   `<algorithm>`, `<cstdint>`), no UE headers in coupling-3 package, no unity
   build symbol collisions, `FStateStore::Serialize/Restore` round-trip,
   overflow/NaN guards, deterministic `std::map` ordering, no ABI/persistence
   pointer leakage. Do not port Python assertions as C++ proof.
3. Native physical transfers remain OPEN with reasons in
   `NATIVE_REMEDIATION_GAP.json`: SMS E3/HIGH04/HIGH05 remain FAIL/OPEN; Water
   S1/mixed/C8 remain FAIL/OPEN; Matter WATER_PROFILE_OPEN owner decision;
   Spacetime CPU quadrupole original cloud only, cube adversarial FAIL; no
   native/GPU port until validated.
4. Required real gates: compile GameEditor in isolated worktree; run
   Game.SMS.Native.*, CharacterPhysics native, Matter native, WorldSim native,
   AM core, CraftNative, and coupling-3 E17-E24; real UE/PIE/RHI tests for
   water/S06/EM/topology; real GPU measurement separate from Python telemetry.
5. Owner decisions: WATER_PROFILE_OPEN A/B/C (with save migration), clock/portal
   policy (min vs symmetric mean), unratified contracts. No silent catalog/profile
   change; no production activation until all blockers closed and independent
   re-audit passes.

## 3. Blocked / default-OFF modules

All adapters/candidates default OFF; zero production callsites. Do not activate
SPH stepping, Spacetime GPU path, Matter profile migration, WMS/ARS/SAR/SAR-SPF
providers, or any native contract without the above gates. Rollback = remove
successor packages/steps only.
