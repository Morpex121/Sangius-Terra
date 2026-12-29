# CHANGELOG — WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3

## v1.0 — 2026-12-24 (заморозка SPEC)
- SPEC.md/json зафиксированы до запуска RD-3 экспериментов; критерии RD-2 сохранены
  без ослабления, новые критерии объявлены отдельно.
- Worktree/branch созданы от RD-2 `021b0929` (ancestry до `7abb51be` проверена).
- RD-1 `40eb6a52` и RD-2 `021b0929` не изменяются.

## v1.1 — уточнения реализации лаборатории (критерии НЕ менялись; FAIL сохранены)

1. `rd3_lab.shallow_water_applicable`: знак нормали — `basin_normal` направлена из дна
   в жидкость, поэтому условие `-dot(g,n)/(|g||n|) >= cos30`; перевёрнутая гравитация
   (`g` вдоль нормали вверх) отклоняется `INVERTED_GRAVITY_RELATIVE_TO_BASIN_NORMAL`.
2. H1 free-fall oracle: `obs_dx = x1 - x0` (без повторного вычитания `v0*T`); сверка с
   точной дискретной symplectic-Euler формулой по `dt_history` (velocity exact; position
   discrete exact; continuous analytic отличается на O(dt) и указана отдельно).
3. H5: добавлен `momentum_residual_with_boundary = |(P_after-P_before) + boundary_impulse|`.
4. J mutations: `duplicate_event` mutation bypasses both dedup and epoch (NoDedupLedger);
   `loosen_convergence` mutation uses random field σ=0.1 m/s so loose run violates the
   density residual tolerance; oracle is residual+iterations, not only ΔKE.
5. `_single_step_pressure_loss` возвращает `density_err_v/p` (появляется в D raw).
6. S3/C5 в RD-3 runner использует адаптивный frame (`max_substep_dt=1/240`, force/CFL),
   поэтому число подшагов/KE может немного отличаться от RD-2 S3 (там фиксированные
   4 подшага); физическое время и параметры те же.
7. `canonical_digest` исключает все timing-поля (`_seconds`, `cpu_s`, `ms_p50/p95/repeats`,
   `brute_ms`, `wall_s`), чтобы digest не зависел от скорости машины.
8. C3 `momentum_drift` в raw — это внешний импульс гравитации; его точное значение
   `Σm*g*T = 4.12*9.81*0.2 = 8.08344`, остаток `3.3e-14` (PASS по импульсу с учётом
   внешнего поля). Поле названо как в коде, интерпретация — в STABILITY_ABLATION.md.
9. C5/C6/C7 не менялись после прогона; C6/H2 pressure slope FAIL сохранён (давление
   не вышло на гидростатический профиль за отведённое время).
