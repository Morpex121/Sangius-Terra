# REPORT — SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1

Дата: 2026-12-24. Исполнитель: DeepSeek RD-1.
Ветка: `terralab/spacetime-and-gravitational-fields-rd-1`.
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SpacetimeFieldsRD1`.
База: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae`
(ancestry к `edf378e7` проверен: `git merge-base --is-ancestor` → 0).
Пакет: `Game/docs/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1/` (все изменения только здесь).

## 0. Итоговые статусы (раздельно)

| Статус | Значение |
|---|---|
| SOURCE_VERIFIED | PARTIAL: локальный код прочитан; внешние мои метаданные GitHub API подтверждены, алгоритмы внешних — DOC_ONLY |
| CPU_EXPERIMENT_VERIFIED_SCOPED | true (Python CPU, 14/15 сценариев PASS, S06 8/10 — честный PARTIAL/FAIL) |
| PASS_STATIC | true (manifest verifier, git diff --check, clean status) |
| NATIVE_SOURCE_CANDIDATE_UNVERIFIED | true (`src/cpp/`, `src/hlsl/` — не компилировались) |
| BUILD | NOT_RUN |
| TEST_EXECUTION_CPP | NOT_RUN |
| UE | NOT_RUN |
| GPU | NOT_MEASURED |
| RUNTIME | NOT_RUN |
| PRODUCTION_ACCEPTANCE | **false** |
| INDEPENDENT_REVIEW | PENDING (свежего независимого ревью не было) |
| OVERALL | PARTIAL |

Разрешённые действия выполнены: Python CPU-эксперименты (Python 3.14.7, NumPy 2.5.2), статический
анализ, git. Запрещённые (компиляция C++/HLSL, UBT/UHT, UE Editor, cook, GPU/RHI, тяжёлые
движковые тесты, merge/push, активация runtime) НЕ выполнялись.

## 1. Что существует (GATE A, кратко)

- **Гравитация**: мировая -Z для персонажа (`PlayerCharacter.cpp:93`, `GravityScale=1.6`),
  `AGravityWellActor` (Gebo/TheOne/Cosmos: μ/r² с floor 12 м/с², AddImpulse в мировом dt,
  приливный стресс-прокси, нагрев, cosmic token), `ApplyGravityStatus` (uniform, 3 с, cap 30 м/с²,
  не персонаж, `RuneFieldChaos::FController`), `StellarPhysics` (фазы, `GravityAmplification`,
  BlackHole `TimeRate -= 0.9·dt`, `CaptureWithinRadius`), Chaos world gravity.
- **Рунные дельты**: `RuneEffectSolver` (`GravityDelta`, `TimeRateDelta`, `SpaceBlinkDistanceCm`),
  `RuneEffects.h` (Jera 0.25, Dagaz 0.2, Chronos 0.5, Kairos -0.25, Akasha 0.3, TheOne 0.05),
  `RuneMatrix` пары (Gebo+* → `Gravity.Z`), `RuneCasterComponent:580-595` spawn wells.
- **Локальное время**: `StellarField.TimeRate`, `TimeRateClamp[0,2]` (true zero достижим),
  `TimeRatePairClock = min(rA,rB)`, `TimeRateSafeDivide` guard 1e-4, `CustomTimeDilation`
  на владельце (`ApplyTime`, `TickStellarPhysics`), pair-clock в контактах/тепле/радиации/озере.
- **Календарь**: `UGameTimeSubsystem` (double, 1 с таймер, 86400 с/сутки, дни).
  `TerraSaveVisual.cpp:35` `SetGlobalTimeDilation(0.025)` — визуальный дебаг.
- **Паркур**: `RuneParkour` — V dash `200+126.5√R` uu, double-Shift dash 1200 uu,
  double jump (`ExplosionJump` + `ParkourAddLaunch` аддитивно), grapple, `AetherTeleport`
  (blink с проверкой выхода, cooldown 1 c) + `ApplySpace` sweep blink.
- **Персистентность**: `UZoneStateSubsystem` (слоты зон, WMS copper records, `ApplyToWorld`
  telemetry-only). Поля/веллы/TimeRate/CustomTimeDilation НЕ сохраняются.
