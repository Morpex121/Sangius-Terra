# WGS-GENESIS-FOUNDATION-1 — REPORT

## 1. Итоговый вердикт и таблица статусов

Вердикт reference-гейта: **PASS в заявленном ограниченном scope** (архитектура,
исполняемый reference, инварианты и три рецепта доказаны; интеграционные
ограничения указаны честно). Production runtime, реальные сохранения, SPF/SAR/
LOD/asset runtime и играбельность локаций в PASS **не входят**.

| Статус | Значение | Доказательство / граница |
|---|---|---|
| `WGS_ARCHITECTURE_DEFINED` | **PASS** | `ARCHITECTURE.md`, `CONTRACT.md`, `wgs_ref/*` |
| `WGS_REFERENCE_GENERATION` | **PASS** | T01–T09, T16; `tools/wgs/evidence/result.json` |
| `WGS_DETERMINISM_REFERENCE` | **PASS** | T02 (в т.ч. новый процесс с другим `PYTHONHASHSEED`), T04, golden |
| `WGS_WORLD_MEMORY_CONTRACT_REFERENCE` | **PASS** | T10–T15, `wgs_ref/world_memory.py` — **только in-memory reference-модель**, не production persistence |
| `WGS_THREE_RECIPES_REFERENCE` | **PASS** | T01, T16; `tools/wgs/recipes/*.json`, `tools/wgs/golden/*.plan.json` |
| `WGS_EXISTING_TERRAIN_INTEGRATION` | **PARTIAL** | read-only аудит `Terrain/StTerrain*`, `docs/data/world/*`; `check_world.py` PASS; runtime-адаптера/кода в `StTerrain` нет |
| `WGS_REAL_WORLD_SAVE_INTEGRATION` | **NOT RUN** | реальные `Game/Saved`, `ZoneDisk`/`UZoneSaveGame` не читались/не писались |
| `WGS_SPF_INTEGRATION` | **PARTIAL** (только каталог read-only) | читается `Game/docs/data/materials.csv` с пином SHA-256 `cc40118c...`; API SPF не вызывался, физика не считается |
| `WGS_SAR_INTEGRATION` | **NOT RUN** | только аудит контрактов; SAR не вызывался, actuator-прав нет |
| `WGS_LOD_INTEGRATION` | **NOT RUN** | только декларативные kind/bounds; LOD/SIM-LOAD бюджеты не менялись |
| `WGS_ASSET_LIBRARY_INTEGRATION` | **NOT RUN** | контракта библиотеки не найдено; explicit placeholder policy |
| `WGS_UE_RUNTIME_INTEGRATION` | **NOT RUN** | UE/UBT/редактор/Monolith MCP не запускались |
| `production_generation_enabled` | **false** | `wgs-gates.json`, `tools/wgs/evidence/result.json` |
| `automatic_world_mutation` | **false** | планирование чистое; store только in-memory reference |
| `master_merge` | **false** | работа только в ветке `terralab/wgs-genesis-foundation-1` |

## 2. Worktree, ветка, commit

- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-WGS`
- Ветка: `terralab/wgs-genesis-foundation-1`
- Исходный HEAD Game (`master`): `9058f15d63cf09731f010c7a13bc63494ad06069`
- Итоговый commit: один атомарный commit только с файлами WGS; точный hash —
  `git -C C:/Users/Hasee/Desktop/projekt/Game-WGS log -1` (hash нельзя вписать
  в тот же commit без изменения его содержимого; он также указан в ответе
  владельцу). Merge в master не выполнялся.
- Изменённые пути (diff против базового commit): `tools/wgs/**`,
  `Game/docs/WGS-GENESIS-FOUNDATION-1/**`; чужие подсистемы и worktree не
  затронуты (проверка T17 + `python tools/wgs/run_wgs.py verify-scope`).
- В WGS worktree `git status` после commit чистый; `zone_raster_hash.txt`
  остался байт-идентичным после read-only запуска `check_world.py`.

## 3. Что найдено в существующей генерации и что переиспользовано

Подробно — `AUDIT.md`. Кратко:
- Найден существующий детерминированный террейн: `StTerrain::HeightCm`,
  `BuildChunkMesh`, `HashChunk`, `BuildWaterDescriptors`; зоны/высоты/scatter —
  `StTerrainZones*`, `StTerrainZoneHeight*`, `StTerrainScatter*`; LOD/фокус —
  `StTerrainLod*`, `AStTerrainWorld::UpdateFocus`; вода — descriptors-only +
  `StTerrainWaterBridge` (ядро держит один REST body); сохранение мира —
  `UZoneStateSubsystem`/`UZoneSaveGame`/`ZoneDisk` (SchemaVersion 1/2, footer
  `0x32444c57`, FNV32, temp+MoveFileEx, статусы
  Missing/Loaded/UnsupportedVersion/Corrupt/Dirty, quarantined-зоны, cut-
  tombstone по телам).
- Переиспользовано read-only: только **формат/идеи и каталог материалов**
  `Game/docs/data/materials.csv` (5286 строк, file SHA-256
  `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1`,
  `row_sha256` + снимок свойств в `material_ref`). `check_world.py` отдельно
  подтвердил текущие данные мира (`PASS`, raster hash
  `12188749168393421555`).
- Не переиспользовано и не изменено: код `StTerrain*`, `Materials/*`,
  `World/*`, `Runes/*`, SPF/SAR/LOD/asset подсистемы. Дублирования SPF/SPH/
  Chaos/WORLD-SAVE/SAR/LOD в WGS нет.
- Найденные пробелы: нет версионируемого декларативного рецепта региона,
  лимитов/author anchors/exclusions, логических ID с provenance, явного статуса
  `virgin`, ревизий/пина версий генератора, общего world/region namespace в
  сохранении, стабильного `ResolveMaterial` между Game и SPF, runtime-адаптера
  применения плана.

## 4. Что реально реализовано

- **Schema/контракт:** `wgs.recipe/1`, `wgs.rules/1`, `wgs.plan/1`,
  `wgs.memory-store/1`; машинно-читаемые companion JSON Schema
  (`tools/wgs/schemas/*.json`) + строгий самописный валидатор (unknown fields,
  duplicate JSON keys, NaN/Infinity, типы, единицы, лимиты, DAG слоёв,
  author conflicts, материал-ссылки). Только stdlib Python 3.14.7, без
  внешних зависимостей.
- **Reference-генератор:** `tools/wgs/wgs_ref/planner.py` — 4 явных слоя
  (`geography -> hydrology -> objects -> routes`), детерминированные SHA-256
  потоки по доменам, целочисленная геометрия mm, half-open владение на границе
  регионов, ограниченное размещение правил, A* маршрут вокруг исключений/воды/
  препятствий, канонический план + `canonical_hash`, логические ID и
  provenance каждого feature.
- **Три рецепта и canonical планы:** `tools/wgs/recipes/{water_lab,metal_lab,
  mixed_lab}.json`; golden-планы `tools/wgs/golden/*.plan.json`
  (`water_lab`, `metal_lab`, `mixed_lab`, `boundary_region_a/b`) + manifest +
  hand-authored `golden_expected.json`; сценарий двух смежных регионов
  `tools/wgs/fixtures/boundary_two_regions.json`; локальный explicit fixture
  каталога `tools/wgs/fixtures/material_catalog.fixture.json`.
- **Reference-модель памяти мира:** `tools/wgs/wgs_ref/world_memory.py` —
  virgin-only apply, fail-closed состояния, идемпотентный noop, edit/tombstone/
  history, stale revision, staged atomic swap + инъекция сбоя, пин версий,
  экспорт/импорт checksummed snapshot. Только в памяти; реальные сейвы Game
  не трогаются.
- **Runner/тесты/evidence:** `tools/wgs/run_wgs.py` (validate/plan/selftest/
  golden/verify-scope), `tools/wgs/tests/test_wgs.py` (T01–T17),
  `tools/wgs/evidence/result.json` (17/17 PASS).

## 5. Матрица тестов, команды, evidence

Команды воспроизведения (из корня `C:/Users/Hasee/Desktop/projekt/Game-WGS`):

```powershell
python tools/wgs/run_wgs.py selftest
python -m unittest discover -s tools/wgs/tests -p test_wgs.py -v
python tools/wgs/run_wgs.py validate tools/wgs/recipes/water_lab.json
python tools/wgs/run_wgs.py plan tools/wgs/recipes/mixed_lab.json --out C:/Temp/mixed.plan.json
python tools/wgs/run_wgs.py plan tools/wgs/fixtures/boundary_two_regions.json --region region_b --out C:/Temp/b.plan.json
python tools/wgs/run_wgs.py verify-scope
```

Evidence: `tools/wgs/evidence/result.json` (`all_pass=true`,
`status_counts={"PASS":17}`, фактический прогон ~16.2 c на Python 3.14.7).
Golden: `tools/wgs/golden/golden_manifest.json`, `golden_expected.json`.

| Тест | Статус | Что доказано |
|---|---|---|
| T01 три рецепта | PASS | schema/semantic validation, различающиеся корректные планы, ожидаемые counts/kinds/materials/fixed positions; local fixture честно помечен |
| T02 детерминизм | PASS | повтор в процессе и в новом процессе (`PYTHONHASHSEED` изменён): одинаковые canonical bytes/hash/ID |
| T03 seed | PASS | seed+1 меняет процедурные объекты/ID, фиксированные anchors не двигаются |
| T04 порядок/потоки | PASS | A/B и B/A одинаковы; изменение hydrology/geography не сдвигает objects; порядок объявления слоёв не влияет на resolved order/features |
| T05 граница регионов | PASS | shared_spring только в region_b (half-open владение), ID регионов дизъюнктны, процедурные точки не дублируются, combined 9 features |
| T06 ID | PASS | уникальность/формат ID; duplicate anchor -> `DUPLICATE_ID`; `IdRegistry` -> `ID_COLLISION`; повторный apply -> noop без дублей/ревизии; дубль ID в плане -> `PLAN_ID_DUPLICATE`, store не мутирован |
| T07 невалидный вход | PASS | неизвестный материал, OOB, единицы, версии, границы, отрицательный радиус, seed, идентификатор, неизвестные/отсутствующие поля, generator, anchor ref, placeholder, asset, цикл слоёв, duplicate JSON key, NaN/Infinity — все отклонены с code/path/message/hint |
| T08 лимиты/невыполнимость | PASS | input bytes, hard cap, max_regions, max_features, infeasible placement, attempt cap, unreachable route — отказ до плана, без частичного результата, ограниченное время |
| T09 anchors/exclusions | PASS | anchor positions/params соблюдены; exclusions и clearance/obstacle объезжаются; overlap и anchor-in-exclusion -> структурированные ошибки |
| T10 apply только virgin | PASS | отсутствующий регион -> `REGION_UNKNOWN`; явно virgin -> applied; повтор -> noop без мутации/дублей; все feature attributes/provenance в entities |
| T11 изменённая область | PASS | edit меняет attributes/revision/history; replan + apply -> `REGION_NOT_VIRGIN`, состояние/изменённое значение не восстановлены |
| T12 tombstone | PASS | delete -> tombstone, повтор delete noop, replan/apply не воскрешает, tombstone переживает export/import, edit tombstone -> `ENTITY_TOMBSTONED` |
| T13 unknown/corrupt/unavailable/version mismatch | PASS | все состояния fail closed с разными кодами, без мутации; повторный declare_virgin не сбрасывает; corrupt/wrong-format snapshot -> `STORE_CORRUPT`, не virgin |
| T14 stale revision/atomicity | PASS | stale apply/edit -> `STALE_REVISION`; инъекции сбоя apply/edit/delete не меняют snapshot/revision; tampered plan hash -> `PLAN_INVALID_HASH` без мутации |
| T15 смена версии генератора | PASS | gen 1.1.0 не переписывает существующий регион (`VERSION_MISMATCH`), старые ID/состояние/pin нетронуты; новый virgin регион может создаться новой версией; `PLAN_RULESET_UNSUPPORTED`/`PLAN_SCHEMA_UNSUPPORTED` без мутации |
| T16 golden/независимые инварианты | PASS | golden bytes/hashes совпадают с replan; проверяются hand-authored expected counts/kinds/layers/materials/fixed positions/all IDs и свойства Water/Copper из каталога |
| T17 scope diff | PASS | `git diff --name-only <base>` + untracked status содержат только `tools/wgs/` и `Game/docs/WGS-GENESIS-FOUNDATION-1/`, чужие подсистемы не затронуты |

Дополнительный тест с UE/Monolith MCP: **NOT RUN** (безопасный интерфейс/ресурсы
не требовались и не запускались; planning не объявляется runtime-интеграцией).

## 6. Что изменилось в трёх планах, примеры ID/provenance/hash

| Рецепт | Features | Состав | Canonical hash |
|---|---|---|---|
| `water_lab` (`lab_water`) | 10 | surface 1, water_body 1 (Water), platform 1 (Granite), experiment_station 1 (Granite), resource_object 5 (Loam 3 + Basalt 2), route 1 | `a62935aaeddf5d065446ad135ea4063041c74be4f3f900eeaa643b64b610700d` |
| `metal_lab` (`lab_metal`) | 10 | surface 1, platform 1 (Granite), experiment_station 1 (Basalt, max_temp 1600), resource_object 6 (metal_stock Copper + Copper 3 + Quartz 2), route 1 | `fc12833fa7449d289ba9d12fdd52d66bf4d902b1c4d84b77548f56f812aed5fa` |
| `mixed_lab` (`mixed_lab`) | 15 | surface 1, terrain_step 1, water_body 1 (Water), platform 2 (Granite), experiment_station 1 (Basalt), obstacle 1 (Basalt), resource_object 7 (Copper 4 + Quartz 3), route 1 | `f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d` |

Граничный сценарий: `region_a` — 4 features (hash
`64a5d09730c06f1c928040ca728a3a17b0f46576633f9d00b938ac6c665f6f15`),
`region_b` — 5 features (hash
`2610f8ff914148ae5ad1e8053d4c881a64319a27c9ec3e48f38cc97821b16acd`).
Одинаковый код генератора, разные только рецепты.

Примеры идентичности/provenance:
- `wgs:wgs.water_lab:lab_water:hydrology:water_body:water_basin`, position
  `[3000,3000]`, provenance `origin="anchor", source_id="water_basin",
  rule_id=null, seed_key=null, generator_version="wgs-ref-1.0.0"`;
  `material_ref.material_id="Water"`, catalog source `project_catalog_csv`,
  catalog sha `cc40118c...`, properties `{category:"Liquid", phystype:"Water",
  density:1000, specific_heat_solid:2217, t_melt:273, t_boil:373}`.
- `mixed_lab` procedural:
  `wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:ore_nodes:d4094678467a`,
  position `[1436,11441]`, provenance `origin="rule", rule_id="ore_nodes",
  seed_key="wgs.stream/1/mixed_lab_world/wgs.mixed_lab/1337/mixed_lab/objects/ore_nodes"`.
- `mixed_lab` route: `wgs:wgs.mixed_lab:mixed_lab:routes:route:shore_to_thermal`,
  manhattan_length 22500 mm, 24 waypoints; огибает obstacle `ridge_obstacle`
  (прямой путь 20500 mm), waypoints вне exclusion/clearance воды и препятствия.
- Фиксированные anchors сохраняют позиции из рецепта при любом seed; seed
  меняет только rule-объекты (T03).

## 7. Что происходит с изменённой областью, удалённым объектом, сменой версии

Доказано на уровне **reference-модели памяти мира** (T10–T15), не на реальных
сохранениях Game:
- **Изменённая область/объект:** `edit_entity` меняет attributes, поднимает
  revision и пишет `entity_modified` (before/after); повторный план с тем же
  seed/hash и `apply_plan` отклоняются `REGION_NOT_VIRGIN` без мутации;
  исходные attributes не восстанавливаются.
- **Удалённый объект:** `delete_entity` переводит сущность в tombstone, пишет
  историю; повторное применение не воскрешает объект; tombstone сохраняется
  после экспорта/импорта snapshot и блокирует regenerate/apply; редактирование
  tombstone запрещено.
- **Смена версии:** существующий регион запинен на версии создания; план нового
  генератора даёт `VERSION_MISMATCH` без изменения ID/состояния/истории; новый
  генератор допускается только для нового явно virgin региона; неподдерживаемые
  schema/ruleset плана отвергаются явно.
- **Unknown/corrupt/unavailable/version_mismatch** регионы и повреждённые
  snapshot fail closed и никогда не считаются virgin.

## 8. Что НЕ реализовано и какие системы НЕ интегрированы

- Нет production-генерации в игре (`production_generation_enabled=false`,
  `automatic_world_mutation=false`), нет изменений общей карты/уровней.
- Нет runtime-адаптера к `StTerrain*`, `UZoneStateSubsystem`/`ZoneDisk`, AM,
  SPF C++/MCP, SAR, LOD/SIM-LOAD, Asset Library, UE/Monolith MCP.
- Нет реальных слотов сохранений и транзакционности ФС; нет миграции старых
  миров на новый генератор (в v1 неподдерживаемая граница версий отвергается).
- Нет слоёв A-геология, B-климат/водосборы, C-экосистемы, D-экономика,
  E-социум/история, F-магия/нарратив (только roadmap-точки расширения); нет
  симуляции физики/термодинамики/SPH/общества.
- Нет разрешения реальных ассетов (только explicit placeholder policy).

## 9. Риски, решения владельца, следующий рекомендуемый гейт

Риски/решения владельца:
1. **Идентичность и право на virgin:** нужен авторитетный контракт WORLD-SAVE
   на world/region namespace, `QueryGenerationTarget`/`CommitGenerationPlan`,
   ревизию и tombstone; без него production apply запрещён.
2. **Каталог материалов:** Game CSV (`cc40118c...` файл) и SPF-копия
   (`4d1e1bbb...` по SPF-STATUS) имеют разные file-hash — нужен единый пин/
   API `ResolveMaterial`; в CSV у Water `category=Liquid/phystype=Water` —
   учитывать при маппинге.
3. **Asset Library отсутствует:** пока разрешены только явные placeholder;
   нужен контракт стабильных ссылок и политики missing asset.
4. **Межплатформенный canonical hash:** float-снимок свойств каталога может
   зависеть от round-trip реализации; для строгой билатеральной идентичности
   нужен целочисленный/строковый формат свойств (открытый вопрос).
5. **Стык с существующим террейном:** half-open владение WGS-регионов и
   чанковая сетка 32 м TerraLab — разные модели; адаптер должен явно
   транслировать границы/единицы (mm -> cm) и не менять доказанные GEN-хеши.
6. **Лимиты/производительность:** hard caps reference-уровня; реальные
   runtime-бюджеты остаются за SAR/SIM-LOAD.

Один рекомендуемый следующий гейт: **`WGS-TERRALAB-READONLY-ADAPTER-1`** —
небольшой read-only адаптер (в изолированном тесте, без записи в сохранения и
без production-генерации), который берёт один golden-план WGS, переводит
mm->cm, резолвит `material_ref` через существующий каталог/`UMaterialData`,
передаёт `surface/water_body` в существующие `StTerrain` структуры и доказывает
неизменность GEN-1/world fold хешей и material parity; затем — отдельный
`WGS-WORLD-MEMORY-HANDOFF-1` с владельцем WORLD-SAVE.
