# CHECKPOINT — IMP2-04C (T+90, 13:27 +05)

- Branch terralab/convergence-impl-2-runtime; prior 69dc3b04 (header 5e1c167c) → **new final 90ca8b95 a7724813835c436000a534d5fa701a8c** (header b388590b).
- P0-1 FIXED: merge ResumeBits + reset cursor + rewalk; 0/5000 (было 32/5000), minimal 3,3,3,3.
- P1-1 FIXED (DeferredEdges 183/195/199873), P1-2 FIXED (0/0), P1-3 FIXED (resume debt aged; legacy mixed alias), P1-4 PARTIAL (MaxAcceptedPerDrain 64/127; cap не введён).
- P2-1 FIXED ранее; P2-2 BLOCKED (SliceRouter cross-owner, default OFF); P2-3 PARTIAL (wording).
- Регрессии: driver_02c 34/34, bounded 35/35, imp02c 41/41, regress 5/5, ext 11/11, scale_200k all=1 max_res=64.
- Патчи: cumulative apply--check OK (0c4a83f4→b388590b), delta apply--check OK (69dc3b04→b388590b), bundle verify OK.
- Push: только в локальный mirror sandbox/alpha05-mirror (НЕ GitHub), ветка terralab/convergence-impl-2-runtime.
- UE/GPU/Chaos/Windows NOT_RUN; 1M не гонялся; production defaults не менялись.
- Артефакты: REPORT/CONTRACTS/TESTS/LIMITATIONS/OWNER-DECISIONS/REQUIRED-FIXES/CHECKPOINT, BASELINE.json, CHANGESET/CHANGES.tsv, CHANGES.tsv, SOURCE-CHANGES, PATCHES (cumulative+delta+bundle), SRC, SRC_OLD_02C, SRC_B_PROPOSED, CODE, LOGS, RESULTS, SHA256SUMS, TL-IMP2-04C.zip.
