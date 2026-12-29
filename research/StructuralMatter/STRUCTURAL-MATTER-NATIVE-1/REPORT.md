# REPORT — STRUCTURAL-MATTER-NATIVE-1

**Итоговый вердикт: PARTIAL (NATIVE_SOURCE_CANDIDATE_UNVERIFIED).**
`INDEPENDENT_REVIEW_PENDING`, `BUILD=NOT_RUN`, `TEST_EXECUTION=NOT_RUN`, `RUNTIME=NOT_RUN`,
`PRODUCTION_ACCEPTANCE=false`. Выполнена только source-only реализация; ни одна сборка,
компиляция, UHT/UBT, Editor/Monolith, GPU/RHI или автоматизация не запускались.
Все C++ результаты и производительность — `NOT_RUN / NOT_MEASURED`; статический
review не является build/UE/physics PASS.

## 1. Preflight и изоляция

- Репозиторий: `C:/Users/Hasee/Desktop/projekt/Game`; работа — в отдельном worktree
  `C:/Users/Hasee/Desktop/projekt/Game-StructuralMatterNative-1`, ветка
  `terralab/structural-matter-native-1`.
- Согласованная база: `7abb51be6d543091abc9835c6a63f0f2b225ccae`
  (`codex/central-integration-1`, `terralab/am-numerical-core-native-1`,
  `terralab/character-physics-native-1`). `edf378e7`/`master` — предок базы
  (`git merge-base --is-ancestor edf378e7 7abb51be` = 0), не использован как новейший HEAD.
- `git rev-parse HEAD` на старте работы в worktree = `7abb51be...`, clean status.
- `18f305caf789948ada271c83b7222b89be4afbea` — это manifest
  `MATTER-INTERACTION-RD-1`, не structural; подтверждено `git log -1`.
- Владеемые пути: `Game/Source/Game/SMS/*` (новые файлы) и
  `Game/docs/STRUCTURAL-MATTER-NATIVE-1/*`. Чужие файлы, Build.cs, Config, Content,
  Chaos dispatcher, WMS/SPF/AM заголовки не изменялись. Production behavior не тронут;
  новый код никем не вызывается (только будущие automation-тесты).
- Проверен `git diff --check`; коммиты атомарные: `8e29264f` FILE_OWNERSHIP,
  `8713a22c` types/hash/oracles/sparse/criteria, `31a9c16c` connectivity/fragments/lifecycle,
  `1a5fd2cd` kernels, `7e066a86` tests, затем docs/manifest.

## 2. Что реализовано (реальный C++ в `Game/Source/Game/SMS/`)

