# TESTS — IMP2-01A

Среда: g++ (Debian 14.2.0-19) 14.2.0, C++20, 2 vCPU, 1982 MiB RAM, 20 GiB disk, без GPU/UE.
`-std=c++20 -O2 -ffp-contract=off -fno-fast-math`. Один build, один прогон за раз.

## Сборка
```
cd sandbox/terra-impl-A/project/Source/Game
g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I. \
    sandbox/IMP2-01A/CODE/test_imp2.cpp WorldSimNative/WorldSimDedupIndex.cpp -o /tmp/imp01a_build/t2   # rc=0
g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I. \
    sandbox/IMP-04A/CODE/check_04a.cpp WorldSimNative/WorldSimDedupIndex.cpp -o /tmp/imp01a_build/c5     # rc=0
g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I. \
    sandbox/IMP-01A/CODE/standalone_imp01a.cpp WorldSimNative/WorldSimDedupIndex.cpp \
    /tmp/imp01a_build/{events,json,crypto,faults}.o -o /tmp/imp01a_build/drv05                              # rc=0
```

## Прогоны
| Команда | rc | Результат |
|---|---|---|
| `timeout 120 t2 20000 /tmp/imp2_20k` → `LOGS/run_20k.log` | 0 | 17/17 PASS, RSS +6 468 KiB |
| `timeout 300 t2 120000 /tmp/imp2_120k` → `LOGS/run_120k.log` | 0 | 17/17 PASS, RSS +16 964 KiB, 2 559 мс |
| `timeout 900 t2 1000000 /tmp/imp2_1m` → `LOGS/run_1m.log` | 0 | 17/17 PASS, **RSS +20 016 KiB**, 36 534 мс, 454 MiB |
| `timeout 180 c5` → `LOGS/check_04a_on_imp2.log` | 0 | 26/26 PASS |
| `timeout 300 drv05 all /tmp/imp2_orig` → `LOGS/regression_imp01a_on_imp2.log` | 0 | 19/19, 7/7 negatives DETECTED |

## Ключевые строки (`LOGS/run_1m.log`)
```
PASS accepted_all | N=1000000 accepted=1000000
PASS flush_ok
PASS caps | segs=3 cache=65536
PASS peak_delta_bounded_32mib | rss_delta_kib=20016 baseline_imp01a=403572
PASS peak_during_delta_bounded | peak_during_delta_kib=19488
MEASURE N=1000000 write_ms=36534 rss_start_kib=3472 rss_end_kib=23488 rss_delta_kib=20016 segs=3
        disk_bytes=476331914 merges=15 passes=15 emitted=7987200 dup_removed=0
PASS reopen_ok
PASS dup_2000_after_reopen | dup=2000
PASS neg_truncated_fail_closed
PASS neg_corrupt_crc_fail_closed
PASS neg_orphan_fail_closed
PASS old_gen_listed_in_manifest
PASS old_gen_files_kept
PASS reopen_ack_removes_superseded
PASS compaction_equivalence_60_of_60
SUMMARY pass=17 fail=0
```

## Не запускалось
10M (риск диска/времени), UE/PIE/GPU/Chaos (NOT_RUN), Windows-сборка (NOT_RUN, `#error` под `_WIN32`).
