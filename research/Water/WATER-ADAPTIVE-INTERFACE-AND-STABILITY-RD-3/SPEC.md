# SPEC — WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 (заморожено до экспериментов)

Дата фиксации: 2026-12-24.
**Worktree/branch:** `C:/Users/Hasee/Desktop/projekt/Game-WaterAdaptiveRD3`,
`terralab/water-adaptive-interface-and-stability-rd-3`.
**База:** ответвление от точного RD-2 `021b09293a4fc14e98d69517fb16bba51f3cb20c`
(ancestry проверена: `7abb51be…` — предок RD-2, `edf378e7…` — предок `7abb51be`).
**Не изменяются:** RD-1 `40eb6a52593228ed957c2ec7ef0a656255a2a9ab` (worktree
`Game-WaterSystemRD1`), RD-2 `021b09293a4fc14e98d69517fb16bba51f3cb20c` (worktree
`Game-WaterSystemRD2`), read-only ветки:
- AM Numerical Core `72763a869ccb2e389324a36182cabd0811cfb9cf`
- Matter Interaction `e781300f8fdd00273754effaecbd5ed22f3efcef`
- Character Physics `5d6dea12112d840958645c4a3f20b6a023241b51`
- Structural Matter `6f23e8ea053966f849fe56a5455922e5de360998`
- World Simulation `acce73593d514351014e3eaf91b3cd29ee588485`

Правило: критерии ниже заморожены ДО запуска новых RD-3 экспериментов. Критерии RD-2
(S1 vmax≤0.01 м/с, core ±5%, max density ≤1%, S4 KE gain и т.д.) сохраняются без
ослабления. Изменения — только отдельным commit в `CHANGELOG.md` с причиной и
повторным прогоном старого критерия. Все FAIL сохраняются.

## 1. Границы и статусы

Разрешено: чтение исходников, Python CPU-эксперименты, статический анализ, C++/HLSL
research-код, тесты (NOT_RUN). Запрещено: компиляция C++/HLSL, UE/UBT/UHT/Editor/
Monolith/cook, GPU/RHI runtime, merge/push, изменение production, включение SPH.
Статусы: `SOURCE_VERIFIED`, `CPU_EXPERIMENT_VERIFIED_SCOPED`, `NATIVE_SOURCE_UNVERIFIED`,
`BUILD_NOT_RUN`, `GPU_NOT_MEASURED`, `UE_NOT_RUN`, `PRODUCTION_NOT_INTEGRATED`,
`INDEPENDENT_REVIEW_PENDING`.

## 2. Воспроизведение RD-2 (Gate A/J)

- Копия RD-2 runner/labs запускается в `%TEMP%` (RD-2 worktree не изменяется);
  результаты сохраняются `raw/rd2_repro_results.json`, лог — `raw/rd2_repro_log.txt`.
- Сверка с оригиналом `Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-2/raw/rd2_results.json`
  по каноническому JSON без `_seconds`/`cpu_s`/временных полей; совпадение обязательно
  (критерий: canonical digest равен). Расхождения объясняются, не замалчиваются.
- Фиксируются: версия Python, numpy, scipy, ОС/CPU, seed (все эксперименты
  детерминированы; где есть случайность — явный seed), SHA пакета.

## 3. Gate B — новые эксперименты и критерии (baseline + variants)

### C. Устойчивость и свободная поверхность
DFSPH-порт: baseline = RD-2 порт (`rd2_lab.py`: cubic h=dx, boundary particles 2 слоя
V_b=h³, factor/boundary pressure 1.0 literal, divergence + constant-density Jacobi,
no warm start, Monaghan α=0.05, dt_sub=1/240, 4 подшага на кадр 1/60).
Варианты ablation (по одному, затем совместный кандидат):
- V0 baseline;
- V1 boundary mirror pressure factor 2.0 (факторный член и factor c граничными
  градиентами ×2 — симметрия давления на стенке);
- V2 XSPH velocity smoothing ε=0.05 (после pressure solve; диссипация учитывается
  в ledger);
- V3 moving-wall viscous damping (tangential wall damping) — если применимо;
- V4 warm-start (Gate G, не физическое исправление) — вынесен в G.
Сценарии (одинаковое физическое время; оценка по фактическому t):
- C1 колонна 4×4×8 dx=0.02, box 0.10×0.10, g=(0,0,-9.81), t=1.0 с, dt_sub=1/240:
  vmax≤0.01 м/с (исходная цель; FAIL если нет), core ρ в ±5%, interior max|ρ−ρ0|/ρ0,
  surface deficit отдельно (min ρ, доля зёрен с θ<0.95), P/итерации/escapes.
