# CHARACTER-PHYSICS-NATIVE-1 — отчёт (RU)

**Вердикт:** `NATIVE_SOURCE_CANDIDATE_UNVERIFIED` / `INDEPENDENT_REVIEW_PENDING`.
`BUILD=NOT_RUN`, `TEST_EXECUTION=NOT_RUN`, `RUNTIME=NOT_RUN`, `PERFORMANCE=NOT_MEASURED`,
`PRODUCTION_ACCEPTANCE=false`. Выполнена только исходная реализация и статическая проверка;
компилятор/UBT/UHT/UE/GPU/тесты не запускались (жёсткий source-only режим).

## 1. Preflight и изоляция

- Центральный integration HEAD: `codex/central-integration-1` @
  `7abb51be6d543091abc9835c6a63f0f2b225ccae` (2026-12-21 17:00:44 +0500; та же вершина
  `terralab/am-numerical-core-native-1`). Это потомок `master` @
  `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (431 файл, +366808/-104); `master` устарел.
  Других более новых центральных веток в `git for-each-ref` нет.
- Рабочая ветка/worktree: `terralab/character-physics-native-1` @
  `C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysicsNative-1`, создана от
  `7abb51be` через `git worktree add -b`; другие worktree не изменялись, stash/reset/merge/push
  не выполнялись.
- RD-источник читался только через `git show/ls-tree` на точном SHA:
  `terralab/character-physics-rd-1` @ `03fc96a02edade606e3ccca1b7a0670df1194962`
  (финальный, после ревью #2 `ACCEPT_WITH_NOTES`; reviewed SHA
  `78d1fc316d4eac70398de9d62a89995afe420b46`; ранний `f7c52ec4` REJECT не переносился).
  RD-документы не cherry-pick и не редактировались; переносились только исправленные
  алгоритмы/критерии в новый C++.
- `FILE_OWNERSHIP.md` создан до первой правки. Все существующие файлы baseline только
  читались; `Game.Build.cs`, `.uproject`, `Config/`, `Content/`, общие заголовки и реестры не
  менялись. Новые файлы лежат в новой папке `Game/Source/Game/CharacterPhysics/`, UBT
  подхватывает `.cpp` автоматически; UHT-типов/`.generated.h` в новой папке нет.

## 2. Что реализовано (реальные функции, не TODO)

| Файл (новый, `Game/Source/Game/CharacterPhysics/`) | Содержание |
|---|---|
| `CharacterPhysicsTypes.h` | SI-константы из `PhysicalUnits.h`, `EFailure`, finite-проверки, `FAuthoritativeBodyPose`, формула энергии точечного импульса. |
| `CharacterPhysicsPendulum.{h,cpp}` | S1 маятник RK4/аналитика/период/энергия; S2 двойной маятник (closed + независимый lagrangian), статический двухзвенник с PD и начальным отклонением, аналитическая IK 2 звеньев (8 целей, clamped/singular). |
| `CharacterPhysicsJoints.{h,cpp}` | S3 PD/impedance сетка dt×масса, отрицательные контроли; `ComputeImpedanceGains`; reduced-order цепь: масса/инерция, PD, ограничение момента, лимиты суставов, substep-политика с fail-closed отказом `Capacity`, отдельный `FActuatorLedger` работы/насыщения/лимитных импульсов; отказ не меняет выход/леджер. |
| `CharacterPhysicsContact.{h,cpp}` | S4 одномерный удар/off-center импульс; S8 контакт 1D (velocity-level sequential impulse) и swept/naive tunneling (frozen 40 скоростей RD); 3D `SolvePointContact`: effective mass, relative velocity, normal+tangent Coulomb, equal/opposite impulse, проверка линейного/углового момента и несотворения энергии, bounded correction с резервом работы (иначе `Unfunded`); `SweepSphereThroughThinSlab` с явным fallback `None/Substepped/Rejected` и `bTunnelingGuaranteed=false`. |
| `CharacterPhysicsBalance.{h,cpp}` | S5 баланс/толчок/контактные реакции/kinematic-мутация; S10 wall-run sequential impulse, kinematic ledger, reduced-order recovery; `ResolveUpDirection` для произвольной локальной гравитации и стабильного up при g=0; явная bounded ground projection. |
| `CharacterPhysicsTransition.{h,cpp}` | S6 handoff forward/reverse (velocity/pose/blend); S7 velocity Verlet uniform/two-body gravity, dash/double-jump ledger, recoil, local field ledger; 3D handoff contract (pose/COM/velocity/angular momentum/generation); read-only visual blend без записи в авторитет; magic impulse только через явный source event. |
| `CharacterPhysicsAI.{h,cpp}` | Чистые наблюдаемые признаки; `EvaluateAction` (доступность способности, наблюдаемая цель/дистанция/контакт, наблюдаемое завершение действия, потеря равновесия, опасное поле, без роли/фракции/спецправил Жнеца); `ForecastShortTrajectory` (bounded 64 шага); test-only `SelectActionLimitedHorizon` (<=8 кандидатов, tie-break по ActionId/kind/index), не активирован в production. |
| `CharacterPhysicsAdapters.{h,cpp}` | Generation/event dedup и `FBodyLifetime`; read-only visual pose snapshot (`BuildVisualPoseSnapshot`/`ConsumeVisualPose`); PROPOSED DTO SMS `sms.structural.v1.proposed` (только физ. событие, `bCharacterDamageComputed=false`), SPF audit export (read-only, не линкуется), WMS durable request (провайдер отсутствует, transient ragdoll не персистится); `ProposeCharacterLod` (350 vs 50×8) и `TransferImpulseLossless`; адаптер реального `USwordComponent` (`SwordMesh::GetBounds`, `Damage` не используется физически) → структурный контактный запрос. |
| `CharacterPhysicsBenchmark.{h,cpp}` | S9 benchmark source: 8-link PD цепь + ground clamp, 1/10/50, детерминированный 64-bit state hash; host-CPU timing только как benchmark source, не UE/GPU budget. |
| `CharacterPhysicsNativeScenarioTests.cpp` | 11 automation tests S1–S11, все 77 замороженных критериев с исходными порогами и независимыми oracle/негативными контролями. |
| `CharacterPhysicsNativeUnitTests.cpp` | 17 unit/invariant tests, перенос `tests/test_invariants.py` (ревью-исправленный кандидат). |
| `CharacterPhysicsNativeExtendedTests.cpp` | Дополнительные тесты требований: substeps/torque/actuator ledger, 3D contact/correction/NaN, CCD fallback, zero-g up/projection, 3D handoff/magic source, AI наблюдаемость/tie-break/поле, lifecycle/dedup/snapshots, SMS/SPF/WMS/Sword DTO, budget/LOD/impulse transfer, SI/Parkour boundary. |

## 3. Матрица RD → C++

`PORT_MATRIX.json` содержит все 11 сценариев / 77 критериев (metric, op, target, `rd_actual`,
`cpp_function`, `cpp_test`, `status=PORTED_SOURCE_ONLY`, `test_execution=NOT_RUN`),
17 unit tests и 10 negative controls. Кратко:

- S1–S11: `ADAPT_EXISTING` только в смысле переиспользования SI-словаря
  `PhysicalUnits`/`RunePhysicsTypes`/`RuneRoomPairImpact` (read-only); сами ядра —
  `ADD_LOCAL` в новой папке. Никакой production-путь не вызывает новый код.
- Ревью-фиксы #1/#2 перенесены: S7 two-body гравитация с множителями `m1/m2` и oracle
  относительного ускорения; S5/S10 kinematic-ошибки считаются конечной разностью
  предписанной траектории, `wall_run` решает N из trial normal velocity; S6 reverse
  измеряет момент авторитетного тела на интегрированных шагах + мутации потери позы/импульса;
  S2 8 различных IK-целей (2 clamped) и статическое удержание со стартовым отклонением
  `(0.15,-0.10)`; S9 p50/p95 по отдельным шагам (2100 samples/N); S11 m10 —
  отдельная мутация `DashWithoutSourceLedger` (840 N*s против 0 ledger).
- `CHANGED_MODEL`/`UNVERIFIED` (честно): C++ S9 использует детерминированный LCG
  (не Python Mersenne Twister) и FNV-1a 64-bit state hash вместо SHA-256; критерий
  проверяет равенство хешей между запусками, не совпадение с Python-хешем. Память S9 —
  `EstimatedStateBytes = sizeof(FCostCharacter)*N`, не tracemalloc. C++ S9 timing —
  host-CPU, `NOT_MEASURED` для UE/GPU. `RunePhysicsComponent`/`SwordComponent` физически
  не переписаны: adapter только формирует PROPOSED DTO; масса/COM/material оружия задаются
  явным `FSwordContactConfig` (в baseline этих полей нет).
- `DEFER_BLOCKED`: реальная интеграция в `APlayerCharacter`/`URuneParkour`/`USwordComponent`/
  `UCreatureBehaviorComponent`/`USimLoadGovernorSubsystem`, SMS/SPF/WMS провайдеры, Chaos/
  ControlRig/PhysicsControl runtime, выбор LOD владельцем — см. `OPEN_BLOCKERS.json` и
  `INTEGRATION_HANDOFF.md`.

## 4. Статическая проверка (STATIC_CHECK_ONLY)

Выполнено: `git diff --check` (чисто), проверка сбалансированности скобок/парсер-скрипт
полей структур, проверка `manifest.json` (`tools/verify_manifest.py`, PASS_STATIC),
проверка отсутствия runtime-activation (новые `.cpp` не подключены к production-путям;
автотесты только под `WITH_DEV_AUTOMATION_TESTS`). Не выполнялось: компиляция, линковка,
UHT, запуск automation tests, UE/Editor/Monolith/GPU/RHI/cook, Python-прогон как PASS
для C++ (C++ результаты — `NOT_RUN`).

## 5. Коммиты

Атомарные коммиты в ветке `terralab/character-physics-native-1` (без merge/push):
ядра → AI/адаптеры → тесты → docs/handoff/manifest. Точные SHA — в handoff после коммитов.

## 6. Итог

`NATIVE_SOURCE_CANDIDATE_UNVERIFIED` / `PARTIAL` в части runtime-приёмки:
исходный код и тесты подготовлены к независимому статическому аудиту и будущей сборке
шестым агентом; `INDEPENDENT_REVIEW_PENDING`; self-acceptance не заявляется.
