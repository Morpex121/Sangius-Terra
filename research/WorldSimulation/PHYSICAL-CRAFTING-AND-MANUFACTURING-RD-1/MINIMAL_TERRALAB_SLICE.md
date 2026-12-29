# MINIMAL_TERRALAB_SLICE — Gate F (first alpha proposal)

Goal: maximum reuse of existing R3 runtime, no fake physics, no production UI in this task.
Each scenario calls shared operation contracts and shows explicit ledgers; unsupported cases fail closed.

## Scenario 1 — Processing a blank (cut + form + heat/cool)

- Source: WGS/config-authored stock (convex or compound registered via existing `SliceRouter::RegisterCompound`).
- Steps:
  1. Heat: apply enthalpy change via SPF/Matter enthalpy contract (baseline `FMaterialProfile` segments reused;
     new double ledger DTO proposed). Preview T/phase/solid fraction.
  2. Form (optional): small-strain J2 candidate for scalar state update; clearly bounded to small strain; no large-strain
     forging claim. If forming exceeds domain → fallback: no plastic claim / unsupported.
  3. Remove: existing SLICE path (`SliceRouter::TrySlice`, `MaterialLabSliceBody`, `SliceContinuation::Transfer`,
     `ZoneBodyPersistence::CommitCut`) producing retained + chips/dust ledger; chips are real bodies or explicit sink.
  4. Cool: enthalpy/thermal contract; energy ledger residual reported.
- Reuse: `Runes/SliceRouter.*`, `Levels/MaterialLabSliceBody.*`, `Levels/SliceContinuation.*`,
  `Levels/ZoneBodyPersistence.*`, `Materials/MaterialProfile.*`, `Materials/MaterialStateComponent.*`,
  `Physics/PhysicalUnits.h`, `World/ZoneSaveGame.h` (copper-scoped restore caveat).
- Guard: general reload/restore of cut state stays disabled until E3/WMS structural provider is resolved (fallback:
  session-only persistence or copper-only existing path).

## Scenario 2 — Joining two components

- Components: two existing physical bodies (e.g., handle + head) built from catalog materials.
- Steps: create interface record (`JOINING_CONTRACT.md`) with type detachable or permanent proxy; compute assembly
  mass/COM/inertia via parallel-axis; query functional properties (beam stiffness, min yield estimate, interface work
  proxy). Apply loads/preview; disassembly returns original components.
- Reuse: `URunePhysicsComponent`/Chaos for bodies, `Levels/ZoneBodyPersistence` for records, `USwordComponent`
  only after a proposed bridge: Character/SMS consume computed properties instead of `Damage=25` (not implemented).
- Guard: fracture energy / mesh objectivity OPEN (E3) → label proxy/ESTIMATE, do not promise calibrated fracture.

## Scenario 3 — Thermal transformation / casting (when solver ready)

- Ready subset now: reduced-order mold fill volume/overflow/remainder and enthalpy ledger (E04) for a station with
  explicit capacity; thermal phase change via Matter enthalpy contract.
- Steps: station holds mold volume/capacity/energy; pour stream mass/enthalpy; fill/overflow/remainder ledger;
  solidify using explicit density model only; output parts inherit material composition/enthalpy.
- Deferred until solver readiness: melt hydrodynamics, void/gas/defect prediction, full solidification microstructure,
  casting of arbitrary shapes with flow; requires SPH/melt solver decision (current SPH stepping OFF/blocked; water
  DFSPH not a universal melt solver). Fallback until then: simple open-mold solid-body casting with analytic filling only.

## Blockers honored (not hidden)

- E3: general cut/restore persistence not proven; WMS copper-only.
- SPH stepping OFF: no melt flow.
- No WMS structural provider: emulation is not production persistence.
- `CROSS-SYSTEM-COUPLING-NATIVE-1` ref unavailable: contracts stay additive/proposed, default OFF.
