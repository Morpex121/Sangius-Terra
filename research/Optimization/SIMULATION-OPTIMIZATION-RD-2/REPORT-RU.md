# REPORT-RU — SIMULATION-OPTIMIZATION-RD-2

Дата: 2026-12-26. База: `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (master),
ветка/worktree `terralab/simulation-optimization-rd-2`:
`C:/Users/Hasee/Desktop/projekt/Game-SimulationOptimizationRD2`.
Весь пакет лежит в `Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2/`.
Производственный код `Game/Source/Game` **не изменялся**.

## 1. Итог одной строкой

Проведён аудит существующих подсистем и выполнен один реально измеренный,
строго бит-в-бит эквивалентный CPU-прототип ускорения SPH-поиска соседей:
кеш ячеечных строк CSR + симметричные полу-пары (C1+C2) и Verlet-список с
skin и инвалидацией (C3). Offline на извлечённой копии production-кода получено
**×1.4–2.7** на одном вызове density+forces и **×1.6–7.9** на многоподшаговом
кадре (N=128…2048), при **100% бит-в-бит совпадении** всех проверенных состояний
и **14/14 убитых мутациях**. UE/UBT/RHI/GPU в этой сессии **NOT_RUN**;
production SPH stepping остаётся выключен/заблокирован, прототип передан
Кодексу как handoff, а не как готовый production-код.

## 2. Что уже было (аудит, без дублирования)

- **SPH**: `Runes/WaterSphCore.*`, `WaterSphNeighbors.h`, `WaterSphCoarsen.cpp` —
  production-ядро с Poly6/Tait/CFL/sleep-wake/freeze-thaw/двойным леджером;
  production stepping выключен (`bProbeWorldStep=false`, вызов `Step` только под
  `WITH_DEV_AUTOMATION_TESTS`), `SPH-PRESSURE-SI-1` BLOCKED 75/79, известные
  красные REST-тесты (3). Уже есть `SPH-NEIGHBOR-2` (56/56) и замеры стоимости
  соседства (`SPH-NEIGHBOR-2.csv`).
- **SIM-LOAD**: `World/SimLoadGovernor.*` (лестница L0–L3, p95-окно, census,
  снижение cap'ов воды), `World/SimLoadShard.*` (классификация/леджер, подключён
  только в lab-срезе) — IMPLEMENTED, тесты SIMLOAD pass; RHI-гейт blocked.
- **Мир/сохранение**: `ZoneStateSubsystem`/`ZoneDisk`/`ZoneSaveGame` — IMPLEMENTED,
  AM-02 принят только для меди; `RunePhysicsWorldSubsystem::RefreshContacts` —
  пространственный broadphase с TSet-дедупликацией (исторически 44–50 мс/refresh
  в худшем лесу); `ThermalPropagationSubsystem` + `MaterialContactReactions` —
  контактный граф/тепло/реакции (FI1–FI3 pass); `RuneFieldChaos` подключён,
  `FieldResolution` — чистая математика без production-вызовов; `StTerrain*` —
  IMPLEMENTED, GEN/PERF-ISM/TERRAIN-SUPPORT pass, LAKE-CONTACT-1A/TUNNEL-1 blocked.
- **RD-ONLY, не в master**: ARS (frozen, visual-only, actuator none), WMS (core+
  copper runtime, интеграция BLOCKED), WGS (Python-only), SAR/SPF (standalone,
  runtime не связан), SMS/structural continuum (G_f/objective FAIL, native
  кандидаты не собраны), MatterInteraction CVG (offline 27× сокращение работы,
  не интегрировано), GPU/D3D12 и SIMD/vectorized (raw/не принято, FP32 enthalpy
  drift fail). Центрального менеджера **нет и он не обоснован**.

## 3. Что реально улучшено (только прототип в пакете)

Архитектура baseline: `FNeighborGrid` строится **заново** в
`ComputeDensityPressure()` и ещё раз в `StepForces()` на том же состоянии;
`Row(i)` собирает 27 корзин и сортирует соседей; density/pressure/viscosity
трижды обходят кандидатов; каждая пара в density обрабатывается в обоих
направлениях.

Прототип (`tools/sph_*.hpp`, standalone C++17, без изменения физики):
- **C1+C2 (`csr_pair_symmetric`)**: одна сборка на неизменное состояние
  (count/Pos/Radius), уникальные отсортированные строки на ячейку, CSR-массивы,
  симметричная плотность и полу-пары `i<j` в точном лексикографическом порядке.
  Суммирование плотности для каждой цели идёт в том же порядке индексов, что
  baseline (`k<t` затем `k>t`), поэтому результат бит-идентичен.
- **C3 (`verlet_skin_*`)**: кандидаты с запасом skin `0.10/0.25/0.50 * maxH`,
  список хранится между подшагами до смещения частицы `>0.48*skin`, изменения
  радиуса/числа частиц или fallback; на использовании точная фильтрация
  поддержки. Доказана безопасность (неравенство в `PHYSICAL-CONTRACTS.md`).

Метрики (i5-10200H, clang 23.1.1, single thread, `steady_clock`, медианы;
полные строки — `BENCHMARKS.json/csv`):

| Сценарий | Baseline, µs/кадр | C2, µs/кадр (×) | C3 лучший, µs/кадр (×) |
|---|---:|---:|---:|
| kin_slow_N512 | 3331.8 | 1303.6 (2.56×) | 821.5 skin0.10 (4.06×) |
| kin_fast_N512 | 6407.4 | 2155.9 (2.97×) | 1706.2 skin0.10 (3.76×) |
| kin_slow_N2048 | 29773.3 | 5862.6 (5.08×) | 3747.6 skin0.10 (7.95×) |
| kin_fast_N2048 | 63632.2 | 12780.2 (4.98×) | 9910.3 skin0.10 (6.42×) |
| pressure_N512 (Tait 2000) | 24556.8 | 9028.2 (2.72×) | 6703.1 skin0.10 (3.66×) |
| pressure_N2048 | 218712.2 | 42088.6 (5.20×) | 33733.5 skin0.25 (6.48×) |

Статические LayoutCost-сценарии (density+forces, один вызов): uniform 512
1.04 мс → 0.74 мс (1.41×) / 0.78 мс (1.34×); uniform 4096 19.64 мс →
12.20 мс (1.61×) / 11.70 мс (1.68×); variable 512 2.90 мс → 1.86 мс (1.56×) /
1.60 мс (1.81×). Число проверок кандидатов uniform 512: 76 160 → 45 696 (C2) /
27 384 (C3); variable 512: 254 720 → 152 832 / 48 411. Сборок сетки на один
вызов: 2 → 1.

**Сколько сэкономлено:** на извлечённом ядре при N=512 в pressure-сценарии
экономия ~15.5 мс/кадр (C2) и ~17.9 мс/кадр (C3); при N=2048 ~176.6 мс/кадр (C2)
и ~185 мс/кадр (C3). Это offline CPU-числа, не UE-замер и не RHI-FPS.

**Отрицательный результат (сохранён):** для плотного кластера (все частицы в
одной ячейке/точке) skin ухудшает результат: dense_128 0.927×, dense_512 0.967×
(пара-лист O(N²) и накладные расходы); C2 остаётся 1.108×/1.116×. Поэтому C3
должен иметь memory cap и авто-fallback на C2.

**Проверки контракта:** golden brute-vs-baseline — density/forces bitwise true;
все 10 статических и 9 динамических сценариев parity true на каждом кадре
(`FirstStateDiff` по всем полям + `HashState`); 14/14 мутаций убиты (drop/duplicate
pair, wrong H, reverse order, swapped sign, omit self, no radius check, no
displacement check, too-small skin), 2 control проходят. Единица допуска — 0 ULP.

## 4. Где узкие места теперь

- Offline: после C2/C3 основная оставшаяся стоимость — сами Poly6-ядра и
  проходы сил (O(N·k)), а не сборка/сортировка строк; в C3 — частота rebuild
  при быстром/расширяющемся потоке (в pressure_N2048 skin 0.25 даёт 12 rebuild
  против 6 у 0.50, но общее время чуть лучше).
- В production сегодня SPH-stepping **выключен**, поэтому главный реальный
  горячий путь — не SPH, а R3A-профиль: p95 кадра ~199 мс при 182 телах,
  Tickables p95 177.93–186.72 мс, 7382 кандидата/1000 пар; `RefreshContacts`
  в худшем лесу исторически 44–50 мс/refresh. Это следующий кандидат на UE-профиль
  (stamp-дедупликация вместо TSet + предрасчёт Lo/Hi — handoff, не реализовано).
- `SimLoadGovernor::ComputeWindowP95Ms` сортирует/аллоцирует TArray каждый кадр —
  микрозатрата, не доказано, что узкое место; DEFER.
- GPU/RHI: не измерялись; по неподтверждённым raw-данным D3D12 пошаговая
  передача 48.4 мс против 0.295 мс persistent — per-frame GPU transfer опасен.
- Межсистемные накладные расходы ARS/WMS/WGS/SAR/SPF измерить нельзя: в master
  они не связаны; новый центральный менеджер **REJECT**.

## 5. Вердикты по оптимизациям

| Кандидат | Вердикт | Обоснование |
|---|---|---|
| C1+C2 CSR + полу-пары | **ADOPT_WITH_CONDITIONS** | Точно (0 ULP), offline выигрыш доказан; нужен UE-прогон, сохранение Probe.Trace/Count golden-path и явное решение по `Probe.Builds` в `SubstepRebuild` |
| C3 Verlet skin 0.10 | **ADOPT_WITH_CONDITIONS** | Доп. выигрыш на медленном/быстром дрейфе, 14/14 мутаций; нужен memory cap/dense guard, по умолчанию сначала Mode 1 |
| RefreshContacts stamp dedup | **DEFER** | Вероятно полезно, но не прототипировано и требует UE-профиля/разрешения чужой зоны |
| SimLoadGovernor p95 scratch | **DEFER** | Микровыигрыш, не доказан bottleneck |
| MatterInteraction CVG/active-edge | **DEFER** | Только offline RD-1 (27×), нужен UE-профиль и владелец |
| SMS matrix-free/FEM/PD | **DEFER / REJECT до физики** | G_f/objective FAIL 12.8–50%, affine fail 14.7%; оптимизация замаскировала бы дефекты |
| GPU/SIMD/reorder | **DEFER / NOT_RUN** | Нет GPU-прогона; FP32 drift fail в предыдущих RD; 6 GB VRAM |
| Центральный менеджер/новый solver | **REJECT** | Не связанным системам не нужен; запрещено «усиливать архитектуру» параллельным движком |
| Существующие SIM-LOAD/SimLoadShard/ZoneState/thermal | **ALREADY_IMPLEMENTED** | Не дублировать; менять только по отдельному гейту |

## 6. Что безопасно передать Кодексу

`INTEGRATION-HANDOFF.md`: точные файлы/символы (`WaterSphNeighbors.h`,
`WaterSphCore.h/.cpp`, `WaterSphNeighborCost.cpp`, `WaterSphNeighborTests.cpp`),
порядок интеграции, `NeighborMode` 0/1/2 (default 0), правила fallback/Probe,
обязательные UE-тесты чётности и мутаций, memory guard для C3, rollback в один
переключатель. Производственные файлы не тронуты; всё лежит в ветке
`terralab/simulation-optimization-rd-2` (пакет `Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2/`).

## 7. Что остаётся непроверенным / финальный вердикт

- CPU RD: **PASS** (аудит, baseline, golden parity, 14/14 мутаций).
- UE integration: **NOT_RUN** (нет UBT/editor/lease; FMath-битвиз в UE не прогнан).
- GPU/RHI: **NOT_RUN** (VRAM/peak GPU не измерены; process peak working set
  offline ~6.45 МБ).
- Production readiness: **PARTIAL** — только handoff/прототип; production SPH
  stepping OFF/BLOCKED, известные красные тесты не менялись.
- Independent review: **BLOCKED_REVIEW** (независимого ревью не было).
- Не проверено: реальный UE-профиль R3A Tickables, кросс-системные обмены
  ARS/WMS/WGS/SAR/SPF (не связаны в master), RHI-визуалы, поведение под
  нагрузкой памяти 6 GB VRAM, длительная симуляция/накопление ошибки в UE
  (offline проверены статические сцены и многокадровые динамические прогоны
  3–10 кадров с CFL-подшагами; 120-кадровый прогон остаётся обязательным
  новым UE-тестом в handoff).

Главная цель сохранена: архитектура не увеличена новыми системами, физические
контракты не ослаблены, первый полноценный шаг к TerraLab alpha — ускорение
существующего SPH-соседства с точной передачей Кодексу.
