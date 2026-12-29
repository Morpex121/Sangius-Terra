# SPF-ADAPTIVE-INDICATORS

Inspired by MOOSE Indicators/Markers and Noita localized continuous-world simulation. No code copied; no falling-sand physics adopted.

## Reference findings

MOOSE Adaptivity: `Indicator` objects measure error (auxiliary values), `Marker` objects convert measurements to four states `DONT_MARK`, `COARSEN`, `DO_NOTHING`, `REFINE`; h/p/hp adaptivity refines/coarsens elements based on estimated solution error; cycles/interval tune adaptivity cost. MOOSE targets FEM error estimation; SPF must not equate numerical error with game importance/cost.

Noita GDC 2019 abstract confirms scaling simulation to large continuous worlds with destructible rigid bodies; task brief principles: chunk-based simulation, dirty rectangles, local activation, spatial scheduling, parallel processing, emergent gameplay. Noita uses 2D falling-sand cells; SPF uses volumetric material matter and must not switch to falling-sand cellular physics or replace volumetric model with voxel particles.

## SPF three-axis decision model

Keep **separate** signals and never collapse into one scalar:
- **A. Physical significance / approximation error**: conservation residual, energy/enthalpy/charge balance, gradient/curvature error, phase boundary proximity, support/contact requirement, solver stability/CFL margin. High A forbids coarsening regardless of budget.
- **B. Perceptual significance**: distance to camera/player, screen size/proximity, visibility, recent interaction, gameplay tags/events. Used only to allocate *extra* detail, never to override A invariants.
- **C. Computational cost**: estimated work (cell/grain/contact count, solver cost, memory, recompute time, sync cost). Used to choose among physically acceptable options, not to excuse violation.

## Indicators (proposed)

- `physicalErrorIndicator(cell/region) -> value + reasons` (conservation residual, phase/support/motion error, required support flags);
- `perceptualIndicator(region) -> value` (camera/focus/visibility/interaction);
- `costIndicator(region) -> estimated work + memory + latency`;
- indicators are pure/deterministic and expose provenance/state revision so stale results are detectable.

## Markers (proposed mapping)

Map MOOSE marker vocabulary to SPF actions:
- `DONT_MARK` / `HOLD`: keep current representation;
- `REFINE`: load/activate higher-fidelity representation/support (subject to hard budget and required-support priority);
- `COARSEN`: reduce representation ONLY when physical indicator allows and persistent state/lineage is preserved;
- `REFUSE` / `BLOCKED_BY_BUDGET`: explicit structured refusal when required support/refinement cannot fit; **do not** produce a false success and do not drop required physical support.

## Budget rule

Budget shortage is **not** permission to violate physical invariants. Priority order:
1. Required physical support/residency (never silently dropped; over-budget is reported);
2. Active conservation-critical regions;
3. Predictive/preload support within capacity;
4. Perceptual/detail refinement from remaining budget;
5. Coarsening only if physical indicator and representation contract allow.

## 3D localization principles (Noita-inspired, adapted)

- **Dirty volumes**, not just rectangles: cells/regions marked with change tag and propagation radius; deterministic sorted work queue; repeated clean tick does 0 work.
- **Active regions**: only locally active patches/physical regions run full solver/updates; far/inactive stay compact representations.
- **Dependency propagation**: cross-chunk edits propagate to declared dependencies (neighborhood, thermal/support/field influence) with deterministic order; record affected regions.
- **Spatial work queues**: bounded per-tick processing; PENDING continuation with explicit state (no hidden dropped work); deterministic replay when required.
- **Parallel processing**: only independent regions in parallel; shared/adjacent regions use deterministic reduction/ordering; document non-deterministic paths.

## Prototype coverage (SPF-REP-1)

`Core/src/RepresentationMapping.cpp` currently prototypes:
- dirty cell set with change tags and 3×3 dependency propagation (radius 1);
- deterministic sorted recompute order;
- first tick recomputed 9 cells; second clean tick 0;
- benchmark ~1.0 µs/call dirty dispatch over 20,000 persistent cells (synthetic C++; not UE/RHI frame timing);
- budget hard cap with explicit unsatisfied-required reporting (no transient overshoot).

Not yet implemented: full solver active-region scheduler, parallel worker pool, perceptual indicator runtime, physical error estimator for SPH/thermal/fields, persistence format.

Status: **design documented + localized dirty prototype; no adaptive solver scheduling runtime yet.** No falling-sand conversion.
