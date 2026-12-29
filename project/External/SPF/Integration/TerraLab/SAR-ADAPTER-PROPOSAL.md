# SAR Adapter Proposal (advisory only, not a ratified contract)

**Gate:** `SPF-INTEGRATION-READINESS-1` (Pack 5-7 Gate C handoff)

**Status:** proposed advisory mapping only. No SAR schema/semantic/reference/fixture change, no v2.2 publication, no new compatibility pin/tag, no actuator grant, no runtime integration.

## Preserved pinned state (exact)

- Canonical SPF-SAR contract pin: `433341086bc3736dafd903958c085bda9c60a774` (`spf-sar-contract-v2.1`), unchanged.
- `SAR_SCHEMA_MATCH=false`; `SAR_migration=PARTIAL`; `NEW_SPF_PIN=null`; `ACTUATOR_GRANT=NONE_IN_THIS_GATE`; `automatic_actuator=false`; `runtime_integration=false`.
- Register `Integration/SAR/spf-sar-normative-decision-register-2.json` SHA-256 `9d21e15541fe67946af0907387d8eb69398c8cfd64440b6372646da4062132d5`, status `BLOCKED_OWNER_DECISION`; v2.1 schema SHA-256 `880c6fa2593dc821d268d53f4972679853057fe798872ec0e534dbca6462242c`; semantic spec SHA-256 `4421c6761fbf5fa3e5b25e1f5314daacbbb290ecece7fffa2d7a2ae8f8b7ce04`.

## Unresolved owner decisions (must stay visible; not assumed resolved)

`F-02` accounting intermediate overflow beyond safe integer domain; `F-04` CONTRACT_DECLARATION authority/epoch/locality validation conflict; `F-05` refresh_epoch schema/monotonic validation gap; `F-06` malformed operation/envelope raises exception instead of structured refusal; `F-07` available_mb clamp vs signed available/allocatable formula; `F-09` replay vs epoch precedence after epoch refresh; `F-10` measured savings inconsistency and credit equation; `F-11` message_id namespace/lifetime/binding ambiguity; `F-12` theoretical_cost non-MB/fractional descriptive reporting; `F-13` terminal/replay diagnostic precedence and reason codes. Register recommendations are not owner resolutions; do not publish v2.2 or assume resolution.

## Proposal boundary

This document is a **future adapter proposal**, not implemented and not a wire schema:

| Caller | Callee | Data owner | Units | Lifecycle | Error | Atomicity | Supported subset | Dependencies | Blockers |
|---|---|---|---|---|---|---|---|---|---|
| Integration coordinator / SPF performance metadata adapter (proposed) | SAR budget authority (advisory consumption only) | SAR owns budgets/queues/schema; SPF owns physical admissibility and measured cost metadata; coordinator owns cross-system commit (proposed) | SPF raw wall ms and Windows process bytes with explicit labels; SAR budget MB/ms conceptual per v2.1; no hidden conversion | Optional read-only advisory request before scheduling; no retries mutating SAR; SAR may ignore/defer; no actuator | Typed SPF refusal/defer; SAR v2.1 pending diagnostics; no fabricated savings/credits | Metadata only; no mutation; SPF steps remain atomic; no cross-system commit implemented | `Integration/TerraLab/cost-budget.json` fields: `spf_model_id`, `spf_state_id`, `spf_revision`, `operation_class`, `measured_metric_source`, `memory_metric_label`, `advisory_estimate_only`, `actuator_effect=false`, `stored_energy_dropped=false`, `distance_only_culled=false`, `refusal_or_defer_reason` | Exact SPF-SAR-2.1 pin; register; SPF raw evidence paths; Gate C performance extraction | 10 owner decisions unresolved; `SAR_SCHEMA_MATCH=false`; `SAR_migration=PARTIAL`; no v2.2; no actuator; no runtime integration |

## Rules

1. Advisory only: `advisory_only=true`, `actuator_effect=false`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`.
2. No distance-only culling and no dropping stored energy: SPF refuses/defers explicitly; it never deletes mandatory physical state or energy to meet a budget.
3. Performance metadata is measured evidence with warmup=5 repeats=30 single-thread labels; `UE_SPEEDUP=NOT_MEASURED`; RTX 3060/i5/32GB is target context only, not a measured UE FPS guarantee.
4. Expensive workloads (underdamped/critical RLC, 10000-cell conduction, snapshot/thermal sink init) are caller-budgeted/deferred; SPF defaults and physical algorithms are not altered to fit a frame.
5. Any future SAR schema or actuator change requires separate owner decision/publication gate; Gate C does not publish v2.2, change SAR files, or add a new pin.

## Validation in Gate C

Gate C tests (`Tests/test_integration_readiness.py`) and evidence assert the exact pin, 10 unresolved decision IDs, `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `NEW_SPF_PIN=null`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `runtime_integration=false`, advisory-only metadata, no distance-only culling and no stored-energy dropping. No SAR repository file is modified.
