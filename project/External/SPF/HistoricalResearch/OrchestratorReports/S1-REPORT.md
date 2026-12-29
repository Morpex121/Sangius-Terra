# ЗАДАЧА #002 — отчёт: шаг C2 = повтор S1 по восстановленному ТЗ

Исполнитель: hard-воркер (Qwen Code), запуск fd4e53ca37ad, шаг C2. Дата: 2026-12-06.
Режим: ТОЛЬКО ЧТЕНИЕ. В проекте ничего не изменено; единственный созданный файл — этот отчёт
(лежит в неотслеживаемом .orch/, поэтому `git status --short` не меняется).
Сборка не запускалась, тесты не запускались, git-история не тронута (никаких add/commit/reset/checkout/stash).

ТЗ, по которому выполнен шаг: S1 последнего плана (запуск b21b79524369, отчёт 001, попытка 1),
дословно восстановлен в `.orch/C1-RESTORE-REPORT.md` §2.1. Причина провала того S1 — ИНФРАСТРУКТУРА
(ACP-агенту передавалось выдуманное имя модели qwen-4-max → «model is not allowed for this credential»,
session/prompt обрывался до первого инструмента; C1-отчёт §3.1). Не ошибка кода и не невыполнимое ТЗ.
В этом запуске hard-профиль работает на собственной модели агента (use_model=false, доказано 5f271076a389).
Поправка к брифу, проверенная на диске: «нет Source/, проект только Blueprint» — ЛОЖЬ (см. §F).

---

## A) Исходная цель запуска (близко к тексту, с источником)

Источник (дословно): `.orch/sessions/20261205-173737-d000.jsonl`, строка 1 (role=you,
ts=2026-12-05T17:37:37+05:00); продублировано в поле `goal` файла `.orch/runs/bae28b6fb864/final.json`
(запуск crashed: ConnectionResetError [WinError 10054] ДО создания плана).

Блок «ЦЕЛЬ ПРОЕКТА» дословно:

> ЦЕЛЬ ПРОЕКТА
> Довести игру Sangius Terra (UE 5.8 C++, Windows; магия = физика материи; вода = lazy SPH) от текущей точки до конца генератора (GEN-1, GEN-2, GEN-3) и остановиться. Работа идёт фазами: один запуск = одна фаза. ЭТОТ ЗАПУСК = ФАЗА 1, закрытие остатка воды. Дальше фазы 1 не планируй. В конце вызови finish с HANDOFF-блоком.

Полное поручение (~15 КБ) содержит: контекст воды (REST-том, LOCAL ACTIVE, m=rho0*dx^3=0.008 кг при
dx=2 см, h≈2*dx), «ЧТО ДОКАЗАНО» мины 1–6, предрешённое H1/H2, запретные зоны, ШАГИ ФАЗЫ 1 (шаги 1–6),
критерии закрытия мин, формат HANDOFF, дорожную карту фаз 2–5, «НЕ ДЕЛАТЬ». Оно ни разу не было
превращено в план текущей сессии (bae28b6fb864 crashed).

ВАЖНО (установлено C1, подтверждено сравнением текстов): планы S1–S5 запусков 6ae5fe64219b,
0d7a9a0efa8b, b21b79524369 (Target.cs / FJsonObject / порты MCP / navmesh) порождены СИСТЕМНЫМ БРИФОМ
UE-5.8, а не поручением владельца о воде. План, соответствующий поручению, — запуск 07ee70d4928f
(ФАЗА 1, вода; trace.jsonl ts=2026-12-05T10:08:44Z, все шаги pending, отчётов нет).
Цели запусков цепочки («Поехали дружище», «Попробуй продолжить», «Погнали», «Давай заново этот шаг»,
«Продолжаем)») — реплики продолжения, а не самостоятельные цели.

Состояние мин на диске ПРОВЕРЕНО этим шагом (поручение требует сверки: «снимок может отставать»).
Результат сверки — в §B и §C. Ключевое расхождение с аудитом поручения: мина 6 и шаг 5 УЖЕ выполнены
на диске (коммиты 2026-12-04), поручение описывает их как частичные.