| Файл | Содержимое |
|---|---|
| `SmsTypes.h` | SI DTO (`FSmsMaterial`, `FSmsNode`, `FSmsBond`, `FSmsStructuralProblem`), явный `FSmsLedger` с раздельными `E_plast/E_frac/E_damp/E_thermal/E_num`, статусы, `SmsValidateProblem` fail-closed, общая граница `SmsSelectModel` без обещания универсальности и без runtime-activation. |
| `SmsHash.h/.cpp` | SHA-256, raw/LF-политика (HIGH-01), отдельные `RawSha256`/`LfSha256`, без semantic fallback; бинарники без LF-формы. |
| `SmsOracles.h/.cpp` | Независимые оракулы: plane-stress C, Timoshenko, ячейки треугольной решётки/PD, `LatticeElasticConstants`, `SegmentCrossings` + `CrossingDensityOracle` (явное перечисление undirected bonds по patch/сдвигам/углам), `AnalyticCrossingNc`, точный одномерный интеграл диссипации (closed form + Simpson), `ExactEpscCrackBand` (RD-2 exact) + отдельно `SourceRefEpsc` (RD-1 source). |
| `SmsSparse.h/.cpp` | Детерминированный sparse direct solve: lower-symmetric triplets, RCM ordering, skyline Cholesky, fail-closed на non-finite/zero/negative pivot; `FSmsSolveOutcome` с кодом и pivot-статистикой. |
| `SmsNodeBeam.h/.cpp`, `SmsNodeBeamImpact.cpp` | Реальные узлы/связи: масса, k, elastic extension/force, damping, yield/plastic rest length, break, ledgers; Yoshida-4 для консервативного шага (damping=0), velocity-Verlet при диссипации; необратимые события только на границе шага (без слепого переноса отрицательных substeps); E4 impact, фрагменты через active bonds, p-баланс. |
| `SmsLattice.h/.cpp`, `SmsLatticeFracture.cpp` | Треугольная геометрия, axial stiffness, per-node virial stress, affine patch, cantilever, SENT с нулевым разрезом, source LAT fracture с fixed `A_nominal=0.15`, честный `solver_limit/zero-tangent`; work ledger считается трапецией от нуля до порога (исправлен пропуск работы до первого разрыва, `CHANGED_LEDGER`, не parity с сырым RD-1 W_ext). |
| `SmsFEM.h/.cpp`, `SmsFEMFracture.cpp`, `SmsFEMPostPeak.cpp` | Q4 plane stress (2×2 Gauss), affine/cantilever; V1 crack-band damage law source-модели с RD-1 `epsc_from_energy_consistency`, staggered solver с retry/step control, ledger `W_ext/psi/E_diss/residual`, through-crack check; **test-only** post-peak candidate: RD-2 exact epsc, consistent tangent probe, displacement continuation, rollback, zero-tangent detection — статус только `ExperimentalUnverified/Blocked`, не PASS и не runtime. |
| `SmsPeridynamics.h/.cpp`, `SmsStateBasedPD.cpp` | Bond-based PD horizon bonds/calibration/affine/cantilever; state-based linear PD force/virial/local-stress + CG affine check, воспроизводящий сохранённый FAIL ~14.7% (HIGH-05). |
| `SmsThermal.h/.cpp` | 1D implicit heat (Thomas) + независимый 3D tetrahedral linear thermoelastic solve `n×1×1` Kuhn box mesh (HIGH-06), stress MEASURED против аналитической plane-strain-связи, не self-comparison. |
| `SmsConnectivity.h/.cpp` | Union-find/BFS full components, canonical partition, `FSmsLocalGraphConnectivity` (two-sided BFS early meet), `FSmsLocalVoxelConnectivity` (3D face adjacency), честные work-счётчики; worst case O(component) reported, не заявлен O(1). |
| `SmsFragments.h/.cpp`, `SmsLifecycle.cpp` | Fragment DTO (stable ID, deterministic root=min particle, mass/COM/p/L/I/omega/K_rigid/K_internal, proxy AABB/radius), conservation oracle, disk collision identity, lifecycle `static→support_lost→dynamic→sleep→wake`, hysteresis, stale revision/generation rejection, bounded continuation token, atomic split transaction/rollback, proposed Chaos single-authoritative handoff и WMS identity mapping (provider absent). |
| `SmsCriteria.h` | Замороженные критерии SPEC как чистые предикаты для позитивных/негативных mutation-сценариев (не ослаблены). |

Исходные RD-прототипы читались только как prior art (`git show`), не копировались целиком;
алгоритмы перенесены в независимый C++ (единицы SI, double, детерминированный порядок).

## 3. Матрица гейтов/тестов (все C++ тесты — NOT_RUN)

- E1 affine patch: NB/LAT/FEM/PD реализованы; тест `Game.SMS.Native.E1AffinePatch`.
- E2 Timoshenko cantilever: NB/LAT/FEM/PD реализованы с реальными finest-сетками
  (`0.0125/0.003125/0.0015625` для NB/LAT; `0.0125/0.00625/0.003125` для FEM/PD);
  тест `Game.SMS.Native.E2Cantilever` (тяжёлый, NOT_MEASURED).
- E3: Source LAT/FEM реализованы; ожидается сохранённый **FAIL** (through-crack не
  достигается; LAT partial ~0.683/0.767/0.812, FEM ~0.546/0.387/0.334 — это НЕ C++
  факт до запуска). Post-peak candidate изолирован и никогда не PASS/runtime.
  Тесты `Game.SMS.Native.E3FixedNominalGc`, `Game.SMS.Native.E3PostPeakCandidateIsolated`.
- E4 dynamic impact (Yoshida-4, brittle/dt refinement/ductile/damped, ledger separation):
  тест `Game.SMS.Native.E4ImpactFracture`.
