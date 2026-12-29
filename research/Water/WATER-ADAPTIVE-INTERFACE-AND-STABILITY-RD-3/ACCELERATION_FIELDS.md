# ACCELERATION_FIELDS — Gate H (RU)

Статус: `CPU_EXPERIMENT_VERIFIED_SCOPED`; числа `raw/rd3_results.json:H_acceleration_fields`.
Критерии заморожены в SPEC.md.

## 1. H1 — свободное падение под произвольным постоянным g

2×2×2 решётка, без границ, v0=(0.01,0,0), dt_sub=0.005, T=0.1 с (20 подшагов),
field сверяется с точной дискретной symplectic-Euler формулой по `dt_history`:

| g (м/с²) | dv rel_err | dx rel_err | критерии ≤1e-9 | W_pressure |
|---|---:|---:|---|---:|
| (0,0,-9.81) | 0.0 | 5.5e-16 | PASS/PASS | 0 |
| (9.81,0,0) | 0.0 | 1.3e-16 | PASS/PASS | 0 |
| (3,-4,5) | 0.0 | 4.8e-16 | PASS/PASS | 0 |
| (0,0,-1e-3) | 0.0 | 2.8e-14 | PASS/PASS | 0 |
| (0,0,0) | 0.0 | 2.8e-14 | PASS/PASS | 0 |

Скорость совпадает аналитически v=v0+g·t (ошибка 0.0); позиция совпадает с
дискретной semi-implicit Euler формулой (continuous analytic отличается на O(dt) —
ожидаемо для интегратора, не ошибка). Однородное поле не создаёт давления/KE-роста.

## 2. H2/H6 — гидростатика и ускоряющийся сосуд

- H2 (наклонная гравитация g=(4,0,-9), колонна 4×4×8, 0.5 с): vmax last10 0.2592 м/с,
  maxρ err 21.29%, pressure slope 2.01 vs expected 0.5, criteria vmax FAIL, pressure
  slope FAIL. (C6 1.0 с V0: vmax 0.1559, slope 2.0666; V2: maxρ err 0.02%, slope
  2.0452 — pressure FAIL сохранён.)
- H6 (ускоряющийся сосуд a_box=(2,0,0), closed 3×3×3 + boundary particles, 0.30 с):
  statuses OK, finite=true, box velocity at t 0.6000 м/с, mean fluid vx **0.5918 м/с**
  (98.6% скорости ящика), max fluid speed 0.6764, mean vy=0, vz=−0.0075. Жидкость
  увлекается движущейся границей; полный гидростатический oracle во
  эффективной гравитации (g_eff=g−a_box) не проверялся отдельным pressure-slope
  (partial PASS по следованию за сосудом).

## 3. H3 — пространственно-неоднородное поле g(x)

- 4 изолированные частицы (шаг 1 м, вне поддержки): field z-компонента
  `-9.81 + [120,-150,80,-200]`; один подшаг dt=1/240: dv error к field(x0)·dt = **0.0**
  (≤1e-9 PASS).
- CFL при spike 2000 м/с²: adaptive frame dt_outer=1/60: substeps 28 (accel CFL
  cfl_accel=0.25) против 26 (cfl_accel=0) — критерий «CFL увеличивает substeps»
  PASS; dt_min 2.66e-4 vs 1.98e-4 (оба OK, без NaN). H7 spike: 11 substeps, dt_min
  8.68e-4.

## 4. H4 — временно меняющееся поле g(t)

g(t)=(0,0,−9.81·cos(2πt)), 4 изолированные частицы, 0.1 с (20 подшагов):
v_obs = [0,0,−0.9223233653356785], v_expected_discrete по dt_history/t_history
= [0,0,−0.9223233653356785], rel_err **0.0** (≤1e-9 PASS).

## 5. H5 — локальный импульс

4×4×4 closed box, импульс 16 частицам (z<center): dv_y=0.02 м/с.
Σm·Δv = [0, 0.00256, 0] — измерено точно (≤1e-12 PASS); ΔKE=2.56e-5 Дж.
После подшага с boundary: momentum_drift_step 9.853e-4, boundary_impulse_on_boundary
[-2.4e-17, 7.440e-4, -6.459e-4]; residual `(Pafter−Pbefore)+boundary_impulse = 5.53e-19`
(импульс сохраняется с учётом границы).

## 6. H7 — резкий рост ускорения, guard/retry

- spike 2000 м/с²: status OK, 11 substeps, dt_min 8.68e-4, retries 0, no NaN PASS.
- Принудительный `rho_max_guard=0.5`: status **RHO_GUARD**, substeps 1, retries **3** —
  rollback/retry исчерпывает MaxRetries и возвращает явный статус (не NaN, не тихий
  проход). Критерий no-NaN PASS.

## 7. H8 — негативные контроли

| Случай | Статус | rejected |
|---|---|---|
| nonfinite_field (NaN) | NON_FINITE_FIELD | true (state_unchanged true) |
| dt_zero / dt_negative | INVALID_INPUT | true |
| invalid_h (0) / nan_h | INVALID_H / INVALID_INPUT | true |
| mass_zero | INVALID_MASS | true |
| nonfinite_state (inf v) | NON_FINITE_STATE | true |
| stale_event | STALE_EPOCH | true |

`all_rejected = true`.

## 8. Вывод

- Произвольное постоянное/временное/неоднородное поле ускорений корректно
  встраивается в DFSPH шаг (field замораживается и валидируется до мутации;
  свободное падение/импульс точны до 1e-14..1e-19; momentum/boundary ledger схлопывается).
- CFL force-based + retry/rollback работает (substeps растут, явный RHO_GUARD).
- Гидростатический pressure-slope для наклонной/движущейся гравитации **FAIL**
  (2.01–2.07 vs 0.5) — открытый вопрос: давление DFSPH не выходит на статический
  профиль за отведённое время / формулировка pvec в boundary+pair-sum не совпадает
  с continuum oracle; требует отдельного гейта (калибровка pvec/градиента и/или
  релаксация). Не скрывается; S1 vmax цель также FAIL.
- Свободный патч/капля под g имеет поверхностный дефицит плотности (C3/C4); когезия/
  поверхностное натяжение не входят в модель и не заявляются.
