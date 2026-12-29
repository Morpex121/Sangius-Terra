# WGS-TERRALAB-READONLY-ADAPTER-1 — AUDIT

Дата: 2026-12-16. Работа только в WGS worktree
`C:/Users/Hasee/Desktop/projekt/Game-WGS`, ветка
`terralab/wgs-genesis-foundation-1`; baseline WGS
`09ce29ebd5f9226a2bf22abf1dc0db677950826c`, базовый Game commit
`9058f15d63cf09731f010c7a13bc63494ad06069`. WGS foundation PASS — reference,
не независимая приёмка; всё ниже — локальная проверка исполнителя.

## 1. Preflight и наблюдаемые pins (read-only)

- WGS worktree перед изменениями: HEAD `09ce29ebd5f9226a2bf22abf1dc0db677950826c`,
  ветка `terralab/wgs-genesis-foundation-1`, clean; baseline является ancestor
  (`git merge-base --is-ancestor` exit 0). T01–T17 повторно: 17/17 PASS,
  golden manifest hashes совпали (`mixed_lab =
  f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d`).
- Независимая проверка hand-authored fixture: `tools/wgs/golden/golden_expected.json`
  сверен с текущим planner по counts/kinds/layers/materials/fixed positions/all
  IDs для water_lab/metal_lab/mixed_lab и region_a/region_b — 5/5 matched.
  Это **executor-local** проверка, не независимый аудит. Evidence:
  `tools/wgs/evidence/preflight_adapter_baseline.json`.
- Наблюдаемые чужие репозитории (не изменялись):
  - Game `master` `9058f15d63cf09731f010c7a13bc63494ad06069`;
  - Game-Playable `terralab/playable-experience-1`
    `09216ab0bfcdfa34929d1a7d95f6e733d5f26375` (грязный чужой worktree);
  - Game-Tree1B `terralab/visual-material-trial-1`
    `e461ea12cd273d4dc6a868864afe74bc61057b43`;
  - SPF `master` наблюдаемый HEAD `6cdaaf00b3ebff4ad679827f9bc5189fed02880d`;
    канонический pin для чтения — `433341086bc3736dafd903958c085bda9c60a774`
    (через `git show <pin>:Data/Materials/materials.csv`);
  - SAR `main` `20b3162ca1ce0ee64bca16523cc376f42d8fab24`;
  - WMS worktrees `Game-WMS-01A` / `Game-WMS-01B`
    `d23d46cedbfb285c0c606de98439778e91279a49`; WMS-01A docs прямо помечают
    contract candidate как **NOT RATIFIED / NOT IMPLEMENTED / NO RUNTIME
    INTEGRATION** (`wms_contract_ratified=false`). WMS API не вызывался и не
    реализовывался параллельно.
- Хеши прочитанных контрактов/исходников: `tools/wgs/evidence/adapter_source_manifest.json`
  (Game docs/world/source files, SPF pinned blobs: materials.csv
  `4d1e1bbb...`, schema.json `e2fed2fa...`; WMS-01A blobs: contract candidate
  `d274179b...`, owner decisions `a133fd1f...`, envelope schema `7c32e650...`,
  provider contract `bfaf11c4...`; SAR-STATUS blob `1b6e1af6...`).
- Наблюдаемые процессы: `UnrealEditor` PID 15904, `LiveCodingConsole` PID
  14380, `MSBuild` PID 2760/8852 активны. В `Game-WGS` отсутствуют
  `Game/Binaries` и `Game/Intermediate`. Изолированный UE build/harness не
  запускался, чужие процессы/output не трогались.

## 2. Аудит реальных объявлений и call sites (Game commit 9058f15d)

