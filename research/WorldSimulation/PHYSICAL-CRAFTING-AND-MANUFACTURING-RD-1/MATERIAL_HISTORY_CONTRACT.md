# MATERIAL_HISTORY_CONTRACT — Gate C/H (PROPOSED, default OFF)

## 1. States vs history

- **Current state** (authoritative, SI double): mass kg, volume m³, center of mass m, linear momentum kg·m/s,
  angular momentum kg·m²/s, inertia tensor kg·m² (about COM, world/local frame recorded), enthalpy J,
  temperature K, solid fraction [0,1], composition (mass/mole fractions), plastic strain tensor (3×3),
  equivalent plastic strain α, damage scalar, structural parameters (SMS-owned graph refs), provenance tag.
- **Minimal internal variables** (not an unbounded micro-event log): α plastic strain accumulator, damage,
  solid fraction/phase, peak temperature, thermal cycle count, cumulative mechanical work/heat, annealing/
  hardening state, history tags. Derived from the process map, not from every contact tick.
- **Provenance**: origin/source stream, process operation ids, calibration/estimate flags (`Real/Estimate/Proxy/Unsupported`).
- **Reproducible journal**: committed transaction receipts (id, input generations, output ids, ledger residual, parameters hash) — external audit trail, not per-frame spam.
- **Aggregated statistics**: for WorldSim/economy (totals by zone/material/process), no per-particle micromatter.

## 2. Units and conversions

- Contracts and ledger use `double` SI. Saved DTO may mirror existing float fields for compatibility,
  but arithmetic and closure checks use double; boundary conversion goes through `Physics/PhysicalUnits.h`.
- Volume↔cm³ at UE boundary uses `1e-6` factor only at the boundary (existing `MaterialLabSliceBody.cpp:588`).
- Composition distinguishes mass fraction and mole fraction; species vs elements are separate keys.
  Missing physical data returns `Unsupported` or clearly labelled `Proxy`/`Estimate`, never fake precision.

## 3. Enthalpy / phase contract

- Reference: explicit segments (solid cp up to Tm, latent plateau at Tm, liquid cp above; decomposition
  materials forbid Liquid). `GetStateFromEnthalpy` must not fall through to a gas branch.
  `EnthalpyJPerKgAtTemperature` is initialised from solid cp, not liquid.
- Energy ledger per operation: `external heat + mechanical work = Δenthalpy + dissipation + losses + residual`.
  Numerical loss is not silently labelled physical heat; residual is reported and must be within tolerance.
- Existing baseline `FMaterialProfile` already implements these segments in float; new contract requires double
  ledger and no duplicated thermal authority (baseline float/double duplication is an open blocker).

## 4. Topology change / remap rules

When cut/split/merge/join changes topology:
1. Ledger totals before and after must match exactly (mass, species/element, enthalpy, momentum) within round-off;
   chips/dust/offcuts are explicit sink entities with ids, never dropped (E01, E13; mutation M01 killed).
2. Geometry is a measure, not a second mass authority: each entity's mass is carried by the material ledger;
   volume*rho geometry is cross-checked (relative closure ≤1e-10 in analytic convex tests).
3. Split: each child inherits proportional composition/enthalpy/internal variables/lineage
   (`parent`, `generation`, history tag), plus inertia shift and COM; angular momentum transfer uses
   `L_child = L_parent_share + r_child × p_child`.
4. Merge/join: components keep ids/interfaces; assembly mass/COM/inertia computed by parallel-axis
   (E06/E08 validated). Joining does not erase component provenance; reversible disassembly returns components.
5. Coarse/fine representation: totals and internal-variable range preserved; coarse op only inside
   proven-equivalence envelope; otherwise `Unsupported` + request refinement; physical time never skipped (E11).
6. Commit order and rollback per PROCESS_GRAPH_CONTRACT; stale generation/double transaction rejected (E10).

## 5. Calibration vs ESTIMATE vs computed

| Category | Examples | Label rule |
|---|---|---|
| Computed from state | mass, COM, inertia, volume, 1D axial beam stiffness, rigid assembly properties, stress from J2 mapping, enthalpy state, elastic springs/cohesive Gc from given params | no label needed if inputs are Real |
| Calibrated synthetic | Archard wear K, linear hardening H, J2 σy0 for synthetic metal | label `CALIBRATED_SYNTHETIC`; not machine/metallurgy prediction |
| ESTIMATE | JMAK kinetics unless published calibration; linear mixture strength; unknown material proxies | label `ESTIMATE`, never claim real hardness/fracture |
| Unsupported / OPEN | real hardness without calibration, E3 fracture energy mesh objectivity, SPH melt flow, general WMS restore | return UNSUPPORTED / BLOCKED / OPEN; do not fake precision |

## 6. Persistence mapping (proposed)

Existing `FZoneBodyRecord` (`World/ZoneSaveGame.h:136-168`) already carries `MassKg` double, `InternalEnergyJ`
double, `SolidFraction`, `MaterialId`, `WorldXf`, velocities, parts/fields. New history/ composition/interface
DTO should be added as optional versioned fields (schema bump from v1) behind default-OFF feature flag; old saves
unchanged; no WMS structural provider assumption. Cross-language parity only after C++ run (NOT_RUN here).
