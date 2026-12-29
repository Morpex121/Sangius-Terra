# SPF-MATERIAL-FUNCTIONS

Inspired by COMSOL Material Library properties and MOOSE Materials producer/consumer architecture. No COMSOL/MOOSE code or data copied.

## Reference findings

COMSOL public page: 20,706 materials, up to 50 key property functions, 240,449 property datasets; many properties temperature-dependent and typically piecewise polynomial; phases/variants; references and accuracy notes; Material Browser inspection. Closed commercial data — not a data source for SPF.

MOOSE Materials docs: `Material` objects declare/produce named properties and consumers get them; properties computed on demand, e.g. conductivity as function of current temperature during solve iterations; `computeQpProperties` per quadrature point; automatic-differentiation variants; optional properties; `isPropertyActive` lets costly property evaluation be skipped when unconsumed; stateful `old`/`older` properties increase memory; materials sorted by dependencies with cyclic-dependency error; interface/discrete materials.

## SPF property-function contract (proposed, not implemented)

Existing catalog `Data/Materials/materials.csv` (5286 rows) remains the authoritative baseline. Each row's scalar constants are valid Constant properties; no row is devalued or replaced.

A computed property is described by metadata:
- `property_id` / `kind`: constant | tabulated | piecewise | temperature_dependent | phase_dependent | composition_dependent | damage_dependent
- `unit` (explicit SI or declared source unit)
- `input_domain`: variable(s), units, allowed domain/range (e.g. T in K, phase, composition, damage)
- `valid_range`: min/max/validity conditions; out-of-range handling
- `provenance`: source/citation/author/commit/row; never anonymous
- `uncertainty`: explicit value/tolerance or `NOT_PROVIDED_BY_SOURCE` (never invented)
- `interpolation_policy`: nearest/linear/cubic/monotone/other, deterministic
- `extrapolation_policy`: forbidden (default) | clamp declared | error; default must be error/refuse rather than silent extrapolation
- `required_state_variables`: e.g. temperature, phase, solid fraction, composition fractions, damage
- `evaluation`: deterministic pure function returning value + unit + validity flags

Example (conceptual):
```json
{
  "id": "Copper.thermal_conductivity",
  "kind": "temperature_dependent",
  "unit": "W/(m*K)",
  "input_domain": {"temperature_K": [293.15, 1358.0]},
  "valid_range": {"temperature_K": [293.15, 1358.0]},
  "interpolation_policy": "linear",
  "extrapolation_policy": "refuse",
  "required_state_variables": ["temperature_K", "phase"],
  "provenance": {"material_id": "Copper", "source": "materials.csv row 414", "sha256": "..."},
  "uncertainty": "NOT_PROVIDED_BY_SOURCE"
}
```
(The example above illustrates metadata only; no temperature curve is invented.)

## Property families requested

- **Constant**: existing CSV scalar values; zero-overhead path.
- **Tabulated**: explicit knots/values with provenance and interpolation policy.
- **Piecewise**: segments with domain boundaries and continuity checks; MOOSE/COMSOL inspiration.
- **Temperature-dependent**: uses thermal state variable; must declare valid range; out-of-range refuses unless policy explicitly allows.
- **Phase-dependent**: discrete phase key (solid/liquid/gas/plasma) plus optional solid fraction.
- **Composition-dependent**: mixture fractions; mass-weighted vs volume-weighted must be declared; conservation check.
- **Damage-dependent**: damage scalar `[0,1]` / fracture state; must not exceed physical bounds; stateful if hysteretic.

## Integration rules

- Keep all 5286 materials readable through existing catalog/capability/MCP interfaces; constants remain usable without property-function engine.
- No fabricated dependencies: if a row has no temperature curve, capability reports DATA_MISSING, not guessed curve.
- Uncertainty and provenance mandatory for new functions; missing source uncertainty is explicitly reported.
- Evaluator must be deterministic, unit-checked, domain-checked; failed validity returns structured error/status (not silent extrapolation).
- On-demand evaluation and active-property skip (MOOSE pattern) are optional performance optimizations pending implementation; do not build a second physics engine.
- No COMSOL data/code import; no MOOSE code copy (LGPL-2.1 review before any reuse).

## SPF-MATERIAL-FUNCTIONS-1 implementation (2026-12-16)

Status: **IMPLEMENTED / CORE_VERIFIED** (isolated C++ evaluator + versioned extension + independent Python oracle; not UE runtime verified).

- Single evaluator: `Core/include/spf/PropertyFunctions.h`, `Core/src/PropertyFunctions.cpp`; CLI `spf-core property` / `python CLI/spf.py property`; MCP `material_property_evaluate`, `material_property_list`.
- Versioned extension layer: `Data/MaterialFunctions/property_functions.json` (`schema_version=1.0`, `extension_version=1.0.0`). Production entries are only catalog-derived constants/phase values (Copper kth/density, Water density/phase specific heat); no temperature curve is invented where source data has none.
- Supported deterministic kinds: `constant_catalog`, `constant`, `tabulated`, `temperature_dependent`, `piecewise`, `phase_dependent`, `composition_dependent` (mass/volume declared), `damage_dependent`; structured `OUT_OF_RANGE`/`MISSING_STATE_VARIABLE`/`DATA_MISSING`/`INVALID_STATE` results; default extrapolation refuses, explicit `clamp` is flagged.
- Synthetic family fixtures live only in `Tests/fixtures/material-functions-fixture.json` (`SYNTHETIC_TEST_FIXTURE_ONLY`) and are not production physical data.
- Verification: C++ `spf_property_tests.exe` 39/39; Python `Tests/test_material_functions.py`; independent `Core/python/spf/material_functions_oracle.py`; catalog remains 5286 rows/38 columns SHA `4d1e1bbb...`; boolean flags/flammable semantics unchanged. Evidence: `Evidence/material-functions.json`, `Evidence/property-functions-tests.txt`.
- Limits: core-only; no on-demand/active-property skip optimization or UE integration; all uncertainty remains `NOT_PROVIDED_BY_SOURCE` unless later sourced.

See also `SPF-ADAPTIVE-INDICATORS.md`.
