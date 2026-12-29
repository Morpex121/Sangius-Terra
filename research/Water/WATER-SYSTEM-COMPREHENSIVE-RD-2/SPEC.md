# SPEC — WATER-SYSTEM-COMPREHENSIVE-RD-2 (заморожено до экспериментов)

Дата фиксации: 2026-12-24.
**Baseline (центральная база):** `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(`codex/central-integration-1`).
**Worktree/branch RD-2:** `C:/Users/Hasee/Desktop/projekt/Game-WaterSystemRD2`,
`terralab/water-system-comprehensive-rd-2`.
**RD-1 сохранён без изменений:** `terralab/water-system-comprehensive-rd-1` @ `40eb6a52`,
worktree `C:/Users/Hasee/Desktop/projekt/Game-WaterSystemRD1` (в RD-2 не изменяется).
**Read-only ветки для аудита:**
- `terralab/am-numerical-core-native-1` @ `72763a869ccb2e389324a36182cabd0811cfb9cf`
- `terralab/matter-interaction-native-1` @ `e781300f8fdd00273754effaecbd5ed22f3efcef`

Правило: критерии ниже заморожены ДО запуска `tests/run_rd2_experiments.py`.
Любая правка методики/критериев — только записью в `CHANGELOG.md`; FAIL сохраняются,
критерии не ослабляются под результат.

## 1. Границы

- Разрешено: чтение исходников, CPU-эксперименты Python, написание C++/HLSL как
  исследовательского кандидата, статический анализ, git-коммиты в собственный worktree.
- Запрещено и НЕ выполняется: компиляция C++/HLSL, UE/UBT/Editor/Monolith/cook,
  GPU/RHI runtime, merge/push, активация production runtime, изменение RD-1 и чужих веток.
- Статусы: `SOURCE_VERIFIED`, `CPU_EXPERIMENT_VERIFIED`, `NATIVE_SOURCE_UNVERIFIED`,
  `GPU_NOT_MEASURED`, `UE_NOT_RUN`, `PRODUCTION_NOT_INTEGRATED`, `REVIEW_PENDING`.

## 2. Реестр RC-01…RC-15

Каждый дефект RD-1 классифицируется ровно одним статусом:
`CONFIRMED` (код/дефект присутствует на baseline и не исправлен),
`FIXED_IN_BASELINE` (исправлен на 7abb51be),
`PARTIALLY_FIXED` (исправлена часть механизма/последствий),
`SUPERSEDED` (заменён другим решением/дефектом),
`UNVERIFIED` (недостаточно данных на baseline).
Доказательство — путь/строка baseline и/или CPU-эксперимент RD-2.

## 3. Сравнение решателей на одинаковых физических сценариях

Три реализации:
1. **WaterSphCore** (baseline `Runes/WaterSphCore.cpp`, Poly6, Tait B=2000 Па, γ=7,
   парный закон `(Pi+Pj)/(ρiρj)`, AABB-clamp, CFL на кадр) — CPU-зеркало RD-1 (cm).
2. **AMSphHydroCandidate** (`terralab/am-numerical-core-native-1` @ `72763a86`,
   SI double: Poly6/cubic B-spline, consistent закон `Pi/ρi²+Pj/ρj²`, Monaghan viscosity
   α=0.05 ε=0.01, локальный CFL safety 0.8 + post-check, AABB, mixed resolution refused).
3. **DFSPH** (CPU-порт по SPlisHSPlasH MIT `043c373094728d599f4b3999a043fe6520bae662`,
   `TimeStepDFSPH.cpp`: cubic B-spline h=dx/support 2dx, volume form, boundary particles,
   divergence solve + constant-density solve, Jacobi, критерии сходимости
   maxError=0.01%, maxErrorV=0.1%, minIter 2, maxIter 100).

Одинаковые физические сценарии (SI: метры, кг, с):
- **S1 Гидростатическая колонна**: решётка 4×4×8, dx=0.02 м (128 зёрен), центры
  от (0.02,0.02,0.02) до (0.08,0.08,0.16), стенки x,y∈[0,0.10], z≥0,
  g=−9.81 м/с² по z, dt=1/60 с, 60 шагов (1 с). Для DFSPH — boundary particles
  по стенкам x=0, x=0.10, y=0, y=0.10, z=0 (слой в 2 ряда, шаг dx, V_b=dx³).
  Критерии: (a) установившаяся vmax<0.01 м/с; (b) core-4 плотность в ±5% ρ0;
  (c) P_min≥−1 Па (или для DFSPH max|ρ*−ρ0|/ρ0 ≤1%); (d) отсутствие выхода за стенки.
- **S2 Замкнутый патч 4×4×4**: изотропное сжатие 0.90, радиальное поле скоростей
  (v=(x−c)·2 для сжатия, ·(−2) для расширения), без гравитации/границ/вязкости
  (для WCSPH/AM), 60 шагов, dt ∈ {1, 0.25, 0.0625} мс. Для DFSPH: тот же патч
  (без гравитации/границ, итерации давления) с dt=1/60, 1 мс? — фиксируем
  dt=1/60 (итеративный решатель по природе) + 10 шагов; критерии: сохранение массы
  (≤1e-12 отн.), импульса (≤1e-10), max density error ≤1%, энергетический баланс (S4).
- **S3 Dam-break**: колонна 8×16 см (4×4×8 dx=2см), бак x∈[0,0.40], y∈[0,0.10],
  z∈[0,0.20], dt=1/60, 0.30 с; фронт x_max(t) на 0.1/0.2/0.3 с, max ρ/ρ0.
- **S4 Свободная поверхность в покое**: куб 4×4×4 без гравитации/границ, 60 шагов
  dt=1/60; критерий: прирост KE < 1e-4 Дж (WCSPH/AM) и <1e-6 для DFSPH.
- **S5 Энергетический баланс**: для всех, кто считает EOS (WCSPH, AM), и для DFSPH
  отдельный баланс:
  - E = KE + U_g + U_eos (WCSPH/AM); U_g = −Σ m (g·x) (g-вектор); U_eos = Σ m·u(ρ)
    по формуле AM `SpecificInternalEnergy` (Barotropic Tait).
  - W_wall = ΔKE, вызванное boundary-процедурой (до/после resolve);
  - W_visc = −∫ P_visc dt (Monaghan/legacy); для DFSPH вязкость отдельно;
  - R_num = ΔE − W_wall − W_visc (должно →0 при согласованной модели);
  - дополнительно для DFSPH: W_pressure = ΔKE за шаги pressure-solver (в
    incompressible closed system →0 по построению; residual = compressibility/numerics).
  Критерии: |R_num|/E0 ≤1e-3 (AM consistent), ≤1e-2 (DFSPH/замкнутый), WCSPH current
  фиксируем фактическое значение (ожидается FAIL по RD-1).

## 4. DFSPH (Gate: реализация и валидация)

- Порт формул SPlisHSPlasH (MIT, SHA `043c3730...`): `TimeStepDFSPH.cpp` функции
  `computeDFSPHFactor:1107`, `computeDensityAdv:1192`, `computeDensityChange:1248`,
  `computePressureAccel:1300`, `compute_aij_pj`, `pressureSolve:252`, `divergenceSolve:386`,
  `pressureSolveIteration:544`, `divergenceSolveIteration:621`, defaults из конструктора
  (`minIterations=2,maxIterations=100,maxError=0.01%`, divergence on,
  `maxIterationsV=100,maxErrorV=0.1%`).
- Ядро: cubic B-spline (SPlisHSPlasH `CubicKernel`: support 2h, h=dx).
- Границы: boundary particles (Akinci2012-подобные: плотность rho0·V_b·W,
  pressure/factor/densityAdv terms с V_b, статичная скорость 0).
- Свободная поверхность: естественная (без ghost внутри), плотность по частицам;
  в DFSPH нет Tait-отрицательного давления; разрешение — границы/свободная поверхность
  и устойчивость контролируются итерациями.
- Критерии валидации: S1 hydrostatic (max|ρ*−ρ0|/ρ0≤1%; vmax≤0.01 м/с; нет
  проникновения), S2 mass/momentum, S3 front, S5 energy residual.

## 5. Mixed-resolution (физически корректное взаимодействие, не только split/merge)

- Сценарий **M1**: два блока в одном тапке: fine dx_f=0.01 м (4×4×8) и coarse
  dx_c=0.02 м (2×2×4), начальная плотность/покой, без гравитации (однородное
  состояние), 0.1 с; измеряется паразитное ускорение на стыке, ошибка θ/ρ по
  сторонам, сохранение импульса, сила пары antisymmetry.
- Сценарий **M2**: гидростатическая колонна со стыком fine/coarse (низ fine, верх
  coarse), g=-9.81, 1 с; давление/плотность по глубине vs аналитика, vmax.
- Кандидат взаимодействия: **pair-consistent variable-support volume SPH**:
  h_ij=(h_i+h_j)/2, θ_i=Σ_j V_j W(r_ij,h_ij), давление P_i=ρ0 c²/γ (θ_i^γ−1) или
  барная энергия; сила пары F_ij=−V_i V_j (P_i+P_j) ∇W(r_ij,h_ij) (antisymmetric),
  объём V_i=m_i/ρ0=dx_i³. Сравнение с:
  (a) наивное production `max(h_i,h_j)` (как RC-05/исторический 82.27 м/с²);
  (b) отказ AM политики `MIXED_RESOLUTION_UNSUPPORTED`;
  (c) conservative split/merge (RD-1 D7).
- Критерии: momentum drift ≤1e-10; парная сила antisymmetry ≤1e-12; паразитное
  ускорение на стыке ≤0.1g (≤0.981 м/с²) в M1; ошибка θ ≤5% по сторонам;
  в M2 max|P−P_hydro|/P_hydro ≤25% и vmax≤0.05 м/с; FAIL сохраняется.

## 6. Surface reconstruction (сравнение методов)

Сценарий: сфера из решётки dx=0.02, R=0.10 (≈515 зёрен), плюс динамическая капля
(10 шагов свободного расширения/сжатия без границ). Методы:
- M1 Poly6-density field (support 2dx), marching tetrahedra, iso=0.6·ρ_center;
- M2 cubic B-spline field (h=dx/support 2dx), iso=0.6·ρ_center;
- M3 Shepard-normalized density field: θ_i=Σ_j V_j W / Σ_j V_j W_self? — точнее
  поле ρ_norm(x)=ρ0·Σ_j V_j W(x−x_j) / max(Σ_j V_j W(x−x_j), eps)? Для поверхности
  это нормировка на фоновое значение: iso на 0.5·ρ0; реализуем как
  corrected density θ(x)=Σ_j V_j W(x−x_j) (внутренность θ≈1, поверхность плавно 0..1),
  iso=0.5; marching tetrahedra;
- M4 anisotropic kernel (упрощённый splashsurf-подход): для каждой частицы локальная
  ковариация соседей → анизотропная матрица A_i=(C_i+λI)^{-1/2} (масштаб на границе),
  плотность = Σ_j V_j * det(A_i) * W(|A_i(x−x_j)|, h); iso=0.5; marching tetrahedra.
Критерии сравнения: |V−V_true|/V_true; чувствительность к iso±0.1 (ширина разброса %);
временная стабильность (std(V)/V за 10 кадров); стоимость (с). Победитель — Pareto
(малая ошибка объёма, малая чувствительность, стабильность, стоимость). FAIL сохранять.

## 7. Экспериментальный C++/HLSL кандидат

- `src/cpp/WaterDfsphCandidate.h/.cpp`: полноценная реализация DFSPH (SI double,
  cubic kernel, boundary particles, neighbor CSR/counting sort, divergence & density
  solve, energy/impulse/wall/viscous ledger, валидация, budget guards). Не компилируется
  здесь → `NATIVE_SOURCE_UNVERIFIED`; не linked с UE.
- `src/hlsl/WaterDfsph.hlsl`: compute-шейдеры (density/factor/divergence/density
  solve/pressure accel/integrate) → `NATIVE_SOURCE_UNVERIFIED`, `GPU_NOT_MEASURED`.
- Лицензия: алгоритм по SPlisHSPlasH (MIT); код написан заново (clean-room port
  формул), уведомление об авторстве в `LICENSE_NOTICES.md`.

## 8. Что сохранить / заменить / адаптировать

- Сохранить: `FVolume`/`FLedgerEntry` (double ledger, WATER-2-LEDGER), `WakeFromVolume`
  решётчатый спавн, `Merge`/`Split` как ledger-события (для совместимости), REST/
  hydrostatic концепцию, `TerraWaterCatalog`/`EnvNorm` (единый источник свойств),
  presentation-only VFX контракт, `AMSphHydroCandidate` структуры (SI, policy,
  canonical pairs, local CFL) как reference.
- Заменить: pressure solver (`StepForces` WCSPH → DFSPH), consistent law/границы
  (boundary particles), локальный CFL/итерации, neighbor grid → CSR/counting sort,
  mixed-resolution запрет → pair-consistent coupling (после валидации), surface
  reconstruction → выбранный метод.
- Адаптировать из открытых источников (MIT): SPlisHSPlasH DFSPH (алгоритм),
  CompactNSearch/cuNSearch (CSR/sort), splashsurf (anisotropic density/MC),
  fluid-engine-dev (FLIP/APIC/PCISPH эталоны, долгосрочно), AMSphHydroCandidate
  (в своей ветке, уже MIT-проект) — интеграция как reference-слой.

## 9. Статусы передачи

Результат готовится для `CROSS-SYSTEM-COUPLING-NATIVE-1` (контракт обмена
вода↔поля/тепло/тела), независимого аудита Qwen и центральной интеграции Codex.
