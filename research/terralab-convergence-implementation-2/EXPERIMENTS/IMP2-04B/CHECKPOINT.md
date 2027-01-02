# CHECKPOINT — IMP2-04B (13:27 +05)

- started 2027-01-02T13:13:22+05:00; checkpoint 2027-01-02T13:27+05:00; deadline 13:40.
- pinned base 0c4a83f4f4d2c227c5c6eacb695287c810329f9a; prior IMP1 6cd578f53ebf4f499465f31fd186bd50e6c3a4a0;
  prior 02B e2ae3742b04c52c2eeea4c206fb792f17e2428e5; NEW FINAL COMMIT 17336c50bffaf7be4c6281a0febb0f84bfa1dfaa.
- branch terralab/convergence-impl-2-physics (own). Mirror 0c4a83f4 porcelain=0. A/C branches untouched.
- changed: MaterialHeatDebitContract.h (+~400 lines), MaterialConductivityContract.h (~29), MaterialReactions.cpp (~51).
- tests: drv04 canon 19/19, legacy 19/19; TSan 0 warnings; 02B 18/18+18/18; 02B-2 31/31+31/31; 01B 23/23+23/23;
  02B-1 15/16 canon (old C6 semantics, documented) + 5/5 legacy.
- patches: cumulative-from-pinned apply --check OK; delta-from-IMP1 apply --check OK; delta-from-02B saved;
  bundle verify OK.
- push NOT_ATTEMPTED (no credentials); bundle+patch preserved. UE/GPU/Chaos/Windows NOT_RUN.
