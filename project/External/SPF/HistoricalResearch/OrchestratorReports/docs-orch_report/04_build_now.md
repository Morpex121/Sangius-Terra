# 04 — Контрольная сборка без исправлений (шаг A4, задача #004)

Дата: 2026-12-06, ~19:33–19:40 локального времени. Правки кода: **ноль** (требование A4
соблюдено). Сборка запущена ровно один раз через `tools/ue/build_ue.ps1` (GameEditor
Development Win64, проект `Game/Game.uproject` — правильный, не устаревший корневой).

## 1. Вердикт

**Контрольная сборка НЕ выполнена: `RESULT=11 EDITOR_RUNNING pids=11084`.** Это не
дефект проекта — блокером является зависший осиротевший тест-раннер прошлой сессии
(разбор в §3). Состояние кода по read-only evidence — **зелёное, up-to-date честный**
(§4). Незакрытых компиляционных дефектов нет; пункты брифа (V7 и т.п.) реальными
ошибками не являются (§5). Дополнительно найдено **новое подозрение на дефект кода**:
hang теста `FullRoom.SourceRealPrismMembershipSeam` (§3.3) — не сборочный, а рантайм.

Для завершения A4 требуется одно действие владельца: завершить PID 11084 (или
разрешить это агенту), после чего один прогон `build_ue.ps1` даст `RESULT=0`
(up-to-date, ~2 с). Попытка агента завершить процесс заблокирована auto-режимом
дважды (§3.4), обход не выполнялся.

## 2. Хронология захода

| Время (лок.) | Действие | Результат |
|---|---|---|
| 19:32 | `tasklist` UnrealEditor.exe / LiveCodingConsole.exe | не запущены |
| 19:33 | `snapshot.ps1` (правило AGENTS §1.2) | working tree clean |
| 19:33 | `build_ue.ps1` — единственная попытка сборки | `RESULT=11 EDITOR_RUNNING pids=11084` |
| 19:33–19:36 | диагностика PID 11084 (read-only) | зависший осиротевший тест-раннер, §3 |
| 19:36–19:38 | `taskkill /PID 11084 /F` ×2 | заблокировано auto-режимом; вопрос владельцу без ответа |
| 19:39 | read-only evidence свежести DLL/исходников | §4 |

## 3. Блокер: PID 11084 — зависший тест-раннер run-20261206-160859

### 3.1 Идентификация

- Процесс: `UnrealEditor-Cmd.exe`, PID 11084, старт **2026-12-06 16:09:01**, память ~3.2 ГБ.
- Командная строка: `Game/Game.uproject -ExecCmds="Automation RunTests
  Game.Runes.Physics.FullRoom.SourcePartialArithmeticGate+…(12 тестов)…;quit"
  -ReportExportPath="…/Game/Saved/Automation/run-20261206-160859" -unattended -nopause
  -nullrhi -nosound -log=Tests-20261206-160859.log`.
- Это тестовый батч последней сборки дня из отчёта 03 (`build-20261206-160859.log`,
  16:08:59, Succeeded up-to-date) — раннер запущен тем же скриптом сразу после сборки.
- **Родитель (PID 16928) мёртв** — процесс осиротевший, сценарий кода 15 TEST_TIMEOUT
  («процесс остался жив, разобраться вручную», AGENTS §2).

### 3.2 Доказательства hang (не «долгий тест»)

- `Game/Saved/Logs/Tests-20261206-160859.log` (время в логе UTC): последняя активность
  теста — **11:09:40 UTC = 16:09:40 лок.**, кадр **[300]**. Далее 3.4 часа только
  часовой DDC-maintenance heartbeat (12:11/13:11/14:11 UTC) на том же кадре [300] —
  game thread не тикает.
- `C:/Temp/ue-runs/tests-20261206-160859.err` пишется каждые 15 с, но это DEBUG-heartbeat
  плагина dcc-mcp (FileRegistry lock), не прогресс тестов.
- CPU: **12279 с за ~3.4 ч стены ≈ 100% одного ядра**; контрольный замер: +6.06 с CPU
  за 6 с стены — спин, а не ожидание. `Responding: True` (окно message-pump живо, GT — нет).
- Отчёт прогона **не написан**: в `run-20261206-160859/` только `index.html` (23356 б,
  16:09:32, болванка), `index.json` отсутствует.

### 3.3 Точка зависания — кандидат в новые красные

Последние строки теста перед заморозкой кадра:

