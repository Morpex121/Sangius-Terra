# EXCLUSIONS CONTRACT CANDIDATE — `wgs.exclusions.manifest/1` (R04 / F-NH-06)

**STATUS: CONTRACT CANDIDATE ONLY — NOT RATIFIED, NOT INTEGRATED.** No change
to `wgs.plan/1`, planner, apply, golden plans/projections or production API in
this gate. `wgs.plan/1` without this pinned manifest remains unproven for
author-exclusion coverage; the adapter warning `AUTHOR_EXCLUSIONS_NOT_IN_PLAN`
stays and must not be treated as proof of constraint coverage.

## 1. Choice: separate pinned manifest vs plan/2

Chosen proposal: a separate versioned companion manifest
`wgs.exclusions.manifest/1` bound to the immutable plan hash + recipe hash,
rather than mutating `wgs.plan/1` or creating `wgs.plan/2` now:
- keeps every existing golden plan/projection byte and canonical hash intact;
- lets the authoritative owner/author sign or pin exclusions independently of
  the generator implementation (provenance is explicit);
- can be validated standalone against a plan (reference validator
  `tools/wgs/wgs_ref/exclusions_candidate.py`), and later attached to a WMS
  transaction without changing generator semantics;
- a future `wgs.plan/2` embedding could then reference this manifest hash.
Trade-off/owner question: separate manifests can be omitted, so apply must
require a manifest and fail closed for author-constraint proof; a future
ratified plan/2 could embed it.

## 2. Manifest fields (candidate)

| Field | Meaning |
|---|---|
| `manifest_schema` | exactly `wgs.exclusions.manifest/1` |
| `status` | exactly `CANDIDATE_NOT_RATIFIED` (candidate fixtures/validator) |
| `source` | exact closed object: `plan_schema`, `plan_canonical_hash` (64-hex), `recipe_id`, `recipe_version`, `recipe_sha256` (64-hex), `world_id`, `namespace`, `region_id`, `generator_version`; every value must bind to the plan/provenance |
| `units` | exactly `{ "length": "mm" }` |
| `scope` | `{region_id, bounds_mm:{min,max}}` must equal plan region id/bounds; exclusions must lie inside scope |
| `policies` | exact closed object with fixed candidate policy strings (below) |
| `exclusions` | array, **strictly sorted by id** (canonical order), unique ids, each `{id, shape, clearance_mm, source_provenance}` |
| `manifest_hash` | `sha256` canonical JSON of manifest body without `manifest_hash` (integrity pin, not signature) |

Policies:
- `boundary_touch_policy`: `closed_shapes_forbid_intersection_including_boundary`
  — materialized closed footprint intersecting/touching exclusion boundary is a
  violation;
- `clearance_policy`: `exclusion_expanded_by_clearance_inclusive` — violation
  when closed feature intersects exclusion expanded by `clearance_mm`
  (inclusive equality);
- `overlap_policy`: `exclusions_may_overlap_union_of_forbidden_regions` —
  exclusion-exclusion overlaps allowed, reported as `overlap_pairs`;
- `route_capsule_policy`: `segment_capsule_radius_width_half_plus_clearance` —
  route segments are continuous capsules with radius
  `width_mm/2 + route.clearance_mm + exclusion.clearance_mm`;
- `feature_geometry_policy`: `closed_materialized_footprint_must_not_intersect_expanded_exclusion`;
- `surface_policy`: `surface_region_base_not_checked_as_materialized_feature` —
  `surface` is the region base descriptor itself, not a materialized object
  footprint; all other plan features (`terrain_step`, anchors/rules, obstacle,
  route) are checked.

Exclusion shapes (mm integers): `rect {min,max}` closed (`min<max`);
`disc {center,radius_mm}` closed (`radius_mm>0`). `source_provenance` exact
closed keys `{origin:"author_recipe", source_ref, recipe_id, recipe_version,
recipe_sha256}` matching manifest source pins. Future candidate can extend
shapes/policies only by schema revision; unknown fields fail closed.

## 3. What is checked with real materialized shapes

The candidate validator checks, not just points:
- closed box footprints (platform/terrain_step/resources/obstacles) vs
  expanded rect/disc exclusions;
- closed disc footprints (water/material discs) vs expanded rect/disc;
- route polyline segments as closed capsules vs rect/disc, with exact
  rational (`fractions.Fraction`) point-segment/segment-rect distance and
  boundary-touch equality;
- identity/provenance: every violation carries feature logical id/kind,
  exclusion id, segment index (route) and source plan/manifest hashes;
- canonical order and duplicate/overlap/out-of-bounds/clearance/type checks.

Hand-authored fixtures/vectors: `tools/wgs/fixtures/exclusions_candidate/`:
- `mixed_lab.manifest.json` (west_buffer, positive, hash
  `3b6a052d06a002aa690896ed7d240c6c84ec2ff814630bdef51dc31089f11fc0`);
- `neg_water_overlap.manifest.json` (`4a50fbad...`), expected water_body
  violation;
- `neg_boundary_touch.manifest.json` (`b5e23710...`), expected boundary_touch
  true on metal_zone platform touching rect edge;
- `neg_route_cross.manifest.json` (`fffcb72d...`), expected route segment
  violation;
- `expected.json` hand-authored acceptance vectors.
Machine schema: `tools/wgs/schemas/wgs-exclusions-manifest.schema.json`.
Acceptance: R04 tests pass (positive ok true; negatives fail with exact expected
feature/exclusion/touch; clearance inclusive; overlaps allowed/reported; stale
plan/recipe binding, bad hash, status, policy, out-of-bounds, shape,
provenance, duplicate/order/unknown fields reject). Plan bytes unchanged.

## 4. Guarantees that cannot be verified from `wgs.plan/1` alone

- author exclusion geometry, boundary policy, clearance and recipe provenance
  are absent from `/1`; only placement/route effects are baked in;
- a hand-authored/forged plan could violate author exclusions undetected; the
  validator warning cannot prove coverage;
- source recipe file itself is not re-validated against manifest `source_ref`
  in this candidate (only hash pin binding); owner attestation/signature of the
  manifest is future work;
- route width vertical/3D semantics, terrain relief intersection and
  temporal/phase exclusions are not modeled.

## 5. Open owner questions

Should exclusion manifest be mandatory for any apply (fail closed)? Is
boundary touch default correct or should author choose open/closed per
exclusion? Is route capsule width semantics acceptable (2D, mm)? Should
manifest provenance be signed/attested by the authoritative owner or pinned in
WMS transaction? Should future `wgs.plan/2` embed the manifest hash directly?
