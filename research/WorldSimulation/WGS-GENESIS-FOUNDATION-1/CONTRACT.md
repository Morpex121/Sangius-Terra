# WGS-GENESIS-FOUNDATION-1 — CONTRACT (reference v1)

Нормативная версия первого reference-контракта WGS.

Идентификаторы версий:
- входная схема рецепта: `wgs.recipe/1`;
- правила/генераторы: `wgs.rules/1`;
- reference-генератор: `wgs-ref-1.0.0`;
- план: `wgs.plan/1`;
- модель снимка памяти: `wgs.memory-store/1`.

Машинно-читаемые companion-схемы: `tools/wgs/schemas/wgs-recipe.schema.json`,
`wgs-plan.schema.json`, `wgs-memory-store.schema.json`. Фактическая проверка
выполняется строгим валидатором `tools/wgs/wgs_ref/validation.py` (без
зависимости от `jsonschema`): unknown fields, duplicate JSON keys, NaN/Infinity,
типы, лимиты, ссылки, конфликты.

## 1. Единицы и числовая область

- `length = "mm"`: все координаты, радиусы, размеры, отступы, шаги сетки —
  **целые миллиметры** (integer). Float в геометрии запрещён типом.
- `mass = "kg"`, `temperature = "K"`.
- `world.seed`: целое в `[0, 2^53)`.
- Числа: запрещены NaN/Infinity (`NON_FINITE_NUMBER`); координаты ограничены
  `±1_000_000_000` mm; размер региона `<= 100_000_000` mm; параметры температур
  конечные и в допустимых пределах.
- Иная единица длины/массы/температуры -> `UNSUPPORTED_UNIT` (например `cm`).

## 2. WorldRecipe (`wgs.recipe/1`)

Обязательные поля верхнего уровня (любое неизвестное поле ->
`UNKNOWN_FIELD`, отсутствующее обязательное -> `MISSING_FIELD`):
`schema_version`, `ruleset_version`, `recipe_id`, `recipe_version`, `world`,
`units`, `limits`, `layers`, `regions`; опционально `description`,
`allow_placeholders`, `asset_library`.

### 2.1. World / versions

- `world = {world_id, namespace, seed}`: `world_id` и `namespace` по
  `^[a-z][a-z0-9_]{0,47}$` / `^[a-z][a-z0-9_.]{1,63}$`; `namespace` — логический
  namespace мира, входит в каждый ID.
- `schema_version` строго `"wgs.recipe/1"`, иначе `UNSUPPORTED_SCHEMA_VERSION`.
- `ruleset_version` строго `"wgs.rules/1"`, иначе `UNSUPPORTED_RULESET_VERSION`.
- `recipe_version` — строка `^[0-9A-Za-z][0-9A-Za-z._-]{0,31}$`; входит в
  provenance и `recipe_sha256`.

### 2.2. Limits и жёсткие потолки

`limits` обязателен и содержит положительные целые:
`max_regions`, `max_features_per_region`, `max_total_features`,
`max_placement_attempts`, `max_route_cells`, `max_input_bytes`.

Жёсткие потолки (значение выше -> `LIMIT_EXCEEDS_HARD_CAP`):

| Поле | Hard cap |
|---|---|
| `max_regions` | 16 |
| `max_features_per_region` | 128 |
| `max_total_features` | 512 |
| `max_placement_attempts` | 4096 |
| `max_route_cells` | 20000 |
| `max_input_bytes` | 262144 |

Превышение лимита рецептом/входом -> `BUDGET_EXCEEDED` / `INPUT_TOO_LARGE` /
`PLACEMENT_BUDGET_EXHAUSTED` / `ROUTE_BUDGET_EXCEEDED` — **отказ до создания
плана, без частичного плана**; бесконечных поисков нет (все циклы ограничены
`max_*` или числом клеток).

### 2.3. Layers (явный DAG)

`layers` содержит ровно 4 стандартных слоя, каждый `{id, generator, depends_on}`:

| id | generator | обязательные `depends_on` |
|---|---|---|
| `geography` | `surface_v1` | `[]` |
| `hydrology` | `water_bodies_v1` | `["geography"]` |
| `objects` | `objects_v1` | `["geography", "hydrology"]` |
| `routes` | `grid_route_v1` | `["geography", "hydrology", "objects"]` |

