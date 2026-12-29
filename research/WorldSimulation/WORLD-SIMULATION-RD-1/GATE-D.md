# GATE D — архитектурное сопоставление с реальными интерфейсами проекта

Статус Gate D: **PARTIAL (offline design mapping + handoff; production integration НЕ выполнялась и не разрешена)**.
Все API ниже — **существующие** символы исходников baseline `edf378e7…` (если не помечено PROPOSED).
Новые глобальные системы не вводились; production-код не менялся.

## 1. Что реально есть в проекте (SOURCE_VERIFIED, baseline `edf378e7`)

| Зона / файл | Реальный интерфейс / факт | Что это означает для R&D |
|---|---|---|
| `World/GameTimeSubsystem.h:30-56`, `.cpp:11-17,45-60` | `GameTimeSeconds` (double), `DayIndex`, `AdvanceGameTime(float)`, `OnDayChanged`; таймер 1 с, не Tick; `DayLengthSeconds=86400` (`WorldRulesData.h:30-32`) | Единственный существующий игровой клок. **Персистентности `GameTimeSeconds` в save нет** (cpp не пишет на диск) → будущему координатору нужен контракт сохранения/загрузки часов или привязка к WMS; в R&D это blocker, не «уже есть». |
| `World/WorldRulesData.h:34-53` | `SimLodNearUU=5000`, `SimLodMediumUU=15000`, `SimLodMediumTickSeconds=0.5`, `SimLodFarTickGameHours=1`; `ActiveBodyBudget=350`, `SimLodFluidParticleBudget=3000` | LOD-тиры уже задуманы как distance-based; но это правила для физики/воды, не региональная симуляция мира. |
| `World/SimLoadGovernor.h:14-26,44-60,73-94` | Бюджет-губернатор: p95 окно 2 с, `FrameBudgetMs=33.3`, `CalmP95Ms=28`, `WindowsToRise=2`, `CalmHoldSeconds=8`, `MinSecondsBetweenTransitions=3`, лестница уровней 0..3; `VfxCapScale` — только телеметрия (owner question); read-only API `GetLevel/GetP95Ms/GetStatsString` | Готовый кандидат на **read-only** источник бюджетных сигналов/предложений; не владелец состояния мира, не актуатор. |
| `World/SimLoadShard.h:15-108`, `.cpp:35-229` | Классы `Body/Aggregate/Vfx`; `FSimLoadShardLedger {BodiesKg,AggregatesKg,DustKg}` (double); `TotalKg()`; `BuildBatch` сохраняет массу, `SplitAggregate`, `HashBatch` FNV-1a | Образец разделения «представление vs физическая масса»: агрегат/пыль не теряют массу; **pure logic без UObject** — хороший шаблон для будущего `WorldSim` core. |
| `World/ZoneStateSubsystem.h:8-26,32-84`, `.cpp:16-96` | `RecordZoneChange`, `GetZoneChanges`, `SaveZone`, `RestoreZone/RestoreZoneEx`, `ForgetZone`, `PublishCut/PublishBodySnapshot`, `EZoneLoadStatus {Missing,Loaded,UnsupportedVersion,Corrupt,Dirty}`; авто-сейв на дискретных событиях, не Tick; Forget только player action | Готовая модель fail-closed жизненного цикла зоны и «одна запись на зону»; забывание не по времени. |
| `World/ZoneDisk.cpp:13-19,23-39,69-95,97-131` | `Footer=0x32444c57`, FNV-хеш, temp + `MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`; запись запрещена, если существующий слот не совпал с `LoadedHashes`; `SchemaVersion` 1/2; проверка хвоста/строк; статусы `Corrupt/UnsupportedVersion` | Это уже почти референсная crash-safe запись: temp+replace+trailer+expected-hash guard. R&D store добавляет manifest + previous generation + явные точки сбоя; **не заменяет** production/WMS формат. |
| `World/ZoneSaveGame.h:14-51,97-193` | `FZoneChangeRecord`, `FZoneBodyRecord` (BodyId/ParentId/Role/MassKg/InternalEnergyJ/...), `UZoneSaveGame::SchemaVersion`, per-zone slot `ZoneState_<ZoneId>` | Стабильные ID уже FName-based (BodyId/ParentId/TargetId); будущая стабильная ID-схема должна быть совместима с FName и не ломать существующие BodyRecords. |
| `World/ZoneBodyEvents.cpp:41-47,49-97,99-120,122-132` | `FlushAtTeardown`, `PublishCut` (Tombstone+2 Side+1 Dust validation), `PublishBodySnapshot`, `SaveZone` → `ZoneBodyPersistence::Collect` | Готовый порядок teardown-flush и валидации целостности; пример lifecycle `spawn→cut→publish→save→restore` (WMS-INVENTORY). |
| `Terrain/StTerrainLod.h:8-56` | `ELodRing {Near,Mid,Far,Outside}`, `ClassifyChunk(Coord, FocusM)`, `MakeLodParams` (Near 16×200см, Mid 8×400, Far 4×800), `RingHasCollision` только Near, `BuildLodChunkMesh` со сшивкой границ | LOD террейна — **рендер/коллизия**, не симуляция региона; симуляционный LOD нельзя отождествлять с ring. |
| `Terrain/StTerrainWorld.h:32-64,69-84,132-161` | `Seed=1337`, `RadiusM=512`, `SeaLevelCm`, `MaxChunkRebuildsPerCall=4`, `FocusHysteresisM=8`, `IsmStepBudgetMs=8`, `BuildWorld` идемпотентен, `UpdateFocus` с очередью и гистерезисом; water descriptors (GEN-1 contract), SPH не трогается | Образец ограниченной по бюджету очереди перестройки и явного разделения «данные-дескрипторы vs физика/SPH». |
| `Terrain/StTerrainZones.h:10-45` | `StTerrainZonesWorldRadiusM=512`, CSV-зоны, `DominantZoneIndex`, `StTerrainZonesContainsPoint`, `RasterHashFnv64`, `ZoneMaterialExists` | Детерминированные world-данные и FNV-хэш растра — совместимо с seed/каноническим хэшем R&D. |
| `docs/data/world/world.csv`; `docs/data/world/check_world.py` | `seed=1337, diameter_m=1024, chunk_m=32, heightfield_m=2` | R&D worldgen сознательно выровнен по этим константам; генератор оригинальный. |