- **WMS**: copper-only scoped state; clock/timestamp/field полей НЕТ. **WGS**: вне Source/Game
  (ветка 4da50c0d, docs-пакеты, read-only). **ARS**: `ArsSpatialPolicy` `Teleports` counter/
  `TeleportThresholdCm` — не портал. **EM**: сеть/молния; coupling не согласован.
- **Вода/SPH**: stepping OFF (production), mixed resolution/hydrostatic FAIL — не трогали.
- **Каталог**: `materials.csv` 5286×38 (нет полей потенциала/прилива/локального времени),
  `runes.csv` 44×16 (только скаляры `gravity_z`, `time_rate`, `space_distortion`, ...).
  Значения новых свойств НЕ выдумывались.

Подробно: `CURRENT_SYSTEM_AUDIT.md`, `ROOT_CAUSE_MATRIX.json`, `SOURCE_MAP.md`.

## 2. Что сломано/чего нет (не объявлять закрытым)

- ABSENT: произвольное векторное поле с φ/a/T, локальные часы как调度 physics, парные порталы,
  граф топологии, приливный тензор, сохранение полей/часов, резервуар захвата.
- `AGravityWellActor`: floor 12 м/с² и радиус-floor 4000 см — gameplay-костыли (не μ/r²);
  импульс в глобальном dt; нет ledger работы. «ЧК» — proxy, не горизонт.
- `StellarPhysics::CaptureWithinRadius` переносит массу в `AggregatedMassKg` без отдельного
  энергетического ledger; `Schwarzschild` — игровая константа.
- `CustomTimeDilation` не замедляет Chaos-интеграцию (важно: «локальное время» в UE ≠
  локальное время физики).
- WMS не имеет timestamps/clock; WGS вне baseline; SAR и Cross-System Coupling — UNKNOWN.
- E3 mesh objectivity / fracture energy FAIL, HIGH-04 dynamic PD ledger OPEN, SPH OFF,
  mixed resolution/hydrostatic FAIL, WMS copper-only, SAR/SPF schema mismatch, thermal
  float/double расхождения — остаются открытыми.

## 3. Что реально проверено (CPU experiments, GATE C/D/E/F)

Команда: `python scripts/run_all.py` (из корня пакета; ~12 c), юнит-тесты:
`python -m unittest discover -s tests -p "test_*.py"` → 19 tests OK.
Сырые результаты: `raw/S01.json`…`raw/S15.json`, `raw/perf.json`, `raw/summary.json`,
`raw/unittest.txt`. Первый прогон (с багами харнесса) сохранён в `raw_first_attempt/`.

