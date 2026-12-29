# WGS-TERRALAB-READONLY-ADAPTER-1 — CONTRACT (reference projection)

Версия: `wgs.terralab.projection/1`; collection: `wgs.terralab.projection.collection/1`;
adapter: `wgs-terralab-readonly-ref-1.0.0`; coordinate policy
`wgs.mm-to-terralab/1`. Это **read-only reference descriptor projection**;
она не является native type mapping и не даёт права на мутацию мира.

## 1. Вход

- Канонический `wgs.plan/1` (golden/planner, неизменяемый); adapter проверяет
  `canonical_hash` и структуру через foundation `validate_plan_structure`.
- Авторитетный каталог материалов: `project_catalog_csv`
  `Game/docs/data/materials.csv`, SHA-256
  `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1`.
  Локальный fixture-каталог (`local_fixture`) adapter не принимает.
- Обязательные supported versions: `plan_schema="wgs.plan/1"`,
  `provenance.schema_version="wgs.recipe/1"`,
  `provenance.ruleset_version="wgs.rules/1"`, `units.length="mm"`. Иное —
  structured refusal (`PLAN_SCHEMA_UNSUPPORTED`,
  `UNSUPPORTED_SOURCE_SCHEMA_VERSION`, `UNSUPPORTED_SOURCE_RULESET_VERSION`,
  `UNSUPPORTED_SOURCE_UNIT`).
- Никаких вызовов UE/UBT/редактора/MCP, SPAWN/ApplyToWorld/BuildWorld, записи
  в `UZoneStateSubsystem`/`ZoneDisk`/`UZoneSaveGame`/сейвы, SPH/AM/SPF/SAR/LOD.
  Adapter не исполняет код рецепта и не имеет входа для mutation.

## 2. Выход `wgs.terralab.projection/1`

Поля верхнего уровня:
- `projection_schema`, `adapter_version`, `coordinate_policy_version`,
  `status` (`REFERENCE_ONLY_PARTIAL` при наличии непокрытых native-типов,
  иначе `REFERENCE_ONLY`), `projection_hash` (SHA-256 canonical JSON тела без
  `projection_hash`; canonical form foundation: sorted keys, compact UTF-8,
  no NaN/Inf);
- `source_plan` — plan schema, `canonical_hash`, recipe/version/hash,
  generator/schema/ruleset versions, world/namespace/seed/region, catalog
  source/hash;
- `pins` — `game_source_commit` `9058f15d...`, `game_catalog_sha256`
  `cc40118c...`, `spf_pinned_commit` `433341086...`,
  `spf_materials_sha256` `4d1e1bbb...`;
- `units`, `coordinate_policy` — явные правила единиц/точности/округления/
  отрицательных координат/границ/chunk convention;
- `region` — `region_id`, `bounds_mm`, `bounds_cm`, `bounds_m`,
  `cell_size_cm`, `elevation_profile_cm`, `terralab_chunk_size_cm=3200`,
  `chunk_coord_bounds`, `ownership_rule`;
- `materials` — map `material_id ->` material projection (см. §4);
- `features` — массив, отсортированный по `logical_id`; каждая запись:
  `logical_id`, `kind`, `layer`, `owner_region_id`, `ownership_rule`,
  `source_position_mm`, `position_cm`, `position_m`, `chunk_coord`,
  `chunk_center_convention`, `source_shape_mm`, `shape_cm`,
  `source_params_mm`, `params_cm`, `projection_status`
  (`MAPPED|DESCRIPTOR_ONLY|UNSUPPORTED`), `target_type`, `target_fields`,
  `reference_descriptor`, `unmapped_fields`, `diagnostics`, `material`,
  `asset_ref`, `provenance` (копия 1:1), `source_feature_sha256`,
  `native_apply_performed=false`;
- `asset_refs` — список explicit placeholders (не разрешаются);
- `diagnostics` — массив `{severity, code, path, message, hint}`;
  warnings/info не блокируют reference projection, errors (refusal) не дают
  проекции вообще;
- `risks`, `summary` (`feature_count`, `status_counts`, accounting flags,
  `native_type_mapping="NOT_RUN"`, `native_readonly_execution="NOT_RUN"`,
  `native_apply_performed=false`, `unresolved_feature_ids`, `material_ids`,
  `asset_placeholder_count`, `warning_count`).

Collection `wgs.terralab.projection.collection/1` (`combine_projections`):
проверяет hash каждой проекции, сортирует по `region.region_id`, строит
`feature_owners` и падает с `DUPLICATE_FEATURE_OWNERSHIP` при дубле ID или
`FEATURE_OWNER_MISMATCH`; hash — `collection_hash`. Порядок входа не влияет.

## 3. Координаты, единицы, границы

