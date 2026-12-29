# SYSTEM-MAP — Sangius Terra / Adaptive Matter

Дата карты: 2026-12-29. Базовый коммит игрового репозитория: `075d1957` (ветка
`codex/r3-alpha1-integration`, потомок `master edf378e7`, +494 коммита).
Источники карты: атлас `AM-PHYSICS-ATLAS-1` (рабочее дерево, 29.12), реестр
`TERRALAB-PACKAGE-STATUS.md` (29.12), `ALPHA-SYSTEMS.md` (этап 14),
`CENTRAL-FINAL-RD-INTEGRATION-1/REPORT.md` (26.12), инвентаризация веток
CLOUD-LAB-SYNC-1 (60 веток, 73 пакета).

Уровни доказательности (Gate F): DESIGN_ONLY → STATIC_REVIEW →
CPU_PROTOTYPE_VERIFIED → CPU_TESTS_PASS → UE_BUILD_PASS → UE_RUNTIME_PASS →
GPU_VERIFIED → INTEGRATED. Статусы ниже взяты из отчётов проекта; новые PASS
без прогонов не присваивались.

Пути в зеркале: `project/Source/Game/<Dir>` = локально
`Game-R3A/Game/Source/Game/<Dir>` (коммит 075d1957). Внешние фреймворки:
`project/External/SPF` (SangiusPhysicsFramework, master `f57118ec`),
`project/External/SAR` (SangiusAdaptiveRuntime, main `20b3162`).

## Текущая альфа

Alpha13, статус `PARTIAL_DELIVERED` (ALPHA-STATE.json). Базовый коммит поставки
`6a68fddd`, поставка `TerraLab-Genesis-Alpha13/Play-Forest.cmd` (коммит f49bb887).
Активный этап 14: сверка владельцев данных WGS/World/WMS/SPF/Chaos и адаптеров
ARS/SAR/SimLoad. Блокер этапа 01a: контакт с грунтом под действием Gebo.
Win64-пакеты: TerraLab-R3A-Win64 (Cook OK, CSV exit 777003 открыт).
Production SPH stepping выключен; CSR только в тестах. Known-red REST:
`Game.Terrain.LakeSleepReturnsMass`, `Game.Water.SphLedgerThawLatticeStep`,
`Game.Water.SphSleepFullPath`.

## Системы (атлас A–O)

### A. Механика и столкновения
- Назначение: Chaos владеет позой/движением; захват G, боковой контакт в главных осях, ответный импульс персонажу.
- Состояние: SOURCE_ONLY для новых реакций захвата (правки после 075d1957 не собраны); архив T85 — жизнь обломка.
- Исходники: `CharacterPhysics/`, `Characters/`, `Physics/`, `Playable/PlayableWoodGrip.cpp`.
- Зависимости: Chaos (UE), каталог H, персонаж L.
- Контракты: `R3Contracts/`, гейты `Source/Game/Combat/combat-gates.json`, `Creature/creature-gates.json`.
- Интеграция: часть (character-physics-native-1 5d6dea121 перенесён частично).
- Тесты: UE automation (UE_REQUIRED); CPU-модель контакта — research/WorldSimulation/CHARACTER-PHYSICS-*.
- Ограничения: трение/упругость всех пар не идентифицированы; общая пластичность не показана.
- Открытые: F02 тяга захвата, суставная модель; проверка под сборкой.
- Без UE: да для CPU-модели импульсов/контакта (python/C++ прототип).

### B. Гравитация и аномалии
- Назначение: источники μ (м³/с²), приливные вклады в воду, GravityWellActor, космические руны.
- Состояние: SOURCE_ONLY; AM FP64 (TidalDifferentialAccelF64) частично в игре.
- Исходники: `Runes/GravityWellActor.*`, `AM/`, `Physics/` (Stellar).
- Интеграция: часть (spacetime-and-gravitational-fields-rd-1 70bbb4dee; am-numerical-core-native-1 72763a869).
- Тесты: `Physics/stellar-gates.json` (UE); CPU-эталоны в research/MatterInteraction/SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1.
- Ограничения: нет доказанной самогравитации; фон и a_min нарушают единую пару сил.
- Без UE: да (численные эталоны, орбитальные/приливные модели).

