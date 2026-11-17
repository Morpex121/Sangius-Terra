# Rune Physics Runtime (Step 3B)

Opt-in физический ран тайм для рунических кастов, встроенный рядом с неизменным legacy-путём
Step 3A. Включается добавлением `URunePhysicsComponent` на цель; без компонента поведение
актора абсолютно прежнее.

## Слои

| Слой | Файлы | Ответственность |
|---|---|---|
| Чистая математика | `Runes/RuneEffectSolver.h/.cpp` | `ValidateChain`, `ComputeCastBasis`, `BuildEffectPackage`, `ComputeHeatExchange`, `ComputeChargeOutflow`. Без side effects, тестируется без мира. |
| Контракты | `Runes/RunePhysicsTypes.h/.cpp` | `RunePhysicsTuning` (именованные константы с единицами), `FRunePhysicsProfile`, `FRuneEffectPackage`, `FRuneCastOutcome`, `FRuneCastContext`. |
| Исполнитель на акторе | `Runes/RunePhysicsComponent.h/.cpp` | Состояние (T, Q, статусы), упорядоченное применение пакета за один каст, импульс/гравитация, сон/пробуждение. |
| Мировой координатор | `Runes/RunePhysicsWorldSubsystem.h/.cpp` | Фиксированный шаг 1/60 (до 8 шагов/тик, бэклог 0.25 c), пассивная релаксация/DoT/статусы, парный теплообмен, контактный заряд, broadphase-кэш 0.1 c. |

## Диспетчер

`URuneMatrix::CastChainAtActorDetailed(Target, Chain, Context)` — ровно один из двух путей:
- Цель с `URunePhysicsComponent` → рантайм 3B (`ApplyCast`), `bLegacyPath=false`.
- Все остальные → legacy Step 3A дословно (урон ThermalShock/скрытие + лечение LifeForce).
Старый bool `CastChainAtActor` сохранён: `AnyEffect()` от detailed-исхода. `FRuneCastContext`
(направление камеры, hit component/bone/position) передаёт `URuneCasterComponent`; дефолт — +X.
`PendingChain` кастером не мутируется. Безопасность: контекст держит только weak-ссылку на
примитив; сабсистем держит weak-ссылки на компоненты и снимает их в `EndPlay`.

## Семантика каста (3B)

1. Валидация ДО любых side effects (1–5 рун, валидные ERuneId, магнитуды [0.1, 10], конечный
   контекст) → `bRejected` при нарушении.
2. Снапшот защиты ДО каста: Factor = 1−R применяется ко всем каналам, кроме лечения.
   Выданная этим кастом защита действует только на последующие касты (длительность 5 c).
3. Thermal shock: урон в Health (или скрытие при фрактуре без Health), затем heal только если
   цель жива; heal = max(0, ΔLifeForce)·100 HP, защитой не ослабляется.
4. Кинетика: полевая дельта скорости ориентируется один раз в базисе каста
   (Forward·x + Right·y + Up·z, вертикальный fallback по Y-оси), кап 30 м/с; персонажи —
   `LaunchCharacter`, симулируемые тела — `AddImpulse(Δv·100, bVelChange=true)` (опционально
   на кость хита), статики — `bUnsupportedKinetics`.
5. Гравитация: статус 3 c, Δg кап 30 м/с²; каждый фиксированный шаг добавляется импульс
   mass·Δg·dt (frame-rate независимый эквивалент непрерывной силы); персонажи — unsupported.
6. Тепло: ΔT = ΔTemp·Factor / эффективная теплоёмкость (материал·(1+влажность), floor 0.1).
7. Заряд: ΔQ·Factor, хранится в диапазоне ±1000.

## Пассивный рантайм (координатор, 1/60 c)

- Релаксация температуры к окружающей (τ=10 c); тепло-DoT 0.02 HP/(c·K) вне зоны
  273.15–333.15 K (кап 20 HP/c), защитой не ослабляется; останавливается по IsDead.
- Пассивный распад заряда (τ=5 c). Контактный заряд: совместная экспонента
  λ_контакт = Σk/τ_контакт (τ=1 c) + λ_пассив; контактная доля распределяется соседям по
  k/Σk. **Контакты — путь разрядки (§5): накопитель получателя НЕ пополняется** — приходящая
  доля уходит из системы; у цели с Health она бьёт током 0.1 HP/ед. (ослабляется защитой
  получателя один раз), без Health просто рассеивается. Возврата/пинг-понга нет: разряжающийся
  узел опустошается быстрее (полная λ, а не симметричный полуприпас).
