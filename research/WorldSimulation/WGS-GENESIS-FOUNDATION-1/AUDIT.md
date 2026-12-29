# WGS-GENESIS-FOUNDATION-1 — AUDIT

Дата аудита: 2026-12-16. Аудит выполнен только чтением; WGS не менял чужие
worktree, репозитории SPF/SAR, настройки, логи и не запускал UE/UBT/Blender.
Все пути ниже — относительно корня соответствующего репозитория.

## 1. Найденные репозитории, worktree и pins (read-only)

| Репозиторий / worktree | Ветка | HEAD на момент аудита | Примечание |
|---|---|---|---|
| `C:/Users/Hasee/Desktop/projekt/Game` | `master` | `9058f15d63cf09731f010c7a13bc63494ad06069` | исходный HEAD для WGS; рабочее дерево содержало чужие untracked следы `.qwen/`, `.orch/`, `$null` — не трогалось |
| `C:/Users/Hasee/Desktop/projekt/Game-Playable` | `terralab/playable-experience-1` | `09216ab0bfcdfa34929d1a7d95f6e733d5f26375` | чужой worktree, грязный (DccMcpUnreal binaries и др.) — не трогался |
| `C:/Users/Hasee/Desktop/projekt/Game-Tree1B` | `terralab/blender-rd-2` | `d33a5cdd2616983c53b84743cd36419177b04f8f` | чужой worktree, untracked `Game/docs/TERRALAB-BLENDER-RD-2/` — не трогался |
| `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` (SPF) | `master` | `433341086bc3736dafd903958c085bda9c60a774` | read-only; SPF-STATUS фиксирует `SPF-MATTER-SEPARATION-CORE-PORT-1` и `production_integration=NOT_STARTED_OFF` |
| `C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime` (SAR) | `main` | первое чтение `6e9e28504d0a43d7427b7e3acba16491e8a72b66`, второе чтение `20b3162ca1ce0ee64bca16523cc376f42d8fab24` | HEAD сдвинул параллельный агент между чтениями; WGS ничего не писал. SAR-STATUS: `SAR-SPF-AUDIT-REMEDIATION-1`, `SAR_REMEDIATION_VERIFIED_LOCAL`, `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE` |

Созданный WGS worktree: `C:/Users/Hasee/Desktop/projekt/Game-WGS`, ветка
`terralab/wgs-genesis-foundation-1`, базовый commit
`9058f15d63cf09731f010c7a13bc63494ad06069`. Итоговый commit — один атомарный
commit только с файлами `tools/wgs/**` и
`Game/docs/WGS-GENESIS-FOUNDATION-1/**` (см. `REPORT.md`, `git log -1`).

## 2. Что уже есть в Game: подсистема | реализация и доказательство | переиспользование | пробел | предполагаемый контракт

