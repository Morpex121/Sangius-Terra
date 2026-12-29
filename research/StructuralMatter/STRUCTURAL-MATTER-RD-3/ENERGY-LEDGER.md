# ENERGY-LEDGER.md — RD-3

## 1. Конвенция

- SI, 2D толщина 1 м. `W_ext = ΔK + ΔE_el + E_frac + E_contact + drift` (для quasi-static
  PF/SB: K=0; для динамического обрушения включена гравитационная PE).
- `E_frac/Ediss` — физическая необратимая диссипация (разрушение/пластичность, для контакта
  отдельный `E_contact`); `drift` — численная ошибка интегратора/staggered, не смешивается
  с физикой.
- Площадь трещины: `A_plane = ligament × thickness` (одна плоскость раздела; `G_c=2γ_s`
  уже учитывает две поверхности). `G_f_nominal = E_frac_new/A_plane`;
  `A_actual` (ветвление, две поверхности) оценивается отдельно (`damage_geometry`),
  не подменяет nominal.
- Надрез: в RD-3 PF-FEM/SB-PD начальный `d=1` профиль инициализируется при H=0 до
  расчёта `E_frac0`; `E_frac_new = E_frac_final − E_frac0` (иначе начальная энергия
  линии d=1 при измельчении даёт ложный «отрицательный» G_f — обнаружено в exploratory
  и исправлено).
- Внешняя работа: трапеция реакций захватов × перемещения захватов
  (`W_ext += Σ 0.5(R_prev+R_new)·Δu_grip`); в RD-2 PD — работа тяги/актуатора с учётом
  KE предписанной массы; в RD-3 collapse — гравитационная PE и контактные импульсы.

## 2. Наблюдаемые ledger-показатели

| Модель / серия | drift_rel | Комментарий |
|---|---|---|
| RD-2 PD traction R (проверено в RD-3) | 7.6e-8, 4.9e-8, 4.1e-8 | чисто; воспроизведено |
| RD-2 FEM damage h=.05/.03/.02 | 1.62e-3, 1.13e-3, 9.82e-4 | lumped mass+Verlet+history damage; не 1e-5 |
| RD-3 PF-FEM primary h=.03/.02/.015 | -3.8%, -0.4%, +1.4% | staggered snap-шаги не сходятся; часть E_frac/elastic несоответствия; честно FAIL |
| RD-3 PF-FEM mixed | -5.6% | converged False |
| RD-3 PF-FEM cavity/no-hole | -0.1% / 0.0% | converged True |
| RD-3 SB-PD primary dx=.04/.03/.025 | -0.2%, -0.4%, -0.5% | хорошая замкнутость; но диффузное повреждение |
| RD-3 hybrid core (RD-2 check) | 5.2e-6 (hybrid), 2.4e-6 (fine oracle) | momentum Δp~3e-17 |
| RD-3 phase enthalpy | enthalpy error 0.0 J, 50 cycles error 0.0 J | латент 400 000 Дж |
| RD-3 collapse negative control | ~0 (1e-9…0) | стабильная конструкция |
| RD-3 collapse dt=1e-4 / 5e-5 | -0.87% / -0.28% | контактный clamp/шаг; K diff 58% — PARTIAL |

## 3. Что именно учтено/не учтено

- PF-FEM: `E_el = 0.5 uᵀKu` с деградированной K (g(d_centroid)=(1-d)²);
  `E_frac = Σ Gc/(2ℓ)(d_c²+ℓ²|∇d|²) A_e`; `W_ext` — grip reactions; `drift` включает
  ошибку staggered (несошедшиеся шаги), поэтому на primary он до 3.8% — это численная, а
  не физическая диссипация; в выводе Gate B не скрывается.
- SB-PD: `E_el=Σ V_i g_i W_i^0`; `E_frac=Σ V_i Gc/(2ℓ)d_i² + Σ_{i<j} c_ij(d_j-d_i)²`;
  `W_ext` — grip external force (-F_int) trapezoid. Drift мал, но физическая модель даёт
  диффузное повреждение (не вопрос ledger).
- Collapse: `E0=PE0` (gravity PE=Σ m g y); `E_contact=KE_loss−ΔU_clamp−ΔPE_clamp`
  (учтено изменение упругой и гравитационной энергии при коррекции проникновения);
  `E_frac` — упругая энергия разорванных связей (break в начале шага, до half-kick);
  фиксированные опоры работы не совершают; реакции опор: среднее по хвосту истории,
  мгновенные значения осциллируют из-за упругих колебаний (negative control: среднее
  ~6752 Н против веса 6340 Н, +6.5% — колебательная составляющая; max_drop 2.5e-5 м).
- Мутация M15 (потеря/двойной учёт интерфейсной энергии) ловится oracle `energия_drift_rel`;
  M17 (несимметричная сила) ловится momentum oracle (Δp=1.2e-7).
- AM/SPH/water phase ledger, WMS/ARS/SAR — BLOCKED/not integrated (см. CONTRACT-DELTA);
  никаких двойных энергопутей не заявляется.
