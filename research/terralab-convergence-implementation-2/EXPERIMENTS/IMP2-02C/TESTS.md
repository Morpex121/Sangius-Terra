# TESTS — IMP2-02C

Среда: g++ 14.2.0, `-O2 -std=c++20 -ffp-contract=off -Wall -Wextra`, 2 vCPU ~1.9 GiB, без UE/GPU.
Header: `SRC/TerraWakeCascade.h` sha `5e1c167c88775f1d9dbebea6d17a5be09e13edd3ef87f0bae022f67afe281d3c`.

## Команды
```sh
cd sandbox/IMP2-02C
g++ -O2 -std=c++20 -ffp-contract=off -Wall -Wextra -I SRC -o RESULTS/driver_02c CODE/driver_02c.cpp && ./RESULTS/driver_02c
g++ ... -I SRC -o RESULTS/bounded_frontier_01c CODE/bounded_frontier_01c.cpp && ./RESULTS/bounded_frontier_01c
g++ ... -I SRC -o RESULTS/driver_imp02c CODE/driver_imp02c.cpp && ./RESULTS/driver_imp02c
g++ ... -I SRC -o RESULTS/regress_04c CODE/regress_04c.cpp && ./RESULTS/regress_04c
for t in repro_missing_underflow repro_cap_bypass_bound repro_age_stuck repro_r08_shrink; do g++ ... -o RESULTS/$t CODE/$t.cpp && ./RESULTS/$t; done
```

## Результаты (raw `LOGS/`)
| прогон | rc | результат |
|---|---|---|
| `run_driver_02c.log` | 0 | **34/34 PASS**: C1 память в байтах (max_queue_bytes=640 при bound 16, max_total=13956, fixed=6144, edges=7168 не растут, deferred_max=0, all 200 served); C2 retry (refused=40, max_per_drain=4, lost=0); C3 fairness FIFO exact, max_age_ticks=25 seq=48; C4 debt≠lost (refused не accepted); C5 ticks 0→1000 vs seq 0; C6 bits once (mask=3), rep=2 stale=1 inv=1, identity; C7 budget 8 (max_step=8, fanout 3000 all); C8 ARS MODEL_ONLY; C9 governor MODEL_ONLY; C10 SliceRouter MODEL_ONLY; C11 real TerraCellIndex; C12 remote MODEL_ONLY |
| `run_bounded_frontier_01c.log` | 0 | 35/35 PASS (регресс 01C) |
| `run_driver_imp02c.log` | 0 | 41/41 PASS |
| `run_regress_04c.log` | 0 | 5/5 PASS |
| `run_repro_*.log` | 0 | 4/4 FIXED |
| `build.log` | 0 | все сборки без ошибок |

## Отрицательные контроли
Репро прежних ревью (missing/readmit, cap bypass fanout, stuck age, shrink UB) остаются FIXED на новом заголовке.
В 01C негатив на ec6450db: `cap=4 backlog=199 bypass=195` (CONFIRMED).
Тестовые ожидания C1/C2/C6 исправлены по фактам (sizeof FEntry с выравниванием=40; id Retry вне Resize(64);
обратное ребро цикла — Repeat) без ослабления критериев.

## Не выполнялось
UE automation, UHT, Windows, Chaos, GPU, soak, 1M. Standalone != UE.
