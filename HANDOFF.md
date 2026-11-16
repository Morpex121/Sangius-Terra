# HANDOFF — Sangius Terra, состояние на 2026-11-16 17:50 +05:00

Этот файл — точка входа для новой сессии. Прочитай его целиком, потом `docs/CANON.md`.
Ничего не начинай, пока не прочитаешь раздел 3 («Что сломано прямо сейчас»).

---

## 1. Что случилось сегодня

**Потеря кода.** Файл `Source/Game/Runes/RuneCasterComponent.cpp` (было 25 КБ, 29 функций)
был перезаписан одним символом перевода строки в 15:21:47. Git тогда не было, корзина,
теневые копии и локальная история редактора — пусто. Автора по логам установить не удалось:
ни один кодер и ни один вызов инструмента с этим путём в логах не фигурирует. Наиболее
вероятный механизм — мой собственный патч-скрипт без защиты от записи пустого результата.

**Восстановление.** Файл написан заново по заголовку (490 строк, ~14.9 КБ). Восстановлены:
`CastAtCursor` полностью с проверкой скорости каста и ценой по Void, весь комнатный протокол
оплаты (`DispatchRoomCast`, `PrepareRoomPayment`, `PayRoomReservation`,
`CommitRoomPaymentNoNotify`, `CancelRoomReservation`, `RoomReservationMatches`,
`IsRoomCasterAuthorityActive`, `RevokeRoomCasterAuthority`, `RevokeRoomLoadoutReservation`),
презентация (`CacheRunePresentation`, `GetRuneIcon`, `PlayAcceptedGesture`,
`PlayAcceptedCastEffect`), жизненный цикл. Также восстановлена утраченная структура
`FRunePresentationRow` (иконка и жест руны для DataTable).

**Git заведён.** `C:\Users\Hasee\Desktop\projekt\Game` — репозиторий. Два коммита:
- `877d982e` baseline (в нём кастер зафиксирован пустым — это намеренно, точка «до»)
- `500e4799` WIP с восстановленным кастером

`.gitignore` исключает `Binaries`, `Intermediate`, `DerivedDataCache`, `Saved`, `.vs`,
`*.sln`. В репозитории только исходники, контент и документы.

**Защита от повторения.** Пока НЕ реализована. См. раздел 5.

---

## 2. Что готово и работает

| Область | Состояние |
|---|---|
| Вертикальный срез | [Fehu, Isa] по камню → термический шок → фрактура. Тест `Game.Levels.FractureIntegration` проходит |
| Комната | L1–L4 и P1–P5 закрыты, `Levels/level-gates.json` = `done` |
| Материалы | 4402 записи в CSV, 4400 ассетов разложены по категориям, пайплайн зелёный |
| Резонанс | Пропускная способность, рост `level^0.7`, Void, перегрузка, Dragon Blood |
| Скорости каста | CS1 pass: пороги 100/200/400 в коде, 5 тестов проходят |
| Цена каста | CS2 реализована в кастере, но тесты ещё не написаны |
| Бестиарий | CR1 pass: типы данных существ |
| Поля | FI1 pass: распространение тепла между соседями |
| Меню цепочек | 4 теста C9 проходят, но CS4 не закрыт из-за сломанной сборки |

Данные материалов: **источник истины** — `docs/data/materials.csv`.
Пересборка и проверка: `cd docs/data && python material_pipeline.py`.
Пайплайн сам пересчитывает цифры в `MATERIALS-TAXONOMY.md` и `MATERIALS-DATASET.md`
и падает, если документы разошлись с CSV или у континента нет материалов.

Канон: `docs/CANON.md` — единственный авторитетный документ, 14 разделов, 23.9 КБ.
Остальные файлы в `docs/` — приложения. В `docs/archive/` лежат устаревшие
(`ROADMAP.md`, `IMPLEMENTATION-PLAN.md`, `INFRASTRUCTURE-ANALYSIS.md`,
`PROJECT-FULL-CONTEXT.md`).

---

## 3. Что сломано прямо сейчас

**Сборка не проходит.** Это первое, что нужно починить.

```
GameEditor Development Win64 -> Failed (OtherCompilationError)
лог: C:\Temp\ue-runs\build-20261116-172909.log
```

### 3.1 `RuneRoomSparseFractureTest.cpp` — моя ошибка, сломано 14 мест

