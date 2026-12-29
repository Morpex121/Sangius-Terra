# WGS-TERRALAB-READONLY-ADAPTER-1 — REPORT

## 1. Итоговый вердикт и статусы

Локальный итог: **`WGS_READONLY_ADAPTER_PARTIAL_LOCAL`**. Reference-проекция,
координаты/границы, material validation, golden/input invariance и scope
доказаны; native type/native read-only/GEN-1 проверки **NOT RUN**, потому что
безопасный изолированный UE build/harness недоступен (активны чужие
`UnrealEditor` PID 15904, `LiveCodingConsole` PID 14380, `MSBuild` PID
2760/8852; в `Game-WGS` нет `Game/Binaries`/`Game/Intermediate`), а
подделывать native интеграцию запрещено. `WGS_READONLY_ADAPTER_VERIFIED_LOCAL`
не заявляется. Это локальная проверка исполнителя, не independent acceptance.

| Статус | Значение | Причина / evidence |
|---|---|---|
| `WGS_FOUNDATION_REGRESSION` | **PASS** | T01–T17 17/17 PASS; golden bytes/hashes неизменны; `mixed_lab = f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d`; `tools/wgs/evidence/terralab_adapter_result.json` |
| `WGS_REFERENCE_TERRALAB_PROJECTION` | **PASS** | pure adapter `wgs_ref/terralab_projection.py`; A02/A03/A04/A05/A06/A07 PASS (reference scope) |
| `WGS_NATIVE_TYPE_MAPPING` | **NOT RUN** | нет изолированного UE build/harness; C++ файлы не добавлялись; foreign editor/build active |
| `WGS_NATIVE_READONLY_EXECUTION` | **NOT RUN** | то же; A09 NOT RUN |
| `WGS_FEATURE_COVERAGE` | **PARTIAL** | все 15 features mixed_lab и provenance учтены ровно один раз (reference PASS), но native: 0 MAPPED, 1 DESCRIPTOR_ONLY, 14 UNSUPPORTED |
| `WGS_COORDINATE_BOUNDARY_MAPPING` | **PASS** (reference) | A03/A04 PASS: exact mm→cm/m, sign/±1mm/floor chunk, negative coords, half-open ownership, spanning shared_spring, A/B order invariance; native type execution NOT RUN |
| `WGS_MATERIAL_MAPPING` | **PARTIAL** | reference field projection + pinned CSV validation/units/rows PASS (A06); native `UMaterialData` type check NOT RUN; SPF file hash divergence unresolved |
| `WGS_CATALOG_AUTHORITY_RESOLVED` | **NOT RESOLVED** | Game CSV `cc40118c...` vs SPF pinned copy `4d1e1bbb...`; 6 rows equal = evidence only for those rows, no unification/ratification |
| `WGS_GEN1_WORLD_FOLD_INVARIANCE` | **NOT RUN** | нет безопасного изолированного UE пути; Python `check_world.py` PASS не подменяет реальный GEN-1 C++ тест |
| `WGS_NO_PRODUCTION_MUTATION` | **PASS (scoped)** | изменения только в `tools/wgs/**` и `Game/docs/WGS-TERRALAB-READONLY-ADAPTER-1/**`; `Game/Source,Content,Config,Saved,docs/data,tools/ue` не изменены; pinned input hashes pre/post равны; saves не читались; `check_world.py` переписал только байт-идентичный `zone_raster_hash.txt` |
| `WGS_CROSS_PLATFORM_CANONICAL_HASH` | **NOT RUN** | фактических прогонов на других платформах не было; только одна среда CPython 3.14.7 Windows |
| `WGS_REAL_WORLD_SAVE_INTEGRATION` | **NOT RUN** | сейвы/ZoneDisk/UZoneStateSubsystem не вызывались |
| `WGS_WMS_RUNTIME_INTEGRATION` | **NOT RUN** | WMS-01A — draft candidate NOT RATIFIED (`wms_contract_ratified=false`), API не реализовывался |
| `WGS_SPF_RUNTIME_INTEGRATION` | **NOT RUN** | только чтение pinned SPF blob read-only; SPF runtime/plugin не вызывался |
| `WGS_SAR_INTEGRATION` | **NOT RUN** | SAR не вызывался; `SAR_SCHEMA_MATCH=false` (наблюдаемое состояние с пином `20b3162c...`) |
| `WGS_LOD_INTEGRATION` | **NOT RUN** | LOD/SIM-LOAD runtime не трогались |
| `WGS_ASSET_LIBRARY_INTEGRATION` | **NOT RUN** | контракта нет; только explicit placeholder diagnostics |
| `WGS_UE_RUNTIME_INTEGRATION` | **NOT RUN** | UE/UBT/editor/Monolith MCP не запускались |
| `production_generation_enabled` | **false** | flags в evidence/gates |
| `automatic_world_mutation` | **false** | flags |
| `actuator_grant` | **NONE_IN_THIS_GATE** | flags |
| `automatic_actuator` | **false** | flags |
| `master_merge` | **false** | только ветка WGS |
| `wms_contract_ratified` | **false** (наблюдаемое) | WMS-01A docs: NOT RATIFIED / NOT IMPLEMENTED / NO RUNTIME INTEGRATION |
| `SAR_SCHEMA_MATCH` | **false** (наблюдаемое, pin `20b3162...`) | не менялось, не присваивалось |