---

## B) Что уже сделано

### B1. Шаг R1 запуска 8dd369cdf89a (ok, verify_exit=0)

ТЗ и отчёт: `.orch/runs/8dd369cdf89a/reports/001.json` / `001.md` (сохранены целиком).
R1 — разведка БЕЗ ПРАВОК (профиль code, 12 шагов, $0.0184). Файлов не менял (verify
`git status --porcelain=v1` exit=0, дерево то же). Что установил:
- 4 «незакоммиченных файла» из брифа — мусор/артефакты тулинга, а не недоделанная фича
  (M Saved/Logs/MonolithCalls.jsonl; ?? .orch/; ?? .qwen/tmp/slice3f_edit.ps1; ?? .qwen/tmp/slice3f_gate.ps1).
- Source/ в корне нет, но UE-проект в подкаталоге Game/: Game/Source с модулем Game
  (Game.Target.cs, GameEditor.Target.cs, Game/Game.Build.cs); модуля GameTests на диске нет.
  Бриф «нет Source/ — только Blueprint» — баг детекта (смотрел <root>/Source).
- Следы прерванной работы ведут к SLICE-3-F: оба slice3f-скрипта уже применены
  (SliceProbeShot в MaterialLabSliceBody.cpp:1058-1113, level-gates.json SLICE-3=pass) и закоммичены 2026-12-01.
- Реальная незакрытая работа — через оркестратор .orch; последний запуск 8dd369cdf89a оборван
  после R1 (HTTP 400 invalid_request провайдера plusvibeapi.ru, не ACP).

R2–R6 (pending, собственных ТЗ нет — только заголовки из final.json):
R2 «Повторить S1 узко…», R3 «прежний S2», R4 «прежний S3 (механика)», R5 «прежний S4»,
R6 «прежний S5 + финальная проверка». Все ссылаются на план, порождённый брифом, а не поручением владельца.

### B2. Фактическое состояние водяной фазы на диске (проверено 2026-12-06, file:line)

Мина 1 (масса зерна rho0*dx^3): ЗАКРЫТА. Шагающий тест Game.Water.SphLedgerThawLatticeStep
(WaterSphCoreTests.cpp:510-571): WakeFromVolume решётка, m=0.008 ассерт :533, 600 полных Step :552,
guard==0, объём восстановлен 1e-6 :558. Green run-20261204-160717.

Мина 2 (double-леджер): ЗАКРЫТА ПО ТИПУ, допуск float-эпохи УЖЕ ужесточён.
FVolume.MassKg double — WaterSphCore.h:45; FLedgerEntry MassKg/VolumeCm3/EnthalpyJ double — h:57,58,62.
SphSleepFullPath: объёмный ассерт 1e-6 (WaterSphCoreTests.cpp:459), леджер-масса 1e-9 (:470).
Значение 0.0625 осталось ТОЛЬКО в комментариях (:341, :456, :475) — как допуска его больше нет.
Green run-20261204-160717 (33/33, failed=0).

Мина 3 (thaw по массе патча): ЗАКРЫТА. EnforceCaps + фасад ceil(LastDrainedMassKg/MCell):
3.0 кг → 375 зёрен (WaterSphCoreTests.cpp:521, :533; Game.Water.CouplingThawVolumeToSph green).

Мина 4 (latent и T): ЧАСТИЧНО — хардкод 293.15f ЖИВ, именованной константы НЕТ.
Latent-цикл закрыт (SphLedgerLatentCycle, CouplingFreezeSphToVolume, CouplingThawVolumeToSph green;
±1050048 J, сумма 0). LatentFusionJPerKg=350016 — пин WaterSphCore.h:104, привязан к materials.csv:3031
тестом паритета (НЕ трогать, H1). Остаток работы — 4 вхождения 293.15f (таблица §C2).

