# INTEGRATION-MAP — зависимости экспериментов от подсистем и их статусы

TERRALAB-RUNE-EMERGENCE-RD-1 · исследовательская карта, не контракт.
База: коммит `b2f8c86889e02de101a673810c7593bc092ac0cb`.
Источники статусов проверены в worktree `Game-Rune-Emergence-RD`; главные:
`docs/AM-SPH-INTEGRATION-PREFLIGHT-1/GATE-D.md` (пины/хеши контрактов),
`docs/runes/PHYSICS_RUNTIME.md` (контракт rune-физики),
`docs/SIM-LOAD.md` (LOD/бюджеты), `docs/CANON.md` §13, `docs/NEXT.md`,
`docs/CENTRAL-CHAOS-STATE-SYNC-1/*` (WMS scoped).

## 1. Статусы подсистем (проверено по документам/исходникам)

| Подсистема | Статус | Ключевые факты | Источник |
|---|---|---|---|
| Rune core (матрица/сольвер/компонент) | IMPLEMENTED, parity pinned | 44 руны, asset==RuneTuning parity (Game.Data.RuneEffectParity, run-20261122-210556); opt-in URunePhysicsComponent, legacy 3A неизменен | PHYSICS_RUNTIME.md; Data/data-gates.json |
| SPF | reference-only, NO runtime link | `git grep` 0 SPF/SAR/ARS символов в Game/Source/Game; Game law == SPF R0 legacy; C1/C2 reference-only; гравитационный статус использует Game-local RuneFieldChaos/RuneFieldSI, не SPF-биндинги | GATE-D.md §2 |
| SAR | observe-only, no actuator | budgets/priority/proposals; MEMORY/MB accounting only; SAR_SCHEMA_MATCH=false; runtime_integration=false; actuator_grant=NONE; локальный бюджет — USimLoadGovernorSubsystem+FCore | GATE-D.md §1/§2 |
| ARS | render-only, default OFF | NoCollision; ARS-02 snapshot committed, ARS-03..08 UNCOMMITTED; ARS_AM_RUNTIME_INTEGRATION=false; вода/лёд принадлежат AStTerrainLakeVolume, не ARS | GATE-D.md §2; CANON §13 |
| WMS | scoped PASS (один медный TT5) | WMS_MOVING_LIFECYCLE_VERIFIED_SCOPED + CENTRAL_RUNTIME_PARTIAL_VERIFIED; production OFF cvar `ST.Wms.CopperRuntime`=0 (WmsCopperRuntime.cpp:54-55); multibody/crash recovery/menu load НЕ верифицированы; вода/SPH/REST/лёд вне v1 | CENTRAL-CHAOS-STATE-SYNC-1/manifest.json:3186 (база); REPORT-RU.md, OPEN-BLOCKERS.json (47b9e8a0) |
| WGS | frozen shape contract, unratified baseline | координаты/материалы/вода-дескрипторы; harness Game.WGS.Harness.* (7 тестов в evidence manifest); generator baseline не ратифицирован | GATE-D.md §1; manifest.json unique |
| AM/SPH вода | production stepping OFF, BLOCKED | SPH-PRESSURE-SI-1 BLOCKED (Pressure SI / CFL / REST); HardParticleLimit=4096, ActiveCapGlobal=4096, ActiveCapLocal=512; REST known-red trio; facade freeze/thaw/ledger есть | NEXT.md; GATE-D.md §4; AGENTS.md WATER-2 |
| Thermal propagation | IMPLEMENTED (FI1/FI2/FI3) | граф контактов Chaos PreSolve; HeatSpreads/ContactOxidation/FireSpreads green run-20261122-221442; D2 градиентный fracture в production | Data/data-gates.json DATA-1-F2; RunePhysicsComponent.cpp:855 |
| EM | сеть gate-verified, полевые каналы — island | EM1/EM2/EM3 = pass (em-gates.json): резистивная сеть на GetContactEdges, Кирхгоф, Джоуль P=G·dV² → ApplyHeatEnergy (EMNetworkSubsystem StepNetwork/InjectCurrent); НО FieldState MagneticField не пишется, ElectricPotential не читается (CANON §13:483/884/1143); node charge не унифицирован с StoredCharge | em-gates.json; CANON §13; EMNetworkSubsystem.h:14-27; RunePhysicsComponent.cpp:530 |
| Stellar | island (частично H1) | TheOne/Chaos/Cosmos → Star/Supernova/BlackHole; 5 дефектов LOG-26 (часть исправлена H1, run-20261123-001333); не принят владельцем целиком | CANON §13; STATUS.md H1 |
| Sim-LOD / Governor | IMPLEMENTED | REST/LOCAL ACTIVE/FAR;importance wake 10 с; бюджет тел канон 350; FrameBudgetMs 33.3; CalmP95 28 мс | SIM-LOAD.md §2/§4; GATE-D.md §4 |