- C1b высоты nz=6 и 12 (4×4), и разрешение dx=0.015 (4×4×8), V0 и лучший вариант.
- C2 closed box 4×4×4 (все стенки, boundary particles): max|ρ−ρ0|/ρ0≤1% (после 1 с),
  vmax; гравитация 0 и -9.81 (viscous).
- C3 free drop sphere (R=0.10, dx=0.02, N≈515) без границ, g=-9.81, t=0.20 с:
  масса/импульс conserved (1e-12/1e-10), finite, KE; note free patch coh.
- C4 free patch 4×4×4 rest density no gravity/bounds 1.0 с: KE gain ≤1e-6 (DFSPH),
  max density >rho0? ≤1%.
- C5 dam-break 0.30 с: front, rho_max, escapes=0.
- C6 inclined vessel: g=(4.0,0,-9.0) (tilted) в AABB 0.10×0.10 с boundary particles,
  t=1.0 с: vmax, core density, pressure gradient vs ρ|g| (ошибка ≤25% или FAIL).
- C7 moving piston: поршень/стенка движется со скоростью 0.05 м/с внутрь; fluid в
  закрытом канале; boundary particles moved (v_b); mass conserved, no penetration,
  finite, pressure work ledger; критерий: fluid mass 0, escapes 0, finite.
- C8 floating body (жёсткое тело в DFSPH): `NOT_RUN` в RD-3 (нет body coupling;
  cross-system coupling pending) — фиксируется явно, не PASS.
Длительный покой: C1 t=1.0 с и 2.0 с (V0/лучший) — vmax на 1 и 2 с (не один кадр).

### D. Энергия и давление
D1 независимый oracle малой матричной проекции в mass-weighted norm:
- patch 3×3×3 (N=27, dx=0.02) в closed box с boundary particles (N_b 2 слоя) или
  free patch (оба: closed box main, free patch diagnostic);
- оператор дивергенции/плотности D (N×3N) строится независимо конечными разностями
  от функции `delta(v)` (SPH divergence rate) по базисным скоростям;
- идеальная проекция: `v_proj = v − M^{-1}D^T (D M^{-1} D^T)^+ D v`
  (pinv rcond=1e-10; M=diag(m)); KE loss_ideal = KE(v)−KE(v_proj);
- DFSPH observed: один шаг pressure solve (divergence + constant-density) при
  dt_sub/2/4 увеличении и tolerance maxError=0.01%/0.001%, maxIter=100/400;
  ΔKE_obs = KE_after−KE_before; сравниваем `|loss_obs−loss_ideal|/loss_ideal ≤1e-2`
  (для полей с loss_ideal>1e-12) и convergence trend; convergence dt/2 dt/4;
- начальные поля: uniform translation (ожидание loss≈0), rigid rotation, radial
  compressive, random (seed=1337), hydrostatic rest (v=0), prescribed boundary work
  (движущаяся стенка / импульс).
D2 декомпозиция S5 −70.41%: ideal projection на closed-box 4×4×4 (N=64) поле
ω=2 рад/с; доля incompatible = loss_ideal/KE0; доля iterative/numerics = остаток
между observed и ideal (если oracle выполним); viscosity=0; time discretization
(dt эффект). Каждый компонент числом.
D3 momentum/angular momentum: с учётом boundary impulse; drift ≤1e-10 (linear),
угловой леджер с граничным моментом; без границы — 1e-10.
D4 независимая работа давления: W_pressure_indep = Σ_substep Σ_i m_i v_mid·Δv_i
(импульс-сила × средняя скорость), совпадение с ΔKE ≤1e-12; W_wall = impulse·v_wall
(для статичной стенки 0; для движущейся — ненулевая).
D5 контракт numerical loss: не переводить автоматически в тепло; классификация:
reversible work, external work, physical viscosity, projection loss (ideal),
numerical residual, unresolved; double-count forbidden; предложить поля ledger.

### E. Mixed resolution
M1 uniform interface (fine 4×4×8 dx=0.01 + coarse 2×2×4 dx=0.02):
- V0 naive production max-h (Poly6);
- V1 symmetric h_ij (RD-2);
- V2 graded transition layer: одномерно-градиентная решётка по x (dx слоёв
  0.01→0.0125→0.016→0.02, V=h³, cubic pair h_ij) — проверка θ и интерфейсного
  ускорения;
