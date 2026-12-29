# WGS-REFERENCE-REMEDIATION-1 — REPORT

## 1. Verdict

**`WGS_REFERENCE_REMEDIATION_VERIFIED_LOCAL`** — reference-ядра исправления
R01–R03/R05–R07 доказаны локально, R04 передан как отдельный
**CONTRACT_CANDIDATE (NOT RATIFIED / NOT INTEGRATED)**. Это executor-local
самопроверка, **не независимая приёмка**. Предыдущий гейт
`WGS_NATIVE_READONLY_HARNESS` остаётся **`WGS_NATIVE_READONLY_HARNESS_PARTIAL_LOCAL`**
(N02–N06/N09 не выполнены; native harness source-only не изменился).

Baseline WGS `44402056ccc997db28e4f7bd404eb3369bb2df75`; Game baseline
`9058f15d63cf09731f010c7a13bc63494ad06069`. Worktree
`C:/Users/Hasee/Desktop/projekt/Game-WGS`, ветка
`terralab/wgs-genesis-foundation-1`. Все новые проверки/evidence — в
`tools/wgs/evidence/remediation_*.json` (старые evidence не перезаписаны:
`old_evidence_byte_identical_to_baseline=true`). Итоговый commit — один
атомарный commit reference-remediation (hash в ответе владельцу / `git log -1`);
worktree после commit чистый.

## 2. R01–R07 и N02–N06/N09

| Check | Статус | Фактические команды / результаты / evidence |
|---|---|---|
| R01 preflight/baseline | **PASS** | `remediation_baseline.json`: baseline 31 tests OK (73.43 s), `run_wgs.py selftest` exit 0, `run_terralab_adapter.py selftest` exit 0, `native_harness_runner.py preflight` exit 0, `check_world.py` exit 0 PASS; protected hashes changed=[]; old evidence preserved. Findings F-NH-01..08 reproduced. Golden mixed plan `f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d`, projection `7a00104bbb80591ddba7bbdfe0f9910f384e1c7c76807b05ffc4fec368461b6e`. |
| R02 F-NH-04 memory | **PASS** | `world_memory.py` lifecycle/availability split; `set_region_state` only availability fault overlay, virgin only via `declare_virgin` for new identity; snapshot importer closed consistency validation (virgin-with-history, duplicate identity, tombstones, history/revision, pins rejected `STORE_CORRUPT`). Tests: R02×2 PASS; `remediation_r02_transition_evidence.json`; `TRANSITION-MATRIX.md`. Original generated→virgin→apply now refused with snapshot unchanged. |
| R03 F-NH-01/02/03 strict | **PASS** | `errors.py` finite walk rejects `1e999`/`-1e999` nested with path; literal NaN/Infinity; duplicate keys; valid scientific notation preserved. Adapter closed validation for plan/provenance/dependencies.assets/feature/provenance/shape/material/asset/summary; bool seed rejected; unknown fields rejected after valid rehash; CLI exit 2 no partial projection. Tests R03×2 PASS; `STRICT-INPUT.md`. |
| R04 F-NH-06 exclusions | **CONTRACT_CANDIDATE_PASS_NOT_RATIFIED** | Candidate `wgs.exclusions.manifest/1` + isolated validator `tools/wgs/wgs_ref/exclusions_candidate.py` + schema/fixtures/vectors; `x` candidate module not imported by planner/apply; plan/projection bytes unchanged; warning `AUTHOR_EXCLUSIONS_NOT_IN_PLAN` stays. Positive + 3 negative fixtures + negatives pass. `EXCLUSIONS-CONTRACT-CANDIDATE.md`; `remediation_r04_exclusions_report.json`. |
| R05 F-NH-07 water guard | **PASS (reference guard + candidate; production NOT fixed)** | `terralab_eligibility.py`: physical apply always false; disc→bbox lossy/missing depth/temp/material/catalog unresolved/WMS required/unknown mapping rejected; inspection/broad-phase bbox allowed; hypothetical shape-preserving contract still `production_authorized=false`. Independent numeric: π·1.5²=`7.0685834705770345` m² vs AABB `9.0` m², excess `4/π−1=0.27323954473516276` (~27.32395%) at flat same depth/density (not universal). Golden plan/projection unchanged, DESCRIPTOR_ONLY=1, MAPPED=0. `WATER-SHAPE-CONTRACT-CANDIDATE.md`; `remediation_r05_water_eligibility.json`. |
| R06 hash≠authority | **PASS (documented/observed)** | `HASH-AUTHORITY.md`: Game catalog `cc40118c...`, SPF pin `433341086...`, SPF blob `4d1e1bbb...`; 6 equal rows evidence only; `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`; WMS-01A observed `d23d46...` NOT RATIFIED (`wms_contract_ratified=false`), WMS-01B `86cd310d...`; SAR `20b3162...`, `SAR_SCHEMA_MATCH=false`; no ResolveMaterial/unification; checksum integrity not signature/authority (forged recomputed checksum demonstration in R06 test). |
| R07 regression/evidence/scope | **PASS (scoped)** | `remediation_runner.py verify` exit 0: **41 tests OK** (31 existing + 10 new R02–R07), 30.21 s; `check_world.py` exit 0 expected seed=1337/raster hash `12188749168393421555`/anchors 10/0 fails/water 3/0 fails; protected hashes before/after changed=[]; outside_allowed_scope=[]; old evidence git-untouched; golden hashes unchanged; `remediation_scope.json`, `remediation_result.json`, `remediation_test_run.log`. |
| N02 native compile | **BLOCKED / NOT RUN** | Optional native follow-up not attempted; `remediation_native_blocker_check.json`: worktree runtime dirs absent, no allocated isolated slot/shared DDC risk, MSBuild nodes observed; source-only harness remains uncompiled. |
| N03 | **NOT RUN** | Native read-only execution not run (same blocker). |
| N04 | **NOT RUN** | Native coordinate test not run (same blocker). |
| N05 | **NOT RUN** | Native material import not run (same blocker). |
| N06 | **NOT RUN** | Real GEN-1/world-fold C++ tests not run; `check_world.py` is not a substitute. |
| N09 | **BLOCKED** | Build isolation not achieved; no build attempted; no global config changes. |

