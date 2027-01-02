# REPORT — IMP2-04B (physics, agent B; window 90–110 min)

**Status: FIXED for the B-owned defects (P0-1, P0-2 seam, P1-2, P1-3, P2-1, P2-3, P2-4); PARTIAL/BLOCKED elsewhere.
19/19 canon + 19/19 legacy; old 18/18 canon+legacy reproduced; 31/31 and 23/23 regressions; TSan 0 warnings;
C's 34/34 not re-run (not my scope). UE/GPU/Windows/Chaos NOT_RUN. Push NOT_ATTEMPTED — no auth (bundle+patch saved).**

## 0. Baseline
- started 2027-01-02T13:13:22+05:00; checkpoint 13:27; deadline 13:40 (+05).
- pinned base `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`; IMP1/previous `6cd578f53ebf4f499465f31fd186bd50e6c3a4a0`;
  prior 02B `e2ae3742b04c52c2eeea4c206fb792f17e2428e5`; **new final commit `17336c50bffaf7be4c6281a0febb0f84bfa1dfaa`**.
- branch `terralab/convergence-impl-2-physics` (own only). Mirror `0c4a83f4` porcelain=0 (untouched); A and C branches untouched.
- `git ls-remote origin` works (read), but `git push` failed with `could not read Username for 'https://github.com'`
  — **no push performed, no credentials requested**. Bundle+patches saved instead. Not a GitHub push.