```
[11.09.37:475] Test Started. Name={SourceRealPrismMembershipSeam}
               Path={Game.Runes.Physics.FullRoom.SourceRealPrismMembershipSeam}
[11.09.37:490] PHYSROOM_JOB_STAGE call=16551453 stage=20 thread=5612 max-units=1 total=0 …
[11.09.38:323] PHYSROOM_JOB_STAGE call=51613326 stage=21 thread=5612 max-units=1
               total=35061873 intersection=0 surface=0 membership=35061873 flood=0
```

Тест `Game.Runes.Physics.FullRoom.SourceRealPrismMembershipSeam` завис на **stage=21
(membership, 35 061 873 единиц)**: воркер крутит ядро, кадр мира заморожен, выхода нет
3.4 часа. Предыдущий тест батча `SourcePublicationR3c` завершился штатно
(PHYSROOM_PUB_AUDIT_ENTER n=20 cells=27 accepted=27). Это согласуется с памятью
«regression C5 unfinished — new-red candidates»: hang — самостоятельный дефект
ядра/теста FullRoom, требует отдельного гейта, не правился в рамках A4.

### 3.4 Почему процесс не завершён агентом

`taskkill /PID 11084 /F` заблокирован auto-режимом дважды (вторая попытка — по
инструкции самого отказа «retry for manual approval»). Вопрос владельцу через
ask_user_question остался без ответа. Согласно правилу о запрещённых действиях обход
не выполнялся; ANTI-LOOP (2 неудачи — стоп) соблюдён. Предписание AGENTS для кода 11 —
закрыть редакторские процессы; исполнение требует владельца или явного разрешения.

## 4. Состояние кода без сборки (read-only evidence)

- Последняя сборка: `C:/Temp/ue-runs/build-20261206-160859.log` — `Target is up to date`,
  `Result: Succeeded`, 1.77 с, 0 ошибок.
- Честность up-to-date проверена сравнением времени:
  `Game/Binaries/Win64/UnrealEditor-Game.dll` = **2026-12-06 14:31:03**;
  новейший исходник `Game/Source/Game/Levels/PlayRoomTests.cpp` = **14:30:10**
  (далее PolygonZoneTests.cpp 14:27:49, PropMaterialAuditTests.cpp 14:16:03,
  WaterSphCore.cpp 14:06:00). DLL новее всех исходников → перекомпиляция не требуется,
  контрольная сборка после снятия блокера обязана быть up-to-date зелёной.
- Единственные warning'и UBT — косметические, на сборку не влияют:
  `Game.uproject does not list plugin 'GameplayAbilities' … 'Fracture'` (модуль Game
  зависит, .uproject не перечисляет).

## 5. Первопричины ошибок (сводка A3+A4, правки не вносились)

По 273 логам `C:/Temp/ue-runs` (отчёт `03_builds.md`): 236 Succeeded, 36 Failed —
**все 36 падений это ошибки компиляции в коде проекта** (тесты/MaterialLab/Slice),
каждая серия закрыта ближайшей успешной сборкой; LNK-ошибок, крашей UBT, BUSY — 0.
Классы: устаревшие идентификаторы/API в тестах (C2065/C2039/C3861/C266x), синтаксис
после якорных правок (C2143/C2018 `0x60`), warning-as-error (C4458/C4459/C4702),
unity-каскады (3 случая, корень всегда один проектный файл).

Пункты обязательного чеклиста брифа UE-5.8 **не подтверждены ни одним логом**:
ошибок, связанных с `BuildSettingsVersion`, в 273 логах нет; оба Target.cs стоят на
`BuildSettingsVersion.Latest` и собираются зелёно. Замена Latest→V7 в зелёном
проекте — спекулятивная правка, запрещённая шагом A4 («без исправлений»). Прочие
пункты (Xcode/HTAnimEd — macOS, FSharedString, deprecated, navmesh, порты MCP) к
наблюдаемым ошибкам отношения не имеют. Инфраструктурные падения прошлых цепочек
оркестратора были ACP/провайдерными, не кодовыми (память brief-ue58-checklist).

## 6. Что нужно для закрытия A4

1. Владелец завершает зависший PID 11084 (`taskkill /PID 11084 /F`) или разрешает это
   агенту. Данные прогона run-20261206-160859 уже потеряны (hang, index.json нет) —
   терять нечего; evidence hang сохранён в §3.3 и логах.
2. Один прогон `powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1` →
   ожидается `RESULT=0`, up-to-date (§4).
3. Отдельной задачей (вне A4): гейт на hang `FullRoom.SourceRealPrismMembershipSeam`
   stage=21 membership — кандидат в новые красные регрессии C5.