| Файл / символ / строка | Роль | Факт для адаптера |
|---|---|---|
| `Game/Source/Game/Terrain/StTerrainChunk.h:44` `StTerrain::HeightCm(int32 Seed, float WorldXCm, float WorldYCm)`; `.cpp:46` | чистый height noise в мировых cm, 3 октавы value-noise, world coords | источник высот GEN-1; адаптер его не заменяет и не вызывает |
| `StTerrainChunk.h:47` `BuildChunkMesh(const FChunkParams&)`; `.cpp:79` | строит `FChunkMesh {Verts, Tris, Normals}`; `FVector` local XY/Z cm | вершины локальны (0..Cells*CellSize), Z в cm; `FChunkParams` не является региональным дескриптором |
| `StTerrainChunk.cpp:79-84` | `OriginX = Coord.X * Cells * CellSize`; world-sample Z | chunk stride всегда 3200 cm по `MakeLodParams`; при `CenterChunk=(0,0)` actor-local = world-grid |
| `StTerrainChunk.h:50` `HashChunk(const FChunkMesh&)`; `.cpp:146` | FNV-1a 64 по counts + байтам `FVector`/`int32` | доказанный GEN-1 хеш `14728171355113804687` (Seed=1337, Coord=(0,0)); адаптер не трогает |
| `StTerrainChunk.h:54` `BuildWaterDescriptors(const FChunkParams&, const FChunkMesh&, float SeaLevelCm)`; `.cpp:170` | `FWaterVolumeDescriptor {FBox2D BoundsCm; float SurfaceZCm}`: прямоугольные XY-объединения ниже sea level | **единственный реальный тип**, в который частично проецируется `water_body`: BoundsCm/SurfaceZCm; дескриптор не является созданным SPH/REST body |
| `StTerrainLod.cpp:8` `StTerrainLodChunkSizeM = 32.0f`; `.h:29/34/38/49` `ClassifyChunk`, `MakeLodParams`, `BuildLodChunkMesh` | чанк 32 м; Near 16×200 cm, Mid 8×400, Far 4×800 → ширина всегда 3200 cm; кольца Near<96, Mid<256, Far | подтверждён chunk stride 3200 cm = 32 m; регион WGS не привязан к кольцам LOD |
| `StTerrainWorld.h:34/38/43/47/51`: `AStTerrainWorld::Seed=1337`, `CenterChunk=(0,0)`, `RadiusM=512`, `SeaLevelCm=0`, `WaterDepthFloorCm=0`; `.cpp:85-87` `SetRelativeLocation((Coord-CenterChunk)*ChunkWidthCm,...)`; `.cpp:109` `HashChunk`; `.cpp:127` `BuildWaterDescriptors`; `.cpp:919` `BuildScatterForChunk`; `.cpp:1384-1424` | chunk actor placement and focus; `ChunkCm = 32*100=3200`; chunk lookup `FloorToInt(MinLocal/ChunkCm)` | подтверждает floor-деление по 3200 cm и выбор `CenterChunk=(0,0)` как явной convention адаптера |
| `StTerrainZones.h:26/30/43` `LoadZonesFromCsv`/`DominantZoneIndex`/`StTerrainZonesMaterialNameExists`; `.cpp:211-242` | зоны из CSV; проверка материала читает `docs/data/materials.csv` и вызывает `UMaterialData::ImportFromRow` | зоны — глобальный слой мира 1024 м, не регион WGS; `FZoneDef` не несёт фиксированные объекты/маршруты |
| `StTerrainScatter.h:13/34` `StTerrainScatterChunkM=32`, `FScatterInstance {PosM, YawDeg, Scale, RuleIndex, ZoneIndex}`; `.cpp:170-171/225-237` | scatter декоративных props: PosM = метры (внутри cast во float), hash-jitter сетка, visual-only (ISM NoCollision) | `FScatterInstance` не несёт материал/форму/коллизию/начальную температуру и не является фиксированным объектом; адаптер не выдумывает маппинг объектов в scatter |
| `StTerrainWaterBridge.h:16/32/41` `FWaterBody`, `BuildWaterBodies`, `ApplyWaterBodiesToCore` | descriptors → REST volume: ядро держит один body, остальные `OutSkipped` | адаптер **не** создаёт `FWaterBody`/SPH/REST и не пишет ledger; только `FWaterVolumeDescriptor`-поля |
| `Game/Source/Game/Data/MaterialData.h:23` `UMaterialData`; `:189` `ImportFromRow`; `.cpp:100-210` | `UMaterialData::ImportFromRow(UMaterialData*, const TMap<FString,FString>& Row)` — импорт строки CSV в поля `MaterialId`, `Category`, `PhysicalType`, `Density`, `HeatCapacity`, `SpecificHeatSolid`, `MeltingPoint`, `BoilingPoint`, ... | реальный путь разрешения материала; `HeatCapacity` fallback на legacy/840 только при <=0; адаптер проверяет сырые значения CSV и не использует fallback |
| `Data/MaterialDataTests.cpp:51-90`, `Data/DataSchemaTests.cpp:83`, `Terrain/StTerrainZones.cpp:211` | call sites/чтение `docs/data/materials.csv` как источника истины | подтверждает, что CSV — авторитетный вход, а не только Python fixture |
| `Data/MaterialVisualResolver.h` (`GetVisualMaterial*`) | выбор `MI_ST_*`/Twinmotion визуального материала по `MaterialId`/category | визуальный резолвер, не источник физических свойств и не Asset Library; адаптер его не вызывает |

### Координаты и единицы (подтверждено исходниками)

- TerraLab world XY в сантиметрах; chunk stride `32 м = 3200 cm = 32000 mm`
  (`StTerrainWorldChunkSizeM = 32.0f`, `ChunkWidthCm`, `MakeLodParams`:
  `Cells * CellSizeCm = 3200` во всех кольцах).
- `AStTerrainWorld` прикрепляет чанк на
  `(Coord - CenterChunk) * 3200 cm`; `CenterChunk` по умолчанию `(0,0)`;
  `BuildChunkMesh` сэмплирует высоты в `Coord * Cells * CellSize` cm. Адаптер
  фиксирует convention: **plan XY == TerraLab world XY (mm -> cm), origin
  (0,0), CenterChunk=(0,0), без rebasing региона**.
- Scatter `PosM` — метры, остальные Terrain/Water структуры — сантиметры;
  адаптер хранит и cm, и m как точные десятичные строки.
