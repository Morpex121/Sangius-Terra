# TESTS — IMP2-01C

Среда: g++ 14.2.0, `-O2 -std=c++20 -ffp-contract=off -Wall -Wextra`, 2 vCPU, ~1.9 GiB, без UE/GPU.
Заголовок: `SRC/TerraWakeCascade.h` sha `e94a81208ab92d4967cbab93cb43ea80d482e25c7cae6ff7f03ce0b25c810ce7`.
Старый заголовок для негатива: `OLDINC/TerraWakeCascade.h` sha `2ae9d26d…` (ec6450db).

## Команды
```sh
cd sandbox/IMP2-01C
g++ -O2 -std=c++20 -ffp-contract=off -Wall -Wextra -I SRC -o RESULTS/bounded_frontier_01c CODE/bounded_frontier_01c.cpp
./RESULTS/bounded_frontier_01c
g++ ... -I SRC -o RESULTS/driver_imp02c CODE/driver_imp02c.cpp && ./RESULTS/driver_imp02c
g++ ... -I SRC -o RESULTS/regress_04c CODE/regress_04c.cpp && ./RESULTS/regress_04c
for t in repro_missing_underflow repro_cap_bypass_bound repro_age_stuck repro_r08_shrink; do g++ ... -I SRC -o RESULTS/$t CODE/$t.cpp && ./RESULTS/$t; done
g++ ... -I OLDINC -o RESULTS/repro_old_bound CODE/repro_old_bound.cpp && ./RESULTS/repro_old_bound
```

## Результаты (raw — `LOGS/`)
| прогон | результат |
|---|---|
| `run_bounded_01c.log` | **35/35 PASS**, rc=0. B1 fanout200 cap4 bound16: residents_max=16, all 200 served, bypass=0, drained=200; B2 external refusal+retry, no lost target; B3 cycle terminates (drained=4); B4 deep chain 5000 bound8: residents_max=1, drained=5000; B5 wide 5000 bound32: residents_max=32, refused=969/retried=969, drained=6000, all_mask=1; B6 distinct=4 repeats=2; B7 default bound OFF unbounded (refused=0, backlog=5000); B8 deterministic order len=127 same=1; B9 200k bound64: oracle=97395==distinct, drained=180475, stats_max=64, missing=0, all_mask=1 |
| `run_driver_imp02c.log` | **41/41 PASS**, rc=0 (критерии не менялись) |
| `run_regress_04c.log` | **5/5 PASS**, rc=0 |
| `run_repro_*.log` | 4/4 FIXED, rc=0 |
| `run_old_bound.log` | OLD ec6450db: cap=4 backlog=199 bypass=195 maxbacklog=199 → CONFIRMED backlog_grew_past_cap=1 |
| `build.log` | все сборки rc=0 |

## Не выполнялось
UE automation, UHT/UE-сборка, Windows, Chaos, GPU, soak, 1M. Standalone PASS ≠ UE PASS.