## 2. Baseline, worktree, commit, diff scope

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-WGS`
- Ветка: `terralab/wgs-genesis-foundation-1`
- Baseline WGS: `09ce29ebd5f9226a2bf22abf1dc0db677950826c` (ancestor проверен);
  исходный Game baseline: `9058f15d63cf09731f010c7a13bc63494ad06069`.
- Итоговый commit: один атомарный commit только с файлами этого гейта; точный
  hash — `git -C C:/Users/Hasee/Desktop/projekt/Game-WGS log -1` (указан в
  ответе владельцу; hash нельзя вписать в тот же commit без его изменения).
- Diff scope (A10): только `tools/wgs/**` и
  `Game/docs/WGS-TERRALAB-READONLY-ADAPTER-1/**` (плюс изменённый
  `tools/wgs/tests/test_wgs.py` только в списке разрешённых префиксов T17 для
  новой docs-папки; golden/планы/реестры не менялись). C++ файлы,
  production call sites, `Game/Source|Content|Config|Saved|docs/data`,
  `tools/ue`, `Game.uproject` — без изменений. Untracked/ignored чужие файлы
  не трогались.

## 3. Что реализовано

- **Аудит/матрица:** `AUDIT.md`, `MAPPING-MATRIX.md` — реальные объявления и
  call sites `StTerrain::HeightCm/BuildChunkMesh/HashChunk/BuildWaterDescriptors`,
  `StTerrainLod::ClassifyChunk/MakeLodParams`, `AStTerrainWorld`,
  `StTerrainZones/Scatter/WaterBridge`, `UMaterialData::ImportFromRow`,
  `MaterialVisualResolver`, подтверждённые единицы/координаты, pins и хеши
  (`tools/wgs/evidence/adapter_source_manifest.json`).
- **Reference-адаптер:** `tools/wgs/wgs_ref/terralab_projection.py` —
  чистая проекция `wgs.plan/1 -> wgs.terralab.projection/1`; fail-closed
  валидация plan/hash/schema/features/coordinates/region; exact mm→cm/m
  decimal strings; floor chunk coords; half-open ownership + combine
  collection; material pin/row hash/property/type/unit validation against
  `Game/docs/data/materials.csv`; material field projection к
  `UMaterialData::ImportFromRow`; explicit unmapped/diagnostics для каждого
  feature; никаких мутаций.
- **CLI/runner:** `tools/wgs/run_terralab_adapter.py` (`project`, `golden`,
  `selftest`).
- **Fixtures/golden:** `tools/wgs/fixtures/spf_pinned_material_rows.json`
  (read-only snapshot 6 строк из SPF pin `4333410`),
  `tools/wgs/fixtures/adapter_negative_region.json`,
  `tools/wgs/fixtures/terralab_projection_expected.json` (hand-authored
  ожидания), `tools/wgs/golden/terralab/*.projection.json` + manifest.
- **Тесты:** `tools/wgs/tests/test_terralab_adapter.py` (A01–A08, A10);
  `tools/wgs/tests/test_wgs.py` (T01–T17 regression).
- **Evidence:** `tools/wgs/evidence/preflight_adapter_baseline.json`,
  `adapter_source_manifest.json`,
  `tools/wgs/evidence/terralab_adapter_result.json`.
- **Документы:** этот REPORT, AUDIT, MAPPING-MATRIX, CONTRACT,
  `wgs-terralab-adapter-gates.json`.

## 4. Команды воспроизведения, exit codes, test counts

Из `C:/Users/Hasee/Desktop/projekt/Game-WGS`:

```powershell
python tools/wgs/run_terralab_adapter.py selftest
python tools/wgs/run_terralab_adapter.py golden
python tools/wgs/run_terralab_adapter.py project tools/wgs/golden/mixed_lab.plan.json --out C:/Temp/mixed.projection.json
python -m unittest discover -s tools/wgs/tests -p test_wgs.py -v
python -m unittest discover -s tools/wgs/tests -p test_terralab_adapter.py -v
python Game/docs/data/world/check_world.py
```

Фактический прогон `run_terralab_adapter.py selftest`: **26 tests OK** (17
foundation T01–T17 + 9 adapter A01–A08/A10), exit code 0, длительность
наблюдаемых прогонов ~23.8–48.7 c (в `terralab_adapter_result.json`
сохранены per-test `elapsed_ms`); A09 отдельно записан как **NOT RUN**. `project` на валидном плане: exit 0;
на отказе: exit 2, JSON `{"ok":false,"diagnostics":[...]}`, projection-файл
не публикуется. `check_world.py`: exit 0 (`PASS`).

## 5. Матрица A01–A10

| Проверка | Статус | Evidence / суть |
|---|---|---|
| A01 foundation regression + golden | **PASS** | subprocess T01–T17 17/17 OK; golden manifest/bytes/hashes совпали; mixed_lab hash `f2aa4dc7...` неизменен; hand-authored `golden_expected.json` сверен в preflight (executor-local) |
| A02 determinism проекции | **PASS** | in-process + separate process (`PYTHONHASHSEED` изменён) дают identical canonical bytes/hash; golden projection files совпадают; mixed_lab projection_hash `7a00104bbb80591ddba7bbdfe0f9910f384e1c7c76807b05ffc4fec368461b6e`; межплатформенность не заявлена |
| A03 mm/cm/sign/±1mm/origin/precision | **PASS** | hand-authored `mm_cases` (0, ±1, ±10, ±11, 31999, 32000, -32000, -32001) → expected cm/m/chunk; floor vs truncation; negative region fixture (`-1 mm → "-0.1" cm`, chunk -1, base_z `"-0.5"`) |
| A04 boundary/spanning/order | **PASS** | `shared_spring` только в region_b, owner region_b, bbox `[5200..6800]` пересекает region_a; ownership cases + swapped order; combine A/B vs B/A same collection_hash; duplicate combine -> `DUPLICATE_FEATURE_OWNERSHIP`; overlapping regions -> `OWNERSHIP_AMBIGUOUS` |
| A05 feature/provenance/geometry/materials | **PASS (reference accounting; native coverage PARTIAL)** | 15/15 IDs exactly once, provenance 1:1, source_feature_sha; water bounds cm, terrain_step box/height, obstacle geometry/material, route 24 waypoints/clearance; `AUTHOR_EXCLUSIONS_NOT_IN_PLAN`, `ASSET_PLACEHOLDERS_UNRESOLVED`, `NO_NATIVE_APPLY_PERFORMED`; water/metal/boundary regression counts |
| A06 materials | **PASS (reference validation)** | valid refs/pins/rows/units per `terralab_projection_expected.json`; Water/Granite/Basalt/Copper/Quartz/Loam; SPF 6-row equality evidence + hash divergence warning; unknown ID, tampered row hash, incompatible pin, local fixture, missing row, category/phystype mismatch, unit/type mismatch — все fail-closed без fallback |
| A07 invalid/unknown/overflow | **PASS** | structured diagnostics for plan schema/source versions/unit/kind/layer/shape/coord type/overflow/outside-region/route/malformed/hash; CLI refusal exit 2 без partial projection file |
| A08 golden/world inputs/check_world | **PASS для CSVs/golden**; GEN-1 native **NOT RUN** | golden & manifest hashes unchanged; preflight input hashes unchanged pre/post; `check_world.py` PASS: seed=1337, raster hash `12188749168393421555`, anchors 10/0 fails, water 3/0 fails, materials 5286; реальный GEN-1/world-fold C++ тест не запускался (нет безопасного изолированного пути) |
| A09 native C++ harness + UE automation | **NOT RUN** | harness не добавлялся; foreign `UnrealEditor`/`LiveCodingConsole`/`MSBuild` active; `Game-WGS` без `Game/Binaries`/`Game/Intermediate`; native type mapping/native read-only execution NOT RUN |
| A10 scope/pre-post | **PASS** | git diff/status только allowed prefixes; no production C++/content/save changes; pinned input hashes unchanged; preflight HEAD `09ce29eb...`; worktree после commit чистый |

## 6. Реальные метрики/хеши

- Catalog: Game `Game/docs/data/materials.csv`, 5286 строк, SHA-256
  `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1`.
- SPF pinned `433341086bc3736dafd903958c085bda9c60a774`:
  `Data/Materials/materials.csv` SHA-256 `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69`;
  `schema.json` SHA-256 `e2fed2fa6cd0d99754052413ac685872bab2bf2db18bc686b8f2afb4b33417f7`.
- Golden plans: `water_lab a62935aa...`, `metal_lab fc12833f...`,
  `mixed_lab f2aa4dc7...`; boundary A `64a5d097...`, B `2610f8ff...`.
- Projections (hash):
  - mixed_lab `7a00104bbb80591ddba7bbdfe0f9910f384e1c7c76807b05ffc4fec368461b6e`
    (15 features: 1 DESCRIPTOR_ONLY, 14 UNSUPPORTED);
  - water_lab `9ad81e396719b143243141a70cf3614c259832ddfc969c8b1e69f0af7120eb7e`
    (10: 1 DESCRIPTOR_ONLY, 9 UNSUPPORTED);
  - metal_lab `f629074b9a20084e9a559bf0a239db5439cda0e420d92744a7a8dbcd14d92d41`
    (10: 10 UNSUPPORTED);
  - boundary region_a `6325d85179b8333650c9f67b0176b4424944c1a8d195e1fc04f52cec93370d4b`
    (4 UNSUPPORTED), region_b
    `90c69d992a6d1fa5de3994324eedbb5bbcd73698750fc5b36b8dc3b6b06a38ef`
    (5: 1 DESCRIPTOR_ONLY, 4 UNSUPPORTED);
  - boundary collection hash — в
    `tools/wgs/golden/terralab/golden_manifest.json`.

## 7. Ограничения и незакрытые зависимости

- **Native часть:** `WGS_NATIVE_TYPE_MAPPING`, `WGS_NATIVE_READONLY_EXECUTION`,
  `A09`, `WGS_GEN1_WORLD_FOLD_INVARIANCE` — NOT RUN. Нужен изолированный
  build/test harness (свой build output, без чужих editor/UBT/DDC) или
  отдельный owner-approved UE gate.
- **Feature semantics:** только `water_body` имеет частичный реальный
  descriptor (`StTerrain::FWaterVolumeDescriptor`), и то с disc→bbox,
  потерями depth/temp/material и без SPH/REST body. Surface/terrain_step/
  объекты/obstacles/route не имеют native типа — UNSUPPORTED и честно
  сохранены только в reference projection. Полная карта TerraLab не получена.
- **Author exclusions** не входят в `wgs.plan/1`; проекция фиксирует это
  warning-диагностикой.
- **Материалы:** каталог Game и SPF-копия имеют разные file-hash; 6
  проверенных строк совпали только как evidence; `WGS_CATALOG_AUTHORITY_RESOLVED
  = NOT RESOLVED`, нужен единый ратифицированный резолвер/пин.
- **WMS:** WMS-01A — draft candidate; `wms_contract_ratified=false`; никакого
  WMS API/namespace/revision/virgin/commit протокола параллельно не создано.
  Реальное применение проекции заблокировано до ратификации WMS и native
  контракта.
- **Cross-platform:** canonical hash проекции проверен только на CPython
  3.14.7 Windows; межплатформенная битовая идентичность не доказана.
- **Asset Library:** контракта нет; placeholders не разрешаются.
- **SAR/SPF/LOD/UE runtime:** NOT RUN; `SAR_SCHEMA_MATCH` остаётся
  наблюдаемым `false`, не присваивается.

## 8. Что готово к следующей сборке / что требует решения владельца

Готово к последующей сборке:
- reference-проекция и её canonical формат/тесты (`terralab_projection.py`,
  golden projections, `terralab_projection_expected.json`);
- координатная политика mm→cm/m/floor/half-open и ownership helper;
- material validation/field projection с пинами и fail-closed тестами;
- reproducible runner/fixtures/evidence и mapping matrix.

Требует решения владельца:
1. Изолированный UE build/test harness (или выделенный слот сборки без чужих
   editor/MSBuild) для native type mapping, native read-only execution и GEN-1
   invariance.
2. Рatification WMS-01A / будущего контракта namespace/revision/virgin/commit
   до любого реального применения.
3. Единый авторитетный пин/резолвер материала Game <-> SPF
   (`WGS_CATALOG_AUTHORITY_RESOLVED`).
4. Контракты/владельцы для native-представления surface/terrain_step/
   фиксированных объектов/obstacle/route и для recipe exclusions (вне
   `wgs.plan/1`).
5. Разрешение на любые Asset Library placeholder-ссылки/контракт.

Следующий единый шаг рекомендует владелец после независимого аудита; по
технической готовности наиболее узкий следующий гейт — безопасный
изолированный WGS native harness gate для type-mapping/read-only execution
без общего editor/build output, с последующим согласованием WMS-контракта.