## 2. Производительность (докладанные замеры, НЕ мои)

Целевое железо: RTX 3060 Laptop 6 GB, i5 10-го поколения, 32 GB RAM (задача §7;
SIM-LOAD.md §1 подтверждает RTX 3060 6GB как дев-машину).
- Канон LOG-47: 30 FPS = 33.3 мс. Замерено (SIM-LOAD.md §1): покой p50 16.667 /
  p95 17.412 мс; 200 тел p50 20.456 / p95 24.994 / max 34.9 мс. Запас до 33.3:
  ~12.8 мс (p50), ~8.3 (p95). Вода+terrain+VFX обязаны влезть в запас.
- «Цель 16.6» — 60fps-стретч, не канон.
- SPH historical (NullRHI, не FPS): 512×4 median 148.144 мс / max 178.289 мс
  (GATE-D.md §4) — существенно выше бюджета; свежий UE/RHI timing LEASE_BLOCKED,
  FPS не заявляется.
- Бюджет тел: канон 350 (SIM-LOAD.md §4: «тестовый пин 200 был ошибкой, исправлен»);
  WorldRulesData.h:43 ActiveBodyBudget=350. **CANON.md §11 текст «200» устарел**
  относительно SIM-LOAD/кода — расхождение документов, не дефект кода.

Качественные узкие места для долгоживущих схем (НЕ измеренные FPS):
- граф контактов O(пары), MaxCachedPairs=1000 с fairness-ротацией;
- SPH density quadratic в плотной ячейке (DenseWorstCase 261632 вкладов при N=512);
- fracture-каскады ограничены per-world окном + ActiveBodyBudget;
- звёздные фазы и объёмный нагрев — per-tick, будят тела.

## 3. Матрица «эксперимент → подсистемы → риск»

