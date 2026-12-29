# WORLD-SIMULATION-NATIVE-1 — отчёт (RU)

**Вердикт:** `NATIVE_SOURCE_CANDIDATE_UNVERIFIED` / `PARTIAL` по runtime-интеграции.
`INDEPENDENT_REVIEW_PENDING`, `BUILD=NOT_RUN`, `TEST_EXECUTION=NOT_RUN`, `RUNTIME=NOT_RUN`,
`PRODUCTION_ACCEPTANCE=false`. Выполнен только source-only перенос и подготовка тестов;
C++ не компилировался, тесты не запускались, UE/UBT/UHT/Editor/Monolith не вызывались.

## 0. Preflight (факты репозитория)

- Основной worktree `C:/Users/Hasee/Desktop/projekt/Game`: HEAD `edf378e7f6949f5e3a51b5ea863ffaf34461367d`,
  ветка `master` (не была чистой: чужие untracked `.qwen/tmp/*`, `.orch/`, `.codex-attachments/`,
  `Saved/Logs/MonolithCalls.jsonl`; не трогались).
- Центральная интеграционная база: `codex/central-integration-1` = `7abb51be6d543091abc9835c6a63f0f2b225ccae`
  (worktree `Game-CentralIntegration`); `git merge-base --is-ancestor edf378e7 7abb51be` = 0.
  Выбранный общий SHA базы: **`7abb51be6d543091abc9835c6a63f0f2b225ccae`**.
- Собственный worktree: `C:/Users/Hasee/Desktop/projekt/Game-WorldSimulation-Native1`,
  ветка `terralab/world-simulation-native-1`, старт от `7abb51be`, clean status до правок.
- RD-источник: `terralab/world-simulation-rd-1` = `f774594c` (review-кандидат `1a225ea3`,
  `ACCEPT_WITH_NOTES`, docs-only); WGS `c14b0961` (`WGS-INTEGRATION-READY-1`), WMS `c96827ec`
  (`WMS-INTEGRATION-READY-1`, scoped lifecycle). Все три SHA проверены `git cat-file -t` = commit.

## 1. Что реализовано (реальные тела функций, не TODO)

Новые локальные файлы только в `Game/Source/Game/WorldSimNative/` (namespace `WorldSimNative`,
никаких production call sites, ссылок из существующих файлов и изменений Build.cs/Config/Content):

1. `WorldSimNativeCrypto.*` — SHA-256, BLAKE2b (8/16 байт), big-endian u64 из digests.
2. `WorldSimNativeJson.*` — канонический JSON (sorted keys, compact separators, ASCII escapes,
   finite-only), strict parser, Python-compatible `repr(float)` (shortest round-trip, fixed/scientific
   порог -4/16), banker's rounding `round(x, digits)`, UInt для 64-битных transfer hash.
3. `WorldSimNativeFaults.*` — 11 именованных тест-мутантов; default OFF, только RAII `FWsFaultGuard`
   в тестах; никаких env-переменных и production-переключателей.
4. `WorldSimNativeWorldgen.*` — seed+coordinate value-noise worldgen, domain-separated hash-функции,
   чанки/биомы/ресурсы/поселения/история, canonical sort, проверка permutation chunk_order,
   sample_height_points по 4 разрешениям.
5. `WorldSimNativeEvents.*` — event journal с sha256 hash-chain, идемпотентность по event_id и
   idempotency_key, Conflict/OutOfOrder/Chain/UnsupportedSchemaVersion, snapshot+tail replay,
   v1→v2 миграция (stock→stocks, units=SI, сохранение ID, идемпотентность, fail-closed).
6. `WorldSimNativeStore.*` + `WorldSimNativeStoreFs.*` — temp-only crash-safe store:
   temp→flush/fsync→replace→manifest→prev manifest, sha256, 6 crash-point инъекций,
   fallback на previous generation и явный `StoreCorrupt`. Никаких production `Saved` путей.
   Атомарность на уровне ОС не заявляется сверх используемых вызовов (MoveFileExW/FlushFileBuffers
   на Windows, rename/fsync на POSIX).
7. `WorldSimNativeRegion.*` — аналитическое движение объекта, ровно одна передача через x=0,
   сохранение/загрузка на 6 точках времени, unload/reload региона без дубля груза.
8. `WorldSimNativeEconomy.*` + `WorldSimNativeEconomyCausal.cpp` — сеть источников/процессов/стоков,
   per-material ledger, event-driven / full-tick / aggregated, active↔remote clock cursor,
   single-tank analytic oracle, causal deficit trace grain→flour→bread.
9. `WorldSimNativeAgents.*` — 40 агентов, потребности, per-day AP cap, frame cap 32,
   min-heap event-driven с детерминированным tie-break `(time, agent_id, index)`, full tick,
   food ledger; scaling N=100/400/1600.
10. `WorldSimNativeSociety.*` — Life/Death провинции, physical ledger (persons, grain kg, fuel J),
    ESTIMATE-индексы отдельно от физики, policy transfers только через записи ledger, shocks,
    ensemble 32 seeds × 3650 days, cost_probe без per-person цикла.
11. `WorldSimNativeAdapters.*` — локальные PROPOSED-адаптеры: domain-separated seed,
    stable entity ID + generation guard, approved materialization request (water shape unresolved →
    отказ `water_shape_unresolved`), absolute clock cursor, zone-delta validate/apply + commit
    в инъецированный store (fail-closed unknown schema), handoff-транзакция с idempotent commit,
    cargo conservation, snapshot/rollback.

## 2. Тесты (написаны, НЕ запускались)

`WorldSimNative*Tests.cpp` — 32 unit автоматизации `Game.WorldSim.*` (полный аналог 32 unit
Python-набора: worldgen 4, events 7, store 3, region 4, economy 5, agents 4, society 5) +
1 mutation-контроль на 11 мутантов + 2 adapter-теста = 35 automation test cases.
Длинный ensemble 32×3650 присутствует как обычный тест (source-only, не запускался).
Golden fixtures: `fixtures/golden_vectors.json` (canonical JSON/hash векторы, worldgen/events/
region/economy/agents/society hashes), `fixtures/transition_schedules.json`
(20 смешанных active/remote расписаний, seed 424242). Происхождение: сгенерированы Python-прототипом
RD `f774594c` и сверены с `evidence/raw/*.json`; C++ флоат-форматирование документировано как
потенциальный источник расхождения (WS-B3).

## 3. Статическая проверка

- `git diff --check` — чисто (только добавленные файлы).
- Изменённых общих файлов нет; `Game.Build.cs`, `.uproject`, `Config`, `Content`, существующий
  `Game/Source/Game/**` не менялись. Новые `.cpp` подхватятся модулем `Game` при будущей сборке
  через существующий glob; UHT-файлов и новых зависимостей нет.
- Исключения C++ не используются (UE-совместимый стиль: error-коды/результаты), нет `using namespace`
  на namespace-scope, уникальные префиксы имён для unity build.
- Runtime-активация отсутствует: ни один новый символ не вызывается из production-кода.

## 4. Ограничения и вердикт

Код не собран и не исполнен: возможны compile/link ошибки и расхождения floating formatting
против Python на конкретных значениях. Все C++ tests = NOT_RUN; performance = NOT_MEASURED.
Production integration, WMS/WGS/ARS/SAR runtime и owner acceptance не выполнялись и не заявляются.
Итог: `NATIVE_SOURCE_CANDIDATE_UNVERIFIED` (source-only candidate), требуется независимый аудит
Qwen, центральная интеграция Codex и разрешённая сборка/прогон владельцем.