Я сделал слепую замену `EFailure::` → `RuneRoomSparseVoxel::EFailure::` во всём файле.
Но в этом тесте `EFailure` — **не** `RuneRoomSparseVoxel`, а другой перечислимый тип
(у него есть значения `Budget`, `CandidateCap`, `WorkCap`, которых в
`RuneRoomSparseVoxel::EFailure` нет).

Ошибка выглядит так:
```
RuneRoomSparseFractureTest.cpp(621,86): error C2039: "Budget": не является членом "RuneRoomSparseVoxel"
RuneRoomSparseFractureTest.cpp(290,82): error C2065: Budget: необъявленный идентификатор
```

**Как чинить:** откатить мою замену и найти правильный enum.
В файле есть свой `EStatus` (`EStatus::Failed`) и `J.Failure()`.
Скорее всего `EFailure` объявлен в `RuneRoomSparseFracture.h` или в
`RuneRoomGeneratedLifecycle.h` — посмотри, что возвращает `FJob::Failure()`.
Правильный вариант — квалифицировать тем пространством имён, к которому относится
`FJob`, либо вернуть неквалифицированное `EFailure::`, если файл компилировался раньше
(он компилировался — эти ошибки появились только после моей правки).

Откат: `git diff 500e4799 -- Game/Source/Game/Runes/RuneRoomSparseFractureTest.cpp`
покажет ровно мои 14 правок.

### 3.2 `RuneRoomVoxelSource.Test.cpp` — моя ошибка, 24 места

Аналогично: заменил `FResult` → `RuneRoomVoxelSource::FResult`. Здесь это, вероятно,
ближе к истине (`RuneRoomVoxelSource.h:248` содержит `struct FResult { EError Error; FString Detail; }`),
но нужно проверить: в проекте есть ещё `FResult` в `RuneFieldStepSI.h:24` и
`RuneHybridPlaneCut.h:11`. Если `Job.PumpQuery(...)` возвращает результат из
`RuneRoomVoxelSource` — правка верна, и ошибку надо искать в другом.

### 3.3 Кастер

Последняя сборка показала ошибки только в двух тестовых файлах, кастер компилировался.
Но проверить надо: `RuneCasterComponent.cpp` написан заново, тесты на него ещё не гонялись.

---

## 4. Что делать по порядку

1. **Починить сборку.** Раздел 3. Не двигаться дальше, пока `build_ue.ps1` не даст `RESULT=0`.
2. **Прогнать существующие тесты**, чтобы понять, что восстановленный кастер не сломал:
   ```
   powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1 -Tests "Game.Levels.FractureIntegration+Game.Magic.CastLimits.CasterRejectsLong+Game.Magic.CastLimits.CasterRitualZeroes+Game.Magic.CastLimits.CasterVoidScales+Game.UI.ChainBuilder.LockedBelow200+Game.Materials.HeatSpreads"
   ```
   Ожидание: `FractureIntegration`, `CasterRejectsLong`, `LockedBelow200` пройдут.
   `CasterRitualZeroes` и `CasterVoidScales` могут падать на стенде (луч не попадает в цель
   или нет `PlayerController`) — это диагностировано, см. `cast-speed-gates.json`.
3. **Записать в гейт результат.** `Source/Game/Magic/cast-speed-gates.json`.
4. **Реализовать защиту** (раздел 5) — до того, как снова запускать кодеров.
5. **Создать хук post-commit**: `git add -A && git commit` каждые 15 минут или после
   каждой правки файла больше 5 КБ.
6. **Только потом** снимать кодеров с паузы.

---

## 5. Защита от повторения потери файла (НЕ СДЕЛАНО)

Три уровня, все обязательны.

### 5.1 Правило для себя и кодеров: никогда не писать файл целиком

Любая правка — через якорную замену с проверкой:
```python
before = open(p, 'rb').read()
after = before.replace(anchor, replacement)
if len(after) < len(before) * 0.8:   # файл не должен резко уменьшаться
    raise SystemExit('ABORT: output much smaller than input')
if len(after) < 100 and len(before) > 1000:
    raise SystemExit('ABORT: would truncate file')
open(p, 'wb').write(after)
```
Запрещено: `write` на файлы больше 10 КБ. Только `edit` с уникальным якорем.
Это правило надо вписать в оба рецепта кодеров (`c6-playable-room.yaml`,
`c7-data-assets.yaml`) и в новые.

### 5.2 Автокоммит

