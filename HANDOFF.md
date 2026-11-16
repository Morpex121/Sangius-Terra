# HANDOFF — Sangius Terra, состояние на 2026-11-16 19:50 +05:00

Точка входа для новой сессии. Прочитай целиком, потом `docs/CANON.md` — особенно раздел 15.

**Сборка зелёная: `RESULT=0`.** Коммит `4234949f`. Тесты — 3 из 5 проходят, два падают
на стенде (раздел 4).

---

## 1. Что было и что сделано

**Потеря кода.** `RuneCasterComponent.cpp` (25 КБ) был перезаписан одним переводом строки
2026-11-16 в 15:21:47. Корзина, теневые копии и история редактора были пусты. Вероятный
механизм — патч-скрипт без защиты от записи пустого результата.

**Восстановление.** Файл написан заново по заголовку, 490 строк. Восстановлены
`CastAtCursor` с проверкой скорости и ценой по Void, весь комнатный протокол оплаты,
презентация и жизненный цикл. Структура `FRunePresentationRow` тоже.

**Git заведён.** Три исходных коммита плюс текущие:

```
dca472f0 auto: 2026-11-16 19:44:10
4234949f fix: unity-build ambiguities, EFailure qualifier, named NS helpers; build RESULT=0
2c1511af docs: handoff for next session
500e4799 WIP: recovered RuneCasterComponent, CS2 cost path, materials synced 4400/4402
877d982e baseline: state before RuneCasterComponent recovery
```

**Сборка починена.** 133 ошибки → 0. Подробности в разделе 3, причина — в разделе 2.

---

## 2. Главное открытие: 84 из 133 ошибок были ложными

Хендофф прошлой сессии утверждал, что сломаны два тестовых файла. Фактически в логе
`build-20261116-172909.log` было 133 ошибки в десяти файлах, шесть из них боевые.

Настоящая причина большей части: **UBT перешёл в adaptive non-unity build по `git status`**.
Как только появился репозиторий, каждый незакоммиченный `.cpp` стали выдирать из unity-блоба
и собирать отдельно. Десять файлов модуля `Game` никогда не собирались вне unity и не несут
собственных транзитивных include.

Второй слой: пересборка блобов сдвинула соседство файлов, и в один `.cpp` попали
одноимённые помощники из анонимных namespace плюс протёкшие `using namespace`.

Решение — `Game/Saved/UnrealBuildTool/BuildConfiguration.xml`:
`<bUseAdaptiveUnityBuild>false</bUseAdaptiveUnityBuild>`. Файл намеренно в git,
исключение прописано в `.gitignore`.

---

## 3. Что исправлено в коде

| Файл | Правка |
|---|---|
| `RuneRoomSparseFractureTest.cpp` | 14× `EFailure::` → `RuneRoomSparseFracture::EFailure::` (это enum фрактуры, а не Voxel); лямбда `CheckReject` принимает `RuneRoomSparseFracture::EFailure`; `MaxCells` → `RuneRoomSparseVoxel::MaxCells` |
| `RuneRoomMeshJobsTest.cpp`, `RuneRoomFractureDispatch.Test.cpp`, `RuneRoomMeshPublishIntegrationTest.cpp` | `EResult` → `RuneRoomSparseVoxel::EResult`; `EFailure`/`FResult` → `RuneRoomMeshJobs::` |
| `RuneRoomMeshJobs.cpp` | `EResult` → `RuneRoomSparseVoxel::EResult` |
| `RuneRoomSourceIntegration.Test.cpp`, `RuneRoomSourcePreparation.cpp` | `FResult` → `RuneRoomVoxelSource::FResult` |
| `ThermalPropagationSubsystem.cpp` | помощники получили префикс `Thermal*`: конфликт `FindPrimitive` с `MaterialContactReactions.cpp` |
| `RuneLocomotionBindings.cpp` | помощники в `LocomotionBindingsDetail`, `GetEim` → `LocomotionGetEim`: конфликт с `RuneInputRuntimeBindings.cpp` |
| `RuneInputVariantADedupTest.cpp` | локальные `SlotActionPaths`/`SlotKeys` → `DiskSlotActionPaths`/`DiskSlotKeys`: `C4459`, тень на массивы из `RuneInputRuntimeBindings.cpp` |
| `RuneCasterComponent.cpp` | `CastAtCursor` повторно ищет `Loadout`, если кэш из `BeginPlay` пуст |
| `.gitignore` | пути были с префиксом `Game/`, а репозиторий уже в `Game` — 11 файлов `Intermediate`/`Saved`/`Binaries` попали в baseline. Исправлено, из индекса убраны |