| Подсистема | Существующая реализация и доказательство (путь/символ/тест/commit) | Переиспользование в WGS | Пробел | Предполагаемый контракт |
|---|---|---|---|---|
| Террейн GEN-1: heightfield, чанк, вода-дескрипторы | `Game/Source/Game/Terrain/StTerrainChunk.h/.cpp`: `StTerrain::HeightCm`, `BuildChunkMesh`, `HashChunk`, `BuildWaterDescriptors`, `ApplyToProcMesh`; `StTerrainChunkTests.cpp`; `Terrain/terrain-gates.json` `GEN-1 pass` (HashChunk Seed=1337 Coord=(0,0)=`14728171355113804687`), `run-20261207-120017` 4/4 | Только чтение формата/идей: world-координаты, детерминированный FNV, descriptors-only вода. Код не вызывается и не меняется | Нет декларативного рецепта, лимитов входа, авторских anchors/exclusions, логических ID, provenance, семантики «virgin/изменённая область» | WGS не заменяет GEN-1; будущий адаптер принимает проверенный `wgs.plan/1` и передаёт высоты/водоёмы существующим `StTerrain` API (см. `INTEGRATION_HANDOFF.md`) |
| Мир из зон, высоты, raster, материалы | `Terrain/StTerrainZones.h/.cpp`, `StTerrainZoneHeight.h/.cpp`, `Game/docs/data/world/{world,zones,height_rules,water,props,anchors}.csv`, `check_world.py`; `terrain-gates.json` `GEN-2e/g`: RasterHashFnv64=`12188749168393421555`, ZoneHeight raster=`2210131413028644417`, world fold=`11759603763693644600`; локальный read-only прогон `python Game/docs/data/world/check_world.py` 2026-12-16: `PASS`, seed=1337, zones=9, materials=5286, raster hash=`12188749168393421555`, anchors n=10 fails=0, water n=3 fails=0 | Идея единиц и ссылок на материалы из `materials.csv`; WGS-рецепты — собственные mm-fixtures, не привязаны к этим CSV | Зоны жёстко заданы данными мира 1024 м; нет версионируемого рецепта региона, авторского приоритета ограничений, проверки бюджета рецепта, ID объектов | `wgs.recipe/1` описывает регион явно; будущий адаптер может читать существующие CSV как read-only источник высот/границ, но это не сделано в текущем гейте |
| LOD/чанки/фокус | `Terrain/StTerrainLod.h/.cpp`: `ClassifyChunk`, `MakeLodParams`, `BuildLodChunkMesh`, `RingHasCollision`; Near/Mid/Far 16/8/4; `StTerrainWorld.cpp` `UpdateFocus`; `terrain-gates.json` `GEN-2b/k`, `TERRAIN-SUPPORT-1`, `LAKE-CONTACT-1A` (blocked) | Только то, что WGS plan хранит декларативный `kind`/пространственную область; LOD-представление не является ID | Нет контракта «категория LOD от WGS» и владения объектом на границе чанка; существующий мир — диск 512 м с чанками 32 м | WGS логический ID не зависит от LOD/резидентности; будущий LOD-адаптер получает `kind`/bounds, не назначает идентичность |
| Seed / детерминизм / scatter | `StTerrainChunk.cpp` `HeightCm` (integer hash), `StTerrainScatter.h/.cpp` `BuildScatterForChunk`, `HashScatter`, ring multipliers, `ScatterBudget`; `terrain-gates.json` `GEN-2f` scatter hash=`7489615385010170255` | Подход «seed+coord решает, без FMath::Rand»; WGS использует собственные SHA-256 потоки по доменам | Нет потоков по слоям/правилам (независимость слоёв), нет фиксированных anchors/exclusions/limits, нет версий правил | WGS: `Stream` = SHA-256 от `(domain, world_id, namespace, seed, region_id, layer, rule_id, purpose, counter)`; stream одного правила не сдвигается другим |
| Водоёмы / SPH / вода | `StTerrainWaterBridge.h/.cpp`: `BuildWaterBodies`, `ApplyWaterBodiesToCore` (ядро держит ОДИН REST body, остальные в `OutSkipped`, Warning); `StTerrainLakeVolume.*`, `RuneShallowWaterSubsystem.*` (read-only); `water-gates.json`; SPF/STATUS: production SPH stepping OFF, known-red REST | WGS ссылается на материал `Water` из каталога и описывает `water_body` как декларативный feature; термодинамику/SPH не считает | Нет интерфейса «создать virgin водоём из плана»; ядро принимает один body; частичный/полный охват и массы — вне WGS | WGS отдаёт `shape`/`params`/`material_ref` Water; физику и ledger ведёт существующий владелец (Bridge/SPH), WGS не пишет массы/энергии |
| Сохранение мира / зоны / история | `World/ZoneSaveGame.h`: `UZoneSaveGame` (`SchemaVersion`, `Zones`, `Bodies`, `BodyRecords`), `EZoneChangeType {Destroyed, Created, Transformed}`, `FZoneChangeRecord {TargetId, ChangeType, MaterialId, Position, VoxelCell}`, `FZoneBodyRecord {BodyId, ParentId, CutOrdinal, Role Source/Side/Chip/Dust/Tombstone, ...}`; `World/ZoneDisk.cpp`: footer `0x32444c57`, FNV32 checksum, temp-файл + `MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`, отказ перезаписать внешне изменённый слот; `World/ZoneStateSubsystem.h`: `RestoreZoneEx` статусы `Missing/Loaded/UnsupportedVersion/Corrupt/Dirty`, `QuarantinedZones`, `PublishCut`, `PublishBodySnapshot`; `World/world-gates.json` `AM-02/WORLD-SAVE-1` принят только по меди (owner accepted 2026-12-13), `WD1..WD3 open` | WGS не перезаписывает и не читает реальные слоты. Из идей взяты fail-closed статусы `Corrupt/UnsupportedVersion`, tombstone, checksum и атомарная замена | Нет world/region GUID, namespace, версии рецепта/генератора, понятия `virgin`, ревизии региона, контракта «применить план только к virgin-области»; tombstone привязан к cut-телу (ParentId/роль), а не к общему объекту; грязный слот/Dirty не равен праву на генерацию | Reference-модель WGS `WorldMemoryStore` (`tools/wgs/wgs_ref/world_memory.py`): явный `declare_virgin`, состояния `unknown/corrupt/unavailable/version_mismatch` fail closed, `revision`/`plan_hash`/`pinned` версии, tombstone, история, staged commit. Production-интеграция — отдельный гейт с WORLD-SAVE |
| Идентичность физических тел | `FZoneBodyRecord.BodyId/ParentId` (FName), `FZoneChangeRecord.TargetId` (FName, комментарий «e.g. actor name»); `Levels/ZoneBodyRestore.h` (read-only), `World/TerraWorldRestoreTests.cpp`; `World/world-gates.json` `AM-02` | WGS вводит собственную логическую систему ID `wgs:<namespace>:<region>:<layer>:<kind>:<key>` и хранит её отдельно | Логический ID генератора не обязан совпадать с FName/actor name/телом Chaos; таблица соответствия не существует | WGS-ID стабилен и не зависит от указателя/индекса/LOD; будущий адаптер обязан вести явную таблицу `logical_id -> authoritative body_id` у владельца памяти |
| SPF: каталог материалов и физсвойства | Репозиторий SPF pin `433341086bc3736dafd903958c085bda9c60a774`; `SPF-STATUS.md`: `Data/Materials/materials.csv` 5286 строк/38 колонок (в SPF-копии SHA-256 `4d1e1bbb...`), thermal core CORE_VERIFIED, UE plugin RUNTIME_VERIFIED только thermal bridge, production integration NOT_STARTED_OFF; Game-файл `Game/docs/data/materials.csv` (5286 строк) наблюдаемый SHA-256 `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1` | WGS читает **только** `Game/docs/data/materials.csv` read-only, пинит `catalog_sha256` + `row_sha256` + снимок свойств в `material_ref`; локальный fixture помечается `local_fixture`. SPF API не вызывается | Нет стабильного межрепозиторного API `ResolveMaterial(material_id, catalog_pin)`; две копии каталога имеют разные file-hash; SPF не интегрирован с Game | `material_ref = {material_id, catalog_source, catalog_sha256, row_sha256, properties}`; WGS не подставляет коэффициенты и не объявляет неизвестный материал известным (`UNKNOWN_MATERIAL`). Замечание аудита: в CSV у Water `category=Liquid`, `phystype=Water` — это фактические данные, не догадка |
| Adaptive Matter / начальные тела | `Game/docs/ADAPTIVE-MATTER-REVIEW-20261213.md`, `AM-03*.md`, `World/world-gates.json` AM-02; `Materials/*`; AM-02 принят только copper slice round-trip (owner accepted 2026-12-13), universal world persistence исключён | WGS хранит в плане только начальные декларативные `kind/shape/params/material_ref` + provenance | Нет публичного интерфейса «создать начальное тело в virgin-области с логическим ID и provenance»; AM владеет изменениями материи после создания | Будущий интерфейс `CreateInitialBody(plan_feature, logical_id, material_ref, provenance)` у владельца Game/AM, только после подтверждения virgin; дальнейшие физические изменения — не WGS |
| SAR: бюджеты/адаптация | `SangiusAdaptiveRuntime` pin (см. таблицу выше), `SAR-STATUS.md`, `SAR-NEXT.md`, `Data/SPFContract/v2.1/` (SPF-SAR-2.1 schema/semantic spec; SAR remediation verified local), `SPF` `SPF-SAR-INTERFACE.md` / `SPF-SAR-CONTRACT-HARDENING-1.md`; `actuator_grant=NONE_IN_THIS_GATE`, `runtime_integration=false` | WGS лимитирует только вход/план (число регионов/объектов/попыток/клеток маршрута/байт); runtime-бюджеты не трогает | Нет действующего runtime-контракта WGS->SAR; WGS не является actuator и не может просить SAR обойти лимиты | В текущем гейте WGS->SAR = NOT RUN; будущий read-only `EstimatePlanCost(plan)` без actuator; SAR владеет бюджетами/очередями, SPF — физической допустимостью |
| LOD / SIM-LOAD | `World/SimLoadGovernor.h/.cpp` (levels 0..3, FrameBudgetMs=33.3, census), `docs/SIM-LOAD.md`, `docs/SIM-LOAD-ADDENDUM.md`, `World/simload-gates.json`; `Terrain/StTerrainLod.h/.cpp` | WGS хранит декларативные `kind`/пространственные границы; не назначает SIM-LOAD уровень и не меняет caps | Нет таблицы `kind -> LOD category`; нет межсистемного контракта на бюджет объектов, создаваемых генерацией | Будущий LOD/Game адаптер получает `kind`/bounds/plan hash, сам решает представление и бюджет; ID не зависит от LOD |
| Asset Library / визуалы | `Data/MaterialVisualResolver.h/.cpp` (резолвер MI_ST для материалов/зон) и `Materials/MaterialVisualAuthor.*` — это материал/визуал, а не общая библиотека ассетов; отдельного стабильного asset-library контракта в Game не найдено | WGS не выдумывает ассеты: `asset_ref` либо отсутствует, либо только `placeholder:<name>` при `allow_placeholders=true`; иначе `UNKNOWN_ASSET`/`ASSET_PLACEHOLDER_NOT_ALLOWED` | Нет API проверки существования ассета и выдачи стабильной ссылки; отсутствует политика placeholder у владельца ассетов | WGS: `asset_ref` — явный placeholder с provenance; физические свойства берутся только из `material_ref`, а не из ассета; missing asset — диагностика, не тихая замена |
| Game/UE runtime, Monolith MCP | UE 5.8, `Game.uproject`; `docs/STATUS.md`, `docs/NEXT.md`; MCP-прокси в `AGENTS.md`, но в этой сессии не использовался; сборки/редактор не запускались | Никакого переиспользования runtime-кода нет и не требовалось для reference-гейта | Нет runtime адаптера WGS->UE/StTerrain/AM | `WGS_UE_RUNTIME_INTEGRATION = NOT RUN`; production_generation_enabled=false; automatic_world_mutation=false; master_merge=false |

