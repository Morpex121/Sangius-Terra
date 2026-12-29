# Gate D — AM ↔ SPF / WMS / ARS / SAR integration map

Run: `python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_d_pins.py --out Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence/gate-d-pins.json`
(exit 0, read-only). Machine-readable map: `DEPENDENCY-MAP.json`; pin/hash/property evidence:
`evidence/gate-d-pins.json` + `evidence/gate-d-pins-run.log`. No foreign repo or contract was edited;
missing adapter/stub is **NOT** compatibility PASS; local PASS is not independent acceptance.

## 1. Exact pins at audit (read-only; external heads may move)

| Direction | Repo/worktree | Pin | State |
|---|---|---|---|
| AM | Game master worktree | base `9058f15d`; this package docs commits | production stepping OFF; SPH-PRESSURE-SI-1 BLOCKED |
| SPF | `SangiusPhysicsFramework` | HEAD `d737d47a...`; SPH refs `9d61d19`, `09c25ba`, `b5b0c35`; SAR contract tag `spf-sar-contract-v2.1` -> `4333410...` | working tree dirty by foreign agent (104 paths); only `git show HEAD:` used; no runtime link |
| SAR | `SangiusAdaptiveRuntime` | HEAD `20b3162ca1ce...` (`main`, clean) | `SAR_REMEDIATION_VERIFIED_LOCAL`; `SAR_SCHEMA_MATCH=false`; `runtime_integration=false`; `actuator_grant=NONE_IN_THIS_GATE`; `automatic_actuator=false` |
| WMS | `Game-WMS-01C-R2` | worktree observed `905aec26...`; accepted R2 `89026028...`; R3 candidate `ca098220...` | `WMS_INTEGRATION_READY_BLOCKED`; blockers B1/C1/D1/D2/E1/F/PROV-1; copper only; water/SPH out of v1 scope |
| ARS | `Game-ARS-02` | worktree `7b42032c...`; committed ARS-02 header `33c42f1c...` | ARS-03..08 sources and ARS-INTEGRATION-READY docs are UNCOMMITTED working-tree files; `ARS-INTEGRATION-READY` status per docs is blocked by lease; default OFF, NoCollision |
| WGS | `Game-WGS` | observed `4da50c0d...` (moved during session) | not needed by this gate; unratified generator baseline; not touched |

Contract hashes: SPF-SAR-2.1 schema `880c6fa2...` equals SPF committed and SAR vendored copy;
result schema `f5ea5b90...`; semantic spec `4421c676...`. WMS envelope v1.1 schema
`717f0801...` (Draft 2020-12). SPF SPH docs hashes are in `evidence/gate-a-audit.json`.

## 2. Dependency map summary (full JSON in `DEPENDENCY-MAP.json`)

- **AM FCore**: one FCore per world in `URuneShallowWaterSubsystem`; state structs no serialization
  schema; cm/kg/Pa/J/K; errors are refusals/return -1 (no OOM protection); deterministic HashState;
  freeze/thaw preflight rollback, external MaterialState not rolled back.
- **SPF**: owns physical laws/admissibility/reference; Game `git grep` finds **0** SPF/SAR/ARS
  symbols in `Game/Source/Game`; Game law == SPF R0 legacy; C1/C2 reference-only; no runtime bridge.
- **WMS**: owns durable envelope v1.1, canonical JSON 1.1, SHA-256, revision/epoch/tx/receipt/
  HEAD/backup, identity namespace/lineage/tombstone; exact-tx idempotency; never resurrects
  tombstone/auto-rollbacks. AM has **no water provider**; AM-03-ENERGY-1 explicitly excludes FCore
  and ice distribution from legacy AM-02 save format. Water/SPH/REST/ice are explicitly out of WMS
  v1 scope. Proposed (NOT implemented): `TERRALAB/WATER_BODY` namespace, stable lake/body id,
  capture `FVolume` (bounds, MassKg double, density, surfaceZ, T, bWellMixed, bFrozen) + active
  `FParticle` fields with stable Id + FrozenCells mapping + aggregate counters/pending ops (not
  full unbounded ledger), quiescent fixed-step barrier, no array indices/pointers as identity.
