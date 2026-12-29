# GAMEPLAY_AND_AUTOMATION — Gate F (design proposal; no UI production in this task)

## 1. Levels of interaction (one physical process core)

1. **Direct physical interaction** — player applies tool/contact/heat/cut to a body. Arbitrary experiments allowed;
   no whitelist. Same operation core as everything else.
2. **Tool with parameters** — tool is a physical object: geometry, material hardness, durability, wear state,
   power/energy source, contact. Insufficient power/contact/resource fails closed without mutating the target (E07).
3. **Technology map** — convenience DAG/preview of operations (process card). A card is a reproducible plan,
   not a law of nature and not an item generator. It calls the same operations with reservations/rollback.
4. **Agent assignment** — living/dead agent provides action/work through the same contract; body control limits stay
   with Character/Functional Graph. No separate matter laws for living vs dead.
5. **Automated chain** — station/automation submits DAG executions under same contracts, budgets and fail-closed rules.

## 2. Player experience / preview

- Preview shows: affected geometric region, expected consumption (mass/chips/wear), uncertainty band, process
  state (temperature/phase/hardness estimate), failure risks. No guarantee of result.
- Success/failure uses physical predicates (tool contact, energy, temperature, stress, resource), not hidden quality
  scalar or mandatory recipe whitelist.
- Recipes/cards show material provenance and history; same geometry/material with different processing history may
  yield different functional properties (e.g., hardening cumulative work — E08).

## 3. Stations as physical objects (proposal)

Station DTO (reduced-order interface for distant/automated production):
- working volume/envelope (m³), fixtures/clamps (contact constraints), tool access region;
- energy source: power W / stored J, heat sink/source, temperature limits;
- containers/molds/crucibles: capacity m³, material, preheat;
- waste streams: chips, scale, slag, wear debris (explicit mass ledger entries, never deleted);
- atmosphere/void model: only if a validated model exists; otherwise no voids/gas claim (E04).
- remote production: agent/tool at station executes DAG with physical duration and power accounting; material never
  teleports; intermediate state is inspectable and persists via proposed DTO (WMS structural provider absent → blocked
  for general restore until provider exists).

## 4. Repair, reuse, disassembly, recycling

- Detachable joints (fastener/clamp) → disassemble returns components with original mass/material/history (E06).
- Permanent joints (adhesive/weld/solder) → separation requires cut/fracture in supported regime; fracture energy open
  (E3) so fallback is explicit proxy or unsupported.
- Repair consumes material/energy/tool wear, tracked in ledger; recycling (remelt/cut) reuses Matter enthalpy and mixing
  composition contracts; scraps/chips are ordinary material bodies.
- No free resource from recycling: mass/element/enthalpy closed; losses are explicit sinks.

## 5. Production chains for WorldSim

- WorldSim receives: resource quantities, time cost, station capacity, causal trace (receipts), aggregated estimates;
  it plans/schedules and may aggregate, but never owns active physical matter or edits physical state directly.
- Causal trace shape: `raw material id → operation receipts → intermediate id → assembly id → use/repair/recycle`.
- World economy prices can depend on physical properties/history tags (e.g., steel vs work-hardened) without hardcoded
  item stats; quality is not a single hidden scalar.

## 6. Delayed until blockers clear

- SPH melt flow/casting hydrodynamics (SPH stepping OFF).
- General WMS persistence/restore (copper-only provider; E3 open).
- Calibrated fracture/interface strength (E3-linked objective open).
- Large-strain forging (only small-strain J2 candidate verified).
- Real hardness/heat-treatment calibration (JMAK is synthetic ESTIMATE only).