### C. Электричество
- Назначение: сеть контактов (потенциалы, токи, джоулев нагрев), отдельный заряд руны NodeCharge/StoredCharge.
- Состояние: SOURCE_ONLY; игровая EM-сеть передаёт заряд и нагревает тела (часть electromagnetic-matter-interaction-rd-1 3e2d2f22d).
- Исходники: `Physics/EMNetworkSubsystem.*`, `Physics/EM*Tests.cpp`, `Runes/`.
- Контракты: `em-gates.json`; SPF Circuits/RLC/Induction/EddyCurrent — внешние решатели (`project/External/SPF`).
- Ограничения: WMS 1.1 не хранит поле сети; риск наследования полного заряда при разделении (C4–C11 атласа); инжекция не проверена.
- Без UE: да (python/C++ модели сети; SPF-тесты CPU).

### D. Магнетизм
- Назначение: F=q(v×B), намагниченность материалов.
- Состояние: ApplyLorentzForce CODE_VERIFIED; источник ненулевого B в игровом C++ НЕ установлен (UNKNOWN).
- Исходники: `Physics/EMNetworkSubsystem.*`, `Materials/MaterialProfile.h`.
- Открытые: полный Maxwell/H/индукция/домены не реализованы в просмотренной области; магнит притянуть железо нельзя.
- Без UE: да (исследование источника B, эталоны Лоренца).

### E. Тепло и фазы
- Назначение: энтальпия h=U/m, фазовые плато, контакт/излучение/термошок, прогноз пара.
- Состояние: T34 проверяет отдельный цикл; общая связь с SPH SOURCE_ONLY; REST-THERMAL-1 принят в границах однофазной воды.
- Исходники: `Materials/ThermalPropagationSubsystem.*`, `Materials/MaterialStateComponent.*`, `AM/`, SPF Thermal.
- Контракты: `Materials/field-gates.json`, `mat-gates.json`, `materials-gates.json`; CANON §5, MATERIALS-CANON.md.
- Ограничения: размерность контактного масштабирования требует проверки; замкнутая конвекция не доказана; конденсация не гарантирует возврат пара между объёмами.
- Без UE: да (SPF thermal CPU-тесты, materials.csv, энтальпийные эталоны).

