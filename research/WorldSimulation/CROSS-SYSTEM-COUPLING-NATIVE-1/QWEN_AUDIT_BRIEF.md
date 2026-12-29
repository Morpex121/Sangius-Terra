# QWEN_AUDIT_BRIEF — CROSS-SYSTEM-COUPLING-NATIVE-1 (compact audit map)

Independent review status: **PENDING** (this brief is not a review result).
Baseline `7abb51be6d543091abc9835c6a63f0f2b225ccae`; branch
`terralab/cross-system-coupling-native-1`; worktree
`C:/Users/Hasee/Desktop/projekt/Game-CrossSystemCouplingNative-1`.

## Exact input SHAs (full list in INPUT_LOCK.json)
16 required candidates: `61db3d35`, `becf3ed7`, `f774594c`, `03fc96a0`,
`72763a869ccb2e389324a36182cabd0811cfb9cf`, `acce7359`, `5d6dea12`,
`e781300f8fdd00273754effaecbd5ed22f3efcef`, `6f23e8ea`, `40eb6a52`,
`021b0929`, `b51c5ea7ffdfee5ab50e67fe00222ff0438707aa`, `f6082f32`,
`84bee5b0e666a9d4793b08fbceccc934ec4dc1cc`, `70bbb4de`,
`3e2d2f22dbdbec86256a8d70f9005b134cebf7ca`. All manifests verified (0 bad
entries). No fallback masking.

## Most risky contracts (check these first)
1. Single owner per quantity: `OWNERSHIP_MATRIX.json`, `COLLISION_MATRIX.json`.
2. Energy/p/L buckets: `ENERGY_LEDGER.md`, `src/cpp/CrossSystemLedger.h`,
   `tests/harness/core.py` (`EnergyLedger`), E04/E06/E07/E08/E10.
3. Transactions/rollback: `TRANSACTION_CONTRACT.md`,
   `src/cpp/CrossSystemTransaction.h`, E02, M03/M12.
4. Clocks/pair policy: `FIELD_CLOCK_CONTRACT.md`, `src/cpp/CrossSystemClock.h`,
   E10, M08/M09. Policy A/B is fictional/owner-decision, not GR.
5. Water coupling: `ADAPTER_MATRIX.json` D7, `CrossSystemAdapters.h`
   (`FWaterTransferLedger`), E05/E06 (hydro NOT_RUN), RD3 anchors
   `WaterTransferLedger.h:59@b51c5ea7`. No hidden damping, no parallel solo.
6. Topology/IDs: `TOPOLOGY_ID_CONTRACT.md`, `CrossSystemAdapters.cpp`
   (`ProposeFracture`/`CommitFracture`), E03/E13, M11.
7. Units: `UNIT_CONTRACT.md`, E01, M04. SI double; UE cm/float explicit once.
8. C++ parity vs Python: `src/cpp/*` is NOT compiled/tested (NATIVE_SOURCE_
   CANDIDATE_UNVERIFIED); Python harness does not execute C++.
9. Licenses: `LICENSE_MATRIX.md`; no candidate code copied; RD3 MIT notices.
10. SPEC changes: `CHANGELOG.md`, `SPEC.md/json`; thresholds not weakened.

## 12 priority questions
1. Does any quantity have two writers or a missing rollback path?
2. Is field work / clock exchange / portal energy counted exactly once?
3. Do p and angular momentum about origin close in E03 fixture and C++ adapter?
4. Is stale epoch/generation rejected on every mutation path (M03/M14)?
5. Does rollback restore the exact pre-reserve digest (E02, M12)?
6. Are numerical residual, physical loss and unresolved KE kept separate?
7. Is water E05/E06 scope honestly limited (no mock passing as DFSPH)?
8. Does M10 really cause a second transfer and fail via content check?
9. Are fragment IDs stable, unique, non-empty, and refused when missing?
10. Are 44 runes preserved without hardcoded pairs/immunities (D5/E16)?
11. Are unsupported EM/portal/GPU/UE items explicitly NOT_RUN/UNSUPPORTED?
12. Does manifest verification fail hard on CRLF/hash/completeness mismatch?

## Replay commands (run from package dir)
```
python -B scripts/run_all.py
python -B scripts/run_mutations.py
python -B scripts/verify_manifest.py
```
Raw evidence: `raw/all_results.json` (16/16 PASS),
`raw/mutations_results.json` (16/16 killed), `raw/E01.json`…`raw/E16.json`.

## Files to inspect (minimal set)
`SPEC.json`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`,
`src/cpp/CrossSystemTypes.h`, `CrossSystemLedger.h`, `CrossSystemTransaction.h`,
`CrossSystemClock.h`, `CrossSystemFields.h`, `CrossSystemAdapters.h/.cpp`,
`tests/harness/core.py`, `systems.py`, `scenarios.py`,
`scripts/run_mutations.py`, `manifest.json`. No need to reread all 16 packages;
use `SOURCE_MAP.md` path:line@SHA pointers.
