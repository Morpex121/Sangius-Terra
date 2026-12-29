# PROCESS_GRAPH_CONTRACT — Gate F/H (PROPOSED, default OFF)

Status: PROPOSED contract for Codex integration. It does not create items or matter; it schedules
calls to the same physical operations used by manual interaction, tools, runes and agents.

## 1. Operation DTO (logical shape; mirrors `src/cpp/CraftProcessTypes.h`)

```
ProcessOperation
  TransactionId        : stable idempotency key (FName/uint64)
  Kind                 : enum { Remove, Shape, HeatTreat, Cast, Mix, Join, Separate, Transform, Query }
  InputEntities[]      : { EntityId, ExpectedGeneration }
  OutputEntities[]     : pre-reserved ids (no orphan / double ownership)
  Region               : geometric domain / tool footprint / field region
  ToolOrField          : tool id or rune chain (physical parameters only)
  DurationS            : >= 0
  ExternalWorkJ        : >= 0 (signed convention fixed by sign of work-on-system)
  HeatFlowJ            : signed, finite
  MassFlowKg           : signed, finite
  Parameters           : typed SI map (never hidden multipliers)
  Predicates           : preconditions (material present, contact, power, temperature range)
  ExpectedEffects      : preview/validation expectations (not guaranteed result)
  Provenance           : Real / Estimate / Proxy / Unsupported + source tag
```

Rules:
- No recipe completion grants matter/energy. Ledger is closed at every commit; unsupported operations fail closed.
- Rune/manual/automation/agent adapters are provenance tags only. All call `ExecuteOperation(core)`.
- Same physical inputs + same operation parameters → identical material state hash regardless of caller (E09 validated).
- Preview gives geometry/consumption/uncertainty/state, never guarantees outcome.
- Process map is a DAG (nodes=operations, edges=output→input dependencies) with tolerances, resource reservations, tool requirements, duration, admissible parameter ranges, verification predicate.
- The map calls the exact same operation implementations; it cannot teleport or mint material.

## 2. Transaction lifecycle

`Snapshot → Validate → Propose → Reserve → Commit | Rollback`

1. Snapshot immutable copies of affected entities/topology and ledger.
2. Validate: ids exist, generation matches, operation supported, parameters finite in range, predicates true.
3. Propose: new topology/entity ids reserved; no mutation yet.
4. Reserve: resource pool/energy/topology ids reserved; concurrent conflicting reservation sees stale generation at commit.
5. Commit atomically: apply material ledger and topology change together; advance generation once; append trace receipt.
6. Any failure: rollback restores snapshot and clears reservations (validated by E10 including failure after reserve and rollback after topology proposal).
7. Repeated `TransactionId` is idempotent: returns previous receipt, no double spend, no generation bump.

## 3. DAG validation and execution

- Topological order deterministic (lexicographic tie-break of ready nodes, as in `CraftProcessGraph::TopologicalOrder`).
- Cycle → reject with `process_graph_cycle` (no partial execution).
- Missing resource/unknown provider → reject before any mutation.
- Stop/retry: partially executed independent subgraphs keep committed receipts; failed node stays rolled back; retry with same tx id is idempotent.
- Causal trace for WorldSim: raw material → intermediate → assembly → use/repair/recycle, with receipts and aggregate estimates; WorldSim never owns active physical matter.

## 4. Adapters (Gate F)

| Caller | Interface | Physical privileges | Notes |
|---|---|---|---|
| Direct physical interaction | apply tool/contact region to target; calls operation core | none beyond contact geometry/tool params | arbitrary experiments allowed; templates are convenience only, not whitelist |
| Tool with parameters | tool state (material, geometry, durability) + process params | wear and tool limits apply (E07) | insufficient power/contact/resource → no mutation |
| Technology map (DAG) | ordered DAG of operations with reservations | none; fails on missing resource | no item generation on completion |
| Rune chain | existing `URuneCasterComponent`/`CastDispatcher` maps fields to operation parameters | same physical fields (heat, force, cut) | 44 runes enum baseline; DT_Runes.csv mismatch noted, not changed |
| Agent / automation | submits action/work through operation contract; body control stays Character/Functional Graph | same laws for living/dead; no separate matter rules | WorldSim gets resources/time/causal trace/aggregates only |

## 5. Error codes (proposed)

`Ok`, `InvalidInput`, `Unsupported`, `StaleGeneration`, `Conflict`, `InsufficientResource`, `RolledBack`, `BlockedPhysics`.
Mapping to existing systems: `URuneCasterComponent` refusal reasons stay UI-visible; WMS write scope unchanged; ARS actuator remains denied/shadow.