- **ARS**: render-only default OFF, NoCollision, stale/tombstone rejection; ARS-02 snapshot
  `ars.static.snapshot.v1` committed, ARS-03 test adapter `ars.mutable.snapshot.v1` uncommitted;
  AM mutable contract NOT available; `ARS_AM_RUNTIME_INTEGRATION=false`, `ARS_SAR_SCHEMA_MATCH=
  NOT_VERIFIED`. Water surface/collider/ice shards are currently owned directly by
  `AStTerrainLakeVolume` (`LocalLakeCells` PMC ice + BlockAllDynamic convex, water surface mesh,
  QueryOnly/BlockAll collider), not ARS. Proposed read-only AM visual port: entity id, generation,
  visual_revision bumped on phase/freeze/thaw/local-cell change, bounds, material state; ARS never
  changes collider identity or physics.
- **SAR**: owns budgets/priority/optional proposals only; strict JSON/schema/semantic boundary;
  MEMORY/MB accounting only (other kinds fail closed); no UE runtime/transport/auth; no actuator.
  AM local budget authority remains `USimLoadGovernorSubsystem` + FCore. Proposed: read-only
  measured telemetry export and proposal mapping to existing governor inputs; no writes to
  `FCore.Params.ActiveCap*`, CFL/REST thresholds, or matter deletion; time/work-unit budget needs a
  separate contract gate (currently unsupported).

## 3. Findings (Gate D)

1. **Property source split (HIGH, open)**: catalog content is identical at pin (Game CSV CRLF vs
   SPF LF; after LF normalization both SHA-256
   `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69`). Water logical record 3400
   (docs/comment cite `:3031` — citation drift): density 1000, t_melt 273, t_boil 373, kth 0.6,
   cp_solid 2217, cp_liquid 4217, cp_gas 2067, latent_fusion 350016, latent_vaporization 2350080.
   `EnvNorm::ReferenceFor(Water)` is a hardcoded `{1000,4217,0.6}` constexpr and
   `MakeWaterProfile()` hardcodes t_melt 273.15, t_boil 373.15, cp_solid **2090**, cp_gas 2020,
   latent_fusion **334000**, latent_vaporization 2260000 — drifting from CSV; WaterSph pins latent
   **350016** and AM-03-ENERGY-1 lake profile reports CSV values (273/2217/4217/350016). Proposed
   owner diff (not applied): derive all Water profile thermal fields from catalog/CSV or fail-closed
   test-pin; mark fallback `MakeWaterProfile` TEST_ONLY until reconciled.
2. **No double simulation found**: one FCore solver owner; SPF/SAR/ARS not linked; Chaos owns rigid
   contacts. Need owner decision/contract before any runtime bridge.
3. **Energy accounting audit**: mass = `FVolume.MassKg` + active liquid only; FrozenCells resolve a
   subset of `Volume.MassKg` (never add again). FCore ledger latent +m*Lf freeze / -m*Lf thaw;
   whole-lake Cast residual +4,194,304 J (~1.4e-7 of transfer) is a documented float limit, not
   exact closure. `ExchangeLakeHeat` conducts hot body → Water MaterialState once (`LocalHeatCarryJ`,
   `Rest.TemperatureK`), explicitly not attributed to Cast ledger; risk: only REST volume T updates
   while active patch grains keep their own T until sleep mixing. No double-energy path proven;
   open risks: property split, unbounded FCore ledger growth, no FCore persistence/quiescence.
4. **State transition ordering risk**: `AStTerrainLakeVolume::SyncLakePhase` order relative to world
   fixed clock not proven generally (AM-03B); `SyncLakePhase` logs Error and retries on freeze/thaw
   refusal; `LastPatchCm`/`LastDrainedMassKg` not persisted. Lake local thermal cells
   (`ApplyLocalThermalRune`, up to 64 cells) are a separate path from FCore REST/ice.
