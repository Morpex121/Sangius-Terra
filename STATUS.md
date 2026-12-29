# STATUS — зеркало cloud-lab (на 29.12.2026)

Базовый коммит: `075d1957` (codex/r3-alpha1-integration, 27.12 23:51 +0500).
master: `edf378e7` (18.12, docs-only AM-SPH-PREFLIGHT-1). Альфа: Alpha13
PARTIAL_DELIVERED, активный этап 14 (сверка владельцев данных).

## Закрыто в проекте (не повторять без причины)

- WATER-1/2/2-STAB/2-LEDGER/2-HARDCODE/3a, GEN-1, DATA-WORLD-1 — pass с run-id
  (полные записи: project/Documentation/STATUS.md и архив).
- REST-THERMAL-1, AM-03A, AM-03-ENERGY-1, SPH-NEIGHBOR-2, PENDING-PROGRESS-1,
  FORM-1 — приняты владельцем в указанных границах (14.12).
- CENTRAL-FINAL-RD-INTEGRATION-1 (26.12): 13/16 UE, три known-red REST;
  вердикты по пакетам — manifests/INTEGRATION-STATUS.json.
- R3A-SYSTEMS-2: 94/94, cold 4/4, live 2/2; R3A-WIN64-1: Cook OK, пакет выдан.
- Контрольная точка 2 (утро 27.12): GameEditor 96/99, WorldProbe W1–W4.

## Открыто / блокеры

- SPH-PRESSURE-SI-1 BLOCKED; AM-03B на паузе; production SPH stepping OFF.
  Далее рекомендован SPH-PRESSURE-ENERGY-1. Открыты CFL и
  SPH-RESOLUTION-CONSISTENCY-1.
- Known-red REST: Game.Terrain.LakeSleepReturnsMass,
  Game.Water.SphLedgerThawLatticeStep, Game.Water.SphSleepFullPath.
- Альфа-блокер 01a: контакт с грунтом под действием Gebo (провал под грунт).
- CSV exit 777003 (Win64-профилирование) — открыт.
- HUMAN-QUEUE: S5-регрессия (8 пунктов), origin 2262/4402, SI/A-Ea, energy
  ledger, EM island, SchemaVersion — решения владельца.
- Пять разрывов атласа: активная вода после оттаивания; раздельные заряды
  сети/объекта при разделении; источник B не установлен; пар без обратного
  давления; разное время материал/производство/жидкость.
- Cook BLOCKED для новой сборки (CENTRAL-FINAL-RD-INTEGRATION-1/RUNTIME.md).

## В зеркале

- 767 файлов исходников (11.5→9.5 МБ после фильтрации exe/backup).
- 493 документа (10.3 МБ), 58 контрактных файлов, 15 конфигов.
- SPF (1674 файла) + SAR (382) — внешние фреймворки, CPU-тесты внутри.
- 53 research-пакета (23 МБ) + 7 C++-дельт research-веток (_source, 1.4 МБ).
- Тесты: 74 CPU python, 9 C++ standalone файлов, 170 UE_REQUIRED, 6 GPU_REQUIRED.
- 57 веток terralab/* классифицированы по игровому применению.
- Backlog: tasks/pending/ (категории A/B/C/D).

## Незакоммиченное в локальном проекте (в зеркало не включено)

R3A: ~100 изменённых файлов Game/Source + новые (MatterSeparationSoftMaterial,
SliceMotion, PlayableLabPool, SmsSection3D, TerraWetContact, TerraHaulPath,
TerraLabRoute) — активная интеграция DeepSeek. Список:
manifests/SOURCE-BASELINE.json. Документы рабочего дерева (реестр пакетов,
очередь, атлас, DefaultGame.ini) включены как supplements с пометкой.
