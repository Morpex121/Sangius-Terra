# ENERGY_BALANCE — энергия поля, работа источника, Joule heat, работа, потери

Правила: поле и вещество владеют энергией раздельно; при передаче в SPF/термо не учитывать дважды;
источник рун — внешний источник с ledger; диссипация и residual указываются явно.

## 1. Раздельные каналы

| Канал | Обозначение | Формула | Где проверено |
|---|---|---|---|
| Работа/энергия внешнего источника тока | W_src | ∫ V I dt или ∫ emf I dt | E03d, E04, E07a, E08, E14 |
| Магнитная энергия поля (lumped/inductor) | W_mag | 0.5 L I^2 | E03, E07a, E08 (W_field=0.5 L(x) I^2) |
| Электрическая/электростатическая энергия | W_e (не моделировалась как конденсаторное поле) | 0.5 C V^2 (lumped) | E03 RC |
| Joule heat | Q_J | I^2 R t = G dV^2 t | E03, E04, E07, E08, E13, E14 |
| Заряд/ёмкость (thermal enthalpy) | ΔH = m Δh | cp ΔT + L_f Δf | E04c, E14 |
| Механическая работа/энергия | W_mech | 0.5 m v^2 + elastic 0.5 sigma^2/E V | E08, E14 |
| Потери/излучение/граничный поток | Q_loss | граничный поток (E13) или R heat | E13e, E14 loss=0 |
| Residual | r | |ledger_in - ledger_out| / scale | все, raw JSON |

## 2. Измеренные residual (raw/experiment_results.json)

- E03 RC: source work vs resistor heat + 0.5 C Vc^2, relative residual <=1e-2 (BE/trap discrete check);
  dt convergence second-order for trapezoidal variant; BE first-order diagnostic recorded.
- E04a constant rod: rel energy <=1e-12; dT abs <=1e-10 K; units W*dt=J checked.
- E04c phase plateau: abs fraction err <=1e-9; enthalpy rel <=1e-12; rollback on invalid deposit leaves
  state hash identical; duplicate event -> DUPLICATE state unchanged.
- E07a Faraday RL: source work = R heat + 0.5 L I^2 rel <=1e-2; Lenz sign verified by oracle mismatch
  when emf sign flipped (M02 killed).
- E08 electromechanical: V I dt = R I^2 dt + d(0.5 L I^2) + d(0.5 m v^2), rel residual <=2e-2 in model
  run; closed cycle no free work: extra electrical work >= 0 and net mechanical work over cycle ~0.
  Note: in the transient run most energy is dissipated/field because mechanical coupling is small; the
  identity closes to 2e-2 tolerance (floating RK4 integration + small mechanical term). Closed-cycle
  test gives the stronger no-free-work proof.
- E09 diffusion: mass drift <=1e-12; Nernst-Planck flux analytic rel <=1e-3 (SG), stoichiometry <=1e-12.
- E10 breakdown (GAMEPLAY_ABSTRACT): reservoir energy + heat = initial within 1e-9; deterministic seed.
- E11 low-Rm Hartmann: pressure work = viscous dissipation + Joule dissipation rel <=1e-4.
- E12 FDTD: CN discrete energy drifts 1e-14 (exact discrete energy); Mur reflection energy 5.8e-5.
- E13 adaptive FEM: energy ledger residual ~3e-15 (fixed), ~3e-16 (moving), capped run <=1e-9; remesh
  projection energy error ~7e-15; circuit energy rel 1.7e-16.
- E14 coupled rune->sample->heat->phase->mechanical: source = thermal enthalpy (incl. latent) +
  elastic energy + loss; rel residual ~4e-12 (<=1e-6); deterministic replay/save-load equal; stale/
  duplicate rejected with unchanged state.

## 3. Что НЕ доказано / открыто

- Не моделировалась полная энергия поля E·D/2 + B·H/2 в 3D; только lumped (0.5 L I^2, 0.5 C V^2) и
  локальные 1D/2D patch ledger.
- В production `EMNetworkSubsystem` источник InjectCurrent не имеет собственного ledger, а ground
  узлы — бесконечные стоки (RC-03); `ArcHeat` даёт тепловые «скачки» K не через энергию (RC-06).
- Производственные float/double расхождения thermal и catalog не закрыты; данный пакет не меняет
  production thermal код.
- Радиационные потери/излучение не моделировались (кроме явного ignored канала); никаких FPS/GPU
  обещаний.
