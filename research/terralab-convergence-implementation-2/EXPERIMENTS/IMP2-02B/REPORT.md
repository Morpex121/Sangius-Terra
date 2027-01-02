# REPORT — IMP2-02B (physics, agent B; window 30–60)

**Status: IMPLEMENTED (candidate branch) · PASS 18/18 canon + 18/18 legacy + 5/5 pre-fix negatives + regressions 16/16, 5/5, 31/31, 31/31, 23/23, 23/23 · UE_NOT_RUN · GPU_NOT_RUN · CHAOS_NOT_RUN · WINDOWS_NOT_RUN · push NOT_ATTEMPTED (stage 04 only).**

## 0. Recovery first (no re-run)
`TL-IMP2-01B.zip` was not attached to the coordinator. Recovered copy attached as
**`TL-IMP2-01B-RECOVERED.zip`** (byte-identical copy, no rebuild/re-test):
- outer SHA256 `db98d3ee8256ddad1804978818dd27567c87b7fbb051fc24b3f2963bb8e17f86`
- CRC32 `a215c5a1`, 204 981 bytes, 38 entries, `SHA256SUMS` inside (37 payload files), `testzip` OK.
The 01B report numbers (16/16 canon, 5/5 legacy, pre-fix 5/5) are unchanged.

## 1. Baseline
- Started 2027-01-02T12:13:52+05:00; deadline 12:40:02.
- Pinned base `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`; previous commit `6cd578f`; 01B commit `cd5ec83`.
- Branch `terralab/convergence-impl-2-physics`, worktree `sandbox/terra-impl-B2`.
- Mirror untouched (`0c4a83f4`, porcelain=0); previous branch untouched (`6cd578f`).

## 2. What was actually changed (B ownership only) — commit `e2ae3742b04c52c2eeea4c206fb792f17e2428e5`
Three files (cumulative diff 6 paths; `MaterialProfile.h`/`MaterialReactions.*` unchanged since 01B):
1. `Materials/MaterialConductivityContract.h` (+103): R-05 `FMigrationAnalysis`,
   `AnalyzeMigration`, `TryMigrateLegacyToCanon` (baseline-gated, opt-in, no hidden jump),
   `CanonRoundTripStable`; R-09 **separate** namespace `MagicalConductivityContract`
   (`EffectiveSigma`, `EModel{LegacyHalvedAtFullOx, CanonFailClosed}`, `OracleMagicalSigma`,
   `OxidationMagicalLoss=0.5f`, macro `TERRALAB_MAGICAL_CANDIDATE` default 0).
2. `Materials/MaterialHeatDebitContract.h` (+41): R-07 descriptive counters
   `RefusedPairEvents`, `RefusedSecondSideEvents`, `RefusedRequestAJ`, `RefusedRequestBJ`;
   `CommitPairAtomic` now uses `ApplyRecorded` per side so legacy clamp telemetry is preserved
   (found by the new R-07 legacy test; in 01B the pair used bare `Apply` and dropped clamp telemetry).
   `RecordRefusal_NoDouble` for the defensive path only.
3. `Materials/MaterialProfile.cpp` (+6/-1): `GetMagicalConductivity()` now routes through the
   separate magical contract; legacy default arithmetic identical (0/36 diffs).

## 3. R-05 migration discontinuity (analysis only — no automatic policy, no save/default change)
- Measured: legacy state EC=55.1 at Ox=0.5 (from EC0=58) -> legacy sigma 27.55 vs canon 52.345
  (relative delta 0.9, i.e. 90%). Discontinuity is **reported**, not hidden.
- Legacy path dependence reproduced (1 step 27.55 vs 500 steps 27.5854); canon path independent
  (55.1 both ways).
- Migration refuses without a known baseline (`TryMigrateLegacyToCanon` false, OutEC untouched) —
  **no hidden jump, no guessed baseline**. With an explicit baseline: accepted, idempotent
  (58 -> 58 twice), canon roundtrip stable, matches independent oracle 55.1.
- Default model NOT switched (compile-time default remains Legacy); save schema unchanged; D-2 OPEN.

## 4. R-07 refused reaction heat (refusal is NOT heat release; nothing carried)
- Refused pair: `AppliedA=AppliedB=0`, energies unchanged, `RefusedEvents=1`, `RefusedPairEvents=1`,
  `RefusedRequestAJ=500`; second-side failure identified separately (`RefusedSecondSideEvents=1`,
  `RefusedRequestBJ=500`) — information only.
