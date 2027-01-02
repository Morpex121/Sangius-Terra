# TESTS — IMP2-04C

Среда: g++ 14.2.0, `-O2 -std=c++20 -ffp-contract=off -Wall -Wextra`, 2 vCPU, 1982 MiB, без UE/GPU/Windows runtime.
Header under test: `SRC/TerraWakeCascade.h` sha `b388590b7b9706abc5e22b4ade360821135882b9d92b93e0f66b260c7758de98`
(commit `90ca8b95a7724813835c436000a534d5fa701a8c`). Old: `SRC_OLD_02C/TerraWakeCascade.h` (5e1c167c).

## Команды
```sh
cd sandbox/IMP2-04C
g++ -O2 -std=c++20 -ffp-contract=off -Wall -Wextra -I SRC -o RESULTS/b_repro   CODE/b_repro.cpp   && ./RESULTS/b_repro
g++ ... -I SRC -o RESULTS/ext_04c CODE/ext_04c.cpp && ./RESULTS/ext_04c
g++ ... -I SRC -o RESULTS/scale_200k CODE/scale_200k.cpp && ./RESULTS/scale_200k
g++ ... -I SRC -o RESULTS/driver_02c CODE/driver_02c.cpp && ./RESULTS/driver_02c
g++ ... -I SRC -o RESULTS/bounded_frontier_01c CODE/bounded_frontier_01c.cpp && ./RESULTS/bounded_frontier_01c
g++ ... -I SRC -o RESULTS/driver_imp02c CODE/driver_imp02c.cpp && ./RESULTS/driver_imp02c
g++ ... -I SRC -o RESULTS/regress_04c CODE/regress_04c.cpp && ./RESULTS/regress_04c
# before (old 02C):
g++ ... -I SRC_OLD_02C -o RESULTS/b_repro_old CODE/b_repro_old.cpp && ./RESULTS/b_repro_old
```

## Результаты (raw `LOGS/`)
| прогон | rc | результат |
|---|---|---|
| `run_b_repro_OLD_02C.log` | 0 | **before**: BOUNDED `3,3,2,3`; `diffs=32/5000, lost=74, zero_ref=11`; P1-1 `max_deferred=0`; P1-2 `after_readmit=2`; P1-4 services=1, accepted=0 (нет счётчика) |
| `run_b_repro.log` | 0 | **after**: BOUNDED `3,3,3,3`; `diffs=0/5000, lost=0, zero_ref=0, drained_diff=893/5000, repeats_diff=698/5000`; P1-1 `max_deferred=183`; P1-2 `0/0`; P1-3 `max_ticks=7, max_seq=7`; P1-4 `max_services=1, max_accepted_per_drain=64` |
| `run_ext_04c.log` | 0 | **11/11 PASS**: E1 fanout200 b4 (def195, all, bad0), E2 deep2000 b2 bits3 (drained2001), E3 wide5000 b8 bits7, E4 cycle/dup (acc5 rep2 drained4 bits3,3,3,3, identity), E5 resume debt aged (deferred8, debt1, ticks0→5), E6 admitted2/refused1/pending2, E7 MODEL_ONLY |
| `run_scale_200k.log` | 0 | `steps=3126 all=1 missing=0 bad=0 max_res=64 max_def=199873 drained=200001 max_services=64 max_accepted_per_drain=127` |
| `run_driver_02c.log` | 0 | 34/34 PASS |
| `run_bounded_frontier_01c.log` | 0 | 35/35 PASS |
| `run_driver_imp02c.log` | 0 | 41/41 PASS |
| `run_regress_04c.log` | 0 | 5/5 PASS |

## Не выполнялось
UE automation, UHT, Chaos, GPU, Windows runtime, 1M worker (время окна; 200k + 5000 сидов + deep/wide выполнены).
Standalone != UE. `PREV` лог `prev_02c_run_driver_02c.txt` — копия приложенного 02C прогона.
