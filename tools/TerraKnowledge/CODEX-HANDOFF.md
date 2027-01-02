# CODEX-HANDOFF — локальная интеграция IMP2 (KB2)

Baseline KB1: `49f2cf217118db3808c2a4668f2cf3bf25ce6277`; текущее зеркало: `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`.
IMP2-кандидаты построены от pinned `0c4a83f4f4d2c227c5c6eacb695287c810329f9a` (см. `BASELINE.json` архива).
**Не переносить патчи вслепую и не менять production/physics в рамках KB2.** Ниже — что проверить и куда смотреть.

## Машиночитаемые входы

- `knowledge/imp2-import.json` — 180 структурированных фактов, 58 рёбер, 7 конфликтов (ID, статусы, provenance, файлы, строки).
- `IMPLEMENTATION-CANDIDATES.json` — 13 путей, 3 патча, apply check PASS, bundle verify rc=0, коммиты A/B/C, platform notes, `production_integration=0`.
- `CONTRACT-DELTA.json`, `SYSTEM-DEPENDENCIES.json`, `RESEARCH-FRONTIER.json`, `RESEARCH-COVERAGE.json`, `KNOWLEDGE-CONFLICTS.md`.
- Зеркало: `research/terralab-convergence-implementation-2/` (389 санитизированных файлов; `ARCHIVE-INVENTORY.json` хранит исходные SHA256 и причину каждого исключения).

## Локальные гейты для Codex (все NOT_RUN до доказательства)

1. Сверить actual repository/revision с `0c4a83f4…` и текущим `877a84ad…`; отдельная ветка, без force push; применить ровно один cumulative patch на агента после `git apply --check` в одноразовом клоне, сверить source blobs с bundle/коммитом.
2. Win64/UHT/build; реальная MSVC/UE сборка A (`WorldSimDedupIndex.*`, `WorldSimDedupPlatform.*`, `WorldSimPersistWorker.*`), Windows runtime NTFS `CreateHardLinkW`/`MoveFileExW`/`LockFileEx`, directory durability (`SyncDirectory` no-op на Windows — задокументировано), cross-compile вместо syntax shim.
3. WMS journal save/restart/crash/replay: durable receipt до publication, reconciliation orphan/старый манифест, `IDurableReceiptAdapter` (B seam) → A journal, stale body после Duplicate; никакого второго authority.
4. Bounded enqueue/flush worker: Pending/Committed/Durable/Retryable/Failed, backpressure, shutdown drain, WaitDurable/RetryNow caller-retry; 1M full durable, 10M/soak, VmHWM/cgroup с учётом allocator/deque/graph.
5. Pair atomic energy/commit: reserve→write→FinalizeApplied/AbortReserved, Pending replay без двойного эффекта, Conflict для same key/different payload, fail-closed scope/ledger overflow, TSan; legacy one-shot API остаётся не-durable и не должен выдаваться за durable.
6. Реальные call-sites `FTxnKey`: `RuneFieldSI.h:17`, `MaterialContactReactions.cpp:327`, `RunePhysicsWorldSubsystem.cpp:615`; `SliceRouter.cpp:113` retry до включения bounded frontier; WMS save path wiring A; current-mirror reconciliation с K5/ARS/SimLoad/SPH wake изменениями 877a84ad.
7. Legacy defaults/migration: LegacyDoubleMultiplier default не переключать; D-2/D-6/R-07/R-09/REQ-3/REQ-4/REQ-7 — решения владельца; save format не ломать; untagged path не считать защищённым.
8. Retry/backpressure/fairness/debt: `ServiceBudgetCap` не ограничивает enqueues; P1-4 fairness test; rewalk 698/5000 repeats vs per-edge cursor; O(V) age/graph; лимиты честно.
9. Remote progression/ARS/governor/visual: IMP2 C — model-only; Niagara строго visual-only, без authority/коллайдеров; не смешивать с физикой.
10. D3D12/Chaos/GPU на целевом RTX 3060 6GB + i5/32GB; packaged/manual/soak; FPS/кадры/IO timings с matched build/map/settings; не путать 82 ms save wall time с Game-thread блокировкой; 198/19 и локальный 877a84ad — отдельная ревизия, не доказательство для 0c4a83f4.
11. SPF thermal pair (`SPF/contracts-selected.json`, `SPF/evidence-selected.json`, `project/External/SPF/Evidence/thermal-bridge-parity.json`) — read-only импорт; реальная текущая SPF-проверка/thermal bridge integration остаётся гейтом владельца/Codex.

Явно `NOT_RUN`: UE/UHT, Chaos, GPU/D3D12, Windows runtime, packaged/manual/soak, 10M, полный 1M durable, SPF runtime. Отрицательные результаты и ограничения не скрывать (см. `LIMITATIONS.md`, `REJECTED-APPROACHES.md`).
