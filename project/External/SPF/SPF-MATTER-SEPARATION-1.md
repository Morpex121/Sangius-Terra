# SPF-MATTER-SEPARATION-1

Status: **MATTER_SEPARATION_REFERENCE = VERIFIED** (reference only); **GEOMETRY_SCOPE = CLOSED_CONVEX_POLYHEDRON_FLAT_PLANE_NO_KERF; homogeneous or piecewise-homogeneous convex volumetric regions**; **MATERIAL_STATE_TRANSFER = VERIFIED_IN_DECLARED_SCOPE**; **PHYSICAL_CUTTING_LAW = NOT_MODELED**; **TECHNOLOGY_SCOUT = EXECUTED**; **GENERAL_MESH_BACKEND = EXPERIMENTAL** (bounded component/cap probe only; general concave mesh unsupported in core); **UE_SPEEDUP = NOT_MEASURED**; **PRODUCTION_INTEGRATION = NOT_STARTED_OFF**; **PRODUCTION_SPH_STEPPING = OFF**; **MIXED_RESOLUTION_SUPPORT = MIXED_RESOLUTION_UNSUPPORTED**; **ACTUATOR_GRANT = NONE_IN_THIS_GATE**, `automatic_actuator=false`; **SAR_migration = PARTIAL**, `SAR_SCHEMA_MATCH=false` (not claimed).

Parent HEAD `b5b0c35` (SPF-SPH-UNIFORM-PATCH-POLICY-1); source snapshot `de595b56cc575e41d6549271fbfd3178204b9417`. Game and SAR read-only, not modified by SPF. No UE run, no production SPH/Terra/Game/SAR changes, no canonical SPF-SAR-2.0 schema/migration-status changes.

## 1. Predeclared specification

- Spec: `Data/Reference/matter_separation_spec.json`
- `created_before_implementation=true`; `change_log=[]` (no post-result criteria changes); spec SHA-256 `de0cb1f71f6340b3b3ae1d08870a1e4d2ed42826a39f9d164d84c85bb820493f`.
- Scope: flat plane cut of one closed convex polyhedron with positive volume, no kerf, homogeneous **or** piecewise-homogeneous non-overlapping convex volumetric regions covering the parent exactly, explicit rigid-body motion/state. SI units (m, m^3, kg, kg/m^3, kg*m^2, m/s, rad/s, J, C, K, s), double precision, canonical `origin_m` default `[0,0,0]`.
- Plane convention: point `P`, unit normal `N` (normalized by reference); side A `{d=dot(N,x-P)<=0}`, side B `{d>=0}`; both closed with flat caps on the plane (zero volume, no double-counted interface/overlap); `kerf="NOT_IN_SCOPE"`.
- Tolerances from spec: geometry rel `1e-12`, `plane_tol_m=1e-12`, volume rel `1e-9` / abs `1e-15`, mass rel `1e-9` / abs `1e-15`, COM abs `1e-9 m`, inertia rel `1e-8` / abs `1e-12`, PSD eigenvalue abs `1e-10`, momentum/angular/energy abs `1e-9`, material mass abs `1e-12`, min side volume fraction `1e-8`, cap rel `1e-9`; limits max vertices 512 / faces 1024 / regions 64 / 2 parts per cut.
- Cut semantics: no vertex beyond `plane_tol` on one side (outside/tangent/coincident face/edge/vertex) → deterministic `NO_OP_PLANE_OUTSIDE_OR_TANGENT` with `parts=[]` and unchanged parent; strict crossing both sides → clip; side volume fraction `<1e-8` → atomic `REFUSED_THIN_PART`; else `PARTITION_OK`. Nonzero mass is never deleted or made partial.

## 2. Reference module API and invariants

Module `Core/python/spf/matter_separation.py` (pure deterministic stdlib Python; input is copied/normalized, never mutated; no world writes, no Game/SAR/UE mutation).