Мина 5 (паритет EnvNorm↔CSV): ОТКРЫТА. Расширенная версия Game.Data.EnvironmentParity
(9 CSV-представителей + контроль чувствительности CSV*1.001, RuneDataParityTests.cpp:374-595,
блок CsvRefs :521-531) добавлена коммитом 509c95da «auto: 2026-12-04 16:17:51» (+70/-13, проверено
git show) — ПОСЛЕ зелёного прогона run-20261204-160717 (16:07, в нём паритет был ещё Water-only).
Две последующие попытки — инфраструктурные NO_REPORT (подтверждено по логам):
- build-20261204-161756.log: UBT Result: Succeeded; Tests-20261204-161756.log:1080
  «LogInit: Failed to initialize COM for network monitoring», :1094-1095
  «FPlatformMisc::RequestExit(0, FEngineLoop::PreInitPreStartupScreen.CommandLineCommands)» —
  редактор вышел на PreInit, LogAutomationTest нет, automation-отчёта run-20261204-161756 нет.
- build-20261204-162727.log: UBT «Target is up to date», Succeeded; Tests-20261204-162727.log:1079
  та же COM-строка, :1093-1094 RequestExit на PreInit; отчёта run-20261204-162727 нет.
Это инфраструктура (RESULT=13 по классификации поручения), попытками проверки НЕ считается.
Предусловия владельца (перезагрузка ПК, редактор закрыт) выполнены 2026-12-05 до старта фазы —
новый прогон разрешён; при повторном RESULT=13 — blocked + вопрос человеку.

Мина 6 (легаси-массы 0.5/1/2 кг при r=2 см): МИГРАЦИЯ ШАГАЮЩИХ УЖЕ ВЫПОЛНЕНА на диске.
Все 4 теста, шагающих полный Step, несут решётку m=rho0*dx^3 и guard==0:
- Game.Water.SphDeterminism (WaterSphCoreTests.cpp:56-75): FillPatchLattice :64-65, 120 Step :68-69,
  guard==0 :73. Легаси-масс нет.
- Game.Water.SphBoundaryNoLeak (:294-348): AddLatticeGrain dx=2 :306-310, 120 Step :316,
  глобальное сохранение Sum(particles)+(Vol1-Vol0)==Mass0, допуск 1e-6 :343-344,
  Num()+SleepEntries==5 :345, guard==0 :346. Легаси-масс нет.
- Game.Water.SphSleepFullPath (:389-471): 3D-патч 8^3=512 решётки dx=2 :416-421, 600 Step :442,
  объём 1e-6 :459, леджер 1e-9 :470, guard==0 :460. Единственное 0.5f (:397) — НАМЕРЕННЫЙ
  guard-пробник на scratch-ядре G (не шагает): ассертит «guard flags» :398 и «guard never clamps» :399.
  Миграции НЕ подлежит (сломает проверку guard). В списке легаси поручения (~361,362) его нет.
- Game.Water.SphLedgerThawLatticeStep (:510-571): решётка из WakeFromVolume, Step :552, guard==0.
Все четыре — Success в run-20261204-160717 (index.json:6839/6769/7037/6884, state=Success, failed=0).
Оставшиеся легаси-массы живут ТОЛЬКО в нешагающих / StepSleep-тестах — по поручению их НЕ мигрировать,
а перечислить в HANDOFF как кандидатов (полный список — §C3).

Известные красные (древесные, не трогать, критерий «ноль новых»): CentroidExact, BirthVelocityPhysical,
ChipClearOfPieces, ClawCutsTreeInGameMode, ClosingSpeedAtRest, HeightLawEndToEnd, TreeCutRealChunks.

### B3. Гейты water-gates.json (Game/Source/Game/Runes/water-gates.json, 9949 Б)