| S | Pass | Ключевые факты |
|---|---|---|
| S01 | 7/7 | uniform/zero-g/arbitrary; Verlet error 2.2e-14 m; jerk RK2 порядок 2.000, finest 8.95e-8 m; frame inv; local up; даши/double jump контракт неизменны |
| S02 | 5/5 | μ=3.986004418e14, r0=7e6, 20 периодов/2000 шагов; Verlet E drift 2.44e-11 vs Euler 0.333 (×1.37e10); dt/2 1.57e-12; L drift 3.0e-14; r err 4.9e-6 |
| S03 | 9/9 | N=64; pair sym 5.4e-16; COM 1.2e-16; p 2.2e-15; E drift 4.2e-11; 2-body oracle 3.3e-15; tree N=256: p50 0.45%, p95 1.92%, max 6.66%; θ sweep 0.3/0.5/0.8 p95 0.29%/2.2%/5.6%; детерминизм битовый |
| S04 | 5/5 | Гессен vs FD 1.2e-8; относ. ускорение 1.2e-4; tr(T) мягкого поля 6.0e-13; момент гантели 2.5e-4 (знак −, растяжение к радиали); eps=0 tr 4.4e-16 |
| S05 | 6/6 | консервативный контур 8.03e-7 J/kg, порядок Симпсона 3.84; vortex W=17.5925 vs 17.5929 (2.5e-5); закрытая система движ. источника 1.8e-14; двойной депозит 0; суперпозиция <1e-12 |
| S06 | **8/10 FAIL** | PASS: tree бюджет (p50 0.45%/p95 1.92%) при θ=0.5, cache invalidation, moving source, bounded backlog (200→64), deterministic, direct slope, worst-case finite (64 coincident), hysteresis (1/2/0). **FAIL:** монополь 4·R_box p95 2.39% > 1% (нужен квадруполь); Python tree scaling slope 1.53 > 1.5 (C++ не мерился) |
| S07 | 10/10 | piecewise τ=6.1 (<1e-9); smooth τ=2.0; 20/20 событий; равные timestamp A→B; replay битовый; freeze без деления; r<0/dt≤0 атомарно отвергнуты |
| S08 | 8/8 | decay/reaction/osc аналитика; Policy A residual 4.2e-12; Policy B 4.0e-12; freeze/unfreeze 2.7e-12; domain B ровно rB·T |
| S09 | 6/6 | частичное перекрытие; 2 отложенных элемента exactly-once; stale/dup отвергнуты атомарно; rollback битовый; масса/энергия/виды 0; заметка о наблюдателе/коллизиях; стресс backlog в S06 |
| S10 | 11/11 | roundtrip 1.2e-16; static iso 0; moving work ledger 0; CCD 1/30/300 м/с ровно 1 пересечение; цикл 4.7e-16; зеркало det=−1 отвергнуто; объектов не прибавилось |
| S11 | 6/6 | det=1.5; roundtrip 7.7e-17; масса/поток/градиент (0/7.7e-17/3.3e-11); вырожденный отвергнут; active vs passive различены |
| S12 | 8/8 | cut/reconnect/transfer атомарно; stale отвергнут; масса 0; disconnected B пережил save/load; конечный обход; невыпуклость OPEN |
| S13 | 7/7 | φ(0)=−10 конечно; снаружи потенциал 0.50%<1%; подшаги ≤64; захват: E отн. 5.7e-8, масса 0; метка FICTIONAL |
| S14 | 8/8 | поле+локальные часы+портал+тепло; thermal 1.4e-14; E residual 3.3e-10; H residual 5.6e-11; replay битовый; расписание совпало; rollback; EM PROPOSED |
| S15 | 4/4 | 18 реальных мутантов исполняемого пути убиты; negative controls PASS; атомарный отказ (хэш состояния не изменился); сходимость проверена отдельно (S01/S02/S05) |

### Сходимость (отдельно от ledger)

- S01: порядок 2.000 (dt/2×4; ошибки 2.29e-5 → 8.95e-8).
- S02: energy drift Verlet 2.44e-11 (dt) → 1.57e-12 (dt/2); симлектичность, нет секулярного роста.
- S05: порядок Симпсона 3.84 (16→32).
- S06: θ sweep 0.3/0.5/0.8 в raw/S03.json.

## 4. Какие законы вымышлены

`FICTIONAL_LAWS.md`: часы `r=dτ/dT` (FICTIONAL_LAW_CLOCK_RATE_MAP), порталы
(FICTIONAL_LAW_PORTAL), топология (FICTIONAL_LAW_TOPOLOGY_TRANSACTION), extreme proxy
(FICTIONAL_LAW_EXTREME_FIELD_PROXY), pair-clock min, floor 12 м/с², stellar BlackHole TimeRate,
приливный proxy, blink. Это НЕ ОТО. Полная численная ОТО (GRChombo/SpECTRE/Einstein Toolkit/AMReX)
не требуется для альфы: стоимость HPC-класса несовместима с RTX 3060 6GB/i5/32GB, лицензии
частично UNKNOWN/файлово непроверены; идеи (приливный тензор, AMR/hysteresis, tree/PM) взяты
в независимую реализацию, код не копировался.

## 5. Какие модели выбраны

- Гравитация: Newtonian; uniform + softened point (φ, a, T); Velocity Verlet (KDK) — ядро,
  RK4 — короткие/переменные шаги; Barnes–Hut θ=0.5 — кандидат для толпы; PM-grid — дальний план
  (ошибка на N=256 25.9%/79.9% — не замена near-field); analytic primitives — default для рунных
  wells; direct O(N²) — эталон.
- Часы: ClockScheduler, `r≥0`, 8-точечная GL-квадратура на изломах; Policy A (min) — default,
  Policy B (reservoir/bounded backlog) — opt-in. Механика в глобальном T; локальные процессы
  в τ; энергия при freeze/unfreeze сохраняется.
