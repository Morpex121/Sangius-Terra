# CHECKPOINT — IMP2-02B

- started_local 2027-01-02T12:13:52+05:00; deadline 2027-01-02T12:40:02+05:00; packaged 2027-01-02T12:20+05:00
- recovery first: TL-IMP2-01B-RECOVERED.zip attached, outer SHA256
  db98d3ee8256ddad1804978818dd27567c87b7fbb051fc24b3f2963bb8e17f86, CRC32 a215c5a1, 204981 bytes,
  38 entries, SHA256SUMS inside, testzip OK (no tests re-run)
- pinned_base 0c4a83f4f4d2c227c5c6eacb695287c810329f9a
- previous_commit 6cd578f53ebf4f499465f31fd186bd50e6c3a4a0 (bundle verify OK)
- 01B_commit cd5ec8344e6bcd81d1b2ea7ffbc99a1e0f7121ec
- new_branch terralab/convergence-impl-2-physics; worktree sandbox/terra-impl-B2
- new_commit e2ae3742b04c52c2eeea4c206fb792f17e2428e5
- reconstructed False; mirror 0c4a83f4 porcelain=0; previous branch untouched 6cd578f
- changed this window: MaterialConductivityContract.h (+103), MaterialHeatDebitContract.h (+41),
  MaterialProfile.cpp (+6/-1); MaterialProfile.h, MaterialReactions.{h,cpp} unchanged since 01B
- tests: d2_canon 18/18, d2_legacy 18/18, d2_prefix 5/5 CONFIRMED, 01B re-run 16/16 + 5/5,
  regressions 31/31, 31/31, 23/23, 23/23 (same digests)
- patches: cumulative from pinned base apply --check OK; delta from 6cd578f apply --check OK;
  delta from 01B cd5ec83 saved; bundle verify OK
- push NOT_ATTEMPTED (stage 04 only); UE/GPU/CHAOS/WINDOWS NOT_RUN
