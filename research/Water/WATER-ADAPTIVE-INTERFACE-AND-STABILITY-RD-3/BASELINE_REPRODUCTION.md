# BASELINE_REPRODUCTION — RD-3 (Gate A/J)

Статус: `CPU_EXPERIMENT_VERIFIED_SCOPED`.

## 1. Preflight / SHA / ancestry

- RD-3 worktree: `C:/Users/Hasee/Desktop/projekt/Game-WaterAdaptiveRD3`,
  branch `terralab/water-adaptive-interface-and-stability-rd-3`,
  HEAD базы `021b09293a4fc14e98d69517fb16bba51f3cb20c` (RD-2).
- Проверено: `git merge-base --is-ancestor 7abb51be… 021b0929…` = 0 (RD-2 содержит
  центральную базу `7abb51be6d543091abc9835c6a63f0f2b225ccae` как предка);
  `git merge-base --is-ancestor edf378e7… 7abb51be…` = 0.
- RD-1 `terralab/water-system-comprehensive-rd-1` @
  `40eb6a52593228ed957c2ec7ef0a656255a2a9ab` и RD-2
  `terralab/water-system-comprehensive-rd-2` @
  `021b09293a4fc14e98d69517fb16bba51f3cb20c` не изменялись.
- Read-only ветки (HEAD проверены):
  AM Numerical Core `72763a869ccb2e389324a36182cabd0811cfb9cf`;
  Matter Interaction `e781300f8fdd00273754effaecbd5ed22f3efcef`;
  Character Physics `5d6dea12112d840958645c4a3f20b6a023241b51`;
  Structural Matter `6f23e8ea053966f849fe56a5455922e5de360998`;
  World Simulation `acce73593d514351014e3eaf91b3cd29ee588485`.

## 2. Воспроизведение RD-2

`tests/run_rd3_experiments.py REPRO` копирует RD-2 scripts/tests в `%TEMP%` (RD-2
worktree не трогается), запускает `tests/run_rd2_experiments.py`, сохраняет
`raw/rd2_repro_results.json`, `raw/rd2_repro_log.txt`. Сверка canonical JSON без
timing-полей:

- original_digest = `5e33ad3227dfd1dc2ad45ca1b165fa6ce76ef72cfb5ad3a781a28dd31ebf5c72`
- reproduced_digest = `5e33ad3227dfd1dc2ad45ca1b165fa6ce76ef72cfb5ad3a781a28dd31ebf5c72`
- digests_equal = **true**, different_top_level_keys = `[]`, returncode 0, wall 31.3s
  (Python 3.14, numpy/scipy — `raw/environment.json`).

## 3. Проверка CPU-зеркал против C++/HLSL (findings)

