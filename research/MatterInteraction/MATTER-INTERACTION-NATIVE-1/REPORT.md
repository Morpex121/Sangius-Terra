# MATTER-INTERACTION-NATIVE-1 — REPORT (RU)

Вердикт: **NATIVE_SOURCE_CANDIDATE_UNVERIFIED**.
`INDEPENDENT_REVIEW_PENDING = true`, `BUILD = NOT_RUN`, `TEST_EXECUTION = NOT_RUN`,
`RUNTIME = NOT_RUN`, `GPU/RHI = NOT_RUN`, `PRODUCTION_ACCEPTANCE = false`.
Статическая проверка наличия кода/структуры — `PASS_STATIC` (см. раздел 4).

Дата: 2026-12-24. Baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(`codex/central-integration-1`), ветка/worktree `terralab/matter-interaction-native-1`
(`C:/Users/Hasee/Desktop/projekt/Game-MatterInteraction-Native-1`).
RD-источник read-only: `terralab/matter-interaction-rd-1`
`becf3ed7768305ee001b4a19493574fd937ed30e` (descendant of reviews `1c234eb5`, `18f305ca`).
Preflight/ancestry/worktrees и ownership — `FILE_OWNERSHIP.md`, `SOURCE_MAP.md`.

## 1. Что реально реализовано (только новые локальные файлы)

Ни один существующий файл, `Game.Build.cs`, `Config`, `Content`, `.uproject`,
реестр или центральный диспетчер не изменялись. Новый код — pure-math C++ в
`Game/Source/Game/Materials/Matter/`, namespace `MatterNative`, без UObject
(кроме dormant адаптера к `UMaterialStateComponent`), без std-контейнеров и
исключений, с double-арифметикой в SI. Production call sites отсутствуют.

1. **Консервативный теплообмен** — `MatterThermalCore.{h,cpp}`:
   - `FMatterThermalGraph`: парные archived-потоки `q = G*(T_A-T_B)*dt` в Дж,
     симметричное применение snapshot→delta→commit, детерминированный порядок
     рёбер по `(StableId, NodeA, NodeB)`, явная проверка проводимости/ёмкости,
     автоматические детерминированные substeps по stability-bound (0..1],
     transactional-провал без частичной записи, ledger `BoundaryEnergyJ` для
     открытой границы с fixed-узлом и `FieldSourceEnergyJ` для внешнего
     источника; closed boundary даёт нулевой поток.
   - `AddFieldSource` — событие источника рунического поля с generation/idempotency,
     отказ без мутации состояния на stale/duplicate/nonfinite/negative-target/<0 K.
   - `MatterNativeConduction1DCN` — 1D Crank-Nicolson с Thomas solver (фактор 0.5
     исправленной Gate C версии), аналитический oracle `MatterNativeAnalyticCosine`.
   - `FMatterPhaseCV` / `FMatterEnthalpyMaterial` — энтальпийный фазовый CV
     (solid/liquid/vapor), явные параметры материала, отказ `NegativeEnthalpy`
     без мутации.
   - `ThermalConductionScale=20000` не изменён и не продублирован:
     `MatterAdapters` предоставляет SI series conductance по умолчанию и явный
     `bUseCalibratedGameScale` с формулой существующего `ApplyPair` только как
     test-only альтернативу.

2. **Enthalpy phase cycle (E3)** — `FMatterPhaseCV::AddHeat`,
   `MatterNativeStateFromEnthalpy`, `MatterNativeLatentMoved`: плато
   плавления/кипения, скрытая теплота, обратимость цикла на явном fixture
   (RD SPEC: cp_s=2217, cp_l=4217, cp_g=2067, Tm=273.15, Tb=373.15,
   Lf=350016, Lv=2350080); защита от отрицательной энтальпии. Водный профиль
   **не активирован**: `FMatterWaterProfileDecision` требует `bRatified=true`
   и явного authority; без этого `Unsupported` с `WATER_PROFILE_OPEN`.
   Новый факт baseline: на `7abb51be` `MakeWaterProfile()` делегирует в
   `TerraWaterCatalog` (latent 350016, cp_s 2217, cp_l 4217), т.е. старый
   сплит 334000/2090 из RD уже устранён, но `t_melt=273.0`/`t_boil=373.0`
   каталога отличаются от RD fixture 273.15/373.15 — вопрос остаётся OPEN,
   параметры молча не подменяются.