- Парный теплообмен: E = 0.1·min(cond)·ΔT·dt, кап на энергии выравнивания ΔT/(1/Ca+1/Cb).
- Смерть: HP клампится в 0 (не уходит в минус), harm до heal (убивающий каст не лечит),
  воскрешения лечением нет; после смерти DoT/нагрев/статусы остановлены (IsDead-гейты),
  урон-путь продолжает исполняться (HP остаётся 0).
- Сон: при |T−ambient| < 0.5 K / |Q| < 0.5 остатки снапятся и компонент засыпает; любой каст
  или контактный обмен будит.
- Broadphase (R2): uniform spatial-hash grid — ячейка 2·maxReach, вставка по покрываемым
  ячейкам, уникальные неупорядоченные пары; консервативные bounds (fallback на root);
  компоненты без collision-геометрии в контактах не участвуют. При насыщении MaxCachedPairs=1000
  — fairness-ротация окна, а НЕ ранний return: пары не теряются молча (DroppedPairCount
  диагностируется). Период 0.1 c. Диагностика: GetActivePairCount/GetDroppedPairCount/
  GetBroadphaseCandidatesLast/GetBroadphaseMicrosecondsLast.
- Fixed-step ядро (R2-доказано при 30/60/120 FPS): интеграл Δg совпадает (±2.5 м/с на окне),
  hitch → bounded catch-up (бэклог 0.25 c отбрасывается сознательно, dropped_steps виден);
  кинетика на Character — отложенный movement-tick и аддитивная (LaunchCharacter поверх
  живой скорости).

## Тесты

`Saved/RuneTests/physics_3B/` — 10 групп утверждений (72 проверки), реальная игра
(`-game -nullrhi`, L_TestRoom) с настоящими тиками Chaos и временем-управляемым драйвером
(игра идёт без ограничения FPS — шлюзы по секундам, не кадрам). Запуск:
`python Saved/RuneTests/physics_3B/run_physics_3B.py` → артефакты: `run_full_log.txt`,
`run_extract.txt`, `run_metadata.json` (argv/returncode), `summary.txt`.

R2-прогон (после правок §5/broadphase): старый suite как есть — 70 PASS + 2 ожидаемых FAIL
(оба G9-заряда до-§5 семантики: «Q_B received contact share», «Q_A decayed 3..20» — при
односторонней разрядке Q_A успевает опустеть до 0); исправленный R2-suite
`coverage_r2/physics_3B_r2.py` — **PASS 72/72** (G9' = Q_B==0 AND контактный урон; G9-a =
полная разрядка A). Критерии A–E с допусками: `coverage_r2/TESTPLAN.md`, доказательства —
`coverage_r2/SUMMARY.md`; тепловой инвариант star_heat — 44/44.

## Ограничения

### F3 momentum observability

Momentum diagnostics are SI-authoritative and read-only: absolute linear momentum is `p = m*v`, while applied impulse change is recorded separately as `Δp = m*Δv`. Requested/applied Δv and gravity impulse `m*Δg*dt` are finite-validated; UE centimetre boundary conversion is explicit. The conversion helpers (`MetersToUECm`, `UECmToMeters`, `MetersPerSecondToUECmPerSecond`, `MetersPerSecondSquaredToUECmPerSecondSquared`, and `UEImpulseToSI`) are boundary helpers only; they do not change the authoritative SI values.

The `FRuneMomentumDiagnostics` flags are intentionally conservative:

- `bMassKnown` is true only when a simulating primitive supplies a finite runtime mass. `MassKg` is never inferred for characters, kinematic/static paths, or fracture debris.
- `RequestedDeltaVms` records the cast request. `AppliedDeltaVms`, `DeltaMomentumKgMs`, and `bAppliedDeltaKnown` describe an observed result, not merely a call to the physics API.
- Simulating primitives expose runtime mass and record the requested Δv, but Chaos `AddImpulse` is asynchronous, so the component does not claim the Δv was observed at dispatch time. Gravity records the finite per-step impulse `m·Δg·dt`; unsupported gravity remains explicitly unknown.
- Characters and other kinematic paths report unknown mass and unknown applied momentum rather than inventing values. A successful `LaunchCharacter`/impulse dispatch is therefore not equivalent to an observed Δv.
- F4 fracture snapshots report per-cell volume/mass separately from intact aggregate volume/mass. The prototype uses 30 cm debris cubes on a 33 cm pitch inside a 100 cm intact cube, so gaps are intentional: total cell mass is not asserted to conserve intact mass (`bMassConservationUnknown`/`bCellCoverageGap`). No conservation correction or threshold is enforced. Voxel fracture scatter preserves each cell's existing/assigned velocity and has no aggregate momentum observation contract; aggregate voxel momentum is explicitly unknown. The scatter path is not retroactively converted into a fabricated `FRuneMomentumDiagnostics` value.
- Angular momentum and torque are outside F3 and explicitly `NotImplemented` (`bAngularNotImplemented=true`).