| Место | Проверка | Результат |
|---|---|---|
| kernel support | cubic B-spline: SPlisHSPlasH `Simulation.cpp:295` supportRadius=4r, `SPHKernels.h:31` h=0.5*support → h=2r; `FluidModel.cpp:242-253` V=diam³=h³ | lab `rd2_lab.cubic_w/grad` h=dx (support 2dx), V=dx³ — совпадает |
| Poly6 RD-1/RD-2 WCSPH mirror | поддержка 2r, градиент с T<0 (points toward neighbor), сила пары проверена против SI (RD-1 D0 1.5e-16) | совпадает |
| DFSPH factor | `TimeStepDFSPH.cpp:1107-1190`: factor=1/(Σ|V_j gradW|² + |Σ V_j gradW|²), boundary входит в grad_p_i | `rd2_lab._r3_factor` / R3 C++ — совпадает (boundary direct sum term удалён в RD-2) |
| delta/densityAdv | `computeDensityChange:1248`: V_i Σ(v_i-v_j)∇W + boundary V_b(v_i-v_b)∇W; pressure `computeDensityAdv:1192`: rho/rho0+dt*delta | lab `_r3_delta` + `rho/rho0 + dt*delta` — совпадает; moving boundary velocity добавлен в R3 (RD-2 v_b=0) |
| dt scaling | `pressureSolve:283,323` factor*=invH²; `divergenceSolve:435,508` factor*=invH; updates p−0.5*resid*factor; end restore *dt / *dt² | lab/R3: factorP=factor/dt², factorV=factor/dt, restore factorV*dt; совпадает |
| warm start | `TimeStepDFSPH.cpp` USE_WARMSTART: init p=0.5*min(prev,0.00025)/dt² if adv>1 else 0; end p*=dt² | R3 C++ и G3 warmstart variant — literal port; в RD-2 отсутствовал (не warmstart branch) |
| Jacobi snapshot | SPlisHSPlasH обновляет PressureRho2 в отдельном цикле после computePressureAccel (snapshot) | lab updates vectors from previous A (snapshot); C++ PressureAccel then loop; HLSL требует barrier между dispatch (CSPressureAccel→CSAijPj→CSJacobi) |
| stopping criteria | constructor: minIter=2, maxIter=100, maxError=0.01%, maxIterV=100, maxErrorV=0.1%; eta = maxError*0.01*rho0 (density) and (1/dt)*maxErrorV*0.01*rho0 (divergence) | lab/R3 literal; в RD-2 поле `density_err_v_pct` печатало avg/rho0 без /dt — метрика называлась вводяще, сравнение с eta внутри было корректным; RD-3 возвращает `density_err_v` в единицах eta |
| boundary volume | SPlisHSPlasH Akinci pseudo-volume = 1/(W0+Σ_b W) (`BoundaryModel_Akinci2012.cpp:53-77`); наш lab/C++/HLSL использует V_b=h³ | ОСОЗНАННОЕ расхождение (regular-lattice specialization): лаб. closed-box rho=999.97..999.97; pseudo-volume давал rho_max 1046 в раннем тесте RD-2; зафиксировано в CHANGELOG RD-2 |
| neighbor order/determinism | RD-2 Python использует unordered cKDTree pairs + np.add.at; C++ ordered CSR; HLSL cell sort + atomics | в RD-2 числа совпадают (J digest stable); HLSL InterlockedAdd в CellCursor/OverflowFlag детерминирован по результату, но порядок float-суммирования в HLSL не гарантирован — в R3 HLSL остаток считается блочной редукцией (без float atomics в цикле), хост суммирует BlockResidual в фиксированном порядке |
| self-term | cubic self m_i W(0,h) в density; boundary self не добавляется (W=0 at 2h); в lab `rho=s.m*cubic_w(0,h)` ✓ | совпадает |
| sign of gradient | CubicGrad = diff * (-3q+2.25q²)/(πh⁴r) (negative radial for q<1, points to neighbor) — совпадает с `SPHKernels.h:73-95` | проверено; SI pair oracle RD-1 D0 |

Расхождения с точными file:line: (1) boundary volume specialization (выше);
(2) RD-2/RD-3 lab не включает `USE_WARMSTART` по умолчанию (как non-warmstart ветка
SPlisHSPlasH; warmstart — отдельный вариант G3); (3) RD-2 C++ `ComputePressureAccel`
имел ordered-CSR double-count в неотредактированной версии — исправлено в RD-2
перед коммитом (проверено в RD-2 tests; RD-3 R3 C++ использует per-row accumulation);
(4) C++ R3 `AijPj` пересчитывает gradW напрямую (не использует переданный GradFluid
из-за сигнатуры заголовка) — на результат не влияет (та же формула), но лишние
вычисления; отмечено в PORT_MATRIX.

## 4. Источники и лицензии (кратко)

- SPlisHSPlasH MIT `043c373094728d599f4b3999a043fe6520bae662`: `TimeStepDFSPH.cpp`
  (step:117, pressureSolve:252, divergenceSolve:386, pressureSolveIteration:544,
  divergenceSolveIteration:621, computeDFSPHFactor:1107, computeDensityAdv:1192,
  computeDensityChange:1248, computePressureAccel:1300, compute_aij_pj), `SPHKernels.h:17-95`
  (CubicKernel), `BoundaryModel_Akinci2012.cpp:53-77`, `Simulation.cpp:70-73,295`,
  `FluidModel.cpp:242-253`. MIT notice retained (`LICENSE_NOTICES.md`).
- CompactNSearch MIT `4d07da2e…`, cuNSearch MIT `9575b429…`, splashsurf MIT
  `47b64cc8…`, DualSPHysics LGPL-2.1 `92c27e03…` (algorithms only), fluid-engine-dev
  MIT `94c300ff…`, CubbyFlow MIT `aac2e6ac…`.
- Bender & Koschier DFSPH (papers referenced as algorithm provenance, no code copied
  beyond SPlisHSPlasH MIT equations); Akinci et al. 2012 boundary coupling; Monaghan 1992;
  Xu/Lind particle shifting referenced as future work only (not implemented).
