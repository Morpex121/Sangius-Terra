# TESTS — IMP2-03A (ревью; только чтение и пробы, production не менялся)

Компилятор: g++ 14.2.0, `-O2 -std=c++20 -ffp-contract=off -fno-fast-math` (TSan-проба: `-O1 -g -fsanitize=thread`).
Заголовки — из приложенного снимка 02B, SHA256 сверены с CHANGES.tsv B:
- `MaterialConductivityContract.h` `5fdb0c199f77f209fc7182425da865cf94a31ee82674d3fe20a1a9603d2621cc` ✔
- `MaterialHeatDebitContract.h` `9a86a577141491b5f2ba0d505269f8fe1a3c414a3a303ef8cb783e4168124318` ✔

## Команды
```sh
cd sandbox/IMP2-03A
# 1) репродукция драйвера B (verbatim)
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math \
  -DTERRALAB_CONDUCTIVITY_CANDIDATE=1 -DTERRALAB_HEATDEBIT_CANDIDATE=1 \
  -I REVIEW PROBES/b_driver_repro.cpp -o RESULTS/b_canon && ./RESULTS/b_canon
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I REVIEW \
  PROBES/b_driver_repro.cpp -o RESULTS/b_legacy && ./RESULTS/b_legacy
# 2) adversarial-пробы A
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -pthread -I REVIEW \
  PROBES/probe_review_02b.cpp -o RESULTS/probe_02b && ./RESULTS/probe_02b
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I REVIEW \
  PROBES/probe_receipt_effect.cpp -o RESULTS/probe_effect && ./RESULTS/probe_effect
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I REVIEW \
  PROBES/probe_misc.cpp -o RESULTS/probe_misc && ./RESULTS/probe_misc
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I REVIEW \
  PROBES/probe_rev_no_entry.cpp -o RESULTS/probe_rev && ./RESULTS/probe_rev
# 3) TSan
g++ -O1 -g -std=c++20 -fsanitize=thread -I REVIEW \
  PROBES/probe_race_tsan.cpp -o RESULTS/race_tsan && ./RESULTS/race_tsan
# 4) минимальный репродьюсер P0
g++ -O2 -std=c++20 -ffp-contract=off -fno-fast-math -I REVIEW \
  PROBES/minimal/repro_p0_receipt_before_effect.cpp -o RESULTS/repro_p0 && ./RESULTS/repro_p0
```

## Результаты (raw logs в LOGS/)
| прогон | rc | результат |
|---|---|---|
| `repro_b_canon.log` | 0 | `SUMMARY pass=18 fail=0 model=canon/mlegacy` — B воспроизведён |
| `repro_b_legacy.log` | 0 | `SUMMARY pass=18 fail=0 model=legacy/mlegacy` — B воспроизведён |
| `probe_review_02b.log` | 0 | `SUMMARY pass=24 fail=0` (24 adversarial-пробы) |
| `probe_receipt_effect.log` | 0 | 3/3 — receipt до эффекта, прогресс не сброшен, restart double-apply |
| `probe_misc.log` | 0 | 6/6 — NaN magical, AnalyzeMigration NaN, overflow, double count |
| `probe_rev_no_entry.log` | 0 | rev 256→257 при 0 записей (`Commit_returned=0`) |
| `tsan_race.log` | 66 | **5 WARNING: ThreadSanitizer: data race** (`Find` :280 ← `CommitAtomic` :328) |
| `minimal_repro_p0.log` | 0 | `commit1 status=0` → `replay status=2 Duplicate applied=0.0` |

## Ключевые строки
```
PASS P-A_restart_replay_reapplies_same_key | first=Committed second=Committed secondNew=1200
PASS P-B_same_key_different_payload_reported_as_Duplicate | second=Duplicate storedNew=1100 requestedHeat=999
PASS P-C_step_size_changes_outcome_for_equal_total_request | oneShot(-1000)=Refused newU=100 | 100x(-10): commits=10 appliedTotal=-100 finalU=0
PASS P-D_02B_test_compares_different_requests_not_step_sizes | bigRequest=1000J->Refused smallRequest=10J->Committed
PASS P-E_scope_overflow_aliases_last_scope | scope63 rev 1->2 after commit to scope64; CurrentRevision(64)=0
PASS P-G_untagged_path_no_duplicate_guard_no_ledger_entry | call1=Committed call2=Committed entries=0
PASS P-H_duplicate_returns_recorded_energy_but_caller_writes_nothing | duplicateNewEnergy=1100 appliedDelta=0
PASS P-J_both_sides_fail_second_side_not_recorded | pairEvents=1 secondSide=0 reqA=1000 reqB=0
PASS P-L_migration_accepts_negative_baseline_and_inconsistent_stored | negBaseline accepted=1 out=-5 | stored9999 accepted=1 out=58
PASS P-M_roundtrip_stable_is_tautology_always_true | NaN=1 Inf=1 neg=1
PASS P-N_legacy_arithmetic_matches_alpha05 | diffs=0/30
PASS P-O_tagged_concurrent_commits_ledger_inconsistent | sumCommitted=256 expected=1600 EntryCount=256 LedgerFullEvents=1341
PASS P-S_R05_numbers_reproduce | stored=55.0999985 legacy=27.5499992 canon=52.3449974 rel=0.899999958
PASS P-T_sigma_at_Ox1_legacy_zero_canon_nonzero | legacy=0 canon=52.1999969
PASS P-V_legacy_lost_joules_accounted | lost=900 oracle=900 events=1
```
```
MINIMAL REPRO P0:
commit1 status=0 newA=500.0 newB=700.0
replay  status=2 newA=500.0 newB=700.0 appliedA=0.0 appliedB=0.0
EXPECTED: replay Committed (effect still pending); ACTUAL: 2 (Duplicate) applied=0.0
```

## Не запускалось
UE/UHT/Chaos/GPU/Windows/soak — NOT_RUN. 1M/10M — не запускались. Ветка B не собиралась в UE
(в песочнице нет UE-заголовков и worktree B).
