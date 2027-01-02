# TESTS — IMP2-02A

Среда: g++ (Debian 14.2.0-19) 14.2.0, C++20, 2 vCPU, 1982 MiB RAM, 20 GiB disk, без UE/GPU/root.
Флаги: `-std=c++20 -O2 -ffp-contract=off -fno-fast-math -pthread -I.`

## Сборка
```
cd sandbox/terra-impl-A/project/Source/Game
g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -pthread -I. \
  sandbox/IMP2-02A/CODE/test_imp2_02a.cpp WorldSimNative/WorldSimDedupIndex.cpp \
  WorldSimNative/WorldSimDedupPlatform.cpp WorldSimNative/WorldSimPersistWorker.cpp -o /tmp/imp01a_build/t3   # rc=0
g++ ... sandbox/IMP-04A/CODE/check_04a.cpp ... -o /tmp/imp01a_build/c6                                        # rc=0
g++ ... sandbox/IMP2-01A/CODE/test_imp2.cpp ... -o /tmp/imp01a_build/t2b                                      # rc=0
g++ ... sandbox/IMP-01A/CODE/standalone_imp01a.cpp ... -o /tmp/imp01a_build/drv06                            # rc=0
```

## Прогоны
| Лог | Команда | rc | Результат |
|---|---|---|---|
| `LOGS/test_02a_20k.log` | `timeout 120 t3 20000 /tmp/imp2a_run` | 0 | 42/42 PASS |
| `LOGS/test_02a_120k.log` | `timeout 300 t3 120000 /tmp/imp2a_120k` | 0 | 42/42 PASS |
| `LOGS/check_04a_on_02a.log` | `timeout 180 c6` | 0 | 26/26 PASS |
| `LOGS/regress_imp2_01a_120k.log` | `timeout 300 t2b 120000` | 0 | 17/17 PASS |
| `LOGS/regress_imp01a_driver.log` | `timeout 300 drv06 all` | 0 | 19/19, 7/7 negatives |
| `LOGS/windows_syntax_shim.log` | `-fsyntax-only -D_WIN32` + shim | 0 | 3 файла ок (только синтаксис) |

## Ключевые строки (`LOGS/test_02a_20k.log`)
```
PASS platform_backend_posix | posix
PASS plat_publish_no_replace_first_ok
PASS plat_publish_no_replace_second_fails | link failed (no overwrite): File exists
PASS plat_no_replace_dest_intact
PASS plat_lock_first
PASS plat_lock_second_fails_closed | lock already held: Resource temporarily unavailable
PASS plat_lock_after_release
PASS w1.backpressure_refuses | queued=9961 refused=10039
PASS w1.queue_bounded_records | max=8192 cap=8192
PASS w1.queue_bounded_bytes
PASS w1.shutdown_drains
PASS w1.enqueue_latency_separate_from_flush | enq_ns_total=75252 max=47515 flush_ns_total=298182 max=113514
PASS states_distinct | Pending,Committed,Durable,Retryable,Failed
PASS w2.durable_after_shutdown | durable=4
PASS w3.flush_failure_propagated | flush_failures=3337
PASS w3.batch_preserved_retryable
PASS w3.retry_after_recovery
PASS bench.queue_bounded | queue_max=8192 cap=8192
PASS bench.rss_bounded | rss_delta_kib=3360
MEASURE N=20000 queued=9961 refused=10039 durable=9961 batches=22 enqueue_ms=12.91 drain_ms=183.73
        enqueue_avg_us=0.458 enqueue_max_us=64.9 flush_ns_total=30135311 rss_delta_kib=3360
PASS rec.open_after_index_lost
PASS rec.rebuild_from_journal
PASS rec.replay_no_double_apply | accept=0 dup=100
PASS orphan.fail_closed | orphan segments without manifest: recovery required (RebuildFromRecords or discard)…
PASS orphan.not_durable_receipt
SUMMARY pass=42 fail=0
```

## Не запускалось
Windows cross-compile — NOT_RUN (нет mingw, apt требует root); Windows runtime — NOT_RUN;
1M worker-бенч (только 20k/120k); 10M; UE/PIE/GPU/Chaos — NOT_RUN.
