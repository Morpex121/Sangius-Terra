#!/usr/bin/env python3
"""Gate G: generate 24 concrete backlog tasks + TASK-BACKLOG.md summary."""
from pathlib import Path

MIRROR = Path(r"C:\Users\Hasee\Desktop\projekt\CLOUD-LAB-MIRROR")
PKG = Path(r"C:\Users\Hasee\Desktop\projekt\CLOUD-LAB-SYNC-1")
BASE = "075d1957c7c9ddc26361eb8122a933d79677238a"
FROZEN = ("project/Source/Game/Runes/WaterSph*, project/Source/Game/Runes/RuneShallowWater*, "
          "project/Source/Game/Runes/RunePhysicsWorldSubsystem*, project/Source/Game/World/SimLoadGovernor*, "
          "project/Source/Game/Terrain/StTerrainLake* (заморозка DeepSeek; фиксы — только как патч-кандидат в tasks/review/)")

# id, cat, prio, title, purpose, contract, allowed, forbidden, deps, criteria[], tests[], artifacts_note, known_red
T = [
("CL-001","A","P0","CPU-репродьюсер SphSleepFullPath",
 "Воспроизвести дефект сна SPH в полном пути (гравитация+basin) без UE: зёрна не достигают REST (измерено max 4303.8 см/с за 120 шагов против MicroSpeedCmS=1; фикс-точка отражения e*g*dt/(1+e)=2.72 см/с). Локализовать причину, предложить минимальный фикс патч-кандидатом, не применяя к ядру.",
 "CANON LOG-50/51/52; water-gates.json WATER-2-FIX blocked run-20261204-065430",
 "tasks/review/CL-001/, research/Water/ (только чтение+свои тесты)", FROZEN,
 "WaterSphCore.cpp/.h (чтение), research/Water/AM-SPH-PHYSICAL-CANDIDATE-1",
 ["Репродьюсер запускается одной CPU-командой и показывает max-скорость > REST-порога","Диагноз: конкретная строка/механизм (отражение у дна, e=0 условие, порядок boundary resolve)","Патч-кандидат + объяснение, почему критерий сна не менять"],
 ["python -B research/Water/AM-SPH-PHYSICAL-CANDIDATE-1/tests/test_package.py (если есть) — baseline","собственный repro: exit 0 при подтверждённом дефекте (дефект воспроизведён)"],
 "Репродьюсер + REPORT с числами (4303.8 vs 1) + патч-кандидат", "WATER-2-FIX blocked — ожидаемый красный"),
("CL-002","B","P0","Модель возврата массы при оттаивании (REST)",
 "Разобрать два known-red: Game.Terrain.LakeSleepReturnsMass и Game.Water.SphLedgerThawLatticeStep. Построить CPU-модель цикла freeze→thaw с double-леджером (Sum(particles)+(Vol1-Vol0)==Mass0, bound 1e-6; латент ±1050048 J на 3 кг). Найти, где теряется/не возвращается масса, предложить фикс границей, не меняя критерии.",
 "water-gates.json WATER-2-LEDGER pass 33/33 run-20261204-160717; LOG-51",
 "tasks/review/CL-002/, tests/numerical/", FROZEN,
 "CL-001 (желательно), WaterSphCore/WaterIceMotion (чтение), Terrain/StTerrainLakeVolume (чтение)",
 ["Модель воспроизводит оба сбоя на CPU или доказывает их отсутствие в ядре (тогда дефект в фасаде/UE-слое — указать слой)","Глобальная conservation выполняется в модели с double bound 1e-6","Патч-кандидат + HANDOFF для Codex с именами UE-тестов"],
 ["python tests/numerical/CL-002_ledger_cycle.py — conservation assert","латентный цикл: сумма +/-1050048 J == 0"],
 "Модель + REPORT + LIMITATIONS + патч-кандидат", "LakeSleepReturnsMass, SphLedgerThawLatticeStep — ожидаемые красные"),
("CL-003","A","P0","CPU-регрессия леджера SPH (портирование UE-ассертов)",
 "Перенести ключевые ассерты WATER-2-LEDGER/STAB на CPU-харнес: double MassKg, NoLeak, SleepEntries, WakeFromVolume lattice (m=rho0*dx^3, r=dx), EnforceCaps coarsen без потери массы, GuardMassRadius counter+Warning. Закрепить known-red baseline отдельными ожидаемыми сбоями.",
 "water-gates.json; AGENTS.md SPH-разделы (lattice convention, CFL)",
 "tests/standalone/, tasks/review/CL-003/", FROZEN,
 "WaterSphCore (чтение), research/Water/*",
 ["Харнес компилируется clang++ -std=c++17 -O2 -ffp-contract=off -fno-fast-math","Все перенесённые ассерты имеют точные имена и ожидаемые результаты","Known-red объявлены; ноль НОВЫХ красных"],
 ["tests/standalone/run_sph_ledger_tests (CMake или python-обёртка) — отчёт pass/red"],
 "Харнес + таблица ассерт→источник (файл:строка UE-теста)", "3 known-red REST"),
("CL-004","B","P0","SPH-PRESSURE-ENERGY-1: работа давления vs плотность",
 "Согласовать работу давления и плотность в SI (принята только размерность и LOG-52 на 93b7b037; SPH-PRESSURE-SI-1 BLOCKED 75/79). Сохранить 100^5. Построить энергетический аудит шага: Tait P=B*((rho/rho0)^7-1), B=2000 Pa, gamma=7; работа давления → внутренняя энергия/тепло; предложить замыкание без изменения EOS/CFL/REST.",
 "LOG-52 SPH-PRESSURE-FORM-1; SPH-PRESSURE-SI-1.md; CANON §11",
 "tasks/review/CL-004/, tests/numerical/", FROZEN,
 "CL-003, WaterSphCore (чтение), research/Water/SPH-HYDRODYNAMIC-CORRECTION-RD-2",
 ["Численный аудит: расхождение работы давления и энергии quantified (Дж на шаг)","Предложено замыкание с доказательством conservation на CPU-модели","Не изменены LOG-50/51/52, EOS, CFL, REST, допуски"],
 ["python tests/numerical/CL-004_pressure_energy.py — баланс с bound из SPEC","19 сравнений с полным перебором (если применимо к CSR-части)"],
 "Аудит + модель + REPORT + HANDOFF", "SPH-PRESSURE-SI-1 BLOCKED — контекст, не новый красный"),
("CL-005","B","P1","Единый ID и владелец тела: контракт WGS/World/WMS/Chaos",
 "Этап 14 ALPHA-SYSTEMS: сопоставить ID объекта генератора и игрового чанка; определить владельца тела при захвате/освобождении/разделении/выгрузке. Подготовить контракт (schema + инварианты) и CPU-валидатор на манифестах WmsDry/WGS/ZoneDisk. Не внедрять в UE.",
 "ALPHA-SYSTEMS.md этап 14/15; R3Contracts/CrossSystemLedger.h; WGS-MATERIALIZATION-CONTRACT-1",
 "tasks/review/CL-005/, project/Contracts/ (предложение новой версии)", "FROZEN + чужие контракты без версии",
 "WGS-GENESIS-FOUNDATION-1, WMS-01C-R2 docs, ZoneDisk.cpp (чтение)",
 ["Контракт покрывает: единый ID, владелец, поколение, версия, checksum, причинный порядок","Валидатор проходит на существующих манифестах (медь TT5, TT3/TT4)","Список разрывов с file:line evidence"],
 ["python tasks/review/CL-005/validate_contract.py — exit 0"],
 "SPEC контракта + валидатор + REPORT", ""),
("CL-006","C","P1","Аудит восстановления TT3–TT5 (WMS)",
 "Независимая проверка путей восстановления: ZoneDisk запись v2/чтение v1/v2, WmsCopperRuntime (медь), ProjectStoneFrame TT3/TT4, StTerrainForestSave. Воспроизвести copper round-trip на CPU (CopperSliceRoundTrip регрессия SetMolten→SLICE). Проверить claims PACKAGE-STATUS против исходников.",
 "world-gates.json AM-02/WORLD-SAVE-1 (принят для медной линии); WmsStoneVersion 1",
 "tasks/review/CL-006/", "все исходники (read-only аудит)",
 "project/Source/Game/WMS, World/Zone*, Terrain/StTerrainForestSave (чтение)",
 ["Каждый claim реестра подтверждён file:line или опровергнут","CPU-репро round-trip меди выполнен (или BLOCKED с причиной)","Отчёт расхождений реестр↔код"],
 ["python -B research/WorldSimulation/WGS-*/tests/* (если есть)","собственный round-trip repro"],
 "AUDIT-REPORT + EVIDENCE.csv", ""),
("CL-007","B","P1","Наследование заряда при разделении тела",
 "Разрыв C4–C11 атласа: заряд сети и заряд объекта живут отдельно, риск унаследовать полное значение несколько раз при SLICE/дроблении. Построить модель деления NodeCharge/StoredCharge по массе/объёму с conservation; проверить против EMNetworkSubsystem и ZoneBodyPersistence. Предложить контракт деления.",
 "em-gates.json; атлас C/D; CANON LOG-13 (граф контактов)",
 "tasks/review/CL-007/, tests/numerical/", FROZEN,
 "EMNetworkSubsystem (чтение), research/MatterInteraction/ELECTROMAGNETIC-*",
 ["Модель: sum(заряди частей)==заряд целого (bound обоснован)","Сценарии: рез, дробление, повторный рез — без двойного учёта","Патч-кандидат контракта + HANDOFF"],
 ["python tests/numerical/CL-007_charge_split.py — conservation"],
 "Модель + REPORT + контракт-кандидат", ""),
("CL-008","A","P1","sparse_snapshot.hpp: границы и валидация (BLOCKED-фикс)",
 "CENTRAL-FINAL: чтение массивов до проверки границ и изменение состояния до полной валидации (sparse_snapshot.hpp:107–161). Статический аудит + патч-кандидат: сначала валидация, потом чтение/мутация. Проверить 3D halo, консервативный поток, hysteresis, лимит памяти, dense fallback — перечислить, что покрыто тестом.",
 "CENTRAL-FINAL-RD-INTEGRATION-1 verdict 808e8af9 BLOCKED; SPARSE-FIELD-FINAL-RD-1 SPEC",
 "tasks/review/CL-008/, research/SparseFields/ (свои тесты)", "RuneRoomSparseVoxel, RuneFieldChaos (не трогать по AGENTS)",
 "research/SparseFields/SPARSE-FIELD-FINAL-RD-1",
 ["Патч-кандидат устраняет чтение до проверки границ","Тесты на невалидный snapshot: отказ без мутации состояния","Отчёт: какие инварианты покрыты, какие DEFER"],
 ["python -B research/SparseFields/SPARSE-FIELD-FINAL-RD-1/tests/test_package.py","новые boundary-тесты — exit 0"],
 "Патч-кандидат + тесты + REPORT", ""),
("CL-009","B","P3","Источник ненулевого B (магнетизм)",
 "Разрыв D1/D3: ApplyLorentzForce CODE_VERIFIED, но источник ненулевого B в игровом C++ не установлен. Исследовать пути (EMNetwork, руны, Stellar, SPF MagneticMaterials), предложить минимальную модель источника B и эталон Лоренца; статический обзор HLSL/кода на предмет пропущенных вызовов.",
 "атлас D; em-gates.json; SPF MagneticMaterials/Electromechanical",
 "tasks/review/CL-009/, tests/reference/", "все исходники (read-only)",
 "project/External/SPF, Physics/EMNetworkSubsystem (чтение)",
 ["Карта всех вызовов ApplyLorentzForce с file:line","Вывод: источник существует/отсутствует, evidence","Минимальная модель + оракул (2 Кл, 3 м/с, 1 Тл → −6 Н по Y)"],
 ["python tests/reference/CL-009_lorentz_oracle.py"],
 "Исследование + модель + REPORT", ""),
("CL-010","A","P1","SMS: опоры и настил под одновременным нагревом",
 "J-разрыв: проверить связность/сечение при тепловом расширении. CPU-модель на SmsNodeBeam/SmsConnectivity + thermal (τ=1.5V/(BH), U=max(σизг,σтерм,τ)/прочность). Эталонные задачи STRUCTURAL-REFERENCE-RD-1 как оракулы. Не суммировать FEM и геометрию как две деформации.",
 "SMS-RD1-RD2-REMEDIATION-1 SPEC; атлас J; CANON §5",
 "tasks/review/CL-010/, tests/numerical/", "SMS production-код (read-only)",
 "research/StructuralMatter/*, research/_source/terralab__structural-matter-native-1",
 ["Модель воспроизводит эталонные задачи (допуск из SPEC)","Сценарий нагрев+нагрузка: порядок величин и границы применимости","LIMITATIONS: что не доказано (3D пластичность, усталость)"],
 ["python -B research/StructuralMatter/STRUCTURAL-REFERENCE-RD-1/tests/test_package.py","python tests/numerical/CL-010_support_thermal.py"],
 "Модель + REPORT + LIMITATIONS", "SMS continuum FAIL/BLOCKED — контекст"),
("CL-011","B","P3","Устойчивое облако пара с обратным давлением",
 "G-разрыв: локальный прогноз 5^3 не даёт постоянного облака и обратного давления на воду/тела. Разработать модель устойчивого пара с переносом массы и обратным потоком в материал (конденсация), conservation молей; проверить против GasCore/TerraSteam. Только CPU-модель + контракт.",
 "атлас G/E; MATTER-INTERACTION-NATIVE-1; CANON LOG-46",
 "tasks/review/CL-011/, tests/numerical/", FROZEN,
 "research/MatterInteraction/MATTER-INTERACTION-*, World/TerraSteam.h (чтение)",
 ["Модель: постоянное облако живёт > N шагов без источника (обосновать N)","Обратный поток конденсации возвращает массу в материал (bound)","Нет двойного списания воды"],
 ["python tests/numerical/CL-011_steam_cloud.py — conservation молей/массы"],
 "Модель + контракт + REPORT", ""),
("CL-012","A","P1","Энергия новых поверхностей при резе",
 "Открытый вопрос реестра 29.12: расход энергии на новые поверхности не рассчитан. Построить ledger-модель: kerf κ(R), чипы s, пыль; V_kerf=V_src−V_A−V_B точный остаток; энергия разрушения vs подведённая (руна/удар). Канон: R↑→s↓→чипов больше и мельче; k=clamp(round(L/2s),1,8) не «исправлять».",
 "CANON SLICE/kerf; level-gates.json SLICE-5 pass 38/38; AGENTS.md kerf-разделы",
 "tasks/review/CL-012/, tests/numerical/", "SliceRouter/SliceGeometry production (read-only)",
 "Levels/SliceContinuation (чтение), research/StructuralMatter/*",
 ["Модель баланса энергии реза с числами (Дж, площадь м²)","Проверка канон-инвариантов: V_kerf остаток, clip⊆целое, grazing","Отчёт: чего не хватает в production-леджере"],
 ["python tests/numerical/CL-012_slice_energy.py"],
 "Модель + REPORT", ""),
("CL-013","A","P3","CPU-перебор цепочек рун (NOT_RUN)",
 "N-разрыв: полный перебор цепочек NOT_RUN; 44 соответствия. Построить CPU-модель порядка операторов (одиночные, пары, тройки; Balance коррекция, Perthro случайный множитель с seed), проверить инварианты цены (сумма степеней интенсивности) и допустимости эффектов для цели. Коэффициенты uasset не извлекать — использовать CANON-таблицы.",
 "CANON §6/§7; CAST-SPEED-CANON.md; cast-speed-gates.json",
 "tasks/review/CL-013/, tests/contracts/", "RuneMatrix.cpp пары/тройки и RuneFieldChaos (не трогать)",
 "Magic/CanonicalSpells (чтение), research/MatterInteraction/TERRALAB-RUNE-EMERGENCE-RD-1",
 ["Модель покрывает все 44 соответствия (таблица из CANON/отчётов)","Инварианты цены/порядка проверены property-тестами (seed)","Список расхождений модель↔CANON"],
 ["python tests/contracts/CL-013_chain_order.py — property tests exit 0"],
 "Модель + таблица + REPORT", ""),
("CL-014","A","P2","CSR SPH: офлайн-воспроизведение 19 сравнений и мутаций",
 "simulation-optimization-rd-2 EXPERIMENTAL_OFF (bFinalRdCsr=false). Воспроизвести на CPU: 19 сравнений с полным перебором, 14 изменений входов, плотная конфигурация 513; лимит 4096 частиц/262144 int32. Подтвердить корректность переноса строк соседей в расчёт сил; ускорение UE не измерять (нечем).",
 "CENTRAL-FINAL verdict ab4f3497; SIMULATION-OPTIMIZATION-RD-2 SPEC",
 "tasks/review/CL-014/, research/Optimization/ (свои тесты)", FROZEN,
 "research/Optimization/SIMULATION-OPTIMIZATION-RD-2, WaterSphNeighbors.h (чтение)",
 ["Все 19 сравнений совпадают с эталоном (допуск SPEC)","14 мутаций обнаружены (или список необнаруженных с причиной)","Отчёт воспроизводимости: команды, exit-коды"],
 ["python -B research/Optimization/SIMULATION-OPTIMIZATION-RD-2/tests/test_package.py","clang++ харнес пакета — мутации"],
 "Логи + REPORT + MANIFEST", ""),
("CL-015","C","P2","Аудит ARS-контрактов и происхождения BLOCKED_SOURCE",
 "CENTRAL-FINAL: ArsContractsTests проверяет согласование SPF-SAR 2.1; объект 433341086bc3736dafd903958c085bda9c60a774 отсутствует локально (BLOCKED_SOURCE). Независимо проверить: есть ли объект в SPF/SAR/игровом repo (git cat-file), происхождение контракта 2.1, покрытие ArsSpatialPolicy/ArsVisualCostContract. Статический read-only аудит.",
 "ArsContracts.h; CENTRAL-FINAL verdict f7a0f533/d46865db/4da50c0d/becf3ed7",
 "tasks/review/CL-015/", "все исходники (read-only)",
 "project/Source/Game/ARS, project/External/SPF, project/External/SAR",
 ["Ответ по объекту 43334108...: найден/не найден, где искали (команды)","Карта контрактов ARS↔SPF↔SAR с версиями","Список непроверенных claims с причинами"],
 ["git cat-file -t 43334108... в трёх репозиториях (задокументировать)","статические проверки контрактов"],
 "AUDIT-REPORT + EVIDENCE", ""),
("CL-016","A","P2","Adaptive Time: остаток 35 мс вместо 5 (grid_stepper)",
 "CENTRAL-FINAL: grid_stepper.hpp:281–285 после cap при 55 мс, шаге 10, лимите 2 остаются 35 вместо 5 мс (включая отброшенное время). Воспроизвести на CPU-модели, сравнить с FixedAccumulator (ALREADY_IMPLEMENTED: отсечение 0.25 с, сброс хвоста после 8 шагов). Предложить политику переноса остатка без двойного учёта энергии (RadiationElapsed/MediumThermalAccum расходуют всё время).",
 "ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 SPEC; CENTRAL-FINAL verdict 1ea59078",
 "tasks/review/CL-016/, research/AdaptiveTime/ (свои тесты)", FROZEN,
 "research/AdaptiveTime/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1, RunePhysicsWorldSubsystem.cpp (чтение)",
 ["Репро: 55 мс/шаг 10/лимит 2 → остаток 35 (модель)","Сравнение политик переноса: таблица сценариев (60×1/60, переменный шаг, hitch, пауза, cap, сброс, восстановление)","Патч-кандидат политики + энергетическое обоснование"],
 ["python -B research/AdaptiveTime/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/tests/test_package.py","e9b1ee33-тест модели (ADOPTED_VERIFIED_SCOPED) — повтор"],
 "Репро + таблица + REPORT", ""),
("CL-017","A","P3","Каталог: покрытие фаз и реакций (DATA-COUNT-FREE)",
 "H-разрыв: полнота по колонкам рассчитана, испытания всех материалов NOT_RUN. CPU-отчёт покрытия materials.csv (5286 ID, 9 классов): фазы (t_melt/t_boil, bNoLiquid), cp/L, проводимость, реакции, плотность; найти строки с осмысленными нулями и пробелами. Не фиксировать число строк в коде (закон DATA-COUNT-FREE).",
 "data-gates.json DATA-WORLD-1 pass 13/13; MATERIALS-DATASET.md; CANON §5",
 "tasks/review/CL-017/, tests/numerical/", "materials.csv (read-only), Data production (read-only)",
 "project/Documentation/data/materials.csv, Data/validate_materials.py",
 ["Отчёт покрытия по всем строкам (динамический count)","Список аномалий с ID и колонками","Скрипт воспроизводим одной командой"],
 ["python project/Documentation/data/validate_materials.py","python tests/numerical/CL-017_catalog_coverage.py"],
 "Скрипт + CSV-отчёт + REPORT", ""),
("CL-018","B","P2","WMS-схема для поля EM-сети (SchemaVersion)",
 "C-разрыв: WMS 1.1 не хранит поле сети; HUMAN-QUEUE SchemaVersion открыт. Разработать расширение схемы (потенциалы, заряды узлов, прогресс реакций, версия, checksum, миграция v1.1→v1.2), совместимое с ZoneDisk v2 и причинным порядком. Только SPEC + CPU-валидатор, без внедрения.",
 "world-gates.json; R3Contracts; HUMAN-QUEUE SchemaVersion",
 "tasks/review/CL-018/, project/Contracts/ (предложение)", "ZoneDisk/ZoneStateSubsystem production (read-only)",
 "CL-005, World/ZoneDisk.cpp (чтение), EMNetworkSubsystem (чтение)",
 ["Схема покрывает узлы/рёбра/заряды/прогресс; миграция обратима","Валидатор: round-trip serialize→deserialize без потерь (double bound)","Совместимость с World-v2 ревизией обоснована"],
 ["python tasks/review/CL-018/validate_schema.py — round-trip exit 0"],
 "SPEC + валидатор + REPORT", ""),
("CL-019","A","P3","Плавучесть: ошибка цилиндр-аппроксимации озера",
 "Реестр 29.12: доля погружения и теплообмен через пересечение цилиндра озера с габаритами тела — приближение для сложной геометрии. Численно оценить ошибку против точной формы (боксы/выпуклые части) на типичных телах каталога; предложить критерий применимости и поправку. CPU-only.",
 "атлас F/L; water-gates.json; CANON §11",
 "tasks/review/CL-019/, tests/numerical/", FROZEN,
 "Terrain/StTerrainLakeContact (чтение), Runes/RuneBuoyancyComponent (чтение)",
 ["Таблица ошибок для ≥5 типов тел (форма, масса, ошибка доли/силы)","Критерий: когда приближение допустимо (порог обоснован)","Поправка-кандидат + LIMITATIONS"],
 ["python tests/numerical/CL-019_buoyancy_error.py"],
 "Численный отчёт + REPORT", ""),
("CL-020","C","P0","Воспроизводимость трёх пакетов CENTRAL-FINAL (независимо)",
 "Повторить проверку sparse/time/optimization: python -B tests/test_package.py в каждом; clang++ -std=c++17 -O2 -ffp-contract=off -fno-fast-math; мутации 20/18/14 при контролях 18/10/2; сверка манифестов 50/39/27 записей; объяснить 18/5/5 CRLF-несовпадений и common.hpp mixed endings. Байтовую воспроизводимость из Git не принимать (policy проекта).",
 "CENTRAL-FINAL-RD-INTEGRATION-1 REPORT/manifests.json/refs.json",
 "tasks/review/CL-020/", "все исходники (read-only аудит)",
 "research/SparseFields, research/AdaptiveTime, research/Optimization",
 ["Все три python-прогона выполнены, exit-коды зафиксированы","Мутации/контролы воспроизведены или расхождения объяснены","CRLF/common.hpp: вывод с evidence (hexdump строк)"],
 ["python -B tests/test_package.py ×3","clang++ харнесы ×3 — счётчики мутаций"],
 "AUDIT-REPORT + логи + EVIDENCE.csv", ""),
("CL-021","C","P1","Независимый повтор RD-3 gameplay references",
 "RD-3 RD_COMPLETE_SCOPED (19.12): 30/30 оракулов, 18/18 мутаций, Runtime NOT RUN, LLM mock. Повторить оракулы/мутации на CPU из research/MatterInteraction/TERRALAB-GAMEPLAY-REFERENCES-RD-3; проверить маркировку PROPOSED vs CANON-ANCHORED и HYPOTHETICAL_REFERENCE_MODELS_NOT_UE; сверить с копией отчётов у владельца.",
 "TERRALAB-GAMEPLAY-REFERENCES-RD-3 SPEC/REPORT (54178668)",
 "tasks/review/CL-021/", "все исходники (read-only)",
 "research/MatterInteraction/TERRALAB-GAMEPLAY-REFERENCES-RD-3, TERRALAB-FIELD-MATTER-COUPLING-RD-2",
 ["30/30 оракулов и 18/18 мутаций воспроизведены (или расхождения)","Маркировка чисел проверена выборочно (≥10 чисел)","Отчёт независимости: что не проверялось (runtime, LLM)"],
 ["python -B research/MatterInteraction/TERRALAB-GAMEPLAY-REFERENCES-RD-3/tests/test_package.py"],
 "AUDIT-REPORT + логи", ""),
("CL-022","A","P3","WorldSimNative: журнал событий и календарь WD0",
 "Расширить CPU-тесты native-модели общества/экономики: журнал событий, потребности, смена рабочего, производство, посещения регионов, влажность/биом по высоте, календарь WD0 и остаток до следующего тика. Детерминизм (seed), conservation ресурсов. Не добавлять население/навигацию/торговлю (открытые границы).",
 "WORLD-SIMULATION-NATIVE-1 REPORT; world-simulation-rd-1 SPEC",
 "tasks/review/CL-022/, research/WorldSimulation/ (свои тесты)", "WorldSimNative production (read-only)",
 "research/_source/terralab__world-simulation-native-1, research/WorldSimulation/WORLD-SIMULATION-*",
 ["≥10 новых CPU-тестов на журнал/календарь/остаток","Детерминизм: два прогона идентичны (hash)","LIMITATIONS: границы модели соблюдены"],
 ["python -B research/WorldSimulation/WORLD-SIMULATION-RD-1/tests/test_package.py","новые тесты — exit 0"],
 "Тесты + REPORT", ""),
("CL-023","D","P1","HANDOFF-пакет для Codex: фиксы воды и времени",
 "Подготовить интеграционный пакет (облачная часть — только документация): собрать патч-кандидаты CL-001/002/004/016, порядок применения, точные имена UE-тестов (WaterSph*, SphLedger*, LakeSleep*, Time*), ожидаемые known-red, команды build_ue.ps1 -Tests, план откатa. Не применять к production, не запускать UE.",
 "AGENTS.md владельца (сборка/гейты); CANON §15",
 "tasks/review/CL-023/", "все исходники (read-only)",
 "CL-001, CL-002, CL-004, CL-016 (результаты)",
 ["HANDOFF.md: порядок патчей, зависимости, конфликты с заморозкой DeepSeek","Список UE-тестов с точными именами и ожидаемыми результатами","План отката (обратные изменения по порядку)"],
 ["статическая проверка применимости патчей (git apply --check на копии)"],
 "HANDOFF + MANIFEST + SHA256SUMS", ""),
("CL-024","C","P2","Верификация синхронизации зеркала",
 "После следующего автокоммита R3A: прогнать tools/packaging/sync_mirror.py --dry-run, сверить изменившиеся файлы с allowlist, проверить запрет запрещённых расширений, скан секретов, обновление SOURCE-BASELINE, размеры. Подтвердить отсутствие изменений в рабочем дереве владельца и существующих ветках. Отчёт воспроизводимости подготовки зеркала.",
 "CLOUD-LAB-SYNC-1 Gate I/J; PROVENANCE.csv",
 "tasks/review/CL-024/, tools/validation/ (свои проверки)", "рабочие деревья владельца (read-only), master/существующие ветки",
 "sync_mirror.py, check_mirror.py, scan_secrets.py",
 ["Dry-run отчёт: changed/added/removed с путями и sha256","Все проверки Gate I пройдены или blockers перечислены","Подтверждено: owner tree/branches не изменены (git status до/после)"],
 ["python tools/packaging/sync_mirror.py --dry-run","python tools/validation/check_mirror.py"],
 "SYNC-REPORT + логи проверок", ""),
]

