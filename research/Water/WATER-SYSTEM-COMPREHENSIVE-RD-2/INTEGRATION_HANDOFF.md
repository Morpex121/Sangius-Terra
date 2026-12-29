# INTEGRATION_HANDOFF — RD-2 (RU)

Статусы: `PRODUCTION_NOT_INTEGRATED`, `REVIEW_PENDING`, `UE_NOT_RUN`,
`GPU_NOT_MEASURED`, C++/HLSL — `NATIVE_SOURCE_UNVERIFIED`.
Baseline: `7abb51be6d543091abc9835c6a63f0f2b225ccae`. RD-1 `40eb6a52` не изменён.

## 1. Решение RD-2: единый путь воды в Adaptive Matter

**Один активный solver: DFSPH (порт SPlisHSPlasH MIT, SHA 043c3730) с boundary
particles и адаптивными подшагами (dt_sub ≤ maxTimeStep 0.005 / CFL 0.5).**
Вокруг него — представления AM (REST-объём, heightfield/coarse для дальних вод) и
единый ledger. Не создавать третий независимый production SPH: текущий
`WaterSph::FCore` остаётся диагностическим/эталонным (production stepping OFF),
`AMSphHydroCandidate` — read-only reference-слой политик/математики, DFSPH-кандидат
(`src/cpp/WaterDfsphCandidate.*`, `src/hlsl/WaterDfsph.hlsl`) — заготовка единого
production-пути (в отдельной ветке до приёмки).

Почему DFSPH (доказано RD-2 CPU):
- S1: core ρ −0.69%, ρ_max 1000.4 (mid 1006.6, +0.66%), 0 проникновений; WCSPH P_min
  −633.7 Па, vmax 0.633 м/с; AM P_min −65.3 Па, vmax 0.148 м/с.
- S3: ρ_max 1062.3 против 1267.5/1213.1, быстрый фронт, 0 escapes.
- S4: KE gain 0.0 против 0.4353 (WCSPH) / 0.2303 (AM, post-CFL FAIL).
- S2/S5: импульс точен (1e-15..1e-18), энергобаланс закрывается W_pressure; но
  S5 показал −70.4% KE из-за pressure-проектора (нужна политика учёта диссипации).
- Открытые слабости DFSPH: свободная поверхность (дефицит 13.9%, vmax 0.137 м/с),
  стоимость итераций (iter_p mean 56 на S1), отсутствие когезии/поверхностного
  натяжения (S2 распад), mixed-resolution не решён, тепло/фазы не подключены.

## 2. Что сохранить / заменить / адаптировать

### Сохранить (без переписывания)
- `WaterSphCore.h::FVolume` (double `MassKg`), `FLedgerEntry` (double Mass/Volume/Enthalpy),
  `WaterSph::FCore` как диагностический эталон (production stepping stays OFF).
- `WakeFromVolume`/`WaterSphCore.cpp:487-549` — решётчатый спавн m=ρ0·dx³, T carry,
  partial remainder cell (консервативный перенос массы).
- `WakeNear`/wake-триггеры и anti-list (`NotifyCamera/Presence/SupportRest/MicroOscillation`).
- `TerraWaterCatalog.h` / `EnvNorm` / `materials.csv:3400` — единый источник свойств
  (RC-08 PARTIALLY_FIXED на baseline). Убрать дублирующий литерал
  `WaterSphCore.h::LatentFusionJPerKg=350016`, читать из каталога.
- `RuneWaterSplashPresenter` — presentation-only, ноль массы в ledger (WATER-3a).
- `AMSphHydroCandidate`/`AMObserveAdapter` — как read-only reference/контракт (SI double,
  canonical pairs, MixedResolutionUnsupported, observe-only ARS/SAR DTO).
- `MatterThermalCore` (ветка `e781300f`) — кандидат enthalpy/phase ledger для SPF
  (default OFF; `WATER_PROFILE_OPEN` требует решения владельца по 273.0/273.15).

### Заменить (по одному компоненту, с пере-базисом тестов)
1. Pressure solver `WaterSphCore.cpp::StepForces` (WCSPH `(Pi+Pj)/(ρiρj)` + Tait) →
   DFSPH (divergence solve + constant-density solve) с адаптивным подшагом
   (SPlisHSPlasH defaults: minIter 2, maxIter 100, maxError 0.01%, maxErrorV 0.1%,
   maxDelay 0.005, CFL 0.5).
