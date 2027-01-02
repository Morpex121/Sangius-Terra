# CHECKPOINT — IMP2-01C (окно 0–30, этап 01)

- T0 2027-01-02 ~06:40 UTC (11:40 +05), окно 01 закрыто ~07:02 UTC (12:32 +05), до 30 минут.
- Pinned base 0c4a83f4f4d2c227c5c6eacb695287c810329f9a; prior commit ec6450db10223b4511fa181db7521923c981bf06;
  branch `terralab/convergence-impl-2-runtime` (worktree sandbox/terra-impl2-C); new commit
  `cf3c40a1f5c1f75c0ddf0f7eb018d8568477d279`; header `2ae9d26d…` → `e94a8120…`.
- R02 reproduced on ec6450db: cap=4 fanout200 → backlog=199 bypass=195 (OLD_HEADER_CONFIRMED).
- Fix: SetResidentBound(N) default OFF; bounded frontier + per-vertex resumable cursor (O(V) fixed);
  DeferredEdges/TotalOutstanding; MaxResidents; legacy mode unchanged.
- Tests: bounded 35/35, driver 41/41, regress 5/5, repros 4/4, old-bound negative CONFIRMED.
- Push: NOT_PUSHED in 01C (only final 04). Previous branch/master/cloud-lab untouched.
- Artifacts: REPORT/CONTRACTS/TESTS/LIMITATIONS/CHECKPOINT, BASELINE.json, CHANGES.tsv, PATCHES (cumulative+delta+bundle),
  SOURCE-CHANGES, CODE, SRC, LOGS, RESULTS, SHA256SUMS, TL-IMP2-01C.zip (+ outer SHA).
- Не начинать 02/03/04 без сигнала координатора.