3. **Gas species / control volumes / reactions** — `MatterGasCore.{h,cpp}`,
   `MatterReactionCore.{h,cpp}`:
   - `FMatterGasChain`: идеальный газ `P=sum n R T/V` (`R` из
     `PhysicalUnits::MolarGasConstant`), archived pair updates с donor limits,
     conservative substeps `<= stability_bound`, transactional substep loop
     (негативные moles не коммитятся), closed/open boundary ledger
     `BoundaryNetMol`, `Inject` с generation/duplicate/negative/nonfinite/target
     отказами без мутации, `ZoneAverageEqualize` (информационное сравнение).
   - `FMatterChemistryData` — локальная модель/DTO (CH4/O2/CO2/H2O/N2; элементы
     C/H/O/N; молярные массы CL-03 выводятся из атомных масс; cp fixture),
     центральные таблицы не тронуты.
   - `FMatterReactionReactor`: стехиометрический extent с limiting reagent,
     element ledger, reaction heat `Q*extent`, idempotent event id, stale/
     duplicate/negative/nonfinite отказы без мутации; no duplicate/stale/overdraw.
   - `FMatterFireCascade`: `GAMEPLAY_ABSTRACT` (12 ячеек, ignition 600 K,
     rate cap 5/s, dt=0.02, 20000 шагов), energy/element/mass residuals,
     controls O2=0 и all-300 K не горят. Это не физический закон горения.

4. **Active chunks / fine↔coarse** — `MatterActiveCoarseCore.{h,cpp}`:
   - `FMatterDiffusionGrid`: full archived update и incremental active-chunk
     loop (dirty frontier, adjacency, touched deltas, stable chunk order);
     `StepActiveBudgeted` ограничивает число активных чанков за вызов и отдаёт
     `BacklogChunks`/`bContinuation`, применяя симметричные потоки без потери
     энергии; `bDropBoundaryMutation` — только тестовый mutant путь.
   - `MatterNativeCoarsen`/`MatterNativeRefine`: консервативный перенос mass/
     volume/species/enthalpy, template-volume refine, измеряемая
     `MatterNativeRefinedGradientLoss`, `MatterNativeMaxCoarseTempError`
     (H/C identity, не accuracy metric).

5. **Поля/руны, материалы, WMS/ARS/SAR, coupling** — `MatterAdapters.{h,cpp}`:
   - `MatterNativeCaptureFieldSource` + `MatterNativeResolveFieldDeposit`:
     один общий путь «поле+среда → deposit», без per-rune C++ веток; разные
     среды дают разный ΔT через cp/density; coverage Full → volumetric,
     Partial → `bNeedsBoundarySplit`, Outside → явный no-op; фазовое пересечение
     флагируется по явному материалу; `QFieldJ` не дублирует существующий
     `FieldResolution` ledger.
   - `MatterNativeBuildEnthalpyMaterial` — read-only провайдер из
     `FMaterialProfile`; `bDecomposesInsteadOfMelting` → `Unsupported`; Water
     заблокирован без явного override.
   - `MatterNativeCommitHeatToState` — dormant адаптер к существующему
     `UMaterialStateComponent::ApplyHeatEnergy/ApplyVolumetricHeatEnergy`
     (не вторая температура/фаза).
   - `MatterNativeBuildSmsPropertyProposal` — только предложение property
     update, структурный solver не тронут.
   - `FMatterWmsSnapshotDto` (gas/phase) — `bPersistable=false`,
     `bPreserveLegacySave=true`, ничего не пишет; `FMatterArsVisualSnapshot` —
     read-only (`bMutatesPhysics=false`); `FMatterSarBudgetProposal`/work mapping —
     advisory, `bActuatorGranted=false`, `bSchemaMatchClaimed=false`.
   - `FMatterLocalCouplingMailbox` — локальная bounded очередь запрос/ответ
     (не глобальный bus): generation/frontier/idempotency, детерминированный
     порядок `(TickId, StableNodeId, RequestId)`, stale-at-drain отказ.

