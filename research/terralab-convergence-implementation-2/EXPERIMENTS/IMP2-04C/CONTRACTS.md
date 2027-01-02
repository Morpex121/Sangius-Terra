# CONTRACTS — IMP2-04C (World/TerraWakeCascade.h, header b388590b)

Дополнение к CONTRACTS 02C. Defaults НЕ менялись: `ResidentBound=0`, `BacklogCap=0` (production cap OFF).

1. **P0-1 (bounded)**: re-admission вершины с незавершённым resume не теряет биты: `ResumeBits|=Bits`;
   при сервисе такой вершины обход идёт `Bits|ResumeBits` с курсора 0 (re-walk). Инвариант: **каждый бит
   пересекает каждую вершину один раз** (не «каждая вершина обслуживается один раз» — bounded re-walk может
   обслуживать вершину повторно; `Repeats` растёт, биты не теряются).
2. **DeferredEdges()** = сумма `Edges[V].size()-ResumeCursor[V]` по `bResume[V]` (O(V), без аллокаций).
   `ResumeDebtCount()` = число вершин с `bResume=1`. Deferred — НЕ accepted и НЕ потеря: долг, не отказ.
3. **Resume debt aged**: `ResumeTick/ResumeSeq` (фиксированные массивы Resize, в FixedArrayBytes).
   `OldestPendingAgeTicks()`/`OldestPendingAgeSeq()` — максимум по Ready и по resume-вершинам; единицы — тики
   `Drain()` и admissions, НЕ секунды. `OldestPendingAge()` — legacy mixed alias `max(ticks,seq)`.
4. **CountLostOrInconsistent()** == 0: нет бита одновременно в Pending и Seen (`Pending[I]&Seen[I]`),
   `PendingCount==PendingUnique`, `Stats.Distinct==Live` (уникальные id), `SeenTargets<=Live`. Возврат 0 = нет
   потерь/рассинхрона на фиксированном V.
5. **Bounded work per tick (честно)**: `SetServiceBudgetCap(N)` ограничивает число **сервисов** (`Drained`) за
   `Drain`; `MaxDrainedPerDrain()` — пик сервисов; `MaxAcceptedPerDrain()` — пик принятых записей за `Drain`
   (фактическая enqueue-работа; зависит от `ResidentBound`, O(Budget×Bound)). Cap на enqueues не введён.
6. **Раздельный учёт**: `Accepted` (admitted), `Drained` (processed), `Backlog()/Missing()` (pending), `RefusedBackpressure`
   (отказ) — раздельно; `Requests == Accepted+Repeats+Stale+Invalid+RefusedBackpressure`. Refused не accepted/debt.
7. **Память**: `FMemoryReport` учитывает и `ResumeTick/ResumeSeq`; payload bytes, без оверхеда аллокатора.
8. **Вне зоны C**: SliceRouter retry (P2-2 BLOCKED, default OFF), журнал A (второй не создавался), ARS/governor/remote
   (MODEL_ONLY, не подключено к UE).
