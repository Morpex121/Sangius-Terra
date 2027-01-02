# REPORT — IMP2-01B (physics, agent B; window 0-30)

**Status: IMPLEMENTED (candidate branch) · atomic physical commit ledger · PASS 16/16 canon + 5/5 legacy + 5/5 pre-fix negatives + regressions 31/31,31/31,23/23,23/23 · UE_NOT_RUN · GPU_NOT_RUN · CHAOS_NOT_RUN · WINDOWS_NOT_RUN · push NOT_ATTEMPTED (final stage only).**

## 0. Start / baseline
- Started local 2027-01-02T11:40:05+05:00. Prior envelope TL-IMP-04B.zip sha256
  a7ba1d0a1d13ad7ff0b21a37efb750176ed16c82374a42f871f0efed61dcdd85.
- Prior commit 6cd578f53ebf4f499465f31fd186bd50e6c3a4a0 verified present in the local sandbox
  (clean, branch terralab/convergence-impl-1-physics). Prior bundle IMP-04B.bundle verify OK.
  Not reconstructed: no re-application of the cumulative patch was needed; the new branch was created
  directly from the existing clean commit.
- Pinned base 0c4a83f4f4d2c227c5c6eacb695287c810329f9a; mirror sandbox/alpha05-mirror untouched
  (HEAD 0c4a83f4, porcelain=0). Previous branch untouched (HEAD 6cd578f).

## 1. What was actually changed (B ownership only)
New branch terralab/convergence-impl-2-physics (worktree sandbox/terra-impl-B2), commit
cd5ec8344e6bcd81d1b2ea7ffbc99a1e0f7121ec. Six paths, five modified by this commit:
1. Materials/MaterialHeatDebitContract.h — atomic commit ledger: FTxnKey, ECommitStatus, FCommitResult,
   FPairCommit, bounded FAtomicLedger, CommitAtomic, CommitPairAtomic, ResetAtomicLedger.
2. Materials/MaterialProfile.h — declared ApplyCommittedEnergy, ApplyFieldDeltaTxn.
3. Materials/MaterialProfile.cpp — AddHeatEnergy validate-then-commit on the lazy base as a VALUE
   (no write before accept); ApplyFieldDelta one atomic commit + transactional overload;
   ApplyCommittedEnergy writes only a committed energy.
4. Physics/MaterialReactions.h — declared ApplyContactReactionTxn.
5. Physics/MaterialReactions.cpp — pair commit in ONE transaction; progress consumed only after commit;
   refusal leaves both sides unchanged.
6. Materials/MaterialConductivityContract.h — unchanged (same SHA256 as prior).

## 2. Real call sites vs model (explicit)
Real code: the contract header is actual branch code; drivers compile against it.
Actual call sites found (not modified): Runes/RuneFieldSI.h:17 -> ApplyFieldDelta;
Materials/MaterialContactReactions.cpp:327 and Runes/RunePhysicsWorldSubsystem.cpp:615 ->
ApplyContactReaction; AddHeatEnergy internal. The UE-side bodies (AddHeatEnergy, ApplyFieldDelta,
ApplyContactReaction) are not compiled in UE here; the driver models their exact order and units.

## 3. Defects reproduced first (pre-fix, headers 6cd578f) — 5/5 CONFIRMED
P1 refused debit still mutates lazy state (stored U becomes 1.2651e6 J although applied=0);
P2 duplicate event applies twice (U=1500 instead of 1250);
P3 no structured status/revision visible to the caller;
P4 pair has no transaction key/revision, replay accepted;
P5 refusal lacks structured outcome.
Log: LOGS/drv_prefix.log.

## 4. Fix, positives and negatives
- Canon 16/16 PASS (LOGS/drv_canon.log): commit, refusal without side effects, lazy not written on
  refusal, overflow/NaN/-inf refused, units dQ=m*cp*dT exact, field-delta refusal, pair atomicity,
  second-side refusal, refusal-is-not-heat (applied=0), duplicate txn, duplicate pair, stale revision,
  monotonic revision, retry after refusal, bounded fail-closed, generation separation.
- Legacy default 5/5 PASS (LOGS/drv_legacy.log): bit-identical 0/64 grid, clamp telemetry intact,
  lazy init preserved, pair unchanged. Default macros remain 0.
- Regressions unchanged: 31/31 legacy, 31/31 canon, 23/23 legacy, 23/23 canon, identical digests.

## 5. Interface (units/ownership/order)
- Energies in J (float); dQ = max(m,0)*cp(phase)*Delta.Temperature*dt_s [J];
  scope/sequence/generation/revision dimensionless.
- Order: validate (finite/overflow/resource/revision/key) -> commit ledger -> write state
  (ApplyCommittedEnergy) or return unchanged. Refusal returns base energy and applied 0.
- B = physical commit; A = durability journal (not here; ledger is derived, bounded, in-memory);
  C = admission/debt. No second authority created.

## 6. Not done / open
- Real callers do not yet pass FTxnKey (would touch files outside B ownership) — untagged overload is
  still atomic but has no duplicate/revision guard. Next step for 02B/04.
- Ledger saturation is fail-closed; no eviction/compaction (owner/C).
- R-05, R-07, R-09 documented only; D-2/D-6 OPEN; save schema unchanged.
- Push not attempted (stage 01 only; push allowed at final 04). Commit SHA, bundle and patches preserved.

## 7. Packaging
TL-IMP2-01B.zip: REPORT.md, BASELINE.json, CHANGES.tsv, CONTRACTS.md, TESTS.md, LIMITATIONS.md,
CHECKPOINT.md, OWNER-DECISIONS.md, PATCHES/ (cumulative from base + delta from previous + verified
bundle), SOURCE-CHANGES/, CODE/, LOGS/ (raw), RESULTS/ (binaries), SHA256SUMS.
Cumulative patch apply --check on pinned base: OK; delta apply --check on 6cd578f: OK;
bundle verify: OK.
