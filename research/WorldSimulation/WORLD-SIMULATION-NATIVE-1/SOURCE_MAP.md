# SOURCE_MAP — WORLD-SIMULATION-NATIVE-1

База: `7abb51be6d543091abc9835c6a63f0f2b225ccae` (codex/central-integration-1).
RD-источник: `f774594c` (review `1a225ea3`, `ACCEPT_WITH_NOTES`), worktree
`Game-WorldSimulation-RD1`, пакет `Game/docs/WORLD-SIMULATION-RD-1/`.
Лицензии: перенесены только алгоритмические принципы и собственный Python-прототип RD;
Cataclysm-DDA (CC BY-SA 3.0) реализация не копировалась; DF/Rain World/Qud/Kenshi — только
документированные принципы. Код в `Game/Source/Game/WorldSimNative/` — новая реализация.

## 1. RD prototype → C++ (все RD-пути по SHA f774594c)

| RD файл (строки) | C++ файлы | Матрица | Основание |
|---|---|---|---|
| `prototype/worldsim/canonical.py:1-96` | `WorldSimNativeJson.*`, `WorldSimNativeCrypto.*`, `WorldSimNativeEvents.cpp` (`WsStateHash`, `WsStableId`) | ADD_LOCAL | Чистый детерминизм; SHA-256/BLAKE2b/canonical JSON своими телами |
| `prototype/worldsim/faults.py:1-17` | `WorldSimNativeFaults.*` | ADAPT_EXISTING | Замена env-переключателя на RAII guard default OFF (безопасно для UE) |
| `prototype/worldsim/worldgen.py:1-243` | `WorldSimNativeWorldgen.*` | ADD_LOCAL | Нет production API генерации в базе; GEN-2 world.csv контракт совместим по seed/chunk/radius |
| `prototype/worldsim/events.py:1-378` | `WorldSimNativeEvents.*` | ADD_LOCAL | Нет production event journal; exceptions заменены error-кодами |
| `prototype/worldsim/store.py:1-233` | `WorldSimNativeStore.*`, `WorldSimNativeStoreFs.*` | ADD_LOCAL | Temp-only test store; production ZoneDisk/WMS не переиспользовались и не менялись |
| `prototype/worldsim/region.py:1-160` | `WorldSimNativeRegion.*` | ADD_LOCAL | Нет region simulation provider в `World/`; WMS остаётся durable authority (PROPOSED) |
| `prototype/worldsim/economy.py:1-560` | `WorldSimNativeEconomy.*`, `WorldSimNativeEconomyCausal.cpp` | ADD_LOCAL | Нет production-network API; модель изолирована |
| `prototype/worldsim/agents.py:1-260` | `WorldSimNativeAgents.*` | ADD_LOCAL | Нет runtime-агентов симуляции; отключённый модуль |
| `prototype/worldsim/society.py:1-620` | `WorldSimNativeSociety.*` | ADD_LOCAL | Калибровочная модель, не канон; изолирована |
| `tests/test_*.py` (32 unit) | `WorldSimNativeCoreTests.cpp`, `*StoreTests.cpp`, `*EconomyTests.cpp`, `*AgentsTests.cpp`, `*SocietyTests.cpp` | ADD_LOCAL | Automation-тесты в стиле существующих `IMPLEMENT_SIMPLE_AUTOMATION_TEST` |
| `tests/test_mutations.py` (11 mutants) | `WorldSimNativeMutationTests.cpp` | ADD_LOCAL | In-process RAII fault guard вместо subprocess env |
| `evidence/raw/*.json` | `fixtures/golden_vectors.json`, `fixtures/transition_schedules.json` | ADD_LOCAL | Golden expectations из raw и Python prototype f774594c |

## 2. Существующие символы базы 7abb51be (read-only, не изменялись)

| Путь:строка (7abb51be) | Символ | Роль в интеграции |
|---|---|---|
| `Game/Source/Game/World/GameTimeSubsystem.h:30-56` | `UGameTimeSubsystem::GameTimeSeconds`, `AdvanceGameTime`, `OnDayChanged` | PROPOSED источник абсолютного времени; persistence отсутствует (WS-B4) |
| `Game/Source/Game/World/WorldRulesData.h:30-53` | `DayLengthSeconds=86400`, SimLOD/бюджеты | Единицы времени совпадают с WsAgentDayS |
| `Game/Source/Game/World/SimLoadGovernor.h:44-94` | read-only p95/уровни | Будущий инженерный бюджет; адаптер не вызывает |
| `Game/Source/Game/World/SimLoadShard.h:60-108` | `FSimLoadShardLedger` mass ledger | Образец pure-logic core / double-ledger стиля |
| `Game/Source/Game/World/ZoneStateSubsystem.h`, `ZoneDisk.cpp:13-131` | per-zone lifecycle, temp+Replace, SchemaVersion 1/2, fail-closed | PROPOSED durable seam; в этой задаче не изменялся |
| `Game/Source/Game/Terrain/StTerrainLod.h`, `StTerrainWorld.h:32-161` | LOD/world/water descriptors | Water shape не определён; материализация воды отклоняется |
| `Game/Source/Game/WMS/WmsDryPlan.h`, `WmsCopperBridge.h` | WMS scoped copper runtime | Только scoped provider; общий WMS provider не заявляется (WS-B5) |
| `Game/docs/WGS-NATIVE-READONLY-HARNESS-1/` | WGS read-only fixtures | WGS generation pipeline не дублируется; адаптер только approved request |

## 3. Единицы и конверсии

Внутренние единицы C++ cores: s, m, kg, J, persons, AP (как в SPEC.json RD).
UE cm/cm-s на границе не конвертируются, потому что адаптеры не подключены к UE runtime;
будущий адаптер обязан делать конверсию ровно в одной точке (m*100=cm, kg→mass override и т.д.).
Время: `GameTimeSeconds` (double, s) — единственный авторитетный clock cursor (PROPOSED).