HDR = """# TASK {id} — {title}

- Статус: pending
- Категория: {cat} ({catname})
- Приоритет: {prio}
- Назначение: {purpose}
- Исходный commit SHA: `{base}`
- Версия контракта: {contract}
- Разрешённые пути: {allowed}
- Запрещённые пути: {forbidden}
- Зависимости: {deps}
- Ограничения ресурсов: CPU-only, без UE/GPU; диск ≤ 2 ГБ на задачу; /tmp ≤ 992 МБ; время — в рамках квоты агента

## Критерии приёмки (бинарные)

{criteria}

## Обязательные тесты

{tests}

## Ожидаемые артефакты

REPORT.md, LIMITATIONS.md, HANDOFF.md, MANIFEST.json, SHA256SUMS, патч (если есть),
тесты, результаты экспериментов. {note}

## Known-red baseline

{known}

## История

- 2026-12-29 создана (CLOUD-LAB-SYNC-1, Gate G).
"""
CATNAME = {"A": "Haiku: алгоритмы/тесты/CPU-прототипы", "B": "мощные модели: математика/контракты/архитектура",
           "C": "Qwen: независимая проверка/аудит/воспроизводимость", "D": "Codex: UE-интеграция (облачная часть — подготовка HANDOFF)"}

pending = MIRROR / "tasks/pending"
pending.mkdir(parents=True, exist_ok=True)
rows = []
for (id, cat, prio, title, purpose, contract, allowed, forbidden, deps, criteria, tests, note, known) in T:
    text = HDR.format(id=id, title=title, cat=cat, catname=CATNAME[cat], prio=prio,
                      purpose=purpose, base=BASE, contract=contract, allowed=allowed,
                      forbidden=forbidden, deps=deps or "нет",
                      criteria="\n".join(f"{i+1}. {c}" for i, c in enumerate(criteria)),
                      tests="\n".join(f"- `{t}`" for t in tests), note=note,
                      known=known or "не объявлен; pass = ноль новых красных")
    (pending / f"{id}.md").write_text(text, encoding="utf-8")
    rows.append((id, cat, prio, title, deps or "—"))

