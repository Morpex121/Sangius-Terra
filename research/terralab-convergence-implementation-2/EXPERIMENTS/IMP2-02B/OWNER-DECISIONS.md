# OWNER-DECISIONS — IMP2 (status after 02B; nothing auto-activated)

| id | question | status |
|---|---|---|
| D-2 | Canonical conductivity contract (LegacyDoubleMultiplier vs CanonLinearFromBaseline) and migration policy for existing saves | OPEN. Default stays Legacy. Discontinuity measured: stored EC=55.1 at Ox=0.5 (EC0=58) -> legacy 27.55 vs canon 52.345 (rel 0.9). Baseline-gated opt-in migration helper exists but is NOT run. |
| D-6 | Hidden/NaN pre-existing state handling | OPEN. Untouched; canon magical/heat fail-closed on non-finite is candidate-only (macro 0). |
| R-07 | Ownership of refused reaction heat (drop / carry / debt) | OPEN. Current: refusal -> state unchanged, AppliedA=AppliedB=0, one refusal event, per-side telemetry; nothing carried. |
| R-09 | Whether magical conductivity keeps its separate 0.5*Ox contract | OPEN. Separate contract now exists (`MagicalConductivityContract`), legacy default verbatim; canonical choice for magical is owner's. |
| new-01 | Physical commit ledger vs durability journal ownership | Per IMP2 contract: B = physical commit; A = durability/receipt. FAtomicLedger derived, bounded, not a second authority. |
| new-02 | Adoption of FTxnKey (request ID) by real callers | OPEN (cross-owner: RuneFieldSI, MaterialContactReactions, RunePhysicsWorldSubsystem). Untagged callers have no duplicate/revision guard. |
| new-03 | Ledger saturation policy (fail-closed now) | OPEN: fail-closed implemented; no eviction/compaction. |
| new-04 | Baseline EC for legacy->canon migration (where it is stored / how it is obtained) | OPEN: migration refuses without a known baseline; no hidden jump. |