## 2. Сопоставление WMS / WGS / ARS / SAR (scoped, без расширения до общего PASS)

| Система | Зафиксированный принятый/наблюдаемый scope | Владелец/зона | Что **нельзя** выводить |
|---|---|---|---|
| **WMS** (`Game-WMS-01C-R2/docs/WMS/WMS-INTEGRATION-HANDOFF-1/README.md:14-18,37`) | `WMS_01B_INDEPENDENT_ACCEPTED_SCOPED` только для exact R2 `89026028…` standalone; integrated runtime/crash/durability/lossless flags = false; `WMS_INTEGRATION_READY` blocked (B1/C1/D1/D2/E1/F + PROV-1) | durable envelope/revision/epoch/identity/tombstone; НЕ физика/игровой бюджет/world lifecycle | Нельзя говорить «WMS принят» или «persistence PASS»: это scoped-приёмка standalone-ядра, интеграционный lifecycle остаётся blocked. |
| **WGS** (`Game-WGS/Game/docs/WGS-INTEGRATION-READY-1/REPORT.md:3-15,123-131`) | `WGS_INTEGRATION_CANDIDATE_READY` — только offline TEST_ONLY candidate (planner/validator/recipes/adapters); production flags false, `wms_contract_ratified=false`, `production_generation_enabled=false`, `runtime_called=false` | генерация/планирование региона, кандидат baseline (unratified) | Нельзя считать генератор ratified или runtime-интеграцией; B-WMS-CONTRACT/B-WATER-SHAPE и др. открыты. |
| **ARS** (`Game-ARS-02/Game/docs/ars/ARS-SAR-CONTRACT-DRAFT.md:1-5,93-96`) | Draft/shadow only; render-only visual lifecycle, NoCollision, default OFF; `ARS_SAR_SCHEMA_MATCH=NOT_VERIFIED`, `ARS_SAR_RUNTIME_INTEGRATION=false` | визуальное представление, никогда не collider/physics authority | Нельзя выдавать shadow-валидацию за runtime visual integration или за физическую/симуляционную модель. |
| **SAR** (там же) | Proposal-only budget/priority; `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `SAR_SCHEMA_MATCH=false`, runtime=false | предложения бюджета/приоритета, без мутации физики/актуатора | Нельзя считать SAR актуатором/адаптером AM или разрешением на автоматическое управление LOD. |
| **World/Terrain baseline** (раздел 1) | Реальные WD3/SimLoad/GEN-2 интерфейсы существуют, но **не** являются системой региональной симуляции/истории/экономики | clock, zone persistence, budget, terrain LOD | Нельзя назвать существующий код «готовым persistent world»: нет region simulation state machine, event journal, production network, society model. |
| **R&D WORLD-SIMULATION-RD-1** | Offline Python reference + spec + evidence; production changes = 0; все integration flags = false | только доказательство принципов и handoff | Не production acceptance, не UE parity, не разрешение на merge/push/интеграцию. |

**Итог:** ни одна из WMS/WGS/ARS/SAR не даёт общего PASS для world-simulation lifecycle; scoped-статусы сохранены как есть и не расширяются.

## 3. Предлагаемые минимальные адаптеры и ownership (PROPOSED, НЕ существующий API)

1. **Единый владелец времени региона (PROPOSED).** Использовать существующий `UGameTimeSubsystem::GameTimeSeconds` как единственный монотонный клок; регион хранит `LastIntegratedGameTimeSeconds` и режим `{Active, RemoteEvent, Aggregated}`. Переключение режима сначала закрывает интервал `[LastIntegratedGameTimeSeconds, now]` под старым режимом, затем атомарно меняет режим; сумма интервалов = прошедшему времени. Два владельца времени запрещены. *Не реализовано в production; персистентность клока отсутствует (blocker B5).*
2. **Симуляционный LOD отдельно от рендерного (PROPOSED).** `AStTerrainWorld::UpdateFocus`/`ELodRing` остаются визуально-коллизионным контуром и не управляют симуляцией. Будущий pure-logic core (по образцу `SimLoadShard`) получает на вход `{region_id, sim_time, mode, budget}` и возвращает дельты; `USimLoadGovernorSubsystem` даёт только read-only предложения бюджета/приоритета (не актуатор).
3. **Persistence (PROPOSED, через WMS).** WMS — durable authority, когда ratification появится; R&D store (temp+fsync+replace+manifest+prev generation+checksum) — только офлайн-референс и тест-хранилище. Существующий `ZoneDisk::WriteZone` уже требует совпадения `LoadedHashes` для существующего слота (`ZoneDisk.cpp:76-81`) и fail-closed статусов; будущий provider снапшота региона обязан следовать тому же принципу: один писатель на регион, snapshot+event tail, schema version, миграция только явная, tombstone не воскрешать, auto-rollback поверх более новой ревизии запрещён.
4. **События/ID (PROPOSED).** Namespace-префикс + стабильный ID (в R&D blake2b-128 от канонического ключа; в UE — совместимый с `FName` формат, проверить коллизии/длину). События — append-only с seq/prev_hash; дубликат по idempotency key — no-op, конфликт — отказ; очередь событий региона привязана к абсолютному `GameTimeSeconds`.
5. **Производственная сеть/социум (PROPOSED, вне runtime).** В текущем `Source` нет production-network API; вводить его в этом R&D нельзя. R&D-модель — офлайн-референс для будущего data-driven графа (рецепты/потоки/запасы/явные источники/стоки), с физическим ledger отдельно от социальных ESTIMATE.

## 4. Порядок событий, отказоустойчивость, миграция, rollback

- **Жизненный цикл региона:** load snapshot (fail-closed: Missing/UnsupportedVersion/Corrupt/Dirty) → replay event tail → acquire single clock interval → Active/RemoteEvent/Aggregated → on switch close interval → persist snapshot/delta (WMS/WD3 pattern) → evict only after durable commit (WMS discipline).
- **Отказоустойчивость:** двойной тик/пересечение границ/дубликаты/out-of-order/подмена/частичная запись/повреждённый checksum — все проверены негативными тестами и мутантами (Gate C); production-версия обязана иметь те же явные ошибки, не silent reset.
- **Детерминизм:** seed+coords как чистая функция, канонический порядок, отсутствие глобального RNG; в UE отдельно проверить порядок float-сумм/архитектуру (offline Python не доказывает C++/UE bitwise parity).
- **Миграция схемы:** v1→v2 (stock→stocks, units=SI) сохраняет ID и количества, идемпотентна; неизвестная версия → отказ. В production аналог — `UZoneSaveGame::SchemaVersion` + явные миграции; новые поля только с версией.
- **Rollback:** весь R&D — docs-only каталог `Game/docs/WORLD-SIMULATION-RD-1/`; откат = revert этого каталога. Любая будущая интеграция — feature flag default OFF, атомарный revert; WMS durable state не откатывать автоматически.

## 5. Что НЕ делалось

- Не менялись `Game/Source`, `Config`, `Content`, `Build.cs`, `.uproject`, существующие контракты/гейты, чужие worktree.
- Не запускались UE/UBT/GPU/Monolith; не делались merge/push.
- Не придумывались существующие API: все пометки PROPOSED явно отделены от SOURCE_VERIFIED.