- Refusal is not lost: retry with the same key commits exactly once (rev=1, 1100 J).
- Legacy pair clamp unchanged: `LegacyClampEvents=2`, applied -100 each, no canon refusal.
- No debt queue introduced (debt ownership is C); refused heat is not applied, not released, not carried.

## 5. R-09 magical conductivity 0.5*Ox (separate contract, properties preserved)
- Legacy formula bit-identical vs old call-site over 6x6 grid (0/36 diffs); coefficient preserved:
  Ox=0 -> 2, Ox=0.5 -> 1.5, Ox=1 -> 1 for base 2 (full oxidation halves; range [0.5*B, B]).
- Canon magical fails closed on NaN/Inf, clamps negative base to 0.
- Independent from the electrical contract: at Ox=0.5, base 1 -> magical 0.75, electrical legacy 0.5,
  electrical canon 0.95 (different coefficients, no coupling through the header).
- Default magical model is Legacy (not switched).

## 6. Mass / energy / charge / impulse, coarse/fine, active/remote
- Energy conservation: pair commit moves exactly 400+600 J, sum before == after, mass untouched,
  no charge field in the material contract, no impulse produced by a heat commit.
- Coarse vs fine: one 1000 J commit == 100 x 10 J commits (21000 J both, diff < 1e-2).
- Remote (not advanced) body keeps its state bit-identical; no decay, no unrecoverable microdetail
  required to resume.
- Step-size consistency: same predicate refuses the unpayable request and accepts the payable one.
- Charge/impulse: not applicable to this contract (no such fields); no claim made beyond that.

## 7. Actual call sites vs model (explicit)
- Real code: contract headers are actual branch code; drivers compile against them.
- Modelled line-for-line in the driver: `AddHeatEnergy`, `ApplyFieldDelta`, `ApplyContactReaction`,
  `GetMagicalConductivity` (no UE headers in sandbox).
- Real callers found, not modified: `Runes/RuneFieldSI.h:17` -> `ApplyFieldDelta`;
  `Materials/MaterialContactReactions.cpp:327`, `Runes/RunePhysicsWorldSubsystem.cpp:615` ->
  `ApplyContactReaction`; `MaterialStateComponent.cpp:208` -> `GetMagicalConductivity`;
  `MaterialVisualAuthor.cpp:254` uses `Data.MagicalConductivity` (visual only, no authority).
- **Untagged callers have no duplicate/revision guard** (unchanged from 01B): they use the untagged
  overload (atomic, no key). Wiring `FTxnKey` needs a cross-owner change (A/C) and is not done here.
- No second journal created: `FAtomicLedger` stays derived/bounded; A owns durability, C admission/debt.
- Request-ID coordination with A/C: the `FTxnKey{ScopeId, Sequence, Generation}` shape is the proposed
  shared request identifier; no A/C file edited, no cross-ownership change.

## 8. Tests
| run | rc | result |
|---|---|---|
| d2_canon (02B, canon) | 0 | pass=18 fail=0 |
| d2_legacy (02B, legacy default) | 0 | pass=18 fail=0 |
| d2_prefix (pre-fix cd5ec83) | 0 | CONFIRMED 5/5 |
| drv_canon/drv_legacy (01B re-run) | 0 | 16/16, 5/5 |
| r2_legacy/r2_canon (31/31 each) | 0 | same digests |
| r1_legacy/r1_canon (23/23 each) | 0 | same digests |

## 9. Open owner decisions (unchanged)
D-2 (conductivity model/migration policy) OPEN; D-6 OPEN; R-07 refused-heat ownership OPEN;
R-09 magical contract canonical choice OPEN; new-02 key adoption by real callers OPEN;
new-03 ledger saturation policy OPEN.

## 10. Packaging
`TL-IMP2-02B.zip`: REPORT.md, BASELINE.json, CHANGES.tsv, CONTRACTS.md, TESTS.md, LIMITATIONS.md,
CHECKPOINT.md, OWNER-DECISIONS.md, PATCHES/ (cumulative from pinned base, delta from previous 6cd578f,
delta from 01B cd5ec83, verified bundle), SOURCE-CHANGES/, CODE/, LOGS/ (raw), RESULTS/ (binaries),
SHA256SUMS. Cumulative patch apply --check on pinned base: OK; delta on 6cd578f: OK; bundle verify: OK.