## 2. Тесты (написаны, НЕ запускались)

`MatterNativeCoreTests.cpp` + `MatterNativeAdapterTests.cpp`, guard
`#if WITH_DEV_AUTOMATION_TESTS`, имена `Game.Materials.Matter.*`:
E1 `ThermalConductionCosine`; E2 `GasExchangeConservation`; E3
`PhaseCycleLatentHeat`; E4 `ReactionElementConservation`; E5
`FireCascadeAbstract`; E6 `UpdateOrderPermutation`; E7 `ActiveChunksExact`;
E8 `CoarseTransferClosure`; E9 `GuardsRejectUnchanged`; `MutantControls`
(все 8 mutant paths); `ThermalGraphConservation`; `AdapterContracts`;
`CouplingMailbox`; `FrozenSpecFixture`. Пороги взяты из
`FIXTURES.json`/RD `SPEC.json`; ожидаемые E8 gradient-loss и mutant-числа —
из RD raw как orientational oracle, не из запуска C++. 10 RD unit-тестов и
8 mutant cases перенесены; `PORT_MATRIX.json` содержит построчный mapping.
Точные будущие команды — `INTEGRATION_HANDOFF.md` (не запускались).

## 3. Что не сделано / осознанно заблокировано

- Нет сборки/компиляции/UE/UBT/UHT/Editor/Monolith/GPU/RHI/тестов/PIE.
- Водный контракт, gas schema, reaction table/element ledger, event queue,
  SPH stepping (OFF), SAR/SPF mismatch, WMS water provider, ARS AM mutable
  contract остаются открытыми (`OPEN_BLOCKERS.json`), документально не закрыты.
- E7 p50 ratio (RD Python 0.28) в C++ не измеряется; performance — NOT_MEASURED.
- SPF/AM numerical core, SPH и SMS solver — чужие задачи, не изменялись.

## 4. Статические проверки и evidence

- `git status --short` до правок: clean; изменены/добавлены только
  `Game/Source/Game/Materials/Matter/*` и `Game/docs/MATTER-INTERACTION-NATIVE-1/*`.
- `git diff --check` ( после staging новых файлов ) — exit 0, пробельных
  ошибок нет; предупреждения Git про LF→CRLF ожидаемы для репозитория (AGENTS §7).
- JSON-файлы (`FIXTURES.json`, `PORT_MATRIX.json`, `OPEN_BLOCKERS.json`,
  `manifest.json`) прогнаны через Python `json.load` — OK; Python-скрипт
  `gen_manifest.py` сгенерировал 24 записи, `verify_manifest.py` дал
  `RESULT=PASS entries=24` (совпадение bytes, git blob SHA-1 и SHA-256,
  полнота списка).
- Простая текстовая проверка баланса скобок/строк во всех 15 C++ файлах —
  True; запрещённых `std::`, `throw`, `try`, TODO нет (совпадение `entry`
  не является try). Это не компиляция и не синтаксический анализ компилятором.
- C++ статический review: уникальный префикс `MatterNative`/`MatterNativeTest`/
  `MatterNativeAdapterTest`, без `std::`, без exceptions, без глобальных
  singleton, без изменения shared headers, без anonymous-namespace помощников
  (unity-дисциплина: статические помощники имеют префикс `MatterNative`);
  includes проверены; UObject lifetime только в dormant адаптере (`NewObject` в
  тесте, без хранения raw UObject*); парсинг/физические тесты НЕ выполнялись.
- `FIXTURES.json` фиксирует SPEC-параметры, CL-01..CL-03 и provenance
  `becf3ed7...`; `manifest.json` — git blob SHA-1 + SHA-256 всех файлов задачи.

## 5. Файлы

Код: `Game/Source/Game/Materials/Matter/` (15 файлов, см. `SOURCE_MAP.md`).
Документы: этот `REPORT.md`, `SOURCE_MAP.md`, `PORT_MATRIX.json`,
`FILE_OWNERSHIP.md`, `INTEGRATION_HANDOFF.md`, `OPEN_BLOCKERS.json`,
`FIXTURES.json`, `manifest.json`, `scripts/gen_manifest.py`,
`scripts/verify_manifest.py`.