WATER-1=pass, WATER-2=pass, WATER-2-STAB=pass (run-20261204-142934, 29/29),
WATER-2-LEDGER=pass (run-20261204-160717, 33/33), WATER-2-FIX=blocked.
WATER-2-FIX reason (дословно): «Q1 defect: sleep velocity criterion MicroSpeedCmS=1 cm/s is unreachable
in the full path (measured max grain speed 4303.844 cm/s over 120 steps); criterion not changed per
canon - owner decision required». Это 8-зерновая колонка (1D-цепочка не флюид — предрешено);
нынешний SphSleepFullPath на 512-патче зелёный (512/512 в REST). Статус гейта — заявление исполнителя,
не доказательство (поручение); приёмка владельца — отдельный акт.

---

## C) Список ОСТАВШИХСЯ задач (пронумерованный)

Порядок = шаги ФАЗЫ 1 поручения. Задачи 1–2 — реальные правки/прогоны; 3–4 — «уже сделано»
(сверка диска по требованию поручения «если уже сделано, написать уже сделано и ничего не запускать»);
5 — доки; 6 — решения владельца (не воркер-задачи).

### Задача 1. Мина 5: один прогон Game.Data.EnvironmentParity БЕЗ правок кода (шаг 2 поручения)

- Файлы: правок НЕТ. Тест: Game/Source/Game/Data/RuneDataParityTests.cpp:374-595
  (9 CSV-представителей :521-531, чувствительность 0.1% :556-563, Water-пины :567-588).
- Что делать: одна сборка+прогон. Команда verify (точная):
  `powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -Tests "Game.Data.EnvironmentParity"`
  Ожидание RESULT=0 → мина 5 закрыта, записать run-id.
- RESULT=13 NO_REPORT → инфраструктура: записать file:line лога, шаг blocked, исходники движка не читать,
  остальные задачи продолжать; мина 5 открыта в HANDOFF. Третья вариация после двух неудач запрещена.
- Красный по CSV-значению → настоящая попытка: правок CSV и FieldState.h НЕТ, СТОП, числа в finish
  (канон решает владелец). Харнесс паритета править можно ≤3 раз, раскрыть.
- EDITOR-ONLY: НЕТ (headless UnrealEditor-Cmd, -nullrhi; открытый редактор не нужен, но должен быть ЗАКРЫТ
  до сборки — код 11 EDITOR_RUNNING).
- Предусловия: snapshot.ps1 до сборки; редактор и LiveCodingConsole закрыты.

### Задача 2. Мина 4: хардкод 293.15f → одна именованная константа (шаг 3 поручения, H1)

- Файлы и якоря (проверено на диске 2026-12-06):
  | Файл | Строка | Текущий текст |
  |---|---|---|
  | Game/Source/Game/Runes/WaterSphCore.h | 32 | `float TemperatureK = 293.15f; // carried through sleep/wake/merge, never re-hardcoded` (FParticle) |
  | Game/Source/Game/Runes/WaterSphCore.h | 48 | `float TemperatureK = 293.15f; // thaw/sleep carry this, not a literal` (FVolume) |
  | Game/Source/Game/Runes/WaterSphCore.cpp | 149 | `P.TemperatureK = Volume.TemperatureK > 0.f ? Volume.TemperatureK : 293.15f; // inherited from the volume, carried on` |
  | Game/Source/Game/Runes/WaterSphCore.cpp | 448 | `const float VolT = Volume.TemperatureK > 0.f ? Volume.TemperatureK : 293.15f;` |
- Что менять: добавить ОДНУ именованную константу float со значением 293.15f в Water*-файл
  (естественно — WaterSphCore.h, namespace WaterSph; имя выбрать по конвенции файла, например
  DefaultTemperatureK), дефолты :32/:48 и тернарники cpp:149/:448 ссылаются на неё.
  Значение и поведение НЕ меняются (H1 предрешено). Рантайм-загрузку CSV НЕ делать.
- Другие файлы НЕ трогать. Вхождения 293.15 в тестах — НЕ цель: WaterCouplingTests.cpp:41
  (фикстура Material->Profile.Temperature_K), WaterSphCoreTests.cpp:572/:582 и WaterCouplingTests.cpp:282
  (комментарии/280.f). Если найдено вхождение вне Water* — СТОП и вопрос в отчёт.