Проверки: дубли id -> `DUPLICATE_ID`; неизвестный слой -> `UNKNOWN_LAYER`;
неизвестный generator -> `UNKNOWN_GENERATOR`; не тот генератор для слоя ->
`GENERATOR_MISMATCH`; ссылка на неизвестный слой ->
`UNKNOWN_LAYER_DEPENDENCY`; цикл -> `LAYER_CYCLE`; несовпадение объявленных и
обязательных зависимостей -> `LAYER_DEPENDENCY_INVALID`. Порядок объявления
слоёв в JSON не влияет на разрешённый порядок выполнения
(`geography, hydrology, objects, routes`).

### 2.4. Region

`{region_id, bounds, cell_size_mm, elevation_profile, anchors, exclusions,
rules, routes}` (+ `description`).

- `bounds = {min:[x,y], max:[x,y]}` целые mm, `min_x < max_x`, `min_y < max_y`
  (`INVALID_BOUNDS`), span <= 100_000_000 mm (`BOUNDS_TOO_LARGE`).
- **Границы полуоткрыты** `[min_x, max_x) x [min_y, max_y)`.
- `cell_size_mm` > 0 влияет на сетку маршрутов; сетка региона ограничена.
- `elevation_profile`: `{kind:"flat", base_z_mm:int}`; иной kind ->
  `UNSUPPORTED_PROFILE`.

#### Anchors (авторские фиксированные объекты)

Каждый anchor: `{id, kind, position, required, params}` (+ опциональные
`material_id`, `asset_ref`, `description`). `id` — `^[a-z][a-z0-9_]{0,47}$`;
`position` — целые mm внутри half-open bounds региона (иначе
`ANCHOR_OUT_OF_BOUNDS`); `required` — bool. Дубли `id` внутри региона ->
`DUPLICATE_ID`.

| kind | material_id | params (строго) | слой плана | footprint |
|---|---|---|---|---|
| `water_body` | обязателен | `radius_mm>0`, `depth_mm>0`, `initial_temp_k` (1..100000) | `hydrology` | disc |
| `platform` | обязателен | `size_mm:[w,h]` > 0 | `objects` | box |
| `experiment_station` | обязателен | `radius_mm>0`, опц. `max_temp_k` | `objects` | disc |
| `resource_object` | обязателен | ровно одно из `size_mm:[w,h]` / `radius_mm>0`; опц. `initial_temp_k` | `objects` | box/disc |
| `obstacle` | опционален | `radius_mm>0` | `objects` | disc (блокирует маршрут) |
| `terrain_step` | опционален | `size_mm:[w,h]` > 0, `height_delta_mm!=0` | `geography` | box |

Неизвестный kind -> `UNKNOWN_KIND`; ошибки params -> `MISSING_FIELD`/
`UNKNOWN_FIELD`/`INVALID_NUMBER`/`INVALID_PARAMS`.

#### Exclusions (запретные области)

`{id, shape, reason}`; `shape` — `{"kind":"rect","min":[x,y],"max":[x,y]}` или
`{"kind":"disc","center":[x,y],"radius_mm":r}`. Форма обязана лежать внутри
bounds региона (`EXCLUSION_OUT_OF_BOUNDS`), иначе `UNKNOWN_SHAPE`/ошибки типов.
Exclusions — обязательные авторские ограничения.

#### Author conflict checks

- Любые два anchor с пересекающимися footprint (box/disc, с учётом strict
  overlap) -> `ANCHOR_OVERLAP_CONFLICT` (структурированная ошибка, не случайный
  выбор).
- Anchor, пересекающий exclusion -> `ANCHOR_EXCLUSION_CONFLICT`.

#### Rules (процедурные объекты)

`{id, kind, material_id, count, placement, min_spacing_mm, params}` (+
опциональные `asset_ref`, `description`). `kind` только `resource_object` (иное
-> `UNSUPPORTED_RULE_KIND`); `count` 1..128; `min_spacing_mm >= 0`;
`params` как у resource_object (ровно одно `size_mm`/`radius_mm`, опц.
`initial_temp_k`).

`placement`:
- `{"area":"region","grid_step_mm":step>0}`;
- `{"area":"disc","grid_step_mm":step,"center":[x,y],"radius_mm":r}` (disc
  внутри bounds, иначе `PLACEMENT_OUT_OF_BOUNDS`);
- `{"area":"rect","grid_step_mm":step,"min":[x,y],"max":[x,y]}` (rect внутри
  bounds).