5. **Missing dependencies are not PASS**: list flags explicitly false/NOT_VERIFIED:
   `AM_WATER_PROVIDER_ABSENT`, `ARS_AM_RUNTIME_INTEGRATION=false`, `ARS_AM_MUTABLE_CONTRACT_NOT_AVAILABLE`,
   `SAR_AM_ADAPTER_ABSENT`, `SAR_SCHEMA_MATCH=false`, `runtime_integration=false`,
   `WMS_INTEGRATION_READY_BLOCKED`, `SPF_AM_RUNTIME_LINK=false`, `production_sph_stepping=OFF`.

## 4. Runtime budget / caps / worst-case work / unfinished progress

- **Hard limits**: `HardParticleLimit=4096`, `ActiveCapGlobal=4096`, `ActiveCapLocal=512`, radii
  near 2 cm / far 8 cm / split max 12 cm, VFX pool 3000 independent (presentation only).
- **Governor** (`SimLoadGovernor`): FrameBudgetMs 33.3, CalmP95 28 ms, 2 s p95 window, min 8 frames,
  max 2048 samples, eval 0.25 s, rise 2 windows, calm hold 8 s, min transition 3 s, max level 3,
  cap scales 0.5 / 0.25; `EnforceCaps` merges on level>0, restoring caps never splits;
  `VfxCapScale=0.5` is telemetry-only (facade VfxCap constexpr, foreign edit left to owner).
- **Worst-case neighbor work**: dense cell quadratic; `DenseWorstCase` requires all **261,632**
  directed density contributions at N=512; memory O(N) grid/row + two index builds per substep
  (density/forces); invalid width/coords fallback full O(N) scan. Allocation counters only test
  Probe bytes; no UE allocator measurement.
- **Unfinished PENDING progress**: max 32,768 visits / 256 merges / 4 passes per `CoarsenTo` call;
  static prefix of 512 incompatible grains needs 9 requests / 262,146 visits; complete no-pair
  coverage 130,816 pairs; 8 calls/frame median 1935.35 us (PENDING-PROGRESS-1); cursor not in
  persistence/HashState; progress requires repeated calls, no universal frame budget/scheduler.
- **Measured historical costs** (NullRHI diagnostics, not current-lease/FPS): AM-03B 128/512 wake
  total 826.2/16538.8 us, 512 8-step 111.8 ms; SPH-PRESSURE-SI-1 512×4 median 148.144 ms max
  178.289 ms. Fresh UE/RHI timing is LEASE_BLOCKED; no FPS claim.

## 5. Proposed owner diffs (documented, NOT applied) and integration order

| Foreign owner | Minimum proposal |
|---|---|
| Game Materials owner | single Water property authority: CSV/catalog or pinned resolver for all thermal fields in `MakeWaterProfile`; fix citation `:3031` vs logical record 3400; test pinning Cs/Lf/Tm |
| WMS owner | water provider envelope extension + namespace/stable IDs + quiescence/close ordering; not in v1 copper scope |
| ARS owner | read-only AM visual snapshot/invalidation port; no collider/physics writes; commit ARS-03..08 + integration docs before pinning |
| SAR owner | read-only telemetry schema + proposal mapping to SimLoadGovernor; MEMORY/MB only remains; no actuator |
| SPF owner | keep SPH reference-only; no bindings needed until owner accepts model/CFL decision bundle |

Order: (0) owner SPH model/CFL/REST decision; (1) properties diff; (2) WMS water provider
schema/quiescence; (3) ARS visual port; (4) SAR telemetry/proposal map; (5) UE 5.8 exclusive slot
+ fresh independent review + integration smoke. Rollback: default features OFF, docs/tests only in
this package, production code untouched at base; future feature flags default off, atomic revert,
never rollback WMS durable state over newer revision/tombstone.

## 6. Review / acceptance

Independent read-only review of candidate `61efe2dd` returned
`INDEPENDENT_REVIEW_ACCEPT_WITH_NOTES` (see `evidence/independent-review.md`); notes were resolved
in the post-candidate docs-only evidence commit. This remains local preflight evidence, not owner
acceptance; no `SAR_SCHEMA_MATCH`, no WMS/ARS/SPF runtime compatibility, no production stepping
approval is claimed.