- E5 fragments/lifecycle/transaction/bounded token: тест `Game.SMS.Native.E5FragmentsLifecycle`.
- E6 graph+voxel random/plane-cut/chain worst case: тест `Game.SMS.Native.E6Connectivity`.
- E7 benchmark source: тест `Game.SMS.Native.E7CostBenchmark` (MEASURED, без универсального
  порога/скорости; локальный graph 579× из RD не заявлен как UE-ускорение).
- HIGH-01 EOL/hash: `Game.SMS.Native.High01ManifestEol`.
- HIGH-02 nominal Gf: `Game.SMS.Native.High02NominalGf` (fixed `A_nominal=0.15`, actual
  broken geometry отдельно и никогда не подставляется).
- HIGH-03 crack-band integral/exact epsc: `Game.SMS.Native.High03CrackBandIntegral`
  (exact integral = Gc/h, legacy factor 1.0101/1.1625/1.4371 для sigma0=550 MPa).
- HIGH-04 velocity ledger: `Game.SMS.Native.High04VelocityLedger` (нормировка на E0,
  NOT_REACHED при broken=0/max_strain<s_break, legacy denominator 1e-12 отделён).
  Примечание: полный 30000-шаговый RD-2 state-based динамический velocity-ledger не
  переносился отдельным кинетическим ядром; реализованы helper классификации и
  E0-нормировка в NB/E4 ledger. Это честно отражено в `OPEN_BLOCKERS.json`.
- HIGH-05 state-based affine FAIL: `Game.SMS.Native.High05StateBasedAffine`.
- HIGH-06 thermal independent FEM: `Game.SMS.Native.High06ThermalOracle`.
- HIGH-07 independent lattice crossing enumeration: `Game.SMS.Native.High07LatticeOracle`.
- Мутационные сценарии: проверки критериев на испорченных копиях + negative cases
  (rest/e/dE/no-fracture/EOL corruption/legacy epsc и т.д.) внутри тестов.

## 4. Ограничения и блокеры

- Любая сборка/компиляция запрещена режимом source-only; возможны невыявленные
  compile/link/unity-проблемы до первого разрешённого build.
- E3 объективность Gc(dx) НЕ достигнута: LAT — zero-tangent механизм после разрывов;
  FEM V1 — limit point/snap; FAIL сохранён, ничего не подгонялось, не нормировалось.
- Post-peak solver — экспериментальный/незавершённый (нет полноценного monolithic
  arc-length/cohesive/PF); явно `EXPERIMENTAL_UNVERIFIED`/`BLOCKED`, не runtime.
- SMS contract не ратифицирован; WMS structural provider отсутствует (только TT5
  Copper); SPF runtime link отсутствует; SPH production stepping OFF; PROPERTY_SOURCE_SPLIT
  открыт; WGS structural generator не ратифицирован. Эти блокеры не обойдены.
- Chaos/ARS/SAR runtime не линковались; DTO (`FSmsChaosHandoff`, `FSmsWmsIdentityMapping`,
  `FSmsBoundedWorkToken`) — proposal/disabled.
- Независимое read-only ревью не проводилось (`INDEPENDENT_REVIEW_PENDING`); самооценка
  не является приёмкой.

## 5. Будущие команды (НЕ запускались)

Из корня worktree после разрешения build-режима:

```
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1 -Tests "Game.SMS.Native.E1AffinePatch+Game.SMS.Native.E2Cantilever+Game.SMS.Native.E3FixedNominalGc+Game.SMS.Native.E3PostPeakCandidateIsolated+Game.SMS.Native.E4ImpactFracture+Game.SMS.Native.E5FragmentsLifecycle+Game.SMS.Native.E6Connectivity+Game.SMS.Native.E7CostBenchmark+Game.SMS.Native.High01ManifestEol+Game.SMS.Native.High02NominalGf+Game.SMS.Native.High03CrackBandIntegral+Game.SMS.Native.High04VelocityLedger+Game.SMS.Native.High05StateBasedAffine+Game.SMS.Native.High06ThermalOracle+Game.SMS.Native.High07LatticeOracle"
```

Ожидания по времени/памяти для E2/E3 НЕ измерены; при таймауте не ослаблять критерии,
а разделить прогон по тестам и записать факт таймаута.
