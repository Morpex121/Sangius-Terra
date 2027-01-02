# CONTRACTS — IMP2-02C (C: admission/debt; только World/TerraWakeCascade.h)

Дополнение к CONTRACTS 01C (без изменения прежних гарантий).
1. `FMemoryReport MemoryReport() const` — учёт payload-байт всех resident-структур:
   FixedArrayBytes(O(V)), EdgeBytes(фикс. Connect), QueueBytes(<= N*sizeof(FEntry)), ResumeQueueBytes(<=V),
   OrderQueueBytes(legacy), DeferredEdges, TotalEdges. O(1) кроме обхода Edges (V фиксировано).
2. `OldestPendingAgeTicks()` / `OldestPendingAgeSeq()` — компоненты возраста раздельно;
   единицы — тики Drain() и admissions, НЕ секунды. Памяти не выделяют.
3. `SetServiceBudgetCap(N)` / `MaxDrainedPerDrain()` — bounded work per tick: Drain выполняет <= min(Budget,N)
   обслуживаний; счётчик пика — evidence.
4. `CountLostOrInconsistent()` — проверка инварианта: pending&seen одновременно запрещены, PendingUnique совпадает
   с состоянием, Distinct не меньше Seen+Pending. Возврат 0 = нет потерь/рассинхрона на фиксированном V.
5. `Resize` shrink guard теперь включает `!ResumeList.empty()`.
6. `DrainedCount()`, `DistinctCount()`, `SeenCount()` — read-only доступы для инвариантов.
7. Границы: default `ResidentBound=0`, `BacklogCap=0` — production не включён; второй журнал/durable overflow
   не создаётся (A владеет journal/receipt). Pending != durable; refuse != lost.
8. Реальные call-sites: SliceRouter.cpp:113 игнорирует возврат Request; при default OFF безопасно; включение
   bound требует retry-пути (owner decision). ARS/governor/remote — MODEL_ONLY, не подключены.
