# STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md — GATE E (READ-ONLY / PROPOSAL)

Статус: **PROPOSAL ONLY**. Канонические контракты не изменялись; production-код не менялся.
База `edf378e7`; ссылки на строки — из этого среза. WMS/ARS/SAR/SPF-пины — из
`Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json` (внешние worktree/репозитории
не трогались). Модель не является runtime-приёмкой WMS/ARS/SAR/SPH.

## 1. Владельцы состояния, единицы, порядок событий (предложение)

| Контур | Владелец состояния | Единицы | What it owns |
|---|---|---|---|
| Structural material state (proposed **SMS**) | новый/AM-владелец (решение владельца) | SI: m, kg, s, Pa, J, K; на границе UE — cm через `PhysicalUnits.h` | материальные участки, rest-геометрия/ориентация, целостность/повреждение, пластическая деформация, lineage/ID, топология связей, остаточные моменты coarse-агрегатов |
| WGS | WGS (generator, см. worktree `Game-WGS`) | SI/канон WGS | генерация участков/геометрии/связей/ориентации/BC; исходный рецепт отделён от изменённого состояния |
| SPF/AM | SPF — законы/допустимость; AM — локальный решатель/бюджет | SI (SPF), AM зеркалит cm на границе | поля, конститутивные свойства, термодинамика, потоки масса/энергия/импульс, разделение/объединение/адаптация |
| WMS | WMS | canonical UTF-8, revision int64 ≤2^53−1, SHA-256 | ревизии, атомарность топологии, несколько корней, lineage, tombstone,durability; текущий scope — **TT5 Copper** |
| ARS | ARS (render-only) | cm/deg, sizes cm | визуальное представление; **не** физический авторитет; DefaultOff, NoCollision |
| SAR | SAR (SangiusAdaptiveRuntime) | MEMORY/MB (текущий контракт) | observe-only бюджетные предложения; actuator_grant=NONE |
| SPH/REST (AM) | `URuneShallowWaterSubsystem`/`FCore` | cm на границе, kg/m³/Pa/J/K | вода/лёд; production stepping OFF; SPH↔твёрдое тело — только предложение |
| UE/Chaos | движок | UE cm/кг/с | rigid contacts/collision lifecycle; в offline-прототипах не участвует |

**Единый словарь SMS (предложение, версия `sms.structural.v1`):**
- `body_id`/`region_id`: стабильные строковые ID (lineage: parent_id + ordinal), не индекс массива.
- `material_id`: ссылка на строку каталога `materials.csv` (или синтетический id с `source=synthetic`),
  свойства читаются через единый resolver (не хардкод в решателе; см. открытый PROPERTY_SOURCE_SPLIT
  в AM-preflight).
- `units`: явный тег `SI` в записи; конверсия на границе UE только через `PhysicalUnits`.
- `recipe` (WGS, неизменяемый при разрушении) vs `state` (изменяемое: поврежение, пластика,
  трещины, остаточные моменты, coarse level).
- `mass_kg`, `com_m`, `velocity_m_s`, `angular_momentum_kg_m2_s`, `inertia_kg_m2`,
  `enthalpy_J`, `temperature_K`, `damage`∈[0,1], `plastic_strain` (безразм.), `broken_bonds`
  (идентификаторы связей), `coarse_level`, `residual_moments`, `error_bounds`, `revision`.
- `topology`: узлы/связи/грани; операция изменения топологии (split/merge/break/coarsen/refine)
  имеет `tx_id`, `base_revision`, `parents[]`, `children[]`, `preconditions`, `atomic=true|false`.

**Порядок событий (предложение, один владелец — одна операция, отказ до публикации):**
1. `Observe/Plan` (read-only): внешнее воздействие (удар/поле/магия/тепло) формирует пакет
   работы/импульса/энергии с источником и единицами (не «бесплатное» изменение).
2. `Validate`: проверки (конечность, единицы, допустимость конститутивной области,
   сохранение массы/энергии/импульса до публикации, capacity/lease).
3. `Stage`: расчёт нового состояния/топологии (split/break/coarsen/refine) в черновике с
   lineage и остаточными данными; никаких частичных публикаций.
4. `Commit`: атомарная публикация ревизии/ID (в WMS-варианте — CAS base_revision + receipt),
   запись ledger (источник, работа, диссипация, потери на адаптацию).
5. `Publish visual` (ARS, read-only сигнал инвалидации; визуал не меняет физику).
6. `Telemetry` (SAR observe-only: измеренные grain/dof/время/память; без actuator).

**Инварианты (обязательные для любого structural-перехода):**
- масса: M_before = M_after (rel ≤1e-12 в double-леджере; каталожная точность отдельно);
- COM/импульс/угловой момент: сохраняются при coarsen/refine/active↔rest с учётом
  остаточного L_int и явно записанных внешних импульсов;