- Пространство: SO(3)+t rigid portal (CCD, exactly-once, work ledger); affine chart (объём
  |det|, поток, градиент, active/passive); граф транзакций топологии (generation, rollback);
  extreme proxy с резервуаром (масса+энергия не удаляются).

## 6. Какие FAIL (не скрыты)

1. S06 `analytic_far_field_within_budget`: монополь на r≥4·R_box p95=2.39% > 1% (стартовый
   порог не ослаблен). Кандидат: квадрупольный/выше аналитический патч (новая ревизия SPEC).
2. S06 `tree_scaling_growth_slope_lt`: Python wall-clock slope 1.53 > 1.5 (артефакт Python
   tree-обвязки; счётчики операций O(N log N); нужно C++ измерение — BUILD=NOT_RUN).
3. OPEN: произвольная невыпуклая 3D-геометрия топологии; E3/HIGH-04; SPH/water; persistence
   полей/часов; EM coupling; GADGET-4/Einstein Toolkit UNKNOWN; SpECTRE/AMReX файловые лицензии;
   C++/HLSL не компилировались/не измерялись; независимое ревью отсутствует.

## 7. Как ускорять (GATE F)

- Analytic primitives для малых P; Barnes–Hut с θ-адаптацией под error budget; далёкое поле —
  PM/монополь+квадруполь; near-field direct/tree.
- Dirty frontier по generation: 1 из 64 источников → ×11 (0.041 → 0.0037 c Python).
- SoA/векторизация: ×3.4 против AoS scalar (numpy ≈ SIMD-полосы).
- GPU: только батчевая выборка поля (HLSL `FieldSampleTiledCS.hlsl`, 64 threads/group,
  groupshared tile 32 примитива, UAV barrier, readback; рабочее ~6–16 MB при Q=64k,P=256),
  ledger — CPU double; GPU_NOT_MEASURED; FPS не обещается.

## 8. Общие интерфейсы с EM (PROPOSED)

frame/локальное время/поток заряда-тока/граничный обмен — через тот же `event_id` ledger,
преобразования потока как в affine chart/портале; EM-ветка read-only на базе 7abb51be;
не считать согласованным (см. INTEGRATION_HANDOFF.md §7).

## 9. Как сохранить свободу игрока

Оба даша (V резонансный + double-Shift фиксированный), double jump (аддитивный launch),
все пары/тройки RuneMatrix и скаляры рун не изменены; игрок не потерял ни одного эффекта;
никакие иммунитеты/лимиты не вводились; вычислительный бюджет меняет представление
(analytic/tree/patch/backlog coalesce), а не удаляет состояние. См. RUNE_FIELD_MAPPING.md,
raw/S01.json contract.

## 10. Qwen brief (кратко)

**Top risks**
1. S06 два честных FAIL (монополь 2.39%>1%; Python tree slope 1.53>1.5) — не ослаблены.
2. C++/HLSL не собирались: возможны синтаксические/семантические дефекты в source-only
   кандидате (golden tests не запускались).
3. `CustomTimeDilation` в UE не замедляет Chaos — если Codex примет его за локальные часы физики,
   будет неверная модель; контракт это запрещает.
4. Production `AGravityWellActor` floor/импульс в глобальном dt/non-conservative — нельзя
   выдавать за μ/r²; адаптер должен быть default-OFF.
5. Персистентность: поля/часы не сохраняются (ZoneState/WMS); миграция не реализована.
6. WMS/WGS/ARS/SAR/SPF/AM — чужие контракты не ратифицированы; SAR/Cross-System Coupling UNKNOWN.
7. Внешние лицензии: SpECTRE/AMReX file-level UNVERIFIED, GPL REBOUND не импортировать.
8. S09 покрыл only 2 отложенных события; overflow stress — в S06, не в S09.
9. SMS приливный load mapping — только PROPOSED; E3/HIGH-04 OPEN.
10. Независимого ревью нет; PRODUCTION_ACCEPTANCE=false.

