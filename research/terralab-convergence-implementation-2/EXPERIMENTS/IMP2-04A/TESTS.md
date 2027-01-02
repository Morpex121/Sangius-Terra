# TESTS — IMP2-04A

Среда: g++ (Debian 14.2.0-19) 14.2.0, C++20, `-O2 -ffp-contract=off -fno-fast-math -pthread`,
2 vCPU, 1982 MiB RAM, без UE/GPU/root, mingw недоступен.
Ветка `terralab/convergence-impl-2-persistence`, HEAD `1a7e519d9c0775d61d80e794669e6970c6f46348`.

## Сборка
```sh
cd sandbox/terra-impl-A/project/Source/Game
g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -pthread -I. \
  sandbox/IMP2-04A/CODE/test_imp2_02a.cpp WorldSimNative/WorldSimDedupIndex.cpp \
  WorldSimNative/WorldSimDedupPlatform.cpp WorldSimNative/WorldSimPersistWorker.cpp -o /tmp/imp04b/t3
g++ ... sandbox/IMP2-04A/PROBES/neg4_04a.cpp   ... -o /tmp/imp04b/neg4
g++ ... sandbox/IMP2-04A/PROBES/neg_03c.cpp    ... -o /tmp/imp04b/neg03c
g++ ... sandbox/IMP2-04A/PROBES/neg2_03c.cpp   ... -o /tmp/imp04b/neg2
g++ -std=c++20 -fsyntax-only -D_WIN32 -pthread -I/tmp/winshim4 -I. WorldSimNative/<each>.cpp
```

## Прогоны (LOGS/)
| лог | rc | результат |
|---|---|---|
| `repro_02a_20k_on_04a.log` | 0 | 42/42 PASS |
| `repro_02a_120k_on_04a.log` | 0 | 42/42 PASS, queued=11265 refused=108735 durable=11265 |
| `neg4_04a.log` | 0 | **24/24 PASS** |
| `repro_neg_03c_on_04a.log` | 0 | **10/10 PASS** (N2, N3 исправлены; N7 48896 KiB = F4 OPEN) |
| `repro_neg2_03c_on_04a.log` | 0 | P1 durable=2 retryable=0 shutdown_ok=1; P2 call=1 ok=1 left=0; P3 flush1=0 pending=1 / flush2=1 pending=0 |
| `test_02a_1m_on_04a.log` | 0 | 42/42 PASS; MEASURE N=1000000 queued=28161 refused=971839 durable=28161; peak VmHWM=11016 KiB |

## Ключевые строки
```
INFO F1 enqueued=2 durable=2 dup=1 retryable=0 flush_failures=0
PASS F1.shutdown_ok_after_duplicate_only
INFO F2 wait_after_stop_target_unreachable ret=0
PASS F3.single_retrynow_drains_whole_retryqueue | left=0
PASS corrupt_index_fails_closed | segment seg-00000001.dedup: segment crc mismatch
PASS truncated_index_fails_closed | segment seg-00000001.dedup: segment too small
PASS failed_rename_no_overwrite_pending_kept | refusing to overwrite existing file ...
PASS interrupted_compaction_no_data_loss | disk=32 segs=2
INFO F4 cap100 N=200 ok=0 err=rebuild refused: 200 records exceed RebuildMaxRecords=100
INFO F5 sent=2000 retries=523 durable=2000 shutdown=1
PASS F10.no_ssize_t_in_index_source | hits=0
SUMMARY pass=24 fail=0
```

## Не выполнялось
Windows runtime/cross-compile — NOT_RUN (только syntax shim). UE/UHT/Chaos/GPU — NOT_RUN.
TSan — не запускался в этом окне (F9 PARTIAL). 1M worker-путь выполнен (peak VmHWM 11016 KiB).