## 3. Ответы на контрольные вопросы задания

- **Что уже генерируется и где авторитетное состояние.** Террейн/зоны/высоты/scatter/вода-дескрипторы
  генерируются детерминированно в `StTerrain::*` и `AStTerrainWorld` из
  `Game/docs/data/world/*.csv` + Seed. Авторитетное состояние мира/тел/истории — в
  `UZoneStateSubsystem`/`UZoneSaveGame`/`ZoneDisk` (слота на зону), у физики —
  Chaos/SPF/AM; WGS ничего из этого не дублирует.
- **Как различаются состояния.** У `UZoneStateSubsystem::RestoreZoneEx` есть
  `Missing/Loaded/UnsupportedVersion/Corrupt/Dirty` (fail closed/quarantine);
  понятия «новый virgin чанк/регион» как явного права на первичную генерацию нет.
  WGS reference-модель вводит явные состояния `virgin/generated/unknown/corrupt/
  unavailable/version_mismatch` и правило «только явно virgin».
- **Устойчивые ID.** У тел есть `BodyId/ParentId` (FName) с cut-порождением и
  `TargetId` для изменений; глобального namespace/ID мира/региона и рецепта нет.
  WGS вводит свои логические ID с namespace и provenance; равенство с
  авторитетным ID физтела не предполагается.