### F. Вода, лёд и SPH
- Назначение: резервуар спокойной воды, активные частицы SPH (Tait EOS, CFL-подшаги), лёд, плавучесть, сон/пробуждение.
- Состояние: FAIL в трёх архивных REST-тестах; T79 отдельный кадр; новые правки SOURCE_ONLY; production stepping OFF; SPH-PRESSURE-SI-1 BLOCKED (принята только размерность и LOG-52 на 93b7b037).
- Исходники: `Runes/WaterSphCore.*`, `WaterSphNeighbors.h`, `WaterSphCoarsen.cpp`, `WaterSphWorld.cpp`, `WaterIceMotion.cpp`, `RuneShallowWaterSubsystem.*`, `RunePhysicsWorldSubsystem.*`, `Terrain/StTerrainLake*`.
- Контракты: `Runes/water-gates.json`; CANON LOG-50/51/52; бюджет caps 512/4096, splash 3000.
- Интеграция: часть (water-system-comprehensive-rd-2 — отдельный режим Play-World-Water; am-sph-physical-candidate-1 de40b0c4 — только SoundSpeed; simulation-optimization-rd-2 ab4f3497 — CSR EXPERIMENTAL_OFF).
- Открытые: SPH-PRESSURE-ENERGY-1 (работа давления vs плотность), CFL, SPH-RESOLUTION-CONSISTENCY-1, три known-red REST.
- Без UE: да — CPU-ядро SPH самодостаточно (research/Water/* + AM-SPH-PHYSICAL-CANDIDATE-1, clang++ -std=c++17).

### G. Газ и пар
- Назначение: локальный прогноз облака 5³ ячеек, парциальное давление, перенос по разности давлений.
- Состояние: GasCore→TerraSteam диагностика CODE_VERIFIED; устойчивый мировой газ NOT_IMPLEMENTED.
- Исходники: `World/TerraSteam.h`, matter-interaction-native-1 (research/_source).
- Ограничения: нет обратного потока в материал, адвекции дыма, работы расширения.
- Без UE: да (CPU-модель газа, python-эталоны MATTER-INTERACTION-RD-1).

### H. Каталог и состав
- Назначение: materials.csv 5286 ID / 9 физических классов; m=ρV; состав и массовые доли.
- Состояние: SOURCE_ONLY по полноте; DATA-WORLD-1 pass 13/13 run-20261207-125056 (UE).
- Исходники: `Data/MaterialData.cpp`, `Data/materials.csv` (в `project/Documentation/data/`), генераторы `Data/generate_*.py`.
- Контракты: `Data/data-gates.json`; CATALOG EXPANDABLE (DATA-COUNT-FREE) — не фиксировать число строк в коде.
- Без UE: да (validate_materials.py, count_materials.py — CPU).

### I. Химия и огонь
- Назначение: контактные реакции пар материалов, горение с расходом топлива, окисление→проводимость.
- Состояние: контакты CODE_VERIFIED; замкнутая атмосфера горения NOT_IMPLEMENTED.
- Исходники: `Materials/MaterialContactReactions.cpp`, `Physics/MaterialReactions`, `Runes/RuneWindSubsystem.cpp` (FireSpread).
- Контракты: `chem-gates.json`; CANON LOG-46 (Arrhenius).
- Без UE: да (python-модели реакций, SPF).

### J. Конструкции SMS и FEM
- Назначение: опоры/настил мастерской, связность, сечения (τ=1.5V/(BH)), локальная 2D FEM-сетка.
- Состояние: SOURCE_ONLY; SMS continuum FAIL/BLOCKED по CENTRAL-FINAL; SmsConnectivity/FEM/Sparse дают диагностику M.
- Исходники: `SMS/` (SmsConnectivity, SmsFEM, SmsSparse…), `Playable/PlayableYardJoint.cpp`; research/StructuralMatter/* (RD-1/2/3, REFERENCE, REMEDIATION, NATIVE + _source).
- Открытые: полная 3D пластичность, усталость, трещины, перидинамика; E9/E12 не доказывают механику конструкций.
- Без UE: да (эталонные задачи STRUCTURAL-REFERENCE-RD-1, python/C++ решатели).

### K. Пространство и часы (Adaptive Time)
- Назначение: разные интервалы актора/пары/накопителя/смены; фикс. физика 1/60, максимум 8 догоняющих шагов.
- Состояние: новая сериализация SOURCE_ONLY; перенос времени из grid_stepper BLOCKED (остаток 35 мс вместо 5); FixedAccumulator ALREADY_IMPLEMENTED.
- Исходники: `World/SimLoadGovernor.*`, `Runes/RunePhysicsWorldSubsystem.cpp`, `Central/`; research/AdaptiveTime/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1.
- Контракты: `World/simload-gates.json`; SIM-LOAD.md / SIM-LOAD-ADDENDUM.md.
- Без UE: да (модель шага/остатка, тест e9b1ee33 ADOPTED_VERIFIED_SCOPED).

### L. Персонаж и груз
- Назначение: CharacterMovement + носимая партия WMS; M=m₀+mг, пересчёт пределов, F11 импульс.
- Состояние: новый контакт SOURCE_ONLY; старый наблюдатель не доказательство толчка.
- Исходники: `CharacterPhysics/`, `World/TerraCargo.cpp`, `Playable/PlayableWoodGrip.cpp`.
- Без UE: частично (CPU-модель груза/импульса да; капсула — UE).

### M. Крафт и переработка
- Назначение: рез→части+стружка+пыль; фасовка, сухая смесь, сортировка по плотности, литьё с печью/охладителем.
- Состояние: SOURCE_ONLY для новых операций; архив T84/W2 не проверял новый путь литья.
- Исходники: `World/TerraWorkshop.cpp`, `TerraCraftGraph.cpp`, `TerraRegions.cpp`, `Levels/SliceContinuation.*`, `Runes/SliceRouter.*`.
- Интеграция: часть (physical-crafting-and-manufacturing-rd-1 84bee5b0e).
- Ограничения: нет течения металла, усадки, произвольных композитных линий; расход энергии на новые поверхности не рассчитан.
- Без UE: да (граф рецептов, балансы массы/энергии — CPU).

### N. Руны и порядок (Casting)
- Назначение: операторы FFieldState, пары/тройки, пакет эффектов, цена, Claw-маршрут; Tab/1–5/Q.
- Состояние: 44 соответствия рун; T33 привязка ввода; полный перебор цепочек NOT_RUN; коэффициенты uasset не извлечены.
- Исходники: `Runes/RuneCasterComponent.cpp`, `Casting/CastDispatcher`, `Magic/CastPipeline`, `Magic/CanonicalSpells.*`, `UI/ChainBuilder*`.
- Контракты: `Magic/cast-speed-gates.json`, `magic-gates.json`, `Casting/p5-gates.json`; CAST-SPEED-CANON.md.
- Интеграция: игра (playable-experience-1 69e0c0db); rune-emergence-rd-1 2c3a6fe7 — вне игры (референсы).
- Без UE: частично (логика цепочек CPU; uasset-коэффициенты и ввод — UE).

### O. Adaptive Matter и хранение (WMS/ARS/WGS/SAR/SIM-LOAD)
- Назначение: визуализация ARS, физическая детализация, генерация WGS, сохранение WMS, общая ревизия мира World-v2.
- Состояние: W1–W4 подтверждают старую ревизионность (96/99 UE-тестов, 4 WorldProbe); новая выгрузка SOURCE_ONLY; WMS-провайдер ограничен медью (TT5), TT3/TT4 через ProjectStoneFrame; sparse_snapshot.hpp BLOCKED (границы/валидация).
- Исходники: `WMS/WmsCopperRuntime.cpp`, `World/ZoneStateSubsystem.*`, `ZoneDisk.cpp`, `TerraWorldFrame.*`, `TerraSystemLinks.*`, `ARS/Ars*Backend`, `ARS/ArsContracts`, `Terrain/StTerrainWorld.*`, `WorldSimNative/`.
- Внешние: SAR main 20b3162 (ветки sar/cross-system-foundation-1 ac42fc7, sar/integration-ready-1 2da7c21 — наблюдение); SPF-StateFix 9245bcf (worktree SPF-StateFix).
- Контракты: `World/world-gates.json`, `R3Contracts/CrossSystemLedger.h`, `linkowner-gates.json`.
- Интеграция: часть (wms-01c-r2 d46865db, ars-02 f7a0f533, wgs-genesis-foundation-1 4da50c0d, world-simulation-native-1 acce73593).
- Открытые: единый ID/владелец тела, холодная выгрузка нескольких семейств, starvation/overflow/replay/crash recovery, баланс активной/удалённой зоны.
- Без UE: да для моделей снимков/ревизий/сна (CPU); ARS-визуал и Chaos — UE.

## Прочие модули Source/Game

| Каталог | Назначение | Гейты |
|---|---|---|
| Creature | существа, поведение, дроп | creature-gates.json |
| Combat | бой, SwordComponent, StatusEffect | combat-gates.json |
| NPC, Narrative | BasicNPC, AuthoredInteractions, SilentOneEvent | — |
| Levels | лаборатории, фикстуры, SLICE, ZoneBodyPersistence | level-gates.json |
| Playable | директор лаборатории, HUD, захват, двор | docs/terralab-playable*-gates.json |
| Central | центральная интеграция, ClockScheduler/EnergyLedger | infrastructure-gates.json |
| Data | каталог, генераторы ассетов | data-gates.json |
| Physics | EM, Stellar, реакции | physics-gates.json, stellar-gates.json, em-gates.json |
| UI | ChainBuilder, HUD | — |
| WorldSimNative | общество/экономика/агенты (native) | — |

## Что НЕ является интегрированной системой

- Исследовательские прототипы в `research/*` — отдельные ветки, статусы в
  `manifests/INTEGRATION-STATUS.json` (57 веток: Игра 1, Часть 19, Отдельный
  режим 1, Наблюдение 2, Вне игры 9, Предшественник 17, Служебное 8).
- GPU-физика (AM-D3D12-PHYSICS-COMPUTE-RD-1): прототип, GPU_REQUIRED, не подтверждена.
- Визуальные пакеты (BLENDER-RD-2, VISUAL-*): варианты подготовки визуала; в игре выбран visual-quality.
- WPS, MCS, MEMORY/MB: упомянуты в отчёте R3, путь/назначение не подтверждены (ALPHA-SYSTEMS, этап 14). Не приписывать функции соседних систем.

## Тесты и доказательства

- CPU python: 74 файла (research/*, SPF/SAR) — `manifests/TESTS.json`, запуск `tests/standalone/run_standalone.py`.
- CPU C++ standalone: `tests/standalone/central-harness` (CMake, clang++/g++ -std=c++17).
- UE automation: 170 `*Tests.cpp` (UE_REQUIRED), сборка `tools/ue-reference/ue/build_ue.ps1` (локально, не в облаке).
- GPU: 6 HLSL (GPU_REQUIRED).
- Последний полный UE-прогон интеграции: 13/16 run-20261226-170513 (3 known-red REST); 96/99 на контрольной точке 2 (утро 27.12). Зелёного полного прогона нет.