2. Границы `ResolveCells` (AABB clamp) → boundary particles (`boundary_box`-подход:
   2 слоя, V_b=h³ на регулярной решётке; C++ `FBoundaryParticle`, HLSL
   `BoundaryPosVol`); hard clamp оставить только как safety, писать impulse в ledger.
3. Neighbor search `WaterSphNeighbors.h::FNeighborGrid` → counting-sort CSR
   (`WaterDfsphCandidate.cpp::BuildNeighbors`, `WaterDfsph.hlsl` cell pass +
   CompactNSearch/cuNSearch pattern).
4. CFL `CflSubstepCount` → адаптивный dt внутри Step (MaxSubstepDt + CFL по v/acoustic),
   отказ при dt≤0 и невалидных параметрах (`Validate`).
5. Merge/Split/Coarsen (`WaterSphCore.cpp:386-484`, `WaterSphCoarsen.cpp`) — для
   активного DFSPH-патча **отключить наивный merge/split**; переходы разрешений
   делать через представления AM (REST↔patch ledger-транзакции) после отдельного гейта
   mixed-resolution (см. ниже).
6. Вязкость `LegacyLump` → Monaghan (α=0.05, ε=0.01) с отдельным ledger диссипации
   (в C++/HLSL кандидате реализовано); `LegacyLump` не подменять молча.
7. Визуал/поверхность: presentation-only; baseline-реконструкция — M3 number-density
   θ=ΣV W_cubic, iso калибровать (SURFACE_METHODS.md), marching cubes/tetrahedra;
   M4 anisotropic — отдельный гейт (FAIL в RD-2).

### Адаптировать из открытых источников (MIT)
- SPlisHSPlasH `043c3730` — DFSPH алгоритм (`TimeStepDFSPH.cpp`), cubic B-spline
  (`SPHKernels.h`), Akinci boundary volume, CFL defaults (`Simulation.cpp:70-73`).
  Код написан заново (clean-room port); уведомление — `LICENSE_NOTICES.md`.
- CompactNSearch/cuNSearch — CSR/counting-sort/prefix-sum паттерн.
- splashsurf — anisotropic density/marching cubes (для будущего surface-гейта).
- fluid-engine-dev / CubbyFlow — эталоны FLIP/APIC/PCISPH, долгосрочно.
- DualSPHysics — только алгоритмы (LGPL-2.1), код не копировать.

## 3. Что именно готово в RD-2 для интеграции

1. `scripts/rd2_lab.py` — SI CPU-лаборатория: точные формулы DFSPH-порта
   (cubic, factor, delta, pressure accel, aij_pj, Jacobi updates, boundary particles,
   Monaghan viscosity) + AM mirror + mixed/surface helpers.
2. `tests/run_rd2_experiments.py` — воспроизводимые S1–S5, M1–M2, SURFACE_methods;
   `python tests/run_rd2_experiments.py`; критерии в `SPEC.md/json`.
3. `src/cpp/WaterDfsphCandidate.h/.cpp` — C++17 кандидат (SI double, CSR grid,
   boundary particles, divergence/constant-density solves, monaghan, ledger KE/
   pressure work/viscous/boundary impulse, Validate, adaptive substepping).
   `NATIVE_SOURCE_UNVERIFIED` (не компилировался).
4. `src/hlsl/WaterDfsph.hlsl` — compute-шейдеры: `CSDensityFactor`, `CSDelta`,
   `CSPressureAccel`, `CSAijPj`, `CSInitDensitySolve`, `CSDivergenceJacobiStep`,
   `CSPressureJacobiStep`, `CSApplyPressureVelocity`, `CSIntegratePositions`,
   `CSMonaghanViscosity`; SoA/double-buffer; `NATIVE_SOURCE_UNVERIFIED`,
   `GPU_NOT_MEASURED`.
5. `RC_RECLASSIFICATION.json`, `MIXED_RESOLUTION.md`, `ENERGY_BALANCE.md`,
   `SURFACE_METHODS.md`, `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json`.

## 4. Передача `CROSS-SYSTEM-COUPLING-NATIVE-1`

Контрактные точки для кросс-системного гейта (что вода ожидает/отдаёт):
- **Единая истина:** ledger-регион (identity, MassKg double, Volume/enthalpy/impulse,
  phase/T); DFSPH-патч — кинематическое представление, не владелец массы; REST/
  heightfield-дескрипторы — представления того же региона.
