# REPORT-RU — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

Дата: 2026-12-26. База: `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (master),
ветка `terralab/adaptive-time-cross-system-rd-1`, worktree
`C:/Users/Hasee/Desktop/projekt/Game-AdaptiveTimeRD1` (sparse, только
`Game/docs/R&D`, без копирования тяжёлых UE-артефактов).
Пакет: `Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/`.
**Производственный `Game/Source/Game` не изменялся.** Предыдущий пакет
`SIMULATION-OPTIMIZATION-RD-2` (`ab4f3497`) прочитан и продолжен без повторения
C1/C2/C3-исследования и без включения production SPH stepping.

## 1. Главный итог

Проведён аудит существующих владельцев времени/состояния/очередей/снапшотов,
построен воспроизводимый offline baseline и реализованы изолированные
прототипы синхронного multirate (целочисленные кратные 1/2/4), адаптивного
шага с гистерезисом, событийного сна/пробуждения, ограниченной очереди событий
с aging/coalescing, точного учёта остатка времени и snapshot/Active-Remote
перехода. Все модели — **offline synthetic/surrogate**; UE/UBT/RHI/GPU
**NOT_RUN**; production readiness **PARTIAL**; независимое ревью
**BLOCKED_REVIEW**.

Ключевые результаты (медианы offline CPU, i5-10200H/clang 23.1.1, полные
данные в `BENCHMARKS.json/csv`):

| Сценарий | Baseline (fixed fine) | Кандидат | Ускорение / работа | PHYS |
|---|---:|---:|---|---|
| E1 стабильное состояние N=256 | 10.40 мс | adaptive_event 3.27 мс | **3.18×**, −98.5% cell updates; control 0.368 мс | ошибка 0, drift 0, conservation 0 |
| E2 теплопроводность через границу шагов N=64 | 2.66 мс | multirate_1_4 2.10 мс | **1.268×**, −37.5% work; max err 8.36e-4 K | coarse 8.55e-4 K, conservation 4.7e-16 |
| E2 adaptive (тот же) | 2.66 мс | 2.71 мс | **0.984× (медленнее)**, −11.5% work | отрицательный результат: контроллер N=64 не окупается |
| E3 акустический импульс N=128 | 2.00 мс | adaptive_event 1.84 мс | 1.084×, −37.1% work; control 0.170 мс | L2 0.59% (порог 2%), linear inv 1.2e-16; **energy drift 0.609 > coarse 0.553 — FAIL по A5** |
| E4 цикл нагрев/плавление/охлаждение/замерзание N=32 | 0.315 мс | adaptive 0.252 мс | **1.248×**, −67.6% work | peak liquid 0.429 кг → final 0 кг; err 0.272 K; conservation 1.3e-16 |
| E5 реакционный фронт A→B N=128 | 0.911 мс | adaptive_global 0.639 мс; adaptive_event_sleep 0.653 мс | **1.426×** / **1.395×**, −38.5/−40.6% work | min species ≥0, stoich 5.6e-16, heat ledger 3.7e-15, front err 0 cells |
| E6 событие в спящей области на границе чанка N=64 | 0.665 мс | event_driven_sleep 0.538 мс | **1.234×**, −58.0% work; control 0.074 мс | 2 события обработаны в точный due tick, 181 wake, L2 0.36%, max 0.84%, linear inv 6.8e-16, energy diff vs awake 19.8% |
| E7 snapshot/save/load/migrate N=64 | — | 2644 Б, serialize 0.013 мс | hash равен, replay/migrate parity true | stale generation / corrupt checksum / bad version отклонены |
| E8 coalescing / cascade / starvation | — | queue cap 32, deferred 598, p95/p99 141/146, dropped 0 | coalescing 100→1 payload residual 0 | aging снижает max wait фона 156→60, но queue-loop 3.56 vs 1.24 мс (×2.9 overhead) |
| E9 combined TerraLab-like N24/64/64 | 2.922 мс | adaptive_event 2.787 мс | 1.049×, −22.4% work; control 0.134 мс | combined err 1.89e-3, cons 2.75e-15, serialize 6972 Б, damage surrogate broken 1/removal 70.5 J (SURROGATE_NOT_SMS) |
| E10 быстрый wake/sleep churn N=32 | 0.522 мс | adaptive 0.585 мс | **адаптация медленнее в 1.13×** (309 switches, 118 wakes) | отрицательный результат; fallback на tick 100: 0.522 мс, overhead 1.7% ≤10% |
| E10 dense N=16 | 0.628 мс | 0.322 мс | 1.13× быстрее (не adverse в этой постановке) | честно: отрицательный сценарий не воспроизведён |
| E10 frequent sync N=64 | 1.329 мс | 1.325 мс | 1.001× (в пределах шума) | 63 000 cross-level faces, 40k vs 64k cells |
| E10 memory pressure snapshots N=256 | 0.938 мс | 0.540 мс | 1.81× | 123 888 Б / 12 calls, 12 restore |

Проверки: **18/18 мутаций убиты, 10/10 положительных контролей прошли**;
макс. conservation rel 1.21e-14; макс. linear invariant rel 3.7e-15; пик
process working set 3.56 МБ. Предварительно зафиксированные критерии
`ACCEPTANCE.md`: A1–A4, A6–A10, A14, A15 — PASS; **A5 quadratic-energy
клаузула FAIL** (записано); **A12 E2 adaptive — FAIL по выигрышу** (записано);
A13 fallback PASS; A12 по остальным кандидатам — смешанно (условия ниже).

## 2. Что уже было (не дублировалось)

- **Восемь независимых временных доменов**: `UGameTimeSubsystem` (1 с таймер,
  игровые сутки 86400 с); `URunePhysicsWorldSubsystem` (1/60 с аккумулятор,
  0.25 с backlog, max 8 шагов, `DroppedSteps`, broadphase 0.1 с, radiation 0.05 с);
  реальные FTimer 0.25 с (`ThermalPropagationSubsystem`, `MaterialContactReactions`,
  wind fire assist, terrain focus); wall-clock `SimLoadGovernor`; per-frame
  `StTerrainLakeVolume::Tick`; Chaos callbacks (`PreSolve`/`RuneFieldChaos`);
  event-driven `ZoneState/ZoneDisk`; frame counters `WaterSph::StepSleep`.
- **Уже реализованы**: SIM-LOAD лестница/гистерезис/cooldown/p95/census;
  SimLoadShard классификация/леджер (lab hook); Sim-LOD Near/Medium/Far +
  importance wake (flag-level сон, не Chaos sleep); WaterSph CFL/StepSleep/
  freeze-thaw/REST-леджер (production stepping OFF, известные красные REST 3);
  Thermal contact graph/энтальпия/реакции; ZoneDisk версия/checksum/quarantine;
  RuneFieldChaos; SLICE/voxel fracture; TerraLab terrain LOD/ISM/support.
- **RD-ONLY, не в master**: ARS (frozen visual-only), WMS (интеграция BLOCKED),
  SAR `AdaptiveController`/`WorkScheduler`, SPF `SpatialThermal`/dirty cells,
  MatterInteraction CVG (offline 27.06×), WorldSimulation event-driven (4 шага
  vs 604800), AdaptivePrecision hysteresis, Water RD-3 adaptive CFL, SMS
  (G_f/affine FAIL), GPU/D3D12 (raw, unaccepted), RD-2 C1/C2/C3 (offline
  parity 19/19, 14/14 mutants; dense negative 0.93/0.97).
- Прежние DEFER (`RefreshContacts` stamp-dedup, `SimLoadGovernor` p95 scratch,
  MatterInteraction CVG) **остаются DEFER**: нового UE-профиля/доказанного
  bottleneck в этой RD нет; R3A p95 ~199 мс при 182 телах — prior evidence,
  не перемерялось.

## 3. Что реально улучшено (offline прототипы)

- **Синхронный multirate (GridStepper)**: ячейка/регион имеет целочисленный
  множитель шага (1/2/4; 0 = сон), границы обрабатываются на частоте более
  быстрого конца; медленный/спящий конец копит противоположный консервативный
  delta (pending) до своего due tick; сумма `U+pending` сохраняется на каждом
  тике. Подтверждено E2/E4: точная консервативность, ошибка в допуске,
  фиксированный multirate_1_4 даёт 1.268× на E2 и одинаковую с fixed-fine
  точность на E4 (multirate_1_2).
- **Адаптивный шаг с гистерезисом и физическим wake**: выбор уровня по
  физическому индикатору (градиент T, градиент/амплитуда давления, изменение
  концентрации), немедленное уточнение при превышении порога, переход к
  грубому/сну только после `DownRatio` и `HoldControls`/`MinDwell`;
  пробуждение только по pending flux/внешнему событию (не камера). Даёт
  E1 3.18×, E4 1.25×, E5 1.40–1.43×, E6 1.23×, E9 1.05× при 22.4% меньше
  работы.
- **Точный остаток времени** (`TemporalClock`): 60×(1/60 с) кадров при базовом
  dt 0.004 с дают ровно 1.0 с (без потери), мутация сброса остатка теряет
  0.04 с и убивается. Это прямая ручка для существующих production
  аккумуляторов, которые сейчас обнуляют остаток (`RadiationElapsed`,
  `MediumThermalAccum`, `FireSpreadAccumulator`, `FocusAccumulatorSeconds`).
- **Ограниченная очередь событий**: точный due tick, классы приоритета,
  aging, additive coalescing (100→1, residual 0), backpressure/deferred ledger
  без тихой потери (cap32, deferred598, dropped0), overflow-мутация теряет 498
  событий и ловится; starvation: aging 60 tick vs no-aging 156, ценой ×2.9
  времени queue-loop.
- **Snapshot/generation/checksum**: 2644 Б на N=64, точный roundtrip/replay/
  migration, stale/checksum/version/alias-мутации убиты.
- **E9 combined TerraLab-like** (тепло+фаза+реакция+волновое движение+surrogate
  damage+save/restore): 22.4% меньше работы, ошибка 1.89e-3, сохранение
  2.75e-15, snapshot 6972 Б; damage помечен `SURROGATE_NOT_SMS`.

## 4. Сколько ресурсов сэкономлено и где узкие места теперь

- Offline на извлечённых моделях: E1 −98.5% обновлений ячеек / 3.18× времени;
  E4 −67.6% работы / 1.25×; E5 −38.5…40.6% работы / 1.40–1.43×; E6 −58%
  работы / 1.23×; E9 −22.4% работы / 1.05×; E2 multirate −37.5% работы /
  1.27×. Абсолютные времена — микросекунды/миллисекунды offline-моделей, это
  **не UE FPS и не production-замер**.
- Узкие места теперь: (1) стоимость контроллера/сортировки событий — на N=64
  E2 adaptive она съедает весь выигрыш (0.984×), E10 churn делает адаптацию
  на 13% медленнее; fallback снимает до 1.7%; (2) aging в очереди стоит ~2.9×
  времени чистого queue-loop — применять только при доказанном starvation;
  (3) энергия волновой Rusanov-схемы диссипативна (drift 0.609 vs 0.553) —
  surrogate не годится для энергетических выводов; (4) cross-level exchange
  (face/bytes) растёт с числом границ (E3 7946, E9 5403, E10 sync 63000 лиц) —
  нужен бюджет границ; (5) production hot path R3A Tickables p95 ~199 мс/182
  тела остаётся главным непрофилированным узлом (prior evidence).
- GPU/VRAM не измерялись; VRAM-оценки не выдаются за замеры.

## 5. Что безопасно передать Кодексу

`INTEGRATION-HANDOFF.md`:
1. **Точечная доработка существующих аккумуляторов** (сохранение дробного
   остатка, bounded catch-up counters, переиспользование
   `RunePhysicsStepTime::FLedger`) — минимальный независимый кандидат
   `ADOPT_WITH_CONDITIONS`; конкретные файлы/символы/тесты/rollback указаны.
2. **Multirate/адаптивный шаг** — только offline-референс (`tools/`) и
   handoff; production-интеграция **DEFER** до UE-профиля и разрешения
   владельца; production SPH stepping не включать.
3. **Очередь/coalescing/generation/snapshot** — паттерн для будущих швов
   (WMS/ZoneState уже имеют версию/checksum), не заменять существующие таймеры
   и не создавать центральный менеджер.
4. **Не внедрять**: центральный менеджер, ARS/SAR/SPF/SIM-LOAD замену,
   production SPH stepping/CFL/EOS/REST, SMS surrogate как fracture, GPU
   residency/sparse bricks/FEM/AMR, RefreshContacts/SimLoadGovernor/CVG без
   нового UE-профиля.
Вердикты: fixed multirate — **ADOPT_WITH_CONDITIONS**; event-driven sleep/wake
с гистерезисом+fallback — **ADOPT_WITH_CONDITIONS** (условно по режимам);
bounded event queue + additive coalescing + generation — **ADOPT_WITH_CONDITIONS**;
оста́ток времени — **ADOPT_WITH_CONDITIONS** (handoff); E3 wave energy —
**DEFER/FAIL записан**; E2 adaptive малый N / E10 churn no-fallback — **DEFER**
(отрицательные); существующие механизмы — **ALREADY_IMPLEMENTED**; SMS/GPU/
новый менеджер — **DEFER/REJECT/NOT_RUN**.

## 6. Статусы и что остаётся непроверенным

- CPU RD: **PASS** (с записанными отрицательными результатами: A5 energy FAIL,
  E2 adaptive 0.984×, E10 churn 1.13× медленнее; 18/18 мутантов, 10/10 контролей).
- UE integration: **NOT_RUN**.
- GPU/RHI: **NOT_RUN**.
- Production readiness: **PARTIAL** (только offline handoff; production source не изменён).
- Independent review: **BLOCKED_REVIEW**.
- Не проверено: UE-битвиз/детерминизм после интеграции, реальный профиль
  R3A/Tickables и broadphase, поведение на RTX 3060 6 GB VRAM, длительное
  накопление ошибки/сходимость в UE, полный snapshot+event-tail (в E7 очередь
  не сериализуется), настоящая SMS-физика (E9 damage — только ledger-surrogate),
  межсистемные обмены ARS/WMS/WGS/SAR/SPF (не связаны в master).
