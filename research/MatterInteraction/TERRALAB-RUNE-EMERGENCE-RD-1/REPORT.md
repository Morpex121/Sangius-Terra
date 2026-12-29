# REPORT — TERRALAB-RUNE-EMERGENCE-RD-1

Роль: независимое исследование выразительности 44 рун и полевой модели TerraLab.
Режим: source-only, офлайн, отдельный worktree. Без правок production/Content/
Config/Build.cs/контрактов, без UE/UBT/GPU, без lease, без merge/push.

**Вердикт: RD_COMPLETE_SCOPED.** Исследование, инвентарь и анализатор выполнены в
разрешённой области. Ни один статус не означает runtime PASS; UE-прогоны не выполнялись.

## 0. Preflight (зафиксировано)

- Репозиторий: `C:/Users/Hasee/Desktop/projekt/Game` (master worktree), 16 worktree.
- База исследования: коммит доказательств `b2f8c86889e02de101a673810c7593bc092ac0cb`
  (дерево `ffb6fa6b0b0d368b835249d380b5aaa3929fcdd5`), родитель — проверенный
  кандидат `7f325697d03a8245c482f158a442bc26c0fc9d43`; ancestry подтверждён
  (`merge-base --is-ancestor` OK). b2f8c868 — docs-only (добавлен manifest.json);
  исходный код идентичен кандидату.
- Собственный worktree: `Game-Rune-Emergence-RD`, ветка
  `terralab/rune-emergence-rd-1`, HEAD b2f8c868, чистый до коммита deliverables.
- Чужие worktree не переключались. `Game` (master) и `Game-Playable` имеют чужие
  изменения — не тронуты. Worktree мультибодного preflight
  (`Game-WMS-MB-Preflight`, ветка terralab/central-wms-multibody-preflight-1)
  оставлен нетронутым (этот пакет — самостоятельный, не замена).
- Процессы UE/UBT/editor/dotnet/cl/LiveCoding: не запущены (tasklist).
- Документы прочитаны: AGENTS.md, CANON.md, NEXT.md, STATUS.md,
  CENTRAL-CHAOS-STATE-SYNC-1 (handoff/ROOT-CAUSE/FLIGHT-SPEC/OPEN-BLOCKERS/manifest/
  REPORT-RU/RUNBOOK/ACCEPTANCE-MATRIX), TERRALAB-CENTRAL-RUNTIME-2 (NEXT/STATUS/
  DEPENDENCY-GRAPH), SIM-LOAD.md, runes/PHYSICS_RUNTIME.md,
  AM-SPH-INTEGRATION-PREFLIGHT-1/GATE-D.md, data/runes.csv, data-gates.json.
- Статусы сохранены: WMS_MOVING_LIFECYCLE_VERIFIED_SCOPED
  (CENTRAL-CHAOS-STATE-SYNC-1/manifest.json:3186, есть в базе b2f8c868),
  CENTRAL_RUNTIME_PARTIAL_VERIFIED (TERRALAB-CENTRAL-RUNTIME-2/STATUS.md);
  обычная игра WMS off.
- **Происхождение handoff-документов (точно):** в базе b2f8c868 каталог
  CENTRAL-CHAOS-STATE-SYNC-1 содержит manifest.json, ROOT-CAUSE.md, FLIGHT-SPEC.json,
  RUNBOOK.md, SPEC.json, TRACE-MAP.json, ENERGY-SPEC.md, CONTROL-SPEC.json,
  PENDING-SPEC.md. Narrative-документы REPORT-RU.md, OPEN-BLOCKERS.json,
  ACCEPTANCE-MATRIX.json, INTEGRATION-HANDOFF.md добавлены в docs-only потомке
  `47b9e8a0cb299f00931a6cab45e71caf4a76def1` (central HEAD, исходный код идентичен
  базе) и прочитаны из worktree Game-CentralIntegration. Ссылки на них ниже
  помечены «(47b9e8a0)»; факты WMS дополнительно подтверждены manifest.json базы.

## 1. Покрытие 44 рун

Инвентарь: `RUNE-INVENTORY.json` (44/44). Для каждой руны: ID (ERuneId),
каноническое имя (CANON §6; расхождения написания Raidho→Raido, Berkana→Berkano,
Wyrd→Wird, Anaerobic→Anaerob, Entropia→Entropy зафиксированы), уровень (1–6/Dragon),
школа (17 школ, assign_rune_schools.py), соло-каналы с единицами (runes.csv),
спецсемантика, партнёры по парам/тройкам, источники file:line, классификация.

Классификация (честная, без выдачи декларации за реализацию):
- **IMPLEMENTED_SOURCE — все 44**: соло-эффект в коде + asset==RuneTuning parity
  закреплён гейтом Game.Data.RuneEffectParity / RuneParity (run-20261122-210556,
  Data/data-gates.json DATA-1-F1-Runes; runes-import-report.json imported=44 failed=[]).