- **Mesh validation / canonicalization** (`validate_convex_mesh`): closed oriented watertight triangle mesh (each directed edge exactly once, opposite once), outward orientation (positive signed volume), convexity (every vertex behind every face plane), no degenerate faces; arbitrary input face/vertex order canonicalized to sorted vertices/faces. Concave → `REFUSED_UNSUPPORTED_CONCAVE_GEOMETRY`; multiple disconnected components → `REFUSED_UNSUPPORTED_MULTI_COMPONENT_GEOMETRY`; open/nonmanifold → `REFUSED_INVALID_MESH...`.
- **Plane clip** (`_clip_side`, `compute_cut`): Sutherland–Hodgman face clipping, section polygon ordered around the **section centroid** (not cut point P) with duplicate/collinear handling preserving cap boundary T-junction vertices; centroid fan cap oriented outward (`+N` for A, `-N` for B); cap area per side via polygon area; outputs closed convex meshes validated by the same kernel. New surface area measured separately as `cap_A+cap_B` / `new_surface_area_m2` (2× section area); no kerf/chips/dust.
- **Mass properties** (`mass_properties`): signed tetrahedra integration about the mesh vertex reference (cancellation reduction for large world coordinates) producing exact volume, first moment, full symmetric 3×3 inertia tensor about COM, Jacobi eigenvalues and PSD check; density integral per material region. Region intersection via sequential half-space clipping by the other convex region's face planes, coverage/overlap checked against parent and piece volumes; gaps/overlaps/empty intersections refuse atomically.
- **Material/state transfer**: homogeneous or regions with `material_id` (must exist in canonical SPF catalog), `phase` label, `density_kg_m3>0`, `temperature_K>0` (intensive, carried per region and **never summed**), `specific_internal_energy_J_per_kg` (extensive = mass×u), optional `specific_charge_C_per_kg` (extensive charge only when known for all regions). Per piece: per-region intersection mass/density/T/u/energy/charge, `mass_by_material`, `mass_by_phase`, `temperature_by_region`, `internal_energy_J`, `charge_C`. Missing/unsupported local state (`local_state_complete=false`), unknown material, deformation/plastic state, unknown/ambiguous motion → atomic refusal; no guessing or coarsened-state invention.
- **Rigid motion / conservation**: child `omega_child=omega_parent`, `v_child=v_parent+omega×(COM_child−COM_parent)`; exact parent reconstruction of M, first mass moment, inertia tensor via parallel axis, linear momentum P, angular momentum L about declared common origin, kinetic translational + rotational energy and internal energy separately. `compensation_J=0`; physical cutting work/heat/new-surface energy/plastic/loss are `NOT_MODELED` / `NOT_IN_SCOPE`.
- **IDs/lineage/ledger**: deterministic proposal id from parent snapshot + operation id + plane; child id from parent snapshot/body + operation + side + component index; lineage records parent/body/side/operation/proposal. `ReferenceLedger.commit` idempotent by `(parent_snapshot_id, operation_id)` (pure reference ledger; not production idempotent application); refusal has no partial children, input unchanged.
- **Local DTO statuses** (not added to canonical SPF-SAR-2.0 schema/enum): `proposal_id`, `parts`, conservation diagnostics, `energy_accounting`, local `cost_measurement {"status":"NOT_MEASURED","environment":"UNKNOWN","value":null}`, `actuator_grant="NONE_IN_THIS_GATE"`, `automatic_actuator=false`, `canonical_sar_payload_created=false`.
- **Validator** `validate_proposal`: recomputes child geometry validity/mass/material properties from geometry, verifies reported values, volume/mass/first moment/material distribution/inertia reconstruction/conservation/P/L/K/internal/internal energy/inertia PSD checks; used on every `PARTITION_OK` proposal and for negative controls.

## 3. Fixture results (Evidence/matter-separation.json)