Генерация: сетка ячеек от `min` области шагом `grid_step_mm` (последняя ячейка
клипуется по границе, центр — целое `floor((a+b)/2)`), порядок кандидатов
сортирован `(y,x)`, затем детерминированно перемешивается потоком правила.
Для каждого кандидата: jitter в `±min(step//4, 250000)` mm, проверка half-open
bounds, попадания в область размещения, отсутствия пересечения с exclusions,
всеми fixed anchors и уже размещёнными объектами (footprint overlap или
расстояние центров `< r1 + r2 + min_spacing_mm`), лимит попыток
`max_placement_attempts`. Нехватка мест/попыток ->
`PLACEMENT_BUDGET_EXHAUSTED`, план не возвращается. Два правила имеют
независимые потоки; однако взаимное непересечение объектов одного региона
является ограничением размещения (оно может влиять на принятые позиции
последующих правил при их сортировке по id — это часть правила размещения, а
не общий RNG).

#### Routes (маршруты)

`{id, from_anchor, to_anchor, width_mm>0, clearance_mm>=0}`; endpoint-ы —
существующие anchor id того же региона (`UNKNOWN_ANCHOR_REF`), разные
(`ROUTE_ENDPOINT_SAME`).

Алгоритм: сетка региона `cell_size_mm`, `nx*ny <= max_route_cells` (иначе
`ROUTE_BUDGET_EXCEEDED`); заблокированные клетки — центр клетки в exclusion, в
disc вода-объекта (`radius + clearance`) или obstacle (`radius + clearance`);
старт/цель заблокированы -> `ROUTE_ENDPOINT_BLOCKED`. Детерминированный A* по
4-соседям (порядок соседей `(-1,0),(0,-1),(0,1),(1,0)`, tie-break по `f,g,x,y`);
нет пути -> `ROUTE_UNREACHABLE`. Waypoints: точная позиция from-anchor, центры
клеток пути, точная позиция to-anchor (подряд идущие дубли убираются).
`manhattan_length_mm` — сумма |dx|+|dy| по waypoints.

#### Material references

Для каждого `material_id` (anchors/rule) обязательное существование в выбранном
каталоге, иначе `UNKNOWN_MATERIAL` с pин-am каталога и sample ids в `hint`.
Разрешённые источники каталога:
- `project_catalog_csv`: `Game/docs/data/materials.csv` (read-only, SHA-256
  файла и `row_sha256` каждой строки попадают в план);
- `local_fixture`: явный локальный JSON с `"fixture": true`
  (`tools/wgs/fixtures/material_catalog.fixture.json`), никогда не выдаётся
  за авторитетный (`catalog_source="local_fixture"`).

`material_ref` в плане:
`{material_id, catalog_source, catalog_sha256, row_sha256, properties}`, где
`properties` — снимок колонок `category, phystype, density,
specific_heat_solid, t_melt, t_boil` из строки каталога. WGS не подставляет
свои коэффициенты и не вычисляет термодинамику.

#### Asset references

В текущем гейте контракта библиотеки ассетов нет. `asset_ref` допускается
только как `"placeholder:<name>"` при `allow_placeholders=true` и попадает в
план как `{ref, status:"explicit_placeholder"}`; иначе
`ASSET_PLACEHOLDER_NOT_ALLOWED`. Любая иная ссылка -> `UNKNOWN_ASSET`.
Физические свойства не берутся из ассета.

## 3. GenerationPlan (`wgs.plan/1`)

Один план описывает один регион. Поля:
- `plan_schema = "wgs.plan/1"`;
- `provenance`: `world_id, namespace, seed, region_id, recipe_id,
  recipe_version, recipe_sha256, schema_version, ruleset_version,
  generator_version, units, layers_resolved, dependencies {materials:{catalog_source,
  catalog_sha256}, assets: "none"|list}`;
- `region`: `region_id, bounds_mm, cell_size_mm, elevation_profile`;
- `features`: массив, отсортированный по `id`;
- `summary`: `{feature_count, by_layer, by_kind}`;
- `canonical_hash`: SHA-256 канонического JSON плана **без** поля
  `canonical_hash`.

Feature:
- `id` — логический ID (ниже);
- `kind` — `surface | water_body | platform | experiment_station |
  resource_object | obstacle | terrain_step | route`;