- **VERIFIED_RUNTIME aspects** (точечно, со scope): Fehu/Isa — термошоковый fracture
  (CANON §13 «[Fehu,Isa] ломает камень», room gates); Claw — production-рез
  (owner decision SLICE, SLICE-5 pass; визуал RHI blocked); Gebo — гравитационный
  статус + ритуал H2; TheOne/Chaos/Cosmos — Star/Supernova/BlackHole (Stellar H1
  run-20261123-001333, island не принят целиком).
- **School test coverage**: Death/Space/Chaos/Time/Memory/Nature/Blood — тесты
  PlayRoomSchoolTests/4Tests существуют, покрытие S5 batch C2 (2026-12-06);
  индивидуальный per-test результат в этом RD не верифицирован.
- **UNSUPPORTED aspects**: левитация через Gebo (дельта только вниз); replay эха
  памяти (только запись); прямые пакетные исходы Order-рун (positive-part).
- **CANON_ONLY / HYPOTHESIS**: новых рун не добавлялось; отсутствующие возможности
  (газодинамика, химия сверх данных, пластичность сверх ChemTuning, полная
  электродинамика, некромантия-биология) — пробелы, не фиктивные реализации.

## 2. Фактические результаты анализа

Анализатор `analyzer/rune_emergence.py` (Python 3.14.7, stdlib), **37/37 самопроверок**
паритета с исходниками. Результаты `analyzer/results/`.

- **Пары: 1936 упорядоченных** (44×44, повторения допустимы). 1896 коммутативны,
  **40 порядко-зависимы** (асимметричные Fehu/Isa↔Raidho; Balance с любой руной,
  меняющей LF/DF/Entropy; velocity-feedback). 5 обратимых (Jera/Kairos,
  Entropia/Synthesis, Balance+Balance только в фикс-точке). 31 вырожденная
  (нет пакетных исходов). 136 классов сигнатур. 87 стохастичны (Perthro).
- **Тройки: 85184 упорядоченных** (44³). 10 известных паттернов (только
  {Fehu,Isa,Raidho}); 7800 с взаимодействующей смежной парой; **77384 без
  взаимодействий** (руны 11–44 композиционно аддитивны). 15180 мультимножеств,
  **2684 порядко-чувствительны**. 14 обратимых, 210 вырожденных, 1270 с клампом.
- **Длинные цепи: 28** курируемых до 15 рун (структурный потолок). Ключевые:
  шок-усилитель FehuIsaFehu×5 → шок 2700 (Stone)/2025 (Metal), fracture обоих;
  чистый Fehu×15 → dT 2200 K, но fracture=False (нет запроса шока — разрушение
  идёт градиентным путём); кап скорости 30 м/с, гравитации 30 м/с² (вниз);
  LifeForce/Entropy/Memory/SpaceDistortion/DeathForce клампятся 1; TimeStop
  Kairos×4 M10 → dilation 0; blink 10 м; TheOne×15 M10 — все каналы, 6 клампов.

**Главный вывод о выразительности:** вся нетривиальная композиция (пары/тройки)
сосредоточена в первых 10 рунах (Fehu..Perthro). Руны 11–44 — аддитивные
каналы с нелинейностями только через velocity-feedback, Balance, клампы и путь
шока. Это граница выразительности «больших» рун, не дефект.

## 3. Полевая модель (FIELD-COMPOSITION.md)

- FFieldState — 17 каналов (13 скалярных + 4 векторных), состояние в точке,
  не сетка (CANON §4). ApplyChain — 4 НЕ чередующиеся фазы (соло→пары→тройки→шок).
- Initial в BuildEffectPackage — канонический дефолт; состояние тела входит через
  env (профиль/влажность/хрупкость/порог) и ActiveResistance, не через накопленное поле.
- **Суперпозиция не доказана**: аддитивное ядро + условные парные/тройные бонусы +
  нелинейные клампы/Balance/шок-путь. «Поле = сумма рун» неверно.
- **Потери информации**: руны→поле без потерь; поле→пакет теряет LightFlux/Void/
  Wind/EM, отрицательные части (positive-part), сжимает температурный путь в
  peak−trough; пакет→тело добавляет энтальпийные плато (dT пакета ≠ T тела).
- Минимальный набор полевых примитивов (исследовательская модель, не контракт):
  source/relax/stochastic/bonus_if_adjacent/path_functional/saturate/orient/
  attenuate/divide/positive_part/integrate_enthalpy/decay.

## 4. Материальная среда (в пределах подтверждённой семантики)

10 классов EMaterialType; SI-нормированные коэффициенты к Stone (EnvNorm).
Fracture-пороги: Wood 30/0.3, Stone 50/0.8, Metal 120/0.6, Water 999/0.0.
Вода не fracture шоком (brittleness 0). Теплоёмкость/проводимость из материалов.csv
(5286 записей); влажность применяется один раз (F2a); Arrhenius окисление/горение
из данных (FI2/FI3). Энтальпия с фазовыми плато (AddHeatEnergy). Дерево дешевле
нагревается в джоулях (низкая объёмная теплоёмкость), но пакетный dT максимален
у Wood (HC 0.63) — не путать запрос и джоули. **Water property split** (GATE-D §3.1):
MakeWaterProfile drift от CSV — открытый блокер точных водных экспериментов.

