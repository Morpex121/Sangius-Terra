# TASK-BACKLOG — CLOUD-LAB-SYNC-1 (24 задачи, 29.12.2026)

Приоритет — реальные потребности альфы TerraLab (Alpha13 PARTIAL_DELIVERED,
этап 14) и физического ядра. Фиктивных задач нет; закрытые исследования не
дублируются (кроме независимой воспроизводимости C). Полные тексты —
tasks/pending/CL-*.md в зеркале.

| ID | Кат. | Приор. | Задача | Зависимости |
|---|---|---|---|---|
| CL-001 | A | P0 | CPU-репродьюсер SphSleepFullPath | WaterSphCore.cpp/.h (чтение), research/Water/AM-SPH-PHYSICAL-CANDIDATE-1 |
| CL-002 | B | P0 | Модель возврата массы при оттаивании (REST) | CL-001 (желательно), WaterSphCore/WaterIceMotion (чтение), Terrain/StTerrainLakeVolume (чтение) |
| CL-003 | A | P0 | CPU-регрессия леджера SPH (портирование UE-ассертов) | WaterSphCore (чтение), research/Water/* |
| CL-004 | B | P0 | SPH-PRESSURE-ENERGY-1: работа давления vs плотность | CL-003, WaterSphCore (чтение), research/Water/SPH-HYDRODYNAMIC-CORRECTION-RD-2 |
| CL-005 | B | P1 | Единый ID и владелец тела: контракт WGS/World/WMS/Chaos | WGS-GENESIS-FOUNDATION-1, WMS-01C-R2 docs, ZoneDisk.cpp (чтение) |
| CL-006 | C | P1 | Аудит восстановления TT3–TT5 (WMS) | project/Source/Game/WMS, World/Zone*, Terrain/StTerrainForestSave (чтение) |
| CL-007 | B | P1 | Наследование заряда при разделении тела | EMNetworkSubsystem (чтение), research/MatterInteraction/ELECTROMAGNETIC-* |
| CL-008 | A | P1 | sparse_snapshot.hpp: границы и валидация (BLOCKED-фикс) | research/SparseFields/SPARSE-FIELD-FINAL-RD-1 |
| CL-009 | B | P3 | Источник ненулевого B (магнетизм) | project/External/SPF, Physics/EMNetworkSubsystem (чтение) |
| CL-010 | A | P1 | SMS: опоры и настил под одновременным нагревом | research/StructuralMatter/*, research/_source/terralab__structural-matter-native-1 |
| CL-011 | B | P3 | Устойчивое облако пара с обратным давлением | research/MatterInteraction/MATTER-INTERACTION-*, World/TerraSteam.h (чтение) |
| CL-012 | A | P1 | Энергия новых поверхностей при резе | Levels/SliceContinuation (чтение), research/StructuralMatter/* |
| CL-013 | A | P3 | CPU-перебор цепочек рун (NOT_RUN) | Magic/CanonicalSpells (чтение), research/MatterInteraction/TERRALAB-RUNE-EMERGENCE-RD-1 |
| CL-014 | A | P2 | CSR SPH: офлайн-воспроизведение 19 сравнений и мутаций | research/Optimization/SIMULATION-OPTIMIZATION-RD-2, WaterSphNeighbors.h (чтение) |
| CL-015 | C | P2 | Аудит ARS-контрактов и происхождения BLOCKED_SOURCE | project/Source/Game/ARS, project/External/SPF, project/External/SAR |
| CL-016 | A | P2 | Adaptive Time: остаток 35 мс вместо 5 (grid_stepper) | research/AdaptiveTime/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1, RunePhysicsWorldSubsystem.cpp (чтение) |
| CL-017 | A | P3 | Каталог: покрытие фаз и реакций (DATA-COUNT-FREE) | project/Documentation/data/materials.csv, Data/validate_materials.py |
| CL-018 | B | P2 | WMS-схема для поля EM-сети (SchemaVersion) | CL-005, World/ZoneDisk.cpp (чтение), EMNetworkSubsystem (чтение) |
| CL-019 | A | P3 | Плавучесть: ошибка цилиндр-аппроксимации озера | Terrain/StTerrainLakeContact (чтение), Runes/RuneBuoyancyComponent (чтение) |
| CL-020 | C | P0 | Воспроизводимость трёх пакетов CENTRAL-FINAL (независимо) | research/SparseFields, research/AdaptiveTime, research/Optimization |
| CL-021 | C | P1 | Независимый повтор RD-3 gameplay references | research/MatterInteraction/TERRALAB-GAMEPLAY-REFERENCES-RD-3, TERRALAB-FIELD-MATTER-COUPLING-RD-2 |
| CL-022 | A | P3 | WorldSimNative: журнал событий и календарь WD0 | research/_source/terralab__world-simulation-native-1, research/WorldSimulation/WORLD-SIMULATION-* |
| CL-023 | D | P1 | HANDOFF-пакет для Codex: фиксы воды и времени | CL-001, CL-002, CL-004, CL-016 (результаты) |
| CL-024 | C | P2 | Верификация синхронизации зеркала | sync_mirror.py, check_mirror.py, scan_secrets.py |

## Распределение

- A (Haiku): CL-001, CL-003, CL-008, CL-010, CL-012, CL-013, CL-014, CL-016, CL-017, CL-019, CL-022
- B (мощные модели): CL-002, CL-004, CL-005, CL-007, CL-009, CL-011, CL-018
- C (Qwen): CL-006, CL-015, CL-020, CL-021, CL-024
- D (Codex): CL-023

## Очередность

P0: CL-001→CL-003→CL-002/CL-004; CL-020 параллельно (независимый).
P1: CL-005→CL-018; CL-006/007/008/010/012/021/023 по готовности.
P2: CL-014/015/016/024. P3: CL-009/011/013/017/019/022.

Заморозка DeepSeek: физика Runes/Water*, World/SimLoadGovernor,
Terrain/StTerrainLake* — не менять в зеркале; фиксы только патч-кандидатами
в tasks/review/ с HANDOFF для Codex. LOG-50/51/52, EOS, CFL, REST,
поиск соседей, перенос массы/энтальпии, допуски — заморожены.