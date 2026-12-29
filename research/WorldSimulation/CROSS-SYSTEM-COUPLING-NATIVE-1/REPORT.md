# CROSS-SYSTEM-COUPLING-NATIVE-1 — REPORT (RU)

Дата: 2026-12-24. Проект: Sangius Terra / Adaptive Matter / TerraLab.
Baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae` (`codex/central-integration-1`),
ancestry `edf378e7f6949f5e3a51b5ea863ffaf34461367d` подтверждён.
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-CrossSystemCouplingNative-1`,
ветка `terralab/cross-system-coupling-native-1`. Другие worktree не изменялись.
UE/UBT/Editor/cook, GPU/RHI и компиляция C++ **не запускались**. Python CPU
эксперименты и статическая проверка выполнялись. Production не включён; все
адаптеры default-OFF.

## 1. Итоговый вердикт (честный)

| Флаг | Значение |
|---|---|
| CPU_EXPERIMENT_VERIFIED_SCOPED | PASS: E01–E16 (16/16), мутации 16/16 убиты, только reference harness |
| SOURCE_VERIFIED | статически: manifest, LF, source map, INPUT_LOCK; не компиляция |
| PASS_STATIC | манифест/LF/Python harness/syntax check прошли |
| NATIVE_SOURCE_CANDIDATE_UNVERIFIED | `src/cpp/` D1–D12, C++17, default-OFF |
| BUILD | NOT_RUN |
| TEST_EXECUTION_CPP | NOT_RUN |
| UE_NOT_RUN | true |
| GPU_NOT_MEASURED | true |
| RUNTIME_NOT_RUN | true |
| PRODUCTION_ACCEPTANCE | false |
| INDEPENDENT_REVIEW_PENDING | true |
| OVERALL | PARTIAL |

## 2. Что сделано по гейтам

### GATE A — preflight и заморозка входов
- Создан отдельный worktree и ветка; проверены git object и full SHA каждого
  кандидата. Все 16 входов существуют как commit, манифесты сверены по
  raw/canonical SHA256 (все перечисленные записи совпали, 0 mismatches).
- Для №14 найден фактический HEAD: `84bee5b0e666a9d4793b08fbceccc934ec4dc1cc`
  (`terralab/physical-crafting-and-manufacturing-rd-1`).
- Для №16 найден фактический HEAD: `3e2d2f22dbdbec86256a8d70f9005b134cebf7ca`
  (`terralab/electromagnetic-matter-interaction-rd-1`).
- `INPUT_LOCK.json` фиксирует 16 кандидатов, 15 read-only extras (ARS/SAR/SPF/
  WMS/WGS/SMS RD1–RD3/remediation/AM SPH candidate) и `blocked_inputs: []`.
- `SOURCE_MAP.md` содержит path:line@SHA реальных символов; `FILE_OWNERSHIP.md`
  зафиксирован до кода.

### GATE B — владение и конфликты
- `OWNERSHIP_MATRIX.json`: единственный владелец каждой величины, читатели,
  единицы, точность, момент публикации, generation/epoch, invalidation,
  сериализация, rollback.
- `COLLISION_MATRIX.json`: 16 коллизий (численные ядра, ledger, scheduler,
  material provider, SPH, J2/cohesive, topology, event store, contact, crafting,
  EM Joule, portal, ARS/SAR, worldsim aggregates, RD vs native, S06) с решением
  reuse/adapter/replace/defer. Похожие имена классов не объединялись слепо.

### GATE C — SPEC до экспериментов
- `SPEC.md`/`SPEC.json` фиксируют размерности, допуски, эталоны, начальное
  состояние, dt, число шагов, критерии отказа и precision policy.
- `CHANGELOG.md`: первый прогон сохранён в `raw/`; пороги после прогона не
  ослаблялись. 273.15/373.15 K — только предложение владельцу, не миграция.
- Вторая таблица материалов не вводилась; неизвестный материал → fail closed;
  недостающие EM/биологические свойства → UNKNOWN/UNSUPPORTED.

### GATE D — реальный исходный код сопряжения
`src/cpp/`: `CrossSystemTypes.h` (D1), `CrossSystemLedger.h` (D3),
`CrossSystemTransaction.h` (D2), `CrossSystemClock.h` (D4),
`CrossSystemFields.h` (D5), `CrossSystemAdapters.h/.cpp` (D6–D12),
`CrossSystemNativeTests.cpp` (скелет будущих UE-тестов). Всё C++17, без UE
заголовков, без правок production. HLSL не добавлен: GPU/RHI не запускались,
адаптер для CPU-контрактов не нужен; RD3 HLSL остаётся отдельным кандидатом.

