# INTEGRATION-MAP — зависимости, статусы, сохранение состояния машин (RD-2)

TERRALAB-FIELD-MATTER-COUPLING-RD-2 · source-only, offline. Runtime NOT RUN.
База: `2c3a6fe7` (RD-1 HEAD), дерево `9eb8f2b3`, родитель `b2f8c868`.
Статусы подсистем НЕ повышены; проверены по исходникам/документам worktree.

## 1. Границы подсистем (проверено, статусы сохранены)

| Подсистема | Статус | Факт | Источник |
|---|---|---|---|
| Rune core | IMPLEMENTED, parity pinned | 44 руны; opt-in URunePhysicsComponent; legacy 3A неизменен | PHYSICS_RUNTIME.md; data-gates |
| SPF | REFERENCE_ONLY, no runtime link | SPF runtime-биндингов нет (Game law == SPF R0 legacy); гравитация через Game-local RuneFieldChaos. Уточнение RD-2: утверждение GATE-D «0 SPF/SAR/ARS символов» устарело — ARS-исходники присутствуют (22 файла), но это shadow/visual слой, не runtime-линк SPF | GATE-D.md §2; git ls-tree ARS/ |
| SAR | observe-only, no actuator | shadow-адаптер FArsSarShadowAdapter (ARS/ArsContracts.h:96-125); MEMORY/MB only; SAR_SCHEMA_MATCH=false; actuator_grant=NONE | GATE-D.md §1/2 |
| ARS | render-only, default OFF | IsDefaultActivationEnabled()==false (ArsContracts.h:112); NoCollision; ARS-03..08 uncommitted | GATE-D.md §2 |
| WMS | scoped: один медный TT5 | WMS_MOVING_LIFECYCLE_VERIFIED_SCOPED (manifest.json:3186); cvar ST.Wms.CopperRuntime=0; multibody/crash/menu-load НЕ верифицированы; вода/SPH/REST/лёд вне v1 | CENTRAL-CHAOS-STATE-SYNC-1; WmsCopperRuntime.cpp:54 |
| WGS | frozen shape contract, read-only harness | wgs.terralab.projection/1; координаты mm→cm; вода descriptor-only; generator baseline не ратифицирован | StTerrainWgsNativeReadonlyHarnessTests.cpp; GATE-D §1 |
| AM/SPH | stepping OFF, BLOCKED | SPH-PRESSURE-SI-1 BLOCKED; REST known-red; caps 4096/512; facade freeze/thaw/ledger есть | water-gates.json; NEXT.md |
| Thermal | IMPLEMENTED (FI1/FI2/FI3) | граф контактов PreSolve; HeatSpreads/ContactOxidation/FireSpreads green | field-gates.json; data-gates |
| EM | сеть gate-verified, полевые каналы ISLAND | em-gates EM1/2/3 pass (Кирхгоф/Джоуль); MagneticField не пишется, ElectricPotential не читается (CANON §13) | em-gates.json; CANON §13:483/884/1143 |
| Stellar | ISLAND (H1 частично) | Star/Supernova/BlackHole; stellar-gates H1+H1-fix green 6/6, но не принят владельцем целиком; H2 pending | stellar-gates.json; CANON §13 |
| Sim-LOD | IMPLEMENTED | REST/LOCAL/FAR; бюджет тел 350; FrameBudgetMs 33.3; importance wake 10с | SIM-LOAD.md; WorldRulesData.h:43 |

## 2. Сохранение состояния машин (требования, не реализация)

| Машина | Какое состояние нужно сохранять | Поддержано сейчас | НЕ поддержано |
|---|---|---|---|
| Термошоковый пресс (EXP-01) | T/Phase осколков, леджер инъекций | состояние тела (компонент), MagicInjectionJBySource | персистентность fracture-каскада; WMS групп |
| Contacto теплоперенос (EXP-25) | T тел, граф контактов, residual | T компонента; граф контактов runtime | персистентность графа; джоулевый баланс (contract-only) |
| Регулятор Balance (EXP-24) | LF/DF/Ent, уставка | состояние компонента | персистентный регулятор; replay |
| Ракетные салазки (EXP-12) | скорость/импульс, позиция | симуляция Chaos runtime | WMS moving для групп (scoped один TT5) |
| Термометр памяти (EXP-19) | EchoTemperatureK, MemoryEchoLevel | запись в компонент | **replay UNSUPPORTED**; персистентность эха |
| Time-stop (EXP-15) | CustomTimeDilation, статусы | runtime dilation | персистентность dilation через save |
| Blink (EXP-14) | позиция | runtime teleport | — |
| Void-экономика (EXP-28) | VoidEnergy, резонанс, практика | ResonanceComponent (персистентность через save игрока) | — |
| Градиентный раскол (NEW-01) | σ/tensile, T surface/core | ThermalPropagation runtime | персистентность градиента |
| Тепловой каскад (NEW-02) | burning/fuel тел, граф | runtime | персистентность spread |

**Replay НЕ утверждается.** WMS scoped только на один медный TT5 в контролируемой
автоматизации; не расширять на группы, crash/menu-load. Долгоживущие контуры
требуют персистентности поля/регулятора/причинной истории — это требования, не факт.

## 3. Зависимости, исключаемые из первой демонстрации

Первая демонстрация (RD2-G1: EXP-01/15/14/18) самодостаточна на:
opt-in URunePhysicsComponent + FractureGC + HealthComponent + ResonanceComponent.
Исключить:
- WMS-save (multibody не верифицирован) — демонстрации в обычной игре WMS off.
- SPH water stepping (OFF) — вода только энтальпия/фаза, не SPH.
- EM field-каналы / Stellar acceptance — только после RD2-G4 решений.
- Replay эха / персистентное поле / регулятор T — не реализованы.
- Граф контактов для G1 не обязателен (fracture/blink/time-stop/necrosis локальны).

## 4. Производительность (докладанные замеры, НЕ мои; RTX 3060 Laptop 6GB)

- Канон LOG-47: 30 FPS = 33.3 мс. Покой p50 16.667/p95 17.412; 200 тел p50 20.456/
  p95 24.994/max 34.9 (SIM-LOAD.md §1). Запас ~12.8 мс (p50).
- Бюджет тел 350 (WorldRulesData.h:43; CANON.md §11 «200» устарел).
- SPH historical NullRHI: 512×4 median 148 мс (GATE-D §4) — выше бюджета; свежий
  UE/RHI timing LEASE_BLOCKED, FPS не заявляется.
- Качественные узкие места машин: граф контактов O(пары) MaxCachedPairs=1000;
  fracture-каскад per-world окно + бюджет; 60 Гц цикл регулятора (вариант C) вне физики.

## 5. Запреты интеграции

- Не включать подсистемы: SPH stepping OFF, SAR observe-only, ARS default OFF,
  WMS experimental OFF сохранены.
- Не обходить WGS shape contract / Chaos inertia (выпуклая часть ≤64 вершины).
- Не расширять WMS scoped на группы/crash/menu-load.
- Не дублировать центральную ветку / MULTIBODY PREFLIGHT.
- SPF reference-only: не строить runtime-биндинги без решения владельца.
- Не повышать статусы подсистем; ISLAND/BLOCKED сохранены.