- LatentFusionJPerKg=350016 (WaterSphCore.h:104) НЕ трогать — пин, привязан к CSV тестом паритета.
- Инструмент: WaterSphCore.cpp 24479 Б (>10 КБ) — только safe_replace.ps1 (якорная замена);
  WaterSphCore.h 9150 Б — после добавления константы станет >10 КБ, тоже safe_replace.
  Unity-блоб: не открывать namespace на уровне файла, квалифицировать имена (AGENTS.md §3).
- Verify (точная команда):
  `powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -Tests "Game.Water.SphLedgerLatentCycle+Game.Water.SphLedgerThawLatticeStep+Game.Water.CouplingThawVolumeToSph+Game.Water.CouplingFreezeSphToVolume"`
  Ожидание RESULT=0. Компиляционный фикс после сборки не считается вариацией.
- EDITOR-ONLY: НЕТ.
- Оговорка для HANDOFF (H12, вопрос владельца): энергетические тесты идут через StepSleep без сил,
  шагающего теста с температурой нет.

### Задача 3. Мина 6: миграция шагающих легаси-тестов — УЖЕ СДЕЛАНО (шаг 4 поручения)

Сверка диска (§B2): все 4 шагающих теста уже на решётке m=rho0*dx^3, 3D-патч, шаг<H, guard==0,
глобальное сохранение и Num()+SleepEntries ассерты на месте; green run-20261204-160717
(index.json: SphDeterminism :6839, SphBoundaryNoLeak :6769, SphSleepFullPath :7037,
SphLedgerThawLatticeStep :6884 — все Success). Правок НЕ требуется, запускать ничего не нужно.
Подтверждающий прогон при желании оркестратора (не обязателен):
`powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -Tests "Game.Water.SphDeterminism+Game.Water.SphBoundaryNoLeak+Game.Water.SphSleepFullPath+Game.Water.SphLedgerThawLatticeStep"`

Кандидаты на позднюю миграцию (НЕ шагают полный Step — по поручению НЕ мигрировать, только в HANDOFF):
| Файл:строка | Масса | Тест | Шагает? |
|---|---|---|---|
| WaterSphCoreTests.cpp:85,86 | 1.0f, 2.0f | Game.Water.SphMergeConserves (:78) | нет (MergePair) |
| WaterSphCoreTests.cpp:128,129 | 1.0f, 1.0f | Game.Water.SphBuoyancyUnchangedAfterMerge (:115) | нет |
| WaterSphCoreTests.cpp:145 | 8×0.5f FillPatch | Game.Water.SphWakeOnImpact (:138) | нет |
| WaterSphCoreTests.cpp:163 | 8×0.5f | Game.Water.SphWakeOnField (:156) | нет |
| WaterSphCoreTests.cpp:184 | 8×0.5f | Game.Water.SphNoWakeOnSupport (:177) | нет |
| WaterSphCoreTests.cpp:200 | 8×0.5f | Game.Water.SphNoWakeOnCamera (:193) | нет |
| WaterSphCoreTests.cpp:219,233 | 1.0f | Game.Water.SphSleepHysteresis (:209) | только StepSleep (:222,225,235) |
| WaterSphCoreTests.cpp:250 | 100×0.1f | Game.Water.SphCapRespected (:241) | нет |
| WaterSphCoreTests.cpp:273,277 | 0.041f, 2.62f | Game.Water.SphResolutionBoundaryContinuity (:263) | нет |
| WaterSphCoreTests.cpp:361,362 | 1.0f, 2.0f | Game.Water.SphMergedDensityVolumeWeighted (:352) | нет (MergePair) |
| WaterCouplingTests.cpp:94 | 0.5f | Game.Water.CouplingWakeOnBody (:82) | нет |
| WaterCouplingTests.cpp:124 | 0.5f | Game.Water.CouplingWakeOnField (:113) | нет |
| WaterCouplingTests.cpp:159,160 | 1.0f, 2.0f | Game.Water.CouplingFreezeSphToVolume (:140) | нет (SleepToVolume) |
| WaterCouplingTests.cpp:204 | 0.5f | Game.Water.CouplingSleepMergeInWorld (:185) | Step(0.f) :207 + StepSleep :210 — не полный Step |
| WaterCouplingTests.cpp:239,240,248 | 1.0f,1.0f,0.25f | Game.Water.CouplingBuoyancyStableAcrossMerge (:224) | нет |
| WaterCouplingTests.cpp:290,291 | 1.0f, 2.0f | Game.Water.CouplingThawVolumeToSph (:261) | нет (WakeFromVolume) |
Намеренный исключение: WaterSphCoreTests.cpp:397 (0.5f guard-пробник SphSleepFullPath) — не легаси-цель.

