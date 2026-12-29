# PERFORMANCE_REPORT — Gate G (RU)

Статус: CPU proxy только. `CPU_EXPERIMENT_VERIFIED_SCOPED` для work counts/complete-
ness/iterations (Python), `GPU_NOT_MEASURED`, `UE_NOT_RUN`. Python wall time — не
обещание native/GPU speedup. Числа: `raw/rd3_results.json:G_performance`.

## 1. G1/G2 Neighbor search (Python work counts + wall proxy)

| Датасет | N | oracle pairs | sorted CSR visits | cells | complete | CSR p50 ms | hash p50 ms | brute ms |
|---|---:|---:|---:|---:|---|---:|---:|---:|
| dense 4³ | 64 | 516 | 2016 | 8 | true | 10.767 | 8.925 | 1.118 |
| dense 6³ | 216 | 2048 | 10868 | 27 | true | 54.45 | 47.832 | 5.219 |
| dense 8³ | 512 | 5452 | 31744 | 64 | true | 219.492 | 196.003 | 14.082 |
| thin 10×10×1 | 100 | 402 | 1302 | 25 | true | 8.136 | 6.188 | 1.681 |
| dam-break 4×4×8 | 128 | 1148 | 4800 | 16 | true | 23.871 | 16.452 | 2.444 |
| sparse 8 clusters | 256 | 1408 | 2176 | 2184 | true | 15.185 | 11.873 | 5.238 |
| mixed radii 256 | 256 | 699 | 4637 | 125 | true | 30.839 | 21.047 | 4.964 |

- **Completeness 100%** на всех 7 датасетах: sorted CSR и spatial hash совпали с
  brute-force oracle (missing 0, extra 0, duplicates 0).
- Wall-время Python-циклов хуже brute (vectorized numpy brute), это артефакт Python-
  реализации, не вывод об алгоритме; информативны counts: visits = кандидатные
  проверки (31.7k на dense8³ vs 5.45k true pairs), cells, cells memory. В C++/HLSL
  counting-sort CSR устраняет TMap/dict overhead и даёт SoA/coalesced доступ.
- **Overflow:** capacity=4 на dense8³ → `overflow=true`, pairs_published=0, явный
  отказ (no silent truncation) — PASS.
- **Verlet skin reuse:** 10 шагов движения (dt=0.005, v~0.05 м/с), skin=0.5·2h:
  rebuilds **1** против naive 10, filters 9, полнота на каждом шаге 100% — PASS.
  Экономия перестройки соседей ~10× по числу rebuild (для данного движения).

## 2. G3 Solver work (4×4×6 dx=0.02, 1.0 с, 240 подшагов, visc 0.05)

| Вариант | iter_p sum | mean/max | substeps | vmax last10 | core ρ | maxρ err | KE, Дж |
|---|---:|---|---:|---:|---:|---:|---:|
| cold baseline | 9252 | 38.55/50 | 240 | 0.0934 | 982.15 | 23.35% | 0.000901 |
| warmstart | **7556** (−18.33%) | 31.48/46 | 240 | 0.0919 | 982.40 | 23.04% | 0.000918 |
| active residual set | 9254 (+0.02%) | 38.56/50 | 240 | 0.1035 | 983.48 | 21.58% | 0.000888 |

- Warmstart снижает итерации давления на 18.3% без изменения допусков; но
  физический критерий ≤1% по vmax не выполнен (rel diff 1.606% → **FAIL/trade-off**,
  core ρ diff 0.025% PASS). Итерации — не единственный bottleneck; сходимость и
  точность требуют отдельной калибровки warmstart (или использовать только на
  установившихся шагах).
- Active residual set не даёт выигрыша (обновления и так тривиальны при residual=0)
  и меняет траекторию (vmax diff 10.8% FAIL) — **отклонён**.
- Worst-case max iter_p: 50 (cold) / 46 (warm) / 50 (active) — в пределах MaxIterations=100.

## 3. G6 Adaptivity / budgeted continuation

F5 (см. ADAPTIVE_INTERFACE_CONTRACT.md): 10 событий, budget 2/кадр, backlog max 1,
drained by frame 2, no event lost, mass conserved, event-driven (no distance rule).
Active-chunk diffusion с halo не реализован (NOT_RUN); event queue + work tokens +
backlog/staleness/fairness — CPU prototype PASS.

## 4. G7 Surface (number-density θ baseline, сфера 515, grid 29³)

| Метод | evaluated points | доля | volume cm³ | rel diff vs full | wall proxy s |
|---|---:|---:|---:|---:|---:|
| full grid | 24389 | 1.0 | 3941.5944 | 0 | 0.734 |
| sparse tiles 8³ | 22104 | 0.9063 | 3941.5944 | **0.0** | 1.412 |
| sparse tiles 4³ | 16880 | 0.6921 | 3941.5944 | **0.0** | 4.299 |

- Объём идентичен full (rel diff 0.0 ≤1e-9) — PASS; доля вычисленных точек 90.6%/69.2%.
- В Python tile-цикл медленнее (overhead), поэтому выигрыш — в work (#точек), а не
  в wall; narrow band/dirty updates/GPU extraction — proposed (не измерено).
- RD-2 temporal stability baseline сохранён (θ std 0.075%).

## 5. G8 Memory / analytic work estimates

`MEMORY_BUDGET.json` (SoA state, CSR k32/k64, Verlet candidates, sort tmp, surface
128³/256³ f32) для N=4096, 65536, 262144, 1048576. Бюджеты VRAM для RTX 3060 Laptop
6 GB: вода 256 MB / 512 MB / 1 GB — с явным headroom на рендер/мир/другие системы;
не выделять все 6 GB воде.

## 6. Выводы

- Доказанные (CPU work counts): neighbor completeness + explicit overflow + Verlet
  rebuild 1 vs 10; warmstart −18.3% итераций (с trade-off 1.6% vmax); sparse surface
  tiles −9.4%/−30.8% точек при идентичном объёме; event-driven budget без потерь.
- Proposed/not measured: GPU dispatch/occupancy/bandwidth/frame time (NOT_MEASURED),
  AVX2/AMNumericalCore reuse (не компилировалось), active-chunk halo, GPU surface.
- Любой speedup с ухудшением физической метрики (warmstart vmax 1.6%; active set
  10.8%) помечен trade-off/FAIL, не PASS.
