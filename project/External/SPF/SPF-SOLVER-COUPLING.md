# SPF-SOLVER-COUPLING

Inspired by Genesis coupling and Newton Model/State/Solver separation; architecture proposal only. **No global coupler is implemented in SPF-EXTERNAL-TECH-1.** Coupler must not become a second independent solver.

## Why Genesis/Newton are referenced

Genesis: solvers advance independently inside a timestep; a single scene coupler reconciles cross-solver contact, e.g. impulse-based legacy coupler (`coup_softness`, `coup_restitution`, `coup_friction`), SAP (semi-analytic primal, implicit FEM) and IPC (barrier, libuipc). The legacy coupler activates pairs only when both solvers exist and the pair flag is enabled; disabling unused pairs saves substep cost.
Newton: common `Model` (structure/parameters), `State` (dynamic state), `SolverBase` (step/state/contacts/control), `Control`, `Contacts`, collision pipeline; multiple/coupled solvers share scene model. Determinism is explicit and costs memory/time; coupled solvers are not bitwise deterministic in the tested version.

## SPF Coupler principles

1. **State ownership is singular.** Each physical state has exactly one authoritative owner:
   - Unreal/Chaos: native contacts, collision geometry, friction, supported rigid-body motion, native sleep/wake, physics scene.
   - SPF Thermal: material state, temperature, enthalpy/phase transitions for SPF-owned matter.
   - Future SPF SPH: active fluid grain state; SPF REST: compact hydrostatic volume/ledger.
   - Future SPF Fields: field potentials/fluxes/tidal/local-time state; SPF Adaptive: representation residency/lifecycle policy.
2. **Coupler is a router/arbiter, not an integrator.** It does not integrate equations of motion or own a second copy of state; it converts and routes effects at defined publication points.
3. **All exchanges carry units, source/destination owners, timestamp/tick, and conservation ledger entries.**
4. **No exchange between two owners unless the pair is explicitly declared supported.** Unsupported pairs are rejected with structured reasons, not approximated silently.

## Proposed ownership and exchange matrix

| State owner | Owns | Receives from coupler | Publishes to coupler | Balance checks |
|---|---|---|---|---|
| Chaos rigid bodies | Transform, velocity, native contacts, sleep state | External impulse/force/heat/charge transfer requests from SPF | Contact events/poses/velocities, native sleep/wake observations | Momentum/impulse; no duplicate motion force; heat via material state |
| SPH active patch | Grain positions/velocities/density/pressure/thermal per grain | Boundaries/body velocity/field acceleration/heat/phase events | Grain force/mass flux/work/heat; impact events | Mass, linear/angular momentum, kinetic+internal energy (pressure work) |
| Hydrostatic REST volume | Volume mass/bounds/surface/temperature (homogeneous scope only) | Wake/impact/phase/heat exchange requests | Mass/enthalpy transfer ledger; phase state | Mass exact (double ledger), enthalpy/latent energy; no silent gradients |
| Thermal/material state | Material state: internal energy/enthalpy/T/phase/solid fraction | Heat/work/phase transfer from contact, EM, fields, combustion | State revision and heat delta | Energy/enthalpy conservation; latent bookkeeping; units J, K, kg |
| Phase transitions | Phase boundary/latent plateau transition within thermal owner | Heat/work triggers | State/enthalpy + representation changes | Latent energy exchange ledger |
| EM fields | Charge/current/potential/field energy | Charge motion/contact topology/field events | Lorentz/Ohmic impulse/heat/charge transfer | Charge conservation, Joule work -> heat; field energy balance |
| Gravity/local time | Gravity field/source/time-rate policy | Source positions/masses/representation state | Acceleration/work/time-rate; tidal effects | Work-energy; local-time pair clock contract (no silent global scalar) |
| Adaptive matter | Representation lifecycle/relocation/coarsening policy | Wake/impact/importance/budget requests | Residency transitions/budget refusals/representation revisions | Mass/state preserved across representation transitions; no property loss |

## Publication timing (conceptual)

Within a fixed tick / uncoupled phase sequence:
1. **PreStep / inputs**: collect external controls, field updates, scheduled representation requests; validate budget/contracts.
2. **Owner substeps**: each solver advances its own state independently (Chaos native step; SPH/thermal as enabled in future).
3. **Coupling synchronization point(s)**: coupler consumes owner outputs, detects declared cross-owner interactions, computes/queues reciprocal effects, records ledger; writes only via owner APIs (e.g., impulse request to Chaos, heat delta via `AddHeatEnergy`, wake notification to REST).
4. **PostStep publication**: update representations/mappings/evidence; flush events to presentation (Niagara/VFX only via presentation counters; never mass/energy).
5. **Determinism/replay**: with fixed iteration order and explicit tie-breaking, repeated runs should yield identical state hashes; otherwise deterministic mode/tolerance must be documented.

## Supported / unsupported pairs (proposal, not implemented)

Potential pairs, each requiring contract + test before enabling:
- Chaos rigid ↔ Thermal material contact (contact graph heat/oxidation; reference Terra algorithm)
- Chaos rigid ↔ future SPH boundary (fluid-solid impulse + heat + phase)
- Chaos rigid ↔ future Terrain representation/residency (support collider identity, persistent edits)
- Thermal ↔ Phase transition within same owner chain
- EM ↔ Thermal (Joule heating, lightning injection; preserve charge/energy)
- Gravity/local time ↔ Chaos/SPH/fields (force/work/time scaling)
- Adaptive ↔ all (only representation control events; not physical law)

Explicitly unsupported until proven:
- coupling two independent rigid-body motion solvers on one body;
- Genesis SAP/IPC assumptions without libuipc/implicit FEM;
- direct SPH↔REST implicit two-way transfer beyond documented homogeneous/sleep/wake scope;
- any pair whose energy/charge/work conservation oracle is not defined.

## Cost model

Coupler cost ≈ per-pair contact detection + conversion/projection + ledger + synchronization copies + determinism ordering. Genesis-style pair flags and Newton-style explicit state/observables are useful patterns, but no cost is claimed for SPF until real solvers exist. Before adding a global coupler, require:
- at least two real SPF/engine solvers needing interaction;
- measured cost and bounded coupling step;
- conservation oracle per pair;
- proof that duplicate state/solver authority is not created.

## Newton Model/State/Solver adaptation (future)

- Keep model/material data immutable and versioned.
- Make dynamic state explicitly serializable snapshots (for replay/comparison/debugging).
- Define solver adapter interface with step/observe/snapshot; do not require NVIDIA Warp or GPU.
- Use independent snapshot/replay tests before porting additional solvers.

Status: `REFERENCE_ONLY` / `ADAPTATION_CANDIDATE` docs only; no coupler or snapshot runtime implemented.