Простой PowerShell-скрипт `C:\Temp\snapshot.ps1`:
```powershell
cd 'C:\Users\Hasee\Desktop\projekt\Game'
git add -A 2>$null
$d = git status --porcelain
if ($d) { git -c user.name='Goose' -c user.email='goose@local' commit -m "auto: $(Get-Date -Format 'HH:mm:ss')" }
```
Запускать перед каждой сборкой и после каждой правки исходников.

### 5.3 Правило про ЭТОТ файл

`RuneCasterComponent.cpp` больше не пишется целиком без `git commit` перед этим.
Добавь в начало файла маркер с датой восстановления — он уже есть в шапке.

---

## 6. Состояние планировщика

**Все 11 заданий на паузе.** Ни одно не выполняется.

| Фрагмент ID | Задание | Что делает |
|---|---|---|
| `a1420530` | C8 | скорости каста: CS2, CS3 |
| `f4ae7885` | C9 | меню цепочек CS4 |
| `a116f8c3` | C10 | бестиарий в код |
| `021c786f` | C11 | поля: тепло, реакции, огонь |
| `39b7bd9a` | C6 | комната: P5 |
| `6bbea4f1` | C7 | данные: D4 импорт |
| `1e5e0f67`, `409ab1b9`, `40c1aaa4`, `bcf497b8`, `d401b6c8` | старые/дубликаты | удалить или оставить на паузе |

Гейты: `Magic/cast-speed-gates.json` (CS1 pass, CS2 in_progress, CS3/CS4 open),
`Creature/creature-gates.json` (CR1 pass), `Materials/field-gates.json` (FI1 pass),
`Levels/level-gates.json` (done), `Data/data-gates.json` (done).

Правила работы с планировщиком, выведенные ценой ошибок:
- После создания задания **всегда** `action: list` и удалить дубликаты. Иначе два кодера
  правят одни файлы.
- Рецепт — YAML без BOM и без дубликатов ключей. Python `yaml.safe_load` их прощает,
  валидатор Goose — нет, и выдаёт «Invalid YAML recipe».
- Пути в рецепте — через прямые слэши. Обратные ломают парсер.
- Тесты — только точные имена, соединённые `+`. Wildcard `Game.X.*` даёт `RESULT=13`.
- Чужая ошибка компиляции → `foreign_compile_error`, статус остаётся `in_progress`,
  не `blocked`. На этом C6 висел сутки.
- ANTI-LOOP: две неудачные попытки одной проверки — стоп, запись в evidence, дальше.

---

## 7. Правила сборки

```powershell
powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1
powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1 -Tests "Имя.Теста+Имя2"
```

Коды: `0` OK, `1` сборка упала, `10` мьютекс занят, `11` редактор запущен,
`12` тест упал, `13` тестов не найдено, `14` краш, `15` таймаут.

Перед сборкой **закрыть редактор** — он держит `UnrealEditor-Game.dll` и Live Coding
мьютекс (`Global\LiveCoding_...`). Если редактор «закрыт», а мьютекс держится,
ищи `LiveCodingConsole.exe`.

Тесты грузят `UnrealEditor-Game.dll`, а не `Game.exe`. Поэтому собирать `GameEditor`.
Это была причина суток простоя на старом этапе.

---

## 8. Открытые вопросы (решить при возврате к игре)

- Ритуал в бою: прерывание уроном возвращает 50% резонанса и **наращивает** Void. Решено.
- Кровь Дракона: первое пробуждение — сюжетное событие, дальше — от действий игрока.
  В коде пока только флаг и множитель +50%. Отложено до этапов 3–4.
- Потеря рун при Забвении: временная или навсегда? Не решено.
- Пороги каста 100/200/400: оставлены, растягивать не будем.
- Меню цепочек: сетка 5×3.

---

## 9. Быстрая проверка, что всё на месте

```powershell
cd 'C:\Users\Hasee\Desktop\projekt\Game'
git log --oneline | Select-Object -First 3     # должно быть 2 коммита
(Get-Item Game\Source\Game\Runes\RuneCasterComponent.cpp).Length   # ~14900, НЕ 1
python Game\docs\data\material_pipeline.py      # total materials: 4402, doc agreement: OK
```

Если `RuneCasterComponent.cpp` снова 1 байт — откат:
```powershell
git show 500e4799:Game/Source/Game/Runes/RuneCasterComponent.cpp > Game/Source/Game/Runes/RuneCasterComponent.cpp
```
