# OWNER-DECISIONS — IMP2-01C (открытые, не приняты агентом)

1. Включать ли `SetResidentBound(N)` в production и с каким N; обязателен retry-путь у потребителя
   (сейчас default 0=OFF, production cap не включён).
2. Порядок обслуживания в bounded-режиме (FIFO pending + cursor-возобновление) vs legacy FIFO — owner-visible.
3. Нужен ли отдельный лимит на размер графа/вершин V (сейчас O(V) фиксировано Resize) и на Edges.
4. Durable overflow с A (журнал/индекс) — создавать ли контракт; второй authority не создавался.
5. Нужен ли `MaxResidents`/`DeferredEdges` в production-телеметрии; saturation счётчиков — нет evidence.
6. Пре-существующие IsHidden/NaN, ARS/remote/VFX — вне зоны C, не менялись.
