# FUNCTIONAL_GRAPH_CONTRACT — Gate E (layered synthetic organism & functional anatomy)

Status: **PROPOSED contract**; CPU-verified on synthetic fixture by F08 (PASS, 8/8
criteria, `raw/F08.json`) and isolated C++ `MatterSeparationFunctionalGraph.*`
(static only, BUILD=NOT_RUN). All parameters are conditional **game/synthetic** values;
no real-human medical injury thresholds, no real biometric data, no harm optimization.

## 1. Layered composite soft material (synthetic)

A game organism is a compound object built from synthetic material layers, not a
homogeneous HP pool:
- **Elastic shell** (thin membrane layer: incompressible/hyperelastic, large deformation,
  low surface-energy release);
- **Soft matrix** (near-incompressible Neo-Hookean/mooney-like bulk, viscoelastic damping,
  high volumetric stiffness; hybrid formulation suggested to avoid volumetric locking —
  see F02 near-incompressibility limits and RD-2 locking FAIL preserved);
- **Active fiber bundles** (anisotropic HGO-like fiber term with direction `a0` and
  active-stress coupling proposed via control signal; F02 verified analytic PK1 and
  rigid-rotation objectivity);
- **Rigid elements** (skeletal/mineral rods as rigid bodies or stiff truss members;
  contact/fracture handled by Chaos rigid + structural bonds);
- **Fluid reservoirs** (volume-constrained liquid/gas compartments; separate AM/SPH
  ledger; fluid pressure can load shell/matrix; production SPH stepping OFF);
- **Functional networks** (signal / resource / actuator graph below) carried alongside
  the physical layers, not derived from visual bones.

Constitutive requirements (from F02): finite-strain hyperelasticity (Neo-Hookean
verified to 5.5e-9 FD gradient error, objectivity 6.3e-15), anisotropic fiber term
(verified), near-incompressibility (λ=1e4μ: |J-1|=9.1e-6, lateral 4.5e-6 rel,
engineering stress 2.7e-5 rel vs incompressible analytic), isochoric energy independent
of λ (0 difference), and energy/hysteresis/dissipation ledger. Locking/stability at
large deformation for volumetric vs reduced-order models remain open (RD-2 C3D10
locking 24.4% at ν=.4999, SRI non-monotone -> FAIL preserved; our F02 is material-point
level only). Do not claim a validated soft-tissue simulator.

## 2. Functional graph semantics

Nodes carry local independent state (charge, temperature, resource stock, local
deformation/hash); edges are typed:
- `support` — undirected structural/load-path connection (body frame/attachment);
- `signal` — directed control-signal link from a control source (biological or
  external source such as necromantic work source);
- `resource` — directed supply link from reservoir to consumer, valid only if
  reservoir and consumer are in the same structural component;
- `actuator` — actuator declaration attached to an actuator node.

Actuator availability rule (F08, C++ `MrEvaluateActuator`):
`available = has_actuator_declaration AND structural_path_to_core AND signal_reachable_from_active_source AND resource_ok`.
The core/ground reference is part of the synthetic load path; removing support splits
components and makes affected actuators unavailable even if signal still arrives.

On loss of a `support` edge:
- component partition is recomputed; separated component is **not destroyed**;
- every node's local state is preserved bit-for-bit (F08 `separated_state_preserved`);
- separated actuators become unavailable; no automatic healing after 100 ticks; no
  scripted immunity/exception (rules are uniform, data-driven by edge type);
- reconnecting a removed support edge in a game-allowed repair changes structure only
  through an explicit external action (not automatic); removal never restores by timer.

On loss of a `signal` edge only:
- structure intact (same component count/support edges), actuator unavailable;
- reconnecting signal restores availability without altering structural state. This
  separates **functional loss** from **physical destruction**.

On resource depletion: actuator unavailable; resupply restores; resource edge requires
structural connectivity (F08 resource + support coupling).
On necromantic/external control source: it is a separate signal/power source requiring
explicit work (`WorkJ > 0`), does not require biological viability, and **does not
restore structural connectivity, energy or material limits** (F08: isolated limb with
no core path stays unavailable even with active necromantic source; intact-structure
actuator runs from necro if work available; zero work disables). No special immunity or
scripted exception for a Reaper/character; the same uniform evaluation applies to all.

## 3. Computational contract & oracle

- Graph size bounded (fixed capacity in C++ `MrMaxNodes=32`, `MrMaxEdges=96` for
  prototype; production size TBD). Reachability BFS from active sources; components
  BFS undirected support; deterministic ordering by node ID.
- Independent oracle: F08 compares every availability result against an independent
  recursive oracle; C++ implements separate BFS. Tests must check both, not self-compare.
- Functional state is separate from geometry: the future topology transaction must copy
  the functional subgraph and node-local state to children with stable IDs, preserve
  separated-component state, and never synthesize availability from mesh fragments.
- AI/gameplay constraints: AI may use only observable signals/availability, not hidden
  state (baseline character-native `EvaluateAction` already proposes observable-only);
  do not add mandatory stamina gates; do not break existing two dashes and double jump
  (R3 canon). Functional graph is advisory/control state, not a new movement authority.

## 4. Limits and open work

- Prototype verified on one small synthetic organism; no volumetric soft-body solver
  integrated; no control→active-stress closed loop with a time integrator (F02 static
  hyperelastic only); no voxel/FE mapping of graph nodes; no skinning/weight binding.
- Coupling of fluid reservoirs to soft layers and to AM/SPH ledger remains blocked
  (SPH production OFF, PROPERTY_SOURCE_SPLIT open).
- Necromancy parameters are game abstraction; no claim of realism or biology.