- V3 separate homogeneous patches + transfer ledger (Gate F) — интерфейс через
  события, не SPH-сила.
Метрики: interface max accel (абсолютно, м/с²), θ/ρ ошибка fine/coarse/interior,
antisymmetry, momentum drift; критерий (сохраняется RD-2): accel ≤0.981 м/с² и
θ err ≤5% (FAIL если нет). M2 mixed hydrostatic column (fine низ + coarse верх) для
V1 и V2 (если реализован): vmax≤0.05, pressure rel error ≤25%; FAIL сохраняется.
M3 moving/shear interface: тангенциальный скачок скорости 0.02 м/с между fine/coarse
для V1/V2: максимум интерфейсного ускорения/отражение; без порога — отчёт.
M4 repeated split/merge ledger: консервация mass/momentum/angular momentum/enthalpy/
species/phase/volume; unresolved KE и потеря градиентов явно в ledger.

### F. DFSPH / REST / shallow water — adaptive interface
- `WaterTransferLedger` (Python prototype + C++ candidate):
  поля: regionId, owner (REST/DFSPH_PATCH/SHALLOW/RIGID_ICE), massKg, momentumVec,
  angularMomentumVec, enthalpyJ, species map, phase, volumeM3, externalWorkJ,
  unresolvedEnergyJ, stableId, generation, epoch, eventId;
  операции snapshot→plan→validate→commit/rollback; dedup eventId, stale epoch reject,
  deterministic order (regionId,eventId), atomic transfer, conservation checks.
  Сценарии: REST↔DFSPH patch (mass/enthalpy/species), repeated cycles, duplicate/stale,
  injected invalid (negative mass/NaN/frozen mismatch) rollback, interface flux
  (pressure-driven transfer) conservation, hydrostatic balance in REST, wet/dry
  transition, moving boundary, save/load DTO roundtrip (not production provider).
  Критерии: mass rel/abs ≤1e-12, momentum ≤1e-10, enthalpy ≤1e-9 (double), species 0,
  volume ≤1e-9 rel, dedup no-op, stale/rollback atomic (state hash unchanged),
  deterministic order (digest equal).
- Applicability oracle shallow water: применим только если depth/horizontalScale ≤0.1,
  |g|>0, доминирующая компонента g вдоль нормали бассейна (>cos 30°), нет
  перевёрнутой/нулевой g; иначе `NOT_APPLICABLE` + fallback DFSPH/REST + backlog.
  Тесты: positive shallow basin; zero-g; inverted; shear/3D; deep basin; arbitrary g.
- REST activation: события (field gradient, boundary change, impulse, body motion,
  temperature/phase) — не расстояние до игрока; budgeted continuation: работа токенами,
  backlog/staleness/fairness, нет потери времени/массы; тест.

### G. Ускорение (CPU proxy; GPU/UE NOT_MEASURED)
G1/G2 neighbor:
- датасеты: dense 4×4×4/6×6×6/8×8×8 (N=64/216/512); thin layer 10×10×1 (N=100);
  dam-break block; sparse droplets (8 кластеров); mixed radii (2/8 cm); moving (10 шагов).
- алгоритмы: brute-force oracle; sorted uniform grid + compact CSR (counting sort);
  spatial hash; Verlet skin reuse (rebuild когда max displacement > skin/2), skin=0.5h;
  Morton ordering (sort by Morton code of cell) — optional; bounded capacity explicit
  refusal (no silent truncation).
- критерии: 100% pair completeness vs oracle, 0 duplicates; overflow → explicit
  refusal; rebuild counts (Verlet ≤ naive), pair visits/work counts; p50/p95 wall
  proxy (warm-up, 5 repeats, single thread).
G3 solver:
- cold baseline RD-2 vs warm-start (SPlisHSPlasH formula: if densityAdv>1:
  p=0.5*min(p_prev,0.00025)/dt² else 0; end multiply dt²) vs early-convergence
  (already) vs active residual set (skip update when residual=0; snapshot semantics);
- критерии: iterations and work counts reduced; physical metrics (density error,
  vmax S1, momentum, KE) within 1% relative or ≤1e-6 absolute of cold; tolerance NOT
  weakened (same MaxError/MaxErrorV); worst-case max iterations bounded.
