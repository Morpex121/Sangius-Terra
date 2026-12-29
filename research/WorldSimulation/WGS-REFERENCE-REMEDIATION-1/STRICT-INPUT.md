# WGS-REFERENCE-REMEDIATION-1 — STRICT INPUT (R03 / F-NH-01..03)

## 1. JSON parser (`tools/wgs/wgs_ref/errors.py:load_strict_json_text`)

- External JSON entrypoints (recipe/plan/projection/CLI JSON parse) use strict
  parsing: UTF-8, byte size cap, duplicate keys anywhere (`object_pairs_hook`),
  literal `NaN`/`Infinity`/`-Infinity` tokens (`parse_constant`), and a
  recursive finite-number walk after parse (`canonical.check_finite_numbers`).
- Exponent overflow (`1e999`, `-1e999`, nested values) is now rejected after
  parse with `NON_FINITE_NUMBER` and an exact path (e.g. `$.a[0].b`), instead
  of silently becoming `inf`. No clamp/zero substitution.
- Valid finite scientific notation remains accepted (`1e3 -> 1000.0`,
  `2.5e-2 -> 0.025`). Integer-typed contract fields still reject floats.
- Memory snapshot objects are validated structurally on import (R02 matrix);
  recipe/plan/projection JSON inputs are parsed strictly at file/CLI entry.
- Diagnostic shape remains `{severity,code,path,message,hint}`; CLI `project`
  returns exit code 2 on refusal, prints diagnostics JSON and writes no partial
  projection file.

## 2. Boolean is not integer/float

- Recipe validator already rejects bool for seed/limits/positions/counts
  (`_is_int`/`_is_number` exclude bool).
- Adapter now rejects bool in plan `provenance.seed` (`INVALID_SEED`),
  coordinates, cell size, bounds, material numeric properties
  (`INVALID_MATERIAL_PROPERTIES`), parameters (`INVALID_PARAMETER`), and
  snapshot revisions/booleans (`STORE_CORRUPT`).
- `validate_plan_structure` canonical hash check remains; a valid recomputed
  hash never bypasses structural/semantic validation.

## 3. Closed schema places (wgs.plan/1 adapter)

Closed object key sets validated (unknown -> `UNKNOWN_FIELD`, missing ->
`MISSING_FIELD`, wrong type -> `INVALID_TYPE`):
- plan top: `plan_schema, provenance, region, features, summary, canonical_hash`;
- provenance: all 13 keys; `units` exact 3 keys; `dependencies` exact
  `materials, assets`; `materials` exact `catalog_source, catalog_sha256`;
  `assets` must be string `"none"` or array of non-empty strings (int 123
  rejected);
- region: `region_id, bounds_mm, cell_size_mm, elevation_profile`; bounds exact
  `min,max`; elevation exact `kind,base_z_mm`;
- feature: 10 required keys plus optional `description`; shape closed per kind
  (`box: kind,min,max`; `disc: kind,center,radius_mm`; `route: kind,bounds,waypoints_mm`,
  bounds `min,max`); feature provenance exact 9 keys, origin enum and values
  consistent with plan provenance (`PROVENANCE_MISMATCH`);
- material_ref exact 5 keys; properties exact 6 columns (extra -> `UNKNOWN_FIELD`);
  category/phystype strings; numeric fields finite numbers, not bool;
- asset_ref exact `ref,status` when non-null;
- summary exact `feature_count,by_layer,by_kind`.

Deliberately open: plan feature `params` remains an open object (not declared
closed in schema), but all nested numeric values are walked for non-finite and
known length/temperature keys are type-checked; future extension fields need
schema+validator agreement. Exact decision documented here because previous
schema files did not mark feature/provenance closed.

## 4. Invalid/adversarial cases covered (R03 tests)

- `1e999` / `-1e999` top-level and nested -> `NON_FINITE_NUMBER` with path;
- literal `NaN`/`Infinity`/`-Infinity`, nested duplicate keys;
- bool seed/limits/position/count in recipe; bool plan seed after rehash;
- unknown fields in plan/provenance/dependencies/feature/provenance/shape/
  material_ref/properties/asset_ref;
- invalid `dependencies.assets=123`; invalid material numeric/bool; programmatic
  non-finite plan fails closed; snapshot bool revision/forged structures;
- CLI refusal exit 2 without partial projection.

Golden plan/projection bytes and hashes are unchanged (`mixed_lab` plan
`f2aa4dc7...`, projection `7a00104b...`); old golden files were not rewritten.
Schema documentation files (`tools/wgs/schemas/*.json`) remain companion
description; no golden bytes altered. Checksum/canonical hash is integrity, not
signature/authority (see `HASH-AUTHORITY.md`).