Consequently, a finite diagnostic means that the values actually present are numerically safe; it does not imply that an unknown mass, asynchronous physics result, or aggregate fracture momentum has been measured.

- Сеть: side effects только на авторитете (не-авторитетный клиент с net-owner'ом — no-op);
  репликации состояния T/Q/статусов пока нет.
- Профиль материала задаётся явно (`SetProfileFromMaterial` / `AddToActor`); угадывания по
  имени меша нет. Существующие ассеты физику не получают (opt-in).
- Теплообмен симметричен по парам и снимается снапшотом энергий на шаге; DoT считается по
  мгновенной температуре шага.


## F1 calibration contract (2026-09)

F1 adds a data-only calibration boundary; existing gameplay formulas and voxel visuals are unchanged. SI units are authoritative internally (`kg`, `m`, `s`, `K`, `J`, `W`); conversion to UE centimetres occurs only at integration boundaries. `FRuneBodyGeometry` accepts an explicit volume override or derives an SI volume from collision extents, then computes `mass = density × volume`. Invalid/non-finite extents or density set a diagnostic safe-fallback flag and use a minimal positive volume; invalid density yields zero mass rather than propagating NaN/Inf.

`FRunePhysicsProfile` physical fields (density, specific heat, conductivity, fracture energy, friction, restitution) are calibration assumptions, not gameplay canon. `FEnergyLedger` models closed-world accounting: `E_magic_input = ΔE_thermal + E_kinetic + E_fracture + E_charge_equivalent + E_loss`, with every term finite and non-negative and charge remaining a gameplay quantity rather than Joules. Focused F1 automation covers unit conversion, geometry/mass, fallback diagnostics, and ledger residual/conservation invariants. Fixed-step runtime behavior remains covered by the existing physics suite and is not changed by F1.

**F1 evidence (2026-09-30):** the editor-context focused run used `UnrealEditor.exe` (not `UnrealEditor-Cmd`, not `-game`) with `Game.Runes.Physics.F1_Contracts`. Report `Saved/RuneTests/f1_focused_editor_20260930/index.json` is authoritative: `succeeded=1`, `failed=0`, `notRun=0`, `warnings=0`, `errors=0`. The companion `process.log` is empty and the captured process-exit value was blank; therefore those files are not used as the pass criterion. The exported automation index is the authoritative result. No full regression was run.

**F4 evidence (2026-09-30):** native `Game.Runes` regression against the rebuilt DLL is authoritative in `Saved/RuneTests/f4_regr_fullbuild_20260930_skip_sdk/index.json`: `succeeded=4`, `failed=0`, `notRun=0`, `succeededWithWarnings=0`, warnings/errors 0. It covers F1_Contracts, F2_Ledger, F3_Momentum, and F4_FractureSnapshot. The runner used `UE_SKIP_UBT_SDK_SETUP=1` only to bypass irrelevant LinuxArm64/VisionOS AutoSDK setup validation; no project/config/assets/maps changed. F4 reports 30 cm per-cell volume/mass and intact 100 cm aggregate volume/mass independently. Because cells are 30 cm on a 33 cm pitch, gaps are intentional and cell debris mass is not claimed to conserve intact mass (`bMassConservationUnknown`/`bCellCoverageGap`).


## F5 source/sink diagnostic contract (source microstep; native validation pending)

`FRuneSourceSinkObservation` / `FRuneSourceSinkLedger` define ownership, not a new gameplay accounting system. Environment owns `EnvironmentSourceEstimateJ` (the MagicBackground input/source estimate); Solver owns cast-temperature/charge attribution; WorldSubsystem owns contact-heat transfer; ChargeFlow owns contact/passive charge sinks. One ledger describes one event/step; each channel can be recorded once. Wrong ownership and duplicate channels are rejected and diagnosed; either violation makes `AreAllKnown()` false. Empty ledgers and unavailable observations remain Unknown, not known zero.

Amounts in the ledger are finite/nonnegative **magnitudes in each channel's native units**. Signed cast deltas must not be inserted as negative energies: attribution requires an explicitly chosen magnitude; no runtime conversion/integration is added in this microstep. Negative, NaN, infinite, or unavailable inputs are retained as Unknown rather than clamped into conservation. `FRuneContactPairObservation` separately accepts finite signed gameplay heat transfer and records `A=-transfer`, `B=+transfer`; either sign is valid, with equal/opposite residual zero. `FRuneChargeSinkObservation` accepts total outflow/contact-share magnitudes, validates `0 <= contact <= total`, and partitions passive=`total-contact` without recording total as a third sink.

Calibration limitations: MagicBackground's existing `W=1/(1-0.5*MB)` is an excitation/heat-capacity gameplay weight, **not a measured Joule source**. The source estimate remains unavailable until a calibrated mapping is approved. Gameplay heat transfer, kelvin attribution and charge units are not summed with Joules. These helpers are data-only and are not yet wired into runtime event storage; `AreAllKnown()` describes recorded observations only, not full-world conservation or coverage of every channel. Existing `MagicBackgroundWeight`, `ComputeHeatExchange`, and `ComputeChargeOutflow` are unchanged. Authority remains local runtime; no replication, authority gate, discovery, asset or map change is introduced.

Focused test source: `Source/Game/Runes/RunePhysicsF5Test.cpp`, native name `Game.Runes.Physics.F5_SourceSink`. Covers ownership, duplicate rejection, pair residual and reverse sign, contact/passive partition, valid zero versus unavailable zero, negative/NaN/infinite Unknown semantics. Build and native execution are intentionally deferred until parent review; no F5 green claim is made.


## Isolated runtime-generated SI stand (implementation 2026-10-01)

The physics map now has an automatic, map-scoped lifecycle fallback in `PhysicsRoomLifecycleSubsystem`. `OnWorldBeginPlay` detects `L_PhysicsTestRoom` independently of any Blueprint GameMode parent/override, then retries every 0.25 seconds until a local PlayerController has a possessed pawn. It spawns a transient room at the pawn location plus control-forward 450 cm and Z +100 cm (camera-relative and visible), rather than a fixed +200 m offset. Logs use `PHYSROOM init attempt`, `PHYSROOM init fail`, and `PHYSROOM init success`; diagnostic CVar `Rune.PhysicsRoom.RoomLifecycle` is 0=idle, 1=waiting, 2=ready, 3=failed.

Exact real-RHI launch:
`UnrealEditor.exe Game.uproject /Game/SangiusTerra/PhysicsTest/Maps/L_PhysicsTestRoom -game -windowed -ResX=1280 -ResY=720 -NoSplash -stdout -FullStdOutLogOutput -abslog=Saved/Logs/editor_game_room_lifecycle.log`

The native console commands remain available: `Rune.PhysicsRoom.Cast`, `Rune.PhysicsRoom.Dump`, and `Rune.PhysicsRoom.Exit`. No map is saved; this is a local authoritative prototype, not multiplayer replication.

### Controls and manual evidence

1. Enter the room; inspect four labeled forms: compound tree (cylinder trunk and rounded canopy), asymmetric rounded rock, elongated cylinder bar with rounded/beveled ends, flat rounded **finite water proxy**. Engine BasicShapes are loaded at runtime; no custom generated assets/plugins/modules.
2. Look at an item within 6 m, hold **F** and move the camera; release F to drop. A visibility trace must hit a stand item. Fixed-step target is clamped to room bounds; acceleration <=25 m/s2 (force <=25*mass N), speed <=8 m/s, mass <=2000 kg, authority/activity/error guards. Yellow debug-rendered sphere indicates selection; red sphere + red world label indicates persistent failure. This is visible debug line rendering and text, not unsupported bare CustomDepth. Use Development build with on-screen/debug drawing enabled; Shipping visibility is not promised.
3. Use the existing rune caster on an item: `RuneMatrix` detects the SI item **before** legacy physics and routes to `ApplyRoomCast`. Alternatively `Rune.PhysicsRoom.Cast` sends deterministic Fehu/Uruz to every active item. Capture before/after labels (K/Q), movement, ledger source, and physical fragments on a shock-producing chain (e.g. Fehu/Isa/Fehu). A cast may legitimately have no fracture when shock does not exceed the explicit threshold.
4. `Rune.PhysicsRoom.Dump` writes exact category phases/reasons/evidence/count/time and ledger under `Saved/RuneTests/PhysicsRoom/snapshot-<timestamp>-<frame>.txt`. Log prefix `PHYSROOM`. Dumps are diagnostics, **not savegame state**. Automation remains Unknown until external verification; unobserved contact/drag/fracture categories never implicitly Pass.
5. Exit and re-enter to reset the stand; original map actors remain untouched. Record screenshots in real RHI and capture the snapshot/log externally. No screenshot/runtime evidence exists for this implementation yet.

### Explicit effective profiles

| Item | Volume m3 | Density kg/m3 | Mass kg | cp J/(kg K) | k W/(m K) | friction | restitution | fracture work J |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Tree | .09 | 650 | 58.5 | 1700 | .15 | .55 | .20 | 180 |
| Stone | .024 | 2600 | 62.4 | 790 | 2 | .70 | .12 | 500 |
| Bar | .0059 | 7850 | 46.315 | 490 | 45 | .40 | .30 | 1400 |
| Finite water proxy | .0138 | 1000 | 13.8 | 4184 | .60 | .10 | .02 | 80 |

Volumes are explicit effective material quantities for the compound visual forms, not exact triangle-union measurements. Translation collision uses **conservative spherical proxies** (radii 1.1/.6/1.05/.8 m); visible geometry is non-cubic, but collision is not shape-exact. No fluid simulation, angular integration, deformable bar, real fracture mesh, electric Joule mapping, or ambient heat bath is claimed. Water is bounded finite mass rendered as a flattened sphere. Engine meshes must be available/cooked. Missing meshes get persistent RoomAssets failure.

### Executable conservation model (not observability-only)

The stand deliberately does **not** add `URunePhysicsComponent` or enable Chaos simulation: only the SI room executor advances stand state, preventing double integration. Internals use kg/m/s/K/J/W; renderer boundary multiplies position by 100. Each 1/120 s step integrates exact ballistic gravity. Room/pair restitution and Coulomb-like friction impulse execute on velocity; mechanical change and overlap-position gravitational work are projected into thermal stores. This energy-projection collision approximation can transfer signed thermal/mechanical energy and is not a high-fidelity thermodynamic/contact solver. Pair Fourier transfer `Q=min(k)*.01/.02*(Ta-Tb)*dt` J is capped at equalization and applied equal/opposite. Temperatures below zero or nonfinite observations halt the room rather than silently substituting zero.

Ledger enforces `thermal + kinetic + potential + fracture + loss = initial + signed magic + signed external work`; thermal store is absolute `m*cp*T`, potential is relative to floor, and no open ambient reservoir exists. Friction/restitution losses become internal heat; LossJ is currently zero (no external dissipative sink), not an invented residual-balancing term. Drag force work is attributed to ExternalJ. Residual > `.01 J + 1e-9*abs(initial)` pauses all integration and persists Ledger flags. Backlog >.25 s pauses instead of silently dropping time. The renderer/HUD exposes all ledger channels.

Cast calibration: 12000 J **per target per cast**, half reserved as thermal cap; remaining work funds bounded kinetic change and requested fracture (reserved before motion). Existing solver temperature request maps to `m*cp*deltaT` J; gravity package becomes one fixed-step impulse, **not legacy three-second gravity status**. Solver thermal-shock gameplay unit maps to 10 J of fracture request; explicit material creation work must fit remaining budget. Charge remains separate gameplay Q with exponential five-second decay and no electrical energy claim. Brake kinetic work returns to thermal store; cooling is signed magic extraction. Actual signed changes, not requested package values, own MagicJ. Legacy gameplay formulas are unchanged outside new SI target dispatch.

Fracture allocates four equal masses with a subtraction remainder, checks sum tolerance `1e-9*parent mass`, and retains intact parent on invalid allocation/spawn rollback. Children inherit temperature/velocity/quarter charge; intact parent becomes inactive and is excluded from all energy/mass summation. Creation work is a separate fracture store funded by cast. Fragments start colocated and are separated by conservative contact projection, preserving inherited momentum; angular momentum is outside this stand. This path does not call the old 27-cell helper or alter its historical diagnostic contract.

### Unexecuted native automation source

`Source/Game/Runes/RunePhysicsRoomTest.cpp` defines:
- `Game.Runes.Physics.Room.SIContracts`: profiles, signed heat/equalization, invalid rejection, impulse work, mass split, closed ledger/nonfinite failure.
- `Game.Runes.Physics.Room.RuntimeCategories`: isolated world/four runtime geometries, 15 category records, fixed stepping/conservation, bounded deterministic drag hook and work, all-material cast effects, real dispatcher integration, fracture mass/momentum/funding, sticky failures and residual halt.

These are source tests only: **no UHT/build/automation/PIE was run** by instruction. External verifier must authorize and execute build, both tests, existing Game.Runes regressions, real F hold/release, renderer visibility, console entry/exit, snapshot output, missing-asset/low-budget/authority failure paths, and runtime stress. Do not treat an in-game Pass phase as external acceptance evidence.