G6 adaptivity: active chunks + halo, budgeted continuation, work tokens, backlog/
staleness/fairness; conservation mass/energy; no lost time (remainder carried).
G7 surface: number-density θ baseline; sparse active tiles (tile grid, only tiles within
support of particles evaluated) vs full grid: identical volume (≤1e-9 rel), work (#points)
reduced; dirty update/narrow band optional; temporal stability reuse RD-2.
G8 Pareto accuracy/work/memory: tables, analytic work/memory at N=4k..1M, boundary of
budgets; future UE/GPU benchmark table NOT_MEASURED.

### H. Произвольные ускорения
- H1 свободное падение: constant arbitrary g (down/side/diag/micro/zero) without
  boundaries; analytic v(t)=v0+g·t, COM error ≤1e-9 относительной; DFSPH p=0/KE unchanged.
- H2 наклонная гидростатика: g=(4,0,-9), closed box boundary particles; pressure
  gradient vs ρ|g| вдоль g; vmax; FAIL если не сходится.
- H3 пространственно-неоднородное поле g(x)=g0+α·(x−c): per-particle acceleration;
  free particles exact acceleration at t=0 (≤1e-9), force-based CFL растёт с Amax;
  post-check/rollback.
- H4 временно меняющееся поле g(t): free fall analytic v(t)=v0+∫g dt ≤1e-9.
- H5 локальный импульс: subset velocity impulse; ΔP = m·Δv (≤1e-12), ΔKE =
  impulse work; wake/ledger события не дублируются.
- H6 движущийся сосуд/ускоряющийся: boundary particles with velocity v_b(t)=a_box*t;
  hydrostatic in accelerating frame: effective gravity g_eff=g−a_box; давление/
  наклон поверхности или vmax; masked as FAIL if not converged.
- H7 CFL при резком росте ускорения: force-based dt limit sqrt(0.25*h/Amax), substeps
  увеличиваются, post-check, retry с halved dt; no NaN.
- H8 negative controls: NaN/Inf field, dt<=0, r=0, m<=0, invalid h, overflow, nonfinite
  field, stale events — explicit reject; error classes.

## 4. Gate I — C++/HLSL R3 кандидат

- Развитие `WaterDfsphCandidate` → RD-3 `src/cpp/WaterDfsphR3.{h,cpp}`:
  switches/variants (boundary factor, XSPH, warm-start, acceleration field, moving
  boundary velocity, budget), deterministic CSR/Verlet neighbor candidate, independent
  energy ledger, transfer ledger, validation/mutation guards, tests (NOT_RUN).
- `src/hlsl/WaterDfsphR3.hlsl`: cell hash/count/scatter CSR, density/factor, warmstart,
  delta, pressure accel/aij, Jacobi with block reduction/early stop schedule, integrate,
  boundary/moving, surface theta tiles; static bounds/barrier notes.
- Всё `NATIVE_SOURCE_UNVERIFIED`, `BUILD_NOT_RUN`, `GPU_NOT_MEASURED`; production не
  трогается. `PORT_MATRIX.json` фиксирует перенесённое и gaps.

## 5. Gate J — воспроизводимость и мутации

- Единый `tests/run_rd3_experiments.py` с выбором групп, seed, raw outputs, canonical
  digest (timing excluded), per-gate PASS/FAIL/BLOCKED/NOT_RUN, exit status ≠ proof.
- Реальные мутации кода (monkeypatch): disable boundary, flip pressure sign, break
  pair symmetry, skip neighbor rebuild, lose transfer mass, duplicate event, loosen
  convergence, unit conversion 100×, remove nonfinite guard. Для каждой — ожидаемый
  oracle failure; если мутация не поймана → FAIL.
- raw SHA256/git blob, JSON parse, git diff --check, clean worktree; Qwen review PENDING.

## 6. Deliverables

`REPORT.md` (RU), `SPEC.md/json`, `CHANGELOG.md`, `SOURCE_MAP.md`, `LICENSE_NOTICES.md`,
`BASELINE_REPRODUCTION.md`, `STABILITY_ABLATION.md`, `ENERGY_AUDIT.md`,
`MIXED_RESOLUTION.md`, `ADAPTIVE_INTERFACE_CONTRACT.md`, `PERFORMANCE_REPORT.md`,
`GPU_EXECUTION_PLAN.md`, `MEMORY_BUDGET.json`, `ACCELERATION_FIELDS.md`,
`PORT_MATRIX.json`, `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json`,
`INTEGRATION_HANDOFF.md`, `manifest.json`, `scripts/`, `tests/`, `raw/`, `src/cpp/`,
`src/hlsl/`.
