# LIMITATIONS —KB2 (IMP2 ingestion)

Границы доказательств для pinned `0c4a83f4` и текущего зеркала `877a84ad`. Standalone PASS не является UE/GPU/runtime доказательством.

- **imp2-defect:LIM-BASELINE** (HISTORICAL_BOUNDARY): Do not import IMP2 PASS into 877a84ad/cloud runtime claims; reconcile contracts with current mirror before integration.  
  Источник: `research/terralab-convergence-implementation-2/LOCAL-KB-HANDOFF.md`:2
- **imp2-defect:LIM-MEMORY-BOUND** (PARTIAL): FMemoryReport excludes allocator/deque overhead; O(V) fixed arrays/graph/age remain; true whole-memory bound not proven.  
  Источник: `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04C/LIMITATIONS.md`:13
- **imp2-defect:LIM-NO-WIRING** (OPEN_BLOCKED): Production defaults unchanged; candidate components not connected to game runtime; owner/integration gates required.  
  Источник: `research/terralab-convergence-implementation-2/LIMITATIONS.md`:53
- **imp2-defect:LIM-SCALE** (PARTIAL): 04A 1M submissions queued 28161 refused 971839 durable 28161 peak VmHWM 11016 KiB; C 1M not run; 10M not run.  
  Источник: `research/terralab-convergence-implementation-2/EXPERIMENTS/IMP2-04A/LIMITATIONS.md`:9
- **imp2-defect:LIM-UE-GPU-CHAOS** (OPEN_NOT_RUN): All evidence is standalone g++ 14.2.0 on Linux; UE automation/manual/soak/GPU NOT_RUN. Autonomous PASS != UE PASS.  
  Источник: `research/terralab-convergence-implementation-2/LIMITATIONS.md`:3
- **imp2-defect:LIM-WINDOWS** (OPEN_BLOCKED): Win32 backend syntax shim only; CreateHardLinkW/MoveFileExW/LockFileEx runtime and MSVC/UE build not verified; directory fsync no-op documented.  
  Источник: `research/terralab-convergence-implementation-2/LIMITATIONS.md`:3

## Явно не проверялось / отсутствует

- UE Editor/UHT/Win64 build, Chaos, GPU/D3D12/RTX3060, Windows runtime NTFS/locks, packaged/manual/soak — NOT_RUN.
- 03B: `LIMITATIONS.md` отсутствует в исходном архиве; ограничения перечислены в REPORT.md.
- 1M worker: 28161 admitted/durable, 971839 refused (не полный 1M); C 1M не гонялся; 10M не гонялся.
- Полный SPF corpus/runtime не импортировался: только выбранная пара thermal contracts/evidence и parity gate.
- UNVERIFIED ZIP с несовпадающим outer SHA сохранены в карантине; канон — только exact recovered envelopes.
- Owner decisions D-2, D-6, R-07, R-09, F4, P1-4, P2-2, REQ-3/4/7 и др. остаются OPEN/BLOCKED.