**Правило на будущее:** анонимный namespace не изолирует имена между файлами внутри блоба.
Помощники, которые могут совпасть, получают префикс файла. Подробнее — CANON раздел 15.2.

---

## 4. Что сломано прямо сейчас

Сборка проходит. Два теста падают, и оба — на стенде, не на логике.

```
Test Fail  Game.Magic.CastLimits.CasterRitualZeroes
  ERROR Expected 'twelve rune ritual succeeds' to be true.
  ERROR Expected 'ritual zeroes resonance' to be 0.000000, but it was 250.000000

Test Fail  Game.Magic.CastLimits.CasterVoidScales
  ERROR Expected 'impulse succeeds' to be true.
  ERROR Expected 'cast succeeds' to be true.
  ERROR Expected 'cast charges more void than impulse' to be true.
```

`CastAtCursor` возвращает `false` уже после проверки limits, то есть цепочка проходит гейт
скорости и падает дальше. Кандидаты по порядку проверки в `RuneCasterComponent.cpp`:
`!OwnerPawn`, `!PC`, `!bHit` / `!Hit.GetActor()`, отказ комнаты. В фикстуре
(`Source/Game/Magic/CastSpeedTests.cpp`) pawn — `ADefaultPawn` с `Possess`, цель —
`ADummyTarget` в 500 см по +X, луч идёт из `GetPlayerViewPoint`.

Что проверять первым: попадает ли луч вообще — `ADefaultPawn` без `PlayerCameraManager`
даёт вид из начала координат, а фикстура ставит всех на `(15000, 500, 300)`.

Проходящие тесты: `Game.Levels.FractureIntegration`, `Game.Magic.CastLimits.CasterRejectsLong`,
`Game.UI.ChainBuilder.LockedBelow200`.

**Ложное имя в хендоффе прошлой сессии:** `Game.Materials.HeatSpreads` не существует.
Подходящего теста тепла нет; `FieldInteractionTests.cpp` содержит только
`Game.Materials.ContactOxidation`. Гейт FI1 в `field-gates.json` числится `pass`, но
доказательства в виде этого теста нет.

---

## 5. Защита от повторения — сделано

### 5.1 Якорная замена с проверкой

```
powershell -File C:\Temp\safe_replace.ps1 -Path <файл> -Anchor '<старое>' -Replacement '<новое>'
```

Отказывается работать, если якорь не уникален, если файл уменьшается больше чем на 20%,
если большой файл схлопывается в заглушку или в результате появляются NUL-байты.
Проверено: корректный якорь проходит, несуществующий отклоняется.

Запрещено: запись файла больше 10 КБ целиком, массовые regex-замены по файлу.

### 5.2 Автокоммит

```
powershell -File C:\Temp\snapshot.ps1
```

Коммитит всё изменённое с меткой времени. Работает (первый вариант падал на git-warning
в stderr — git пишет «LF will be replaced by CRLF» и с `$ErrorActionPreference='Stop'`
скрипт умирал; теперь stderr перенаправлен).

Запускать перед каждой сборкой.

### 5.3 Точки отката

```powershell
git show 500e4799:Game/Source/Game/Runes/RuneCasterComponent.cpp > Game\Source\Game\Runes\RuneCasterComponent.cpp
git show 4234949f --stat
```

---

## 6. Состояние планировщика

**Все 11 заданий на паузе.** Инструментов планировщика в текущем снапшоте сессии нет:
ни `recipe`, ни `scheduler` в списке доступных функций. Управлять заданиями отсюда нельзя —
это делается в интерфейсе Goose.

Проверить состояние: `C:\Temp\check_recipes.ps1` (существовал до этой сессии).

