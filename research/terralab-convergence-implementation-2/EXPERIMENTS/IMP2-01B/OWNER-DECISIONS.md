# OWNER-DECISIONS — IMP2 (open, unchanged by this window)

| id | question | status in IMP2-01B |
|---|---|---|
| D-2 | Which conductivity contract is canonical: LegacyDoubleMultiplier (EC mutated + (1-Ox)) or CanonLinearFromBaseline (EC*(1-0.1*Ox))? Migration policy for existing saves? | OPEN. Nothing switched; default macro = 0 (Legacy). Discontinuity measured: legacy 29 vs canon 55.1 at Ox=0.5, EC0=58. |
| D-6 | Hidden/NaN pre-existing state handling (IsHidden, non-finite telemetry) | OPEN. Untouched; only non-finite refusal in canon heat debit (already in 04B) and legacy non-finite counter (telemetry only). |
| R-07 | Where does refused reaction heat go: dropped, carried, or recorded as debt? | OPEN. Current semantics: refused pair leaves state unchanged, AppliedA=AppliedB=0, one refusal event; nothing is carried. |
| R-09 | Should magical conductivity keep its separate 0.5*Ox coefficient? | OPEN. Separate contract, untouched. |
| new-01 | Who owns the physical commit ledger vs durability journal? | PROPOSED per IMP2 contract: B owns physical validate/commit atomicity; A owns durability/receipt. FAtomicLedger is derived and bounded, not a second authority. |
| new-02 | Key/revision adoption by real callers (RuneFieldSI, MaterialContactReactions, RunePhysicsWorldSubsystem) | OPEN for stage 02B/04: requires cross-owner change outside B's file ownership. |
| new-03 | Ledger saturation policy (fail-closed now; compaction/eviction later?) | OPEN: fail-closed implemented; no eviction implemented. |