- энергия: W_ext = ΔK + ΔU_el + E_diss + ΔE_thermal + error_num; диссипация ≥0;
  никакого искусственного создания энергии (mutation M4);
- история повреждений/пластики/трещин необратима: прочность после refine не выше damaged
  fine-прочности (M5), разорванная связь не восстанавливается;
- lineage/ID: множество ID сохраняется, tombstone не воскрешается;
- coarse↔fine: ошибка микросостояния ≤ заявленного error_bound; при превышении порога
  ошибки/остаточной прочности — auto-refine/запрет сжатия, а не тихая потеря последствий;
- никакого жёсткого потолка числа объектов как архитектурного решения: caps — измеренные
  ограничения представления, не канон;
- fail-closed: при неизвестной версии/схеме, NaN/Inf, нарушении единиц/массы/энергии —
  отказ без публикации (как WMS typed refusals).

## 2. Таблица existing / proposed / missing / blocked (по реальному срезу)

| Пункт | Existing (file:line) | Proposed (SMS) | Missing / Blocked |
|---|---|---|---|
| Твёрдое тело/разрушение cut | `SliceRouter.cpp:398` `TrySlice`, `:59` `FinishCut`; `SliceContinuation.cpp:73` `Transfer` (mass share `:83-90`, mass closure `:186-188`); `MaterialLabSliceBody.cpp:105,173-176,406-426` (mass/COM/inertia/energy) | SMS `tx_id/base_revision/parents/children` для cut; общий ledger W_ext/diss | Нет континуального поля повреждения/трещин; cut — геометрический разрез |
| GC runtime shatter | `FractureGC.cpp:914` `FractureGCRuntimeCut`, `:1075` `FractureGCProductionFracture`, `:670` build collection, `:762` convex hulls, `:113-119` connection graph/inherit | SMS fracture-событие с E_frac/историей; не подменять анимацией | Зависит от Chaos/GC; в offline не воспроизводится; `RequestedPieces=4` — текущее представление, не канон |
| Импакт/порог | `RunePhysicsComponent.cpp:1044-1199`, `:1063` MinClosingMs, `:1113-1115` ActiveBodyBudget | SMS impact-пакет: closing speed, работа/импульс, energy ledger | Нет структурной прочности элемента/связи в production; бюджет 350 (`WorldRulesData.h:43`) — runtime ограничение, не свойство материи |
| Тепло/энтальпия | `MaterialProfile.h` (YoungModulus_GPa, ThermalExpansion_1perK, Porosity, TensileStrength_MPa); `ThermalPropagationSubsystem.cpp:480` `PropagateHeat`; `StTerrainLakeContact.cpp:9` `ExchangeLakeHeat` | SMS тепловое состояние + термоупругое напряжение (C4) | Нет континуальной термомеханики/фазовых переходов в structural-слое; PROPERTY_SOURCE_SPLIT (MakeWaterProfile vs CSV) открыт |
| Вода/SPH | `WaterSphCore.h:49,64,77,170,183` FVolume/FLedgerEntry/FCore; `WaterSphCore.cpp:487` `WakeFromVolume` | SMS-связь с водой: контакт/тепло/лёд как внешний владелец; не включать production stepping | production SPH stepping OFF; смешанные разрешения/CFL/REST-дефекты (AM-preflight); coupling твёрдое↔вода — только предложение |
| WGS генерация | master: нет native structural WGS (в worktree `Game-WGS` — `WGS-*` контракты/harness; префлайт фиксирует test-only projection) | WGS рецепт: участки, геометрия, стабильные ID, связи, ориентация материала, BC; без ручного prefracture | Нет ратифицированного WGS structural generator в master; блокер интеграции |
| Память/сохранение | `ZoneStateSubsystem.h:40` `RecordZoneChange`; `ZoneDisk.cpp:83` SchemaVersion=2, `:119` accepts 1\|2; `FractureGC.cpp:105-119` inherit | SMS-запись через WMS-провайдер (lineage/tombstone/ревизии); несколько корней; квиесцентная граница | WMS: water/structural provider отсутствует; текущий scope TT5 Copper; multibody/water вне scope |
| Визуал | ARS: render-only, DefaultOff, NoCollision (внешний worktree; в master исходников ARS нет — только ссылки/док) | read-only snapshot/invalidation порт из SMS (entity_id, generation, visual_revision, bounds) | ARS_AM_RUNTIME_INTEGRATION=false; ARS-контракт не в master |
| Бюджет | `SimLoadGovernor.h:37,44` FrameBudgetMs=33.3; `SimLoadShard.h:44,49` AggregateMaxParts=64; `RuneActiveBodyBudget.h:36` | SAR observe-only телеметрия + предложения через существующий governor | SAR actuator NONE; SAR_SCHEMA_MATCH=false; общий body governor не реализован |
| Движение/бой | `PlayerCharacter.cpp:84-85` GravityScale=1.6, JumpZVelocity=620; `:318` `HandleDashInput` (V dash через `VDashDistanceUU(R)`), `:329` `HandleShiftInput` (double-Shift dash, 0.3 s); `:453` LaunchCharacter; `RuneParkour.*`; `DashScalingTests.cpp` | SMS не управляет кинематикой pawn; контакт/импульс оружия — внешний источник | Кинематическое управление не отменяет причинность; нет production structural response на удар без cut/GC; сохранение air-jump/resonant V/static double-Shift dash — требование владельца (не трогать) |