## 1. Defect-by-defect status (A's review 03A)
| A's id | status | test | evidence |
|---|---|---|---|
| P0-1 receipt before effect, replay blocks effect | **FIXED (partially by design)** | `driver_imp204b` 4 checks | two-phase `ReserveAtomic/ReservePairAtomic` → Pending; caller writes; `FinalizeApplied`; replay of Pending re-drives the effect, `EffectMatchesEnergy` avoids a double write; abort frees the key. Crash after reserve: replay Committed, U=500/700 applied 1000 J. Crash after write before finalize: no double apply (applied2=0). |
| P0-2 in-memory ledger loses dedup across restart | **PARTIAL — BLOCKED on A** | `P0_2_*` 3 checks | durable seam `IDurableReceiptAdapter` + `CheckDurableBeforeCommit` fail-closed: no adapter → Refused; Applied → Duplicate; NotApplied → Pending; Unknown → Refused. **Cross-restart durable wiring is NOT implemented (A owns the journal; no second journal created)**: a restart without a wired adapter still re-applies (documented, asserted). No FIXED claim. |
| P1-1 step invariance (test name misleading) | **DOCUMENTED (not an invariant)** | `P1_1_*` | one-shot −1000 J → Refused (U=100); 100×−10 J → 10 commits, U=0. Honest test name `step_size_changes_outcome_documented_not_an_invariant`. No formula change, no debt added (C's zone). |
| P1-2 untagged callers / duplicate different payload | **FIXED for Conflict; BLOCKED/OPEN for untagged** | `P1_2_*` 2 checks | same key + different payload → `Conflict` (status 5, ConflictEvents=1), same payload → Duplicate. Untagged path unchanged: no entry, no guard (18/18/31/31/23/23 unchanged); enabling FTxnKey in `RuneFieldSI.h:17`, `MaterialContactReactions.cpp:327`, `RunePhysicsWorldSubsystem.cpp:615` is cross-owner — not done. |
| P1-3 TSan data race | **FIXED** | `tsan_race.log` | `-fsanitize=thread`, 4 threads × 200: **0 ThreadSanitizer warnings**, entries=256, rc=0. One `std::recursive_mutex` guards ledger, refusal record and reset. |
| P2-1 scope aliasing / revision bump without entry | **FIXED** | `P2_1_*` 2 checks | `EnsureScope` returns nullptr on overflow (fail-closed, no aliasing); `Commit` checks capacity first and returns false without bumping revision; callers honour the bool and return Refused. rev63 unchanged, scopeFull=1; entry table full: rev 256→256. |
| P2-2 double refusal counters | **NOT FIXED (OPEN)** | — | telemetry only; left for owner decision (no behaviour risk). |
| P2-3 migration accepts impossible inputs / tautology roundtrip / NaN analysis | **FIXED** | `P2_3_*` 2 checks | baseline < 0 or stored > baseline refused (OutEC untouched); `CanonRoundTripStable` is a real invert-and-recompute check, false on NaN/Inf/negative; `AnalyzeMigration` fail-closed (`bValid=false` on NaN). |
| P2-4 NaN comment in magical legacy | **FIXED (comment only)** | `P2_4_*` | comment corrected: legacy magical returns 0.5*base for NaN Ox (Clamp(NaN)→1), electrical legacy propagates NaN; D-6 stays OPEN; behaviour unchanged. |
| P2-5 Duplicate does not reconcile body | **PARTIAL** | `P0_1_third_replay*` | Duplicate no longer blocks a pending effect (Pending path re-drives); the stale-body reconciliation after a restore is still A's durable reconciliation — OPEN. |

## 2. Regressions on the changed headers (all rc=0)
- 02B driver: **18/18 canon**, **18/18 legacy** (unchanged).
- 02B-1 driver: 15/16 canon, 5/5 legacy — the single difference is `C6_bounded_ledger_fails_closed`, an **old test that
  encodes the old semantics** (it used 266 distinct scopes → depended on scope aliasing; with fail-closed scopes the
  refusal reason is scope-table-full, not entry-table-full). Not a behaviour regression; test left untouched (no
  hidden edits to old evidence). Equivalent check with one scope (`P2_1_entry_table_full_*`) passes: 256 committed, 10 refused.
- 02B-2: 31/31, 31/31 (same digests); 01B: 23/23, 23/23 (same digests).
- `repro_p0_A` on the new header: `commit1 status=0` (Committed) then replay `status=2` (Duplicate) applied=0 — the
  old one-shot `CommitPairAtomic` API keeps its old contract (it is the untagged/one-shot path); the fix is in the
  new two-phase API used by the call-site (`ApplyContactReactionImpl` now reserve→write→finalize). This is stated
  explicitly: the old `CommitPairAtomic` is NOT changed to claim durability.

## 3. Defaults / formulas / schema
No formula change (R-05/R-07/R-09 arithmetic untouched: 18/18 + 31/31 + 23/23 with identical digests).
No default switch (GActiveModel stays Legacy; magical contract default Legacy). Save schema and ChemTuning untouched.
New statuses `Pending=4`, `Conflict=5` are additive enum values; no existing value renumbered. `MaterialProfile.*` untouched.

## 4. Honest limits
- The two-phase API requires the caller to call `FinalizeApplied`; if a caller never does, the key stays Pending and a
  replay re-drives the effect (safe, idempotent via `EffectMatchesEnergy`) — but a caller that never calls finalize
  never gets Duplicate. Only `ApplyContactReactionImpl` (tagged path) was converted.
- `EffectMatchesEnergy` is a float equality on the target energy; it prevents a double write only if the caller writes
  exactly the reserved target. If a body was changed elsewhere between reserve and replay, the check may write again
  (still bounded to the reserved target, not the request). Documented, not hidden.
- Cross-restart idempotency needs A's durable journal. `CheckDurableBeforeCommit` is a seam, not a durable store.
- UE call-sites are modelled line-for-line (no UE headers in the sandbox); the real changed files compile-checked only
  as standalone headers.
- 1M/10M, soak, UE automation, UHT, Chaos, GPU, Windows — NOT_RUN.

## 5. Artifacts
`TL-IMP2-04B.zip`: REPORT.md, BASELINE.json, CHANGES.tsv, CONTRACTS.md, TESTS.md, LIMITATIONS.md, OWNER-DECISIONS.md,
REQUIRED-FIXES.md, CHECKPOINT.md, SOURCE-CHANGES/ (6 files), CODE/ (drivers incl. new `driver_imp204b.cpp`,
`tsan_race.cpp`, `repro_p0_A.cpp`), LOGS/ (raw), RESULTS/ (binaries), PATCHES/ (cumulative from pinned,
delta from IMP1 6cd578f, delta from 02B e2ae374, verified bundle), SHA256SUMS.
