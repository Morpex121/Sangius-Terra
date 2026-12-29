# SPF-REPRESENTATION-MAPPING

Inspired by SOFA multi-model representation/mapping/topology; independently re-expressed for SPF. No SOFA code or runtime is used.

## SOFA findings used as reference

- An object can have separate mechanical, collision and visual models with different topologies and resolutions.
- A mapping computes correspondence via local/barycentric coordinates; kinematics map as `p = J(q)`, `v_p = J v_q`.
- Virtual work gives the transpose force/impulse transfer `f_q = J^T f_p`; mapping can be nonlinear.
- Topology is shared/transversal across computation, visualization and collision; topological mappings connect hierarchical topologies (e.g., tetrahedra↔triangles) and dynamic topology modifiers handle addition/removal/cutting.
- SOFA mappings assume SOFA/FE scene-graph semantics; these are **not automatically compatible** with Unreal/Chaos contacts, sleep/wake or collider identity behavior.

## SPF representation contract (adapted)

### Stable Matter Identity
Every material parcel has a persistent `MatterId` independent of any representation, Actor, UObject, mesh or Chaos body. Matter state includes composition/material reference, mass, thermal state (temperature, enthalpy/phase/solid fraction), charge and future lineage. The authoritative state exists even when all representations are absent (e.g., visual hidden, far LOD, dormant).

### Representations
- **Mechanical**: degrees of freedom used by a dynamics owner (Chaos rigid body, future SPH/terrain mechanics). Owned by Chaos/Unreal where native rigid dynamics apply.
- **Collision**: geometry/collider used by contacts. Identity/generation must be stable while physical support is required.
- **Visual**: render mesh/LOD/VFX; freely changeable. Visual LOD is **not** authority for physical residency.
- **Thermal**: mapping of SPF material thermal state to a body/region (future UE bridge); keeps enthalpy/phase data attached to `MatterId`.
- **Representation Mapping**: explicit relation between representations and matter state, with topology/revision/generation metadata.

### Mapping rules
1. A representation has `MatterId`, presence, generation, synced state revision, LOD/detail and geometry key.
2. Visual LOD change or hide/show changes only the Visual representation: it increments Visual generation and leaves mechanical/collision/thermal representations and matter revision unchanged.
3. Updating matter thermal/mechanical state increments matter revision; `SyncRepresentations` publishes the new revision to representations. A stale `syncedRevision` is visible diagnostics, never silent divergence.
4. A future mapping between differing topologies should carry explicit mapping operators: positions/velocities (forward), impulses/forces (transpose / virtual-work-consistent), and scalar intensive state (thermal) with defined averaging/weights. Percentages/weights must conserve total mass, momentum, energy/enthalpy and charge.
5. Removing a representation must not delete matter state. Removing/modifying a collider under a physically resident body is a separate **collision-lifecycle event** and must be controlled by the physical residency policy, not by visual LOD code.

### TERRAIN-SUPPORT-1 / Chaos finding consequence
The source experiments showed removing/replacing a terrain collider wakes a dormant Chaos body in both tested swap orders. Therefore:
- visual-only geometry may be published/debugged separately from the physical support collider (architectural candidate A1);
- physical support collider identity must be preserved while bodies are resident/required, not swapped merely because visual LOD changed;
- predictive preloading should prepare support before a body reaches a new region;
- this is an architectural candidate requiring independent UE verification; it is not an accepted universal Chaos contract.

## SPF-REP-1 prototype (isolated C++17)

Files: `Core/include/spf/RepresentationMapping.h`, `Core/src/RepresentationMapping.cpp`, `Core/tests/test_representation.cpp`, `Core/python/spf/representation.py`, CLI `spf-core representation` / `python CLI/spf.py representation`.

Demonstrated invariants (all PASS, `Evidence/representation-prototype.json`):
- stable `MatterId` and state hash across visual LOD 0→2→0; mechanical/collision/thermal slot generations unchanged;
- matter state survives visual removal and thermal/mechanism sync updates all 4 slots to new revision;
- visual focus/visibility change while a body is resident: support collider generation held, collider mutations 0;
- predictive region uses body velocity + collision prepare time + safety margin; preloads chunk before entry; preload used;
- player-distance-only baseline misses required support and preload cells;
- persistent modified material cell hash survives visual exit and reentry;
- hard budget cap (scenario max=2): peak observed 2, no transient 3; over-budget required cell reported unsatisfied instead of silently dropped; swap after release keeps peak ≤ 2;
- independent Python oracle recomputes the example region plan exactly.

### 3D / dormant / fairness research follow-up
`SPF-REPRESENTATION-3D-RESEARCH.md` and `Core/python/spf/representation_3d.py` extend the research model to 3D `(X,Y,Z)` cell boxes, dormant-body required support, visual-only exclusion, persistent hash stability and multi-body hard-budget fairness. Measured in the Python research model: FIFO priority starves 60/100 continuously required cells at budget 40, while aging admission grants all 100 with max consecutive ungranted 2 ticks and explicit unsatisfied reporting. This is **research only** (not C++ SPF-REP-1 and not UE/Chaos verified).

Limitations:
- isolated policy/control prototype, not a physics solver, not Unreal/Chaos verified;
- no actual UObject/Chaos component or render adapter;
- no generic barycentric/FEM mapping code adopted from SOFA;
- fixed prototype limits (40/45000 in TerraLab) are project values, not universal SPF laws.