## 5. Лучшие идеи (топ-10, CODEX-HANDOFF.md §1)

EXP-01 термошоковый пресс, EXP-15 камера остановки времени, EXP-25 контактный
тепловой двигатель, EXP-03+27 поджиг и spread, EXP-14 blink, EXP-17+18 реген и
некроз/вампиризм, EXP-28 Void-экономика + Безмолвный, EXP-12 ракетные салазки,
EXP-24 термостат Баланса, EXP-19 термометр памяти. Все — на существующем opt-in
runtime, без правки ядра. Каталог: EXPERIMENT-CATALOG.json (30 кандидатов).

## 6. Неподтверждённые гипотезы (явно)

- Полевая композиция с персистентной суперпозицией — НЕ реализована (CANON §4 PH2
  отложен); предложена только как исследовательская модель.
- Полный EM-путь молния→плавление (FEATURE 19 калибровка есть, путь не принят).
- Stellar-принятие целиком (island, H1 частично).
- Replay эха памяти; прямые исходы Order-рун; левитация.
- Физическая работоспособность синтаксически допустимых комбинаций — не доказана
  (модель не знает геометрии/массы/контактов); количество комбинаций ≠ эффектов.
- Принципы референсных игр — интерпретация из внутренних знаний (внешний поиск
  вернул только community-источники по Noita, слабое свидетельство).

## 7. Блокеры (OPEN-BLOCKERS.json, 12)

HIGH: SPH stepping OFF / SPH-PRESSURE-SI-1 BLOCKED (RB-01); Water property split
(RB-02); WMS multibody/crash/menu-load не верифицированы (RB-03).
MEDIUM: EM-остров (RB-04); Stellar-остров (RB-05); Order-вырожденность (RB-06);
Memory replay (RB-07); SLICE/TREE-визуал RHI blocked (RB-12).
LOW: левитация невозможна (RB-08); устаревшие документы vs код (RB-09: бюджет
200→350, «1–5 рун»→15, комментарии резонанса); Perthro недетерминизм (RB-10);
ограничения исследования (RB-11).

## 8. Границы / что НЕ делалось

- Никаких UE/UBT/editor/GPU/cook-запусков; никаких lease; FPS не заявляется
  (только докладанные historical NullRHI-замеры из SIM-LOAD/GATE-D).
- Никаких production/Content/Config/Build.cs/контрактных правок; существующие
  тесты и пороги не менялись; чужие ветки не тронуты.
- Анализатор — модель поля/пакета, НЕ runtime-оракул; не эмулирует Chaos/энтальпию/
  контакты/float32.
- Self-review выполнен (JSON-валидация, ссылки, отсутствие production diff);
  **не называется независимым**.
- **Независимое read-only review** замороженного кандидата выполнено отдельным
  агентом (general-purpose, fresh, read-only): вердикт **ACCEPT_WITH_NOTES**,
  все 7 пунктов PASS (отсутствие production diff; 44/44 руны == ERuneId и
  runes.csv, 0 расхождений; анализатор 37/37 при запуске из внешнего cwd;
  11 JSON валидны; 3+ клейма сверены с исходником; отсутствие overclaim;
  19/19 хешей манифеста совпали). Две минорные неточности цитат строк
  (ApplyTripleInteraction 682-811, BuildEffectPackage :73) исправлены;
  substantive-клейма подтверждены. Review — read-only, правок не вносил.
- Один локальный docs-only коммит в своей ветке; без merge/push.

## 9. Рекомендуемый следующий шаг

1. Владелец: приёмка RD-0 (отчёт/инвентарь/анализатор), решения по RB-01..RB-07/RB-12.
2. Codex (после разрешения): GATE RD-1 — 6 низкорисковых демонстраций
   (EXP-01/15/14/17/18/28) в TerraLab, WMS off, оракулы по CODEX-HANDOFF §4.
3. Параллельно docs-only: обновить устаревшие документы (RB-09), решить
   Order-дизайн (RB-06) и Memory replay (RB-07).
4. Заблокированные подсистемы (EM/Stellar/SPH/WMS-water) — только после решений,
   по отдельным спекам; не запускать до этого.

## 10. Deliverables

REPORT.md, RUNE-INVENTORY.json, FIELD-COMPOSITION.md, COMBINATION-ANALYSIS.md,
EXPERIMENT-CATALOG.json, GAMEPLAY-RD.md, INTEGRATION-MAP.md, OPEN-BLOCKERS.json,
CODEX-HANDOFF.md, manifest.json, analyzer/ (rune_emergence.py, README.md, results/).