### Задача 4. Шаг 5 поручения (опциональный допуск 0.0625→1e-9) — ПРЕДПОСЫЛКА УСТАРЕЛА, уже сделано строже

На диске допуска 0.0625 в SphSleepFullPath НЕТ: объёмный ассерт уже double 1e-6
(WaterSphCoreTests.cpp:459), леджер-масса 1e-9 (:470); 0.0625 — только комментарии (:341,456,475).
Ужесточение выполнено в WATER-2-LEDGER/STAB и зелёное (run-20261204-160717). Действий НЕ требуется.
Если владелец хочет ровно 1e-9 на объёмном ассерте (:459, 1e-6→1e-9) — это ОДНА правка, ОДНА попытка,
только после зелёных задач 1–2; красный → вернуть прежнее значение и записать числа расхождения
(evidence double-частицы, не повод для клампа). Ослаблять любые другие допуски нельзя.
Мина 2 по критерию поручения: «закрыта по типу»; с учётом уже выполненного ужесточения — закрыта полностью
(приёмка владельца отдельным актом).

### Задача 5. Доки (шаг 6 поручения): STATUS.md + water-gates.json, только evidence

- Game/docs/STATUS.md:187 (50908 Б, >10 КБ — safe_replace): строка заявляет «хардкод 293.15 и мёртвый
  тернарник убраны» — на диске 4 живых вхождения (§C2). Исправить по фактическим результатам задач 1–2
  (после задачи 2 утверждение станет правдой — тогда зафиксировать константу и run-id; если задача 2
  не выполнена — писать фактическое состояние). Строки про статус мин 1–6 — по доказательствам.
- Game/Source/Game/Runes/water-gates.json (9949 Б): менять ТОЛЬКО evidence-поля (run-id, число тестов,
  имена). Статусы гейтов не переставлять без evidence; «принято» не ставить (self-accept запрещён).
  Большие evidence-строки (до 60+ КБ в строке у level-gates; здесь ~4 КБ) — только якорная замена, не regex.
- Только ASCII в правках, кириллица через Edit; новых .md НЕ создавать.
- Verify: `git diff --stat` показывает правки ТОЛЬКО в этих двух файлах.
- EDITOR-ONLY: НЕТ.

### Задача 6. Решения владельца (НЕ воркер-задачи, вынести в finish/HUMAN-QUEUE)

- WATER-2-FIX Q1 (blocked): критерий сна MicroSpeedCmS=1 недостижим в 8-зерновой колонке полного пути
  (4303.844 см/с за 120 шагов); критерий не менялся (канон). Нынешний 512-патч SphSleepFullPath зелёный.
  Нужно решение владельца: критерий vs ядро/граница; статус гейта до решения не менять.
- H12: принять ли мину 4 без шагающего энергетического теста (энергия идёт через StepSleep без сил)
  или поставить такой тест.
- H4 (бюджет кадра на 3060) и H11 (формат water-descriptors перед GEN-1) — только после фазы 1, не в этой цепочке.
- GEN стартует только когда мины 1–6 закрыты по доказательству. Сейчас по доказательству не закрыта
  мина 5 (нет RESULT=0 расширенного паритета); мина 4 — остаток константы (задача 2).

### НЕ задачи владельца (брифовые, НЕ исполнять без решения владельца)

