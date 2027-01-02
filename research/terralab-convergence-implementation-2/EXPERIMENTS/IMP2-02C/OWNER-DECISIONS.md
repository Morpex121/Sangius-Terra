# OWNER-DECISIONS — IMP2-02C (открытые)

1. Включать ли `SetResidentBound(N)`/`SetServiceBudgetCap` в production и с каким N; требуется retry-путь у
   потребителя (SliceRouter.cpp:113 сейчас игнорирует возврат Request). Default OFF.
2. Отдельный лимит на размер графа V / Edges (сейчас O(V) фиксировано Resize) — нужен ли.
3. Remote-continuity: реальный движковый call-site не найден; нужна ли интеграция политики C12 в движок (A/B/owner).
4. ARS/governor: C не владеет; подтвердить, что MODEL_ONLY правила соответствуют намерению (ARS sort/defer,
   governor ladder/VfxCapScale).
5. Durable overflow с A (журнал/индекс) — нужен ли контракт; второй authority не создавался.
6. Saturation счётчиков — evidence отсутствует; оставить как есть или задать порог.
7. Пре-существующие IsHidden/NaN, ARS/remote/VFX — вне зоны C.
