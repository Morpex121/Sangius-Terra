# CONTRACTS — IMP2-01C (runtime/admission/debt, владелец C)

Изменён только `World/TerraWakeCascade.h` (`TerraActivity::FCascade`). Физические формулы, save schema,
WMS/Zone/Frame, `SliceRouter`, `TerraCellIndex`, ARS, governor, remote-continuity не тронуты.

## Интерфейс IMP2 (этап 01)
1. **`SetResidentBound(N)`** (default 0 = OFF): реальная граница resident-записей `Ready+Overflow <= N`.
   Включает bounded-режим. `MaxResidents` — пик. Production cap НЕ включён (owner decision).
2. **Bounded frontier**: очередь содержит только pending-вершины; обслуженная вершина с остатком рёбер хранит
   курсор в фиксированных массивах `ResumeBits/ResumeCursor/bResume/ResumeList` (O(V), не зависит от работы).
   `Drain` возобновляет с курсора; принятые рёбра не теряются. `DeferredEdges()` = рёбра в курсорах,
   `TotalOutstanding()=Backlog()+DeferredEdges()`.
3. **Backpressure**: в bounded-режиме при полной очереди новый ВНЕШНИЙ запрос → false + `RefusedBackpressure`
   (вызывающий сохраняет и повторяет); каскадные рёбра откладываются в курсор, не отклоняются.
   В legacy-режиме сохранён прежний внешний cap с `PropagationBypassedCap`.
4. **Identity/causality**: биты копятся в `Pending[Id]`; вершина обслуживается один раз на бит; `Repeats` —
   повторы и дублирующие рёбра; `Distinct` — уникальные id; порядок детерминирован (B8).
5. **Debt ≠ lost**: `Missing()=PendingUnique` (debt). В bounded-режиме при полном frontier потеря не возникает:
   либо backpressure на входе (не accepted), либо отложенное ребро в курсоре (accepted, не потеряно).
6. **Age**: `OldestPendingAge()` = max(seq-age, tick-age) старейшего pending; единицы — шаги/тики, НЕ секунды;
   legacy O(1), bounded O(N) (N — bound).
7. **Resize**: рост всегда; shrink при работе отклоняется (`RefusedShrink`), цели не теряются.
8. **K5 counters**: прежние + `MaxResidents`; инвариант `Requests==Accepted+Repeats+Stale+Invalid+RefusedBackpressure`
   сохранён; saturation не добавлялась (нет evidence).

## Открытые решения владельца (OWNER-DECISIONS.md)
- Включать ли `SetResidentBound` в production и с каким N (нужен retry-путь у потребителя).
- Порядок обслуживания в bounded-режиме (FIFO pending + cursor) — owner-visible.
- Реальная память Edges/Pending/Seen = O(V) фиксировано `Resize`; вопрос — нужен ли отдельный лимит на V.
- Durable overflow с A (журнал/индекс) — не создаётся второй authority; при необходимости отдельный контракт.