- `layer` — `geography|hydrology|objects|routes`;
- `region_id`;
- `position_mm` — `[x,y]` целые mm (для route — первый waypoint);
- `shape` — footprint: `{"kind":"box","min":[x,y],"max":[x,y]}`,
  `{"kind":"disc","center":[x,y],"radius_mm":r}` или для route
  `{"kind":"route","bounds":{"min":[..],"max":[..]},"waypoints_mm":[[x,y],...]}`;
- `material_ref` — объект из раздела 2.4 или `null`;
- `params` — начальные данные (копия params anchor/rule либо маршрутные поля);
- `asset_ref` — `null` или explicit placeholder;
- `provenance` — `{origin: surface|anchor|rule|route, source_id, rule_id,
  seed_key, recipe_id, recipe_version, schema_version, ruleset_version,
  generator_version}`;
- опционально `description` (только из рецепта, данные не исполняются).

Канонизация: UTF-8 JSON, ключи отсортированы, компактно, `ensure_ascii=false`,
`allow_nan=false`; на диске golden-план — канонические байты + `\n`.

### 3.1. Логические ID

Формат: `wgs:<namespace>:<region_id>:<layer>:<kind>:<stable_key>`.
- surface: `stable_key = region_id`;
- anchor: `stable_key = anchor_id`;
- rule object: `stable_key = <rule_id>:<digest12>`, где `digest12` — первые 12
  hex SHA-256 от канонического `["wgs.entity/1", namespace, region_id,
  "objects", kind, rule_id, pos_x, pos_y]`;
- route: `stable_key = <route_id>`.

Гарантии/правила:
- ID не зависит от указателя, индекса массива, LOD, резидентности, времени,
  версии генератора; зависит от namespace/region/kind/стабильного ключа
  (для rule — от детерминированной позиции, поэтому смена seed меняет ID
  процедурных объектов, но не фиксированных anchors).
- Уникальность внутри плана и между регионами с разным `region_id`
  обеспечивается namespace/region в ID; коллизия -> `ID_COLLISION`/`DUPLICATE_ID`
  (жёсткий отказ, без суффиксов и тихого переименования).
- ID не является ID физического тела; связь ведёт авторитетный владелец мира.

### 3.2. Потоки детерминизма

`Stream(*key_parts)`: `next_u64()` = первые 8 байт big-endian SHA-256 от
`canonical_json(key_parts) + "#" + counter`; `next_below(bound)` — rejection
sampling; `shuffle` — Fisher-Yates. Ключ размещения правила:
`["wgs.stream/1", "placement", world_id, namespace, seed, region_id, "objects",
rule_id]`. Нет глобального mutable RNG; лишний вызов в одном потоке не меняет
другой поток; независимость слоёв проверена T04 (изменение hydrology/geography
не двигает objects).

### 3.3. Владение на границе регионов

Регион владеет объектом, если его anchor point (для процедурного объекта —
его детерминированная позиция) лежит в half-open bounds `[min,max)`.
Граница `x = max_x` региона A принадлежит региону B, у которого это `min_x`.
Footprint (например disc водоёма у границы) может выступать в соседний регион,
но feature принадлежит ровно одному региону и не дублируется в плане соседа.
Процедурная сетка каждого региона начинается от его `min` и не порождает
позиций на общей границе. T05 проверяет A/B: общий `shared_spring` только в B,
пересечение множеств ID пусто, процедурные точки не дублируются.

## 4. Семантика ошибок (диагностика для агента)

Каждая диагностика — объект:
`{"severity":"error","code":str,"path":str,"message":str,"hint":str}`.
`path` — JSON-путь (`regions[0].anchors[1].material_id`, `$` и т.д.).
Валидация возвращает все найденные ошибки; планирование при любой ошибке
выбрасывает `WgsRefusal` (`{"ok":false,"diagnostics":[...]}`), **не возвращая
частичный план**.

