# WGS-INTEGRATION-READY-1 — Gate A freeze

**Status:** `GATE_A_FROZEN_LOCAL_REFERENCE`
**Scope:** freeze the existing WGS reference recipe/plan contract as the
foundation for the integration candidate. No new planner, DSL, recipe version
or golden fixture is introduced by this gate. No production/UE/C++/catalog
change is made.

## Frozen contract surface

- Reference package: `tools/wgs/wgs_ref/` (`planner.py`, `validation.py`,
  `canonical.py`, `streams.py`, `geometry.py`, `errors.py`, `exclusions_candidate.py`).
- Generator/module: `WGS_GENERATOR_VERSION = "wgs-ref-1.0.0"`,
  `WGS_MODULE_VERSION = "0.0.1"` (`tools/wgs/wgs_ref/__init__.py`).
- Recipe schema / ruleset / plan schema: `wgs.recipe/1`, `wgs.rules/1`,
  `wgs.plan/1`; projection `wgs.terralab.projection/1`, adapter
  `wgs-terralab-readonly-ref-1.0.0`.
- Three functionally different recipes built from the same components without
  core changes:
  - `water_lab` (`recipe_version 1.0.0`, 10 features, plan canonical hash
    `a62935aaeddf5d065446ad135ea4063041c74be4f3f900eeaa643b64b610700d`);
  - `metal_lab` (`recipe_version 1.0.0`, 10 features, plan canonical hash
    `fc12833fa7449d289ba9d12fdd52d66bf4d902b1c4d84b77548f56f812aed5fa`);
  - `mixed_lab` (`recipe_version 1.0.0`, 15 features, plan canonical hash
    `f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d`).
- Author exclusions remain the candidate `wgs.exclusions.manifest/1`
  validator (`CANDIDATE_NOT_RATIFIED`), bound to the plan hash; it is not
  silently promoted to a ratified authoring contract.

## Criteria, oracles and tolerances

Oracles are exact canonical hashes, exact stable IDs, exact status/code sets
and exact counts — no tolerance is relaxed. Repeatability is asserted within
the same Python/toolchain environment; **no cross-platform bitwise
determinism is claimed**. Byte-identical canonical bytes are required where
the existing tests compare `canonical_bytes`/files.

| Criterion | Oracle | Existing tests (unchanged) |
|---|---|---|
| Three different recipes validate and plan from same components | exact feature counts/kinds/materials/IDs/hashes | `T01`, `T16`, `A01`, `A05` |
| Repeatability and repeat request | identical canonical plan bytes in-process and new process; repeat apply is no-op | `T02`, `A02`, `A08`, `T10`, `M03` |
| Generation order/layer streams | independent stream ordering; fixed anchors unchanged by seed | `T03`, `T04`, `A04` |
| Stable IDs and conflicts | IDs unique/deterministic; duplicate/conflicting ID diagnosed | `T06`, `A05` |
| Boundaries/ownership | exact half-open boundary ownership, adjacent region partition, projection precision | `T05`, `A03`, `A04` |
| Unknown versions | unknown schema/ruleset/generator never rewrites existing region | `T15`, `A07`, `R03` |
| Invalid data and limits | hard limits/oversized input/invalid fields refuse with diagnostics, no partial plan | `T07`, `T08`, `R03` |
| Provenance | recipe id/version/sha256, seed, schema/ruleset/generator, plan hash and feature provenance bound | `T01`, `A05`, `T16` |
| Author exclusions | geometry/capsule/boundary checks and negative vectors; candidate status preserved | `T09`, `R04` |
| Protected baseline | golden/projection/catalog hashes unchanged | `T16`, `A08`, `R07` |

## Evidence

- Test command (old 49-test baseline, unchanged files):
  `python -m unittest tools/wgs/tests/test_wgs.py tools/wgs/tests/test_terralab_adapter.py tools/wgs/tests/test_reference_remediation.py tools/wgs/tests/test_materialization_contract.py tools/wgs/tests/test_native_harness_artifacts.py -v`
- Result: **49 tests OK, exit 0**, log
  `tools/wgs/evidence/integration_ready_gate_a_baseline_tests_49.log`
  (sha256 `4fbf6cee5ad5512852835ad976549ce409670920ab656f1c7df270d5565ec4d2`).
- Machine evidence: `tools/wgs/evidence/integration_ready_gate_a_freeze.json`.
- Protected inputs remain unchanged; no C++/Content/Config/catalog/save edits.

## Explicit non-claims

Gate A is local reference freeze only. It does not ratify material authority,
exclusion manifest, WMS contract, water shape contract, UE integration,
runtime execution or cross-platform determinism.
