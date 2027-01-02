# LIMITATIONS — IMP2-01C

1. **UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / Windows NOT_RUN.** Только standalone g++ 14.2.0.
2. **Production cap НЕ включён**: `SetResidentBound` default 0 (OFF), вызовов из production `SliceRouter` нет.
3. **Изменён один файл C** (`World/TerraWakeCascade.h`); физика, save schema, WMS/Zone/Frame, `SliceRouter`,
   `TerraCellIndex`, ARS, governor, remote-continuity не менялись.
4. **Граница — только resident-очередь Ready+Overflow (<=N)**; `Edges/Pending/Seen/PendingSince/Resume*` —
   фиксированный O(V), задаётся `Resize`, не зависит от объёма работы. Отдельный лимит на V не вводился
   (owner decision); «bounded work per tick» = `Drain(Budget)` уже ограничен Budget.
5. **Порядок обслуживания в bounded-режиме** (FIFO pending + cursor-возобновление) отличается от legacy FIFO —
   owner-visible, проверен B8 (детерминизм); семантика битов/целей сохранена.
6. **`OldestPendingAge()` в bounded-режиме O(N)** (скан frontier <=N), не O(1); legacy O(1).
7. **`DeferredEdges()` не входит в `Backlog()`/`Missing()`**; `TotalOutstanding()` показывает сумму. Отложенное —
   принятое, не потерянное (проверено B1/B5/B9 all_mask=1).
8. **Saturation счётчиков** не добавлялась: evidence переполнения на тестовом масштабе нет.
9. **Push не выполнялся** (только финальный этап 04 по контракту); bundle + cumulative + delta патчи сохранены.
10. **Память/время** — хост-замеры, не FPS/профиль UE. 1M не прогонялось (только 200k, bound 64).
