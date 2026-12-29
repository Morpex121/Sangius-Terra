# AM-NUMERICAL-CORE-NATIVE-1 — итоговый отчёт (RU)

**Вердикт: `PARTIAL` (native source candidate)**
**BUILD=NOT_RUN · TEST_EXECUTION=NOT_RUN · RUNTIME=NOT_RUN · PRODUCTION_ACCEPTANCE=false ·
INDEPENDENT_REVIEW_PENDING**
Все C++/UE/GPU/производительность-показатели: `NOT_RUN` / `NOT_MEASURED`. Статическая проверка
исходников и `git diff --check` — `STATIC_CHECK_ONLY`.

## 1. Preflight / изоляция

- Центральная база: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`
  (HEAD новее `edf378e7`, ancestry проверена: `git merge-base --is-ancestor edf378e7
  codex/central-integration-1` = 0). Master в основном worktree остался `edf378e7`.
- Собственный worktree: `C:/Users/Hasee/Desktop/projekt/Game-NumericalCoreNative`, ветка
  `terralab/am-numerical-core-native-1`, база `7abb51be`. Чужие worktree/ветки не менялись;
  merge/push/stash/reset/checkout чужих веток не выполнялось.
- RD-пакеты читались только `git show`/`ls-tree` на точных SHA (SPF-AM `b9582e2b`,
  Adaptive Precision `7b79c63d`, Vectorized RD-2 `e8ef8494`, AM-SPH candidate/freeze `de40b0c4`,
  SPH-Hydrodynamic RD-2 `53e45606`, AM-ARITHMETIC-RD-1 `c00b302d`). Никакие RD-файлы не
  копировались целиком и не изменялись.
- `FILE_OWNERSHIP.md` закоммичен ДО первой правки исходников (`229a8826`).
- Режим source-only соблюдён: не запускались компилятор/UBT/UHT/Editor/Monolith/GPU/тесты/
  пересборка project files; не менялись `Build.cs`, `.uproject`, `Config`, `Content`, шейдеры.
- `snapshot.ps1` не запускался (он коммитит общее дерево основного репозитория); вместо этого
  сделаны атомарные локальные коммиты в собственном worktree.

## 2. Что реально написано (новые локальные файлы, default OFF)

Все файлы — в `Game/Source/Game/AM/` (новая локальная папка; существующие production-файлы не
трогались). Ни один новый символ не вызывается из production-пути; `WaterSph::FCore` не изменён,
production SPH stepping остаётся OFF.

1. **`AMNumericalCore.h/.cpp` — shared AM numerical utilities.**
   - Политика точности по quantity (`RecommendedPrecision`, `IsLedgerIdentityQuantity`):
     ledger/mass/enthalpy/energy/density/pressure/rune-cost → FP64; active local storage →
     `MixedFp32Fp64Residual` только с residual; presentation → FP32. Глобального typedef switch нет.
   - Field-ядра: scalar FP64 reference и FP32 selected: Add/Mul/Fma/Div/Sqrt/Poly5/Clamp/
     `GuardedRsqrt`; произвольный stride, unaligned, tail N=0/1/7/8/9/16/17; alias отказ до записи;
     non-finite/domain отказ атомарный (без частичной записи); `GuardedRsqrt` даёт IEEE-согласованные
     special values (0→+inf, <0/NaN→NaN, +inf→0); Newton 1 итерация для FP32.
   - CPU detection: CPUID leaf 1/7 + OSXSAVE + XGETBV XCR0 YMM (MSVC `__cpuid`/`_xgetbv`,
     GCC/Clang `__get_cpuid*`/`xgetbv`). AVX2-ядро компилируется только если тулчейн уже
     нацелен на AVX2+FMA (`__AVX2__`/`_M_AVX2` + FMA/MSVC); иначе `ApplyFieldAvx2F32` возвращает
     `SimdUnavailable`, а `ApplyFieldDispatchF32` гарантированно уходит в scalar. В текущей
     сборке модуля `/arch:AVX2` НЕ включён → реально активен только scalar path; это честно
     отражено (`IsAvx2Compiled()==false` в дефолтной конфигурации).
   - Stable reductions: naive/Kahan/Neumaier/pairwise (double, stride), FP32 Neumaier,
     weighted Neumaier, `LedgerAccumulateAdd` (TwoSum residual для double-ledger).
   - `Gradient3DF64` (равномерная 3D-сетка, центральные/односторонние разности, finite checks).
   - Gravity/pair math SI: `CentralFieldAccelF64` (softened central), `CentralFieldAccelF32Selected`
     (FP32 + guarded rsqrt, conservative relative error bound 4e-3), `PairGravityF64` (точная
     антисимметрия через `F_j = -F_i`, один sqrt), `TidalDifferentialAccelF64` (ведущий предел).
   - Adaptive scalar: `FAdaptiveScalar` (FP32 stored + FP64 residual, hysteresis upgrade 0.8×budget,
     critical >100×budget → FP64, downgrade только при residual+err_bound <0.2×budget и hold;
     owner/epoch refuse; plan/commit транзакция, stale revision refuse).
2. **`AMSphHydroCandidate.h/.cpp` — SPH hydrodynamic candidate (SI double, не production).**
   - Ядра: Poly6 W/grad и cubic B-spline W/grad (RD2 corrected, h=dx, support 2h); Tait EOS
     (`B=2000` default как production; опция `bNoTension` явная, RD2 corrected; для тестов
     можно B=45000), dP/dρ, c(ρ), barotropic u(ρ).
   - Density C1 с симметричным pair support `H_ij=max(H_i,H_j)`; pressure force `-m_i m_j
     (P_i/ρ_i²+P_j/ρ_j²) ∇W`, пара считается один раз и применяется симметрично `F_j=-F_i`.
   - Monaghan artificial viscosity (α=0.05 default, ε=0.01) с dissipation power в ledger;
     `LegacyLump` режим явно возвращает `UNSUPPORTED_OPERATION` (не подменяется молча).
   - Boundary: жёсткий box, e=0 ниже wake speed 1 m/s, e=0.2 выше; impulse и число
     safety-коррекций возвращаются в `FStepResult`.
   - Local per-substep CFL (OPT-C1/C2): acoustic/advective/viscous/accel, safety 0.8, post-check
     acoustic ≤1, work budget (`MaxSubsteps`/`MaxPairVisits`) с атомарным отказом
     `CFL_WORK_EXHAUSTED`; C2 policy gate до и после substep.
   - Canonical neighbor search: grid cell=maxSupport, 27 ячеек, пары только I<J, сортировка по
     (Id,Id), детерминированно; при превышении `MaxNeighborsPerParticle` — явный
     `NEIGHBOR_CAPACITY_EXCEEDED` + `bTruncated=true`, список НЕ публикуется (нет silent truncation).
   - Transitions SPLIT/MERGE: явное предложение, проверка результата политикой C2
     (`TRANSITION_REFUSED_MIXED_RESOLUTION`), инварианты массы/импульса/момента относительно
     origin (`<= max(1e-12, 1e-12*scale)`), `DeltaUJ`/`PressureEnergyJumpPa` отчёт, compensation=0,
     `safe_for_automatic_adaptation=false`; отказ атомарен.
   - Reference builders: hydrostatic-consistent column (Tait-согласованный шаг по слоям),
     dam-break block, material front, column L1. Это тестовые ориентиры, не production init.
3. **`AMObserveAdapter.h/.cpp` — observe-only ARS/SAR интерфейс.**
   - SAR telemetry contract v1: read-only CFL/caps/governor/counters DTO, resource vector
     (`MEMORY/MB` synthetic estimate из точных байт; `CPU_TIME/ms` по умолчанию `NOT_MEASURED`
     с null value; synthetic estimate только при явно заданной производительности, confidence<1).
   - SAR proposal validation: schema v1 mismatch → `SCHEMA_MISMATCH`; duplicate proposal_id →
     idempotent no-op; stale epoch → `STALE_EPOCH`; `cfl_override` → `CFL_OVERRIDE_FORBIDDEN`;
     actuator/caps/protected support → `ACTUATOR_FORBIDDEN`; non-MEMORY/MB/hard-limit →
     `UNSUPPORTED_DIMENSION`; level вне governor → `INVALID_INPUT`; actuator не выдаётся никогда.
   - Precision/accuracy/work estimates: `EvaluatePrecisionBudget` (ledger никогда не
     downgrade; превышение бюджета → FP64 fallback с причиной), `EstimateMemory` (exact bytes →
     MiB), `EstimateWork` (bounded pairs = min(potential, N*maxNeighbors/2); время NOT_MEASURED
     без явной throughput), ARS `PartitionArsVisualTestOnly` (detеrmинированный partition +
     явный fallback, `bTestOnly=true`, `bRuntimeActivation=false`).
4. **`AMNumericalCoreTests.cpp` — 13 UE automation tests** (`Game.AM.Numerics.*`, `Game.AM.Sph.*`,
   `Game.AM.Observe.*`) под `WITH_DEV_AUTOMATION_TESTS`, существующий стиль
   `IMPLEMENT_SIMPLE_AUTOMATION_TEST`. Покрывают: tails/unaligned/strided/alias/atomic refusals;
   stable reductions 1e6 cancellation; dispatch/guarded rsqrt specиалы/AVX2 parity-or-fallback;
   gradient/central field/FP32 bound/pair antisymmetry/tidal; adaptive hysteresis/owner/epoch/
   stale commit/ledger policy; Poly6+cubic normalization/gradient FD/EOS derivative/u'/Tait
   hydrostatic; density/force vs независимый long-double oracle + D2 SI unit regression +
   mixed-h atomic refusal; Monaghan dissipation/antisymmetry/separating zero/legacy refusal/
   boundary impulse; canonical grid == brute force/capacity refusal/tails; local CFL ratios/budget/
   determinism/power identity/mass exact; merge/split invariants и отказы; hydrostatic/dam-break
   mass/finite/boundary/L1; SAR/ARS contract.
   **Все тесты NOT_RUN (source-only).**

## 3. Что НЕ сделано / BLOCKED (честно)

- **D1 pressure symmetry correction при разных h/m**: в этой задаче mixed-h поддержка НЕ
  реализована как физика — она по-прежнему атомарно отклоняется политикой SPF C2
  (`MIXED_RESOLUTION_UNSUPPORTED`). Реализован только uniform-patch C1 force (`H_ij=max`).
  Mixed-resolution формулировка остаётся открытым блокером (SPH-B1).
- **D2 «unresolved»**: реализован SI-путь и регрессия против cm^5/1e10-масштабной ошибки, но
  исходный production-дефект D2 в `WaterSphCore.cpp` НЕ исправлялся (production не трогаем).
  Ссылка на реальный RD-отчёт: `SPH-PRESSURE-SI-1` (75/79, BLOCKED) и `SPH-PRESSURE-FORM-1`
  (77/77 scoped); production SPH stepping OFF.
- **AVX2 реально не компилировался** и не измерялся: в `Game.Build.cs` нет `/arch:AVX2`;
  добавление — только предложение шестому агенту (см. `INTEGRATION_HANDOFF.md`). Никаких
  ускорений/замеров p50/p95 не заявляется; benchmark source не писался (нет измерений в
  source-only режиме; `EstimateWork` даёт только bounded work units и NOT_MEASURED время).
- **GPU/Shader/RHI parity**: fixtures/DTO только как observe-контракт; запуск, shader
  permutations, GPU timings — `NOT_RUN`/отсутствуют.
- **SAR v2/v2.1 schema mismatch**: сохранён как blocker (`SAR_SCHEMA_MATCH=false`), schema
  не менялась, actuator не вводился. ARS runtime-интеграция не активирована.
- **147 checks/8 mutants/50 cycles**: это Python evidence SPF-AM-UNIFIED-MATTER-CORE-1
  (`b9582e2b`); в C++ они НЕ перенесены целиком (в этой задаче нет Python-переноса 147
  кейсов; C++ тесты покрывают только перечисленные выше критерии). 50 freeze/thaw cycles
  thermal ledger не реализованы в SPH candidate (SPH не отвечает за thermal/gas; Matter
  Interaction владеет thermal).
- **Hydrostatic/dam-break convergence**: reference builders + L1 helper реализованы; развёрнутый
  convergence sweep (dx=4/2/1 cm, dt ladder, holdout) в C++ тестах не заявляется как PASS и
  не запускался; RD-2 результаты (H PARTIAL: N=8 holdout FAIL; dam L1 16.6% на finest)
  остаются как есть и не переписывались.
- **Legacy lump viscosity** не портирован (явный отказ). **Thermal/gas** вне SPH scope.
- `Game/docs/R&D/*` пакеты не копировались в дерево центральной интеграции; ссылки идут на SHA.

## 4. Проверяемость

- `git diff 7abb51be..HEAD --stat`: только `Game/Source/Game/AM/*` и
  `Game/docs/AM-NUMERICAL-CORE-NATIVE-1/*`; существующие production-файлы не изменены.
- `git diff --check`: чисто.
- `manifest.json`: sha256 + git blob для каждого файла пакета (кроме самого manifest);
  проверка — `git hash-object <path>` и SHA-256; без fallback.
- Будущие команды (не запускались, только когда владелец разрешит сборку/тесты):
  `powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1`;
  затем точные имена `Game.AM.Numerics.*`, `Game.AM.Sph.*`, `Game.AM.Observe.*` через
  `build_ue.ps1 -Tests "..."` (wildcard запрещён; перечислить точно из списка выше).
