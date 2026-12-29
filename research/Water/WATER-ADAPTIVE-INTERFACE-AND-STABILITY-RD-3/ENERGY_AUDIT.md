# ENERGY_AUDIT — Gate D (RU)

Статус: `CPU_EXPERIMENT_VERIFIED_SCOPED`. Числа — `raw/rd3_results.json:D_energy_audit`.
Критерии заморожены в SPEC.md; FAIL сохранены.

## 1. Независимый oracle (D1, closed 3×3×3, N=27, boundary 316, rho_init=999.97)

D (27×81) построен конечными разностями от `delta(v)` (SPH divergence rate, включая
boundary terms). Идеальная равенственная проекция в mass-weighted norm:
`v_proj = v − M⁻¹Dᵀ(DM⁻¹Dᵀ)⁺Dv` (pinv rcond=1e-10). Односторонняя проекция `Dv≤0`
(dual SLSQP) часто не сходится (`Positive directional derivative for linesearch`) —
её числа помечены как unreliable и не используются как oracle.

| Поле | KE0, Дж | loss_ideal equality, Дж | loss_obs (dt=1/960), Дж | rel_err vs equality | критерий ≤0.01 |
|---|---:|---:|---:|---:|---|
| translation | 1.08e-5 | 3.243e-6 | 1.739e-6 | 0.4637 | FAIL |
| rotation | 2.304e-4 | 0.0 | 0.0 | — | — (DFSPH тоже 0) |
| radial_compressive | 3.456e-4 | 3.456e-4 | 3.524e-6 | 0.9898 | FAIL |
| random_seed1337 | 3.613e-5 | 1.206e-5 | 6.226e-6 | 1.979 | FAIL |
| hydrostatic_rest | 0 | 0 | 0 | — | — |

**Вывод D1:** DFSPH делает не идеальную проекцию, а приближённое пошаговое
удовлетворение `Dv≤0` с допуском `maxErrorPct=0.01%` (η=ρ0·0.01%): при малом dt
изменение плотности за один подшаг мало, останавливается по среднему residual, поэтому
за один шаг снимает только малую часть KE (radial: 1.0% против 100% идеальной
равенственной проекции). Критерий single-step ≤0.01 **FAIL** для всех полей. Это
означает: loss нельзя приписывать одному «идеальному» проектору без учёта tolerance/dt.

## 2. D2 — разбор S5 (−70.41% KE, closed 4×4×4, ω=2 рад/с, 120 подшагов)

| Величина | Значение |
|---|---:|
| KE0 / KE1 | 0.001024 / 0.000302993 Дж |
| observed ΔKE/KE0 (120 подшагов) | **−0.704108** |
| ideal equality projection fraction | **0.050664** (5.07%) |
| ideal unilateral projection fraction | −0.066474 (SLSQP не сошёлся → unreliable) |
| single-step observed ΔKE при dt=1/240 / 1/480 / 1/960 | −1.4919e-4 / −1.4857e-4 / −1.4774e-4 Дж (Δ ~1.0% на 4× изменения dt) |
| single-step ΔKE/KE0 | ≈ −14.57% (в 2.9× больше ideal equality 5.07%) |
| iter_p mean/max | 4.95 / 19 |
| W_pressure vs W_pressure_indep (Σm v_mid·Δv) | разница 6.5e-19 (identity closures; НЕ независимый oracle) |
| angular momentum ledger residual (ΔL + boundary torque) | 2.39e-19 (rel 0.0) |
| критерий R/KE0 ≤1e-2 | PASS (по построению W_pressure=ΔKE) |

**Интерпретация:**
- Только ~5.1% начальной KE несовместимы с `Dv=0` (идеальная равенственная проекция);
  односторонняя оценка не получена (SLSQP FAIL).
- Реальный DFSPH теряет 70.4% за 120 подшагов: первый подшаг −14.6% (2.9× идеала),
  остальные ~55.8 п.п. — многократные pressure/Jacobi-итерации и односторонний
  p≥0-проектор у стенок (в closed-box вращении нормальные к стенкам компоненты
  постоянно гасятся), не физическая вязкость (viscosity=0).
- Зависимость от dt мала (1% на 4×), значит это не главный источник; главный —
  итерационный/односторонний проектор и повторение на каждом подшаге.
- **Нельзя записывать эту потерю автоматически в тепло** (SPEC Gate D): это
  numerical/projection loss; классификация — ниже.

## 3. D5 — контракт учёта потерь (AM/SPF)

Поля ledger (research/C++ `FLedgerR3` + TransferLedger):
- `KineticStartJ`, `KineticEndJ`, `PressureWorkJ` (ΔKE, идентичность),
  `PressureWorkIndepJ` (Σ m v_mid·Δv — тоже идентичность для импульса, но проверяет
  знак/масштаб силы), `WallWorkJ` (Σ m a_bnd·v_bnd·dt; 0 для статичной стенки),
  `XsphDeltaKEJ`, `ViscousDissipatedJ`, `UnresolvedEnergyJ`, `BoundaryImpulseNs`,
  `BoundaryTorqueNm`.
- Классификация: (1) reversible work (давление/гравитация — через potential/KE);
  (2) external work (поля/движущиеся тела — `ExternalWorkJ`/`WallWorkJ`);
  (3) physical viscosity (`ViscousDissipatedJ`, может идти в тепло SPF);
  (4) projection loss ideal (oracle, 5.07% в D2 — не тепло, численный артефакт
  постановки incompressible constraint); (5) numerical residual (разница между
  observed и oracle; 65+ п.п. в D2 — отчет/численная потеря, не тепло по умолчанию);
  (6) unresolved energy при агрегации (TransferLedger, отдельное поле).
- Двойной учёт запрещён: каждое поле имеет одного владельца (AM ledger), SPF получает
  только физическую вязкостную диссипацию и по явному решению владельца — долю
  numerical loss; W_pressure=ΔKE не использовать как «независимое доказательство»
  консервативности.

## 4. Независимая работа давления и импульс

- W_pressure_indep совпадает с ΔKE с точностью 1e-18 в D2 (математическое тождество
  для одного импульса; проверяет реализацию знака/масштаба).
- D2 angular momentum: residual 2.4e-19 с boundary torque; H5 impulse: momentum
  residual с boundary impulse 5.5e-19.
- Критерий RD-2 residual ≤1e-3/1e-2 сохранён (D2 PASS); независимый oracle показывает,
  что «closure» достигается за счёт identity, поэтому в отчёте приведены обе метрики.

## 5. Что осталось открытым

- Уточнить односторонний QP oracle (active-set/OSQP) вместо SLSQP.
- Политика владельца по доле numerical loss в тепло (сейчас `UnresolvedEnergyJ`
  отдельно; S5 70.4% не переводится в тепло).
- Viscous ledger тест с α>0 и boundary work (C7) — scoped; полный энергобаланс
  движущегося поршня не проверялся как замкнутый контур.
