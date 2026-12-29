# ЗАДАЧА #001 — отчёт R0: разведка (запуск cf806d0f8078)

Дата: 2026-12-06. Режим: ТОЛЬКО ЧТЕНИЕ. Tracked-файлы не изменены (`git diff --stat` пуст).
Единственный созданный файл — этот отчёт в неотслеживаемом .orch/. Сборка не запускалась.

---

## (а) Исходная цель

Источник (дословно): `.orch/sessions/20261205-173737-d000.jsonl` строка 1; продублировано в
поле `goal` файла `.orch/runs/bae28b6fb864/final.json` (запуск crashed до создания плана).
Полное восстановление: `.orch/C1-RESTORE-REPORT.md`, сверка диска: `.orch/S1-REPORT.md`.

> ЦЕЛЬ ПРОЕКТА
> Довести игру Sangius Terra (UE 5.8 C++, Windows; магия = физика материи; вода = lazy SPH) от текущей точки до конца генератора (GEN-1, GEN-2, GEN-3) и остановиться. Работа идёт фазами: один запуск = одна фаза. ЭТОТ ЗАПУСК = ФАЗА 1, закрытие остатка воды. Дальше фазы 1 не планируй. В конце вызови finish с HANDOFF-блоком.

Цель ТЕКУЩЕГО запуска cf806d0f8078 (params.json): «Посмотри чо как и продолжи с того места где остановился, уже были сборки ue».