- Вся геометрия плана — целые mm. Adapter принимает `|coord| <= 1_000_000_000`
  (иначе `COORDINATE_OVERFLOW`); non-integer -> `INVALID_COORDINATE`.
- `mm_to_cm_exact(mm)`: точное десятичное `mm/10` с одним знаком после точки,
  без округления/truncation (`-1 -> "-0.1"`). `mm_to_m_exact(mm)`: `mm/1000`
  с тремя знаками (`-1 -> "-0.001"`).
- `floor_chunk_coord(mm) = mm // 32000` (floor toward −infinity; `-1 -> -1`,
  `-32001 -> -2`); `chunk_coord_of_point_mm` применяет к обеим осям.
- Convention: TerraLab chunk stride 32 м = 3200 cm = 32000 mm подтверждён
  `StTerrainLod.cpp` (`MakeLodParams`: 16×200 / 8×400 / 4×800 cm) и
  `StTerrainWorld.cpp` (`StTerrainWorldChunkSizeM=32`, `(Coord-CenterChunk)*3200 cm`).
  Adapter фиксирует `CenterChunk=(0,0)`, plan XY == TerraLab world XY cm,
  **без rebasing** региона; origin (0,0) сохраняется, отрицательные значения
  сохраняются.
- Half-open region bounds `[min_x,max_x) × [min_y,max_y)`: anchor point
  проверяется на принадлежность (`FEATURE_OUT_OF_REGION` иначе);
  ownership = единственный регион, чьи bounds содержат anchor point
  (`resolve_region_owner`; `OWNERSHIP_UNOWNED`/`OWNERSHIP_AMBIGUOUS`).
  Footprint (например disc) может пересекать границу и быть «видимым» в
  соседней области, но владелец один; feature не дублируется.
- Route waypoints проверяются на integer/range/inside region; конвертируются
  без потерь в cm/m; ширина/clearance/cell/length конвертируются в exact cm.
- Точность/округление: adapter не округляет молча; неточное -> отказ
  (`COORDINATE_OVERFLOW`/`INVALID_COORDINATE`/`INVALID_ROUTE_GEOMETRY`).
  В проекции нет float-геометрии.

## 4. Материалы

- Проверки: `catalog_source == project_catalog_csv`;
  `catalog.sha256 == cc40118c...`; plan provenance
  `dependencies.materials.{catalog_source,catalog_sha256}` совпадают; для
  каждого `material_ref`: exact `material_id` найден в каталоге
  (`UNKNOWN_MATERIAL`), `row_sha256` совпадает с hash строки каталога
  (`MATERIAL_ROW_HASH_MISMATCH`), `properties` точно совпадают с parsed
  значениями каталога (`MATERIAL_PROPERTY_MISMATCH`), сырые свойства каталога
  валидны как тип/единицы (`MATERIAL_TYPE_MISMATCH`/`MATERIAL_UNIT_MISMATCH`),
  отсутствие `material_ref` для обязательных kinds -> `MATERIAL_REF_MISSING`.
  Никакого fallback/«похожего» материала; любая ошибка -> отказ без проекции.
- Material projection:
  - `material_id`, `source_catalog`, `catalog_source`, `catalog_sha256`,
    `row_sha256`;
  - `properties` — `{value, unit}` для `category`, `phystype` (unit null),
    `density` (`kg/m^3`), `specific_heat_solid` (`J/(kg*K)`), `t_melt`
    (`K`), `t_boil` (`K`), значения — точные canonical decimal strings из
    raw CSV (без JSON float);
  - `terralab_umaterialdata_fields` — read-only field projection под
    `UMaterialData::ImportFromRow`: `MaterialId`, `Category`, `PhysicalType`,
    `Density`, `HeatCapacity` (из `specific_heat_solid`, `fallback_used=false`),
    `SpecificHeatSolid`, `MeltingPoint`, `BoilingPoint`
    (`zero_means_absent` для 0); asset не создаётся;
  - `spf_row_equivalence` — `state` (`ROW_EQUAL_FOR_SELECTED_COLUMNS` для
    проверенных 6 строк; `ROW_DIFFERS` warning; иначе not in fixture), pin
    `433341086...`; scope «per-row evidence only; does not ratify catalog
    equivalence».
- `CATALOG_FILE_HASH_DIVERGENCE_OBSERVED` (warning): Game file hash
  `cc40118c...` != SPF pinned copy `4d1e1bbb...`; риск диагностирован,
  каталоги не унифицируются, `WGS_CATALOG_AUTHORITY_RESOLVED = NOT RESOLVED`.

## 5. Feature fates и fail-closed семантика

