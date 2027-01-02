# Ограничения

Проверялось содержимое архивов, контрольные суммы, статическая применимость патча, источники и (при наличии) Git bundle. Код агентов координатор не запускал. UE/GPU/Chaos NOT_RUN; Windows runtime NOT_RUN если нет явного факта. Не считать 198/19 или новый локальный 877a84ad доказательством для pinned cloud. Микробенчмарки не FPS.


## A: IMP2-04A
# LIMITATIONS — IMP2-04A

1. **F4 PARTIAL**: `RebuildFromRecords` остаётся O(N) (200k = +48896 KiB). Добавлен только opt-in cap
   `RebuildMaxRecords` (fail-closed до аллокации, 0 = старое поведение). Streaming rebuild — OPEN.
2. **F10 PARTIAL**: `ssize_t` заменён на `int64_t`; реальной MSVC/UE сборки нет, Windows runtime NOT_RUN.
   `SyncDirectory` на Windows — no-op (задокументировано в Platform.h), `CreateHardLinkW` требует NTFS.
3. **F9 PARTIAL**: `Stats()` отдаёт копию под мьютексом, но worker-поток пишет часть счётчиков вне Mutex.
   TSan не запускался в этом окне.
4. **F6/F7/F8 OPEN**: логический учёт bytes; temp после краша; auto-compact false. F11: 1M worker выполнен (peak VmHWM 11016 KiB), но rebuild-путь остаётся O(N).
5. Изменения — только standalone C++20 в ветке A; UE/GPU/Chaos/Windows runtime — NOT_RUN.
6. Push не выполнялся (нет авторизованного доступа), доставка bundle+patch.



## B: IMP2-04B
# LIMITATIONS — IMP2-04B

1. UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN / soak NOT_RUN; standalone g++ 14.2.0 only.
2. Call sites are modelled line-for-line in drivers; contract headers are real branch code. Only
   `ApplyContactReactionImpl` (tagged path) was converted to two-phase; untagged callers keep the one-shot atomic
   path with no ledger entry and no guard.
3. P0-2 is PARTIAL: there is no durable storage in B's headers. `CheckDurableBeforeCommit` fails closed without an
   adapter; cross-restart idempotency requires A's journal wiring (not done, A owns it).
4. The one-shot `CommitPairAtomic`/`CommitAtomic` API still commits a receipt at call time (by design for untagged
   callers). A caller using the one-shot API and crashing before writing the body is NOT protected; only the
   reserve→finalize path is. The A repro `repro_p0_A` on the one-shot API still shows Duplicate on replay
   (`LOGS/repro_p0_A_on_new.log`) — this is expected and stated, not hidden.
5. `EffectMatchesEnergy` uses float equality against the reserved target; if the body was modified elsewhere
   between reserve and replay, the target is written again (bounded to the reserved target, not the request).
6. `FinalizeApplied` is mandatory after the write; a caller that never finalizes leaves the key Pending, so replays
   re-drive the effect (safe, idempotent through EffectMatchesEnergy) but Duplicate is never returned.
7. Step-invariance is NOT provided: outcome depends on request magnitude (one-shot −1000 J refused, 100×−10 J
   commits 10 times, U=0). Documented as a limitation; no accumulation/debt added (C's zone, owner decision).
8. Cross-process/durable reconciliation of a stale body after Duplicate (A's P2-5) is OPEN; A owns it.
9. `driver_imp201b.cpp` `C6_bounded_ledger_fails_closed` fails under the new fail-closed scope semantics because it
   depended on scope aliasing; left untouched as historical evidence, not a behaviour regression (one-scope
   equivalent passes).
10. Refusal telemetry double counters (P2-2) are NOT fixed; owner decision.
11. No push (no credentials in environment: `could not read Username for 'https://github.com'`); bundle + patches saved.



## C: IMP2-04C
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

