# METHOD-COMPARISON.md — RD-2: что подтверждено/опровергнуто измерениями

Продолжение `../STRUCTURAL-MATTER-RD-1/METHOD-COMPARISON.md` (обзор семейств, формулы,
источники). Здесь — только то, что RD-2 реально измерил CPU-прототипами; победитель по
одному тесту не объявляется. SI, 2D толщина 1 м; UE/GPU/RHI NOT_RUN.

## 1. Сравнение подходов к разрушению (Gate B)

| Подход | Что сделано | Измерено (S_STRUCT, G_c=300 кДж/м²) | Вердикт в scope |
|---|---|---|---|
| PD bond-based, s_c калиброван по G_c (V2 формула, orientation-averaged) + volume/stiffness correction + traction BC | 3 разрешения R (dx .04/.025/.02, δ=3dx), серии H (δ=.10), T (dt×2/÷2), S (размер), O (поворот 30°, mixed notch), uncorrected, displacement-control | R G_f=660.6/539.5/485.8 (spread 31.1%, mean +87%); H=572.6/698.4/1372.9; T=542.8/539.5/537.6 (~1%); S=545.1; uncorrected=1230.4/842.5; rot30=363.1; mixed=407.0 | **FAIL цели ≤10% и ±10% к 300**: одна калибровка энергии не даёт объективности; dt/размер малы, доминируют δ/dx (число соседей/зона дробления), ветвление трещины и surface correction |
| FEM crack-band damage (Bazant 1983 regularization `ε_c=2G_c/(σ0 h)`), σ0=550 МПа, нулевая щель дублированием узлов, affine control | h=.05/.03/.02, diag `/` и `\`, mixed notch, bending attempt | F_primary G_f=461.0/496.2/524.2 (spread 12.8%, mean +65%); diag `\` =496.2 (совпал с `/`); mixed=422.8; peak stress 214/202/190 МПа; drift_rel ~1e-3 | **FAIL цели**: h-зависимость остаётся; regularized damage энергетически близок по порядку, но не инвариантен (peak и G_f дрейфуют с h); V3 σ0=200 МПа давала диффузное повреждение (process zone 0.225 мм ≪ h) |
| State-based PD (linear, 2D plane stress) | Линейный статический решатель (энергия K2θ²/2+μ dev:dev), stress-поля без разрушения | E_eff/E=0.985 (no-hole), Kirchhoff/Kirsch hoop ratios 1.50/−0.23 (как у baseline/corr); разрушение в state-based не реализовано | **Partial**: даёт консистентное линейное поле без surface stiffness loss (0.985 vs baseline 0.946), но закон разрушения state-based не проверен → для Gate B не заявляется |
| Cohesive/regularized damage vs PD | Сравнение одинаковой цели G_c, одинаковой геометрии/нагрузки | PD mean 562 vs FEM 494 кДж/м² при 300 цели; PD drift_rel ~1e-8, FEM ~1e-3 | Ни один не прошёл ≤10%; PD энергетически чище по ledger, но имеет lattice/horizon-зависимость; FEM лучше по spread (12.8 vs 31.1%), хуже по ledger |

**Источники новых методов:** Z.P. Bažant, B.H. Oh, "Crack band theory for fracture of
concrete", *Mater. Struct.* 16 (1983) 155–177; Q. Le, F. Bobaru, "Surface corrections for
peridynamic models in elasticity and fracture", *Comput. Mech.* 61 (2018) 499–518; S.A.
Silling et al. 2007 (state-based), Gerstle et al. 2007, Ha & Bobaru 2010 (см. RD-1).
Выводы — только из измерений RD-2; литературные свойства state-based/cohesive не
экстраполируются на непроверенные режимы.

## 2. FEM locking (Gate C)

| Формулировка | Thin L/h=20 (nx 2/4/8) | Thick L/h=5 | ν=0.4999 | Zero modes | Patch |
|---|---|---|---|---|---|
| Linear tet V1 | 0.965/0.885/0.718 vs EB | — | — | — | — |
| C3D10 full (nx×1×1) | 0.155/0.074/**0.036** PASS | 0.134/0.071/**0.045** PASS | 0.244 (locking) | 6 | 1e-16 |
| C3D10-SRI + c_stab=0.05μ (nx×2×2) | 0.036/0.022/0.040 (не монотонно; finest ≤5%) | 0.009/0.027/0.033 (не монотонно) | **0.010** PASS | 6 (без стабилизации 7) | 1e-16 |
| Timoshenko beam FE | member-level oracle | | | | |

- Подтверждено: C3D10 снимает shear/bending locking (монотонно 15.5%→3.6% на thin, 13.4%→4.5%
  на thick); SRI mean-dilatation снимает volumetric locking (1.0% vs 24.4% full на ν=.4999),
  но на сжимаемом изгибе требует ≥2 элементов по толщине (1×1 даёт 38–49% слишком мягко) и
  не монотонен по нашим трём сеткам → строгий критерий C3 = FAIL (честно), при этом
  near-incompressible PASS.
- Beam FE не выдаётся за точность 3D: он используется только как member-level reference.

## 3. PD surface effects / rock (Gate D)

- Baseline bond-based на однородной деформации: σxx/(Eε)=0.946 (free top/bottom, dx=.025);
  volume correction → 1.002; state-based → 0.985; ghost-static → 1.139 (free surface
  переоценка), affine patch ghost=1.0.
- Kirsch (W/2a=4, усреднение по кольцу r∈[a, a+2.5dx]): top/no-hole mean 1.47–1.79,
  side −0.25…+0.13 при infinite-plate 3/−1 — конечная ширина и усреднение по радиусу
  объясняют разницу; метод не выдаётся за точный Kirsch-оракул; no-hole контроль и
  affine patch показывают, что коррекция улучшает однородность.
- Разрушение с полостью: baseline — первые 5 разрывов на границах (x≈.012/.475/.488,
  y≈0/.498), 1407 разрывов; volume correction — первые 5 в 0.007–0.017 м от контура
  (≤1.5dx), 872 разрыва → PASS критерия локализации; контроль без отверстия — 0 разрывов;
  альтернативный initial-velocity запуск дал численный разгон (broken=0, drift_rel
  огромный) — не засчитан как PASS; ghost dynamics BLOCKED (реализован только static).
- Вывод: surface/volume correction — практичный минимальный фикс boundary-dominant
  разрушения в bond-based PD; ghost/state-based требуют отдельных динамических/законов
  разрушения; ни один не объявляется универсальным.

## 4. Гибрид и адаптация (Gate E)

- 1D FEM(linear h_f=.04) ↔ 1D PD chain (h_p=.02) с общим интерфейсным узлом (масса
  `0.5ρAh_f+0.5ρAh_p`, один раз): статика точна (энергия rel 1e-16, u_int=δ/2, масса
  rel 1e-16), unload/reload без остатка; волновой импульс: T_hybrid=0.984 vs fine-PD
  0.998 (ΔT 0.014≤0.05), R=0.016≤0.05, energy drift 5.2e-6, momentum Δp~3e-17.
- Трещина через интерфейс — BLOCKED (нет damage в FEM-части 1D hybrid; нужен 2D hybrid).
- ADAPT-G: auto-refine при остаточной прочности даёт тот же результат, что fine (нагрузка
  650 Н, E0037, 1.875 м), 50 циклов инвариантны (≤1e-12, энтальпия ≤1e-10), no-healing
  подтверждён; microstate ошибка равна объявленному bound (не ноль).
- M7 двойная масса интерфейса ловится mass oracle; M11 несимметричная сила ловится
  momentum oracle; M9 damage reset ловится.

## 5. Фазовая граница (Gate F)

- Синтетический S_PHASE (не MaterialId): lumped enthalpy, плато Tm=1000 K, Lf=200 кДж/кг,
  m=2 кг, mv=6 кг·м/с. Нагрев 900→1100 K: Q=760 000 Дж, enthalpy error 0, plateau ok,
  f=0.3 точно; 50 циклов: ошибка 0.0 Дж, 0 нарушений плато; M10 (L_f=0) ловится
  (потеря 400 000 Дж). Интеграция с AM/SPH/каноном воды — BLOCKED (нет контракта;
  PROPERTY_SOURCE_SPLIT).

## 6. Сводка пригодности в измеренном scope

- **FEM-F (tet/quad)** — точен для гладкой линейной упругости/термоупругости/J2; для
  изгиба нужны quadratic/beam; near-incompressible — только SRI/B-bar с достаточной
  сеткой; континуальное разрушение требует cohesive/phase-field (crack-band не объективен
  на грубых сетках).
- **PD bond-based** — естественно даёт необратимое разрушение и анизотропию, энерголеджер
  чистый; но не объективен по G_f без horizon/energy-correction; surface correction
  необходима для задач с границами; state-based — перспективный кандидат для снятия
  ограничений, но требует закона разрушения и отдельного гейта.
- **Гибрид/адаптация/фаза** — минимальные работающие двусторонние прототипы возможны и
  проверяемы на инварианты; production-интеграция не заявляется.
