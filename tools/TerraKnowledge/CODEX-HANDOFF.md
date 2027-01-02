# CODEX-HANDOFF — локальная интеграция IMP2 (KB2, финальный аудит)

Baseline: KB1 published `49f2cf217118db3808c2a4668f2cf3bf25ce6277`; KB2 content `2f604247426c204f105f796bc37213e1e3916d25`; production mirror `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`; IMP2 pinned source `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`; mirror commit of production `10a56e59b20289b600895a5f52b068c5c80cd3c8`.
**Production/physics не изменялись.** Патчи IMP2 относятся к pinned `0c4a83f4`, текущее зеркало — `877a84ad`: не применять вслепую, сначала сверить/перебазировать.

## Проверенный базис (аудит KB2)

- 12/12 канонических envelopes: SHA256 == STATE.tsv, CRC OK; outer extracted folder files совпадают с payload zip (0 отличий).
- 13/13 SOURCE-CHANGES файлов совпадают с CHANGESET-MANIFEST.csv; 3/3 cumulative patch `git apply --check` rc=0 на `0c4a83f4`; 3/3 bundle verify/fetch rc=0, pinned ancestor rc=0, blob hashes совпадают.
- UNVERIFIED 01A/02A остаются в карантине: 01A — более ранний envelope (коммит `b781bfa`, иной REPORT/CHECKPOINT/patch), 02A — отличие только REPORT.md/SHA256SUMS (документационный/перепаковочный вариант); внешний SHA не совпал, доказательств для снятия карантина нет.
- 03B `LIMITATIONS.md` отсутствует в исходном архиве.
- 180 структурированных фактов, 58 рёбер, 7 конфликтов (0 разрешено, все открыты и классифицированы); старые знания KB1 сохранены.

## Карта переноса и конфликтов (см. IMPLEMENTATION-CANDIDATES.json → transfer_conflict_map)

| Агент | Пути | Статус относительно pinned/current | Риск и необходимые адаптации |
|---|---|---|---|
| A | `WorldSimNative/WorldSimDedupIndex.*`, `WorldSimDedupPlatform.*`, `WorldSimPersistWorker.*` (6) | отсутствуют в pinned и current (новые файлы) | средний: integration touches WMS/FWsEventLog; Windows backend/NTFS/locks не проверены; добавить worker/rebuild/receipt adapter wiring |
| B | `Materials/MaterialHeatDebitContract.h`, `MaterialConductivityContract.h` (new), `MaterialProfile.*`, `Physics/MaterialReactions.*` | MaterialProfile/Reactions есть и идентичны pinned/current; contracts новые | средний: конфликта текста нет, но defaults/save/untagged call-sites и UE/Chaos не проверены; сохранить Legacy default, мигрировать FTxnKey |
| C | `World/TerraWakeCascade.h` | **изменён между pinned и current (30+/4-)**; `SliceRouter.cpp` также менялся в mirror | **высокий**: перебазировать патч на `877a84ad`, добавить SliceRouter retry до bound, сохранить default OFF; перепроверить K5/ARS/SimLoad/SPH wakes |

## Порядок интеграции

1. Сверить фактические репозитории/ревизии; отдельная ветка; применить cumulative patch только после `git apply --check` и сверки source blobs с bundle/commit.
2. Win64 MSVC/UHT build и Windows backend: `CreateHardLinkW` (NTFS), `MoveFileExW`, `LockFileEx`, `SyncDirectory` no-op; real NTFS crash/reopen tests. Linux syntax shim — не доказательство.
3. WMS/FWsEventLog save/restart/crash: durable receipt до publication, reconciliation orphan/старый манифест, `IDurableReceiptAdapter` B→A, `REQ-5` stale body reconciliation, никакого второго authority.
4. Worker/flush/backpressure: Pending/Committed/Durable/Retryable/Failed, WaitDurable/RetryNow/caller-retry; исправить/решить F4/F6/F7/F8/F9/F10/F11; 1M worker — только retry-loop тест может доказать 1M durable.
5. B: подтвердить two-phase API shape (`Reserve*`/`FinalizeApplied`/`AbortReserved`), мигрировать `FTxnKey` в `RuneFieldSI.h:17`, `MaterialContactReactions.cpp:327`, `RunePhysicsWorldSubsystem.cpp:615`; legacy one-shot оставить non-durable и явно документировать; owner decisions D-2/D-6/R-07/R-09/REQ-3/4/7.
6. C: rebase на current `TerraWakeCascade.h`; SliceRouter retry; выбрать rewalk vs per-edge cursor, cap enqueues/fairness; bound остаётся OFF до целевых тестов.
7. Scale/memory: 1M retry-loop accepted/durable + отдельные QueueFullCount/Bytes; VmHWM/cgroup + allocator/deque/graph; 10M/soak; remote/ARS/governor только после анализа call-sites.
8. UE/UHT/Chaos/GPU/D3D12/RTX3060/packaged/manual/soak и WMS save path — отдельные gates; до них статусы остаются `STANDALONE_TESTED/PARTIAL`, никаких `ENGINE_INTEGRATED/UE_RUNTIME_VERIFIED/GPU_VERIFIED`.

## 1M worker: вывод аудита

Лог `RAW-LOGS/IMP2-04A/LOGS/test_02a_1m_on_04a.log` (строки 33–38): `N=1000000 queued=28161 refused=971839 durable=28161 batches=56 queue_max=8192 cap=8192`, `rss_delta_kib=7260`. Драйвер (`test_imp2_02a.cpp:199-238`) делает 1M попыток Enqueue в tight loop с очередью cap 8192 и не повторяет отказы. Это **ожидаемое bounded backpressure**, не дефект durability; admitted items durable, refusal учтён. Это **не** доказательство 1M durable. Будущий тест должен повторять QueueFull с тем же key до N accepted/durable, раздельно считать QueueFullCount/QueueFullBytes, мерить total memory и 10M/soak.

## Артефакты и ограничения

Машиночитаемые: `IMPLEMENTATION-CANDIDATES.json`, `RESEARCH-FRONTIER.json`, `RESEARCH-COVERAGE.json`, `PORTABLE-COVERAGE.json`, `OWNER-DECISIONS.json`, `KNOWLEDGE-CONFLICTS.md`, `LIMITATIONS.md`, `REJECTED-APPROACHES.md`, `RESEARCH-TASK.json`, `RESEARCH-RESULT.json`, `schemas/research-*.schema.json`, `bootstrap_kb2.py`, `research_io.py`.
Не проверялось и не заявляется: UE/UHT/Win64, Chaos, GPU/D3D12/RTX3060, NTFS/runtime, packaged/manual/soak, 10M, полный 1M durable, SPF current runtime bridge.
