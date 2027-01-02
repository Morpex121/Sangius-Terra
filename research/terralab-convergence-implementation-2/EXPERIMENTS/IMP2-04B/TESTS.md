# TESTS — IMP2-04B (standalone g++ 14.2.0, no UE)

Header paths: `W = sandbox/terra-impl-B2/project/Source/Game/Materials`.
New commit: `17336c50bffaf7be4c6281a0febb0f84bfa1dfaa` (branch `terralab/convergence-impl-2-physics`).

## Commands
```sh
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math \
  -DTERRALAB_HEATDEBIT_CANDIDATE=1 -DTERRALAB_CONDUCTIVITY_CANDIDATE=1 -I "$W" \
  -o RESULTS/drv04_canon CODE/driver_imp204b.cpp && ./RESULTS/drv04_canon
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I "$W" \
  -o RESULTS/drv04_legacy CODE/driver_imp204b.cpp && ./RESULTS/drv04_legacy
g++ -O1 -g -std=c++20 -fsanitize=thread -pthread -I "$W" -o RESULTS/tsan_race CODE/tsan_race.cpp && ./RESULTS/tsan_race
# old drivers (regressions) with the same flags
```

## Results (raw logs in LOGS/)
| run | rc | result |
|---|---|---|
| `drv04_canon.log` | 0 | **SUMMARY pass=19 fail=0** |
| `drv04_legacy.log` | 0 | **SUMMARY pass=19 fail=0** |
| `tsan_race.log` | 0 | **0 ThreadSanitizer warnings** (4 threads × 200; entries=256) |
| `repro_p0_A_on_new.log` | 0 | one-shot old API unchanged: commit1 Committed, replay Duplicate applied=0 |
| `driver_imp202b_canon_repro.log` | 0 | 18/18 |
| `driver_imp202b_legacy_repro.log` | 0 | 18/18 |
| `driver_imp201b_canon_repro.log` | 1 | 15/16 — only `C6_bounded_ledger_fails_closed` (old semantics, see REPORT §2) |
| `driver_imp201b_legacy_repro.log` | 0 | 5/5 |
| `driver_imp02b_canon/legacy_repro.log` | 0 | 31/31 both (digests 5db7ce34e07ee0f7 / 9f6a4b9cafb16583) |
| `driver_imp01b_canon/legacy_repro.log` | 0 | 23/23 both (digests ffd81cae659a22a8 / 4b15240f7f2cf2ee) |

## Key raw lines
```
PASS P0_1_crash_after_reserve_replay_applies_once | s1=4 Ucrash=100 s2=0 A=500 B=700 applied=1000
PASS P0_1_third_replay_duplicate_no_double_write | s3=2 A=500 applied=0
PASS P0_1_crash_after_write_before_finalize_no_double_apply | s1=4 U1=500 s2=0 A=500 applied2=0
PASS P0_1_abort_releases_key_and_replay_is_pending_not_duplicate | reserve=4 abort=1 again=4 target=500
PASS P0_1_finalize_turns_pending_into_duplicate | finalize=1 after=2
PASS P0_2_no_durable_adapter_fails_closed | wired=0 status=1
PASS P0_2_durable_adapter_applied_duplicate_notapplied_pending_unknown_refused | applied=2 notApplied=4 unknown=1
PASS P0_2_restart_without_durable_wiring_reapplies_documented_limitation | U1=500 U2=900
PASS P1_2_same_key_different_payload_conflict_same_payload_duplicate | c1=0 c2=5 c3=2 conflicts=1
PASS P1_2_untagged_path_no_ledger_entry_both_apply | entries=0
PASS P2_1_scope_table_full_fails_closed_no_aliasing | status=1 rev63=1 scopeFull=1
PASS P2_1_entry_table_full_refused_revision_unchanged | revBefore=256 revAfter=256 entries=256
PASS P2_3_roundtrip_not_tautology_and_analyze_fail_closed | pos=1 nan=0 validNaN=0
PASS P2_3_migration_refuses_impossible_inputs_accepts_consistent | negBaseline=0 inconsistent=0 ok=1
PASS P2_4_magical_legacy_nan_is_half_base_comment_corrected | magicalLegacy(NaN ox)=1
PASS P1_1_step_size_changes_outcome_documented_not_an_invariant | oneshot=1 commits100x=10 finalU=0
PASS REG_canon_nan_inf_overflow_refused
PASS REG_legacy_clamp_unchanged | legacyNew=0 lost=900
PASS REG_magical_independent_electrical | magical=1.5 elecLegacy=0.5 elecCanon=0.95
```

## Not run
UE automation, UHT, Chaos, GPU, Windows, soak, 1M/10M. NOT_RUN.