**Точные SHA**: база `7abb51be6d543091abc9835c6a63f0f2b225ccae`; пакеты контекста —
см. ROOT_CAUSE_MATRIX.json (`context_packages`) — AM Numer Core `72763a86…`, Matter Interaction
`e781300f…`, Character Physics `5d6dea12…`, WorldSim `acce7359…`, SMS `6f23e8ea…`, Water RD-2
`021b0929…`, Water RD-3 `b51c5ea7…`, Separation `f6082f32…`, Crafting `84bee5b0…`, SPF-AM
`b9582e2b…`, ARS `b4a31052…`, WMS `d46865db…`, WGS `4da50c0d…`. Внешние: REBOUND
`53c2ec6d…` GPL-3.0; GRChombo `37e65952…` BSD-3-Clause; SpECTRE `c05896b7…` NOASSERTION;
AMReX `3a2daf3f…` NOASSERTION; Chrono `7d1f3b56…` BSD-3-Clause.

**Файлы**: см. manifest.json (полный список с SHA256 и git blob SHA1).

**Команды**:
- `python scripts/run_all.py` (из корня пакета)
- `python -m unittest discover -s tests -p "test_*.py"`
- `python scripts/verify_manifest.py`
- `git diff --check`, `git status --short` (в worktree)
C++ будущее: `cl /std:c++17 /EHsc /I.. SPACETIME_FIELDS_CORE.cpp tests\SPACETIME_FIELDS_GOLDEN_TESTS.cpp`
(NOT_RUN).

**Критерии** — SPEC.json (заморожены, v1.1 pre-run и post-run правки только CHANGELOG).

**10 наиболее опасных проверок (для ревьюера)**
1. `raw/S06.json` → `analytic_far_field.monopole_rel_err_p95` (2.39%) и `scaling.slope_tree` (1.53).
2. `raw/S05.json` → `nonconservative_work` vs analytic 17.5929 (k не перезаписан циклом — исправлено).
3. `raw/S04.json` → знак момента гантели `dumbbell_tau_z` (отрицательный; oracle sign fix).
4. `raw/S07.json` → `equal_timestamp_events` и `snapshot_hash_*` совпадение.
5. `raw/S08.json` → `policy_A/B_residual`, `freeze_unfreeze_cycle_residual`.
6. `raw/S10.json` → `ccd_crossings` (все три скорости =1) и `moving_portal_work_ledger_residual`.
7. `raw/S12.json` → `reachable_from_A=['A','C']`, rollback/stale atomic.
8. `raw/S13.json` → `capture reservoir energy_j`/`mass` и относительный остаток 5.7e-8.
9. `raw/S14.json` → `replay_hash_1==replay_hash_2`, `energy_residual`, `enthalpy_residual`.
10. `raw/S15.json` → все 18 `killed=true` и `baseline_negative_controls` все true.

## 11. Codex handoff (порядок, зависимости, тесты, rollback)

1) Сначала портировать `src/cpp/SPACETIME_FIELDS_CORE.{h,cpp}` в отдельную static-lib и собрать
`SPACETIME_FIELDS_GOLDEN_TESTS.cpp` (без UE); зафиксировать BUILD/TEST_CPP. Rollback: удалить lib.
2) Этап 1 Lab slice: `UStGravityFieldService` (uniform+softened point; φ,a,T) + default-OFF
адаптер к `ApplyGravityStatus`/`AGravityWellActor`; симулировать S01/S04/S05 в C++ + регрессия
существующих тестов. Rollback: флаг OFF → старый путь.
3) Этап 2: `UStClockDomainService` Policy A (битово min) + snapshot; затем B opt-in для
лабораторного домена. S07/S08/S09 эквиваленты; никаких изменений `TimeRatePairClock` по умолчанию.
4) Этап 3: `UStPortalService` (один парный статический портал, CCD, work ledger) + S10/S14;
rollback — сервис OFF.
5) Этапы 4+: topology transactions, affine chart, extreme proxy; EM PROPOSED; persistence
через версионированный слот; невыпуклая геометрия — отдельный проект.
Зависимости: RuneMatrix/RuneEffectSolver → RunePhysicsComponent/RuneCaster → сервисы →
Thermal/Material/Character/Chaos → Persistence. Чужие контракты не ратифицировать.

## 12. Закрытые/открытые пункты пакета

Полный список файлов: `manifest.json` (self-exclusion: manifest.json не включён в собственный
список; SHA256 raw + git blob SHA1; LF policy проверяется verifier'ом).
Проверка целостности: `python scripts/verify_manifest.py`.
