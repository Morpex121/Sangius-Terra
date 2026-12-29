# MATERIAL-RECONCILIATION — M02 candidate (NOT RATIFIED)

Status: **candidate evidence only**; `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`.
No catalog file was modified, no new SPF pin was issued, no third catalog was
created. Machine evidence: `tools/wgs/evidence/materialization_material_reconciliation.json`.
Code: `tools/wgs/wgs_ref/material_reconciliation.py`.

## 1. Pinned sources and exact read method

| Source | Pin | Actual SHA-256 | Read method |
|---|---|---|---|
| Game catalog `Game/docs/data/materials.csv` | Game baseline `9058f15d63cf09731f010c7a13bc63494ad06069` | `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1` (1,611,586 bytes, 5286 rows) | worktree file read-only, pinned hash check |
| SPF catalog `Data/Materials/materials.csv` | SPF pinned commit `433341086bc3736dafd903958c085bda9c60a774` | `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69` (1,606,299 bytes, 5286 rows) | `git -C SangiusPhysicsFramework show 43334108...:Data/Materials/materials.csv` immutable blob only |
| SPF schema `Data/Materials/schema.json` | same SPF pin | read from immutable blob | `git show`, 38 column definitions/units |
| SPF metadata `Data/Materials/catalog-metadata.json` | same SPF pin | read from immutable blob | `git show`; source commit `de595b56...`, row_count 5286 |

New SPF HEADs were not inspected as authority; the historical pin is reference
evidence only. `git cat-file -t 43334108...` verified in the SPF repository.

## 2. Full catalog comparison (all 5286 rows x 38 columns)

- ID set: equal; 5286 unique IDs each; **0 duplicate IDs** in both; ID order
  equal; only-in-Game `[]`, only-in-SPF `[]`; ragged/missing-id rows 0.
- Schema: 38 columns, exact same column names and order in both files; matches
  SPF schema header.
- Raw values: **0 raw field mismatches** across all 5286x38 cells; 0 typed
  numeric mismatches across populated numeric fields; 0 category/phystype
  mismatches; 0 thermal/mechanical mismatches (17 declared property columns).
- Byte difference: Game 1,611,586 bytes vs SPF 1,606,299 bytes; difference
  5287 bytes = `\r\n` (5287 CRLF, 0 lone LF) in Game vs LF-only (0 CRLF, 5287
  LF) in SPF, both UTF-8 BOM. After representation-only CRLF->LF normalization
  both are 1,606,299 bytes with identical SHA-256
  `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69`.
  Classification: **`REPRESENTATION_ONLY_LINE_ENDINGS`**; no value conversion
  or guessed normalization was applied to fields.
- Semantic mismatch: **0**. Byte difference, representation-only difference,
  semantic mismatch and uncomparable metadata are reported separately in the
  JSON diff.

## 3. Units comparison — honest PARTIAL

`comparison_status = ROWS_FULL_EQUAL_UNITS_PARTIAL`,
`full_material_comparison = PARTIAL`.

Reason: there is no ratified machine-readable Game unit schema; Game
`docs/MATERIALS-DATASET.md` is prose. SPF schema has 38 column entries:
21 explicit units, 12 unit-less (string/enum/flags/boolean), and **5 ambiguous
catalog units**: `elec`, `lifedrain`, `memory`, `timeres`,
`dielectric_strength` (`catalog unit` / `catalog conductivity class`). These
were **not** treated as equal to SI units and no values were converted.
All values were compared as raw strings; this makes row equality full while
unit-semantics equivalence remains PARTIAL and candidate-only.

## 4. Six actually used materials (separate check, not ratification)

| ID | Row SHA-256 (canonical row, Game=SPF) | category/phystype | density kg/m^3 | cp_solid J/(kg*K) | t_melt K | t_boil K |
|---|---|---|---|---|---|---|
| Water | `6220d36c...acc188` | Liquid/Water | 1000 | 2217 | 273 | 373 |
| Granite | `e265bdbef...729266` | Rock/Stone | 2700 | 769 | 1500 | 0 |
| Basalt | `cde77941...17a936` | Rock/Stone | 2950 | 852 | 1573 | 0 |
| Copper | `b0bb0607...1bfe170` | Metal/Metal | 8960 | 889 | 1358 | 0 |
| Quartz | `ac9a4aca...669b236` | Crystal/Crystal | 2650 | 479 | 1983 | 0 |
| Loam | `7469f53e...f9aeb18` | Soil/Soil | 1350 | 1177 | 1400 | 0 |

All six rows are raw-equal between Game and SPF, but equality is evidence only,
not authority. Actual ResolutionReceipts for these six rows have
`row_lookup_result=FOUND`, `authority_status=UNTRUSTED_AUTHORITY`,
`resolve_result=UNTRUSTED_AUTHORITY`, `runtime_grant=false`.

## 5. ResolutionReceipt candidate contract

Schema `wgs.material-resolution-receipt.candidate/1` fields:
`logical_material_id`, `source_authority_id`, `authority_policy_id`,
`authority_status`, `exact_version_schema_pin` (`schema_version`,
`schema_sha256`), `catalog_sha256`, `row_identity` / `row_sha256`,
`normalized_typed_fields` (typed value + unit per field), `row_lookup_result`,
`resolve_result`, `diagnostics`, `test_only`, `runtime_grant=false`.

Authority policy schema `wgs.material-authority-policy.candidate/1` requires an
explicit record (`policy_id`, `authority_id`, `ratification_state`,
`test_only` consistency, `schema_version`, `schema_sha256`, `catalog_sha256`,
`units`). A checksum or caller boolean is never authority. Distinct fail-closed
results proven by independent vectors: `MATERIAL_MISSING`,
`MATERIAL_DUPLICATE`, `SEMANTIC_CONFLICT`, `VERSION_MISMATCH`,
`CATALOG_HASH_MISMATCH` (forged catalog value with stale pin),
`UNTRUSTED_AUTHORITY` (no policy or boolean policy), `UNIT_MISMATCH`,
`UNKNOWN_UNIT`, `RESOLVED_TEST_ONLY` (only for an explicitly marked
`TEST_ONLY_NOT_RATIFIED` policy fixture), and the code path for
`RESOLVED_EXTERNALLY_RATIFIED` (no externally ratified fixture exists here).
No fallback, alias or new MaterialId was added.

**Authority verdict remains `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`.**
