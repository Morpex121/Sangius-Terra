# LIMITATIONS — IMP2-02C

1. **UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN.** Standalone g++ 14.2.0 only.
2. **Production bound НЕ включён**: default `ResidentBound=0`, `BacklogCap=0`; SliceRouter не вызывает новые API.
3. **Изменён один файл C** (`World/TerraWakeCascade.h`); физика, save schema, WMS/Zone/Frame, SliceRouter,
   TerraCellIndex, ARS, governor, remote-continuity не тронуты.
4. **FMemoryReport — payload bytes**, без накладных расходов аллокатора/deque-блоков; это явно oговорено.
   QueueBytes = entries*sizeof(FEntry); при bound 16 измерено 640 Б (sizeof(FEntry)=40).
5. **O(V) фиксировано Resize**; отдельный лимит на V/graph size не вводился (owner decision). Отложенные рёбра
   не занимают отдельной памяти (O(1) курсор на вершину), но требуют O(V) фиксированных массивов.
6. **Age в bounded-режиме O(N)** (скан ≤N без выделений), legacy O(1). Единицы — тики/шаги, НЕ секунды.
7. **C8/C9/C10/C12 — MODEL_ONLY**: ARS sort/defer, governor ladder, SliceRouter call-site, remote LOD policy
   моделированы по прочитанному pinned-коду, не компилировались в UE и не подключены.
8. **Remote continuity: реальный движковый call-site не найден** (grep: только комментарии в TerraFirebreak.h/
   TerraSystemLinks.h); C12 — эскиз политики, не интеграция.
9. **Saturation счётчиков** не добавлялась — evidence переполнения нет.
10. **Push не выполнялся** (только финал 04); bundle и патчи сохранены. 1M не прогонялось; 200k/3000 fan-out.
11. Второй журнал / durable overflow не создавались (A владеет journal); решения — OWNER-DECISIONS.md.