All 11 mandatory fixture groups A–K PASS (`checks` + `acceptance_matrix` all true); `MATTER_SEPARATION_REFERENCE=VERIFIED`. `Tests/test_matter_separation.py` adds 14 independent tests (analytic, exact Fraction oracle, region/swap counterexample, rigid invariants, sequential/replay, refusals, concave/multi-component refusal + probe, metamorphic translation/rotation/scale/sign-flip/permutation, negative mutations, SAR/regressions, allowlisted suite/MCP enum).

| Item | Requirement (short) | Measured result |
|---|---|---|
| A | Cube central + off-center analytic V/mass/COM/full inertia/cap area/closed convex | central volumes `[0.5,0.5]`, off-center `[0.3,0.7]`; mass/inertia analytic tolerances met; cap areas `1.0/1.0`; child inertia eigenvalues PSD; parent moment reconstruction pass |
| B | Oblique tetra + exact rational oracle | tetra oblique cut partitions with closed caps, volume remainder `~0`; independent `fractions.Fraction` cube cut x=1/3 exact volume `1/3,2/3`, COM x `1/6,5/6`, float errors ≤1e-12; independent rational tetra oracle volume/COM matched |
| C | Outside/tangent face-edge-vertex/coincident/±ε/thin | all outside/tangent/coincident/`±` within plane tolerance → `NO_OP_PLANE_OUTSIDE_OR_TANGENT` (parts empty, parent unchanged); valid thin `x=1-1e-6` → `PARTITION_OK` with both masses >0 (sum 1000 kg); extreme thin `x=1-1e-10` → `REFUSED_THIN_PART`; no nonzero mass loss |
| D | Two convex material/phase regions diff rho/T/u/charge; cross-region + boundary cut; wrong-swap counterexample | per piece Water `1000×0.5×frac` and Copper `8960×0.5×frac` (frac 0.4/0.6) exact; internal energy and charge sum from mass×u / mass×charge; temperatures carried per region (2 entries, not summed); boundary cut yields pure `["Water"]` vs `["Copper"]`; global-total-equal wrong swap has local error >1 kg and is rejected by local analytic check |
| E | Translation+rotation+oblique cut+shifted origin M/P/L/K/internal/inertia | P, L about `[10,-5,2]`, kinetic, internal, mass, volume remainders ≤ declared tolerances; parent inertia reconstruction error ≤1e-8; child velocity/omega match rigid formula; new surface energy `NOT_MODELED`, compensation 0 |
| F | Sequential cuts, repeat, replay/idempotency, lineage no duplicates | repeat same snapshot/op yields identical proposal id/diagnostics/child ids; ledger commit twice → 1 entry, second `idempotent_replay=true`; second cut on child builds child lineage; different op_id gives distinct child ids; input snapshot unchanged |
| G | Invalid mesh/negative density/NaN/unknown material/lost state/deformation/motion/kerf/limits → atomic refusal | all refuse with `parts=[]`, `parent_unchanged=true`, input unchanged; distinct refusal codes/reasons (open mesh, negative density, nonfinite, unknown material, insufficient local state, unsupported deformation, insufficient rigid motion, invalid plane normal, nonzero kerf); no partial children |
| H | Concave/multi-component explicit UNSUPPORTED + bounded probe | core refuses L-prism `REFUSED_UNSUPPORTED_CONCAVE_GEOMETRY` and two disjoint cubes `REFUSED_UNSUPPORTED_MULTI_COMPONENT_GEOMETRY`; stdlib union-find probe separates 2 components, clips crossing component into 2 closed caps (area 1.0 each), whole other component → 3 pieces, total volume 2.0 |
| I | Metamorphic translate/rotate/scale/plane sign flip/face permutation | translated/rotated COM and volumes match transformed baseline within 1e-8; scale ×2 gives volume 8, mass 8000, inertia scales as expected; sign flip swaps sides keeping volume multiset; reversed face order yields same physical volumes; rotation preserves kinetic energy (asserted in suite) |
| J | Backend vs independent oracle + negative mutated proposals | rational/analytic cube/tetra oracles match; mutations missing part, wrong inertia, mass loss, wrong volume, open/corrupt cap mesh, wrong COM all detected by validator; material swap counterexample detected locally despite equal global totals |
| K | Local diagnostic only; SAR boundary; prior gates/known-red preserved | canonical v2 schema hash matches migration packet; positive fixture schema-valid; migration `PARTIAL`, `sar_schema_match=false`, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`; local proposal has no canonical SAR payload, cost `NOT_MEASURED` value null environment UNKNOWN; mixed-resolution evidence still `MIXED_RESOLUTION_UNSUPPORTED`/`NOT_STARTED_OFF`, uniform policy still `VERIFIED`; known issues `SPH-PRESSURE-SI-1` BLOCKED, `SPH-SLEEP-CRITERION` KNOWN_RED unchanged |

## 4. Mapping to pinned historical Game SLICE / WORLD-SAVE (read-only)

Historical Game sources were read only for semantic mapping; no UE types, actors or code were ported or modified.

| Historical Game artifact (reference) | What exists historically | SPF reference equivalent / status | Gaps / not ported |
|---|---|---|---|
| `Runes/SliceGeometry.{h,cpp}` (`FConvexPoly`, `ClipByPlane`, `Volume`, composition entries, cap cells) | cm geometry, double `Volume`, plane clip with kerf, cap raster cells/rects, seed | SI convex mesh kernel, exact plane clip with caps, cap area and section polygon; no kerf | UE types/units cm↔m conversion, cap cell rasterization, `MakeSeed`, kerf split geometry |
| `Runes/SliceField.{h,cpp}` (`FMaterialField`, `FMassProps`, `ComputeMassProps`, `VerifyMassPropsQuadrature`, `ComputeKerf`, dust) | composition volume fractions, volume-weighted `rho_eff`, mass-weighted `cp_eff`/`L_eff`, diagonal inertia, quadrature verifier, kerf chips + dust ledger | exact convex region intersections, full inertia tensor + eigenvalues, per-region density/T/u/charge extensive accounting | continuous heterogeneous field sampling/quadrature, effective cp/heat capacity/enthalpy and melting latent, kerf chips/dust, submerged props/cap field rasterization |
| `Runes/CompoundGeometry.{h,cpp}` (`FCompound`, multi-part, ≤2 actors per cut, frustum/ellipsoid builders) | multi-part compounds with fields per part, whole-part side assignment | core supports one convex component; bounded probe handles disconnected components and per-component caps | multi-part compound body model, crossing-part count/actor spawn rules, frustum/ellipsoid generators not ported; concave still unsupported |
| `Levels/MaterialLabSliceBody.{h,cpp}`, `SliceContinuation.{h,cpp}` | UE actor/PMC spawn, `FSliceCutLedger`, chip ejection, persistence/lineage continuation | deterministic child IDs/lineage, `ReferenceLedger` idempotent reference commit, exact mass/energy ledger | UWorld/actor mutation, ProceduralMeshComponent collision/render/cooking, chip/dust world routing, save/restore/continuation runtime, physics simulation start |
| `World/TerraWorldRestoreTests.cpp` (`Game.World.TerraRestore.CopperSliceRoundTrip`, `ZoneRestoreMassTol=1e-6` rel, `ZoneRestoreEnergyTol=1e-4` rel) | UE automation: cut ledger closes, lineage mass+energy+dust==source, restore no duplicates | double-precision reference with stricter `1e-9` mass/energy ledger and replay idempotency; no duplicates in reference ledger | UE world restore, actor duplicate check, dust energy component, float profile rounding tolerance, persistence subsystem |
| `Materials/MaterialStateComponent.h` | thermal state profile temperature/internal energy/solid fraction | intensive temperature per region (never summed), specific internal energy and extensive total | thermal solver/enthalpy coupling, phase/solid fraction evolution, thermal conduction/radiation |
| Game SLICE cutting law | geometric plane cut + kerf sliver accounting; no physical cutting energy/heat validation | geometric partition only; new surface area measured separately; physical cutting work/heat/surface energy/plastic/loss `NOT_MODELED`/`UNKNOWN`; `compensation_J=0` | real physical cutting/fracture law, plastic work, heat partition, loss/kerf — explicitly out of scope (`NOT_MODELED`) |

## 5. Technology scout (Evidence/matter-separation.json, `Tools/matter_separation_tech_probe.py`)

`TECHNOLOGY_SCOUT=EXECUTED`; no external dependency downloaded, imported as dependency, or added (`external_dependencies_added=[]`). Availability check recorded: `manifold3d`/`manifold`/`trimesh`/`shapely`/`openvdb` absent; `numpy 2.5.2`, `scipy 1.18.1`, `jsonschema 4.26.0` present but not used for the geometry reference.

Executed bounded probes (stdlib/permissive alternatives, all real runs):
- `EXACT_RATIONAL_CUBE_CUT_ORACLE` — `fractions.Fraction` exact cube cut x=1/3: exact V `1/3, 2/3`, COM x `1/6, 5/6`; float partition errors ≤1e-12; caps 1.0/1.0.
- `SIGNED_TETRAHEDRA_MASS_PROPERTIES_VS_ANALYTIC_CUBE` — own signed-tetrahedra implementation (formula decomposed from public Mirtich-style moments, no code copied) matches analytic cube V/mass/COM and isotropic inertia `m/6`; code license not separately verified/used.
- `MULTI_COMPONENT_CONNECTED_COMPONENT_PROBE` — stdlib union-find by triangle edges separates 2 disconnected cubes, clips crossing component with caps validated, 3 pieces, total volume 2.0.
- Benchmarks: bounded plane cut on prisms (warmup + repeats; median/p95 wall ms and approximate Python `tracemalloc` peak; environment recorded in evidence): 4 sides (10 V/16 F) ~22 ms median/~27 ms p95/~27 KB; 16 sides (34 V/64 F) ~84 ms/~90 ms/~44 KB; 64 sides (130 V/256 F) ~646 ms/~674 ms/~114 KB. Python reference measurements only, not hard memory caps, not target hardware, not UE performance (`UE_SPEEDUP=NOT_MEASURED`).

| Candidate | License / availability | Status | Notes |
|---|---|---|---|
| Convex half-space clipping reference (SPF) | original stdlib, available | `VERIFIED_IN_DECLARED_SCOPE` | core reference; concave/open/degenerate refused |
| Shewchuk adaptive predicates | public-domain original (not downloaded/copied) | `DOCUMENTED_ONLY; PROBE=BLOCKED_NOT_AVAILABLE_LOCALLY` | exact-sign predicates would complement, not replace cap/topology validation |
| Manifold (C++/Python) | Apache-2.0 (observed registry head b41aec4b...), not installed | `DOCUMENTED_ONLY; PROBE=BLOCKED_NOT_INSTALLED` | general Boolean candidate; material provenance still required; no dependency added |
| CGAL Polygon Mesh Processing | GPL-3.0-or-later / LGPL-3.0-or-later per file or commercial | `DOCUMENTED_ONLY; NOT_EMBEDDED; PROBE=BLOCKED_LICENSE_RESTRICTED` | exact predicates/corefinement candidate but copyleft/commercial legal review required; not embedded |
| Mirtich polyhedral mass properties / signed tetrahedra | article math public; code license separately unverified/not copied | `VERIFIED_REFERENCE_IMPLEMENTATION; PROBE=EXECUTED` | own implementation, local reference frame to reduce cancellation |
| AABB/BVH/spatial hashing/union-find broad phase | stdlib/SPF original | `EXECUTED_PROBE; reference bounded only` | component connectivity probe; not a substitute for exact clipping |
| OpenVDB sparse volumes/SDF | Apache-2.0 (documented), not installed | `DOCUMENTED_ONLY; PROBE=BLOCKED_NOT_INSTALLED` | discretization/thin-layer conservativeness unresolved; not a conservative composition model |
| Peridynamics/phase-field/cohesive fracture; multiphase SPH/species transport | future research; no dependency | `OUT_OF_SCOPE_NOT_STARTED` | different physics (crack initiation/fluid mixture), not this geometric partition |

## 6. Scope limits / no overclaim

- Reference geometric partition only: closed convex polyhedron, flat plane, no kerf. Concave/multi-component/open/nonmanifold/deformed/unknown-material/insufficient-local-state fail closed; probe is bounded, not a general mesh backend.
- Physical cutting work/heat/new surface energy/plastic deformation/kerf/chips/dust/material loss are **NOT_MODELED** or out of scope (not claimed free/zero); `compensation_J=0` is only exact partition-accounting residual; new surface area is measured separately.
- Temperature is intensive and carried per region, never summed; no averaging/effective cp/chemical species/phase-change law invented.
- Reference latency/memory are Python-only approximate measurements, not a UE/hardware guarantee; `UE_SPEEDUP=NOT_MEASURED`.
- No UE/Game/SAR/production changes; production SPH stepping OFF; mixed-resolution remains unsupported; canonical SPF-SAR-2.0 schema/migration unchanged (`PARTIAL`, `SAR_SCHEMA_MATCH` not claimed); no actuator grant or runtime bridge.
- Previous gates/evidence/known-red preserved unchanged (mixed-resolution C1 FAIL/C2 uniform refusal, uniform-patch policy verified, SAR contract, pressure-energy corpus, blockers).

## 7. Artifacts / verification

- Predeclared spec `Data/Reference/matter_separation_spec.json` (SHA-256 `de0cb1f7...`, change log empty)
- Module `Core/python/spf/matter_separation.py`
- Standalone technology probe `Tools/matter_separation_tech_probe.py`
- Tests `Tests/test_matter_separation.py` (14 new tests)
- Evidence `Evidence/matter-separation.json`
- CLI/MCP allowlisted suite `matter_separation` (MCP remains 21 tools)
- `Tools/verify_all.py`, `Tools/update_evidence.py`, `Tools/generate_manifest.py`, `Data/Knowledge/contracts.json`, `Data/Knowledge/known_issues.json`, `SPF-STATUS.md`, `SPF-NEXT.md`, `CHANGELOG.md`, `Data/Guides/KNOWN_LIMITATIONS.md`, `Data/Guides/VERIFICATION_GUIDE.md` updated additively.
- Read-only workspace observation: `workspace_read_only_audit` in evidence records observed Game/SAR HEADs and status hashes (`read_only=true`, `spf_modified=false`); external agents may move them.

## 8. For owner (short)

- The reference now proves conservative geometric plane partition of closed convex polyhedra with exact volume/mass/COM/full inertia, piecewise material/state transfer, rigid-motion motion/energy accounting, deterministic IDs/lineage and idempotent ledger — all with independent rational/analytic oracles and atomic refusals.
- It does **not** model real cutting physics (no cutting work/heat/surface energy/plastic/kerf), does not accept concave/general meshes, and is not integrated into UE/Game/SAR or production SPH.
- Technology scout ran real stdlib probes and documented licences/blocked external probes; no new dependencies added, no GPL/LGPL embedded, no UE speedup claim.
- Next single bounded engineering gate proposal: **SPF-MATTER-SEPARATION-CORE-PORT-1** — port the verified convex SLICE reference partition/regions/invariants into canonical SPF C++ core with independent parity fixtures against this reference, remaining reference-only (no UE/Game/SAR, no physical cutting law, no production actuator); any Game SLICE/UE integration or cutting-law research must be separate owner-approved gates.