### GATE E — CPU эксперименты и оракулы
`tests/harness/` (Python 3 stdlib) + `scripts/run_all.py`:
- E01 SI/finite/dt/overflow/unknown material; E02 транзакции и rollback exact hash;
  E03 контакт и angular momentum; E04 тепло/латент/thermal strain; E05 Архимед
  (DFSPH hydro NOT_RUN); E06 fine/coarse ledger PASS, hydro NOT_RUN; E07 RC/Joule/
  один thermal commit; E08 Lorentz/работа/реакция; E09 free fall/tidal/adaptive dt
  (tilted hydrostatic NOT_RUN); E10 local clocks/rates 0,0.1,1,5/политики A и B;
  E11 portal transform/once/stale; E12 crafting chain; E13 biomechanics;
  E14 worldsim/handoff/replay/clocks/WGS seed; E15 ARS/SAR budgets/order;
  E16 scoped end-to-end + production chain + EM chain (UE gameplay NOT_RUN).
- Raw outputs: `raw/E01.json`…`raw/E16.json`, `raw/all_results.json`.
- 16 мутаций реально меняют исполняемую ветку кода; каждая убита содержательной
  проверкой: `raw/mutations_results.json`, 16/16 killed. Baseline целевых
  сценариев PASS, мутанты FAIL, mutation_branch_applied=true.

### GATE F–H — DAG, память, handoff, пакет
- `INTEGRATION_DAG.json`, `PORT_MATRIX.json`, `ADAPTER_MATRIX.json`,
  `PERFORMANCE.md`, `MEMORY_BUDGET.json`, `OPEN_BLOCKERS.json`,
  `ACCEPTANCE_MATRIX.json`.
- `QWEN_AUDIT_BRIEF.md` (компактный, 12 приоритетных вопросов, replay-команды),
  `CODEX_HANDOFF.md` (baseline/candidate SHA, порядок патчей, feature flags,
  acceptance, rollback).
- `manifest.json` (raw SHA256 + git blob SHA1, LF-only, self-excluded) и
  `scripts/verify_manifest.py`.

## 3. Что проверено, а что нет

**Проверено (CPU_EXPERIMENT_VERIFIED_SCOPED):** логика контрактов D1–D5 и
scoped-модели D6–D12 в Python reference harness; rollback/ownership/ledger
инварианты; 16 мутаций; INPUT_LOCK всех 16 манифестов; LF/manifest пакета.

**Не проверено:** компиляция и линковка C++ (`BUILD=NOT_RUN`), выполнение
C++-тестов (`TEST_EXECUTION_CPP=NOT_RUN`), UE/PIE/TerraLab (`UE_NOT_RUN`),
GPU/RHI/FPS (`GPU_NOT_MEASURED`), DFSPH-гидродинамика на интерфейсе, C8
двусторонняя связь, непрерывные поля через портал, E3/E06 objectivity, HIGH04,
S06 monopole p95 (остаётся FAIL), EM B-H/PIC/MHD/FDTD, production integration.

## 4. Что потребуется Codex
1. Встроить `src/cpp` в отдельный compile unit (default-OFF), исправить
   возможные unity-коллизии имён префиксами `CrossSystem*`, собрать GameEditor.
2. Провести точные UE automation тесты по именам из `CODEX_HANDOFF.md`; не
   ослаблять проверки и не включать production по факту компиляции.
3. Закрыть `OWNER_DECISION_REQUIRED`: local-clock/portal policy, 273.15/373.15 K.
4. Не начинать с TerraLab: сначала minimal compilation unit + ledger/ownership +
   scoped coupled tests, затем WMS provider test-only, ARS observe, GPU/RHI.

## 5. Открытые проблемы
См. `OPEN_BLOCKERS.json`. Ключевые: E3/E06, HIGH04, nonconvex topology, Water S1
vmax/surface/cohesion, projection loss, mixed resolution, tilted hydrostatic, C8,
WATER_PROFILE_OPEN, WMS copper-only + отсутствие structural/water providers,
SAR/SPF mismatch, ARS native/lease, WGS production, EM deferred, S06 FAIL,
clock/portal policy, native build/test/GPU/runtime NOT_RUN.
