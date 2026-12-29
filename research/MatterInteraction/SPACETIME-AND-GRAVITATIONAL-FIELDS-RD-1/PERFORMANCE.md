# PERFORMANCE — GATE F (Python CPU only; НЕ C++/GPU timing)

Источник: `raw/perf.json` (warmup, repeats, p50/p95) и `raw/S06.json`.
Окружение: Python 3.14.7, NumPy 2.5.2, Windows; НЕ C++/UBT/UE Editor, GPU_NOT_MEASURED.
Все времена — wall-clock Python; они характеризуют алгоритм/порядок роста, а не FPS игры.
Целевое железо проекта (из задания): RTX 3060 Laptop 6GB (общая для всей игры), i5 10-го
поколения, RAM 32GB. Обещаний FPS нет.

## 1. Сравнение подходов при одном бюджете ошибки (S06, θ=0.5)

| N | direct p50 (с) | tree p50 (с) | tree p95 (с) | tree err p50 | tree err p95 | tree err max | ops direct (пары) | tree nodes/particle |
|---|---|---|---|---|---|---|---|---|
| 64 | 0.0013 | 0.0168 | 0.017 | 0.66% | 2.98% | 3.97% | 2 016 | 61.25 (S03 N=64) |
| 128 | 0.0027 | 0.0527 | 0.053 | 0.49% | 1.47% | 4.00% | 8 128 | — |
| 256 | 0.0059 | 0.1436 | 0.144 | 0.45% | 1.92% | 6.66% | 32 640 | — |

- Ошибка tree — относительно независимого direct; растёт с N медленно (p95 ≤2% на этих N),
  max до 6.7% на близких парах; θ sweep в S03 (θ=0.3/0.5/0.8) сохраняется в raw/S03.json.
- Scaling slopes (перф): direct 1.09, tree 1.55; S06: direct 1.21, tree 1.53.
  Причина: direct — векторизованные NumPy bulk-операции (O(N²) арифметики, но O(N) Python
  вызовов), tree — Python-обход узлов (O(N log N) операций, но Python-overhead на узел).
  **Следствие:** Python-slope tree 1.53 > порога SPEC 1.5 → S06 честный FAIL по этому критерию;
  это свойство Python-реализации, НЕ доказательство O(N²). В C++ нужно мерить отдельно
  (TEST_EXECUTION_CPP=NOT_RUN) и сравнивать на равном error budget.
- Память: peak tracemalloc N=512 direct = 100 184 байт (streaming O(N)); хранение N²-матрицы
  4 double на пару потребовало бы ~8.4 MB для N=512 (избегается). Для tree — O(N)+узлы.

## 2. Другие подходы

| Подход | Время/ошибка (raw) | Комментарий |
|---|---|---|
| Analytic primitives (8 point, 2000 запросов, с градиентом) | p50 0.71 c (batch) | ~0.35 мс/запрос в Python; C++ AVX2 не мерился |
| Analytic primitives (32 point, 1000 запросов, без градиента) | p50 0.48 c | линейно по числу примитивов |
| Particle-Mesh FFT grid 16³, N=256 | 0.017 c; err p50 25.9%, p95 79.9% | периодика/self-force; только дальний план, не замена near-field |
| SoA vectorised vs AoS scalar (N=128, direct) | p50 0.0027 c vs 0.0093 c (×3.4) | numpy ≈ SIMD-полосы; явный C++ AVX2 не мерился |
| Dirty frontier: 1 из 64 источников сдвинут | full 0.0410 c vs incremental 0.0037 c (×11) | cache invalidation по generation обязательна |
| Worst case: 64 совпадающих точек (eps=1e-6) | 0.0245 c, конечно | защита от деления на 0: eps>0 |
| Single particle | 9.7e-5 c | tree вырождается в 1 узел |
| Backlog (S06): 200 событий, cap 64 | финал 64 слота, merged_total=200 | коалесценция сохраняет сумму, не теряет |
| Hysteresis (S06) | crossing 1, roundtrip 2, jitter 0 | ≤2 переключений на пересечение |

## 3. Условия смены представления (кандидат, default-OFF)

1. `AnalyticPrimitives` — если активных примитивов ≤ P_few (напр. ≤8) и нет N-body толпы.
2. `BarnesHut(theta)` — при N выше порога и p95 ошибки ≤ бюджета (0.08) на контрольной выборке;
   θ адаптируется под бюджет; детерминированный порядок обязателен.
3. `MonopolePatch` — только после квадрупольного/выше патча (сейчас FAIL 2.39% > 1%).
4. `PMGrid` — дальний план/крупные однородные распределения; near-field всегда direct/tree.
5. Dirty frontier — движущиеся источники: пересчёт только затронутых query-областей.
Переключение с hysteresis (пороги выхода/входа разнесены), с оценкой ошибки/периодической
сверкой; backlog ограничен; stale cache отвергается по generation; при переполнении —
коалесценция (сумма сохраняется). O(N²) direct не production-fallback без бюджета.

## 4. Что НЕ измерено

- C++/AVX2, GPU/D3D12/HLSL, реальный UE-тик, кадровое время, VRAM (оценка в GPU_ARCHITECTURE.md
  только аналитическая), энергопотребление, RTX 3060 для всей игры.
- `BUILD=NOT_RUN`, `TEST_EXECUTION_CPP=NOT_RUN`, `GPU_NOT_MEASURED`, `RUNTIME_NOT_RUN`.
