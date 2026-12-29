# WGS-INTEGRATION-READY-1 — integration handoff (v1 candidate)

**Gate:** `WGS-INTEGRATION-READY-1`
**Candidate scope:** v1 offline reference integration candidate, **TEST_ONLY**
**Machine manifest:** `Game/docs/WGS-INTEGRATION-READY-1/wgs-integration-ready-manifest.json`

This handoff prepares a **bounded offline candidate** for the Codex
integration path. It is not a production integration grant, not WMS/SPF/ARS/SAR/
Terrain/UE runtime integration, and not an independent acceptance by itself.
Independent read-only review verdict and exact reviewed SHA are recorded in
the manifest and `REPORT.md`.

## 1. Baseline and candidate commits

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-WGS`
- Branch: `terralab/wgs-genesis-foundation-1`
- Base WGS SHA (previous completed gate): `d02a3e765dfc6d430784c1e38312b3462449d212`
- Game master baseline (untouched): `9058f15d63cf09731f010c7a13bc63494ad06069`
- Gate commits (atomic, only `tools/wgs/**` and this docs dir):
  - Gate A freeze: `8ec7cdae7f33240db4382c3f4879e8dadbc3f77c`
  - Gate C interfaces: `36b959e557f28139ec9fd816f9f39df19c263b80`
  - Gate B orchestration: `17262a680fb8484010a7052c7252c721f1e5318a`
  - Gate D scenario/smoke: `291facc1114f463fe9d6da2d4b8df66a365d7711`
- `candidate_sha` (frozen implementation + scenario + gate evidence):
  `291facc1114f463fe9d6da2d4b8df66a365d7711`; no code/test changes are
  made after independent review (only review verdict docs/evidence updates).
  The handoff package commit exact SHA and reviewed SHA are recorded in the
  final manifest (`review.reviewed_sha`, `handoff_package_commit`).

## 2. What is in v1 candidate (exact scope)

1. **Gate A freeze** — existing reference planner/validator/canonical
   serialization/3 recipes/goldens and exclusions candidate remain unchanged;
   frozen hashes/versions/oracles in `GATE-A-FREEZE.md` and
   `tools/wgs/evidence/integration_ready_gate_a_freeze.json`.
2. **Gate C narrow owner adapters** — new
   `tools/wgs/wgs_ref/integration_contracts.py`: `Blocked*` fail-closed real
   adapters (no runtime grant) and `TestOnly*` in-memory doubles for Terrain,
   SPF, ARS, SAR, WMS; explicit `STAGE_OWNERS` and `ADAPTER_INTERFACES`.
3. **Gate B offline orchestration** — new
   `tools/wgs/wgs_ref/integration_candidate.py`: deterministic
   `derive_transaction_id`, `run_candidate_materialization` flow
   validation/preparation -> WMS authority precheck -> SPF/ARS/SAR -> Terrain
   staging -> WMS test-double commit -> finalize, with explicit refusal
   diagnostics and documented compensation. It does **not** implement a
   durable store.
4. **Gate D scenario/smoke/handoff** — minimal Codex scenario tests,
   `tools/wgs/integration_candidate_smoke.py`, handoff docs, manifest,
   handoff consistency test and evidence logs.

Out of scope / excluded from v1 (must not be inferred as done):
production generation, automatic world mutation, UE/C++/RHI/editor/Monolith/
UBT/cook/save changes, durable WMS store/API, real WMS/SPF/ARS/SAR/Terrain
runtime calls, material authority ratification, water shape/occupancy/
temperature/material/energy implementation, exclusion manifest ratification,
SAR schema/actuator runtime, LOD/Assets/Playable runtime, native parity,
cross-platform bitwise determinism, master merge/push, foreign worktree edits.
All old golden plans/projections/catalog/evidence and 49-test baseline semantics
remain unchanged.

## 3. Dependencies (read-only inventory; exact SHAs)

Full row evidence/symbols/hashes: `Game/docs/WGS-INTEGRATION-READINESS-1/DEPENDENCY-MATRIX.md`
and `tools/wgs/evidence/integration_readiness_dependencies.json` (unchanged).
Condensed current immutable inventory:

| Area | Worktree | Branch | Commit | Status / authority |
|---|---|---|---|---|
| WGS baseline/reference | `Game-WGS` | `terralab/wgs-genesis-foundation-1` | base `d02a3e76` (prior rows from `0bd059c0`) | local reference only; self baseline |
| WMS | `Game-WMS-01C-R2` | `terralab/wms-01c-r2` | `1d486f9bef291f604d771031d4f9db853019d97a` | accepted R2 `89026028`; R3 blocked; `wms_contract_ratified=false`, blockers B1/C1/D1/D2/E1/F/PROV-1 |
| SPF current HEAD | `SangiusPhysicsFramework` | `master` | `d737d47a310926d629fcc4bb116c65addcd1e052` | current HEAD not authority; materials normalized `4d1e1bbb...`, schema `e2fed2fa...`; historical tag pin `433341086bc3736dafd903958c085bda9a60a774` object currently `UNKNOWN_MISSING_AT_COMMIT` |
| AM / TerraLab thermal | `Game-Playable` | `terralab/playable-experience-1` | `69e0c0db90f8b479e194ecb817c573f57bc002a4` | thermal anomalies/energy contract open; no WGS integration |
| Terrain/Water | `Game-WGS` | same branch (based on master `9058f15d`) | baseline `0bd059c0` / current candidate | water shape contract not ratified; FVolume AABB-only; 293.15 vs 283 K |
| SAR | `SangiusAdaptiveRuntime` | `main` | `20b3162ca1ce0ee64bca16523cc376f42d8fab24` | `SAR_SCHEMA_MATCH=false`; runtime/actuator not authorized |
| ARS | `Game-ARS-02` / `Game-ARS-Native` | `terralab/ars-02-geometry-instancing-lod` / `terralab/ars-01-native` | `7b42032cbf71fe0001b9a0b199b29384c4f2bb02` / `b4a310523c372507e0b9da545ebf70b6881b49a0` | ARS-02 partial lease blocked/source-only; runtime/LOD/D3D12 NOT_RUN; ARS-01 partial scoped |
| LOD / SIM-LOAD | `Game-WGS` | same branch | baseline `0bd059c0` | WGS LOD contract NOT RUN |
| Assets / visual | `Game-Tree1B` | `terralab/visual-quality-rd-3` | `2b099ffb5a68152527c505586ec9d08e5da9c2fc` | WGS asset integration NOT RUN; placeholder unresolved |
| Playable / TerraLab | `Game-Playable` | `terralab/playable-experience-1` | `69e0c0db90f8b479e194ecb817c573f57bc002a4` | runtime integration NOT_VERIFIED; OWNER_ACCEPTANCE=PENDING |
| Game master | `Game` | `master` | `9058f15d63cf09731f010c7a13bc63494ad06069` | unmodified baseline; no merge/push |

Authority boundary: WMS is the external owner/authority for existing world
state, edits, tombstones, revision and commit receipts; WGS only checks
evidence and never replaces WMS. Material/SPF/SAR/ARS/Terrain/AM contracts
remain external owners.

## 4. File map (candidate changes)

| Path | Gate | Purpose |
|---|---|---|
| `Game/docs/WGS-INTEGRATION-READY-1/*` | A–D | freeze/interface/transaction/scenario docs, handoff, report, manifest |
| `tools/wgs/wgs_ref/integration_contracts.py` | C | narrow owner adapters (Blocked*/TestOnly*), owners/interfaces metadata |
| `tools/wgs/wgs_ref/integration_candidate.py` | B/D | offline stage orchestrator, transaction id, refusal/compensation report |
| `tools/wgs/tests/_integration_helpers.py` | C–D | TEST_ONLY test input helpers over pinned goldens |
| `tools/wgs/tests/test_integration_contracts.py` | C | adapter contract/negative tests |
| `tools/wgs/tests/test_integration_candidate.py` | B | transaction/authority/refusal/compensation tests |
| `tools/wgs/tests/test_integration_scenario.py` | D | minimal Codex scenario test |
| `tools/wgs/tests/test_integration_handoff.py` | D | manifest/docs/evidence/scope consistency test |
| `tools/wgs/integration_candidate_smoke.py` | D | offline executable smoke example |
| `tools/wgs/evidence/integration_ready_*` | A–D | logs and machine evidence |
| 8 existing own scope files (`tools/wgs/*.py`, `tools/wgs/tests/test_{wgs,terralab_adapter,reference_remediation}.py`) | A | add allowed docs prefix `Game/docs/WGS-INTEGRATION-READY-1/` only |