ВАЖНО: планы S1–S5 прошлых запусков (Target.cs V7 / FJsonObject FSharedString / порты MCP / navmesh)
порождены системным брифом UE-5.8, НЕ поручением владельца (C1-отчёт §1.4). Проверено на диске
(задача #003, запуск da71f70ad759, отчёт 003): оба Target.cs = BuildSettingsVersion.Latest, сборка
зелёная — эти пункты не являются реальными дефектами и не входят в остаток работы.
Бриф «нет Source/ — только Blueprint» ЛОЖЕН: модуль Game лежит в `Game\Source`
(Game.Target.cs / GameEditor.Target.cs подтверждены glob сегодня). Корневой Game.uproject устарел
(фантомный GameTests); настоящий проект — `Game\Game.uproject`. Команда verify шага R1b из плана
с КОРНЕВЫМ .uproject упадёт — использовать `tools\ue\build_ue.ps1` или Game\Game.uproject.

## (б) Что уже сделано; что в незакоммиченных правках

Сделано (по отчётам и коммитам):
1. ФАЗА 1 (мины 1–6) ЗАКРЫТА на диске: шаг C4 запуска fd4e53ca37ad = коммит `dd417278`
   (2026-12-06 12:47). Мина 4: четыре хардкода 293.15f → одна константа
   `WaterSph::WaterRefTemperatureK` (WaterSphCore.h/.cpp). Мина 5: Game.Data.EnvironmentParity
   1/1 RESULT=0 (run-20261206-123825). Мина 6: шагающие легаси 4/4 (run-20261206-123928);
   финал Game.Water+EnvironmentParity 24/24 failed=0 (run-20261206-124141).
   water-gates.json: WATER-2-HARDCODE=pass, WATER-2-GATES-REENDUCED=pass. Отчёт:
   `.orch/runs/fd4e53ca37ad/reports/004.md`. Приёмка владельца — отдельный акт (self-accept запрещён).
2. Задача #003 (da71f70ad759, S1–S3 ok): контрольная сборка RESULT=0
   (build-20261206-131504.log), «up to date» честный; пункты брифа UE-5.8 — не дефекты. Кода не менял.
3. Шаг C5 (fd4e53ca37ad, отчёт 005 = partial): ПОЛНАЯ РЕГРЕССИЯ начата, НЕ завершена —
   ACP-агент оборван по таймауту 3600 с на батче Game.Levels. Результаты батчей (index.json на диске):
   - run-20261206-125850: 26/26 green (failed=0) — водяной батч;
   - run-20261206-125955: 105/110, 5 red: OwnerRetirementScene, ProductionDoorScene
     (известный pre-existing, HUMAN-QUEUE «Capture production wiring»), Room, RuntimeCategories
     (известный средовой red под Null-RHI по NEXT.md), TimeStopAtHorizon;
   - run-20261206-130458 / -130530: изолированные перепроверки TimeStopAtHorizon / Room — обе Fail
     (не артефакт порядка батча);
   - run-20261206-130618 / -130627: батч Levels 131 тест — КРАШ, index.json нет (~89/131);
   - run-20261206-133305: Levels без семьи MaterialLabRebuild* (126 имён) — 80 Success / 8 Fail,
     затем КРАШ на MaterialLabMoltenPresentation, ~38 тестов не дошли, index.json нет;
   - run-20261206-134234: изолированный InteractPropsHaveMaterials — Fail (подтверждён вне батча).

Незакоммиченное (живой `git status --porcelain`, 19 записей, ВСЕ untracked, tracked-правок НЕТ):
- `$null` — файл 0 байт в корне, мусор PowerShell-редиректа;
- `Game/Plugins/Source` — ФАЙЛ 70 байт (не каталог!), создан сегодня 13:13, содержимое:
  `.ue_deps - False / DccMcpUnreal - True / Monolith-v0.24.0-UE5.8 - True` — случайный дамп
  детекта плагинов, мусор тулинга;
- `.orch/` — артефакты оркестратора (отчёты/планы/сессии), не коммитится;
- 16 скриптов `.qwen/tmp/c5_*` (батчи/диагностика C5, сегодня) и `slice3f_edit.ps1`/`slice3f_gate.ps1`
  (SLICE-3-F, уже применены и закоммичены 2026-12-01 — кандидаты на удаление).
Недоделанной фичи в грязном дереве НЕТ. Вся реальная работа — в коммитах (последний содержательный
dd417278; HEAD ec8d1f51 — auto-snapshot, +3 строки MonolithCalls.jsonl).

## (в) Статус последней сборки и первые ошибки

Сборка: ЗЕЛЁНАЯ. Последний лог `C:/Temp/ue-runs/build-20261206-134311.log`:
«Target is up to date», «Result: Succeeded», RESULT=0. Ошибок компиляции/линковки НЕТ.
Единственные предупреждения UBT (косметика, не ошибки):
- `Game\Game.uproject does not list plugin 'GameplayAbilities' as a dependency, but module 'Game' depends on 'GameplayAbilities'`;
- `... does not list plugin 'Fracture' ... depends on 'FractureEngine'`.

Ошибки — на стороне ТЕСТОВ (не сборки). Первые красные с файлами:
1. КРАШ батча Levels: `Game/Saved/Logs/Tests-20261206-133305.log`, 08.40.49:
   «Unhandled Exception: EXCEPTION_ACCESS_VIOLATION 0x0000000000000000», Fatal error.
   Последний стартовавший тест: `Game.Levels.MaterialLabMoltenPresentation`
   (Game/Source/Game/Levels/MaterialLabPhaseTests.cpp:111-114). Предыдущие два
   (MaterialLabLiveCutDebris/LiveFireSpread) — Success.
2. 8 Fail того же батча: 6 — известный known-red древесного семейства (CentroidExact,
   MaterialLabBirthVelocityPhysical, ChipClearOfPieces, ClawCutsTreeInGameMode,
   ClosingSpeedAtRest, HeightLawEndToEnd; седьмой TreeCutRealChunks не дошёл из-за краша);
   2 — ПОТЕНЦИАЛЬНО НОВЫЕ относительно baseline:
   - `Game.Levels.InteractPropsHaveMaterials` — Game/Source/Game/Levels/PropMaterialAuditTests.cpp:27
     (изолированно Fail, run-20261206-134234);
   - `Game.Levels.MaterialLabFragmentsSimulateAndVisible` —
     Game/Source/Game/Levels/MaterialLabGameModePathTests.cpp:607-610
     (был green в LAB-VISIBLE 12/12 run-20261130-183914 по STATUS.md).
3. Батч run-20261206-125955: Room и TimeStopAtHorizon Fail и изолированно
   (run-20261206-130530 / -130458) — сверить с known-red baseline, статус неизвестен.

## (г) Пронумерованный список оставшихся пунктов

Воркер-задачи (узкие, проверяемые):

1. **Изолировать крашер MaterialLabMoltenPresentation.** Одиночный прогон:
   `powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -Tests "Game.Levels.MaterialLabMoltenPresentation"`
   Файл теста: Game/Source/Game/Levels/MaterialLabPhaseTests.cpp:111. Цель — подтвердить
   воспроизводимость краша вне батча и получить стек (RESULT=14 CRASH → лог в C:/Temp/ue-runs).
   ANTI-LOOP: две неудачные попытки одной проверки — стоп, evidence, без третьей вариации.
   Правки в запретных зонах (RuneFieldChaos, Presentation, FractureGC, RunePhysicsComponent) НЕ делать.
2. **Догнать остаток регрессии Levels (~38 notRun + семья MaterialLabRebuild*, 4 теста).**
   Точные имена батчами через `build_ue.ps1 -Tests "Имя+Имя+..."` (wildcard запрещён), краш-семью
   изолировать по одному. Ожидание: 7 известных красных древесных, ноль НОВЫХ. Каждый прогон —
   run-id в evidence. Семья Rebuild* помечена C5 как «общий краш-путь RuneFieldChaos» — не чинить
   чужое, зафиксировать foreign_compile_error/crash в evidence.
3. **Триаж 2 потенциально новых красных** (InteractPropsHaveMaterials —
   PropMaterialAuditTests.cpp:27; MaterialLabFragmentsSimulateAndVisible —
   MaterialLabGameModePathTests.cpp:607). Прочитать сообщения Fail из
   Game/Saved/Logs/Tests-20261206-133305.log и run-20261206-134234, сравнить с baseline
   (STATUS.md LAB-VISIBLE / PRODUCTION-ФИКСЫ). Если дефект в своей зоне — одна узкая правка +
   verify тем же точным именем; если чужая зона/канон — blocked + числа в отчёт, не править.
4. **Сверить Room / TimeStopAtHorizon с known-red baseline** (изолированные Fail
   run-20261206-130530 / -130458). Классифицировать: известный средовой/предрешённый red или новый
   дефект; во втором случае — диагностика как в п.3. Правки канона/порогов запрещены.
5. **Финальная сводка S5/C5 + HANDOFF** после п.1–4: отчёт что работает (сборка зелёная, водяная
   фаза закрыта dd417278), список красных с классификацией, evidence run-id. Доки (STATUS.md /
   water-gates.json / level-gates.json) — только anchor-based правки evidence-полей, статусы
   без evidence не переставлять, self-accept запрещён.

НЕ воркер-задачи (решения владельца, вынести в finish/HUMAN-QUEUE):
6. Приёмка WATER-2-HARDCODE / WATER-2-GATES-REENDUCED; WATER-2-FIX Q1 (blocked, критерий сна);
   H12 (шагающий тест с температурой); опциональный объёмный ассерт 1e-6→1e-9
   (WaterSphCoreTests.cpp:459) — только по решению владельца. GEN-1..3 — после приёмки фазы 1.
7. Гигиена дерева (кандидаты, не срочно): удалить мусорные файлы `$null` и `Game/Plugins/Source`
   (70-байтный дамп), скрипты `.qwen/tmp/slice3f_*` (уже применены); c5_* — удалить в конце
   сессии по правилу экономии AGENTS §7.

НЕ исполнять (брифовые, не поручение владельца, не реальные дефекты):
8. BuildSettingsVersion.V7 в Target.cs, конвертация FJsonObject/FSharedString, порты UI 8010/MCP 8011,
   bShouldDiscardSubLevelNavData=False, список GameInstance BP. Подтверждено задачей #003:
   сборка зелёная на Latest; секции RecastNavMesh в Game/Config нет. Менять зелёный код по брифу —
   спекулятивная правка (запрещено).

Примечание для R1b: сборка уже зелёная (п. в); повторная сборка даст «Target is up to date».
Команда verify из плана использует корневой Game.uproject — НЕВЕРНЫЙ путь, упадёт; правильно:
`tools/ue/build_ue.ps1` (GameEditor, Game\Game.uproject). Редактор и LiveCodingConsole должны быть закрыты.
