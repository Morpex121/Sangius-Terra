# SOURCE MAP — WORLD-SIMULATION-RD-1

База: `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (master), ветка `terralab/world-simulation-rd-1`,
worktree `C:/Users/Hasee/Desktop/projekt/Game-WorldSimulation-RD1`. Дата доступа: 2026-12-24.

## 1. Внешние первичные источники (подробно — `GATE-A.md`, `evidence/gate-a-sources.json`)

| ID | Класс | Источник | Пин / путь / символ |
|---|---|---|---|
| S-01 | SOURCE_VERIFIED | Cataclysm-DDA LICENSE/README | `39571268b92b8e63777a2b2986ad86e83eb0ff15`; `LICENSE.txt:1` — CC BY-SA 3.0; отдельные шрифты OFL/GPL/Apache |
| S-02 | SOURCE_VERIFIED | seed в save и overmap noise | `src/savegame.cpp:1862`; `src/overmap.cpp:2048,2076,2090,2137,3584` (`g->get_seed()`); `src/rng.cpp:200-218` (`rng_set_engine_seed`) |
| S-03 | SOURCE_VERIFIED | ленивая загрузка/выгрузка регионов | `src/overmapbuffer.cpp:101-125,247-252`; `src/mapbuffer.cpp:68-82,178-231,282+` (`clear_outside_reality_bubble`, uniform quad skip) |
| S-04 | SOURCE_VERIFIED | событийная очередь и сериализация | `src/timed_event.cpp:399-410`; `src/savegame.cpp:1654-1655,1855-1856,1916` |
| S-05 | SOURCE_VERIFIED | стабильные ID и миграции | `src/savegame.cpp:84,1642-1645,1849-1850,413,494,599-600` |
| S-06 | SOURCE_VERIFIED | бюджет обновления NPC | `src/npc.cpp:3557,3694-3705` (`calendar::once_every`) |
| S-07 | SOURCE_VERIFIED | производство/требования/календарь | `src/faction_camp.cpp:325,1142,1809,4642-4663`; `src/requirements.cpp:952+` |
| S-08 | DOCUMENTED | Dwarf Fortress | `bay12games.com/dwarves/features.html`, `/dwarves/`, `/dwarves/dev_now.html` (persistent world, history, retire/unretire; invisible sites 01/20/2010); код закрыт |
| S-09 | DOCUMENTED/UNKNOWN | Rain World | `rainworldgame.com` (dynamic ecosystem, 1600 rooms, 12 regions); TIGSource devlog HTTP 403; внутренности UNKNOWN |
| S-10 | DOCUMENTED/UNKNOWN | Caves of Qud | `cavesofqud.com/`, `/roadmap/`, wiki `Sultan` oldid 78882 (generated histories, historic sites, cults, villages, world seeds) |
| S-11 | DOCUMENTED/UNKNOWN | Kenshi | `lofigames.com/about-kenshi/`, Steam app 233860 (870 km², world never stops moving, no level-scaling); внутренности UNKNOWN |

## 2. Локальные интерфейсы проекта (подробно — `GATE-D.md`)

| Файл (от `Game/Source/Game/`) | Символы / строки | Роль в сопоставлении |
|---|---|---|
| `World/GameTimeSubsystem.h`, `.cpp` | `GameTimeSeconds`, `AdvanceGameTime`, `OnDayChanged`; `.cpp:11-17,45-60` | единственный клок; persistence отсутствует |
| `World/WorldRulesData.h` | `DayLengthSeconds=86400`, `SimLodNearUU/Mid/Far`, `ActiveBodyBudget=350`, `SimLodFluidParticleBudget=3000` (`30-53`) | правила клока/LOD/бюджета |
| `World/SimLoadGovernor.h` | `FrameBudgetMs=33.3`, `CalmP95Ms=28`, `WindowSeconds=2`, `WindowsToRise=2`, `CalmHoldSeconds=8`, `MinSecondsBetweenTransitions=3`, `MaxLevel=3` (`44-60`); read-only API (`73-94`) | read-only бюджетные сигналы |
| `World/SimLoadShard.h`, `.cpp` | `FSimLoadShardLedger`, `ClassifyShard`, `BuildBatch`, `SplitAggregate`, `HashBatch` (`h:60-108`, `cpp:35-229`) | образец mass ledger и pure-logic core |
| `World/ZoneStateSubsystem.h`, `.cpp` | `RecordZoneChange`, `SaveZone`, `RestoreZoneEx`, `ForgetZone`, `PublishCut`, `EZoneLoadStatus` | per-zone lifecycle, fail-closed |
| `World/ZoneDisk.cpp` | `Footer`, FNV hash, `Replace` (temp+MoveFileExW WRITE_THROUGH), `WriteZone`, `RestoreZoneEx` (`13-131`) | crash-safe паттерн и expected-hash guard |
| `World/ZoneSaveGame.h` | `FZoneChangeRecord`, `FZoneBodyRecord`, `UZoneSaveGame::SchemaVersion`, `ZoneSlotName` (`14-193`) | схема/версия и FName-ID |
| `World/ZoneBodyEvents.cpp` | `FlushAtTeardown`, `PublishCut`, `PublishBodySnapshot`, `SaveZone` (`41-132`) | порядок событий/валидация |
| `Terrain/StTerrainLod.h` | `ELodRing`, `ClassifyChunk`, `MakeLodParams`, `RingHasCollision`, `BuildLodChunkMesh` | рендер/коллизия LOD ≠ sim LOD |
| `Terrain/StTerrainWorld.h` | `Seed=1337`, `RadiusM=512`, `MaxChunkRebuildsPerCall=4`, `FocusHysteresisM=8`, `UpdateFocus`, water descriptors (`32-161`) | бюджетная очередь и разделение дескрипторов |
| `Terrain/StTerrainZones.h` | `RasterHashFnv64`, `DominantZoneIndex`, CSV-зоны (`10-45`) | детерминированные world-данные |
| `Game/docs/data/world/world.csv` | `seed=1337,diameter_m=1024,chunk_m=32` | константы, выровненные в R&D worldgen |

## 3. WMS/WGS/ARS/SAR (read-only, чужие worktree)

| Система | Файл-источник | Статус/граница |
|---|---|---|
| WMS | `C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2/docs/WMS/WMS-INTEGRATION-HANDOFF-1/README.md:14-18,37` | `WMS_01B_INDEPENDENT_ACCEPTED_SCOPED` только R2 `89026028`; integration flags false; blockers B1/C1/D1/D2/E1/F + PROV-1 |
| WGS | `C:/Users/Hasee/Desktop/projekt/Game-WGS/Game/docs/WGS-INTEGRATION-READY-1/REPORT.md:3-15,123-131` | `WGS_INTEGRATION_CANDIDATE_READY` offline TEST_ONLY; production/runtime flags false |
| ARS | `C:/Users/Hasee/Desktop/projekt/Game-ARS-02/Game/docs/ars/ARS-SAR-CONTRACT-DRAFT.md:1-5,93-96` | render-only visual lifecycle, default OFF, shadow only, schema match NOT_VERIFIED |
| SAR | там же | proposal-only budget/priority, no actuator, runtime false |

## 4. R&D-артефакты (собственный каталог `Game/docs/WORLD-SIMULATION-RD-1/`)

| Требование/эксперимент | Код | Тесты | Сырые данные |
|---|---|---|---|
| канонический JSON, ID, хэши | `prototype/worldsim/canonical.py` | все модули | `evidence/raw/reproducibility.json` |
| мутационные переключатели | `prototype/worldsim/faults.py` | `tests/test_mutations.py` | `evidence/raw/mutations.json` |
| детерминированная генерация мира | `prototype/worldsim/worldgen.py` | `tests/test_worldgen.py` | `evidence/raw/worldgen.json` |
| событийный журнал, snapshot/replay, миграция | `prototype/worldsim/events.py` | `tests/test_events.py` | `evidence/raw/events.json` |
| регион с движущимся объектом, save/load | `prototype/worldsim/region.py` | `tests/test_region.py` | `evidence/raw/region.json` |
| краш-безопасное тестовое хранилище | `prototype/worldsim/store.py` | `tests/test_store.py` | `evidence/raw/store.json` |
| производственная сеть, active↔remote, сравнение моделей, причинный дефицит | `prototype/worldsim/economy.py` | `tests/test_economy.py` | `evidence/raw/economy.json` |
| автономные агенты с бюджетом | `prototype/worldsim/agents.py` | `tests/test_agents.py` | `evidence/raw/agents.json` |
| агрегированная модель империй Жизни/Смерти | `prototype/worldsim/society.py` | `tests/test_society.py` | `evidence/raw/society.json` |
| бенчмарк/сбор сырых данных | `prototype/worldsim/benchmark.py` | — | `evidence/raw/*.json`, `evidence/raw/benchmark.log` |
| запуск/манифест/проверка хэшей | `scripts/run_all`, `scripts/make_manifest.py`, `scripts/verify_manifest.py` | — | `evidence/run-all.log`, `evidence/tests.log`, `manifest.json` |
| спецификация/отчёт/handoff | `SPEC.json`, `GATE-*.md`, `REPORT.md`, `INTEGRATION_HANDOFF.md`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `LICENSE_MATRIX.md` | — | `manifest.json` |