| Эксперименты | Подсистемы | Интеграционный риск |
|---|---|---|
| EXP-01/02 шок, EXP-12 ракета, EXP-14 blink, EXP-15/16 время, EXP-17 реген, EXP-18 некроз, EXP-22 хаос, EXP-24 баланс, EXP-29 жребий | rune core + FractureGC/SliceRouter | НИЗКИЙ: всё в opt-in компоненте, legacy не трогается; UE-прогон за Codex |
| EXP-03 поджиг, EXP-04 градиент, EXP-25 тепловой двигатель, EXP-26 окисление, EXP-27 spread | thermal propagation + Chem Arrhenius + MaterialProfile | СРЕДНИЙ: зависит от графа контактов и данных материала; FI1/FI2/FI3 green |
| EXP-08 пресс Гебо, EXP-09/10/11 звёзды | Stellar + RuneFieldChaos (Game-local) | СРЕДНИЙ/ВЫСОКИЙ: Stellar island, не принят; self-force H1 fix |
| EXP-05 молния-плавление, EXP-20 конденсатор, EXP-21 молниеотвод | EM (island) + StepPassive lightning | ВЫСОКИЙ: EM-остров, ElectricPotential не читается; FEATURE 19 калибровка есть, путь не принят |
| EXP-06/07 вода/лёд | AM/SPH facade + enthalpy + WMS water provider | ВЫСОКИЙ/BLOCKED: SPH stepping OFF, REST known-red, water property split (GATE-D §3.1), WMS water вне v1 |
| EXP-13 коготь-рез | SliceRouter/FractureGC | СРЕДНИЙ: SLICE-визуал RHI blocked (TREE-VIS); cut GC vs SLICE — HUMAN-QUEUE |
| EXP-19 эхо памяти | ApplyMemory + Casting/Snapshot | СРЕДНИЙ: запись есть, replay UNSUPPORTED |
| EXP-23 стабилизатор порядка | rune core positive-part | НИЗКИЙ код, ВЫСОКИЙ дизайн: Order-руны вырождены в пакете |
| EXP-28 Void-экономика | ResonanceComponent + SilentOne | НИЗКИЙ: non-depleting резонанс, Void decay |
| EXP-30 ветровой дрейф | RuneWindSubsystem + SimLoadGovernor FAR | СРЕДНИЙ: FAR tick раз в игровой час = реальный час (LOG-45) |

## 4. Жёсткие ограничения интеграции (запреты задачи §7)

- SAR observe-only: НЕ писать в FCore.Params.ActiveCap*, CFL/REST пороги, не удалять материю;
  только read-only телеметрия → proposal mapping к governor (GATE-D §2).
- ARS и экспериментальный WMS НЕ активировать; WMS production OFF.
- WGS shape contract и Chaos inertia НЕ обходить; выпуклая часть ≤64 вершины
  (иначе AddCollisionConvexMesh децимирует в bounds-box, SIM-LOAD §4).
- WMS MovingClose принят ТОЛЬКО для одного медного TT5 в контролируемой автоматизации;
  НЕ предполагать готовность multibody/crash recovery/menu load.
- SPF reference-only: не строить runtime-биндинги без решения владельца (GATE-D §5).
- Долгоживущие схемы: сохранение состояния, очереди команд, причинная история —
  ТРЕБОВАНИЯ, не реализация. WMS v1 copper-only; вода/SPH/REST/лёд вне scope;
  FCore persistence/quiescence отсутствуют (GATE-D §3.3).

## 5. Открытые контракты-блокеры для экспериментов

1. **Water property split (HIGH)**: MakeWaterProfile hardcodes cp_solid 2090 /
   latent_fusion 334000 против CSV 2217 / 350016; EnvNorm::ReferenceFor(Water)
   constexpr {1000,4217,0.6}. Требуется единый авторитет свойств воды (GATE-D §3.1,
   proposed owner diff NOT applied). Блокирует точные EXP-06/07.
2. **SPH model/CFL/REST decision** (owner): до него production stepping OFF.
3. **WMS water provider**: namespace TERRALAB/WATER_BODY, stable IDs, quiescence —
   proposed, NOT implemented (GATE-D §2).
4. **ARS mutable contract / SAR schema match**: NOT_AVAILABLE / false.
5. **Stellar acceptance**: island, 5 дефектов LOG-26, не принят целиком.
6. **EM integration**: остров; полный путь молния→плавление не принят.

## 6. Что можно проверить существующим runtime без правки ядра

Низкорисковые (всё на opt-in компоненте и существующих хуках, UE-прогон за Codex
после разрешения владельца): EXP-01/02/12/14/15/16/17/18/22/24/28/29.
Среднерисковые требуют инструментализации; высокорисковые заблокированы subsystem-решениями.
Среднерисковые (требуют данных/наблюдения): EXP-03/04/25/26/27/19/30.
Высокорисковые/BLOCKED (не запускать до решений): EXP-05/06/07/09/10/11/13/20/21/23.

Приоритеты и гейты — CODEX-HANDOFF.md.
