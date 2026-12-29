# EXTERNAL-TECH-COMPARISON — SPF-EXTERNAL-TECH-1

Date: 2026-12-15. Source repo referenced as read-only. All external metadata/license observations are recorded in `EXTERNAL-TECH-REGISTRY.json`; no external code or commercial data was copied.

## Goal

Use proven external physics technology to reduce SPF work, improve physical credibility and game performance, while preserving Sangius Terra's requirements:
- matter exists continuously and representations are adaptive views, not physical law;
- Unreal/Chaos remains the native contact/rigid-body/rendering owner;
- SPF does not invent a second solver, second mass/energy source, or a universal scientific simulator;
- blocked SPH/terrain work is not presented as production capability;
- selected adoption must be measurable and independently verified.

## Comparison table

| Technology (observed version/commit) | License | Useful idea for SPF | Existing SPF equivalent | Decision / status | Practical benefit for Sangius Terra |
|---|---|---|---|---|---|
| SOFA (head `7fe496ad...`, 2026-12-15; docs multi-model mapping/topology) | LGPL-2.1 | Separate mechanical/visual/collision models with independent topologies; mapping kinematics `p=J(q)`, `v_p=Jv_q` and virtual-work transpose `f_q=J^T f_p`; topology changes via modifiers/mappings | Architecture guides only; no representation runtime | **PROTOTYPED** independently as SPF-REP-1 concept; no SOFA code/link | Visual LOD no longer destroys physical support; stable Matter ID across representation changes |
| Genesis 1.6.0 (head `d944444e...`) | Apache-2.0 | Per-scene coupler reconciles independently advancing solvers; explicit pair table; impulse/softness/restitution/friction; SAP/IPC specialized variants; disable unused pairs | No SPF coupler; single thermal core only | **REFERENCE_ONLY**; SPF Coupler architecture documented, not implemented | Future Chaos/SPH/thermal coupling without making coupler a second solver |
| AGX Dynamics for Unreal 2.4.0 docs | Commercial proprietary (license required; no distribution) | Terrain Pager with tracked bodies; Required Radius and Preload Radius; background tile preparation; persistent terrain patches; separate visual/collision/bed mesh LOD | TerraLab focus LOD + experimental TERRAIN-SUPPORT-1 proxies; BLOCKED | **PROTOTYPED** policy independently as SPF-REP-1; no AGX SDK/code | Required/predictive support residency not tied only to player distance; preserved local terrain edits |
| PySPH (head `1cd3dea9...`) | BSD-3-Clause (per-directory LICENSE check required) | WCSPH variants: Tait EOS, continuity/momentum, summation density, delta-SPH diffusion, XSPH, artificial viscosity, variable h, adaptive dt, dynamic boundaries | Reference `WaterSphCore` (not SPF Core); production SPH disabled | **REFERENCE_ONLY**; benchmark plan documented | Diagnose SPH pressure-energy consistency instead of tuning blindly |
| DualSPHysics (head `92c27e03...`) | LGPL-2.1 | Cubic/quintic kernels, Tait EOS, density diffusion δ/δ+, Fickian shifting, Verlet/symplectic position Verlet, CFL/variable dt, DBC/mDBC boundaries, fluid-driven bodies | Same reference SPH code; blocked gate | **REFERENCE_ONLY**; benchmark plan documented | Boundary/CFL/integration comparisons for future unblocking; license review before reuse |
| COMSOL Material Library (product page, 2026-12-15) | Commercial proprietary | Material Browser with up to 50 key properties per material, piecewise polynomial/temperature-dependent functions, phases/variants, references and accuracy notes | 5286-row CSV of constants + schema/capabilities | **REFERENCE_ONLY**; schema proposal documented | Future temperature/phase/composition/damage-dependent properties without replacing catalog |
| MOOSE (head `ea725dfd...`; docs Materials/Adaptivity) | LGPL-2.1 | Producer/consumer on-demand material properties, active property skip, AD/stateful properties, dependency sorting/cyclic error; Indicators measure error, Markers choose DONT_MARK/COARSEN/DO_NOTHING/REFINE | No computed-property runtime or adaptivity markers | **ADAPTATION_CANDIDATE**; docs only, no code copied | Property-function contract + honest adaptive indicators separated from cost |
| Newton 1.9.0 docs (head `b2b2f858...`) | Apache-2.0 (docs CC-BY-4.0) | Model / State / SolverBase / Control / Contacts separation; multi-solver coupling; optional solver observables; explicit determinism modes and costs | Thermal core has catalog/model/profile state/CLI solver, but no unified State/SolverBase/snapshot/replay contract | **ADAPTATION_CANDIDATE**; conceptual alignment, no Warp/GPU dependency | Future solver swap/replay/comparison; avoids GPU lock-in |
| Noita GDC 2019 talk (Petri Purho) | Talk/content copyright; no code license | Chunk-based large continuous world, dirty regions/local activation, spatial scheduling/parallelism, emergent physics | Terrain focus queue only; no dirty-volume controller | **PROTOTYPED** localization principles in SPF-REP-1; no falling-sand physics | Bounded work proportional to dirty/active regions |

