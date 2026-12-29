# INTEGRATION_HANDOFF — Gate D (архитектурное сопоставление, без правок production)

Baseline: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`. Gate A `fc974e81`, Gate B `2b78f7a4`
(+ `a77cf53e` CL-01), Gate C `54eab47d`. Все внешние контракты прочитаны read-only;
production `Source/Config/Content/Game.Build.cs/.uproject` не изменялись. Offline-выводы не
являются production acceptance.

## 1. Реальные интерфейсы проекта (не выдуманные)

| Зона | Фактический интерфейс / владелец | Что предлагается использовать |
|---|---|---|
| Материал, энтальпия, фаза | `FMaterialProfile` (`Materials/MaterialProfile.h:25-138`): `InternalEnergy_J`, `EnthalpyJPerKgAtTemperature`, `GetStateFromEnthalpy`, `AddHeatEnergy`, `SolidFraction`; `UMaterialStateComponent` (`MaterialStateComponent.h:19-107`) `ApplyHeatEnergy`, `ApplyVolumetricHeatEnergy`, surface/core nodes, burning fuel | Единственный писатель тепла/энтальпии узла; CV-адаптер только формирует `dQ` и коммитит через существующий API, не хранит вторую копию `T/Phase` |
| Контактный граф / теплопроводность | `UThermalPropagationSubsystem` (`ThermalPropagationSubsystem.h:17-97`, `.cpp:449-614`): Chaos PreSolve -> SPSC batch -> persistent edges, 0.25 s timer, `ApplyPair`, expiry 0, wake ΔT>1 K | Не запускать второй thermal-солвер на тех же рёбрах. Сначала shadow-режим/расширение существующего графа; владелец геометрии контакта = Chaos/этот subsystem |
| Контактные реакции/огонь | `UMaterialContactReactions` (`MaterialContactReactions.cpp:58-176`): 0.25 s timer, self-ignition 450 K, radius-rule 3000 cm/+20 K/cap 24, `MaterialReactions` 3-entry table | Пометить текущий fire-radius как `GAMEPLAY_RULE`; физико-химическую ветку (элементы/молекулы) подключать только через owner-decision и отдельный ledger, не смешивать с теплопроводностью |
| EM | `UEMNetworkSubsystem` (`EMNetworkSubsystem.h:14-117`, `.cpp:348-511`): тот же contact graph, harmonic conductance, 8 sweeps, 0.1 s, Joule split 50/50 | Полевой источник/сток для CV-узлов; не дублировать `ApplyHeatEnergy` за EM |
| Поля/руны | `FFieldState`, `FEnvironmentState` (`Runes/FieldState.h:95-275`); `URuneMatrix::ApplyChain`, `URuneEffectSolver::BuildEffectPackage` (`RuneEffectSolver.cpp:73-185`); `FieldResolution` (`FieldResolution.cpp:5-155`) | Единый вход рун: **внешний источник** (`FFieldState`/delta, `FRuneEffectPackage`, coverage/split) -> **среда** (`FEnvironmentState` cp/k/humidity, `FieldResolution` Full/Partial/Outside) -> **результат** (`QFieldJ`/`TemperatureDelta`/`ThermalShock`/`ApplyVolumetricHeatEnergy`). 44 руны не получают по отдельному скрипту |
| Вода/SPH | `WaterSph::FCore` (`WaterSphCore.h:21-115,170-260`): REST/LocalActive/Far, caps 512/4096, ledger double, latent 350016; `URuneShallowWaterSubsystem.h:117-222`; `AStTerrainLakeVolume.h:25-105` | Владелец объёмной воды/льда остаётся SPH/facade/lake; CV-граф может обмениваться с ним только через явный интерфейс `FVolume`/ledger, без второй симуляции. Production SPH stepping OFF |
| Бюджет/активность | `USimLoadGovernorSubsystem` (`SimLoadGovernor.h:42-147`): p95 33.3 ms, hysteresis/caps/census; terrain LOD; water tiers | Источник бюджета/деградации; CV-слой только читает бюджет и предлагает работу, не вводит второй governor |
| Персистентность | WMS (`Game-WMS-01C-R2` pin `d46865db`): envelope v1.1, canonical JSON, SHA-256, revision/fence/tombstone, worker thread, `ST.Wms.CopperRuntime` default off | Персистентность CV-узлов не изобретать здесь; durable idempotency/lineage = WMS/coordinator. Water/SPH вне v1 scope WMS |
| Рендер/презентация | ARS (`Game-ARS-02` pin `f7a0f533`): default OFF, NoCollision, stale/tombstone rejection, read-only snapshot port | Только read-only visual snapshot/invalidation (entity id, generation, revision, bounds, material state); ARS никогда не меняет физику/коллайдеры |
| Бюджетные предложения | SAR (`20b3162c`): `WorkScheduler` bounded DRR, stale generation reject, reserve-before-allocate, separate axes; contract mismatch false | Только advisory telemetry/proposal mapping; actuator NONE, schema match не заявляется |
| Физический эталон | SPF (`f57118ec`): `SpatialThermal.h` bounded control-volume thermal graph (100000 cells/500000 edges/1000000 substeps, SI ledger, conservative substeps), `Integration/TerraLab/STATE-OWNERSHIP.md`; no runtime link | Использовать как reference/admissibility oracle; не добавлять runtime-линк без owner gate |

## 2. Сравнение моделей и вывод

| Модель | Сильные стороны | Слабые стороны / доказательство | Роль в проекте |
|---|---|---|---|
| Клеточная (CA, TPT-подобная) | локальная детализация, простые правила | порядок обхода меняет результат (E6: naive in-place 2.36 K против 0 у archived CVG); полный проход; нет атомного ledger; случайные gates | не основа; возможен локальный detail-слой позже |
| Граф контрольных объёмов (CVG) | сохраняемые экстенсивные величины, archived/symmetric потоки, активные чанки, ledger, совместим с contact graph/SPF | требует явной топологии/геометрии рёбер и генерационного event-queue | **рекомендуемый слой** для heat/gas/phase/reaction/events |
| Частичная/континуальная (SPH/SPF) | объёмное течение/непрерывные поля | mixed-resolution unsupported, CFL/neighbour cost, merge/split loss; production SPH OFF/BLOCKED | оставить владельцем воды/объёма; CVG обменивается через границу |
| Существующие SPF/SPH | уже имеют контракты и historical evidence | не связаны с Game runtime; WMS/SAR/ARS integration отсутствует/не подтверждена | reference + владельцы состояния |

Вывод: не клонировать CA и не вводить новую глобальную систему. Минимальный путь —
**sparse active control-volume graph** как узкий адаптер/расширение существующих владельцев
состояния, с default OFF и shadow-режимом. Runes подключаются одним полевым контуром
«внешний источник -> среда -> результат», а не 44 скриптами.

## 3. Минимальные адаптеры и ownership потоков

1. **`FMatterNodeRef` (без нового физического состояния).** Состояние узла остаётся у
   владельца: `UMaterialStateComponent`/`FMaterialProfile` для материи, `WaterSph::FVolume`
   для воды, `AStTerrainLakeVolume` local cells для озера. Адаптер хранит только stable
   `entity_id`, `generation`, `revision`, топологию и геометрию интерфейса (площадь/длина/
   проводимость). Запрещено писать `T/Phase/H` в обход owner API.
2. **`FMatterFieldSourceAdapter`.** Вход: `URuneEffectSolver`/`URuneMatrix` результат
   (`FFieldState` delta, `FRuneEffectPackage`, `FieldResolution::ECoverage`, `QFieldJ`).
   Выход: граничный поток/депозит `dQ` (и при необходимости `QFieldJ` split-план) через
   owner API (`ApplyHeatEnergy`/`ApplyVolumetricHeatEnergy`/резервный ledger). `FEnvironmentState`
   даёт cp/k/humidity; `FieldResolution` обеспечивает Full/Partial/Outside и запрет двойного
   учёта энергии. Никаких per-rune C++ веток: 44 руны = композиция полей.
3. **`FMatterEventQueue`.** Bounded queue (например, cap 4096, 512/тик; позже — по замеру)
   с монотонным `tick_id`, `generation/epoch`, stable `event_id`, bounded journal/дедуп.
   События: field deposit, phase/reaction transition request, contact-edge refresh, boundary/
   support change, wake/sleep, storm/нить. Stale generation/duplicate -> typed refuse, состояние
   и ledger не меняются. Unbounded exactly-once не заявлять (как у SPF/SAR: replay после
   eviction/restart требует WMS/coordinator).
4. **Порядок кадра (детерминированный):**
   (0) собрать внешние входы (Chaos PreSolve edges, field events, lake/water boundary) ->
   (1) revalidate active nodes/chunks и владельцев (generation/fence) ->
   (2) вычислить archived fluxes/reaction extents от старого состояния, отсортировав по
   stable id/edge id (никакой зависимости от порядка обхода map) ->
   (3) проверить ledger и атомарно опубликовать коммит/отказ (без частичной записи) ->
   (4) сформировать read-only visual snapshot/invalidation для ARS ->
   (5) deactivate/quiesce пустые чанки; события следующего тика.
   Существующие таймеры 0.25/0.25/0.1 s не смешивать молча: интеграционный слой либо
   приводит их к общему fixed-tick/явному расписанию (owner decision), либо работает в
   shadow-режиме без записи.
5. **Ownership потоков:** heat/enthalpy — только `UMaterialStateComponent`/`FMaterialProfile`;
   contact geometry — `UThermalPropagationSubsystem`/Chaos; reaction extent/elements — новый
   data-driven владелец (owner decision) или `MaterialReactions` после рефакторинга; EM —
   `UEMNetworkSubsystem`; вода/лёд — `WaterSph` facade/lake; бюджет — `SimLoadGovernor` (+ SAR
   advisory); durable state — WMS; визуал — ARS; SPF — reference/admissibility. Один писатель
   на состояние; CV-адаптер не владеет `T/Phase` и не дублирует SPH.

## 4. Детерминизм, отказоустойчивость, ограничения, миграция, rollback

- **Детерминизм:** archived/symmetric flux, фиксированный порядок рёбер и событий, stable id,
  double ledger, seeded/без случайных gates в физической ветке. E6/E7 подтверждают
  order-invariance и exact active-vs-full на offline-модели; production-детерминизм требует
  UE-проверки в lease.
- **Отказоустойчивость:** typed refusal до публикации (negative/nonfinite/stale/duplicate/
  budget exceeded); ledger residual check; при провале thermal sink/реакции состояние и
  ledger не меняются; частичная публикация запрещена. Ошибка/перегрузка -> деградация
  представления или defer/refuse, но не удаление сохранённой энергии и не distance-only cull.
- **Ограничения:** offline-прототип 1D/2D reduced fixtures, Python CPU; fire cascade —
  `GAMEPLAY_ABSTRACT`, не количественная физика; SPH/SPF напрямую не запускались; GPU/RHI/UE
  NOT_RUN; валидность на RTX 3060 Laptop не измерена.
- **Миграция:** (1) shadow: CVG считает fluxes/ledger рядом с существующими путями, ничего не
  пишет; сравнение с `ThermalPropagationSubsystem`/`MaterialContactReactions` на fixtures;
  (2) owner-decision по water property split и reaction/element данным; (3) узкий opt-in
  адаптер за флагом default OFF; (4) перенос по одной подсистеме с планом отката; (5)
  persistence-схема только через WMS gate. Новые глобальные системы не вводить.
- **Rollback:** флаг default OFF и атомарный revert адаптера; существующие пути
  (`ApplyPair`, `MaterialReactions`, SPH) остаются рабочими; WMS durable state никогда не
  откатывать поверх более новой revision/tombstone; tombstone не воскрешать.

## 5. Advisory бюджет (HYPOTHESIS, NOT_MEASURED)

| Параметр | Предложение | Статус |
|---|---|---|
| Целевой p95 кадра | 33.3 ms существующий (`SimLoadGovernor.h`) | существующий target, не замер этого gate |
| Matter CV soft/hard budget | 2.0 / 4.0 ms game-thread p95 | HYPOTHESIS, требует UE lease |
| Active chunks/frame | <=64 (старт), увеличение только по замеру | HYPOTHESIS |
| Event queue / per tick | cap 4096 / <=512 events | HYPOTHESIS |
| Graph caps | ориентир SPF `SpatialThermal`: <=100000 cells / <=500000 edges / <=1000000 substeps | reference limit, не production config |
| Политика перегрузки | defer/refuse/понижение представления; без удаления stored energy, без distance-only culling | обязательный принцип |

Реальные замеры CPU offline (Gate C, final raw): E7 full 64x64 p50 ~17.3 ms / active ~4.85 ms
(ratio ~0.28), E5 20k steps p50 ~0.8 s; это Python-модель, не UE/FPS и не GPU-оценка. GPU/RHI
измерения — `NOT_RUN_LEASE_BLOCKED`.

## 6. Что НЕ применено и что нужно от владельца

Production-правок нет. Для будущей интеграции нужны отдельные решения: единый источник
water-свойств (`MakeWaterProfile` 334000/2090 vs CSV/SPF 350016/2217); газовые виды/состав
элементов (в `materials.csv` нет atom/molar species колонок); data-driven реакции и
element ledger; SI-контракт теплопроводности/площади контакта вместо калибровочного
`ThermalConductionScale=20000`; единый event queue/поколения; WMS water-provider;
ARS AM mutable contract; SAR/SPF schema mismatch; UE lease для проверки. Детали —
`OPEN_BLOCKERS.json`.