- **Тепло/фазы:** вход от SPF/MatterThermalCore: `Q_field`/`ΔT`/phase state через
  enthalpy CV (cp_s 2217, cp_l 4217, cp_g 2067, Lf 350016, Lv 2350080; вопрос
  273.0 vs 273.15 открыт). Выход от воды: диссипация вязкости `ViscousDissipatedJ`
  и численная диссипация pressure-проектора (`W_pressure`/ΔKE, S5 −70.4% — политика
  владельца: в тепло или в отчёт потерь). Energy ledger: KE + U_g + U_eos (для
  incompressible U_eos=0) + W_pressure + W_wall + W_visc = канал/остаток.
- **Тела/Chaos:** boundary particles/SDF-сэмплинг тела → давление/импульс на тело
  (`BoundaryImpulseNs` уже считается), двусторонний обмен с Chaos/SMS; вытеснение
  объёма; запрет двойного учёта массы (тело не «добавляет» воду).
- **Поля/руны:** произвольный per-particle acceleration field + potential (снять
  `max(z,0)`), wake-триггеры через существующие Notify*, presentation-only VFX.
- **ARS/SAR:** read-only snapshot (N, rho/theta, iter_p/iter_v, density error,
  vmax, KE, substeps) → ARS выбирает представление (REST/patch/coarse), SAR — бюджет/
  частоту; актуаторы не выдавать из DFSPH-модуля.
- **WMS:** сериализация FVolume+ledger tail+DFSPH checkpoint (позиции/скорости/
  фактор/давление); отдельный гейт (water provider отсутствует).

## 5. Порядок для независимого аудита Qwen

1. Сверить SHA: RD-1 = `40eb6a52` (не тронут), baseline `7abb51be`, ветки
   `72763a86`/`e781300f` (read-only), RD-2 worktree только с новым пакетом.
2. Воспроизвести `python tests/run_rd2_experiments.py` из
   `Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-2`; сверить ключевые числа
   (`raw/rd2_results.json`): S1 core ρ/ρ_max/vmax, S2 R_num/E0, S4 KE gain, M1
   interface accel, SURFACE M3 −5.90%.
3. Проверить формулы DFSPH-порта против `TimeStepDFSPH.cpp` (SPlisHSPlasH SHA
   `043c3730`): factor, delta, aij_pj, sign/scale dt/dt², boundary terms, отсутствие
   double count в C++ `ComputeAijPj`/`ComputePressureAccel` (ordered CSR semantics).
4. Проверить, что критерии `SPEC.md` не менялись после результатов (см. CHANGELOG —
   только implementation details, не criteria).
5. Отметить FAILs: S1 vmax/поверхностная плотность, S2 DFSPH распад, AM R_num>1e-3,
   AM CFL_POST_FAIL S3/S4, M1/M2 mixed, M4 anisotropic; не принимать их за PASS.

## 6. Порядок для центральной интеграции Codex

1. Прочитать `BASELINE_RECONCILIATION.md`, `RC_RECLASSIFICATION.json`,
   `SOLVER_COMPARISON_RD2.md`, `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json`.
2. Дождаться решения владельца по solver-выбору (DFSPH основной, PBF/FLIP резерв) и
   по политике диссипации pressure-проектора (B-RD2-07) и 273.0/273.15 (RC-08).
3. Узкий первый гейт на `master`: убрать дублирующий литерал `LatentFusionJPerKg`
   (читать из `TerraWaterCatalog`), заморозить контракт ledger/identity с
   CROSS-SYSTEM-COUPLING-NATIVE-1.
4. Следующий гейт (отдельная ветка/worktree, UE-слот): скомпилировать и
   валидировать `WaterDfsphCandidate` в изоляции (без подключения к production),
   перенести S1–S5 в UE automation, сравнить с CPU-эталоном (допуск по float/double),
   затем boundary particles + CSR, затем GPU/HLSL (RDG/RHI), замер RTX 3060 Laptop.
5. Mixed-resolution — отдельный гейт после volume/density-map coupling (Bender2019)
   или через представления AM без смешения h в одном патче.
6. Rollback: пакет RD-2 и кандидат изолированы; production-файлы не изменялись;
   при отказе удалить только новый пакет/ветку.
