# NEXT - операционный бриф (<=30 строк, обновляет оркестр после каждой фазы)
История LOG-44, playtest-фиксов и ранних фаз: Game/docs/archive/NEXT-2026-12-07.md.
Приёмка - только владелец, агент не self-accept. Одна сессия - один гейт.
ТЕКУЩЕЕ · 30.12.2026 · См. ARS-SIMLOAD/NEXT.md. В первую очередь подтвердить пробуждение опор и перенос заряда. Проверить стоимость сохранения мира. Более ранние ориентиры ниже.
Central Convergence · codex/terralab-central-convergence-1. Следующий допуск — SPH 512/512 за 600 кадров без принудительного сна, затем длительный D3D12 и клиент. Контроль tools/central/world_probe.ps1, автономный tools/central/convergence.cpp.
- R3A. WORLD-V2.md — расширить охват реальных объектов и полей, проверить SPH с частицами. См. CENTRAL-FINAL-RD-INTEGRATION-1/REPORT.md. R3A-SYSTEMS-2/REPORT.md 94/94, cold 4/4, live 2/2. Проверить свет и материалы. R3A-WIN64-1/REPORT.md Cook OK, пакет выдан. CSV exit 777003 открыт. Профиль в RUNTIME.md, проверить AsyncLoading. CSR только в тестах, SPH OFF.
- Central. База R3 Play C2 (6a68fddd). См. TERRALAB-R3-PLAY/ALPHA-ROADMAP.md, ALPHA-DELIVERY.md и ALPHA-STATE.json в той же папке. Не повторять сбой autoExitAfterCsvProfiling 777003.
- AM-02 / WORLD-SAVE-1 принят владельцем только для медной линии TerraLab. Регрессия границы представлений SetMolten → SLICE сохранена в CopperSliceRoundTrip. См. World/world-gates.json.
- REST-THERMAL-1 принят в границах однофазной воды. LabRuneLake 32 → 33 при сохранённой массе остаётся отдельной диагностикой.
- SPH-PRESSURE-SI-1 BLOCKED. На 93b7b037 владелец принял только размерность и LOG-52 в проверенных границах. Сохранить 100⁵. AM-03B на паузе, production SPH stepping выключен. Далее рекомендован SPH-PRESSURE-ENERGY-1 (согласовать работу давления и плотность). Открыты CFL и SPH-RESOLUTION-CONSISTENCY-1.
- Known-red REST — Game.Terrain.LakeSleepReturnsMass, Game.Water.SphLedgerThawLatticeStep, Game.Water.SphSleepFullPath.
- DeepSeek временно ведёт интеграцию TerraLab. Сохранить физику в Runes/{WaterSphCore.*,WaterSphNeighbors.h,WaterSphCoarsen.cpp,WaterIceMotion.cpp,RuneShallowWaterSubsystem.*,RunePhysicsWorldSubsystem.*}, World/SimLoadGovernor.*, Terrain/{StTerrainLakePatch.*,StTerrainLakeVolume.*}. Не менять LOG-50/51/52, EOS, CFL, REST, поиск соседей, перенос массы, движения и энтальпии, допуски и диагностический режим.
- WATER-3a pass (14/14, run-20261207-115335): VFX-счётчики presentation-only, масса в леджере 0; splash-pool cap 3000 независим от SPH caps.
- GEN-1 pass (4/4, run-20261207-120017): детерминированный heightfield, FNV-хеш, water-дескрипторы, PMC-меш+коллизия.
- GEN-1b в работе: следующий terrain-чанк (имён тестов в terrain-gates.json пока нет - норма).
- R-CAST: гипотеза сбоя cast-семьи -game = карта прогона. Варианты: L_TestRoom (скрипт с -Map) или Lvl_IntroRoom (сместить PawnBase на z=900 в 5 тестах).
БЛОКЕРЫ
- HUMAN-QUEUE «Открытые»: S5-регрессия, 8 пунктов (cut GC vs SLICE, Polygon2kmZones, WaterFreezeTextureSwap, TimeStopAtHorizon, ConvexFracture/Room F2a, cast-семья -game, FullRoom, CanonicalSpells dash).
- Числа/evidence: .orch/S5-REPORT.md §4-5. Ссылка: Game/docs/HUMAN-QUEUE.md.
ОЧЕРЕДЬ
- GEN-2m: подключить LakeVolume к LabGameMode (вода TERRA-VIS-2 blocked: StTerrainLabGameMode не вызывает SpawnLakeVolume; правка кода, отдельная сессия).
- W3b: замер кадра на RTX 3060 (целевой ноутбук) + аниме-вода (ассеты/материал).
- GEN-2: следующий terrain-гейт после GEN-1b.
- TREE-VIS: визуальная приёмка дерева (RHI-скрин с объектом в кадре + transform-delta).
ПРАВИЛА
- SIM-LOAD канон: docs/SIM-LOAD.md; целевая машина RTX 3060 Laptop = дев-машина (замеры S22 и S26 уже на ней).
- SIM-LOAD ADDENDUM: docs/SIM-LOAD-ADDENDUM.md; разделы A-H, гейт выдавать по ОДНОМУ разделу.
- Оркестр читает NEXT+STATUS каждый ход; CANON/MASTER-PLAN - при планировании.
- Субагенты по зонам (<=1-2 параллельно, самодостаточная спека, отчёт <=4 строки, backoff при 429).
- safe_replace >10КБ, snapshot до сборки/после правок, сборки tools/ue/build_ue.ps1, ANTI-LOOP 2.