No production C++/Content/Config/Saved/catalog/golden/old-evidence files
changed.

## 5. Minimal API example (TEST_ONLY, offline)

```python
from wgs_ref.integration_candidate import (
    TestOnlyARSAdapter, TestOnlySARAdapter, TestOnlySPFMaterialAdapter,
    TestOnlyTerrainAdapter, TestOnlyWmsAuthorityAdapter,
    run_candidate_materialization,
)

authority = TestOnlyWmsAuthorityAdapter("lab_metal")
authority.declare_virgin()
report = run_candidate_materialization(
    plan, projection, test_only_material_evidence, exclusions_manifest_candidate,
    test_only_wms_evidence,
    terrain_adapter=TestOnlyTerrainAdapter(),
    spf_adapter=TestOnlySPFMaterialAdapter(),
    ars_adapter=TestOnlyARSAdapter(),
    sar_adapter=TestOnlySARAdapter(offer=True),   # advisory only; no actuator
    wms_authority=authority,
    expected_revision=0,
)
assert report["status"] == "COMMITTED_TEST_ONLY"
assert report["production_authorized"] is False
assert report["physical_apply_allowed"] is False
assert report["runtime_called"] is False
assert report["durable_store_implemented"] is False
assert report["actuator_grant"] == "NONE_IN_THIS_GATE"
```