Из планов 0d7a9a0efa8b/b21b79524369, порождённых брифом (C1 §1.4): BuildSettingsVersion.V7 в Target.cs
(на диске оба Target.cs = BuildSettingsVersion.Latest, сборки зелёные — менять незачем), конвертация
FJsonObject UE::FSharedString→FString, порты UI 8010/MCP 8011, navmesh bShouldDiscardSubLevelNavData=False
(в Game/Config секции RecastNavMesh и параметра НЕТ — проверено grep), список GameInstance BP через MCP.
В поручении владельца этих задач нет; предрешённое и запретные зоны поручения их не санкционируют.

Запретные зоны поручения (копировать в task каждого шага дословно):
GC-core/FractureGC (не вызывать), RuneVoxelBlock.cpp, Presentation.cpp, HeatPad, пороги thr/канон,
математика SliceGeometry/SliceField/FieldResolution, правка CSV, RuneMatrix/RuneFieldChaos,
RunePhysicsComponent, чужие акторы карты, металлы/камень, Engine Water.dll. Новых .md не создавать.
Нужна правка в зоне: СТОП, описать в отчёте, не править.

---

## D) Незакоммиченные файлы и что в них изменено

`git status --short` (живой, 2026-12-06):
```
 M Saved/Logs/MonolithCalls.jsonl
?? .orch/
?? .qwen/tmp/slice3f_edit.ps1
?? .qwen/tmp/slice3f_gate.ps1
```
- Saved/Logs/MonolithCalls.jsonl: `git diff --stat` = +19 строк, 0 удалений. Содержимое диффа —
  19 записей неудачных MCP-discovery-проб (namespace prompts/list, resources/list, tools/list;
  ok:false, duration ~4.0–4.1 с, params_hash bf21a9e8…, ts 2026-12-05T10:09:34Z…2026-12-06T07:08:05Z).
  Мусор тулинга (редактор не отвечал на discovery), не недоделанная фича. Кандидат в .gitignore (решение владельца).
- .orch/ — артефакты оркестратора (runs/, sessions/, logs/, C1-RESTORE-REPORT.md, этот отчёт). Не коммитится.
- .qwen/tmp/slice3f_edit.ps1, slice3f_gate.ps1 — скрипты SLICE-3-F, УЖЕ применены и закоммичены 2026-12-01
  (R1: SliceProbeShot в MaterialLabSliceBody.cpp:1058-1113, level-gates.json SLICE-3=pass). Кандидаты на удаление.
Недоделанной фичи в грязном дереве НЕТ. Вся реальная работа — в коммитах 2026-12-03/04 (вода) и в поручении ФАЗЫ 1.

`git log -15 --stat` (выполнен с --stat-count=5 для читаемости; последние 15 коммитов — auto-snapshot
2026-12-03 17:27 … 2026-12-04 16:17, автор Goose <goose@local>): водяные коммиты bdbed86a (ядро SPH +881),
92f38eec, 1bbf8c3a (фасад +499), 1fbd598a, 789aeff7, 3a769123 (WATER-2-STAB +548), f1f5729a, d0bcc8ef,
729f7254, d191caf4, ea32a75a (LEDGER +379), aff333bf, 509c95da (паритет 9 case +70/-13, HEAD).

---

## E) Восстановление цели

ЦЕЛЬ ВОССТАНОВЛЕНА (§A). Строка «ЦЕЛЬ НЕ ВОССТАНОВЛЕНА» не требуется.
Проверенные источники: .orch/sessions/20261205-173737-d000.jsonl (строка 1),
.orch/runs/bae28b6fb864/final.json (goal, crashed), .orch/runs/8dd369cdf89a/reports/001.md (R1 ok),
.orch/runs/8dd369cdf89a/final.json (план R1–R6, ошибка 400), .orch/runs/b21b79524369/final.json +
reports/001,002,003,003b (последний план S1–S5, ACP-ошибка модели), .orch/runs/0d7a9a0efa8b/final.json +
reports/001 (предыдущий план), .orch/runs/07ee70d4928f/trace.jsonl (водяной план),
.orch/runs/5f271076a389/reports/001.md (hard заработал с use_model=false), .orch/C1-RESTORE-REPORT.md,
.orch/context.json, .orch/tmp_goal.txt. Файлов plan*.json/state*.json/tasks.json/history.* в .orch НЕТ
(планы — в trace.jsonl kind=plan и final.json). .orch/PROJECT.md, упомянутый в поручении, на диске
ОТСУТСТВУЕТ (правила среды фактически в AGENTS.md).