Коды (основные, проверены тестами):
`MISSING_FIELD`, `UNKNOWN_FIELD`, `INVALID_TYPE`, `INVALID_IDENTIFIER`,
`INVALID_NUMBER`, `INVALID_BOUNDS`, `BOUNDS_TOO_LARGE`, `INVALID_SEED`,
`NON_FINITE_NUMBER`, `DUPLICATE_KEY`, `MALFORMED_JSON`, `INVALID_ENCODING`,
`INPUT_TOO_LARGE`, `UNSUPPORTED_SCHEMA_VERSION`,
`UNSUPPORTED_RULESET_VERSION`, `UNSUPPORTED_UNIT`, `UNSUPPORTED_PROFILE`,
`LIMIT_EXCEEDS_HARD_CAP`, `BUDGET_EXCEEDED`, `DUPLICATE_ID`, `ID_COLLISION`,
`UNKNOWN_KIND`, `UNKNOWN_LAYER`, `UNKNOWN_GENERATOR`, `GENERATOR_MISMATCH`,
`UNKNOWN_LAYER_DEPENDENCY`, `LAYER_CYCLE`, `LAYER_DEPENDENCY_INVALID`,
`MISSING_LAYER`, `INVALID_PARAMS`, `ANCHOR_OUT_OF_BOUNDS`,
`ANCHOR_OVERLAP_CONFLICT`, `ANCHOR_EXCLUSION_CONFLICT`,
`EXCLUSION_OUT_OF_BOUNDS`, `UNKNOWN_SHAPE`, `UNKNOWN_PLACEMENT_AREA`,
`PLACEMENT_OUT_OF_BOUNDS`, `PLACEMENT_BUDGET_EXHAUSTED`,
`UNSUPPORTED_RULE_KIND`, `UNKNOWN_ANCHOR_REF`, `ROUTE_ENDPOINT_SAME`,
`ROUTE_ENDPOINT_BLOCKED`, `ROUTE_BUDGET_EXCEEDED`, `ROUTE_UNREACHABLE`,
`UNKNOWN_MATERIAL`, `ASSET_PLACEHOLDER_NOT_ALLOWED`, `UNKNOWN_ASSET`,
`UNKNOWN_REGION`, `REGION_REQUIRED`, `INVALID_VERSION`.

Store-коды (`WorldMemoryStore` reference):
`REGION_UNKNOWN`, `REGION_CORRUPT`, `REGION_UNAVAILABLE`,
`REGION_VERSION_MISMATCH`, `REGION_NOT_VIRGIN`, `REGION_NOT_GENERATED`,
`REGION_STATE_INVALID`, `REGION_EXISTS`, `STALE_REVISION`, `INVALID_REVISION`,
`ENTITY_NOT_FOUND`, `ENTITY_TOMBSTONED`, `ID_COLLISION`, `PLAN_INVALID`,
`PLAN_INVALID_HASH`, `PLAN_SCHEMA_UNSUPPORTED`, `PLAN_RULESET_UNSUPPORTED`,
`PLAN_ID_DUPLICATE`, `INJECTED_FAILURE`, `STORE_CORRUPT`, `INVALID_TYPE`.

## 5. Версии и миграции (v1)

- Версионируются раздельно: `schema_version` (форма рецепта),
  `ruleset_version` (набор правил/генераторов), `generator_version` (реализация),
  `recipe_version` (авторская версия рецепта), пин каталога материалов
  (`catalog_sha256`/`row_sha256`).
- Рецепт с неподдерживаемой schema/ruleset отвергается явно.
- При применении план пинит версии в регионе (`pinned`). Существующий
  `generated` регион:
  - план с той же версией и тем же hash без истории -> идемпотентный `noop`;
  - план с иной версией (`schema/ruleset/generator`) -> `VERSION_MISMATCH`,
    состояние/ID не меняются;
  - план с иной версией или изменениями/историей -> `REGION_NOT_VIRGIN`.
- Новый генератор может создавать **только новые явно virgin регионы**; он не
  переинициализирует существующие. Автоматические миграции данных в v1 не
  реализованы — граница версий диагностируется/запрещается (`VERSION_MISMATCH`,
  `PLAN_SCHEMA_UNSUPPORTED`, `PLAN_RULESET_UNSUPPORTED`). T15 проверяет
  неизменность существующих ID/состояния при смене версии генератора.

## 6. Правила применения (reference-модель памяти мира)

`WorldMemoryStore` (`tools/wgs/wgs_ref/world_memory.py`) — только in-memory
модель; реальные сохранения `Game/Saved` не читаются и не пишутся.

Состояния региона: `virgin`, `generated`, `unknown`, `corrupt`, `unavailable`,
`version_mismatch`. Отсутствующий регион = `unknown` (не virgin!).

Операции:
- `declare_virgin(region_id)`: явное объявление первичной области владельцем;
  повторное объявление существующего региона -> `REGION_EXISTS` без сброса.