Real runtime adapters are the built-in `Blocked*` classes and fail closed with
owner blockers; do not substitute TEST_ONLY results for native/UE evidence.

## 6. Build/test commands and integration smoke

Offline (no heavy UE slot; safe now):
```powershell
cd C:/Users/Hasee/Desktop/projekt/Game-WGS
python -m unittest discover -s tools/wgs/tests -p test_*.py -v   # expected 64 tests OK
python Game/docs/data/world/check_world.py                        # expected PASS
python tools/wgs/integration_candidate_smoke.py                   # expected exit 0, COMMITTED_TEST_ONLY
python -m unittest tools/wgs/tests/test_integration_scenario.py -v
```
Heavy UE/native (NOT RUN; requires explicit owner slot `OWNER_SLOT_GRANTED`,
one sequential slot, clean tree, no foreign process conflict):
- Existing documented build/test commands in
  `Game/docs/WGS-INTEGRATION-READINESS-1/ACCEPTANCE-MATRIX.md` and
  `CONTRACT-GAPS.md`; no new native build or RHI/editor run was performed in
  this gate. Historical native PASS remains scoped only to `ea071e20`.

## 7. Integration order (Codex-oriented)

1. Consume this offline handoff on clean branch/commit; run offline tests,
   `check_world.py`, smoke; verify manifest/evidence hashes and flags. (No
   heavy slot; local candidate only.)
2. Resolve owner ratifications before any runtime integration (in order):
   WMS runtime contract + WGS provider/namespace/receipt binding and open
   WMS blockers; material authority + units; water shape/occupancy/temperature/
   material/energy contract + AM thermal; exclusion manifest ratification;
   ARS representation recipe/revision; SAR schema/runtime (advisory only);
   LOD/Assets/Playable owner acceptance.
3. Only with explicit owner slot: dry Copper slice -> water exact-disc slice
   with 3 sandbox tests -> WMS real persistence/receipt tests -> all-feature
   `mixed_lab` -> D3D12/Playable integration. Exact tests/oracles/expected
   failure diagnostics remain in `ACCEPTANCE-MATRIX.md`.

## 8. Rollback

- Rollback candidate commits by reverting only own paths (`git revert` of
  Gate A/C/B/D commits or reverting the handoff package commit); no
  production/runtime/save state was changed by this candidate, so no world
  rollback is needed for v1 offline candidate.
- Never rewrite old golden plans/projections/catalog/old evidence; if a later
  real integration step fails, follow `MERGE-PLAN.md` stop conditions and
  documented compensation (no destructive live-matter rollback).
- Do not merge/push to `master` (`master_merge=false`).

## 9. Known blockers / permanent flags

Blockers (all open; owners in `CONTRACT-GAPS.md` + `REPORT.md`):
`B-MAT-AUTH`, `B-WMS-CONTRACT`, `B-WATER-SHAPE`, `B-AM-THERMAL`,
`B-EXCLUSIONS`, `B-SAR-RUNTIME`, `B-LOD-ASSETS-PLAYABLE`, `B-OWNER-SLOT`.

Flags: `production_generation_enabled=false`,
`automatic_world_mutation=false`, `actuator_grant=NONE_IN_THIS_GATE`,
`automatic_actuator=false`, `master_merge=false`,
`WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`,
`wms_contract_ratified=false`, `SAR_SCHEMA_MATCH=false`, TEST_ONLY adapters
`runtime_called=false`, `production_authorized=false`,
`physical_apply_allowed=false`, durable store implemented `false`.

## 10. Review verdict

Fresh read-only review on exact handoff SHA
`c14b096121d7554c6918f5662550beaacd46caa5`: verdict
`READ_ONLY_REVIEW_ACCEPTED_WITH_NOTES`, 0 blocking findings, non-blocking
notes recorded in `REPORT.md` §Review, `wgs-integration-ready-manifest.json`
`review`, and `tools/wgs/evidence/integration_ready_independent_review.json`.
Manifest status/verdict: `WGS_INTEGRATION_CANDIDATE_READY` for the explicit
offline TEST_ONLY candidate scope only — never UE/native/production PASS.