- Поддерживаемые kinds: `surface`, `terrain_step`, `water_body`, `platform`,
  `experiment_station`, `resource_object`, `obstacle`, `route`. Статусы и
  целевые типы — `MAPPING-MATRIX.md`. Неизвестный kind ->
  `UNSUPPORTED_FEATURE_KIND` (отказ); неизвестный layer ->
  `UNSUPPORTED_FEATURE_LAYER`; неизвестный shape ->
  `INVALID_SHAPE`/`UNSUPPORTED_SHAPE` (например water_body не disc).
- Каждый feature получает ровно одну запись; duplicates ->
  `DUPLICATE_FEATURE_ID`; `provenance` и `source_feature_sha256` обязательны.
- Для любого `UNSUPPORTED`/`DESCRIPTOR_ONLY` adapter обязан перечислить
  `unmapped_fields` и `diagnostics`; `summary` показывает
  `native_feature_mapping_complete=false`, `unresolved_feature_ids` и
  `native_apply_performed=false`.
- Refusal никогда не возвращает частичную проекцию: `project_plan` бросает
  `WgsRefusal`; CLI `project` печатает `{"ok":false,"diagnostics":[...]}` с
  exit code 2 и не пишет projection-файл (только diagnostics, если `--out`).
- Основные коды адаптера: `PLAN_INVALID_HASH`, `PLAN_SCHEMA_UNSUPPORTED`,
  `UNSUPPORTED_SOURCE_SCHEMA_VERSION`, `UNSUPPORTED_SOURCE_RULESET_VERSION`,
  `UNSUPPORTED_SOURCE_UNIT`, `INVALID_PLAN`, `INVALID_REGION`,
  `INVALID_ELEVATION_PROFILE`, `INVALID_COORDINATE`, `COORDINATE_OVERFLOW`,
  `FEATURE_OUT_OF_REGION`, `INVALID_SHAPE`, `UNSUPPORTED_SHAPE`,
  `INVALID_ROUTE_GEOMETRY`, `INVALID_PARAMETER`, `UNSUPPORTED_FEATURE_KIND`,
  `UNSUPPORTED_FEATURE_LAYER`, `DUPLICATE_FEATURE_ID`,
  `FEATURE_REGION_MISMATCH`, `INVALID_PROVENANCE`, `INVALID_ASSET_REF`,
  `INVALID_MATERIAL_REF`, `MATERIAL_REF_MISSING`, `UNKNOWN_MATERIAL`,
  `CATALOG_SOURCE_UNSUPPORTED`, `CATALOG_PIN_MISMATCH`,
  `MATERIAL_ROW_HASH_MISMATCH`, `MATERIAL_PROPERTY_MISMATCH`,
  `INVALID_MATERIAL_PROPERTIES`, `MATERIAL_TYPE_MISMATCH`,
  `MATERIAL_UNIT_MISMATCH`, `DUPLICATE_FEATURE_OWNERSHIP`,
  `FEATURE_OWNER_MISMATCH`, `INVALID_PROJECTION_HASH`,
  `UNSUPPORTED_PROJECTION_SCHEMA`, `INVALID_COLLECTION`.
  Warnings/info: `CATALOG_FILE_HASH_DIVERGENCE_OBSERVED`,
  `AUTHOR_EXCLUSIONS_NOT_IN_PLAN`, `ASSET_PLACEHOLDERS_UNRESOLVED`,
  `NO_NATIVE_APPLY_PERFORMED`, `SPF_PINNED_ROW_DIFFERS`.

## 6. Canonical bytes/hash и переносимость

- Новая проекция использует целочисленные mm + точные decimal-строки cm/m и
  строковые значения свойств материалов, чтобы не зависеть от JSON float
  serialization. Hash — SHA-256 canonical JSON тела без hash.
- Старые foundation-планы/хеши не изменялись; foundation float snapshot в
  `material_ref.properties` сохранён как есть. Заявлена воспроизводимость в
  одной среде CPython 3.14.7 (Windows); межплатформенный canonical hash
  **NOT RUN** (фактических прогонов на других платформах не было). Риск:
  Python `json` float serialization для старых планов и реализация SHA-256 в
  другом рантайме; новая проекция минимизирует float, но не доказывает
  побитовую идентичность на других платформах.

## 7. Границы доказательства этого гейта

Reference projection, координаты/владение, material validation, golden/hash
invariance и scope доказаны Python-тестами A01–A08/A10. Native type mapping,
native read-only execution, новый C++ harness и существующие GEN-1/world-fold
C++ проверки — **NOT RUN** из-за отсутствия изолированного UE build пути и
активных чужих `UnrealEditor`/`LiveCodingConsole`/`MSBuild`. Никакой
production-мутации, apply, spawn, записи сохранений, SPF/SAR/LOD/asset
runtime интеграции нет.
