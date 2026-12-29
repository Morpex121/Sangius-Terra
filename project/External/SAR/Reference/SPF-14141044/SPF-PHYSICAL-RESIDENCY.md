# SPF-PHYSICAL-RESIDENCY

Inspired by AGX Dynamics for Unreal Terrain Paging; independently adapted for SPF. No AGX SDK/code/data used. See `EXTERNAL-TECH-REGISTRY.json`.

## AGX reference findings

- Terrain Pager tracks Shovels and Rigid Bodies; each tracked object has **Required Radius** (tile must exist when reaching edge of previous tile) and **Preload Radius** (prepares next tile in background before arrival).
- `Tile Size`/`Tile Overlap` trade memory/load time; background height reads still have brief Step Forward synchronization risk on tile creation; large tiles can cause spikes.
- Terrain edits/material patches and movable terrain support runtime material changes; visual mesh, collision mesh and bed mesh can use independent LOD/resolution.
- Licensing page: commercial AGX license required (legacy/service), license files must never be distributed; do not connect SDK without owner decision.

## SPF region model

**Required Physical Region**: cells that must have physical support collision now because tracked bodies need support (active or dormant bodies requiring structural support, not just camera distance). Uses body bounds, optional required radius, and excludes visual-only status.

**Predictive Physical Region**: cells likely needed before a body arrives:
- predicted position = body position + velocity × collision preparation time;
- swept box from current to predicted position expanded by body radius + safety margin;
- cells in swept box minus required region.
`collisionPrepareSeconds` and `safetyMarginCm` are policy inputs measured/configured for target hardware; they are not universal physical laws.

**Persistent Material Region**: cells with changed material state (excavated, heated/frozen, destroyed, composition changed) stored independently of visual/support residency. Leaving visual region must not discard or regenerate modified material; reentry restores the same state/hash.

**Visual Region**: cells selected for visual LOD/rendering from player/camera focus. Visual LOD changes only visual representation; they must not swap/destroy physical support collider identity while support is required.

**Physical residency is NOT determined only by distance to player.**

## Budget and lifecycle rules

- Separate accounting: visual verts, collision verts, support collision chunks, visual collision chunks, transient allocations, steady state.
- Hard budget enforced before allocation/release ordering: release eligible support cells before creates; never transiently exceed configured support cap; if required region exceeds budget, report unsatisfied required cells/budget refusal explicitly—do not silently drop required support or hide it as pass.
- Keep support collider identity/generation stable while required/predictive; release after body leaves/cooldown (dwell) only.
- Project limits (TerraLab 40 collision chunks / 45000 visual vertices) are project policy inputs, not universal SPF laws.
- Candidate A1 (preserve collider identity while physically required, visual-only geometry separate) is the conceptual direction prototyped at policy level; **UE/Chaos runtime verification is still required** because Chaos collider-swap wake is engine-level behavior.

## Prototype SPF-REP-1 evidence

`Core/include/spf/RepresentationMapping.h`, `Core/src/RepresentationMapping.cpp`, `Core/tests/test_representation.cpp`, `Core/python/spf/representation.py`, `Evidence/representation-prototype.json`.

Measured/verified in synthetic C++ tests:
- visual LOD/focus disable with resident body: support collider generation unchanged, collider mutations 0;
- predictive preload: body at x=900 cm, vx=400 cm/s, prep 0.5 s, safety 100 cm → chunk `(1,0)` preloaded and used on entry, no new create; player-distance-only baseline misses `(0,0)`/`(1,0)`;
- persistent cell `(2,2)` hash stable after visual region removed and reentered;
- hard budget max=2 with 3 required cells: peak observed 2 (no transient 3), one required reported unsatisfied; after release/create swap peak ≤2;
- benchmark ~65 µs/tick synthetic residency policy (4 bodies, 200 persistent cells, 500 ticks) and ~1.0 µs/call dirty dispatch over 20k persistent cells. Not UE/RHI timing.

## Limits / not claimed

- Prototype is standalone policy/controller, not UE/Chaos adapter; it does not prove collider swaps won't wake Chaos bodies.
- Persistent material hash is a policy test placeholder, not a terrain save format or volumetric planet implementation.
- LAKE-CONTACT-TUNNEL-1 high-speed tunneling remains unisolated; residency policy does not claim to fix CCD/tunneling.
- No AGX SDK connection; no commercial license touched.
