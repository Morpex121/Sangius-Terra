# TOPOLOGY_ID_CONTRACT — D6/D8/D10/D11

## Stable identities
- Object/event ids are non-empty strings without NUL (`IsValidId`), never
  pointers. Canonical ordering: `(Id, Generation, Epoch)` ascending.
- Every mutable owner carries `generation` and transaction `epoch`; stale
  generation/epoch is rejected (`StaleGeneration`/`StaleEpoch`).
- Fragment ids derive deterministically from parent id + parent topology
  generation + sorted node set:
  `frag_<sha256 prefix>` in harness, `frag_<FNV1a64>` in C++ adapter. Empty or
  duplicate fragment id is refused at commit. Mutation M11 drops ids → E13 fails.

## Proposal vs commit (fracture/structural)
Contact impulse is computed once (`SolvePointContactOnce`, effective mass,
equal/opposite pair at a shared contact point) and yields p/L conservation.
Fracture is a proposal `{event, parentId, parentGeneration, fragments}`; commit
is separate, validates current topology generation and unique non-empty ids,
then increments topology generation. Rejected proposal leaves state unchanged.
Duplicate contact event id is deduplicated, so impulse/damage is not applied
twice. A repeated contact after separation is a new event id.
Production Chaos/SliceRouter/FractureGC remain runtime authorities; no
production wiring.

## Functional anatomy vs mechanical topology
Biomechanical functional graph (nodes/links/alive-damaged) is separate from
mechanical topology/body mass. Splitting preserves total mass and stable ids.
Living vs necromantic control changes only command provenance; analytical
contact outcome is identical (E13). No mode-specific physics rules.

## Portal / topology events (D10)
Portal transfer maps point `M x + t`, vector `M v`, tensor `M T M^T`; orthogonal
inverse restores point. Crossing is detected once with CCD/cooldown; event is
rejected if topology generation is stale or event id is already applied.
Mutation M10 removes cooldown → double transfer fails E11. If a mapping changes
energy/impulse, external source work must be accounted in the ledger. Continuous
fields across portal are NOT_RUN (need boundary contract). Nonconvex/volume
cutting is NOT_READY; E3/E06 and HIGH04 remain open.

## Persistence / worldsim ids (D11)
Stable entity identity is namespace + canonical key. Region handoff checks the
current owner; wrong-owner handoff rejected (mutation M14 accepts and fails E14).
Remote production moves mass through ledger (no free output, mass conserved).
Journal replay is deterministic; truncated journal recovers last committed state.
WGS seed hash deterministic for same seed/coord and changes with seed.
Materialization at most once; duplicate returns already-materialized status.
WMS copper-only scope remains scoped; new providers test-only.