## 3. Тестовые векторы для будущей интеграции (offline → UE)

1. **Опорный эксперимент (UE, не запускать без разрешения):** ферменная/балочная конструкция
   с 3 независимыми опорами; удалить среднюю опору → проверить перераспределение реакций
   (сумма/момент), устойчивость альтернативного пути, отсутствие ложного обрушения при
   удалении неключевой связи; затем удалить несущую → каскад. Математические oracle:
   C3a–C3d из `results/gate_C3.json`; допуски 1e-9 по балансу реакций/момента (в UE —
   с учётом точности float/Chaos и явного tolerance поля).
2. **Энерго-импульсный вектор контакта:** две сферы/диска m1=2,m2=1,v1=+5,v2=−3,e=0.8 →
   p=7 кг·м/с, ΔKE=−7.68 Дж; встречные импульсы и v=0; высокоскоростной swept TOI
   v=1000 м/с, dt=1/60, стена 2 см → t_TOI=0.00099 с; `C5a–C5e`.
3. **Термоупругость:** свободное расширение (σ=0), стеснённый брус (σxx=−EαΔT),
   полностью закреплённый куб (σii=−EαΔT/(1−2ν)), градиент (объёмно-среднее σxx=−Eα meanΔT).
4. **Адаптация:** coarsen/refine 50 циклов; масса/COM/p/L/H/damage/plastic/IDs инвариантны;
   ошибка микро-состояния ≤ bound; auto-refine при достижении остаточной прочности;
   разорванная связь/повреждение не восстанавливаются (`D1–D4`).
5. **WMS-вектор (когда появится provider):** `tx_id` + canonical bytes → idempotent replay
   `UNCHANGED_IDEMPOTENT`; тот же tx с другим payload → `CONFLICT_TX_ID`;
   `base_revision` устарел → `STALE_REVISION`; tombstone не воскрешается; split/merge
   атомарны (либо оба child, либо отказ без изменения HEAD).
6. **ARS-вектор:** visual_revision инкрементируется при split/break/refine, stale token
   отклоняется, visual не меняет `body_id`/массу/коллайдер.
7. **SAR-вектор:** observe-only телеметрия (dof, bonds, step_ms, bytes, dropped_steps) не
   влияет на физику; actuator_grant=NONE.

## 4. Отказоустойчивость, версионирование, границы

- Версии: `sms.structural.v1` (payload/envelope), `schema_sha256` в манифесте/записи;
  неизвестная версия → fail-closed `UNSUPPORTED_VERSION` без публикации.
- Атомарность: одна операция изменения топологии = одна ревизия; отказ до публикации либо
  полный rollback черновика; WMS durable HEAD не откатывается на старую ревизию поверх новой,
  tombstone не воскрешается.
- Восстановление после coarse-агрегации: сохранять остаточные моменты/историю/lineage/error
  bounds; не обещать точное восстановление микросостояния; при превышении error bound или
  остаточной прочности — auto-refine/запрет сжатия; не вводить потолок объектов как закон.
- Дублирование: один владелец на состояние (SPF/AM — физика; WMS — durable; ARS — визуал;
  SAR — предложения); mass/enthalpy/latent не суммировать дважды (см. double-accounting audit
  в AM-preflight).
- Открытые блокеры: `OPEN-BLOCKERS.json`.

## 5. Handoff для Codex / SPF / WGS

- Codex: взять `CODEX-HANDOFF.md`; сначала offline-проверки (команды там), затем при
  наличии lease — один UE-эксперимент по §3.1; не включать production stepping/новые
  менеджеры; не менять канон/конфиги/ассеты без решения владельца.
- SPF: синхронизировать свойства/единицы (PROPERTY_SOURCE_SPLIT), определить admissible
  constitutive state для structural (упругость/J2/повреждение/анизотропия) и границы
  mixed-resolution; текущий прототип не линкуется с SPF.
- WGS: определить structural рецепт (участки, ID, связи, ориентация, BC) и разделение
  recipe/state; не требовать ручного prefracture каждого ассета; согласовать с WMS lineage.
