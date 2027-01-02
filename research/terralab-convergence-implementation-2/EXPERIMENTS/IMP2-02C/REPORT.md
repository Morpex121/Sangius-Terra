# REPORT — IMP2-02C (окно 30–60, только этап 02)

**Статус: PASS по выполненной части; P0 закрыт по границе/памяти/retry/fairness; remote/ARS/governor — MODEL_ONLY.
UE/GPU/Chaos/Windows NOT_RUN. Push не выполнялся (только финал 04). Production defaults не менялись.**

## 1. База
- pinned base `0c4a83f4…` (source affc69d9); prior commit 01C `cf3c40a1f5c1f75c0ddf0f7eb018d8568477d279`
  (header `e94a8120…`); ветка `terralab/convergence-impl-2-runtime`, worktree `sandbox/terra-impl2-C`.
- Новый commit `69dc3b044b6b0570a9553ff0b521b3125cf5e1dd`; изменён один файл
  `project/Source/Game/World/TerraWakeCascade.h` (`e94a8120…` → `5e1c167c…`).
- Cumulative patch от pinned base: `apply --check` OK на чистом клоне → sha `5e1c167c…`.
  Bundle verify OK; delta-патчи от 01C и от ec6450db сохранены.

## 2. Ответ на замечание координатора (память в байтах)
Добавлен `FMemoryReport` — честный учёт payload-байт по каждой resident-структуре:
`FixedArrayBytes` (Pending/Seen/PendingSince/PendingTick/ResumeBits/ResumeCursor/bResume — O(V), не растёт
с работой), `EdgeBytes` (Edges, фиксируется Connect/Resize), `QueueBytes` (Ready+Overflow = entries*sizeof(FEntry)),
`ResumeQueueBytes` (ResumeList), `OrderQueueBytes` (legacy Order), `DeferredEdges` (0 дополнительных байт —
читаются из Edges), `TotalEdges`.

Измерено (C1, fan-out 200, bound 16, V=256): fixed=6144 Б, edges=7168 Б, queue_before=0, **max_queue_bytes=640 Б**
(16 записей × sizeof(FEntry)=40 при выравнивании; 16×40=640), max_total=13956 Б, mem_at_bound16=14016 Б,
deferred_max=0, steps=200, все 200 целей обслужены, Missing=0, `CountLostOrInconsistent()==0`.
`FixedArrayBytes` и `EdgeBytes` до/после совпадают (не растут с работой). После Drain очереди пусты.

Итог: ограничены ВСЕ растущие с работой структуры: очередь ≤ N записей (≤ N*40 Б), ResumeList ≤ V, отложенные
рёбра не занимают отдельной памяти (O(1) курсор на вершину в фиксированном массиве). O(V) фиксировано `Resize`;
O(N) age scan не выделяет память. Backlog не спрятан в другом контейнере.

## 3. Остальные пункты этапа 02
- **Retry при освобождении бюджета** (C2): внешние запросы при полной очереди получили отказ (refused=40),
  вызывающий сохранил и повторил; после Drain-бюджета все приняты и обслужены, lost=0, max_per_drain=4 (≤ Budget 4).
- **Fairness/aging** (C3): при непрерывном притоке oldest обслуживается, порядок FIFO точен, max_age_ticks=25,
  max_age_seq=48, oldest_mask=1.
- **Bounded work/tick** (C7): `ServiceBudgetCap(8)` + `MaxDrainedPerDrain()==8` на fan-out 3000, все 3000
  обслужены, lost=0.
- **Debt ≠ lost** (C4, C6): `Missing()`=debt (4), refused не входит в Accepted/Distinct/debt; `CountLostOrInconsistent()==0`.
- **Ticks ≠ seconds** (C5): 1000×Drain(0) → ticks 0→1000, seq-age 0 (нет новых admissions), drained=0.
  Добавлены `OldestPendingAgeTicks()` и `OldestPendingAgeSeq()`; единицы — шаги/тики, НЕ секунды.
- **FIFO/causality/identity** (C3, C6): биты проходят вершину один раз (mask0=mask1=mask2=3), повторы/устаревшие/
  невалидные считаются (repeats=2: дубль запроса + обратное ребро цикла; stale=1; invalid=1); инвариант счётчиков выполнен.
- **Saturation**: evidence переполнения на тестовом масштабе нет → не добавлялась.
- **Реальные call-sites vs модели** (`ADAPTERS/ADAPTERS_MODEL_ONLY.md`): реально прочитаны и сверены
  `Runes/SliceRouter.cpp:84-121` (возврат Request на :113 игнорируется → при default OFF безопасно; при включении
  bound нужен retry-путь — owner decision), `World/TerraWorldFrameTests.cpp:89`, `ARS/ArsSpatialPolicy.cpp:401-444`
  (C8 MODEL_ONLY), `World/SimLoadGovernor.cpp/.h` (C9 MODEL_ONLY, лестница 0→1→2→3, VFX scale, визуал не authority),
  `WMS/*` (call-site не найден, не тронут), real `TerraCellIndex.h` (C11). C10 — модель вызова SliceRouter.
  C11 index refused=0? (проверено: на radius 1e9 отказ, partial_visitors=0).
- **Remote continuity** (C12, MODEL_ONLY): удалённый мир продолжается на пониженной детали (detail 1), активный
  процесс поднимает LOD (detail 3) независимо от расстояния; мир не останавливается. Не подключено к движку.
- **Durable overflow / второй журнал**: не создавался (A владеет журналом). Решения — OWNER-DECISIONS.md.

## 4. Тесты (raw в `LOGS/`)
- `run_driver_02c.log`: **34/34 PASS** rc=0 (C1..C12).
- `run_bounded_frontier_01c.log`: 35/35 PASS (регресс 01C).
- `run_driver_imp02c.log`: 41/41 PASS; `run_regress_04c.log`: 5/5 PASS.
- `run_repro_*.log`: 4/4 FIXED.
- `build.log`: все сборки `-O2 -std=c++20 -ffp-contract=off -Wall -Wextra` rc=0.

## 5. Честные ограничения
- Production cap/bound не включён (default 0). Production call-sites не компилировались в UE.
- UE/GPU/Chaos/Windows NOT_RUN; только standalone g++ 14.2.0. C8/C9/C10/C12 — MODEL_ONLY.
- FMemoryReport считает payload-байты; накладные расходы аллокатора/deque-блоков не учтены (явно указано).
- O(V) фиксировано `Resize`; отдельный лимит на V не вводился (owner decision).
- 1M не прогонялось (200k/3000 fan-out); age в bounded-режиме O(N) без выделений.
