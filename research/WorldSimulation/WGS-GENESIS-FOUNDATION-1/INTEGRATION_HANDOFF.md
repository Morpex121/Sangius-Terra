# WGS-GENESIS-FOUNDATION-1 — INTEGRATION_HANDOFF

Небольшие конкретные предложения будущим владельцам. **Никто из них не обязан
менять код сейчас**, и WGS-GENESIS-FOUNDATION-1 ничего в их подсистемах не менял.
Каждый пункт: требуемый интерфейс | зачем | владелец | проверка совместимости.

## 1. Game / существующий террейн (`StTerrain*`)

- **Интерфейс (предложение):**
  `ApplyWgsPlanToTerrain(plan, author_token) -> {applied_features, diagnostics}`
  — read-only adapter, который переводит mm -> cm (`x_cm = x_mm / 10.0` с
  явным округлением/допуском), читает `region.bounds_mm`, `surface/elevation_profile`,
  `water_body` anchors как вход для `StTerrain::BuildWaterBodies` /
  `BuildWaterDescriptors`, а `obstacle`/`terrain_step` — как будущие данные
  высот/коллизий. **Не заменять** `StTerrain::HeightCm/BuildChunkMesh/HashChunk`
  и не трогать `LodChunkMesh`/коллизии без отдельного гейта.
- **Зачем:** чтобы новая локация требовала рецепт + адаптер, а не новый
  фундаментальный генератор; сохранить доказанные GEN-1..GEN-2o хеши и
  бюджеты.
- **Владелец:** Terrain/Levels (`StTerrainWorld`, `StTerrainLod`,
  `StTerrainZoneHeight`, `StTerrainWaterBridge`).
- **Проверка совместимости:** отдельный изолированный тест/карта: GEN-1 hash
  `14728171355113804687` и world fold `11759603763693644600` неизменны на
  существующем входе; новый план не меняет `Debug`/старые CSV; material_ref
  резолвится через существующий `UMaterialData::ImportFromRow` /
  `MaterialVisualResolver`; для water сохраняется descriptors-only (без
  запечённых частиц в чанке).

## 2. WORLD-SAVE / память мира (`ZoneStateSubsystem`, `ZoneSaveGame`, `ZoneDisk`)

- **Интерфейс (предложение):**
  - `QueryGenerationTarget(world_id, namespace, region_id) -> {state:
    Virgin|Generated|Unknown|Corrupt|Unavailable|VersionMismatch, revision,
    pinned:{schema,ruleset,generator}, plan_hash, tombstones, history}`;
  - `CommitGenerationPlan(plan, expected_revision, author_token) -> {ok,
    status, code, revision}` с precondition-проверкой revision/состояния и
    атомарным сохранением;
  - `RecordEntityEdit/Delete` для WGS-логических ID (или явная таблица
    `wgs_logical_id -> authoritative_body_id`).
- **Зачем:** WGS не имеет права создавать/переинициализировать область без
  явного подтверждения virgin и не имеет права воскрешать tombstone/историю.
  Сейчас у `UZoneSaveGame` есть `SchemaVersion` (1/2), слот на зону
  (`ZoneState_<ZoneId>`), `ZoneDisk` footer/checksum/temp-replace и
  `RestoreZoneEx` fail-closed статусы, но нет world/region namespace/GUID,
  pinned версий генератора, ревизии региона и понятия `Virgin`.
- **Владелец:** WORLD-SAVE (`World/ZoneStateSubsystem.*`, `ZoneDisk.cpp`,
  `ZoneSaveGame.h`, будущий владелец общей памяти мира).
- **Проверка совместимости:** перенести сценарии T10–T15 на копии слотов в
  изолированной temp-папке (реальные `Game/Saved` не трогать): unknown/corrupt/
  unavailable/mismatch не становятся virgin; повторный apply не мутирует;
  edit/tombstone переживают повторную генерацию/перезагрузку; stale revision и
  инъекция ошибки не оставляют частичной записи; `AM-02` copper
  round-trip/known-red не ослабевают; `SchemaVersion` эволюционирует отдельным
  гейтом.

## 3. SPF (SangiusPhysicsFramework)

- **Интерфейс (предложение):**
  `ResolveMaterial(material_id, catalog_pin) -> {material_id, catalog_sha256,
  row_sha256, properties, version_status}` и, при необходимости,
  `DescribeAllowedMaterialIds()`; только чтение, без запуска расчётов из WGS.
- **Зачем:** `material_ref` в плане должен ссылаться на версионированный
  авторитетный каталог и свойства, а не на выдуманные коэффициенты. Сейчас WGS
  читает `Game/docs/data/materials.csv` read-only с пином SHA-256
  (`cc40118c...`); SPF-копия имеет другой file-hash (`4d1e1bbb...` по
  SPF-STATUS) — нужна явная синхронизация/pin-политика.
- **Владелец:** SPF (`Data/Materials/materials.csv`, `Core/python/spf/`,
  `SOURCE-MANIFEST.json`).
- **Проверка совместимости:** для набора Water/Copper/Granite/Quartz/Basalt/
  Loam/Soil сравнить `row_sha256`/свойства Game CSV и SPF-провайдера; убедиться,
  что WGS не обещает физику: SPH stepping OFF, thermal production integration
  остаются вне WGS; каталог-расширение не пиннит число строк.

## 4. Adaptive Matter / физические тела