- `set_region_state(region_id, state)` для моделирования сбоев/недоступности.
- `apply_plan(plan, expected_revision=None)`:
  1. проверка структуры плана, schema/ruleset, `canonical_hash`, уникальности ID
     (`PLAN_INVALID_HASH`, `PLAN_ID_DUPLICATE`, ...);
  2. guard состояния: `unknown/corrupt/unavailable/version_mismatch` -> отказ
     fail closed (`REGION_UNKNOWN/CORRUPT/UNAVAILABLE/VERSION_MISMATCH`);
  3. `expected_revision` задан и не равен текущему -> `STALE_REVISION`;
  4. `generated`: проверка pinned версий (`VERSION_MISMATCH`), наличие
     изменений/истории/tombstone (`REGION_NOT_VIRGIN`), иначе тот же hash ->
     `noop` (без мутации), другой hash -> `REGION_NOT_VIRGIN`;
  5. `virgin`: staged-копия, запись сущностей с provenance/attributes, событие
     `region_created`, `revision+1`, pinned версии, plan_hash; единственный swap
     после полного успеха. Инъекция сбоя `apply_commit` -> `INJECTED_FAILURE`,
     snapshot/revision не меняются.
- `edit_entity(region_id, entity_id, attributes_patch, expected_revision=None)`:
  только `active` сущность; merge patch в `attributes`; событие
  `entity_modified` (before/after), `revision+1`, `modified=true`;
  инъекция `edit_commit` не меняет snapshot.
- `delete_entity(...)`: tombstone в `entities[id].state="tombstone"`, запись в
  `tombstones`, событие `entity_deleted`, `revision+1`; повторное удаление —
  `noop` без дублей; редактирование tombstone -> `ENTITY_TOMBSTONED`.
- `export_snapshot()`/`import_snapshot(payload)`: формат
  `wgs.memory-store/1` + `checksum` SHA-256; повреждённый/несовместимый
  snapshot -> `STORE_CORRUPT`, не превращается в virgin.

Гарантии модели (доказаны T10..T15): virgin-only apply; идемпотентный повтор;
изменённая область/удалённый объект не восстанавливаются повторным seed/планом;
tombstone переживает повторную генерацию и экспорт/импорт; stale revision и
сбой в середине staged-коммита оставляют предыдущий snapshot; смена версии
генератора не трогает старые ID/состояние.

**Честная граница:** это семантика контракта в модели, а не доказательство
транзакционности production-хранилища (UE SaveGame/ФС/краши) и не интеграция с
`UZoneSaveGame`/`ZoneDisk`.

## 7. Интеграционные статусы этого гейта

| Область | Статус | Доказательство/граница |
|---|---|---|
| Архитектура WGS | PASS | `ARCHITECTURE.md`, этот контракт, `wgs_ref/*` |
| Reference-генерация | PASS | T01–T16, `tools/wgs/evidence/result.json` |
| Детерминизм reference | PASS | T02 (новый процесс, `PYTHONHASHSEED`), T04, golden |
| Контракт памяти мира reference | PASS (модель) | T10–T15, `world_memory.py`; production-хранилище не проверялось |
| Три рецепта reference | PASS | T01, T16, `recipes/*.json`, `golden/*` |
| Существующий террейн Game | PARTIAL | read-only аудит `StTerrain*` и `docs/data/world/*`; `check_world.py` PASS; кода/адаптера/рантайм-интеграции нет |
| SPF | PARTIAL (только каталог) | read-only чтение `Game/docs/data/materials.csv` с пином SHA-256; API SPF не вызывался, `material_ref` не вычисляет физику |
| SAR | NOT RUN | только read-only аудит контрактов; WGS не вызывает SAR и не является actuator |
| LOD / SIM-LOAD | NOT RUN | только декларативные kind/bounds; runtime-бюджеты не меняются |
| Asset Library | NOT RUN | контракта библиотеки не найдено; только explicit placeholder policy |
| Реальные сохранения Game | NOT RUN | `ZoneDisk`/`UZoneSaveGame` не читались/не писались; модель только в памяти |
| UE/Monolith MCP runtime | NOT RUN | UE/UBT/редактор/MCP не запускались |
| `production_generation_enabled` | `false` | флаг в `wgs-gates.json` и `evidence/result.json` |
| `automatic_world_mutation` | `false` | планирование чистое; store только in-memory reference |
| `master_merge` | `false` | работа только в ветке `terralab/wgs-genesis-foundation-1` |