- Half-open ownership WGS (`[min,max)`) — отдельная политика адаптера; она не
  выводится из `StTerrain` (у TerraLab чанки через floor, зоны через
  contains с epsilon slack), поэтому ownership проверяется отдельно.

## 3. Аудит материалов

- Авторитетный вход: `Game/docs/data/materials.csv`, observed file SHA-256
  `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1`
  (5286 строк).
- SPF canonical pin `433341086bc3736dafd903958c085bda9c60a774`;
  `git show <pin>:Data/Materials/materials.csv` SHA-256
  `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69`
  (1606299 bytes). Хеши файлов **различаются**; автоматическая эквивалентность
  каталогов не предполагается.
- Используемые в golden-рецептах материалы: Water, Granite, Basalt, Copper,
  Quartz, Loam. Сравнение выбранных колонок
  `id,category,phystype,density,specific_heat_solid,t_melt,t_boil` между Game
  CSV и SPF pinned blob: **6/6 совпали** (строки одинаковы). Это evidence
  только для этих строк, не ратификация общего каталога и не разрешение
  `WGS_CATALOG_AUTHORITY_RESOLVED`. Snapshot:
  `tools/wgs/fixtures/spf_pinned_material_rows.json`.
- Единицы из SPF pinned `Data/Materials/schema.json` (SHA-256 `e2fed2fa...`):
  `density` kg/m^3, `specific_heat_solid` J/(kg*K), `t_melt`/`t_boil` K,
  `t_boil=0` означает absent (`zero_is_missing=true`).
- Фактические значения (Game CSV): Water (`category=Liquid`, `phystype=Water`,
  density 1000, cp_s 2217, t_melt 273, t_boil 373); Granite (Rock/Stone,
  2700/769/1500/0); Basalt (Rock/Stone, 2950/852/1573/0); Copper
  (Metal/Metal, 8960/889/1358/0); Quartz (Crystal/Crystal, 2650/479/1983/0);
  Loam (Soil/Soil, 1350/1177/1400/0).
- `UMaterialData::ImportFromRow` читает `phystype` через enum
  `EMaterialType`, `category` в FName, `density`/`t_melt`/`t_boil` в float,
  `HeatCapacity` из `specific_heat_solid` (с legacy/840 fallback только если
  <=0). В проекции значения хранятся как точные decimal-строки с единицами;
  fallback не применяется, `UMaterialData` asset не создаётся.

## 4. Почему native C++ harness / GEN-1 проверки — NOT RUN

- В WGS worktree отсутствуют `Game/Binaries`, `Game/Intermediate`,
  `Game/Saved`; сборка `GameEditor` с нуля потребовала бы общего UE
  build-output/DDC и длительного UBT, а в системе активны чужие
  `UnrealEditor` PID 15904, `LiveCodingConsole` PID 14380, `MSBuild` PID
  2760/8852. По инструкции AGENTS.md (`EDITOR_RUNNING`) и задания гейта чужие
  процессы/сборки/output не занимались.
- Минимальный отдельный C++ файл с реальными UE-типами (`FChunkParams`,
  `FWaterVolumeDescriptor`, `UMaterialData`, `TArray/FVector/FName`) требует
  UHT/generated headers, UE include/link toolchain и поэтому не является
  изолированной проверкой без полноценной сборки. Файл-заглушка/несобранный
  «harness» не добавлялся, чтобы не имитировать native type mapping.
- Следовательно: `WGS_NATIVE_TYPE_MAPPING = NOT RUN`,
  `WGS_NATIVE_READONLY_EXECUTION = NOT RUN`, `A09 = NOT RUN`,
  `WGS_GEN1_WORLD_FOLD_INVARIANCE = NOT RUN`.
- `Game/docs/data/world/check_world.py` запускался (read-only Python
  validator; вывод `PASS`, seed=1337, raster hash
  `12188749168393421555`, anchors 10/0 fails, water 3/0 fails). Это проверка
  pinned world CSV, **не** реальный GEN-1 C++ тест и не подмена его.

## 5. Остаточные зависимости для будущих владельцев

1. WMS-01A — только draft candidate; нужен ратифицированный контракт
   namespace/revision/virgin/commit, прежде чем применять проекцию к миру.
2. Единый пин/резолвер материала Game <-> SPF (`WGS_CATALOG_AUTHORITY_RESOLVED`
   не заявлен).
3. Реальные native типы для surface/terrain_step/фиксированных объектов/
   obstacles/routes в TerraLab отсутствуют; для них нужны отдельные
   контракты/владельцы, а не выдуманное соответствие.
4. Безопасный изолированный UE build/test harness (без чужого редактора) для
   `WGS_NATIVE_TYPE_MAPPING`, `WGS_NATIVE_READONLY_EXECUTION`,
   `WGS_GEN1_WORLD_FOLD_INVARIANCE` и будущей runtime-интеграции.
5. Recipe author exclusions не входят в `wgs.plan/1`; для их проекции нужен
   отдельный контракт/поле плана.