Flags: `production_generation_enabled=false`, `automatic_world_mutation=false`,
`actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`,
`master_merge=false`, `WGS_CATALOG_AUTHORITY_RESOLVED=NOT RESOLVED`,
`WGS_REAL_WORLD_SAVE_INTEGRATION=NOT RUN`, `WGS_WMS_RUNTIME_INTEGRATION=NOT RUN`,
`WGS_SPF_RUNTIME_INTEGRATION=NOT RUN`, `WGS_SAR_INTEGRATION=NOT RUN`,
`WGS_LOD_INTEGRATION=NOT RUN`, `WGS_ASSET_LIBRARY_INTEGRATION=NOT RUN`,
`WGS_UE_RUNTIME_INTEGRATION=NOT RUN`; `wms_contract_ratified=false`,
`SAR_SCHEMA_MATCH=false` (наблюдаемые read-only, не изменены).

## 3. F-NH dispositions

| Finding | Disposition | Remaining risk / precise note |
|---|---|---|
| F-NH-01 parser exponent overflow | **FIXED** | `1e999`/`-1e999`/nested -> `NON_FINITE_NUMBER` path; valid scientific notation preserved; no clamp. |
| F-NH-02 adapter bool seed | **FIXED** | strict `INVALID_SEED`; valid rehash cannot bypass. |
| F-NH-03 unknown fields/assets | **FIXED** | closed places reject `UNKNOWN_FIELD`/`INVALID_TYPE`; feature params remains documented open object with finite walk. |
| F-NH-04 generated→virgin reset | **FIXED (reference)** | availability setter cannot target virgin/generated; importer rejects virgin-with-history/inconsistency; in-memory only, no disk durability/authority; candidate `/2` external anchor still future. |
| F-NH-05 hash not authority | **MITIGATED_REFERENCE / DOCUMENTED** | integrity vs trusted expected bytes only; recomputed checksum forgery still possible; no WMS authority claimed. |
| F-NH-06 exclusions absent | **CONTRACT_CANDIDATE** | manifest candidate not ratified/integrated; `/1` remains unproven for exclusions; open owner questions (mandatory manifest, touch policy, capsule semantics, attestation). |
| F-NH-07 water geometry | **MITIGATED_REFERENCE / CONTRACT_CANDIDATE** | reference eligibility denies physical apply; production Bridge/Terrain untouched; exact shape/depth/temp/material contract candidate open; disc→bbox not equivalence. |
| F-NH-08 UE native blocker | **BLOCKED** | N02–N06/N09 pending isolated owner-allocated slot; previous gate stays PARTIAL_LOCAL. |

## 4. Artifacts

- Code: `tools/wgs/wgs_ref/errors.py`, `world_memory.py`,
  `terralab_projection.py` (remediated); new
  `tools/wgs/wgs_ref/exclusions_candidate.py`,
  `tools/wgs/wgs_ref/terralab_eligibility.py`;
  `tools/wgs/remediation_runner.py`;
  `tools/wgs/tests/test_reference_remediation.py`.
- Schemas/fixtures: `tools/wgs/schemas/wgs-exclusions-manifest.schema.json`;
  `tools/wgs/fixtures/exclusions_candidate/{mixed_lab.manifest.json,
  neg_water_overlap.manifest.json, neg_boundary_touch.manifest.json,
  neg_route_cross.manifest.json, expected.json}`.
- Evidence (new, old evidence preserved): `tools/wgs/evidence/remediation_baseline.json`,
  `remediation_result.json`, `remediation_test_run.log`,
  `remediation_r02_transition_evidence.json`,
  `remediation_r04_exclusions_report.json`,
  `remediation_r05_water_eligibility.json`, `remediation_scope.json`,
  `remediation_native_blocker_check.json`.
- Docs: this `REPORT.md`, `TRANSITION-MATRIX.md`, `STRICT-INPUT.md`,
  `EXCLUSIONS-CONTRACT-CANDIDATE.md`, `WATER-SHAPE-CONTRACT-CANDIDATE.md`,
  `HASH-AUTHORITY.md`, `wgs-reference-remediation-gates.json`.
- Scope test updates (pointwise): T17/A10/run_wgs/native scope allow the new
  `Game/docs/WGS-REFERENCE-REMEDIATION-1/` docs prefix; exact test-only C++
  harness file untouched/not recompiled.

## 5. Source-only vs compiled/executed

- **Executed:** Python reference/adversarial tests 41/41 PASS; `check_world.py`
  PASS; no UE/editor/automation process started; no WMS/SPF/SAR/LOD/asset/save.
- **Compiled:** none; native C++ harness stays source-only, N02/N09 BLOCKED,
  N03–N06 NOT RUN.
- **Not changed:** production C++/Terrain/WaterBridge/physics, Build.cs/targets/
  config, Content, user saves, Game/SPF catalogs, WMS/SAR/LOD/Asset contracts.

## 6. Next gate recommendation (not started automatically)

Owner decides: (1) authorize an isolated UE build slot for previous native
harness N02–N06/N09 (exact checklist in `HARNESS.md`/native blockers), and
(2) ratify or revise candidate exclusion manifest + water shape-aware
contract; optional reference `/2` snapshot authority anchor for WMS is future
owner work. No further layers/migration/production generation in this gate.