| Фрагмент | Задание | Что делает | Готовность |
|---|---|---|---|
| `a1420530` | C8 | скорости каста: CS2, CS3 | CS2 ждёт разбора упавших тестов (раздел 4), CS3 open |
| `f4ae7885` | C9 | меню цепочек CS4 | сборка больше не блокирует, нужен end-to-end прогон |
| `a116f8c3` | C10 | бестиарий в код | CR1 pass, можно запускать |
| `021c786f` | C11 | поля: тепло, реакции | FI1 без подтверждающего теста |
| `39b7bd9a` | C6 | комната: P5 | P5 пройден, задание можно закрывать |
| `6bbea4f1` | C7 | данные: D4 импорт | data-gates done |
| `1e5e0f67`, `409ab1b9`, `40c1aaa4`, `bcf497b8`, `d401b6c8` | старые/дубликаты | удалить |

**Снимать с паузы можно только C10 и C6.** Остальные требуют решения по разделу 4
или по разделу 8.

Правила работы с планировщиком (выведены ценой ошибок):
- после создания задания **всегда** `action: list` и удалить дубликаты;
- рецепт — YAML без BOM и без дубликатов ключей;
- пути в рецепте — через прямые слэши;
- тесты — только точные имена через `+`, wildcard даёт `RESULT=13`;
- чужая ошибка компиляции → `foreign_compile_error`, статус остаётся `in_progress`;
- ANTI-LOOP: две неудачные попытки одной проверки — стоп и запись в evidence.

---

## 7. Правила сборки

```powershell
powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1
powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1 -Tests "Имя.Теста+Имя2"
```

Коды: `0` OK, `1` сборка упала, `10` мьютекс занят, `11` редактор запущен,
`12` тест упал, `13` тестов не найдено, `14` краш, `15` таймаут.

Перед сборкой закрыть редактор: он держит `UnrealEditor-Game.dll` и мьютекс Live Coding.
Тесты грузят `UnrealEditor-Game.dll`, поэтому собирается `GameEditor`, а не `Game`.

Логи: `C:\Temp\ue-runs\build-<дата>.log`. Смотреть последний по времени — UBT
останавливается партиями, и старый лог покажет больше ошибок, чем есть.

---

## 8. Открытые вопросы

- Луч каста в тестах: `ADefaultPawn` без `PlayerCameraManager` может давать вид не
  из pawn. Фикстура ставит pawn на `(15000, 500, 300)`, цель — `+500` по X от него.
  Если `GetPlayerViewPoint` вернёт мировое начало, луч уйдёт в пустоту и `CastAtCursor`
  вернёт `false` на проверке попадания. Либо фикстуре нужен явный view point, либо кастер
  должен трассировать от pawn, а не от контроллера. Решение влияет на геймплей — не менять
  молча.
- Ритуал в бою: прерывание уроном возвращает 50% резонанса и наращивает Void. Решено.
- Кровь Дракона: первое пробуждение — сюжетное событие, дальше от действий игрока.
  В коде пока флаг и множитель +50%. Отложено до этапов 3–4.
- Потеря рун при Забвении: временная или навсегда? Не решено.
- Пороги каста 100/200/400: приняты, растягивать не будем.
- Меню цепочек: сетка 5×3.

---

## 9. Быстрая проверка, что всё на месте

```powershell
cd 'C:\Users\Hasee\Desktop\projekt\Game'
git log --oneline -5
(Get-Item Game\Source\Game\Runes\RuneCasterComponent.cpp).Length    # ~15200, НЕ 1
(Get-Item Game\Source\Game\Runes\RuneRoomSparseFractureTest.cpp).Length   # ~47300
powershell -File C:\Temp\safe_replace.ps1 -Path Game\docs\CANON.md -Anchor 'Дисциплина сборки' -Replacement 'Дисциплина сборки' -DryRun
python Game\docs\data\material_pipeline.py    # total materials: 4402, doc agreement: OK
```

Если `RuneCasterComponent.cpp` снова 1 байт — откат одной командой:
```powershell
git show 4234949f:Game/Source/Game/Runes/RuneCasterComponent.cpp > Game\Source\Game\Runes\RuneCasterComponent.cpp
```
