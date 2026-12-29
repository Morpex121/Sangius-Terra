# SPF-REPRESENTATION-3D-RESEARCH

Status: **RESEARCH_ONLY / Python reference model** (gate `SPF-REP-3D-RESEARCH`).
No change to C++ SPF-REP-1, no UE/Chaos runtime claim, no production gate cleared.

## Question

How should the SPF-REP-1 representation/residency policy extend from 2D chunk coordinates to volumetric 3D matter with dormant bodies, persistent material edits and multiple competing bodies under a hard support budget?

## 3D extension rules (researched)

1. **Cell coordinates**: `(X,Y,Z)` integer cells with shared `CellSizeCm`; box-to-cell conversion is inclusive along each axis (`floor(min/cell)`..`floor(max/cell)`), deterministic sorted order `(X,Y,Z)`.
2. **Required physical region**: union of body boxes for every body with `requires_support=true`, **including dormant/sleeping bodies** (sleep is a solver state, not a removal of structural support). Visual-only bodies (`requires_support=false`) are excluded.
3. **Predictive physical region**: swept 3D box from current position to `position + velocity * collision_prepare_seconds`, expanded by `radius + safety_margin_cm` on all axes; subtract required cells. Preparatory cells never remove or swap required support.
4. **Persistent material region**: material-edit/state hashes are keyed by 3D cell and stored independent of visual presence/generation; visual hide/re-entry must not change the hash.
5. **Hard budget + protected support invariant**: mandatory required support cells are admitted deterministically every tick and are NEVER aged, rotated, preempted or silently released. Aging/least-recently-granted applies ONLY to optional/preload cells in remaining capacity after mandatory support. If mandatory required cells exceed the hard cap, admission is explicitly `REFUSED` (`MANDATORY_REQUIRED_OVER_HARD_CAP`), every required cell is reported unsatisfied, and optional admission is zero ? no silent release or rotation of required support.

## Reference model and measured findings

Module: `Core/python/spf/representation_3d.py` (independent Python reference, not C++ or UE).
Tests: `Tests/test_representation_3d_research.py`; evidence: `Evidence/representation-3d-research.json`.

- Example plan (`cell=1000 cm`, focus origin, B1 moving +x/+z, B2 dormant, B3 visual-only): required=2 cells, predictive=3 cells, visual box planned; independent box oracle matches exactly.
- Dormant body B2 remains in required cells; visual-only B3 is excluded.
- Persistent/dormant material hash is unchanged when visual presence flips (visual generation is metadata only).
- Protected-support / optional fairness fixture (20 mandatory support cells + 80 optional/preload cells, budget 40, 50 ticks):
  - mandatory cells: stable every tick, all 20 admitted first every tick under both FIFO and aging; never aged/rotated/dropped;
  - optional cells: fixed FIFO grants only 20/80 optional cells (max optional wait 51 ticks), while aging grants all 80/80 with max optional wait 3 ticks; no budget overshoot and every unsatisfied optional cell explicit;
  - mandatory-over-cap fixture (60 mandatory > hard cap 40): explicit `REFUSED` reason `MANDATORY_REQUIRED_OVER_HARD_CAP`, 60 unsatisfied required cells reported, 0 optional admitted, no silent release.

## Limitations

- This is a cell-box planning/scheduler study, not volumetric meshing, contact, Chaos collider lifecycle or terrain paging.
- The Python model is intentionally separate from C++ SPF-REP-1; promoting 3D/fairness into C++ would be a new bounded gate.
- It does not validate Chaos collider-swap wake (candidate A1 still requires real UE/Chaos verification) and does not touch SPH/terrain blockers.
- No claim about actual frame cost, allocation behavior or renderer residency.