- **Интерфейс (предложение):**
  `CreateInitialBody(feature, logical_id, material_ref, provenance) ->
  authoritative_body_id` только для подтверждённого virgin-региона; плюс
  `GetBodyIdForLogicalId(logical_id)`.
- **Зачем:** WGS создаёт только начальное описание (`shape/position/params/
  material_ref`), а телом и его дальнейшими изменениями владеет AM/Chaos. Нужна
  явная связь логического ID с авторитетным ID и запрет на переинициализацию
  истории.
- **Владелец:** Game/Adaptive Matter (`AM-*`, `Materials/MaterialState*`,
  `Levels/ZoneBodyRestore`).
- **Проверка совместимости:** два применения одного плана к virgin-области не
  создают дублей тел; после физического изменения/удаления повторный
  `apply_plan` отклоняется/не воскрешает объект; WGS не вызывает `SetMolten`/
  SLICE/GC/SPH и не переписывает `AM-02` сценарии.

## 5. SAR (SangiusAdaptiveRuntime)

- **Интерфейс (предложение):**
  read-only `EstimatePlanCost(plan) -> {bytes, body_count, estimated_memory,
  categories}`; в будущем — только через явного владельца и без actuator-прав
  WGS. WGS не должен получать право менять caps/CFL/очереди/точность.
- **Зачем:** дать автору/агенту оценку стоимости задачи до применения, не
  нарушая границу «SAR владеет бюджетами».
- **Владелец:** SAR (`SAR-STATUS.md`, `Data/SPFContract/v2.1/`,
  `WORK-SCHEDULER-CONTRACT.md`).
- **Проверка совместимости:** WGS не импортирует SAR; тесты WGS не меняют
  SAR-код; при будущей интеграции — прогон SAR contract scenarios v2.1 без
  ослабления и с `actuator_grant=NONE`, `runtime_integration=false` до
  отдельного решения владельца.

## 6. LOD / SIM-LOAD

- **Интерфейс (предложение):**
  таблица/сервис `ClassifyFeatureForLod(kind, bounds) -> lod_category`
  (декларативно), без назначения идентичности и без runtime-пределов от WGS.
- **Зачем:** WGS-план должен иметь возможность задать пространственные
  границы/категории для будущего представления, не подменяя LOD-слой и
  `SimLoadGovernor` (уровни 0..3, `FrameBudgetMs=33.3`, census).
- **Владелец:** LOD/SIM-LOAD (`Terrain/StTerrainLod.*`, `World/SimLoadGovernor*`,
  `docs/SIM-LOAD*.md`).
- **Проверка совместимости:** построить план с features всех видов и убедиться,
  что ни один ID/`canonical_hash` не зависит от LOD-категории/резидентности;
  бюджеты `terrain-gates.json`/`simload-gates.json` не меняются.

## 7. Asset Library / визуальный конвейер

- **Интерфейс (предложение):**
  `ResolveAssetRef(ref) -> {exists, stable_id, placement_requirements,
  placeholder_policy}`; для отсутствующих ассетов — диагностика либо явно
  разрешённый placeholder.
- **Зачем:** сейчас контракта библиотеки нет; WGS вынужден разрешать только
  `placeholder:<name>` при `allow_placeholders=true`, чтобы не подменять
  физические свойства молча. Нужно отделить визуальный ассет от материала.
- **Владелец:** Asset pipeline / визуалы (`Data/MaterialVisualResolver.*`,
  `Materials/MaterialVisualAuthor.*`, будущий asset library).
- **Проверка совместимости:** рецепт с `asset_ref="asset://..."` без
  зарегистрированного ассета получает `UNKNOWN_ASSET`/`ASSET_PLACEHOLDER_NOT_ALLOWED`;
  зарегистрированный ассет не меняет `material_ref` и физические свойства;
  golden-планы с placeholder остаются стабильными.

## 8. Геймдизайн / канон (`Game/docs/CANON.md`, владелец проекта)

- **Что нужно от владельца:**
  утвердить семантику `wgs.recipe/1`/`wgs.rules/1` (единицы mm, half-open
  владение, правило «только явно virgin», приоритет авторских anchors/
  exclusions, запрет автоматического воскрешения);
  определить, какие зоны/локации TerraLab считать virgin-областями и кто
  подписывает author acceptance;
  подтвердить, что канон не может задним числом стирать физическую историю
  через генератор; решить, нужны ли будущие слои E/F (социум/история/магия) и
  их схемы.
- **Проверка совместимости:** ревью `CONTRACT.md`/`ARCHITECTURE.md`;
  регрессия T01–T17; отдельный owner acceptance акт (WGS не ставит его сам).

## 9. Рекомендуемая последовательность будущих гейтов (не выполнять сейчас)

1. `WGS-TERRALAB-READONLY-ADAPTER-1` — read-only адаптер к существующему
   TerraLab/StTerrain (без записи в сохранения и без production-генерации).
2. `WGS-WORLD-MEMORY-HANDOFF-1` — согласование контракта `Query/Commit` с
   WORLD-SAVE на копиях слотов.
3. `WGS-SPF-MATERIAL-PIN-1` — единый пин каталога/`ResolveMaterial` между Game
   CSV и SPF.
4. Только после этого — отдельный owner-approved гейт на реальное создание тел
   (AM/Game) и runtime-интеграцию.
