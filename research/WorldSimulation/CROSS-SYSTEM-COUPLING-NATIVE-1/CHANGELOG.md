# CHANGELOG — CROSS-SYSTEM-COUPLING-NATIVE-1

## 2026-12-24 — initial freeze (SPEC v1)
- Froze `SPEC.md` / `SPEC.json` and scenario harness E01–E16 with seed `20261224`.
- Recorded first (and only) baseline run in `raw/E01.json`…`raw/E16.json`,
  `raw/all_results.json` (16/16 PASS) and mutation run
  `raw/mutations_results.json` (16/16 killed).
- Pre-freeze authoring fixes (before any raw digest was recorded; no threshold
  was changed after the frozen run):
  - E04 phase internal energy measured relative to initial state so latent +
    sensible balance equals added heat 500000 J.
  - E06 merged momentum oracle corrected to the fixture value 32 kg·m/s.
  - E03 off-center contact geometry uses one shared global contact point so
    linear/angular conservation actually has a non-zero angular impulse.
  - E11 crossing cooldown logic updated so cooldown counts steps, not transfer
    instant; mutation M10 now causes a real second transfer.
  - E12 `lost_mass` mutant keeps true product mass while dropping waste ledger
    record, so ledger closure is the substantive failing check.
- No change to tolerances, no weakening of checks, no post-freeze SPEC edit.
