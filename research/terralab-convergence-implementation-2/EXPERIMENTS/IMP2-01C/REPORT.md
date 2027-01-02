# REPORT — IMP2-01C (окно 0–30, только этап 01): реальная граница resident-структур

**Статус: PARTIAL/PASS (01C выполнено: bounded frontier + resumable cursor; default OFF; production cap не включён;
push не выполнялся — только финал 04). UE/GPU/Chaos/Windows NOT_RUN.**

## 1. База и преемственность
- Pinned base `0c4a83f4f4d2c227c5c6eacb695287c810329f9a` (source affc69d9), предыдущий финал `ec6450db10223b4511fa181db7521923c981bf06`
  (ветка `terralab/convergence-impl-1-runtime`, header sha `2ae9d26d…`).
- Локальная песочница уже содержала clean commit ec6450db; `git bundle verify` (bundle IMP-04C) OK, ancestry 0c4a83f4→ec6450db OK,
  `git status` clean. Восстановление/переприменение патчей не требовалось (reconstructed=NOT_NEEDED).
- Создана ветка `terralab/convergence-impl-2-runtime` от ec6450db (`git worktree` в `sandbox/terra-impl2-C`).
  Прежняя ветка, master и cloud-lab не изменялись. Новый commit `cf3c40a1f5c1f75c0ddf0f7eb018d8568477d279`,
  изменён один файл `project/Source/Game/World/TerraWakeCascade.h` (`2ae9d26d…` → `e94a8120…`).

## 2. Дефект R02 (воспроизведён на исходном коде ec6450db)
`repro_old_bound` (заголовок ec6450db): `cap=4 backlog=199 bypass=195 maxbacklog=199 residents=199`,
`backlog_grew_past_cap=1`. То есть внешний cap не ограничивает ни очередь, ни память: каскадный fan-out 200 при cap 4
даёт 199 resident-записей. Это подтверждено как негативный контроль.

## 3. Что сделано (минимальный патч, владелец C)
- `SetResidentBound(N)` (default **0 = OFF**, production cap не включён): реальная граница числа resident-записей
  `Ready+Overflow <= N`, измеряется `MaxResidents`, проверяется тестами (B1..B5, B9).
- **Bounded frontier с resumable cursor**: если после обслуживания вершины её fan-out не помещается в очередь,
  остаток рёбер остаётся в фиксированных per-vertex массивах `ResumeBits/ResumeCursor/bResume` + `ResumeList`
  (размер O(V), задаётся `Resize`, не зависит от объёма работы); очередь хранит только pending-вершины, поэтому
  прогресс гарантирован (нет дедлока cursor-записей, найден и исправлен в этом окне). Позже `Drain` продолжает
  с `ResumeCursor` — ни одно принятое ребро не теряется. `DeferredEdges()`/`TotalOutstanding()` показывают отложенное.
- В bounded-режиме: внешний запрос при полной очереди получает явный `RefusedBackpressure` (false, вызывающий
  обязан сохранить и повторить); каскадные рёбра не отклоняются и не теряются — они откладываются в cursor.
  `PropagationBypassedCap` в bounded-режиме = 0 (нет скрытого bypass).
- Legacy-режим (default, `ResidentBound==0`) полностью сохранён: внешний cap, `PropagationBypassedCap`, FIFO,
  `Missing()`=debt, age по тикам, `Resize` shrink refuse. `MaxResidents` добавлен аддитивно.
- Identity/причинность: вершина обслуживается один раз на бит; биты копятся в `Pending[Id]` до обслуживания,
  повторные/дублирующие рёбра учитываются как `Repeats`; `Distinct` — уникальные id; порядок обслуживания
  детерминирован (B8: одинаковый поток → одинаковый порядок). Циклы завершаются (B3), глубокий chain 5000 (B4),
  широкий fan-out 5000 (B5).

## 4. Тесты (raw logs в `LOGS/`)
- `run_bounded_01c.log`: **35/35 PASS** (B1 fanout200/cap4/bound16: residents_max=16, all 200 served; B2 external
  refusal+retry; B3 cycle; B4 deep 5000; B5 wide 5000 + 969 refused/969 retried, all_mask=1; B6 dup; B7 default OFF;
  B8 deterministic replay; B9 200k requests bound64: oracle=97395==distinct, drained=180475, stats_max=64, missing=0).
- `run_driver_imp02c.log`: **41/41 PASS** (старый драйвер, критерии не менялись).
- `run_regress_04c.log`: **5/5 PASS** (200k oracle, fuzz viol=0, default unbounded, fifo exact).
- `run_repro_*.log`: 4/4 контрпримера прежнего ревью FIXED (не регрессировали).
- `run_old_bound.log`: негатив на ec6450db CONFIRMED (backlog 199 > cap 4).
- `build.log`: сборки `-O2 -std=c++20 -Wall -Wextra` rc=0.

## 5. Честные ограничения
- Production call-sites не подключены: `SetResidentBound` не вызывается из `SliceRouter`/production; default OFF.
- UE/GPU/Chaos/Windows NOT_RUN. Только standalone g++ 14.2.0 (2 vCPU, ~1.9 GiB).
- Bounded-режим меняет порядок обслуживания (FIFO по pending + cursor-возобновление); порядок проверен тестом B8,
  но является owner-visible решением (OWNER-DECISIONS.md).
- `OldestPendingAge()` в bounded-режиме — скан не более N resident-записей (не O(1)); в legacy O(1).
- Отложенные рёбра хранятся в per-vertex курсоре (O(V) фиксировано), а не в отдельном бесконечном контейнере;
  при `Resize` shrink во время работы отказ (RefusedShrink) сохранён.
- Push не выполнялся (по контракту — только финальный 04). Bundle/патчи сохранены.
