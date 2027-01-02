# LIMITATIONS — IMP2-04C

1. UE/GPU/Chaos/Windows runtime NOT_RUN; только standalone g++ 14.2.0. 1M не гонялся (200k, 5000 сидов, deep 2000, wide 5000).
2. Production defaults НЕ менялись (`ResidentBound=0`, `BacklogCap=0`). Bounded-путь не включён в production.
3. **P0-фикс B (copy/rewalk) не является автоматическим production fix**: re-walk даёт repeat enqueues
   (`repeats_diff=698/5000`, `drained_diff=893/5000`), цена — лишние повторные обходы; альтернатива (per-edge
   bit cursor) не реализована — owner decision. Без библиотеки битовых курсоров «дёшево и точно» не выходит.
4. P1-4 — PARTIAL: `ServiceBudgetCap` ограничивает сервисы, не enqueues; `MaxAcceptedPerDrain` только измеряет
   (64 при bound64, 127 на 200k). Cap enqueues не вводился (мог бы изменить fairness/budget без теста).
5. P1-3 — legacy `OldestPendingAge()` оставлен как mixed alias; resume-возраст — отдельными ticks/seq.
6. P2-2 (SliceRouter retry) BLOCKED: cross-owner, не менял; безопасно только default OFF; заявление «retry выполнен» не делается.
7. P2-3 — документация: bounded re-walk меняет число сервисов на вершину; инвариант «each bit crosses each vertex once».
8. FMemoryReport — payload bytes; `ResumeTick/ResumeSeq` учтены; оверхед аллокатора/deque не учтён.
9. Push выполнен в ЛОКАЛЬНЫЙ mirror `sandbox/alpha05-mirror`, НЕ в GitHub; bundle и патчи — для удалённой публикации.
10. Второй журнал/durable overflow не создавался (A владеет журналом). ARS/governor/remote — MODEL_ONLY, не подключены.