---

## F) Расположение C++ (проверка по требованию ТЗ S1)

- Source/ в КОРНЕ репо (C:\Users\Hasee\Desktop\projekt\Game) — НЕТ.
- UE-проект в подкаталоге Game/: C:\Users\Hasee\Desktop\projekt\Game\Game\Source\
  - Game.Target.cs — `DefaultBuildSettings = BuildSettingsVersion.Latest;` (строка 8), Type=Game, ExtraModuleNames «Game».
  - GameEditor.Target.cs — `DefaultBuildSettings = BuildSettingsVersion.Latest;` (строка 8), Type=Editor.
  - Game\Game.Build.cs — модуль Game.
- Модуля GameTests на диске НЕТ. .orch/context.json заявляет modules [Game, GameTests] и
  has_source=false / is_blueprint_only=true — баг детекта (смотрел корень, не Game/).
- Game.uproject существует в ДВУХ местах: корень и Game\Game.uproject. UBT в логах использует
  Game\Game.uproject (build-20261204-162727.log: «C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject
  does not list plugin 'GameplayAbilities'…»). Сборка идёт через tools/ue/build_ue.ps1 (GameEditor).
- Вывод: задачи «поправь C++ в модуле Game» ВЫПОЛНИМЫ; утверждение брифа о Blueprint-only ложно.
  Упавшие S1/S2 были задачами только на чтение и падали из-за имени модели ACP, не из-за отсутствия Source/.

---

## G) Точные имена тестов (сверка существования, IMPLEMENT_SIMPLE_AUTOMATION_TEST)

| Имя теста | Файл:строка имени | Существует |
|---|---|---|
| Game.Water.SphDeterminism | WaterSphCoreTests.cpp:57 | да |
| Game.Water.SphBoundaryNoLeak | WaterSphCoreTests.cpp:295 | да |
| Game.Water.SphSleepFullPath | WaterSphCoreTests.cpp:390 | да |
| Game.Water.SphLedgerThawLatticeStep | WaterSphCoreTests.cpp:511 | да |
| Game.Water.SphLedgerLatentCycle | WaterSphCoreTests.cpp:574 | да |
| Game.Water.CouplingThawVolumeToSph | WaterCouplingTests.cpp:262 | да |
| Game.Water.CouplingFreezeSphToVolume | WaterCouplingTests.cpp:141 | да |
| Game.Data.EnvironmentParity | Data/RuneDataParityTests.cpp:375 | да |

Все 8 — Success в run-20261204-160717 (Game/Saved/Automation/run-20261204-160717/index.json,
33 теста: succeeded=12, succeededWithWarnings=21, failed=0, notRun=0). ВНИМАНИЕ: EnvironmentParity
в том прогоне — СТАРАЯ (Water-only) версия; расширенная (9 case) добавлена позже (§B2, мина 5).

## H) Проверка шага (verify по ТЗ S1)

ТЗ S1: «git status --short должен остаться неизменным — ты ничего не правил».
До и после создания этого отчёта (внутри неотслеживаемого .orch/) вывод ИДЕНТИЧЕН (проверено 2026-12-06):
```
 M Saved/Logs/MonolithCalls.jsonl
?? .orch/
?? .qwen/tmp/slice3f_edit.ps1
?? .qwen/tmp/slice3f_gate.ps1
```
Правок tracked-файлов: 0. Сборка не запускалась. Дополнительно: UnrealEditor.exe и LiveCodingConsole.exe
НЕ запущены (tasklist) — предусловие сборки для задач 1–2 выполнено.