## What is genuinely reusable vs rejected

- **Reuse directly**: none in this gate. No external code was copied or linked.
- **Adapt now**: representation/residency policy (SOFA + AGX concepts + Noita dirty localization) → `SPF-REP-1` C++ prototype, independent tests, measured cost.
- **Document for next gates**: SPF Coupler (Genesis/Newton), material property-function schema (MOOSE/COMSOL architecture), SPH benchmark plan (PySPH/DualSPHysics).
- **Rejected approaches**:
  - adopting SOFA runtime or FEM scene graph in game (cost + LGPL + Chaos mismatch);
  - pulling all Newton/Warp GPU infrastructure as mandatory dependency (no proven need, GPU nondeterminism/cost);
  - adopting falling-sand cellular physics or voxel particles in place of Sangius Terra volumetric matter;
  - connecting commercial AGX SDK or copying COMSOL data without owner decision;
  - adding a global coupler before two real solvers exist and conservation contracts are proven;
  - replacing production SPH solver or enabling production stepping in this gate.

## Why SPF-REP-1 was chosen first

SPF actual readiness:
- C++ thermal core, catalog, capabilities, MCP and evidence are working.
- No representation runtime exists yet.
- TERRAIN-SUPPORT-1/Chaos collider-swap wake and continuous support are active blockers where a controlled representation/residency policy directly reduces future work and test risk.
- SPH core solver is absent and blocked; implementing an SPH reference benchmark would be larger and risks mixing formulations. `SPF-SPH-REFERENCE-PLAN.md` defines the benchmark instead of writing a new solver.

SPF-REP-1 result summary (real C++ prototype + independent Python oracle):
- 8/8 prototype scenario checks pass; example region plan matches independent Python oracle exactly.
- Visual LOD/focus change: `visual_change_collider_mutations = 0`; support collider generation retained.
- Predictive preload: chunk `(1,0)` prepared from body velocity/prep time before entry; preload used = 1; player-distance-only baseline misses required support.
- Persistent cell `(2,2)` hash stable across visual exit/reentry.
- Hard budget max=2: peak observed=2 (no transient 3), third required cell reported unsatisfied instead of silently dropped; swap peak ≤ 2.
- Dirty volume: one cell with radius-1 propagation recomputes 9 cells once in sorted order, second call recomputes 0.
- Synthetic cost: ~65 µs/tick for 500-tick residency policy (4 bodies, 200 persistent cells); dirty dispatch ~1.0 µs/call over 20,000 persistent cells. Final evidence measured ~65 us/tick residency and ~1 us/call dirty dispatch; these are standalone C++ policy timings, **not** UE/RHI frame times.

## Attribution and license discipline

- SOFA: LGPL-2.1; concepts only, no code.
- Genesis: Apache-2.0; docs/repo studied, no code.
- AGX: commercial; docs studied, no SDK/code/license files.
- PySPH: BSD-3-Clause; docs studied, no code; per-directory LICENSE check if ever reused.
- DualSPHysics: LGPL-2.1; docs studied, no code.
- COMSOL: commercial; public product page only, no data/code.
- MOOSE: LGPL-2.1; docs studied, no code.
- Newton: Apache-2.0 code / CC-BY-4.0 docs; docs studied, no code; Warp dependency not adopted.
- Noita: GDC 2019 talk/public abstract; principles only, no code/data.

## Expanded registry (SPF-EXTERNAL-TECH-EXPAND-1, 2026-12-15)

`EXTERNAL-TECH-REGISTRY.json` now has **26 technologies** in 11 categories (including `visual`, `geometry`, `physics`, `fluid`, `mathematics`, `material`, `persistence`, `testing`, `gpu`, `destruction`, `determinism`). Added historical-owner recommendations and open candidates: CGAL, libigl, Shewchuk predicates, Manifold, Jolt Physics, Box3D, DeterministicMath, UE ExactPredicates/Geometry Scripting/Gauntlet/APT/Data Validation/RDG, D3D12 Work Graphs, ShatterKit Pro, Aegis Save, USQLite. Status remains honest: 3 PROTOTYPED, 2 ADAPTATION_CANDIDATE, 21 REFERENCE_ONLY, 0 VERIFIED/REUSED; no code/data copied, no commercial SDK connected, no GPL/LGPL code used. Historical owner file provenance: `HistoricalResearch/OwnerHistorical/Факты и технологии.txt` (SHA-256 `163952c0...`, record `HistoricalResearch/OWNER-HISTORICAL-PROVENANCE.json`); its claims/perf numbers are historical, not current verification.

Status legend: `REFERENCE_ONLY`, `ALREADY_IMPLEMENTED`, `ADAPTATION_CANDIDATE`, `REUSE_CANDIDATE`, `PROTOTYPED`, `VERIFIED`, `REJECTED` (see registry).