bl = ["# TASK-BACKLOG — CLOUD-LAB-SYNC-1 (24 задачи, 29.12.2026)", "",
      "Приоритет — реальные потребности альфы TerraLab (Alpha13 PARTIAL_DELIVERED,",
      "этап 14) и физического ядра. Фиктивных задач нет; закрытые исследования не",
      "дублируются (кроме независимой воспроизводимости C). Полные тексты —",
      "tasks/pending/CL-*.md в зеркале.", "",
      "| ID | Кат. | Приор. | Задача | Зависимости |", "|---|---|---|---|---|"]
for id, cat, prio, title, deps in rows:
    bl.append(f"| {id} | {cat} | {prio} | {title} | {deps} |")
bl += ["", "## Распределение", "",
       "- A (Haiku): " + ", ".join(r[0] for r in rows if r[1] == "A"),
       "- B (мощные модели): " + ", ".join(r[0] for r in rows if r[1] == "B"),
       "- C (Qwen): " + ", ".join(r[0] for r in rows if r[1] == "C"),
       "- D (Codex): " + ", ".join(r[0] for r in rows if r[1] == "D"), "",
       "## Очередность", "",
       "P0: CL-001→CL-003→CL-002/CL-004; CL-020 параллельно (независимый).",
       "P1: CL-005→CL-018; CL-006/007/008/010/012/021/023 по готовности.",
       "P2: CL-014/015/016/024. P3: CL-009/011/013/017/019/022.", "",
       "Заморозка DeepSeek: физика Runes/Water*, World/SimLoadGovernor,",
       "Terrain/StTerrainLake* — не менять в зеркале; фиксы только патч-кандидатами",
       "в tasks/review/ с HANDOFF для Codex. LOG-50/51/52, EOS, CFL, REST,",
       "поиск соседей, перенос массы/энтальпии, допуски — заморожены."]
text = "\n".join(bl)
(PKG / "TASK-BACKLOG.md").write_text(text, encoding="utf-8")
(MIRROR / "tasks" / "BACKLOG.md").write_text(text, encoding="utf-8")
print(f"tasks written: {len(rows)}")
print("categories:", {c: sum(1 for r in rows if r[1] == c) for c in "ABCD"})
