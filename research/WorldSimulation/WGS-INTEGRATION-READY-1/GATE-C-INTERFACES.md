# WGS-INTEGRATION-READY-1 — Gate C narrow owner interfaces

**Status:** `GATE_C_OFFLINE_ADAPTERS_LOCAL_TEST_ONLY`
**Module:** `tools/wgs/wgs_ref/integration_contracts.py` (new, offline reference only).

## Interfaces and owners

Every stage has one explicit owner. Built-in `Blocked*` adapters fail closed
with a named blocker; `TestOnly*` adapters are in-memory doubles marked
`test_only=True`. All receipts carry `runtime_called=False`,
`production_authorized=False`, `physical_apply_allowed=False`,
`actuator_grant="NONE_IN_THIS_GATE"`. `ADAPTER_INTERFACES` is machine-readable
in the module and is checked by the tests.

| Owner interface | Narrow methods | Units / contract source | Current blocker (real adapter) |
|---|---|---|---|
| Terrain/Water (`terrain_staging`) | `stage_placement(feature, plan, transaction_id)`, `commit_transaction`, `abort_transaction` | mm plan coordinates, feature kind/shape descriptor; placement/collision only | `BLOCKED_SHAPE_CONTRACT` for `water_body`; `NO_NATIVE_TERRAIN_DESCRIPTOR`/`TERRAIN_OWNER_CONTRACT_NOT_RATIFIED`; no production apply |
| SPF material owner (`material_authority_spf`) | `validate_materials(plan, material_evidence)`, `abort_materials` | `ResolutionReceipt.normalized_typed_fields` typed units; allowed properties must exist with equal normalized value; ambiguous/unknown units refused | `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`; runtime not called |
| ARS representation owner (`representation_ars`) | `verify_revision(recipe_id, revision)`, `prepare_representation(plan, transaction_id)`, `abort_representation` | representation recipe id + integer revision, supported feature kinds | `ARS_REPRESENTATION_CONTRACT_NOT_RATIFIED`; static visual source-only |
| SAR owner (`budget_sar_optional`) | `offer_budget(plan, transaction_id)`, `abort_budget` | advisory-only optional budget offer; `actuator_effect=False`, `actuator_grant=NONE_IN_THIS_GATE` | `SAR_SCHEMA_MATCH=false`; no actuator grant |
| WMS owner (`world_authority_precheck`, `wms_commit`) | `precheck(plan, request, transaction_id, expected_revision=None)`, `commit_materialization(..., receipt_bindings=None)`, `abort_materialization` | world/namespace/region/revision/plan canonical hash; unknown != absent; existing state/tombstones authoritative | `wms_contract_ratified=false`; no real WMS API called |

## Existing contracts reused (no duplicate subsystem)

- Plan/projection/preparation/WMS request binding:
  `wgs_ref.materialization_preparation.build_preparation_report`,
  `build_materialization_request`, `make_test_only_wms_evidence`.
- Material identity/units/authority: `wgs_ref.material_failures`,
  `ResolutionReceipt` from `wgs_ref.material_reconciliation` (receipts are
  evidence, not authority; `runtime_grant` must be false).
- Exclusion candidate: `wgs_ref.exclusions_candidate` (`CANDIDATE_NOT_RATIFIED`).
- Reference world-memory lifecycle for the WMS **test-only double** only:
  `wgs_ref.world_memory.WorldMemoryStore`; it is explicitly not a durable store
  and not a WMS implementation.
- Generator ownership ends at materialization/commit; later physical history
  belongs to Terrain/AM/SPF (`post_commit_history` stage owner).

## Incompatibilities handed to owners

- Water disc shape/occupancy/temperature/material/energy contract is still
  `BLOCKED_SHAPE_CONTRACT` (AABB-only `FVolume`; no material id/enthalpy;
  293.15 K vs fixture 283 K). TEST_ONLY adapter also refuses `water_body`.
- SPF catalog authority `NOT RESOLVED`; SPF adapter rejects untrusted receipts,
  missing receipts, unknown/ambiguous units, wrong logical material id,
  unknown material properties and property value mismatch.
- ARS representation recipe/revision is not ratified; TEST_ONLY supports
  revision check + injected failure paths only.
- SAR schema mismatch is not resolved; actuator attempts are refused with
  `ACTUATOR_GRANT_FORBIDDEN`.
- WMS contract not ratified; no reservation/commit authority is claimed.

## Negative-oracle evidence (offline)

Command:
`python -m unittest tools/wgs/tests/test_integration_contracts.py -v`
Result: **2 tests OK, exit 0**, log
`tools/wgs/evidence/integration_ready_gate_c_contracts.log`
(sha256 `3ab55f6c7bac7ab1b92eba1357dde0a16ed5c692ec24d7b7667d14e99707e6db`).
The log covers fail-closed blocked adapters, collision conflict, SPF
resolved/untrusted/missing/wrong-id/wrong-unit/unknown-property/value-mismatch
negatives, ARS revision/kind negatives, SAR offer/actuator negatives and the
interface metadata check.

No UE/native/RHI/WMS/SPF/ARS/SAR runtime was invoked; real runtime remains
`NOT RUN` pending a separate owner grant. Machine evidence:
`tools/wgs/evidence/integration_ready_gate_c_contracts.json`.