- **Легальные интерфейсы передачи результата.** Найден только read-only вход
  `Game/docs/data/materials.csv` и формат world CSV; публичного API «применить
  план WGS к virgin-области» нет — поэтому apply в этом гейте только reference-
  модель в памяти, без записи в реальные сохранения.
- **Что нельзя дублировать.** SPF (термо/материалы/физсвойства), SPH/вода (ledger,
  массы, энергия), Chaos-контакты/тела, WORLD-SAVE (слоты/история/tombstone),
  SAR (бюджеты/actuator), LOD/SIM-LOAD (представление/бюджеты), ассет-конвейер.
  WGS описывает только начальные условия и план с явным provenance.

## 4. Зависимости и ограничения среды

- Python 3.14.7 (Windows, `C:/Python314`), только стандартная библиотека:
  `json`, `hashlib`, `csv`, `unittest`, `subprocess`, `argparse`, `copy`,
  `heapq`, `re`, `pathlib`. Внешние пакеты (включая `jsonschema`) не
  добавлялись и не требуются; JSON Schema файлы — машинно-читаемое описание
  контракта, реальная проверка — строгий самописный валидатор.
- Сборка UE, UnrealEditor, LiveCodingConsole, UBT, Blender, Monolith MCP, сеть
  и платные API в этой сессии **не запускались**.
- `python Game/docs/data/world/check_world.py` запускался read-only в WGS
  worktree; вывод `PASS`; `git status` не показал изменений чужой зоны
  (файл `zone_raster_hash.txt` остался байт-идентичным).
